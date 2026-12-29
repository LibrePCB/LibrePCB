# Design guidelines (defaults)

These are good defaults for new designs. If the user (prompt, AGENTS.md,
skills) asks for something else, follow the user. In existing projects,
continue their style (arrangement, wiring, labels, trace widths, texts)
instead of applying these guidelines.

## Schematic

- **Frame and sheets:** new projects get an A4 frame (border [0, 0] to
  [277, 190], title block [160, 0] to [277, 15]). Keep all parts inside
  it, about [10, 20] to [267, 180]. If a sheet gets crowded, add sheets
  (one per function, e.g. 'Power', 'MCU', 'Connectors'); never use a
  bigger frame unless the user asks for it.
- **Plan first:** before adding parts, divide the sheet into areas for
  the functional blocks (power supply, MCU, interfaces, ...), with the
  signal flow from left to right (inputs/connectors left, outputs right).
  Then place each block in its area, with 10-20 mm space between parts
  and blocks so that names, values and wires do not overlap.
- **Typical arrangements** (common practice, adapt them as needed):
  - Decoupling capacitors connected with wires to the supply and GND pins
    of their IC (not separately with their own supply symbols), e.g. a
    vertical capacitor directly between the wires of the VCC pin and the
    GND pin 5.08 mm below it; only if that is not reasonably possible,
    place them next to the IC with supply symbols.
  - Pull-up/pull-down resistors vertical, between the signal and the
    supply/GND symbol, close to the pin.
  - Series parts (e.g. LED with resistor, voltage divider) in one
    straight vertical or horizontal line, without bends between them (not
    even to keep a net label horizontal: a vertical label may be accepted
  - Connectors at the sheet edge, their pins connected with wires or
    labels to the circuit.
- **Connections:**
  - Supply nets (GND, VCC, +3V3, VBAT, ...): always supply symbols at the
    pins (`schematic_connect` does it by default), never net labels and
    never long supply wires. A slight overlap is better than a label.
    Supply symbols follow the wire direction (no bend just to add the
    symbol; `schematic_connect` places them so); only where several
    directions fit (e.g. several wires meet), prefer vertical.
  - Wires usually leave a pin in its direction for at least one grid step
    (2.54 mm) before a bend or junction, unless this needs more bends or
    wires (e.g. a capacitor between two wires 5.08 mm apart connects
    directly).
  - Neighbouring parts (e.g. resistor to LED): direct wires (style
    'wire'), place the parts so the pins line up (same x or y).
  - Nets between distant groups or sheets: net labels (style 'label').
    Labels are horizontal and lie on their wire (`schematic_connect`
    places them so); they must not overlap symbols.
  - Name a net only if it gets a net label (otherwise the name is not
    visible); other nets keep their automatic name.
  - Wires never cross symbols, touch pins of other nets or lie on wires
    of other nets (reported as warnings); try to avoid crossing wires.
- **Annotations:** in designs with several functional blocks or sheets,
  give each block a short title (on `sch_guide`, optionally
  a rectangle around the block, see `help('sexpr')`). Simple designs do
  not need them.
- **Title block:** it shows the project metadata: set name, author and
  version with `project_set`, give sheets meaningful names.

## Board

- **Setup first:** outline, layer count and DRC settings of the
  manufacturer (`board_setup`). Rounded outline corners (arcs in
  `outline`) and mounting holes (`hole` with `edit`) if the board is
  mounted in an enclosure or on standoffs.
- **Grid:** place all devices on the board grid (`board_place` snaps to
  it; default 0.635 mm, fine for SMD; 1.27/2.54 mm only for very simple
  THT boards). Deviate (`off_grid`) only as exception for single devices.
- **Placement:** all parts inside the outline, connectors at the edge
  (facing outwards), by signal flow so nets do not need to cross,
  decoupling capacitors next to their IC pins, keep mounting holes and
  their clearance free (`board_items` with an 'area' shows free space).
  For a tidy look, align parts of the same kind in rows or columns with
  the same orientation, unless this makes the routing worse.
- **Planes:** on 2-layer boards, a GND plane on the bottom over the whole
  board (`edit`, see `help('sexpr')`); connect SMD GND pads with a short
  trace to a via next to the pad. Through-hole GND pads connect directly.
  With GND planes on both layers, add some stitching vias between them.
- **Routing:** everything else on top, short and direct, with 45/90
  degree corners (`points`), no acute angles, as few vias as possible.
  Power traces wider (e.g. 0.5 mm), signals e.g. 0.25 mm. Pads of one
  signal of a part (e.g. 4-pin tactile switches) need traces between
  them. `board_route` rejects traces violating clearances: then choose
  other corner points (go around obstacles) instead of forcing it.
- **Texts last:** ignore name/value texts while placing and routing (the
  package defaults are fine). When the board is routed, move only the
  texts which collide (`board_place` 'texts'): silkscreen must stay
  visible after assembly, so never over package outlines (courtyards do
  not matter) or pads, and inside the board. Add a text with the project
  name and version on `top_legend` (or `bot_legend`) if there is space.
- **Rip-up:** if the routing gets messy, remove it with `board_unroute`
  (by net, area or all) and redo it with a better plan; do not patch.

## Visual review (`render`)

Look at each render critically and fix what you find, then render again
until it looks clean:

- Schematic: texts overlapping symbols, wires or other texts; wires
  crossing each other unnecessarily; pins which almost line up (a small
  move would give a straight wire); unbalanced use of the sheet (parts
  crowded in one area while the rest is empty); a messy signal flow.
- Board (also `bottom` and `realistic`): unreadable, overlapping or
  hidden silkscreen texts; detours, needless vias and odd angles of
  traces; parts which almost line up; a missing or broken GND plane.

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
