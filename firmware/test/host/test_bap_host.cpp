// SPDX-License-Identifier: GPL-3.0-or-later
//
// DCENT_Raven — BAP host unit tests (no framework dependency).
//
// Mirrors the dcentaxe-bap host-test style: pure framing / XOR / parse / state
// machine checks, no hardware. Build + run with the g++ one-liner in
// firmware/README.md. Exits 0 on success, non-zero on the first failure.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "BapHost.h"
#include "MinerState.h"

using namespace dcent_raven;

// ---- tiny assert harness --------------------------------------------------
static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++g_failures;                                                      \
        }                                                                      \
    } while (0)

#define CHECK_EQ_STR(a, b)                                                     \
    do {                                                                       \
        ++g_checks;                                                            \
        std::string _va = (a), _vb = (b);                                      \
        if (_va != _vb) {                                                      \
            std::printf("  FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__,          \
                        __LINE__, _va.c_str(), _vb.c_str());                   \
            ++g_failures;                                                      \
        }                                                                      \
    } while (0)

// A write sink that records raw bytes, splittable into frames.
struct Capture {
    std::string buf;
    BapHost::WriteFn fn() {
        return [this](const uint8_t* d, std::size_t n) {
            buf.append(reinterpret_cast<const char*>(d), n);
        };
    }
    // Split capture on "\r\n" into the trimmed `$...*XX` lines.
    std::vector<std::string> lines() const {
        std::vector<std::string> out;
        std::size_t start = 0;
        while (start < buf.size()) {
            std::size_t end = buf.find("\r\n", start);
            if (end == std::string::npos) break;
            out.push_back(buf.substr(start, end - start));
            start = end + 2;
        }
        return out;
    }
};

// ---- 1. checksum correctness on a known frame -----------------------------
static void test_checksum_known_frame() {
    std::printf("test_checksum_known_frame\n");
    // Hand-verified XOR of body "BAP,REQ,hashrate" == 0x05.
    CHECK(BapHost::nmea_xor("BAP,REQ,hashrate") == 0x05);
    // Empty-value query uses the C convention: NO trailing comma.
    std::string f = BapHost::build_frame(BapCommand::Req, "hashrate", "");
    CHECK_EQ_STR(f, "$BAP,REQ,hashrate*05\r\n");
    CHECK(f.find(",hashrate,") == std::string::npos);   // no trailing comma
    CHECK(f.find(",hashrate*") != std::string::npos);

    // Value-present frame keeps the value comma and self-verifies on round-trip.
    std::string s = BapHost::build_frame(BapCommand::Set, "frequency", "500.00");
    CHECK(s.rfind("$BAP,SET,frequency,500.00*", 0) == 0);
    // Strip terminator and re-parse.
    std::string line = s.substr(0, s.size() - 2);
    BapFrame pf;
    CHECK(BapHost::parse_line(line, pf));
    CHECK(pf.cmd == BapCommand::Set);
    CHECK_EQ_STR(pf.param, "frequency");
    CHECK_EQ_STR(pf.value, "500.00");

    // A tampered checksum must be rejected.
    std::string bad = line;
    bad[bad.size() - 1] = (bad[bad.size() - 1] == '0') ? '1' : '0';
    BapFrame junk;
    CHECK(!BapHost::parse_line(bad, junk));
}

// ---- 2. full RES parse incl. chipTemp + wifi_* asymmetry ------------------
static void test_full_res_parse_asymmetry() {
    std::printf("test_full_res_parse_asymmetry\n");
    Capture cap;
    BapHost host(cap.fn());
    host.tick(1000);  // establish a 'now' for liveness stamping

    auto feed_res = [&](const std::string& param, const std::string& value) {
        host.feed_str(BapHost::build_frame(BapCommand::Res, param, value));
    };

    // Subscription RES frames (note the asymmetric names).
    feed_res("hashrate", "1050.25");
    feed_res("chipTemp", "54.500000");     // SUB temperature -> chipTemp
    feed_res("vrTemp",   "61.250000");     //                 -> vrTemp
    feed_res("power",    "17.80");
    feed_res("voltage",  "1.21");
    feed_res("fan_speed","3200");          // RES is RPM, stored in fan_pct
    feed_res("shares",   "1234/5");        // accepted/rejected, slash-sep
    feed_res("best_difficulty", "1.05k");  // pre-formatted string
    feed_res("block_height", "904512");
    feed_res("wifi_ssid",     "HomeNet");  // SUB wifi -> 4 frames
    feed_res("wifi_password", "hunter2");  //   must NOT be stored
    feed_res("wifi_rssi",     "-47");
    feed_res("wifi_ip",       "192.168.1.50");
    // REQ systemInfo reply (5 frames).
    feed_res("deviceModel", "Bitaxe Gamma");
    feed_res("asicModel",   "BM1370");
    feed_res("pool",        "public-pool.io");
    feed_res("poolPort",    "21496");
    feed_res("poolUser",    "bc1qexample");

    const MinerState& m = host.miner();
    CHECK(m.hashrate == 1050.25);
    CHECK(m.chip_temp_c == 54.5);
    CHECK(m.vr_temp_c == 61.25);
    CHECK(m.power_w == 17.80);
    CHECK(m.voltage_v == 1.21);
    CHECK(m.fan_pct == 3200);
    CHECK(m.shares_accepted == 1234ull);
    CHECK(m.shares_rejected == 5ull);
    CHECK_EQ_STR(m.best_diff, "1.05k");
    CHECK(m.block_height == 904512);
    CHECK_EQ_STR(m.wifi_ssid, "HomeNet");
    CHECK(m.wifi_rssi == -47);
    CHECK_EQ_STR(m.wifi_ip, "192.168.1.50");
    CHECK_EQ_STR(m.device_model, "Bitaxe Gamma");
    CHECK_EQ_STR(m.asic_model, "BM1370");
    CHECK_EQ_STR(m.pool, "public-pool.io");
    CHECK(m.pool_port == 21496u);
    CHECK_EQ_STR(m.pool_user, "bc1qexample");

    // The wifi_password must NOT have leaked into any stored field.
    CHECK(m.wifi_ssid.find("hunter2") == std::string::npos);
    CHECK(m.wifi_ip.find("hunter2") == std::string::npos);
    CHECK(m.pool_user.find("hunter2") == std::string::npos);

    // Any RES established the link.
    CHECK(host.state() == LinkState::Linked);
    CHECK(m.any_res_seen);
    CHECK(m.last_res_millis == 1000);
    CHECK(host.parse_errors() == 0);
}

// ---- found_block edge -----------------------------------------------------
static void test_found_block_edge() {
    std::printf("test_found_block_edge\n");
    Capture cap;
    BapHost host(cap.fn());
    host.tick(2000);
    int callbacks = 0;
    host.on_found_block = [&](const MinerState&) { ++callbacks; };

    host.feed_str(BapHost::build_frame(BapCommand::Res, "found_block", "0"));
    CHECK(!host.miner().found_block);
    CHECK(callbacks == 0);

    host.feed_str(BapHost::build_frame(BapCommand::Res, "found_block", "1"));
    CHECK(host.miner().found_block);
    CHECK(callbacks == 1);                 // rising edge fired once
    CHECK(host.take_found_block_edge());   // edge consumable
    CHECK(!host.take_found_block_edge());  // cleared after consume

    // A repeated "1" must NOT re-fire the edge.
    host.feed_str(BapHost::build_frame(BapCommand::Res, "found_block", "1"));
    CHECK(callbacks == 1);

    // The REQ-reply name "block_found" maps to the same event.
    host.feed_str(BapHost::build_frame(BapCommand::Res, "found_block", "0"));  // reset
    host.feed_str(BapHost::build_frame(BapCommand::Res, "block_found", "1"));
    CHECK(callbacks == 2);
}

// ---- 3. SUB-burst sequence content ----------------------------------------
static void test_sub_burst_sequence() {
    std::printf("test_sub_burst_sequence\n");
    Capture cap;
    BapHost host(cap.fn());
    // Boot, then cross the 7 s grace -> HELLO emits the burst.
    host.tick(0);
    CHECK(host.state() == LinkState::Boot);
    CHECK(cap.buf.empty());          // nothing sent during grace
    host.tick(7000);
    CHECK(host.state() == LinkState::Hello);

    // Expected wire order: Touch SUB burst, our two block subs, then REQ.
    const std::vector<std::pair<BapCommand, std::string>> expected = {
        {BapCommand::Sub, "hashrate"},
        {BapCommand::Sub, "temperature"},
        {BapCommand::Sub, "power"},
        {BapCommand::Sub, "fan_speed"},
        {BapCommand::Sub, "shares"},
        {BapCommand::Sub, "best_difficulty"},
        {BapCommand::Sub, "wifi"},
        {BapCommand::Sub, "block_height"},
        {BapCommand::Sub, "found_block"},
        {BapCommand::Sub, "show_new_block"},
        {BapCommand::Req, "systemInfo"},
    };
    auto lines = cap.lines();
    CHECK(lines.size() == expected.size());
    if (lines.size() == expected.size()) {
        for (std::size_t i = 0; i < expected.size(); ++i) {
            BapFrame f;
            CHECK(BapHost::parse_line(lines[i], f));
            CHECK(f.cmd == expected[i].first);
            CHECK_EQ_STR(f.param, expected[i].second);
            CHECK_EQ_STR(f.value, "");  // all query frames carry no value
            // And the empty-value C convention: no trailing comma on the wire.
            CHECK(lines[i].find(expected[i].second + ",") == std::string::npos);
        }
    }
    // The public hello_sequence() must match what was actually emitted.
    CHECK(BapHost::hello_sequence().size() == expected.size());
}

// ---- 4. 12 s liveness transition ------------------------------------------
static void test_liveness_12s_transition() {
    std::printf("test_liveness_12s_transition\n");
    Capture cap;
    BapHost host(cap.fn());
    std::vector<std::pair<LinkState, LinkState>> transitions;
    host.on_link_change = [&](LinkState a, LinkState b) { transitions.emplace_back(a, b); };

    host.tick(1000);  // boot stamp
    // A RES at t=1000 links us.
    host.feed_str(BapHost::build_frame(BapCommand::Res, "hashrate", "900.00"));
    CHECK(host.state() == LinkState::Linked);

    // Just before 12 s elapsed -> still Linked.
    host.tick(12999);
    CHECK(host.state() == LinkState::Linked);

    // At exactly 12 s with no RES -> LINK_DOWN.
    host.tick(13000);
    CHECK(host.state() == LinkState::LinkDown);

    // Freshness helper agrees the telemetry is stale.
    CHECK(!host.miner().res_is_fresh(13000, 12000));

    // Recovery: a RES after the relink burst re-links.
    host.feed_str(BapHost::build_frame(BapCommand::Res, "hashrate", "905.00"));
    CHECK(host.state() == LinkState::Linked);
    CHECK(host.miner().res_is_fresh(13000, 12000));

    // We should have seen Boot->Linked, Linked->LinkDown, LinkDown->Linked.
    CHECK(transitions.size() >= 3);
}

// ---- robustness: junk + bad checksum must not wedge or mis-parse ----------
static void test_rx_robustness() {
    std::printf("test_rx_robustness\n");
    Capture cap;
    BapHost host(cap.fn());
    host.tick(500);

    // Junk, then a bad-checksum frame, then a good frame in one stream.
    host.feed_str("noise without a dollar ");
    host.feed_str("$BAP,RES,power,99.99*00\r\n");  // wrong checksum
    host.feed_str(BapHost::build_frame(BapCommand::Res, "power", "12.34"));
    CHECK(host.miner().power_w == 12.34);          // good frame applied
    CHECK(host.parse_errors() >= 1);               // bad frame counted, not applied
    CHECK(host.state() == LinkState::Linked);
}

int main() {
    std::printf("== DCENT_Raven BAP host tests ==\n");
    test_checksum_known_frame();
    test_full_res_parse_asymmetry();
    test_found_block_edge();
    test_sub_burst_sequence();
    test_liveness_12s_transition();
    test_rx_robustness();

    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0) {
        std::printf("ALL TESTS PASSED\n");
        return 0;
    }
    std::printf("TESTS FAILED\n");
    return 1;
}
