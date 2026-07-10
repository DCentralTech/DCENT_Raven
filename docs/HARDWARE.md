# DCENT_Raven — Hardware: Block Diagram + BOM

**Form factor:** small accessory PCB that mates with the **Bitaxe BAP header** and
carries an ESP32-S3 + SX1262 LoRa radio + external antenna. Powered from the BAP
header (with local regulation), flashed/serviced over USB-C.

> ⚠️ **Pre-fab discipline (inherited from `dcent-expansion-pack` ):** every
> automated DRC/ERC gate can pass while a pad sits on no net or a part is wired
> backwards. A human EE pin→net + directional/analog review is **mandatory**
> before any fab order.

---

## 1. Block diagram

```
                         ┌───────────────────────────── DCENT_Raven PCB ─────────────────────────────┐
   Bitaxe BAP header     │                                                                            │
   ┌───────────────┐     │  ┌────────────┐    SPI (NSS/SCK/MOSI/MISO)   ┌──────────────┐              │
   │ V+  ●─────────┼─────┼─►│ 3V3 LDO/   │    + BUSY,DIO1,NRST,         │  SX1262      │── RF ──┐      │
   │ GND ●─────────┼─────┼─►│ buck +     │      DIO2(RFsw),DIO3(TCXO)   │  LoRa radio  │        │      │
   │ TX  ●──(3V3)──┼─────┼─►│ bulk caps  │     ┌───────────────────────►│  (module:    │   ┌────▼───┐  │
   │ RX  ●◄─(3V3)──┼─────┼──┤            │     │                        │  E22-900M22S)│   │ π-match│  │
   └───────────────┘     │  └─────┬──────┘     │                        └──────────────┘   │/ on-mod│  │
                         │        │ 3V3        │                                            └───┬────┘  │
                         │   ┌────▼────────────┴───┐  UART (BAP host)                           │       │
                         │   │   ESP32-S3-WROOM-1U  │◄───── TX/RX cross to header ──────────────┘  ┌────▼──┐
                         │   │   (16MB / 8MB PSRAM) │                                               │ U.FL/ │
                         │   └──┬───────┬───────┬───┘                                               │ SMA   │──📡
                         │      │ I2C   │ GPIO  │ USB                                               └───────┘
                         │  ┌───▼──┐ ┌──▼───┐ ┌─▼────┐                                                       │
                         │  │SSD1306│ │BOOT/ │ │USB-C │  (native S3 USB: flash + serial console)             │
                         │  │ OLED  │ │USER  │ │+ESD  │                                                       │
                         │  │(opt.) │ │+RST  │ └──────┘                                                       │
                         │  └───────┘ │WS2812│                                                                │
                         │            │(opt.)│                                                                │
                         │            └──────┘                                                                │
                         └────────────────────────────────────────────────────────────────────────────────-─┘
```

## 2. Bill of materials (rough, v1 — module radio path)

| # | Designator | Part | Notes | ~Cost (USD) |
|---|-----------|------|-------|-------------|
| 1 | U1 | **ESP32-S3-WROOM-1U-N16R8** (FROZEN — octal PSRAM forbids GPIO35/36/37; do not swap to `-N8R2` without re-running the pin-mux) | MCU; 16 MB flash, 8 MB PSRAM; U = ext-antenna footprint (module BLE/WiFi antenna via U.FL, kept clear of LoRa) | 3.50 |
| 2 | U2 | **SX1262 LoRa module — Ebyte E22-900M22S** (or NiceRF LoRa1262) | +22 dBm, 915 MHz, pre-matched + shielded; SPI; easier compliance than discrete | 6.00 |
| 3 | U3 | **AP2112K-3.3** (or TLV75533) LDO, 600 mA | 3V3 from header V+; if header is >5.5 V use a buck (MP2315) instead | 0.15 |
| 4 | U4 | SSD1306 0.96" OLED (I²C) | **optional** — message/status display | 1.50 |
| 5 | J1 | BAP header mate | **CONFIRM against target board** (turbo-touch KiCad); pins V+/GND/TX/RX | 0.20 |
| 6 | J2 | USB-C receptacle | native ESP32-S3 USB: flashing + console | 0.20 |
| 7 | J3 | **U.FL/IPEX or SMA** RF connector | external LoRa antenna (no chip antenna — range needs a real antenna) | 0.30 |
| 8 | D1 | USB ESD array (USBLC6-2SC6) | USB-C D+/D- protection | 0.10 |
| 9 | D2 | RF ESD (ESD on antenna line, optional) | antenna-port protection | 0.10 |
| 10 | SW1 | Tactile button (USER/SEND) + RST | canned-message send / pairing / reset | 0.10 |
| 11 | LED1 | WS2812B (or simple LED) | **optional** status RGB | 0.10 |
| 12 | C-bulk | 100 µF + 10 µF + 0.1 µF decoupling | **bulk cap sized for SX1262 TX burst** (~120 mA PA) | 0.20 |
| 13 | misc | resistors/caps/strapping, EN/BOOT pulls, antenna line 0402s | — | 0.40 |
|   |  |  | **Approx. BOM total** | **~$13** |

