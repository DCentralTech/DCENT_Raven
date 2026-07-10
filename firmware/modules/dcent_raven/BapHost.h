// SPDX-License-Identifier: GPL-3.0-or-later
//
// DCENT_Raven — BAP Host (the Bitaxe Turbo Touch's role)
//
// Transport-agnostic, host-buildable C++17 implementation of the BAP
// *initiator*. NO ESP-IDF / Arduino / Meshtastic dependency — Phase 6 wraps
// this as a Meshtastic module. The class takes a "write bytes" callback and a
// "feed received byte" method so it is fully testable with no real UART, and a
// caller-supplied monotonic millis() so the state machine is deterministic.
//
// Wire format (NMEA-0183 style, 115200 8N1):
//     $BAP,<CMD>,<PARAM>,<VALUE>*<XX>\r\n
//   XOR checksum over the body `BAP,<CMD>,<PARAM>,<VALUE>` (every byte between
//   `$` and `*`, both exclusive), emitted as two upper-case hex digits.
//
// EMPTY-VALUE FRAMING (load-bearing): when VALUE is empty the trailing comma is
// OMITTED, exactly like upstream ESP-Miner `BAP_send_message` (bap_uart.c:46-52)
// -> a query is `$BAP,REQ,hashrate*05\r\n`. This is the wire-faithful Touch/
// Bitaxe convention. (The DCENT Rust *responder* port always emits the trailing
// comma; the host MUST follow the C upstream so it is byte-faithful to a real
// Bitaxe.) The byte-fed parser is tolerant of a missing VALUE field either way.
//
// Sources confirmed (read directly):
//   the upstream ESP-Miner BAP source (tokens/XOR, empty-value rule,
//   RES asymmetry, REQ replies) + the DCENT_axe BAP crate (host tests).

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "MinerState.h"

namespace dcent_raven {

/// Total bytes on the wire including `$`, `*XX` and `\r\n`. Matches upstream
/// BAP_FRAME_MAX / the Rust port's MAX_FRAME_LEN.
inline constexpr std::size_t kMaxFrameLen = 256;
/// Body bytes (`BAP,CMD,PARAM,VALUE`) without checksum/terminator.
inline constexpr std::size_t kMaxPayloadLen = 240;

/// BAP command enum — order matches the wire enum (bap_protocol.c
/// command_strings[]): REQ RES SUB UNSUB SET ACK ERR CMD STA LOG.
enum class BapCommand {
    Req, Res, Sub, Unsub, Set, Ack, Err, Cmd, Sta, Log, Unknown
};

const char* command_token(BapCommand c);
BapCommand  command_from_token(const std::string& s);

/// One parsed inbound frame.
struct BapFrame {
    BapCommand  cmd = BapCommand::Unknown;
    std::string param;
    std::string value;  ///< Empty if the frame carried no value field.
};

/// Tunables. Defaults mirror the BAP-GT-TOUCH host behavior exactly.
struct BapHostConfig {
    /// Post-boot grace before the SUB burst (Touch waits ~7 s).
    uint64_t hello_grace_ms = 7000;
    /// No RES for this long -> LINK_DOWN (Touch's 12 s disconnect threshold).
    uint64_t link_timeout_ms = 12000;
    /// While LINK_DOWN, re-issue the HELLO (re-SUB) every this often so a
    /// returning Bitaxe re-establishes the 3 s RES pump.
    uint64_t relink_interval_ms = 12000;
};

/// The BAP host state machine + RES parser. Single Bitaxe per instance.
class BapHost {
public:
    /// Sink for outbound bytes (the real UART TX, or a test capture buffer).
    using WriteFn = std::function<void(const uint8_t* data, std::size_t len)>;

    explicit BapHost(WriteFn write, BapHostConfig cfg = {});

    // ---- Phase-6 seams (set before/after construction) ------------------
    /// Fired after every inbound RES updates the MinerState. Phase 6 maps this
    /// to duty-cycle-limited periodic mesh telemetry (NEVER at the RES rate).
    std::function<void(const MinerState&)> on_telemetry;
    /// Fired on the rising edge of found_block / block_found. Phase 6 maps this
    /// to a high-priority "BLOCK FOUND" mesh broadcast.
    std::function<void(const MinerState&)> on_found_block;
    /// Fired on any LinkState transition (old -> new). Phase 6 maps LinkDown to
    /// a "miner offline/stalled" alert.
    std::function<void(LinkState old_state, LinkState new_state)> on_link_change;

    // ---- Driving the machine --------------------------------------------
    /// Advance time. Caller supplies a monotonic millis(). Drives the
    /// BOOT->HELLO->LINKED->LINK_DOWN transitions and the relink retry.
    void tick(uint64_t now_millis);

    /// Feed one received byte (resync on `$`, parse on `\r`/`\n`). Uses the
    /// most recent tick() time to stamp RES liveness, so call tick() at least
    /// as often as you expect RES frames.
    void feed_byte(uint8_t b);
    void feed(const uint8_t* data, std::size_t len);
    void feed_str(const std::string& s);  ///< Test/convenience helper.

    // ---- Explicit host actions (Phase 6 owner-authed control) -----------
    /// Build (and, if a frame, send) a BAP frame. `send_*` apply the empty-value
    /// C convention. Exposed static so tests can assert exact wire bytes.
    static std::string build_frame(BapCommand cmd, const std::string& param,
                                   const std::string& value);
    void send_frame(BapCommand cmd, const std::string& param,
                    const std::string& value = "");
    void send_req(const std::string& param) { send_frame(BapCommand::Req, param); }
    void send_sub(const std::string& param) { send_frame(BapCommand::Sub, param); }
    void send_unsub(const std::string& param) { send_frame(BapCommand::Unsub, param); }

    // ---- Introspection ---------------------------------------------------
    LinkState         state()  const { return state_; }
    const MinerState& miner()  const { return miner_; }
    uint64_t          parse_errors() const { return parse_errors_; }

    /// Consume the found-block rising edge (returns true once per edge).
    bool take_found_block_edge();

    /// The exact HELLO emission order: the Touch's SUB burst, then our two
    /// extra block subscriptions, then `REQ systemInfo`. Exposed for tests and
    /// documentation. (cmd, param) pairs in wire order.
    static const std::vector<std::pair<BapCommand, std::string>>& hello_sequence();

    // ---- Pure helpers (static, testable) --------------------------------
    /// NMEA-0183 XOR over the body string.
    static uint8_t nmea_xor(const std::string& body);
    /// Parse a full `$...*XX` line (terminator already stripped) into a frame.
    /// Returns false on framing error / bad checksum / unknown command.
    static bool parse_line(const std::string& line, BapFrame& out);

private:
    void enter_hello(uint64_t now);
    void emit_hello(uint64_t now);
    void enter_link_down(uint64_t now);
    void set_state(LinkState s);

    void handle_line(const std::string& line);
    void dispatch(const BapFrame& f);
    void note_res(uint64_t now);          ///< Liveness bookkeeping on any RES.
    void handle_res(const std::string& param, const std::string& value);

    WriteFn       write_;
    BapHostConfig cfg_;
    MinerState    miner_;
    LinkState     state_ = LinkState::Boot;

    // RX line assembly (from `$` to terminator, terminator excluded).
    std::string rx_;
    bool        in_frame_ = false;

    // Timing.
    uint64_t now_              = 0;
    bool     have_boot_       = false;
    uint64_t boot_millis_     = 0;
    uint64_t last_activity_   = 0;  ///< max(last hello emit, last RES).
    uint64_t last_hello_ms_   = 0;
    uint64_t parse_errors_    = 0;
};

}  // namespace dcent_raven
