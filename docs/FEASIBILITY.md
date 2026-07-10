# DCENT_Raven — Feasibility Investigation

**Question:** Can we use the Bitaxe BAP interface to connect a PCB we design with
an SX1262 LoRa radio, to enable mesh networking on the Bitaxe?

**Verdict:** **Yes — as a co-processor accessory, not a direct-attached radio.**
The BAP port is a UART link; the SX1262 is an SPI radio; they cannot be wired
together directly. DCENT_Raven puts an MCU between them — the radio hangs off the
MCU's SPI, and the MCU bridges to the Bitaxe over BAP. This is the same
architecture the Bitaxe Turbo Touch screen already uses.

---

## 1. What the BAP interface actually is

Confirmed from upstream source (the ESP-Miner BAP source and
DCENT's `dcentaxe-bap` port):

| Property | Value |
|----------|-------|
| Bus | `UART_NUM_2`, 115200 baud, 8N1, no flow control |
| Mining-side pins | TX `GPIO39`, RX `GPIO40` (Kconfig `GPIO_BAP_TX`/`GPIO_BAP_RX` defaults) |
| Accessory-side pins (GT Touch) | RX `GPIO6`, TX `GPIO16` |
| Framing | NMEA-style ASCII `$BAP,<CMD>,<PARAM>,<VALUE>*<XOR>\r\n`, 256-byte max |
| Header carries | UART TX, UART RX, GND, and power (the Touch is fully powered through it) |
| Roles | Accessory = **Host/initiator** (REQ/SUB/SET); Bitaxe = **Device/responder** (RES/ACK/STA) |

BAP is, electrically, **two logic-level UART wires plus power and ground.** That
is the entire physical interface. There is no SPI, no I²C, no GPIO breakout on it.

## 2. Why the SX1262 cannot attach directly

The Semtech SX1262 is a **4-wire SPI** device with several mandatory control lines:

- SPI: `NSS` (chip-select), `SCK`, `MOSI`, `MISO`
- `BUSY` (radio-busy handshake — must be polled before every command)
- `DIO1` (primary IRQ — TxDone/RxDone/timeout)
- `NRST` (reset)
- usually `DIO2` (RF T/R switch control) and `DIO3` (TCXO supply/enable)

That is ~7–9 digital signals with strict timing and an interrupt. You **cannot
synthesize an SPI master + interrupt handling out of two async UART pins**, and
the SX1262 has **no UART mode**. So "plug an SX1262 board into the BAP connector"
is physically impossible — the bus that's there isn't the bus the chip needs.

## 3. Why not host the mesh on the Bitaxe's own ESP32?

The Bitaxe's mining ESP32-S3 is the other theoretical place to put the radio
(tapping free GPIOs, not BAP). Rejected for v1:

- **RAM.** DCENT_axe's own notes budget ~300 KB usable and say "cut swarm if RAM
  tight." A full Meshtastic/Reticulum stack (LoRa MAC + routing + protobufs +
  crypto) on top of the mining firmware is a poor fit.
- **Pins.** The mining ESP32 already spends GPIO on the ASIC UART, power/thermal
  I²C, the BAP UART, LED, button. SPI + 4 control lines for the radio would fight
  for them, and they're not on the accessory connector anyway.
- **Coupling.** It welds the radio to a specific board respin instead of being a
  bolt-on accessory that works across Bitaxe variants.
- **The user asked specifically about the BAP interface** — which is UART — so the
  co-processor design is the on-target answer.

The entire point of BAP is to **offload accessories to a co-processor.** The Touch
screen is an ESP32-S3 accessory, not a panel on the miner's MCU. DCENT_Raven
occupies the same slot, swapping LCD+touch for SX1262+mesh.

## 4. The design that works

