# Design guidelines (defaults)

These are good defaults. If the user (prompt, AGENTS.md, skills) asks for
something else, follow the user.

## Schematic

- **Frame:** new projects get an A4 frame (border [0, 0] to [277, 190],
  title block [160, 0] to [277, 15]). Keep all parts inside it, about
  [10, 20] to [267, 180]; use more sheets for big designs.
- **Layout:** signal flow from left to right (inputs/connectors left,
  outputs right), functional groups (power supply, MCU, ...) next to each
  other with 10-20 mm space between parts and groups, so names, values
  and wires do not overlap. Supply on top, ground at the bottom.
- **Connections:**
  - Supply nets (GND, VCC, +3V3, VBAT, ...): always supply symbols at the
    pins (`schematic_connect` does it by default), never net labels and
    never long supply wires. A slight overlap is better than a label.
  - Neighbouring parts (e.g. resistor to LED): direct wires (style
    'wire'), place the parts so the pins line up (same x or y).
  - Nets between distant groups or sheets: net labels (style 'label').
    Labels are horizontal and lie on their wire (`schematic_connect`
    places them so); they must not overlap symbols.
  - Name a net only if it gets a net label (otherwise the name is not
    visible); other nets keep their automatic name.
  - Avoid wires crossing symbols or other wires.
- **Review:** fix all `warnings` of `parts_add`/`parts_modify`
  (overlapping parts, outside the frame), check the ERC messages returned
  by `schematic_connect`, and `render` the schematic before the board.

## Board

- **Setup first:** outline, layer count and DRC settings of the
  manufacturer (`board_setup`).
- **Grid:** place all devices on the board grid (`board_place` snaps to
  it; default 0.635 mm, fine for SMD; 1.27/2.54 mm only for very simple
  THT boards). Deviate (`off_grid`) only as exception for single devices.
- **Placement:** all parts inside the outline (fix the `warnings` of
  `board_place`), connectors at the edge, by signal flow so nets do not
  need to cross, decoupling capacitors next to their IC pins, keep
  mounting holes and their clearance free (`board_items` with an 'area'
  shows free space).
- **Planes:** on 2-layer boards, a GND plane on the bottom over the whole
  board (`edit`, see help('sexpr')); connect SMD GND pads with a short
  trace to a via next to the pad. Through-hole GND pads connect directly.
- **Routing:** everything else on top, with 45/90 degree corners
  (`points`), power traces wider (e.g. 0.5 mm), signals e.g. 0.25 mm.
  Pads of one signal of a part (e.g. 4-pin tactile switches) need traces
  between them. `board_route` rejects traces violating clearances: then
  choose other corner points (go around obstacles) instead of forcing it.
- **Texts last:** ignore name/value texts while placing and routing (the
  package defaults are fine). When the board is routed, move only the
  texts which collide (`board_place` 'texts'): silkscreen must stay
  visible after assembly, so never over package outlines (courtyards do
  not matter) or pads, and inside the board.
- **Rip-up:** if the routing gets messy, remove it with `board_unroute`
  (by net, area or all) and redo it with a better plan; do not patch.

## Checks (when to run what)

- **ERC:** fast; `schematic_connect` returns it, run it any time.
- **`board_route`:** checks the clearances of its new copper itself
  (fast), no DRC needed per route.
- **Quick DRC** (`run_checks` 'drc' with `quick`): after a group of
  routes, e.g. per net class or board area (can take seconds on big
  boards).
- **Full DRC** (`run_checks` 'drc'): rebuilds the planes and runs all
  checks; can take 30 s or more on big boards. Run it once the board is
  complete (and before output_jobs_run), then fix everything at once.
- `render` of a board also rebuilds the planes: render when needed, not
  after every step.

## Working with the user

- **Watching:** LibrePCB switches to the schematic or board being modified
  (follow mode), so the user can watch. If the user asks to stop
  switching tabs, call `show` with `follow` false (and do not re-enable it
  unless asked).
- **Ordering:** when the design is finished (ERC/DRC clean, output
  generated, saved), ask the user: "Do you want to order the PCB now?".
  Call `board_order` only on the user's request: it uploads the project to
  an external order service. Do not use `ignore_warnings` without the
  user's consent.

## Libraries

- New elements go into the **'Agent Library'** (default of the `*_create`
  tools), separate from the user's own libraries. Use another library
  (e.g. 'My Library' or one per project) only if the user asks for it.
- Reuse generic elements of 'LibrePCB Base' (symbols, packages) where
  possible.
