# Report: 555 LED Blinker – LibrePCB MCP blind test

(This replaces an earlier `report.md` from a previous session in which the MCP server was not connected.)

## 1. Summary

The whole brief was completed through the MCP tools.

- **Library:** I created a new local library "My Parts" (description "Parts for the 555 tutorial", depends on LibrePCB Base). It contains:
  - symbol `NE555`
  - component `NE555`
  - device `NE555 DIP-8` (package DIP762W55P254L965H533Q8, part NE555P / Texas Instruments)

  All three passed the library check with "no issues".
- **Project:** `555_Blinker/555 Blinker.lpp`, inside the working directory. It has an A4 landscape frame, all 9 parts with their values, VCC/GND supply symbols, and a visible `TIMING` net label.
- **Board:** 40 × 30 mm, 2 layers, default design rules. All parts are placed and all non-GND nets are routed (top + bottom). There are GND planes on both layers.
- **Final status:**
  - **ERC:** 0 messages.
  - **DRC (full):** 0 messages.
  - **Unrouted:** 0 air wires (`board_status`: `complete: true`).
- **Production data:** `555_Blinker/output/v1/` contains:
  - Gerber (copper, mask, paste, silkscreen, outline) and PTH/NPTH Excellon files
  - BOM CSV and pick&place CSVs (top and bottom)
  - Schematic PDF (shows U1 = NE555P, and TIMING) and Assembly PDF
  - `555_Blinker_v1.zip` and `555_Blinker_v1.lppz`

  The project was saved after the default output jobs were added.
- `parts_info`: NE555P (TI) is active, availability "excellent".

## 2. Task compliance table

| Step | Status | Reason |
|---|---|---|
| 1.1 Symbol NE555 | met | `symbol_create` in "My Parts": 8 pins on the 2.54 grid, body (−7.62, 7.62)–(7.62, −7.62), category Timers/Oscillators, description "555 timer IC". VCC/RESET/TRIG/THR on the left, DIS/OUT/CV/GND on the right. The tool places name/value above/below the body. Check: no issues. |
| 1.2 Component NE555 | met | Prefix U, default value `{{MPN or DEVICE}}`, same category, 8 signals named like the pins. I also set roles: VCC/GND power, TRIG/THR/RESET input, OUT output, DIS open-drain. Check: no issues. |
| 1.3 Device NE555 DIP-8 | met | Package DIP762W55P254L965H533Q8, pinout exactly as in the brief (verified with `library_get`), part NE555P / Texas Instruments. Check: no issues. |
| 2.1 Project | met | "555 Blinker" with sheet "Main" and board "default", created in `./555_Blinker/`. |
| 2.2 A4 landscape frame | met | `project_create` adds it automatically (border 277 × 190 mm). |
| 2.3 Parts + supply symbols | met | Values: 1kΩ, 47kΩ, 470Ω, 10μF, 10nF, 100nF, red, NE555P. VCC/GND supply symbols are used. J1 uses VCC/GND net labels, because two supply symbols on adjacent pins overlapped. |
| 2.4 Connections | met | `netlist_get` matches the brief exactly (net names DIS, CV, OUT, LED_A for the free nets). |
| 2.5 TIMING visible | met | Net labels "TIMING" at U1 TRIG and THR. |
| 2.6 ERC | met | 0 messages; project saved. |
| 3.1 2 layers, default rules | met | `inner_layers` 0; design rules/DRC settings untouched (defaults). |
| 3.2 Outline 40 × 30 | met | Set by `project_create(board_size=[40,30])`; confirmed by `board_setup`. |
| 3.3 Place 9 parts / footprints | met | Footprints as specified: hand soldering; Horizontal 10.16mm Compact; default; Density Level B; Vertical. J1 at the left edge, LED1 at the right edge, C3 next to pin 8. R1/R2/C1/C2 around pins 2/5/6/7. |
| 3.4 Route non-GND nets | met | All routed with 0.5 mm traces; no vias needed. |
| 3.5 GND planes both layers | met | Two full-board GND planes (thermal). The SMD GND pads (C2.2, C3.2) connect through the top plane, and the board reports no air wires, so no extra vias were needed. |
| 3.6 DRC | met | Full DRC: 0 messages. |
| 4 Production data | met | All files listed in the summary are in `output/v1/`. |