```
   Bitaxe (ESP32-S3)              DCENT_Raven accessory
  ┌──────────────────┐          ┌──────────────────────────┐
  │  mining firmware │   UART   │  ESP32-S3                │  SPI   ┌─────────┐
  │  BAP = DEVICE /  │◄────────►│  BAP = HOST/initiator    │◄──────►│ SX1262  │──📡
  │       responder  │ 115200   │  + Meshtastic firmware   │ +IRQ   │  LoRa   │
  │  GPIO39/40       │  8N1     │  + DCENT_Raven module    │ +ctrl  └─────────┘
  └──────────────────┘          └──────────────────────────┘
        header power ───────────► local 3V3 reg + bulk cap (TX bursts)
```

DCENT_Raven (as the BAP **Host**):
- `REQ systemInfo` + `SUB hashrate, temperature, power, shares, best_difficulty,
  block_height, found_block, …` → maps that telemetry into mesh messages.
- optional `SET frequency / asic_voltage / fan_speed / pool` ← from owner-authed
  mesh commands.
- in parallel, runs as a normal Meshtastic node (relays mesh traffic, phone app
  pairs to it, channels/encryption all standard).

## 5. What you actually get (stated honestly)

This does **not** turn the Bitaxe's own ESP32 into a mesh node — the miner stays a
passive BAP telemetry source/sink. What ships is **"a Bitaxe whose status and
controls are bridged onto a LoRa mesh"**:

- Off-grid monitoring (hashrate/temp/power/shares/best-diff/block-height) with no
  internet.
- **Block-found alert** — BAP's `found_block`/`show_new_block` params → instant
  high-priority "you solved a block!" mesh broadcast. Near-free, very marketable.
- Miner-offline / overtemp alerts (BAP link loss or threshold cross → mesh alert).
- Opt-in remote control (retune/curtail/repool) from anywhere on the mesh.
- General Meshtastic relay/repeater function.

This maps directly onto existing `dcent-mesh` concepts ("Mining Site LoRa
Monitor", "Off-Grid Mining Monitor") and is a *cleaner* product than the "BitAxe
Mesh combo board" idea because it's an accessory, not a custom mining-board respin.

## 6. Caveats to engineer around

1. **Board-variant availability.** Only Bitaxe variants that break out the BAP
   header (Gamma 601/602, Touch, GT-801) can host it. DCENT's own notes flag a
   `GPIO40 conflict on Max/Ultra`. Confirm the target board exposes the connector.
2. **Power.** SX1262 at +22 dBm draws ~120 mA on the PA (~150 mA module peak). The
   open question DCENT already has on the Touch ("does the header source enough
   current for the LCD backlight?") applies. Put a **local 3V3 regulator + bulk
   cap** on the accessory so TX spikes don't sag the miner rail.
3. **Logic level.** Bitaxe UART is 3.3 V; the accessory MCU I/O must be 3.3 V
   (ESP32-S3 fine).
4. **Security.** BAP is **plaintext, unauthenticated** (DCENT's PFD-28). Anything
   on the wire can `SET frequency/pool`. If the mesh side can trigger SETs
   remotely, that's a remote miner-control attack surface → SETs are **off by
   default**, gated behind owner/admin auth (Meshtastic admin messages are
   PKI-signed). Monitor-only is the safe default.
5. **Fixed vocabulary.** BAP reads predefined telemetry and sets a fixed param
   set. It is not a general data pipe *into* the miner — fine for monitor/control,
   not for pushing arbitrary mesh payloads into the Bitaxe.
6. **Connector confirmation.** Exact BAP header part, pin-1, and current budget
   must be confirmed against the target board (reference `bitaxeorg/turbo-touch`
   KiCad).

## 7. Conclusion

Feasible and a clean architectural fit, with one non-negotiable: **DCENT_Raven
needs its own MCU; the BAP port cannot drive the SX1262 directly.** It is, in
effect, a Turbo-Touch-class smart accessory with a radio instead of a screen.
Decisions and build path: `MCU_MESH_DECISION.md`, `HARDWARE.md`,
`FIRMWARE_SPEC.md`.
</content>
