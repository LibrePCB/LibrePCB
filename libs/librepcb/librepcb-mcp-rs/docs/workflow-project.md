# Workflow: Complete PCB project

1. **Overview:** `status` (what is open, workspace).
2. **Parts:** `library_search` type `component` (generic parts like
   'Resistor', 'Capacitor', 'LED', supply symbols 'GND', '+3V3' are in the
   'LibrePCB Base' library; install it with `library_install` if
   `library_search` finds nothing). Use `library_get` on a component to see
   its signals, gates and **devices** (footprints/packages). Search type
   `device` for specific part numbers.
   Missing parts: create them (see `help('workflow-library')`).
3. **Project:** `project_create` with a name; it is created in the
   workspace's projects directory (pass `path` only if the user wants it
   elsewhere). It has a sheet 'Main' and a board 'default' with outline
   100x80 mm.
   Set metadata with `project_set` (name, author, version).
4. **Schematic:**
   - `parts_add` all parts with their devices (and attribute values, e.g.
     `{"RESISTANCE": "10k"}`). Group them by function, 15-25 mm apart, on the
     2.54 mm grid; the result contains the pins (signal names) and their
     positions. For the BOM, `mpn` (+ `manufacturer`) can be any orderable
     part number, also for generic devices without library parts.
   - `schematic_connect`: one connection per net (`pins` + `net`), pins
     as `<designator>.<signal>` (e.g. 'R1.1', 'D1.A').
     Style 'label' (default) adds a short wire and a net label at each pin,
     which keeps the schematic readable; 'wire' draws pin-to-pin wires for
     close pins. Supply symbols (GND, VCC parts) are connected like any part.
   - Use more sheets (`project_set` add_sheets) for big designs; nets with
     the same name are connected across sheets.
   - `netlist_get` to verify, `render` target 'schematic' to review.
   - `run_checks` 'erc' and fix the messages (unconnected pins, ...).
5. **Board setup:** `board_setup`: outline size, `inner_layers` (0 for a
   2-layer board), DRC settings matching the manufacturer (e.g.
   `min_copper_copper_clearance` 0.15, `min_copper_width` 0.15), default trace
   width/via drill in `design_rules`.
6. **Placement:** `board_place` all parts (several per call). Place
   connectors at the edge, decoupling capacitors close to their IC pins,
   keep antenna areas free (add a keep-out zone with `edit`). Check space
   with `board_items` (area), check the result with `render` target 'board'.
   `board_status` lists unplaced parts. Fix all `warnings` of
   `board_place` (outside the outline, overlapping courtyards).
7. **Routing:** `board_status` shows the air wires per net. `board_route`
   traces pad to pad (e.g. from 'U1.3' to 'C1.1'), through corner `points`
   (use 45/90 degree angles), vias to change the layer. Power traces wider
   (e.g. 0.5 mm). Ground: add a plane on both layers with `edit` target
   'board' (see `help('sexpr')`, plane), it connects all GND pads
   automatically (thermals). Pads of one signal of a part (e.g. the 4 pads
   of a tactile switch) need traces between them too. Check the DRC
   messages returned by `board_route` and fix them right away. Repeat until
   `board_status` shows no air wires.
8. **Check:** `run_checks` 'drc' (rebuilds planes), fix violations (move
   traces/devices with `edit` update or `board_place`, `undo`), `render` to
   review (also `bottom` and `realistic`).
9. **Output:** `output_jobs_run` (Gerber, drill, BOM, pick&place, PDFs),
   then `project_save`.

Tips:
- Every modifying call is one undo step; use `undo` to revert mistakes.
- Keep responses small: filter `get_content` and `board_items`.
- Board texts (e.g. version): `edit` with `stroke_text` on `top_legend`.
