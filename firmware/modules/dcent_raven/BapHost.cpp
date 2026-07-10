// SPDX-License-Identifier: GPL-3.0-or-later
// DCENT_Raven — BAP Host implementation. See BapHost.h for the contract.

#include "BapHost.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dcent_raven {

// ---------------------------------------------------------------------------
// Tokens (wire enum order — bap_protocol.c command_strings[])
// ---------------------------------------------------------------------------

const char* command_token(BapCommand c) {
    switch (c) {
        case BapCommand::Req:   return "REQ";
        case BapCommand::Res:   return "RES";
        case BapCommand::Sub:   return "SUB";
        case BapCommand::Unsub: return "UNSUB";
        case BapCommand::Set:   return "SET";
        case BapCommand::Ack:   return "ACK";
        case BapCommand::Err:   return "ERR";
        case BapCommand::Cmd:   return "CMD";
        case BapCommand::Sta:   return "STA";
        case BapCommand::Log:   return "LOG";
        case BapCommand::Unknown: return "UNK";
    }
    return "UNK";
}

BapCommand command_from_token(const std::string& s) {
    if (s == "REQ")   return BapCommand::Req;
    if (s == "RES")   return BapCommand::Res;
    if (s == "SUB")   return BapCommand::Sub;
    if (s == "UNSUB") return BapCommand::Unsub;
    if (s == "SET")   return BapCommand::Set;
    if (s == "ACK")   return BapCommand::Ack;
    if (s == "ERR")   return BapCommand::Err;
    if (s == "CMD")   return BapCommand::Cmd;
    if (s == "STA")   return BapCommand::Sta;
    if (s == "LOG")   return BapCommand::Log;
    return BapCommand::Unknown;
}

// ---------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------

uint8_t BapHost::nmea_xor(const std::string& body) {
    uint8_t cs = 0;
    for (unsigned char ch : body) cs ^= ch;
    return cs;
}

std::string BapHost::build_frame(BapCommand cmd, const std::string& param,
                                 const std::string& value) {
    // Body = "BAP,CMD,PARAM[,VALUE]" — trailing comma OMITTED on empty value
    // (upstream bap_uart.c convention; wire-faithful to a real Bitaxe/Touch).
    std::string body = "BAP,";
    body += command_token(cmd);
    body += ',';
    body += param;
    if (!value.empty()) {
        body += ',';
        body += value;
    }
    uint8_t cs = nmea_xor(body);
    char tail[8];
    std::snprintf(tail, sizeof(tail), "*%02X\r\n", cs);
    std::string out;
    out.reserve(body.size() + 8);
    out += '$';
    out += body;
    out += tail;
    return out;
}

static bool hex2(char hi, char lo, uint8_t& out) {
    auto nib = [](char c, int& v) -> bool {
        if (c >= '0' && c <= '9') { v = c - '0'; return true; }
        if (c >= 'A' && c <= 'F') { v = c - 'A' + 10; return true; }
        if (c >= 'a' && c <= 'f') { v = c - 'a' + 10; return true; }
        return false;
    };
    int h = 0, l = 0;
    if (!nib(hi, h) || !nib(lo, l)) return false;
    out = static_cast<uint8_t>((h << 4) | l);
    return true;
}

bool BapHost::parse_line(const std::string& line, BapFrame& out) {
    // line is "$BAP,...*XX" (terminator already stripped). Enforce wire bounds.
    if (line.size() < 6 || line.size() > kMaxFrameLen) return false;
    if (line[0] != '$') return false;

    std::size_t star = line.rfind('*');
    if (star == std::string::npos) return false;
    if (star + 3 != line.size()) return false;  // need exactly 2 hex after '*'

    std::string body = line.substr(1, star - 1);  // between '$' and '*', exclusive
    if (body.size() > kMaxPayloadLen) return false;

    uint8_t expected = 0;
    if (!hex2(line[star + 1], line[star + 2], expected)) return false;
    if (nmea_xor(body) != expected) return false;

    // Split body into up to 4 fields on the first 3 commas:
    //   BAP , CMD , PARAM , VALUE(remainder, may itself contain commas)
    std::string tag, cmd_s, param, value;
    std::size_t pos = 0;
    auto next = [&](std::string& dst) -> bool {
        std::size_t comma = body.find(',', pos);
        if (comma == std::string::npos) { dst = body.substr(pos); pos = std::string::npos; return false; }
        dst = body.substr(pos, comma - pos);
        pos = comma + 1;
        return true;
    };
    if (!next(tag))   { /* only one field */ }
    if (tag != "BAP") return false;
    if (pos == std::string::npos) return false;
    next(cmd_s);
    if (cmd_s.empty()) return false;
    if (pos != std::string::npos) next(param);
    if (param.empty() && pos == std::string::npos) {
        // had "BAP,CMD" with no param — treat as framing error
        return false;
    }
    if (pos != std::string::npos) value = body.substr(pos);  // remainder = value

    BapCommand cmd = command_from_token(cmd_s);
    if (cmd == BapCommand::Unknown) return false;

    out.cmd = cmd;
    out.param = param;
    out.value = value;
    return true;
}

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------