Retail positioning (per `dcent-mesh` line): **$39–59** as a Bitaxe accessory.

### Discrete-radio alternate (v2 cost-down)
Replace the module with a **discrete SX1262 + 32 MHz TCXO + DCXO + π/L matching +
RF shield can**. Saves ~$2–3/board but adds RF layout + a compliance test burden.
Defer to v2 once the module version is proven.

## 3. Power budget & rail design

- SX1262 PA at +22 dBm: ~120 mA burst on TX; module peak ~150 mA. ESP32-S3 with
  WiFi can spike to ~300–500 mA; with WiFi **off** (mesh-only) it's ~80–120 mA.
- Worst-case concurrent (S3 WiFi + LoRa TX) ~0.5 A @ 3V3. Size the LDO/buck and
  the BAP-header tap for this, **or** keep WiFi off during LoRa TX (firmware
  airtime coordination) to stay within a smaller budget.
- **Open item:** measure the BAP header's available current on the *target* Bitaxe
  board. The Turbo Touch (LCD + backlight) is a heavier load and is powered from
  the same header, which is encouraging, but it's unconfirmed for our board.
  Fallback: a secondary power input (USB-C or a small JST to the Bitaxe 5 V) if
  the header can't source TX bursts cleanly. Always include the local bulk cap.

## 4. RF / antenna / regulatory

- **Region:** 915 MHz default (Canada/US ISM, ISED/FCC Part 15); 868 MHz EU build
  variant; 433 MHz where applicable. Pick the **module variant per region** — do
  not try to cover all bands on one matching network.
- **Antenna:** external via U.FL or SMA; spec a 915 MHz λ/4 or dipole. Keep the
  ESP32-S3 module's 2.4 GHz antenna (WiFi/BLE) and the LoRa antenna physically
  separated; the WROOM-1U routes its own to a U.FL so they don't couple.
- **Duty cycle:** respect LoRa airtime/dwell limits; Meshtastic's region presets
  enforce this. Telemetry cadence (see firmware spec) must be minutes, not
  seconds.
- **Compliance:** using a pre-certified radio module (E22/LoRa1262) materially
  reduces the intentional-radiator test burden vs a discrete design.

## 5. Connector to the Bitaxe — the must-confirm item

The exact BAP header (part, pinout, pin-1 orientation, current rating) differs by
Bitaxe board (Gamma 601/602 vs GT-801) and is **not yet confirmed in-repo**.
Before routing J1:
1. Pull `bitaxeorg/turbo-touch` (KiCad + STEP) and `bitaxeorg/bitaxeGamma` /
   `bitaxeorg/BitaxeGT` to read the actual header footprint + net names.
2. Confirm V+ rail voltage and current budget.
3. Confirm TX/RX **cross-over** (accessory TX → miner RX).
4. Mechanical: ensure the accessory + antenna clears the Bitaxe fan/heatsink and
   any enclosure.

## 6. KiCad project layout (to be generated via the KiCad automation)

```
hardware/
  dcent-raven.kicad_pro
  dcent-raven.kicad_sch        # hierarchical: power / mcu / radio / connectors / ux
  dcent-raven.kicad_pcb
  dcent-raven.kicad_sym        # any custom symbols (BAP header, module)
  dcent-raven.pretty/          # custom footprints (E22 module, BAP header)
  bom/                         # JLCPCB BOM + CPL
  gerbers/
  scripts/                     # DRC/ERC + structural guards (mirror expansion-pack)
```
</content>
