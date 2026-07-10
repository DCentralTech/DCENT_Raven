# MDR-2 … MDR-6 — DCENT_Raven mesh-board pre-capture decisions (Track B B0)

Part of the [[project_2026_07_06_xpack_v02_raven_mesh_campaign]]. The electrical detail lives in
`hardware/DESIGN_FREEZE.md`; this file formalizes the campaign-level decisions that govern the
schematic capture (B1) + layout (B2). MDR-1 (the FFC blocker) is separate.

## MDR-2 — Adopt DESIGN_FREEZE as the electrical baseline (+ deltas)

Adopt `hardware/DESIGN_FREEZE.md` VERBATIM: SX1262 on the FSPI IOMUX quartet (SCK12/MOSI11/MISO13/
NSS10; BUSY14/DIO1-9/NRST8; RF switch RXEN21/TXEN47); BAP UART TX17/RX18 crossover-by-net; strap table
(GPIO0 BOOT only; 35/36/37 forbidden-NC on N16R8; 19/20 USB; 43/44 debug); bulk 10 µF+100 nF at the
E22, ≥100 µF board bulk near the radio, EN RC. Pins mirrored in `hardware/pinmap.yaml`.

**Deltas vs the raven DESIGN_FREEZE:** (a) input is 12 V (ExpansionPack J6) OR 5 V (Bitaxe header) →
the wide-input buck must be ≥16 V-in rated regardless (never an LDO); (b) drop the OLED — GPIO4/5
become a DNP Qwiic land or NC; (c) keep WS2812 GPIO48 + USER btn GPIO6.

## MDR-3 — Dual-host connector strategy

v1 board = **FFC J1 primary** (JUSHUO AFC01-S08FCA-00, LCSC C262657) for the ExpansionPack v0.2 BAP
FFC, **plus a DNP 1×5 2.54 mm THT header J2** paralleled on `VBAP_IN` / `GND` / `BAP_ACC_TX` /
`BAP_ACC_RX` for the Bitaxe/dcent-axe J4 header (uses the first four pins). Populate-EXACTLY-ONE is
enforced by a `variants/*.csv` + the ported `check_input_variant.py`. The wide-input buck makes both
+5 V and +12 V valid on `VBAP_IN`. **No merged dual-footprint land** (DESIGN_FREEZE G0 forbids it
without an EE pass).

## MDR-4 — Power budget (largely closes raven G-PWR for the ExpansionPack host)

Worked module draw ≈ 0.6 A @3.3 V ≈ **0.19 A @12 V** at ~88 % buck efficiency, vs the ExpansionPack
F2 (Bourns MF-MSMF150/24X-2, C78695) **1.00 A hold @60 °C → ~5× margin**. Residuals: (a) **hot-plug
inrush** into the module's ≥100 µF bulk through the F2 PPTC → cap the 12 V-side bulk ≤22 µF, put the
big bulk behind the buck's soft-start, bench scope-shot at first article; (b) the **Bitaxe 5 V header
sustained-current budget stays OPEN** (raven G-PWR) — it blocks only the `bitaxe-tht` variant claim,
not the FFC v1.

## MDR-5 — Region variants (one PCBA)

The E22-900M22S covers 850–930 MHz → **one PCBA serves both bands**; region = firmware + antenna +
label, not PCB. `us-915` default (FCC modular-grant path, antenna ≤3 dBi, "Contains FCC ID:
2ALPH-E22900M22S" label). `eu-868` = identical PCBA but needs its **own CE-RED / EN 300 220 file**
(NOT inherited) + firmware duty-cycle. **`ca` = NO SKU** (no ISED grant; UNIVERSAL_BOM_LOCK §4.2).
Record the **FCC co-location** question as an open cert item: the WROOM-1U 2.4 GHz Wi-Fi is a SECOND
transmitter — review the modular-grant co-location condition before ship.

## MDR-6 — Firmware = Rust `$DCM` (supersedes raven's Meshtastic-first plan) — SHIPPED

The module runs the **custom `$DCM` DCENT-mesh stack** (`dcentaxe-lora` — committed + host-tested +
esp-app-built) with a `dcent-bap-host` Rust BAP initiator (a 1:1 port of raven's C++ BapHost, which
becomes the *spec*, not discarded). **Meshtastic interop is a feature-gated Phase-2 follow-up**
(`docs/MESHTASTIC_INTEROP.md` in dcent-mesh). This supersedes `docs/MCU_MESH_DECISION.md`'s
Meshtastic-first choice for THIS product; a future decision may fold raven + the DCENT_axe radio, but
not implicitly. The module firmware is **already committed** (W1.1 + W1.2-1.8, host-verified) — only
the NEEDS-NETLIST-LOCK pins wait on B1.

---

**Open gates carried into B1/B2:** MDR-1 (FFC cable mapping — external ref/bench); G-RF (E22 TCXO
control voltage, bench); G-PWR-Bitaxe (5 V header budget); F2 inrush scope-shot; EU CE-RED file; FCC
co-location. All are on the H3-style bless sheet (B4) before any fab order.
