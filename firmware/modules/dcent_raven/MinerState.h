// SPDX-License-Identifier: GPL-3.0-or-later
//
// DCENT_Raven — MinerState
//
// Typed snapshot of a Bitaxe's state as seen by the DCENT_Raven BAP *host*.
// Populated by BapHost from inbound `RES` frames (and the `REQ systemInfo`
// reply). Portable C++17 — no ESP-IDF / Arduino / Meshtastic dependency.
// Phase 6 maps these fields onto mesh telemetry / alert packets.
//
// Provenance of every field is the upstream Bitaxe responder, confirmed from:
//   the upstream ESP-Miner source  (RES emitters)
//   the upstream ESP-Miner source      (REQ replies)
// and the DCENT_axe BAP responder port.

#pragma once

#include <cstdint>
#include <string>

namespace dcent_raven {

/// BAP-host link liveness, used as the honesty/proof ladder
/// (radio-init -> mesh-joined -> BAP-linked -> ...). Mining/online claims
/// require `Linked` AND a fresh RES inside the 12 s window (see
/// MinerState::res_is_fresh); a stale snapshot must render "stale/unknown",
/// never last-good.
enum class LinkState {
    Boot,      ///< Powered, UART up, still inside the ~7 s startup grace.
    Hello,     ///< SUB burst + REQ systemInfo sent; awaiting the first RES.
    Linked,    ///< At least one RES seen; the 3 s RES pump is feeding the watchdog.
    LinkDown,  ///< No RES for >= link_timeout_ms (default 12 s). Miner offline/stalled.
};

inline const char* to_string(LinkState s) {
    switch (s) {
        case LinkState::Boot:     return "boot";
        case LinkState::Hello:    return "hello";
        case LinkState::Linked:   return "linked";
        case LinkState::LinkDown: return "link_down";
    }
    return "unknown";
}

struct MinerState {
    // ---- Telemetry (from subscription RES frames) -----------------------
    /// `RES hashrate` (`%.2f`, GH/s). Source: SYSTEM_MODULE.current_hashrate.
    double   hashrate       = 0.0;
    /// `RES chipTemp` (`%f`, deg C). Asymmetry: SUB `temperature` -> this name.
    double   chip_temp_c    = 0.0;
    /// `RES vrTemp` (`%f`, deg C). Second frame from SUB `temperature`.
    double   vr_temp_c      = 0.0;
    /// `RES power` (`%.2f`, watts).
    double   power_w        = 0.0;
    /// `RES fan_speed` (`%d`).
    ///
    /// CAVEAT (load-bearing dual-unit, confirmed bap_subscription.c:297): the
    /// Bitaxe emits **fan RPM** in this RES, even though a `SET fan_speed` takes
    /// a 0-100 **percent**. We store the raw RES integer here under the
    /// spec field name `fan_pct`. Do NOT treat it as a percentage when it came
    /// from a RES, and do NOT echo it back as a SET value. OPEN ITEM: confirm
    /// against a physical Turbo Touch whether to surface it as RPM on the mesh.
    int      fan_pct        = 0;
    /// `RES shares` is one frame `"%llu/%llu"` (accepted/rejected, slash-sep).
    uint64_t shares_accepted = 0;
    uint64_t shares_rejected = 0;
    /// `RES best_difficulty` (`%s`) — already a pre-formatted string e.g. "1.05k".
    std::string best_diff;
    /// `RES block_height` (`%d`).
    int64_t  block_height   = 0;
    /// `RES voltage` (`%.2f`, volts).
    double   voltage_v      = 0.0;
    /// `RES wifi_rssi` (`%d`, int8). -128 == not connected (upstream sentinel).
    int      wifi_rssi      = -128;
    /// `RES wifi_ssid` / `RES wifi_ip` (`%s`). From SUB `wifi`.
    std::string wifi_ssid;
    std::string wifi_ip;
    // NOTE: `RES wifi_password` is intentionally NOT stored here and must never
    // be re-broadcast to the mesh. BapHost counts it for liveness then drops it.

    // ---- Identity (from REQ systemInfo, 5-frame reply) ------------------
    std::string device_model;   ///< `RES deviceModel` (%s)
    std::string asic_model;     ///< `RES asicModel`   (%s)
    std::string pool;           ///< `RES pool`        (%s)
    uint32_t    pool_port = 0;  ///< `RES poolPort`    (%u)
    std::string pool_user;      ///< `RES poolUser`    (%s)

    // ---- Found-block event ----------------------------------------------
    /// Latched current value of `found_block` / `block_found` (!= 0).
    bool found_block      = false;
    /// Rising-edge flag set when found_block transitions 0 -> non-0. Consumed
    /// (and cleared) by BapHost::take_found_block_edge(); Phase 6 maps the edge
    /// to a high-priority mesh broadcast.
    bool found_block_edge = false;

    // ---- AP / provisioning ----------------------------------------------
    /// True once a `CMD,mode,ap_mode` or an `ERR ...,ap_mode_*` is seen — the
    /// Bitaxe is unprovisioned and rejects REQ/SUB. Surface "miner not
    /// provisioned", do not interpret zero telemetry as "stalled".
    bool ap_mode = false;

    // ---- Link bookkeeping ------------------------------------------------
    LinkState link            = LinkState::Boot;
    /// Monotonic millis() of the most recent RES (any param). 0 == none yet.
    uint64_t  last_res_millis = 0;
    /// True once any RES has ever been parsed.
    bool      any_res_seen    = false;

    /// Evidence-gated freshness: a RES was seen within `window_ms` of `now`.
    /// Use this (not `link == Linked` alone) before claiming live telemetry.
    bool res_is_fresh(uint64_t now, uint64_t window_ms) const {
        return any_res_seen && (now - last_res_millis) < window_ms;
    }
};

}  // namespace dcent_raven