## 3. Placement and routing approach

- **U1 rotated 180°** at (20, 14). This puts:
  - VCC (pin 8), DIS, THR and CV on the left side, facing J1, R1/R2, C2 and C3;
  - OUT (pin 3) on the right side, facing R3 and LED1.
- **Other parts:**
  - J1 at (3, 15) on the left edge.
  - C3 (0805) at (12.5, 10.19), 1.9 mm from pin 8.
  - C2 just above pin 5 (CV).
  - R2 and R1 horizontal above U1 (y = 24.5 and 28). R1 is rotated 180° so the DIS pads of R1 and R2 are on the same side.
  - C1 below U1.
  - R3 vertical at x = 31.
  - LED1 at (36, 15) near the right edge.
- **Top layer:**
  - VCC: J1 → down x = 8 → y = 8.2 → U1.8, plus the C3 stub. Then on along y = 8.2 → up x = 27.5 to R1.1, with a T-junction from RESET (pin 4).
  - DIS: R1.2 → R2.1 → down x = 13 → pin 7.
  - CV: C2.1 → pin 5.
  - LED_A: R3.2 → LED1.A.
- **Bottom layer:**
  - TIMING: a spine at x = 20 between the DIP pad rows, from R2.2 down to C1+, with branches to pin 6 (THR) and pin 2 (TRIG).
  - OUT: pin 3 → R3.1, crossing VCC on the other layer.
- **Planes:** GND planes on top and bottom over the whole outline.
- **Silkscreen:** I moved name/value texts by hand (`edit` with `device`) so they don't overlap other parts or run past the board edge. They now sit inside the resistor bodies and inside the DIP body, next to the capacitors, and below the LED.

## 4. Tool gaps

1. **No way to add a supply symbol or label to a pin that is already wired.**
   - **Tried:** `schematic_connect` with `{"net":"VCC","pins":["U1.VCC"],"style":"supply"}` after U1.VCC had been wired to U1.RESET.
   - **Result:** it returned success, but nothing was added. Labels requested for R2.1 and R2.2 (already wired) were also silently skipped.
   - **Missing:** an option to attach a label or supply symbol to an existing net segment.
   - **Impact:** I needed a manual workaround (see §5).
2. **Schematic net segments cannot be updated, and remove + add in one call fails.**
   - **Tried:** `edit` with `update` of a netsegment, which returned "Unsupported item type 'netsegment'". Then `remove` + `add` in one call, which returned "There are lines from multiple net segments connected to the pin…". The docs say remove is applied first only on boards.
   - **Impact:** a change needs two undo steps, and the schematic is briefly inconsistent between them.
3. **No "auto-place texts" helper on the board.**
   - **Problem:** default name/value texts overlapped neighbours or sat outside the outline: "red" beyond x = 40, and R1's value at y = 29.95 and upside-down. The DRC did not report any of this.
   - **Impact:** 7 manual `edit` calls with full stroke_text S-expressions. A `board_place` option, or a `texts` parameter (position/rotation/align per name/value), would help.
4. **`board_place` reports no courtyard for packages without a courtyard polygon** (radial capacitor C1). It reports only the pad bbox, so overlap warnings cannot cover the 5 mm body. I had to reason about the body circle myself.
5. **Approving ERC/DRC messages is not possible** (documented). It wasn't needed here.

## 5. Workarounds used and their downsides

1. **Stray supply symbols:** I cleaned them up with ~26 single `undo` steps (see bug 1), checking `next_undo` and rendering in between. This was tedious and risky, because it could easily undo too far.
2. **VCC/RESET at U1:**
   - I wired the two pins together in a separate call first, then added the supply symbols in another call (the same call conflicts).
   - For a visible VCC label, I removed the segment with `edit` and re-added it with a `label` in a second `edit` call.
   - Downside: two undo steps and hand-written S-expressions.
3. **J1:** I used net labels "VCC"/"GND" instead of supply symbols, because supply symbols on pins 2.54 mm apart, pointing the same way, overlap. Downside: different style from the rest of the sheet.
4. **R2/C1 connection:** the wire between R2 and C1 carries TIMING, but has no label on it. The label request for R2.2 was skipped silently. The name is visible at U1, which meets the brief.

