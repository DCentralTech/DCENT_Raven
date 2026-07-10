# MDR-1 — FFC connector truth + module J1 pad map (Track B BLOCKER)

**Status: OPEN — resolution plan fixed; the accessory-side cable mapping is pending an external
reference or a bench measurement (see §4). Do NOT capture the Raven J1 nets until this closes.**

Part of the [[project_2026_07_06_xpack_v02_raven_mesh_campaign]]. This is the #1 blocker for the
DCENT_Raven mesh-board schematic capture (Track B B1): getting the module's BAP FFC pad→signal map
right, or a wrong-guess mate silently crosses UART↔GND or swaps TX/RX.

## 1. The contradiction (why this is a trap)

The DCENT Expansion Pack **J6** BAP FFC (frozen in `dcent-expansion-pack/docs/V0.2_HARDWARE_PLAN.md`
Block 2 + `MESH_MODULE.md`) is, on the BRIDGE side:

| J6 pad | net |
|--------|-----|
| 1, 2 | NC |
| 3 | `/BAP_TT_RX` (bridge RX ← accessory TX) |
| 4 | `/BAP_TT_TX` (bridge TX → accessory RX) |
| 5, 6 | `/GND` |
| 7, 8 | `/+12V_BAP` (fused) |

An 8-pin 0.5 mm FFC mates pad **N ↔ pad (9−N)** (pad-order reversal). Under that reversal the
accessory-side connector would carry UART on pads **5/6** and +12 V on pads **1/2**.

BUT raven's own `hardware/DESIGN_FREEZE.md` records the turbo-touch *accessory* FFC as
**p1/2 = V+, p3/4 = UART, p5/6 = GND, p7/8 = NC** — which implies UART on the accessory's **middle**
pads, NOT 5/6. **The power/NC ends agree; the middle four (UART vs GND) contradict.** Raven's own open
item G0-a ("GT pin5-vs-6 TX-vs-RX inferred") flags the DESIGN_FREEZE map as the suspect one.

This is the classic FFC pad-order-reversal trap. It must be resolved by EXTRACTION, not inference,
before any Raven J1 net is drawn.

## 2. What is CONFIRMED

- The **bridge J6 pad→net** table above is authoritative (from the committed ExpansionPack v0.2
  schematic; F1-era board is on branch `v0.2`). Re-extract at capture time via the KiCad automation
  `get_net_connections` (path-explicit / read-only / safe) on `/BAP_TT_RX`, `/BAP_TT_TX`, `/GND`,
  `/+12V_BAP` to reconfirm which J6 pad each touches.
- Connector part at BOTH ends: **JUSHUO AFC01-S08FCA-00, LCSC C262657** (8P 0.5 mm flip-lock ZIF).
- The module must carry a **wide-input buck** (12 V from J6 pins 7/8, or 5 V on a Bitaxe header) —
  never an LDO. F2 (the fused +12 V leg) is Bourns MF-MSMF150/24X-2 (C78695), ~1.0 A hold @60 °C;
  the module's worked draw ≈ 0.19 A @12 V → ~5× margin (MDR-4).

## 3. Resolution plan (do these IN ORDER at capture time)

1. Extract the **turbo-touch accessory-side** connector pad→net from the upstream `bitaxeorg/turbo-touch`
   KiCad (grep its `.kicad_pcb` s-expr) OR bench-measure a physical Turbo Touch + FFC with a meter.
   (The upstream KiCad is **NOT vendored in this repo** as of 2026-07-06 — this is the external
   dependency that keeps MDR-1 open.)
2. Determine the **FFC cable type** (Type A same-side vs Type B opposite-side contacts) the
   ExpansionPack tether assumes — `ENCLOSURE_SPEC §5` fixes C262657 both ends but not the cable type;
   if undocumented, MDR-1 fixes it and it becomes a BOM line.
3. Emit the module **J1 pad→signal table** (3 columns: module J1 pad / cable conductor / J6 pad+net)
   such that, after the fixed cable, module-TX lands on `/BAP_TT_TX` (J6.4) and module-RX on
   `/BAP_TT_RX` (J6.3), +12 V on J6.7/8, GND on J6.5/6. Every row justified by extraction, not
   inference. Flag the losing document (DESIGN_FREEZE J1 map vs J6) for correction.

## 4. Fail-safe (LOAD-BEARING regardless of resolution)

Whatever the mapping, the module's BAP UART pins get **series 220 Ω–1 kΩ** so a wrong-guess mate
(UART↔GND swap) is **non-destructive** — the power and NC ends are symmetric-safe by construction, and
the series-R bounds the fault current if TX/RX land on GND. A `check_ffc_mirror.py` gate (Track B B3)
must parse BOTH the raven J1 and the live ExpansionPack J6 and assert pad N ↔ pad (9−N) role-equality
(fail-closed; UNKNOWN if either board file is missing) so the reversal can never regress silently.

## 5. Firmware alignment (already shipped)

The module firmware's provisional BAP pins (`dcent-raven/firmware/dcent-raven/src/bap_task.rs`,
committed) are TX GPIO17 / RX GPIO18 with a `// NEEDS-NETLIST-LOCK` marker — they lock against the J1
map this MDR produces. No firmware change is needed until MDR-1 closes.
