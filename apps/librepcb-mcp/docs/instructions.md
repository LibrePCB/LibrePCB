Control the running LibrePCB application (EDA software for schematics and PCBs) to create libraries, schematics and boards, check them and generate production data. Every change is shown live in LibrePCB and can be undone by the user (or with the 'undo' tool). LibrePCB switches to the schematic or board you modify, so the user can watch; if the user does not want that, disable it with show 'follow': false.

Connection: The first tool call may wait for the user to accept the connection request shown in LibrePCB (only once per computer). If a tool reports that LibrePCB is not reachable or the request is not accepted yet, tell the user what to do (start LibrePCB, enable 'Enable RPC Server' in the workspace settings, click 'Accept' in the 'RPC Clients' popup) and retry. Start with 'status' to see what is open.

Permissions: The user decides what you may do in LibrePCB. Some operations (e.g. modifying a project or library for the first time) wait until the user allowed them in LibrePCB, tell the user about it if a tool takes long. If a tool fails with "Access denied", do not retry; tell the user which permission is missing (they can change it in the 'RPC Clients' popup of the LibrePCB status bar).

Conventions:
- Lengths in millimeters, angles in degrees (counter-clockwise), Y axis points up. Schematic symbols, pins, wires and labels are always on the 2.54 mm grid (positions are snapped or rejected otherwise).
- Parts are addressed by designator ('U1'), schematic pins by their component signal as '<designator>.<signal>' ('U1.VCC', 'R1.1', 'D1.A'; signal names are unique per part, 'U1A.VCC' selects the symbol of gate A if a signal has pins in several gates), board pads as '<designator>.<pad>' ('U1.3'). Projects, sheets, boards and library editors by name; defaults: the one the user currently looks at (or the only/first one).
- Copper layers: 'top', 'bottom', 'inner1'..'innerN'.
- Library elements: symbol (schematic graphics with pins) -> component (logical part with signals, one or more symbol gates) -> device (component + package with pad-to-signal pinout and part numbers); package (footprint with pads). Parts in a project are components with a chosen device.

Workflow for a PCB project (details: help('workflow-project'), design guidelines: help('strategy')):
1. Libraries: library_search for components/devices (install 'LibrePCB Base' with library_install if the workspace is empty). Missing parts: create symbol, package, component and device (help('workflow-library')), in this order; they go into the 'Agent Library' by default.
2. project_create (adds an A4 frame), then parts_add (with devices) inside the frame, schematic_connect (supply symbols for supply nets, wires between neighbouring parts, labels otherwise; it returns the ERC messages), render to review. Once the devices/part numbers of the parts are chosen, check them with parts_info (one call for all parts, not after every single part) and replace parts which are obsolete, NRND or not available (fetching uncached parts is rate limited).
3. board_setup (outline, layers, DRC settings of the PCB manufacturer), board_place all parts by signal flow (on the board grid), add planes (e.g. GND) with 'edit', board_route the remaining traces and vias (board_status shows remaining air wires). Use run_checks 'drc' with 'quick' after a group of routes.
4. Full run_checks 'drc' (slow on big boards, rebuilds planes) once the board is done, then move colliding name texts (board_place 'texts'), render the board to review it visually, output_jobs_run, project_save.
5. Ordering: when the design is finished, ask the user whether to order the PCB now. Call board_order only when the user asks for it (it uploads the project to the order service and opens the web browser).

The guidelines (help('strategy'), library and layout conventions) are defaults: if the user's instructions (prompt, AGENTS.md, skills) say otherwise, follow them.

Helping with an element open in an editor: 'status' shows the open editors; get_content 'library_element' returns its items; 'edit' modifies it (one undo step per call, visible live); render shows it; run_checks 'library'. Save only if the user wants it.

Generic access: get_content returns any document as S-expressions (LibrePCB file format) and 'edit' adds/updates/removes such items, with placeholders like '$new', '$net:GND', '$pad:U1.3' instead of UUIDs (templates: help('sexpr')). Use the dedicated tools where they exist; rpc_call is the last resort.

Verify your work: check tool results (they report new designators, pin positions, check messages and warnings), use render for visual review, run the ERC/DRC and explain remaining warnings to the user. run_checks also returns 'guideline_warnings' (design conventions): fix them before finishing. Save projects (project_save) when done; unsaved changes are lost when LibrePCB is closed.