## 6. Bugs or confusing tool behaviour

1. **A failed `schematic_connect` is not atomic: it leaves orphan supply symbols and nets behind.**
   - **Call:** `schematic_connect` with VCC supply on `["J1.1","U1.VCC","R1.1","C3.1"]` plus `{"net":"VCC","pins":["U1.RESET","U1.VCC"],"style":"wire"}`.
   - **Response:** `LibrePCB error in SchematicEditor.edit: Command failed: There are lines from multiple net segments connected to the pin "VCC" of component "U1" (NE555).`
   - **What was left behind:** all the supply symbols of that call stayed on the sheet, unconnected. The same happened on a second failed call (`… pin "2" of component "R1"`).
   - **Later sign:** the next successful call reported 23 ERC errors such as `Unconnected component signal: 'VCC8:Net'`.
   - **Undo history:** dozens of separate "Add symbol to schematic" and "Add Net" steps. The tool says one call is one undo step.
2. **`schematic_connect` silently ignores a requested style when the pin is already connected.**
   - Supply on `U1.VCC` returned `{"result":[{"net":"VCC","pins":["U1.VCC"],"style":"supply"}],"erc":"no issues"}`, but no symbol was added.
   - Labels for `R2.1` and `R2.2` in a multi-pin label connection were also skipped without any note.
3. **Two connections on the same pin in one call conflict.** For example, a wire R1.2–R2.1 and a label at R1.2. Each connection creates its own net segment. Merging, or a clear upfront error with no side effects, would be expected.
4. **`parts_modify` `rotation` is absolute** (setting 0 reset C1 to the library orientation). The description "Rotate the symbol (degrees)" sounds relative.
5. **`parts_add` rotation of generic library symbols** gave mixed results:
   - capacitors/LED with `rotation: 90` came out horizontal (their default is vertical);
   - resistors with `90` came out vertical, but with pin 2 at the bottom.

   This is not a bug, but the pin positions in the result are the only way to know. A per-symbol "default orientation" hint in `library_get` would help.
6. **Default board text placement:**
   - R1 at 180° got non-auto-rotated (upside-down) name/value texts; the R footprint texts have `auto_rotate false`.
   - LED1's value lands outside the outline.
   - The DRC reports neither.
7. **Rendering differences:**
   - `render` realistic does not show the top_values layer, so values look missing in that view even though they are on the silkscreen Gerber.
   - In the non-realistic render, the filled planes hide the traces quite a lot.
8. **Board file location:** `status` reports `projects_directory` in the workspace. `project_create` accepted an absolute `path` in my working dir without issue, which was good.

## 7. Suggestions to improve the tools (ranked by impact)

1. **Make `schematic_connect` transactional.** One call should be one undo step, and a failed call should leave no symbols or nets behind. The undo history should also not be flooded with "Add symbol"/"Add Net" steps.
2. **Let `schematic_connect` add labels and supply symbols to already-connected pins** by attaching them to the existing net segment. If a request cannot be honoured, say so in the result, never report success silently.
3. **Merge multiple connections on the same pin within one call**, for example a wire and a label at the same pin, instead of failing.
4. **Add a board text-placement option**, for example `board_place` `texts: {name: {position, rotation, align}, value: …}`, or an "auto_place_texts" option that keeps texts inside the outline and off other courtyards. Also add a DRC/placement warning for silkscreen text outside the board or over other parts.
5. **Allow `edit` remove + add of schematic net segments in one call** (apply remove first, as on boards), or support `update` for netsegments.
6. **Report the body/outline bbox in `board_place`** when a package has no courtyard (e.g. radial capacitors), and warn about overlaps based on it.
7. **Document in `parts_modify` that `rotation` is absolute**, and in `parts_add` how symbol orientation relates to the library default (e.g. return the pin directions).
8. **Allow `undo` to target a named step or "until X"**, so leftovers like the above are easier to clean up.

Overall, the library tools (`symbol_create`, `component_create`, `device_create`) and the board tools (`board_place`, `board_route` with clearance pre-check, `board_status`, `run_checks`, `output_jobs_run`) worked very well and predictably. Routing the full board succeeded in two `board_route` calls with zero DRC issues. Nearly all friction was in the schematic connection step.
