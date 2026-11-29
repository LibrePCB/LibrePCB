Control the running LibrePCB application (EDA software for schematics and PCBs) to create libraries, schematics and boards, check them and generate production data. Every change is shown live in LibrePCB and can be undone by the user (or with the 'undo' tool).

Connection: The first tool call may wait for the user to accept the connection request shown in LibrePCB (only once per computer). If a tool reports that LibrePCB is not reachable or the request is not accepted yet, tell the user what to do (start LibrePCB, enable 'Enable RPC Server' in the workspace settings, click 'Accept Connection') and retry. Start with 'status' to see what is open.

Conventions:
- Lengths in millimeters, angles in degrees (counter-clockwise), Y axis points up. Schematic parts, pins and wires use a 2.54 mm grid.
- Parts are addressed by designator ('U1'), schematic pins by their component signal as '<designator>.<signal>' ('U1.VCC', 'R1.1', 'D1.A'; signal names are unique per part, 'U1A.VCC' selects the symbol of gate A if a signal has pins in several gates), board pads as '<designator>.<pad>' ('U1.3'). Projects, sheets, boards and library editors by name; defaults: the one the user currently looks at (or the only/first one).
- Copper layers: 'top', 'bottom', 'inner1'..'innerN'.
- Library elements: symbol (schematic graphics with pins) -> component (logical part with signals, one or more symbol gates) -> device (component + package with pad-to-signal pinout and part numbers); package (footprint with pads). Parts in a project are components with a chosen device.

Workflow for a PCB project (details: help('workflow-project')):
1. Libraries: library_search for components/devices (install 'LibrePCB Base' with library_install if the workspace is empty). Missing parts: create symbol, package, component and device in a local library (help('workflow-library')), in this order.
2. project_create (or project_open), then parts_add (with devices), schematic_connect (labels or wires), then run_checks 'erc' and fix the issues.
3. board_setup (outline, layers, DRC settings of the PCB manufacturer), board_place all parts (use board_items to find free space), board_route traces and vias (board_status shows remaining air wires), add planes (e.g. GND) with 'edit'.
4. run_checks 'drc', render the board to review it visually, output_jobs_run, project_save.

Helping with an element open in an editor: 'status' shows the open editors; get_content 'library_element' returns its items; 'edit' modifies it (one undo step per call, visible live); render shows it; run_checks 'library'. Save only if the user wants it.

Generic access: get_content returns any document as S-expressions (LibrePCB file format) and 'edit' adds/updates/removes such items, with placeholders like '$new', '$net:GND', '$pad:U1.3' instead of UUIDs (templates: help('sexpr')). Use the dedicated tools where they exist; rpc_call is the last resort.

Verify your work: check tool results (they report new designators, pin positions, check messages), use render for visual review, run the ERC/DRC and explain remaining warnings to the user. Save projects (project_save) when done; unsaved changes are lost when LibrePCB is closed.
