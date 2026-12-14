# Workflow: Complete PCB project

Layout guidelines and when to run which check: `help('strategy')`.

1. **Overview:** `status` (what is open, workspace).
2. **Parts:** `library_search` type `component` (generic parts like
   'Resistor', 'Capacitor', 'LED', supply symbols are in the 'LibrePCB
   Base' library; install it with `library_install` if `library_search`
   finds nothing). Use `library_get` on a component to see its signals,
   gates and **devices** (footprints/packages). Search type `device` for
   specific part numbers.
   Missing parts: create them (see `help('workflow-library')`).
3. **Project:** `project_create` with a name; it is created in the
   workspace's projects directory (pass `path` only if the user wants it
   elsewhere). It has a sheet 'Main' with an A4 frame and a board
   'default' with outline 100x80 mm.
   Set metadata with `project_set` (name, author, version).
4. **Schematic:**
   - `parts_add` all parts with their devices (and attribute values, e.g.
     `{"RESISTANCE": "10k"}`), inside the frame (about [10, 20] to
     [267, 180]), grouped by function, signal flow left to right, 10-20 mm
     apart. Positions are snapped to the 2.54 mm grid. The result contains
     the pins (signal names) and their positions, and `warnings` for
     overlapping parts (fix them with `parts_modify`). For the BOM, `mpn`
     (+ `manufacturer`) can be any orderable part number, also for generic
     devices without library parts.
   - `schematic_connect`: one connection per net (`pins` + `net`), pins
     as `<designator>.<signal>` (e.g. 'R1.1', 'D1.A'). Supply nets (GND,
     VCC, +3V3, VBAT, ...) get supply symbols automatically (never labels);
     use style 'wire' for neighbouring parts (place them so the pins line
     up) and labels (default for other nets) between distant groups. Give
     'net' names only where the name matters (a 'wire' with a name gets a
     label). Calls are atomic (nothing changes on errors). The result
     contains the ERC messages and warnings: fix them.
   - **Availability:** once the devices/MPNs of the parts (or a group of
     them) are chosen, check them with `parts_info` in one call (default:
     all parts of the project with MPN and manufacturer). Replace parts
     with status `obsolete`/`nrnd` or availability `bad`/`not_available`
     (`parts_modify` with another device or `mpn`), and tell the user
     about doubtful ones. Fetching uncached parts is rate limited (max. 10
     per call, a few dozens per day): never query after every single
     part, and check candidates from `library_get` (device parts) only
     selectively. If automatic fetching is disabled in the workspace
     settings, fetch only on explicit user request.
   - Use more sheets (`project_set` add_sheets) for big designs; nets with
     the same name are connected across sheets.
   - `netlist_get` to verify, `render` target 'schematic' to review.
5. **Board setup:** `board_setup`: outline size, `inner_layers` (0 for a
   2-layer board), DRC settings matching the manufacturer (e.g.
   `min_copper_copper_clearance` 0.15, `min_copper_width` 0.15), default trace
   width/via drill in `design_rules`.
6. **Placement:** `board_place` all parts (several per call, snapped to
   the board grid), by signal flow so nets do not need to cross. Connectors at the edge, decoupling
   capacitors close to their IC pins, keep antenna areas free (keep-out
   zone with `edit`). Check space with `board_items` (area). Fix all
   `warnings` of `board_place` (outside the outline, overlapping
   courtyards). `board_status` lists unplaced parts.
7. **Routing:** On 2-layer boards, first add a GND plane on the bottom
   over the whole board (`edit` target 'board', see `help('sexpr')`,
   plane) and connect SMD GND pads with a short trace to a via next to
   the pad. Then `board_route` the other nets on top, pad to pad (e.g.
   from 'U1.3' to 'C1.1'), through corner `points` (45/90 degree angles),
   vias to change the layer. Power traces wider (e.g. 0.5 mm). Pads of one
   signal of a part (e.g. the 4 pads of a tactile switch) need traces
   between them too. `board_route` rejects traces which violate
   clearances: choose other points. `board_status` shows the remaining air
   wires (with pad references). After a group of routes: `run_checks` 'drc'
   with `quick`. Messy routing: `board_unroute` and redo it.
8. **Check:** full `run_checks` 'drc' (rebuilds planes; slow on big
   boards, so only when the board is complete), fix all violations at once
   (`board_route`, `board_place`, `board_unroute`, `undo`), `render` to
   review (also `bottom` and `realistic`). Then move name texts which
   collide (`board_place` 'texts', see `help('strategy')`) and fix the
   `guideline_warnings` of the checks.
9. **Output:** `output_jobs_run` (Gerber, drill, BOM, pick&place, PDFs),
   then `project_save`.
10. **Order:** ask the user "Do you want to order the PCB now?". Only if
    they agree (or asked for it): `board_order` checks the saved project
    (ERC, full DRC), uploads it and opens the order page in the web
    browser, where the user chooses the manufacturer and options.

Tips:
- Every modifying call is one undo step; use `undo` to revert mistakes.
- Keep responses small: filter `get_content` and `board_items`.
- Board texts (e.g. version): `edit` with `stroke_text` on `top_legend`.
- LibrePCB shows the sheet/board being modified (follow mode); `show`
  opens one explicitly (e.g. the 3D view) or disables following.
