# DCENT_Raven — Hardware DESIGN FREEZE (Build-Plan Phase 1, Gate G1)

**Status:** Design-intent freeze for schematic capture. This is the committed pin-mux + power
+ net-intent the Phase-2 KiCad schematic MUST implement. **Gate-green is necessary but NOT
sufficient** — every item here still requires a human/agent EE pin→net + directional/analog pass
before fab (the `dcent-expansion-pack` lesson). See §6 OPEN ITEMS / GATES.

**Target MCU:** ESP32-S3-WROOM-1U-N16R8 (16 MB flash, **8 MB octal PSRAM** — load-bearing: octal
PSRAM forbids GPIO35/36/37). External-antenna ("1U") module so its 2.4 GHz WiFi/BLE U.FL is kept
clear of the LoRa antenna.

**Target radio:** SX1262 as the **Ebyte E22-900M22S** pre-matched module (v1). +22 dBm @ 915 MHz,
on-module TCXO + RF match + antenna RF switch. Driven over SPI **by this board's own MCU only —
never off the BAP UART** (the project's ONE load-bearing architectural fact).

**Sources backing this freeze:** ESP32-S3-WROOM-1/1U datasheet + ESP32-S3 HW design guidelines
(strapping/USB/flash/PSRAM pin constraints); Semtech SX1261/2 datasheet Rev 1.2; Ebyte
E22-900M22S User Manual v1.20; `bitaxeorg/turbo-touch`, `BitaxeGT`, `bitaxeGamma` KiCad schematics;
the ESP-Miner BAP source, the DCENT_axe BAP crate, and the DCENT_ExpansionPack
BAP protocol doc.

---

## 1. FINAL PIN-MUX TABLE (FROZEN)

### 1.1 Reserved / forbidden pins (do NOT assign signals here)

These are honored by the assignment below. Source: ESP32-S3 datasheet + HW design guidelines.

| GPIO(s) | Class | Constraint | Disposition |
|---|---|---|---|
| GPIO26–32 | In-package QSPI flash | Not bonded out on WROOM-1U | Unavailable |
| GPIO33, GPIO34 | Octal flash/PSRAM (SPIIO4/5) | Not bonded out | Unavailable |
| **GPIO35, GPIO36, GPIO37** | **Octal PSRAM (R8)** | Consumed by OPI PSRAM on N16R8; on-pad TRAP | **Forbidden — no-connect** |
| GPIO19, GPIO20 | Native USB D−/D+ | USB-Serial-JTAG | **Reserved for USB-C only** |
| GPIO0 | Strapping — boot mode (weak pull-UP) | low-at-reset = download | **BOOT button to GND only**, no live signal |
| GPIO3 | Strapping — JTAG sel (floating) | reset-time bias changes JTAG | Leave unused |
| GPIO45 | Strapping — VDD_SPI (weak pull-DOWN) | pull-up = 1.8 V → **flash brownout** | Leave unused, no pull-up |
| GPIO46 | Strapping — boot/ROM-msg (weak pull-DOWN) | reset-time bias | Leave unused, no pull-up |
| GPIO43/44 | UART0 console (U0TXD/U0RXD) | ROM log + UART flash fallback | Keep free (soft reserve) |

### 1.2 Assigned signals (all from the strapping/USB/flash/PSRAM-free safe set)

| Sheet | Function | Signal | Dir (MCU view) | **GPIO** | Rationale / constraint |
|---|---|---|---|---|---|
| radio | SX1262 SPI | **SCK** | OUT | **GPIO12** | FSPI IOMUX quartet (10–13) → fastest SPI, no GPIO-matrix penalty |
| radio | SX1262 SPI | **MOSI** | OUT | **GPIO11** | FSPID |
| radio | SX1262 SPI | **MISO** | IN | **GPIO13** | FSPIQ |
| radio | SX1262 SPI | **NSS** (CS) | OUT | **GPIO10** | FSPICS0; active-low |
| radio | SX1262 ctrl | **BUSY** | IN | **GPIO14** | Must poll low before each SPI cmd (mandatory on SX126x) |
| radio | SX1262 ctrl | **DIO1** (IRQ) | IN (interrupt) | **GPIO9** | RTC/wake-capable → can wake S3 from light sleep on RX |
| radio | SX1262 ctrl | **NRST** | OUT (open-drain pref.) | **GPIO8** | Active-low reset; NOT a strapping pin |
| radio | E22 RF switch | **RXEN** | OUT | **GPIO21** | E22 pin 6, active-high (see §1.3 RF-switch note) |
| radio | E22 RF switch | **TXEN** | OUT | **GPIO47** | E22 pin 7, active-high (see §1.3) |
| mcu/conn | BAP UART (host) | **TX** (→ miner RX) | OUT | **GPIO17** | UART2 115200 8N1; matrix-routed; **crossover** — see §1.4 |
| mcu/conn | BAP UART (host) | **RX** (← miner TX) | IN | **GPIO18** | crossover — see §1.4 |
| ux | I²C OLED | **SDA** | I/O | **GPIO4** | SSD1306, optional; plain GPIO |
| ux | I²C OLED | **SCL** | OUT | **GPIO5** | |
| ux | USER button | **BTN** | IN | **GPIO6** | Dedicated non-strapping input; pull-up + tact to GND |
| ux | WS2812 RGB | **DIN** | OUT | **GPIO48** | Conventional S3 RGB pin, RMT-capable, free on R8 |
| sys | BOOT | BOOT | — | **GPIO0** | BOOT button to GND only |
| sys | Reset | EN/CHIP_PU | — | **EN** | RST button + 10 kΩ pull-up + 1 µF RC |
| sys | USB | D− / D+ | — | **GPIO19 / GPIO20** | Native USB-C only |

**Conflict check:** none. Every assigned GPIO is in the documented safe set
(1,2,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,21,38,39,40,41,42,47,48). No signal lands on a
strapping pin (0/3/45/46), USB (19/20), flash (26–34), or octal-PSRAM (35/36/37). 13 GPIOs used,
≥11 safe pads still free.

### 1.3 RF-switch (RXEN/TXEN) — design decision FROZEN

The E22-900M22S exposes **RXEN (pin 6)** and **TXEN (pin 7)** as two *separate* active-high inputs.
The SX1262's `SetDio2AsRfSwitchCtrl` only produces a "high-in-TX" line (good for TXEN) — there is no
complementary RX line from a single DIO. **FROZEN choice: drive BOTH RXEN (GPIO21) and TXEN (GPIO47)
from MCU GPIOs** (deterministic; = RadioLib `setRfSwitchPins(rxEn, txEn)` / Meshtastic E22 profile).
Costs 2 GPIOs (abundant here). The "DIO2→TXEN jumper, save 1 GPIO" alternative is rejected for v1 to
keep firmware bring-up unambiguous; a DNP jumper land MAY be added at layout for v2 evaluation.

E22 on-module / DO-NOT-WIRE: 32 MHz TCXO (still firmware-configured via `SetDIO3AsTcxoCtrl`),
XTA/XTB, RF π-match, antenna RF-switch silicon, and all chip rails (VDD_IN, VBAT_IO, VR_PA, VREG,
DCC_SW). Exposed pins to wire = SPI + BUSY + DIO1 + NRST + RXEN + TXEN + VCC + GND + ANT.

### 1.4 BAP UART crossover — FROZEN, do not "straighten"

BAP is UART-only (`UART_NUM_2`, 115200 8N1, no flow control). Mining-side pins (confirmed,
`bap_uart.c` Kconfig defaults): **miner TX = GPIO39, miner RX = GPIO40**. DCENT_Raven is the BAP
**Host/initiator**. The cross is done by net assignment (the same physical wire is
"accessory-TX / miner-RX"):

- Accessory **TX GPIO17 → header pin that is the miner's RX (miner GPIO40)**
- Accessory **RX GPIO18 ← header pin that is the miner's TX (miner GPIO39)**

Net names on the connectors sheet: `BAP_ACC_TX` (Raven TX → miner RX) and `BAP_ACC_RX`
(Raven RX ← miner TX). 3.3 V logic both sides; no level-shift. Host treats no-RES-for-12000 ms as
link-down and re-SUBs (firmware concern, noted for completeness).

---

## 2. POWER TREE (FROZEN intent)

### 2.1 Input rail — the GT vs Gamma split drives a BUCK, not the LDO

BAP-header V+ **differs by Bitaxe board**: **GT-801 = 12 V** (header taps the board's 12 V input),
**Gamma 601 = 5 V** (5 V barrel-jack system). The proven accessory reference (turbo-touch) accepts
"VBUS or BAP_PWR (5 V or 12 V), BAP_PWR takes precedent" → feeds a 3.3 V buck.

**FROZEN decision: regulate with a wide-input BUCK (e.g. MP2315 / TPS562201-class, Vin to ≥16 V),
NOT the AP2112K LDO.** Rationale: an LDO dropping 12 V→3.3 V at ~0.2 A would dissipate ~1.7 W
(thermally unacceptable on a small accessory); a buck handles 5–12 V input efficiently. The
AP2112K-3.3 LDO remains acceptable **only** for a GT-12V-excluded / 5 V-only variant — not the
universal board. Output rail = clean **3.3 V** (hard requirement: SX1262 needs VBAT ≥ 3.3 V to reach
+22 dBm; below ~3.3 V the PA plateaus lower — do NOT regulate to 3.0 V).

Reverse/over-volt protection on V+ in (the header can present 12 V): series input protection +
input TVS sized > 12 V clamp; confirm at schematic.

### 2.2 Bulk-cap sizing — justified by the SX1262 +22 dBm TX burst

Confirmed TX current: **SX1262 IDDTX = 118 mA typ @ +22 dBm** (datasheet Table 3-6); E22 module
**119 mA typ** (no external PA on the "22S" variant → no large PA inrush). RX ~6.8 mA, sleep
sub-mA. The burst is modest in magnitude but switches on/off per packet — the bulk must hold the
rail above the 3.3 V +22 dBm threshold during the burst.

**FROZEN decoupling/bulk:**
- At E22 VCC pin: **10 µF + 100 nF (X7R, 0402/0603)** local.
- On the 3.3 V rail (board bulk): **≥100 µF** (MLCC or low-ESR electrolytic), placed close to the
  radio.
- At the ESP32-S3 module 3V3: **10 µF + 0.1 µF**.
- Optional **~200 Ω series resistors** on SPI/control lines to the radio if trace runs are
  non-trivial (E22 manual flags long/dirty SPI as a top BER cause); keep SPI short.

### 2.3 Regulator current budget

- Radio alone: ~130 mA headroom (119 mA TX + margin).
- ESP32-S3: mesh-only / WiFi-off ~80–120 mA; **WiFi-on bursts 300–500 mA**.
- Worst-case concurrent (WiFi-TX + LoRa-TX) ≈ **0.5–0.6 A @ 3.3 V**.
- **FROZEN:** buck sized for ≥0.6 A continuous with margin. Firmware airtime coordination
  (WiFi off during LoRa TX) is the documented mitigation if the chosen buck or the header tap is
  marginal — but the buck itself must NOT be the limit at 0.6 A. (A 600 mA-class LDO would be
  marginal here — another reason the buck is chosen.)

### 2.4 Header current-budget — OPEN ITEM (carried, see G-PWR)

No PTC/fuse value or sustained-current rating is in any Bitaxe schematic. The turbo-touch (LCD +
backlight off BAP_PWR) is an encouraging heavier-load precedent but is not documented numerically.
**Must confirm the target board's header can source the 119 mA TX burst + ESP32-S3 cleanly before
relying on the header alone.** Fallback retained: secondary USB-C / JST-to-5 V aux input + the local
bulk cap above. (The "fused +12 V" note in `dcent-expansion-pack/docs/BAP_PROTOCOL.md` is D-Central's
own connector design, not the Bitaxe header — do not cite it as the Bitaxe budget.)

---

## 3. NET-INTENT BY SCHEMATIC SHEET

Hierarchical schematic: **power / mcu / radio / connectors / ux**.

### power sheet
- `VBAP_IN` (header V+, 5–12 V) → input protection (series + TVS > 12 V) → **BUCK** → `+3V3`.
- `+3V3` distributes to mcu, radio, ux. Board bulk ≥100 µF + per-rail decoupling on `+3V3`.
- `GND` single net, stitched (radio has many GND pins — flood + via-stitch under the module).
- Power flags: `+3V3` (PWR_OUT of buck), `VBAP_IN` (PWR_IN from connector), `GND`.

### mcu sheet
- ESP32-S3-WROOM-1U-N16R8. `+3V3` + 10 µF/0.1 µF. EN = 10 kΩ pull-up + 1 µF + RST button to GND.
- GPIO0 = 10 kΩ pull-up + BOOT button to GND. GPIO45/46/3 left unused (no pulls). GPIO35/36/37 NC.
- Brings out: SPI (GPIO10/11/12/13), radio ctrl (GPIO8/9/14), RF-switch (GPIO21/47), BAP UART
  (GPIO17/18), I²C (GPIO4/5), BTN (GPIO6), WS2812 (GPIO48), USB (GPIO19/20).
- Keep UART0 (GPIO43/44) test-point accessible as a flash fallback.

### radio sheet
- E22-900M22S. `+3V3` + 10 µF/100 nF at VCC. SPI NSS/SCK/MOSI/MISO + BUSY + DIO1 + NRST to mcu nets.
- RXEN (E22 p6) ← `RF_RXEN` (GPIO21); TXEN (E22 p7) ← `RF_TXEN` (GPIO47). Optional ~200 Ω series on
  control/SPI lines. ANT (E22 p21, 50 Ω) → §connectors RF.
- Firmware-config note (not a net): `SetDIO3AsTcxoCtrl` mandatory or RF is dead; TCXO voltage is an
  OPEN ITEM (likely 1.8 V per community E22 profiles, unconfirmed from Ebyte primary source).

### connectors sheet
- **J1 BAP header — adopt the turbo-touch reference: 8-pin 0.5 mm FFC, JUSHUO AFC01-S08FCA-00
  (LCSC C262657), footprint `bitaxe:FPC-SMD_P0.50-8P_FGS-XJ-H2.0`.** Pin map (turbo-touch, the
  proven GT mate): p1/p2 = V+ (BAP_PWR), p3 = accessory TX, p4 = accessory RX, p5/p6 = GND,
  p7/p8 = NC for GT-UART use (these are I²C on the GT side). **FFC mates with pad-order reversal**
  (pad N ↔ pad 9−N) — electrical reversal confirmed; mechanical cable contact-side + pin-1 keying is
  an OPEN ITEM. Wire: `VBAP_IN` ← p1/p2, `GND` ← p5/p6, `BAP_ACC_TX`(GPIO17) → p3,
  `BAP_ACC_RX`(GPIO18) ← p4.
- **Gamma (6-pin 2.54 mm THT, J4: p1=5V p2=GND p5=TX p6=RX) is a SEPARATE optional variant**, not
  the v1 board. Do not merge the two footprints onto one universal land without an EE pass.
- **J2 USB-C** receptacle: D−/D+ → GPIO19/20; 5.1 kΩ CC1/CC2 pulldowns (sink); USBLC6-2SC6 ESD on
  D±. Native S3 USB-Serial-JTAG → auto-download/reset, NO DTR/RTS transistor pair needed.
- **J3 RF** U.FL/IPEX (or SMA) → external 915 MHz λ/4 / dipole. 50 Ω controlled-impedance ANT trace,
  short. Optional low-capacitance RF ESD (D2) — must not detune 915 MHz.

### ux sheet
- SSD1306 OLED (I²C, optional): SDA GPIO4 / SCL GPIO5 + pull-ups (typ 4.7 kΩ); `+3V3`.
- USER button (GPIO6, pull-up + tact to GND). WS2812B (GPIO48, DIN; 100 nF local; optional).

---

## 4. RF / REGULATORY INTENT (carried from HARDWARE.md, frozen)

- 915 MHz default (Canada/US ISM, ISED RSS-247 / FCC Part 15.247); order the 868/915 E22 variant and
  operate 902–928 MHz. Respect LoRa dwell-time / duty-cycle — telemetry cadence in minutes.
- Pre-certified module (E22) materially cuts the intentional-radiator test burden vs. discrete.
- Layout: antenna at board edge, clear of metal/enclosure; no HF digital/RF/power traces under the
  module; physically separate the LoRa antenna from the WROOM-1U's own 2.4 GHz U.FL (the "1U"
  external-antenna part was chosen for exactly this).
- Discrete SX1262 (v2 cost-down) decoupling/match values are an OPEN ITEM (datasheet reference-design
  tables did not extract cleanly) — pull the Semtech reference design before any v2 discrete layout.

---

## 5. FROZEN DECISIONS SUMMARY (one-glance)

| Item | Frozen choice |
|---|---|
| MCU | ESP32-S3-WROOM-1U-N16R8 (octal PSRAM → 35/36/37 forbidden) |
| Radio | E22-900M22S module (SX1262), SPI to MCU only |
| SPI pins | SCK12 / MOSI11 / MISO13 / NSS10 (FSPI IOMUX) |
| Radio ctrl | BUSY14 / DIO1-9 / NRST8 |
| RF switch | RXEN21 + TXEN47, both GPIO-driven (no DIO2 jumper for v1) |
| BAP UART | TX17 / RX18, **crossover** to miner RX40 / TX39 |
| I²C OLED | SDA4 / SCL5 | 
| Button / LED | BTN6 / WS2812 DIN48 |
| USB | native GPIO19/20 (USB-C only) |
| Regulator | wide-input **BUCK** 5–12 V → 3.3 V (NOT the AP2112K LDO on the universal board) |
| Output rail | 3.3 V (≥3.3 V hard req for +22 dBm) |
| Bulk | 10 µF+100 nF at radio VCC, ≥100 µF board, 10 µF+0.1 µF at MCU |
| J1 connector | turbo-touch 8-pin 0.5 mm FFC AFC01-S08FCA-00 (GT mate); Gamma 2.54 mm = separate variant |

---

## 6. OPEN ITEMS / GATES

**Gate G1 (this freeze) is green for schematic-intent IF the EE panel signs off §1–§3.
Gate-green is necessary but NOT sufficient** — the items below must be closed by a human EE before
Phase-3 PCB fab. None of the automated DRC/ERC/structural guards can catch them.

### G0 — BAP connector confirmation (was the #1 hardware blocker)
**Status: substantially CONFIRMED from vendor KiCad, with mechanical residuals.**
- ✅ GT-801 = 8-pin 0.5 mm FFC, AFC01-S08FCA-00 (LCSC C262657); V+ = 12 V; turbo-touch is the
  copy-able mate (connector + pinout + FFC reversal).
- ✅ TX/RX crossover direction confirmed (accessory TX → miner RX).
- ⚠️ **OPEN G0-a:** GT pin5-vs-6 (TX-vs-RX) and pin7-vs-8 (SDA-vs-SCL) are *inferred* from the
  turbo-touch UART correspondence, not directly label-traced through the GT ESP series components.
  Confirm pin-by-pin against `BitaxeGT/ESP32.kicad_sch` netlist or a physical PCB.
- ⚠️ **OPEN G0-b:** FFC cable contact-side type (A same-side vs B opposite-side) and pad-1
  keying/orientation — read from the `.kicad_pcb` footprint or a physical board so silk pin-1 lines
  up. Electrical reversal is established; the mechanical cable spec is not.
- ⚠️ **OPEN G0-c:** Gamma J4 pins 3/4 signal identity + Gamma 602-vs-601 header (repo has 601 only).
  Only blocks the optional Gamma variant, not the v1 GT board.
- ⚠️ **OPEN G0-d:** GT FFC `H2.0` body height — confirm mechanical clearance vs Bitaxe fan/heatsink.

### G-PWR — header current budget (carried, UNCONFIRMED)
No fuse/PTC/current rating in any schematic. Measure/confirm the target board's BAP header can source
the 119 mA TX burst + ESP32-S3 cleanly before relying on the header alone. Fallback (USB-C / JST aux
+ local bulk) is retained in the design. **Blocks "header-only powered" claim.**

### G-RF — radio firmware/board residuals
- ⚠️ **TCXO voltage** for `SetDIO3AsTcxoCtrl` on the E22 not stated by Ebyte; community uses 1.8 V.
  Wrong value = dead RF. Confirm on bench at bring-up (firmware, not a board net — but verify before
  claiming RF works).
- (Design-frozen, not open) RXEN/TXEN both-GPIO chosen; DNP DIO2→TXEN jumper land optional at layout.

### G-V2 — discrete SX1262 path (deferred)
Per-rail decoupling, DC-DC inductor, 915 MHz π/L match values for a discrete SX1262 — pull the
Semtech reference design before any v2 layout. Does not affect v1 module board.

### Variant / part residual
MCU_MESH_DECISION.md says "WROOM-1" in one place vs "WROOM-1U-N16R8" in the BOM. **This freeze pins
N16R8 (octal PSRAM, ext-antenna 1U).** If the project ever drops to -N8R2/-N16R2 (quad/no-octal
PSRAM), GPIO35/36/37 become usable and the pin-mux can be revisited — but confirm the exact ordering
code before fab.

---

**Required human EE pass before fab (not satisfiable by gates):** pin→net audit of §1 against the
WROOM-1U pin table PDF; directional/analog review of the buck + input protection; RF-layout review
(50 Ω ANT, keep-outs, antenna separation); resolution of G0-a/b, G-PWR, and G-RF. Do not order a
board on gate-green alone (the no-net-pad / reversed-FET lesson).
