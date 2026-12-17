# Workflow: Complete PCB project

The steps and tools. The design rules (layout, wiring, placement,
routing, visual review, when to run which check) are in
`help('strategy')`: follow them in each step.

1. **Overview:** `status` (what is open, workspace).
2. **Parts:** `library_search` type `component`. Generic parts are in
   the official libraries (`library_list_remote` query 'LibrePCB'):
   'LibrePCB Base' (e.g. 'Resistor', 'Capacitor', 'LED', supply symbols,
   frames, logo), 'LibrePCB Connectors', 'LibrePCB Integrated Circuits'
   and others; install the needed ones with `library_install` if
   `library_search` finds nothing. Use `library_get` with
   `type` and `element` (name or UUID from `library_search`) on a
   component to see its signals, gates and **devices**
   (footprints/packages). Search type `device` for specific part numbers.
   Specific parts (connectors, switches, battery holders, LEDs, ICs, ...)
   are often in the manufacturer libraries: `library_list_remote` lists
   them, install the promising ones.
   Missing parts: create them (see `help('workflow-library')`).
3. **Project:** `project_create` with a name; it is created in the
   workspace's projects directory (pass `path` only if the user wants it
   elsewhere). It has a sheet 'Main' with an A4 frame and a board
   'default' with outline 100x80 mm.
   Set metadata with `project_set` (name, author, version; shown in the
   title block).
4. **Schematic:**
   - Plan the areas of the functional blocks on the sheet(s) first.
   - `parts_add` all parts with their devices (and attribute values, e.g.
     `{"RESISTANCE": "10k"}`), block by block in their planned areas.
     Positions are snapped to the 2.54 mm grid. The result contains the
     pins (signal names) and their positions, and `warnings` for
     overlapping parts (fix them with `parts_modify`). For the BOM, `mpn`
     (+ `manufacturer`) can be any orderable part number, also for generic
     devices without library parts.
   - `schematic_connect`: one connection per net (`pins` + `net`), pins
     as `<designator>.<signal>` (e.g. 'R1.1', 'D1.A'). Supply nets get
     supply symbols automatically; style 'wire' for neighbouring parts
     (optionally through corner `points`), labels (default for other
     nets) between distant groups. Give 'net' names only where the name
     matters (a 'wire' with a name gets a label). Calls are atomic
     (nothing changes on errors). The result contains the ERC messages
     and warnings: fix them.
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
   - **Logo:** in a project you created (not in existing projects), add
     the component 'LibrePCB Logo' of 'LibrePCB Base' with `parts_add`
     to the first sheet (inside the frame, left of the title block)
     and later place its device on the board (step 6). Skip it if the
     user (prompt, AGENTS.md, skills) opts out, or if 'LibrePCB Base' is
     not installed and not needed for other parts (do not install it
     just for the logo).
   - More sheets: `project_set` add_sheets; nets with the same name are
     connected across sheets.
   - Annotations of functional blocks (complex designs only): `edit`
     with `text`/`polygon` items, see `help('sexpr')`.
   - `netlist_get` to verify, `render` target 'schematic' to review.
5. **Board setup:** `board_setup`: outline (`outline_size`, or `outline`
   for rounded corners), `inner_layers` (0 for a 2-layer board), DRC
   settings matching the manufacturer (e.g. `min_copper_copper_clearance`
   0.15, `min_copper_width` 0.15), default trace width/via drill in
   `design_rules`. Mounting holes: `edit` with `hole` items.
6. **Placement:** `board_place` all parts (several per call, snapped to
   the board grid). Keep antenna areas free (keep-out zone with `edit`).
   Check space with `board_items` (area). Fix all `warnings` of
   `board_place` (outside the outline, overlapping courtyards).
   `board_status` lists unplaced parts. Place the logo (if added) last,
   in a free area on the top side (or the bottom if the top is crowded),
   away from pads; choose a `footprint` fitting the space, e.g. '6x6mm
   Silkscreen' (also 3x3/12x12 mm).
7. **Routing:** On 2-layer boards, first add the GND plane (`edit`
   target 'board', see `help('sexpr')`, plane) and the vias of the SMD
   GND pads. Then `board_route` the other nets, pad to pad (e.g. from
   'U1.3' to 'C1.1'), through corner `points`, vias to change the layer.
   `board_route` rejects traces which violate clearances: choose other
   points. `board_status` shows the remaining air wires (with pad
   references). After a group of routes: `run_checks` 'drc' with `quick`.
   Messy routing: `board_unroute` and redo it.
8. **Check:** full `run_checks` 'drc', fix all violations at once
   (`board_route`, `board_place`, `board_unroute`, `undo`), `render` to
   review (also `bottom` and `realistic`). Then move name texts which
   collide (`board_place` 'texts'), add board texts (`edit` with
   `stroke_text`) and fix the `guideline_warnings` of the checks.
9. **Output:** `output_jobs_run` (Gerber, drill, BOM, pick&place, PDFs),
   then `project_save`.
10. **Order:** ask the user "Do you want to order the PCB now?". Only if
    they agree (or asked for it): `board_order` checks the saved project
    (ERC, full DRC), uploads it and opens the order page in the web
    browser, where the user chooses the manufacturer and options. Do not
    use `ignore_warnings` without the user's consent.

Tips:
- Every modifying call is one undo step; use `undo` to revert mistakes.
- Keep responses small: filter `get_content` and `board_items`.
- LibrePCB shows the sheet/board being modified (follow mode); `show`
  opens one explicitly (e.g. the 3D view) or disables following (if the
  user asks for it; do not re-enable it unless asked).
