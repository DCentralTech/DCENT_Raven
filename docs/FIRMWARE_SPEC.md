# DCENT_Raven — Firmware Spec (BAP host + mesh bridge)

**Form:** a custom **Meshtastic module** on ESP32-S3 (see `MCU_MESH_DECISION.md`).
The module owns a UART as the **BAP Host/initiator** to the Bitaxe, maintains a
`MinerState`, and bridges it to the mesh — telemetry out, owner-authed control in.

> Protocol authority: the DCENT_axe BAP crate
> (framing, XOR checksum, command/param enums, RES param-name asymmetry). That
> crate is the *responder* side; DCENT_Raven is the *host* side — same wire format,
> inverse direction. Mirror its host unit tests.

---

## 1. Roles & link model

- DCENT_Raven = BAP **Host** (the Turbo Touch's role): sends `REQ`/`SUB`/`UNSUB`/
  `SET`, parses `RES`/`ACK`/`ERR`/`STA`/`CMD`.
- Bitaxe = BAP **Device/responder**: parses our frames, replies `RES`, and
  re-emits each subscribed `RES` every **3000 ms**.
- **Liveness:** if no `RES` arrives for ~**12000 ms**, treat the link as down,
  mark the miner offline (mesh alert), and re-issue the full SUB burst on
  recovery. (Mirrors the BAP-GT-TOUCH 12 s disconnect threshold.)

## 2. BAP-host state machine

```
        ┌────────────┐  power-on
        │  BOOT      │  init UART (115200 8N1), init radio, join mesh
        └─────┬──────┘
              │ wait ~7 s (BAP startup grace, mirrors Touch)
        ┌─────▼──────┐
        │  HELLO     │  send REQ systemInfo  +  SUB burst (order below)
        └─────┬──────┘
              │ first RES received
        ┌─────▼──────┐   RES (any) ───► update MinerState, feed 12 s watchdog
        │  LINKED    │   3 s/RES pump keeps watchdog fed
        │ (steady)   │   periodic mesh telemetry (duty-cycle limited)
        │            │   event RES (found_block / threshold) ─► mesh broadcast
        │            │   owner-authed mesh cmd ─► SET/CMD to Bitaxe
        └─────┬──────┘
              │ no RES for 12 s
        ┌─────▼──────┐
        │  LINK_DOWN │  miner-offline mesh alert; retry HELLO on RES return
        └────────────┘
```

**SUB burst order** (match BAP-GT-TOUCH for max compatibility, then add ours):
`hashrate, temperature, power, fan_speed, shares, best_difficulty, wifi,
block_height` → then `SUB found_block`, `SUB show_new_block` → then
`REQ systemInfo`.

## 3. RES parsing → `MinerState`

Handle the **param-name asymmetry** when parsing (the RES param names differ from
the SUB names):

| SUB param | RES param name(s) parsed | Into `MinerState` |
|-----------|--------------------------|-------------------|
| `temperature` | `chipTemp` (+ `vrTemp`) | `chip_temp_c`, `vr_temp_c` |
| `wifi` | `wifi_ssid`, `wifi_password`, `wifi_rssi`, `wifi_ip` | `wifi_*` (do **not** re-broadcast password) |
| `power` | `power` | `power_w` |
| `hashrate` | `hashrate` | `hashrate` |
| `fan_speed` | `fan_speed` | `fan_pct` |
| `shares` | `shares` (`acc/rej`) | `shares_accepted`, `shares_rejected` |
| `best_difficulty` | `best_difficulty` | `best_diff` |
| `block_height` | `block_height` | `block_height` |
| `voltage` | `voltage` | `voltage_v` |
| `found_block` / `show_new_block` | (event) | `found_block` flag/edge |
| `systemInfo` (REQ) | `deviceModel,asicModel,pool,poolPort,poolUser` | node display name + labels |

## 4. Telemetry → mesh mapping

- **Identity:** set the Meshtastic node long-name from `systemInfo`
  (`deviceModel`/`asicModel`) so the miner shows up as e.g. `Raven·Gamma-601`.
- **Periodic telemetry:** a compact packet (custom portnum or Meshtastic Telemetry
  envelope) every **N minutes** (default 15; configurable 5–60). Fields: hashrate,
  chip_temp, power, shares acc/rej, best_diff, block_height, link_state.
  **Never** at the 3 s RES rate — that would blow the LoRa duty cycle.
- **Event-driven (high priority, immediate):**
  - `found_block` edge → `🎉 BLOCK FOUND — <node> @ height <h>, best <diff>` —
    highest priority, optional ACK-requested.
  - Overtemp (chip_temp > threshold) → alert.
  - Hashrate collapse to 0 while LINKED, or LINK_DOWN → "miner offline/stalled".
- **Rate limiting:** coalesce + back off so alerts respect airtime; one alert per
  episode, not per RES.

## 5. Mesh → miner control (fail-closed, owner-gated)

- **Default: monitor-only.** No mesh message can change the miner until owner auth
  is configured and proven.
- **Auth:** use Meshtastic **admin messages** (PKI-signed) or a pre-shared owner
  key on a private admin channel. A plain text-channel command is **rejected** for
  any state-changing op.
- **Allowed authed commands** → translated to BAP:
  - `stop`/`start` → `SET fan_speed`/pause semantics or `CMD` (within BAP's
    vocabulary; if BAP can't truly stop hashing, surface that honestly).
  - `freq <mhz>` → `SET frequency`.
  - `voltage <mv>` → `SET asic_voltage` (clamp to safe range before sending).
  - `pool <url> <user>` → `SET ssid`-style pool change (validate).
- **Safety clamps:** mirror the miner's own safety envelope — never forward a
  voltage/frequency outside documented safe bounds even if requested. Log every
  authed control action.
- **Why this matters:** BAP is plaintext/unauthenticated on the wire, so the
  *trust boundary* is the mesh auth layer, not BAP. Getting this wrong turns a
  monitoring accessory into a remote miner-bricking surface.

## 6. Config & UX

- **Config:** Meshtastic module config (region, telemetry interval, alert
  thresholds, control-enabled flag, owner key) — exposed via the Meshtastic phone
  app + (optional) a local WiFi page on the ESP32-S3.
- **OLED (optional):** rotate miner status / last mesh message / signal (RSSI/SNR).
- **Button:** short = send canned status to mesh; long = pairing/identify; very
  long = factory reset (Meshtastic standard).

## 7. Honesty / proof ladder (do not regress)

Use evidence-gated states, never optimistic defaults:
`radio-init → mesh-joined → BAP-linked (RES seen) → telemetry-sent →
message-delivered (ACK)`. "Mining/online" claims require a fresh `RES` within the
12 s window; a stale `MinerState` must render as "stale/unknown", not last-good.

## 8. Firmware repo layout

```
firmware/
  meshtastic/                 # pinned Meshtastic upstream (submodule or vendored)
  modules/dcent_raven/        # our module
    BapHost.{cpp,h}           # UART host state machine + RES parser
    MinerState.{cpp,h}
    RavenTelemetryModule.cpp  # periodic + event mesh emission
    RavenControlModule.cpp    # owner-authed mesh→BAP control
    config.h
  test/host/                  # host unit tests mirroring dcentaxe-bap
  platformio.ini              # esp32-s3 env(s), region build flags
```

---

## 9. Implementation status (Track C W1 — 2026-07-06)

> **v1 is a Rust firmware on the custom `$DCM` mesh, not the C++/Meshtastic plan of §8.**
> The module reuses the DCENT_axe LoRa mesh crate (`mesh`/`auth`/`relay`/`duty`/`sx1262`) for
> the SX1262 + `$DCM` stack and `dcent-bap-host` for the BAP initiator, so §8's Meshtastic layout is
> a possible *future* interop path (feature-gated `meshtastic-interop` stub), not the shipped code.
> Live rungs are operator/hardware-gated — this is code-side only, no live unit was contacted.

**Firmware crates** (`firmware/`): `dcent-bap-host` (BAP initiator, host-pure) · `dcent-raven`
(esp-idf binary) · `dcent-raven-core` (host-test harness that `#[path]`-re-includes the binary's PURE
modules — the `dcentaxe`↔`dcentaxe-core` pattern). Modules: `config` (W1.2) · `bap_task`+`shared`
(W1.3) · `mesh_task`+`mesh_sched` (W1.4) · `commands` (W1.5) · `status_led`+`provisioning` (W1.6) ·
`main` (glue). Factory helper: `tools/raven_provision.py`.

**Proof ladder (evidence-gated — never an optimistic label):**
`host-tested → app-built → radio-init → BAP-linked → beacon TX → beacon RX by 2nd node → relay proven`.
- ✅ **host-tested** — 38 (`dcent-bap-host`) + 40 (`dcent-raven-core`) = 78 host tests green
  (`cargo +stable test … --target x86_64-pc-windows-msvc`); fmt clean; clippy clean
  (`-D warnings -A clippy::all -D clippy::correctness`); `raven_provision.py` 12 tests green.
  Pinned invariants: stale-telemetry beacon **suppression**, BLK-immediate + IDN-every-10 cadence,
  every beacon **duty-gated**, an **unauthenticated/replayed command never mutates NVS or state**,
  no optimistic solid-green LED, owner-key masked-never-logged, `en=1;region=;beacon_s=` grammar
  (reject unknown region / clamp `[60,3600]` / forward-compat), TH/s→GH/s ×1000.
- ⏳ **app-built** — `cargo +esp build --release -p dcent-raven` (`CARGO_TARGET_DIR=C:/btm`);
  esp-idf-sys / ESP-IDF v5.4 toolchain-gated. NOT a substitute for the host gate.
- ⛔ **radio-init / BAP-linked / beacon TX / RX-by-2nd-node / relay** — hardware-gated (need 1–3 boards).

**NEEDS-NETLIST-LOCK (pins are PROVISIONAL, `hardware/DESIGN_FREEZE.md`):** BAP UART TX GPIO17 / RX
GPIO18 (miner-RX40 / TX39 crossover); SX1262 SPI SCK12 / MOSI11 / MISO13 / NSS10; BUSY14 / DIO1-9 /
NRST8; RF switch RXEN21 / TXEN47; WS2812 DIN48; TCXO on-module via DIO3. Every occurrence in
`bap_task.rs` / `mesh_task.rs` / `main.rs` carries a `NEEDS-NETLIST-LOCK` marker. A human EE pin→net
pass against the real KiCad netlist is required before any board relies on them (gate-green is
necessary but NOT sufficient — the `dcent-expansion-pack` lesson).