BapHost::BapHost(WriteFn write, BapHostConfig cfg)
    : write_(std::move(write)), cfg_(cfg) {
    miner_.link = LinkState::Boot;
}

const std::vector<std::pair<BapCommand, std::string>>& BapHost::hello_sequence() {
    // The Touch's exact SUB order (BAP-GT-TOUCH bap_client.c), then our two
    // block subscriptions, then REQ systemInfo. (The Touch also SUBs the bogus
    // `wifi_password` token; the device safely ignores it. We omit it and add
    // the real `found_block`/`show_new_block` subs instead.)
    static const std::vector<std::pair<BapCommand, std::string>> seq = {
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
    return seq;
}

// ---------------------------------------------------------------------------
// Outbound
// ---------------------------------------------------------------------------

void BapHost::send_frame(BapCommand cmd, const std::string& param,
                         const std::string& value) {
    std::string f = build_frame(cmd, param, value);
    if (write_) write_(reinterpret_cast<const uint8_t*>(f.data()), f.size());
}

// ---------------------------------------------------------------------------
// State machine
// ---------------------------------------------------------------------------

void BapHost::set_state(LinkState s) {
    if (s == state_) return;
    LinkState old = state_;
    state_ = s;
    miner_.link = s;
    if (on_link_change) on_link_change(old, s);
}

void BapHost::enter_hello(uint64_t now) {
    set_state(LinkState::Hello);
    emit_hello(now);
}

void BapHost::emit_hello(uint64_t now) {
    for (const auto& [cmd, param] : hello_sequence()) {
        send_frame(cmd, param);  // all query frames -> empty value -> no trailing comma
    }
    last_hello_ms_ = now;
    // Treat the HELLO emission as activity so the link doesn't immediately
    // time out while we wait for the first RES.
    last_activity_ = now;
}

void BapHost::enter_link_down(uint64_t now) {
    (void)now;
    set_state(LinkState::LinkDown);
}

void BapHost::tick(uint64_t now_millis) {
    now_ = now_millis;
    switch (state_) {
        case LinkState::Boot:
            if (!have_boot_) { have_boot_ = true; boot_millis_ = now_; }
            if (now_ - boot_millis_ >= cfg_.hello_grace_ms) enter_hello(now_);
            break;
        case LinkState::Hello:
        case LinkState::Linked:
            if (now_ - last_activity_ >= cfg_.link_timeout_ms) enter_link_down(now_);
            break;
        case LinkState::LinkDown:
            if (now_ - last_hello_ms_ >= cfg_.relink_interval_ms) emit_hello(now_);
            break;
    }
}

// ---------------------------------------------------------------------------
// Inbound
// ---------------------------------------------------------------------------

void BapHost::feed(const uint8_t* data, std::size_t len) {
    for (std::size_t i = 0; i < len; ++i) feed_byte(data[i]);
}

void BapHost::feed_str(const std::string& s) {
    feed(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

void BapHost::feed_byte(uint8_t b) {
    char c = static_cast<char>(b);
    if (c == '$') {            // (re)start of a frame — resync
        in_frame_ = true;
        rx_.clear();
        rx_.push_back(c);
        return;
    }
    if (!in_frame_) return;    // junk between frames

    if (c == '\r' || c == '\n') {
        if (rx_.size() > 1) handle_line(rx_);
        in_frame_ = false;
        rx_.clear();
        return;
    }
    if (rx_.size() >= kMaxFrameLen) {  // over-long, unterminated -> drop, resync
        in_frame_ = false;
        rx_.clear();
        ++parse_errors_;
        return;
    }
    rx_.push_back(c);
}

void BapHost::handle_line(const std::string& line) {
    BapFrame f;
    if (!parse_line(line, f)) {
        ++parse_errors_;
        return;
    }
    dispatch(f);
}

void BapHost::note_res(uint64_t now) {
    miner_.last_res_millis = now;
    miner_.any_res_seen = true;
    last_activity_ = now;
    // Any RES means we are linked (covers Boot/Hello first-RES and LinkDown
    // recovery once the relink SUB burst gets a response).
    if (state_ != LinkState::Linked) set_state(LinkState::Linked);
}

void BapHost::dispatch(const BapFrame& f) {
    switch (f.cmd) {
        case BapCommand::Res:
            note_res(now_);
            handle_res(f.param, f.value);
            if (on_telemetry) on_telemetry(miner_);
            break;
        case BapCommand::Cmd:
            // Unprovisioned Bitaxe pings `$BAP,CMD,mode,ap_mode` every ~5 s.
            if (f.param == "mode" && f.value == "ap_mode") miner_.ap_mode = true;
            break;
        case BapCommand::Err:
            // ap_mode_no_requests / ap_mode_no_subscriptions etc.
            if (f.value.find("ap_mode") != std::string::npos) miner_.ap_mode = true;
            break;
        case BapCommand::Ack:
        case BapCommand::Sta:
        case BapCommand::Log:
            // ACK (SET confirmation), STA (e.g. subscription_timeout/restarting),
            // LOG — not liveness-bearing for the host watchdog (only RES is).
            // Phase 6 may surface these; no state change here.
            break;
        default:
            break;
    }
}

static double to_d(const std::string& s) { return std::strtod(s.c_str(), nullptr); }
static long long to_ll(const std::string& s) { return std::strtoll(s.c_str(), nullptr, 10); }

void BapHost::handle_res(const std::string& param, const std::string& value) {
    // Keyed on the RES param NAME, which (asymmetry) differs from the SUB name:
    //   SUB temperature -> RES chipTemp + vrTemp
    //   SUB wifi        -> RES wifi_ssid + wifi_password + wifi_rssi + wifi_ip
    if (param == "hashrate") {
        miner_.hashrate = to_d(value);
    } else if (param == "chipTemp") {
        miner_.chip_temp_c = to_d(value);
    } else if (param == "vrTemp") {
        miner_.vr_temp_c = to_d(value);
    } else if (param == "power") {
        miner_.power_w = to_d(value);
    } else if (param == "voltage") {
        miner_.voltage_v = to_d(value);
    } else if (param == "fan_speed") {
        miner_.fan_pct = static_cast<int>(to_ll(value));  // NB: RES is RPM (see MinerState)
    } else if (param == "shares") {
        // "%llu/%llu" accepted/rejected
        std::size_t slash = value.find('/');
        if (slash != std::string::npos) {
            miner_.shares_accepted = static_cast<uint64_t>(to_ll(value.substr(0, slash)));
            miner_.shares_rejected = static_cast<uint64_t>(to_ll(value.substr(slash + 1)));
        }
    } else if (param == "best_difficulty") {
        miner_.best_diff = value;  // pre-formatted string, keep as-is
    } else if (param == "block_height") {
        miner_.block_height = to_ll(value);
    } else if (param == "wifi_rssi") {
        miner_.wifi_rssi = static_cast<int>(to_ll(value));
    } else if (param == "wifi_ssid") {
        miner_.wifi_ssid = value;
    } else if (param == "wifi_ip") {
        miner_.wifi_ip = value;
    } else if (param == "wifi_password") {
        // Intentionally dropped — never stored, never re-broadcast to the mesh.
    } else if (param == "found_block" || param == "block_found") {
        // SUB subscription emits "found_block"; REQ reply emits "block_found".
        bool now_set = to_ll(value) != 0;
        if (now_set && !miner_.found_block) {
            miner_.found_block_edge = true;
            if (on_found_block) on_found_block(miner_);
        }
        miner_.found_block = now_set;
    } else if (param == "show_new_block") {
        // Network-saw-a-block animation hint; no MinerState field, liveness only.
    } else if (param == "deviceModel") {
        miner_.device_model = value;
    } else if (param == "asicModel") {
        miner_.asic_model = value;
    } else if (param == "pool") {
        miner_.pool = value;
    } else if (param == "poolPort") {
        miner_.pool_port = static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 10));
    } else if (param == "poolUser") {
        miner_.pool_user = value;
    }
    // Unknown RES param names are ignored (still counted for liveness upstream).
}

bool BapHost::take_found_block_edge() {
    bool e = miner_.found_block_edge;
    miner_.found_block_edge = false;
    return e;
}

}  // namespace dcent_raven
