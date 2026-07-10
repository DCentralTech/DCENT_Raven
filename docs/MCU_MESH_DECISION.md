# DCENT_Raven — MCU + Mesh-Stack Decision

**Decision:** **ESP32-S3** microcontroller running **Meshtastic firmware** with a
custom **DCENT_Raven module** that bridges BAP telemetry into the mesh.
nRF52840 is reserved for a future battery/solar variant; a Rust/Reticulum path is
documented as an alternate for a closed Bitcoin-only mesh.

---

## 1. MCU selection

The accessory is **always mains/USB-powered** (it rides on a miner that burns
15–40 W), so ultra-low sleep current — the usual reason to pick nRF52840 for
Meshtastic — is **not** a priority here. That reshuffles the trade-offs.

| MCU | Pros for DCENT_Raven | Cons | Verdict |
|-----|----------------------|------|---------|
| **ESP32-S3** | Same supply chain as Bitaxe (D-Central already stocks + has toolchain); mature first-class Meshtastic target; ample RAM/flash (PSRAM) for mesh+BAP; native USB for flashing/console; WiFi/BLE for optional local config + phone pairing | Higher idle power (irrelevant here) | **CHOSEN (v1)** |
| nRF52840 | Best-in-class low sleep current; Meshtastic gold standard for battery/solar; used by `dcent-mesh` Solar node | BLE-only (no WiFi config web UI); different toolchain; low-power advantage wasted on a mains accessory | **Future battery/solar variant** |
| ESP32-C6 | Cheap, RISC-V, used by DCENT Expansion Pack; 802.15.4/Thread | Newer/less-proven Meshtastic support; less RAM headroom than S3 | Fallback only |
| RP2040 | Cheap | No native wireless; weak Meshtastic story; needs external everything | Rejected |

**Why ESP32-S3 wins for this product specifically:** supply-chain reuse with the
Bitaxe, the most mature Meshtastic ESP32 target, enough headroom to run the full
mesh stack *and* the BAP host comfortably, native USB, and optional WiFi that lets
us offer a local config page without a phone. Keep the BAP-bridge logic
MCU-portable so the nRF52840 solar variant is a recompile, not a rewrite.

**Frozen part: ESP32-S3-WROOM-1U-N16R8** (16 MB flash, 8 MB **octal** PSRAM, U =
external-antenna footprint so the module's 2.4 GHz antenna doesn't fight the LoRa
antenna). PSRAM eases the Meshtastic build. Note: octal PSRAM (R8) **consumes
GPIO35/36/37** — the Phase-1 pin-mux avoids them (`hardware/DESIGN_FREEZE.md`). A
`-N8R2` (quad PSRAM, frees those pins) is a *cost-down only if PSRAM headroom
allows* — it would change the reserved-pin set, so do not swap it in without
re-running the pin-mux. v1 is locked to **N16R8**.

## 2. Mesh-stack selection

| Stack | Pros | Cons | Verdict |
|-------|------|------|---------|
| **Meshtastic** (C++/PlatformIO, GPL-3.0, 7k★, 47k Discord, 100+ HW variants) | Instant interop with the entire existing mesh; channels + PKI encryption + admin messages; phone apps for free; module plugin system (Serial/Telemetry modules) to model our BAP bridge on; matches `dcent-mesh` direction | C++ (D-Central is Rust-first); large-ish build | **CHOSEN (v1)** |
| Reticulum / RNode (markqvist) | Powerful crypto networking; RNode = clean "radio modem driven by a host" model | Smaller ecosystem; less plug-and-play for end users | Alternate (Reticulum-native variant) |
| Custom Rust (lora-rs / embassy + RadioLib-port) | Max control; fits D-Central Rust ethos; can reuse `dcentaxe-bap` directly | Reimplements MAC/routing; **zero interop**; large effort | Only for a closed D-Central-only mesh |

**Why Meshtastic wins:** the entire value of mesh is the *network effect* — being
able to reach any other Meshtastic node, use the phone apps, and inherit the
encryption/channel model. Reinventing that in Rust throws away the one thing that
makes the product useful. We write a thin **DCENT_Raven module** (model it on
Meshtastic's existing **Serial** and **Telemetry** modules) that:
1. owns a UART as the **BAP host** to the Bitaxe,
2. parses RES into a `MinerState`,
3. emits periodic mining telemetry + event-driven `found_block`/alert packets,
4. accepts owner-authed control commands and translates them to BAP `SET`/`CMD`.

This is consistent with the `dcent-mesh` mission (Meshtastic-based, with Bitcoin
relay via btcmesh/Darkwire) — DCENT_Raven becomes a Meshtastic node that *also*
speaks Bitaxe.

## 3. Language note (Rust vs C++)

D-Central is Rust-first and already has `dcentaxe-bap` (Rust). But Meshtastic is
C++. Resolution:

- The **mesh firmware is Meshtastic C++** — do not fight the upstream.
- The **BAP host is implemented as a Meshtastic C++ module**, using
  `dcentaxe-bap`'s protocol as the *authoritative reference* (wire format, XOR
  checksum, command/param enums, the RES param-name asymmetry). The framing is
  trivial enough that a faithful C++ port is low-risk; pin it with host unit tests
  mirroring `dcentaxe-bap`'s.
- If a future **closed Bitcoin-only mesh** is desired, the Rust + Reticulum path
  reuses `dcentaxe-bap` directly. Keep the protocol/state-machine logic isolated
  from the radio so either backend can drive it.

## 4. Decision summary

- **MCU:** ESP32-S3-WROOM-1U (PSRAM). Future low-power variant: nRF52840.
- **Mesh:** Meshtastic firmware + custom DCENT_Raven (BAP-bridge) module.
- **Protocol reuse:** the DCENT_axe BAP crate as the BAP reference.
- **Region default:** 915 MHz (Canada/US ISM); 868 MHz EU build variant.
</content>
