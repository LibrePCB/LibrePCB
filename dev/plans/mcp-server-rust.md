# MCP Server (Rust) — Review Document

Implementation of the MCP server as the standalone Rust application
`librepcb-mcp` (`apps/librepcb-mcp`), a bridge from MCP (stdio) to the RPC
server of the running LibrePCB GUI. Architecture, connection lifecycle and
how to run/test it: see `dev/doxygen/pages/mcp_server.md`. This document
supersedes the Python PoC plan in `dev/plans/mcp-server.md` (the PoC code
was removed).

Note: Originally, the server was implemented as two library crates
(`librepcb-rpc`, `librepcb-mcp`) linked into `librepcb-cli` as command
`mcp` through an FFI. They were merged into the single application crate
`apps/librepcb-mcp` later (without FFI, mock server and Qt dependency).
Paths below are updated, the testing notes in section 4 still refer to the
original structure.

| Component | Location | LoC |
|---|---|---|
| Entry point (arguments, configuration directory) | `apps/librepcb-mcp/src/main.rs` | ~110 |
| RPC client | `apps/librepcb-mcp/src/rpc/` | ~530 |
| MCP (protocol, session, tools) | `apps/librepcb-mcp/src/` | ~7600 (after `cargo fmt`) |
| Instructions and help topics | `apps/librepcb-mcp/docs/*.md` | ~270 |
| New RPC method `ProjectEditor.get_library_element` | `rpc/api/project_editor.yml`, `projecteditorrpc.cpp` | ~60 |

New Rust dependencies: `uuid` (v4 only) and `getrandom` (already a
dependency of `uuid`; secure seed of the client key), both MIT/Apache-2.0.
`serde_json`, `rmp`, `rmpv` and `ed25519-compact` were already used. No
MCP SDK, no async runtime (hand-written MCP layer, ~220 lines).
`Cargo.lock` also lists wasm-only crates (`wasm-bindgen`, `js-sys`, ...)
pulled in by `uuid`/`getrandom` for wasm targets; they are never built for
the desktop targets.

## 1. Old MCP tools → new MCP tools

| Old tool (PR #1912) | New tool | Kind | RPC methods |
|---|---|---|---|
| workspace_open | — | dropped | (GUI has a workspace open) |
| library_list_remote | library_list_remote | 1:1 | RemoteLibrary.list |
| library_install | library_install (+ uninstall) | adapted | RemoteLibrary.list/apply, WorkspaceDb.wait |
| library_search | library_search | 1:1 (+ type 'library') | WorkspaceDb.query_sql |
| library_get | library_get (+ `raw`) | adapted | WorkspaceDb.get/query_sql |
| library_create | library_create | 1:1 | WorkspaceDb.query_sql, Library.create, WorkspaceDb.wait |
| symbol_create | symbol_create | composite | SymbolEditor.create/set/edit, RuleCheck.run, LibraryElementEditor.save/close, WorkspaceDb.wait |
| package_create | package_create | composite | PackageEditor.create/set/edit (package level + footprint), LibraryElementEditor.get/save/close, RuleCheck.run, WorkspaceDb.wait |
| component_create | component_create | composite | WorkspaceDb.query_sql/get, ComponentEditor.create/set/edit (signals, gates), LibraryElementEditor.get/save/close, RuleCheck.run |
| device_create | device_create | composite | WorkspaceDb.query_sql/get, DeviceEditor.create/set (component, package, pinout, parts), LibraryElementEditor.save/close, RuleCheck.run |
| — | library_element_save | new | LibraryElementEditor.save/close, WorkspaceDb.wait |
| project_open | project_open (relative paths: workspace projects directory) | adapted | Workspace.get, ProjectEditor.open/get |
| project_close | project_close (refuses unsaved changes) | adapted | ProjectEditor.get/save/close |
| project_save | project_save | 1:1 | ProjectEditor.save |
| project_summary | status | merged | Workspace.get, ProjectEditor.list/get, UndoStack.get, LibraryElementEditor.list |
| project_set_metadata, schematic_add_page | project_set (+ add/remove sheets and boards) | merged | ProjectEditor.set, SchematicEditor.create/remove, BoardEditor.create/remove |
| project_create | project_create (default location: workspace projects directory) | composite | Workspace.get, ProjectEditor.create/save, SchematicEditor.create, BoardEditor.create/edit |
| parts_list, part_get, board_get_part | parts_list (`designators` for details) | merged | ProjectEditor.get_circuit/get_library_element, SymbolInstance.list, BoardEditor.get/get_pads, WorkspaceDb.query_sql |
| netlist_get | netlist_get | adapted (+ unconnected pins) | ProjectEditor.get_circuit, SymbolInstance.list |
| part_set_properties, schematic_move_part, part_remove | parts_modify | merged | ComponentInstance.set/remove, SymbolInstance.list/set, SchematicEditor.get/edit (label stubs follow), WorkspaceDb.get |
| net_rename | net_rename | 1:1 | Net.set/merge |
| net_class_set | — | dropped | (no RPC) |
| erc_run, drc_run, erc_approve, drc_approve | run_checks (`check`: erc/drc/library, `approve`/`unapprove`) | merged | RuleCheck.set/run |
| render_schematic, render_board | render (+ library elements) | merged | GraphicsExport.run/get_layers |
| undo, redo | undo (`redo`, `steps`, project or library editor) | merged | UndoStack.get/undo/redo |
| schematic_add_part | parts_add (batch, all gates) | adapted | WorkspaceDb.query_sql/get, SymbolInstance.add/add_gate |
| schematic_connect, schematic_draw_wire, schematic_disconnect | schematic_connect (style label/wire, `disconnect`, batch) | merged | SymbolInstance.list, Net.add/set/merge, SchematicEditor.get/edit |
| schematic_add_text | edit (target schematic) | generic | SchematicEditor.edit |
| schematic_set_part_text | — | dropped | (decided earlier) |
| board_set_outline, board_get_settings, board_set_settings | board_setup | merged | BoardEditor.get/set/edit |
| board_add_cutout, board_add_plane, board_add_keepout, board_add_text, board_add_hole, board_set_part_text, board_modify_item, board_remove_items | edit (target board, templates in help('sexpr')) | generic | BoardEditor.edit (+ get_circuit/get_pads for placeholders) |
| board_place_device | board_place (batch) | adapted | DeviceInstance.add/set, BoardEditor.get/get_pads, WorkspaceDb.get, ProjectEditor.get_library_element |
| board_route, board_add_via | board_route (batch traces + vias) | merged | BoardEditor.get/get_pads/edit, RuleCheck.run (quick) |
| board_list_items, board_query | board_items | merged | BoardEditor.get/get_pads, ProjectEditor.get_library_element |
| board_status | board_status | 1:1 | BoardEditor.get/get_airwires, ProjectEditor.get_circuit/get_library_element |
| output_jobs_run | output_jobs_run | 1:1 | OutputJobs.list/add_defaults/run, BoardEditor.rebuild_planes |
| — | status, help, get_content, edit, rpc_call | new | (various), any |
| — | show | new | SchematicEditor.show, BoardEditor.show |
| — | board_order | new | RuleCheck.run, BoardEditor.order |

The manufacturer DRC presets of the old `board_set_settings` are dropped.

## 2. Server instructions

The `instructions` text of the `initialize` response
(`apps/librepcb-mcp/docs/instructions.md`):

```text
Control the running LibrePCB application (EDA software for schematics and PCBs) to create libraries, schematics and boards, check them and generate production data. Every change is shown live in LibrePCB and can be undone by the user (or with the 'undo' tool). LibrePCB switches to the schematic or board you modify, so the user can watch; if the user does not want that, disable it with show 'follow': false.

Connection: The first tool call may wait for the user to accept the connection request shown in LibrePCB (only once per computer). If a tool reports that LibrePCB is not reachable or the request is not accepted yet, tell the user what to do (start LibrePCB, enable 'Enable RPC Server' in the workspace settings, click 'Accept Connection') and retry. Start with 'status' to see what is open.

Conventions:
- Lengths in millimeters, angles in degrees (counter-clockwise), Y axis points up. Schematic symbols, pins, wires and labels are always on the 2.54 mm grid (positions are snapped or rejected otherwise).
- Parts are addressed by designator ('U1'), schematic pins by their component signal as '<designator>.<signal>' ('U1.VCC', 'R1.1', 'D1.A'; signal names are unique per part, 'U1A.VCC' selects the symbol of gate A if a signal has pins in several gates), board pads as '<designator>.<pad>' ('U1.3'). Projects, sheets, boards and library editors by name; defaults: the one the user currently looks at (or the only/first one).
- Copper layers: 'top', 'bottom', 'inner1'..'innerN'.
- Library elements: symbol (schematic graphics with pins) -> component (logical part with signals, one or more symbol gates) -> device (component + package with pad-to-signal pinout and part numbers); package (footprint with pads). Parts in a project are components with a chosen device.

Workflow for a PCB project (details: help('workflow-project'), design guidelines: help('strategy')):
1. Libraries: library_search for components/devices (install 'LibrePCB Base' with library_install if the workspace is empty). Missing parts: create symbol, package, component and device (help('workflow-library')), in this order; they go into the 'Agent Library' by default.
2. project_create (adds an A4 frame), then parts_add (with devices) inside the frame, schematic_connect (supply symbols for supply nets, wires between neighbouring parts, labels otherwise; it returns the ERC messages), render to review.
3. board_setup (outline, layers, DRC settings of the PCB manufacturer), board_place all parts by signal flow, add planes (e.g. GND) with 'edit', board_route the remaining traces and vias (board_status shows remaining air wires). Use run_checks 'drc' with 'quick' after a group of routes.
4. Full run_checks 'drc' (slow on big boards, rebuilds planes) once the board is done, render the board to review it visually, output_jobs_run, project_save.
5. Ordering: when the design is finished, ask the user whether to order the PCB now. Call board_order only when the user asks for it (it uploads the project to the order service and opens the web browser).

The guidelines (help('strategy'), library and layout conventions) are defaults: if the user's instructions (prompt, AGENTS.md, skills) say otherwise, follow them.

Helping with an element open in an editor: 'status' shows the open editors; get_content 'library_element' returns its items; 'edit' modifies it (one undo step per call, visible live); render shows it; run_checks 'library'. Save only if the user wants it.

Generic access: get_content returns any document as S-expressions (LibrePCB file format) and 'edit' adds/updates/removes such items, with placeholders like '$new', '$net:GND', '$pad:U1.3' instead of UUIDs (templates: help('sexpr')). Use the dedicated tools where they exist; rpc_call is the last resort.

Verify your work: check tool results (they report new designators, pin positions, check messages), use render for visual review, run the ERC/DRC and explain remaining warnings to the user. Save projects (project_save) when done; unsaved changes are lost when LibrePCB is closed.
```

Help topics (tool `help`, also MCP resources `librepcb://help/<topic>`), in `apps/librepcb-mcp/docs/`: `strategy` (design guidelines, check rhythm), `workflow-project`, `workflow-library`, `sexpr` (item templates), `layers`, `conventions`; `rpc` and `rpc:<Class>` are extracted from the generated `dev/doxygen/pages/rpc_interface_api.md`.

## 3. Tools

Generated from `tools/list` (38 tools, 53673 bytes of JSON).

### `status` *(read-only)*

Get the connection state and an overview of the running LibrePCB: version, workspace, open projects (with their schematic sheets, boards, unsaved changes and undo/redo state) and open library element editors. Call this first, and whenever you are unsure what is open or which project/editor is current.

### `help` *(read-only)*

Get reference documentation. Topics: 'strategy' (design guidelines: schematic/board layout, when to run which check), 'workflow-project' (complete PCB project, step by step), 'workflow-library' (creating/editing symbols, packages, components, devices), 'sexpr' (S-expression item templates for 'edit', with placeholders), 'layers', 'conventions', 'rpc' (the low-level RPC API index for rpc_call) and 'rpc:<Class>' (e.g. 'rpc:BoardEditor').

- `topic` (string, **required**): The topic, e.g. 'sexpr'

### `library_search` *(read-only)*

Search the workspace libraries (installed and local ones) by keywords (all words must match the name, description or keywords; devices also by part number). Returns names and UUIDs. Search 'component' to find parts for the schematic (generic ones like 'Resistor', 'Capacitor' exist in 'LibrePCB Base'), 'device' for a specific package/part number, 'library' to list libraries. An empty query lists all.

- `include_deprecated` (boolean): Also list deprecated elements, default false
- `limit` (integer): Maximum number of results, default 30
- `offset` (integer): Results to skip (paging), default 0
- `query` (string, **required**): Keywords, e.g. 'voltage regulator', or '' for all
- `type` (`component` \| `device` \| `symbol` \| `package` \| `component_category` \| `package_category` \| `library`, **required**): Type of library element

### `library_get` *(read-only)*

Get the details of a workspace library element: symbol pins; component prefix, signals, symbol variants with gates (and which symbol pin maps to which signal) and its devices; package pads and footprints (pad geometry, courtyard); device component, package, pinout (pad -> signal) and parts. 'raw' returns the complete S-expression instead.

- `element` (string, **required**): Name or UUID
- `raw` (boolean): Return the raw S-expression, default false
- `type` (`component` \| `device` \| `symbol` \| `package` \| `component_category` \| `package_category` \| `library`, **required**): Type of library element

### `library_list_remote` *(read-only)*

List the libraries available for download from the LibrePCB API server, with installed and available versions. Install them with library_install.

- `query` (string): Optional filter (substring of name or description)

### `library_install`

Download and install (or update) libraries from the LibrePCB API server, including their dependencies, or uninstall them. Waits until the libraries are available in the workspace. 'LibrePCB Base' contains the common generic parts and is a good start.

- `install` (array of string): Names or UUIDs of libraries to install/update
- `uninstall` (array of string): Names or UUIDs of libraries to uninstall

### `library_create`

Create a new local library in the workspace. Usually not needed: the *_create tools put new elements into the 'Agent Library' by default (created automatically). Create another library only if the user asks for it (e.g. one per project). Use the dependencies to declare libraries whose elements are used (e.g. 'LibrePCB Base' for its categories).

- `author` (string): Optional author (default: the workspace user name)
- `dependencies` (array of string): Names or UUIDs of libraries used by this library
- `description` (string): Optional description
- `name` (string, **required**): Library name, e.g. 'My Parts'

### `symbol_create`

Create a schematic symbol in a local library: pins and a rectangular body, with name ({{NAME}}) and value ({{VALUE}}) texts above and below the body. Use a 2.54 mm grid (pins and body corners), origin near the body center, inputs left, outputs right, supply top/bottom. The symbol is saved (needed before using it in a component). Returns the library check result.

- `body_from` (array of number, **required**): One corner of the body rectangle ([x, y] in mm)
- `body_to` (array of number, **required**): Opposite corner of the body rectangle ([x, y] in mm)
- `categories` (array of string): Optional category names or UUIDs (see library_search)
- `description` (string): Optional description
- `keep_open` (boolean): Keep the editor tab open in LibrePCB for further editing (with 'edit'), default false
- `keywords` (string): Optional comma-separated keywords
- `library` (string): Name or path of the local library; default: 'Agent Library' (created if needed). Use another one only if the user asks for it
- `name` (string, **required**): Symbol name
- `pins` (array of objects, **required**): The pins
  - `length` (number): Pin length in mm, default 2.54
  - `name` (string, **required**): Pin name, e.g. 'VCC' (unique within the symbol)
  - `position` (array of number, **required**): Outer end of the pin where wires connect, on the 2.54 mm grid (snapped to it) ([x, y] in mm)
  - `rotation` (number, **required**): Direction from the outer end towards the body in degrees: 0 = to the right (pin on the left side), 180 = to the left (pin on the right side), 90 = up (pin at the bottom), 270 = down (pin at the top)

### `package_create`

Create a package with one footprint ('default') in a local library: pads, package outline and courtyard (from the body size), name/value texts, and optionally holes, keep-outs and a silkscreen outline with pin 1 marker. The origin should be the center of the body; take dimensions from the datasheet's recommended land pattern. The package is saved (needed before using it in a device). Returns the library check result.

- `assembly_type` (`smt` \| `tht` \| `mixed` \| `none` \| `other`): Default: derived from the pads; 'none' for footprints without part to mount (e.g. test pads, logos)
- `body` (array of number): Size [width, height] of the package body, centered at the origin; default: around the pads ([x, y] in mm)
- `categories` (array of string): Optional category names or UUIDs (see library_search)
- `courtyard_margin` (number): Courtyard distance to body and pads, default 0.25
- `description` (string): Optional description
- `holes` (array of objects): Non-plated holes, e.g. for mounting pegs
  - `diameter` (number, **required**): Diameter in mm
  - `position` (array of number, **required**): Center ([x, y] in mm)
- `keep_open` (boolean): Keep the editor tab open in LibrePCB for further editing (with 'edit'), default false
- `keepouts` (array of objects): Keep-out zones, e.g. below an antenna
  - `layers` (`top` \| `bottom` \| `inner` \| `all`): Copper layers, default top
  - `rules` (array of `no_copper` \| `no_planes` \| `no_exposure` \| `no_devices`): Default ['no_copper', 'no_planes']
  - `vertices` (array of array of number, **required**): Area (closed automatically): vertices [x, y] in mm, or [x, y, angle] for an arc with this angle in degrees (counter-clockwise positive) to the next vertex
- `keywords` (string): Optional comma-separated keywords
- `legend` (boolean): Draw the body outline and a pin 1 marker on the top silkscreen, default false
- `library` (string): Name or path of the local library; default: 'Agent Library' (created if needed). Use another one only if the user asks for it
- `name` (string, **required**): Package name
- `pads` (array of objects, **required**): The pads (copper)
  - `drill` (number): Drill diameter in mm: makes it a plated THT pad
  - `name` (string, **required**): Pad name, e.g. '1' (unique)
  - `paste` (boolean): Solder paste on an SMT pad, default true (false e.g. for big thermal pads with custom paste)
  - `position` (array of number, **required**): Pad center relative to the package origin ([x, y] in mm)
  - `rotation` (number): Rotation in degrees, default 0
  - `shape` (`rect` \| `roundrect` \| `round` \| `octagon` \| `custom`): Default: roundrect for SMT, round for THT. 'round' with different width/height is an oblong pad
  - `side` (`top` \| `bottom`): Side of an SMT pad, default top
  - `size` (array of number, **required**): Pad size [width, height] ([x, y] in mm)
  - `slot_length` (number): Total length of a slotted drill along the pad's x axis ('drill' is its width)
  - `vertices` (array of array of number): Outline of a 'custom' pad relative to the pad center: vertices [x, y] in mm, or [x, y, angle] for an arc with this angle in degrees (counter-clockwise positive) to the next vertex

### `component_create`

Create a component (the logical part) from one symbol, or from several gates. One signal is created per symbol pin, named like the pin (a pin name used in several gates gets the gate suffix, e.g. 'OUT_A'). Signals are passive and optional unless set in 'signals' (the ERC reports unconnected required signals). The symbols must be saved. Returns the library check result.

- `categories` (array of string): Optional category names or UUIDs (see library_search)
- `default_value` (string): Default value, default '{{MPN or DEVICE}}'
- `description` (string): Optional description
- `gates` (array of objects): Gates of a multi-gate component (instead of 'symbol'), e.g. two op-amps and their supply
  - `position` (array of number): Position of the gate relative to the first one when placing the part, default [0, 0] ([x, y] in mm)
  - `suffix` (string, **required**): Gate suffix, e.g. 'A' (unique)
  - `symbol` (string, **required**): Name or UUID of the symbol
- `keep_open` (boolean): Keep the editor tab open in LibrePCB for further editing (with 'edit'), default false
- `keywords` (string): Optional comma-separated keywords
- `library` (string): Name or path of the local library; default: 'Agent Library' (created if needed). Use another one only if the user asks for it
- `name` (string, **required**): Component name
- `prefix` (string, **required**): Designator prefix, e.g. 'U', 'R', 'C', 'J'
- `schematic_only` (boolean): Schematic-only component without device (e.g. a supply symbol), default false
- `signals` (object): Properties per signal name, e.g. {"VCC": {"role": "power", "required": true}}. role: passive (default), power, input, output, inout, opendrain
- `symbol` (string): Name or UUID of the symbol of a single-gate component

### `device_create`

Create a device (the concrete part with footprint) which maps the signals of a component to the pads of a package. Component and package must be saved. Returns unconnected pads/signals and the library check result.

- `categories` (array of string): Optional category names or UUIDs (see library_search)
- `component` (string, **required**): Name or UUID of the component
- `description` (string): Optional description
- `keep_open` (boolean): Keep the editor tab open in LibrePCB for further editing (with 'edit'), default false
- `keywords` (string): Optional comma-separated keywords
- `library` (string): Name or path of the local library; default: 'Agent Library' (created if needed). Use another one only if the user asks for it
- `name` (string, **required**): Device name
- `package` (string, **required**): Name or UUID of the package
- `parts` (array of objects): Orderable parts
  - `manufacturer` (string): Manufacturer
  - `mpn` (string, **required**): Manufacturer part number
- `pinout` (object): Signal name per pad name, e.g. {"1": "VIN", "2": "GND", "3": null}. Default: pads and signals with the same name are connected; unlisted pads stay unconnected

### `library_element_save`

Save an open library element editor to its library (optionally closing the tab) and wait until the element is available in the workspace, e.g. after editing it with 'edit'. Save only when the user wants it saved (when helping in an editor the user opened, ask first).

- `close` (boolean): Close the editor tab afterwards, default false
- `element` (string): Name or UUID of the library element (open editor); default: the editor currently shown

### `project_create`

Create a new project and open it in LibrePCB, with one schematic sheet ('Main') and one board ('default') with a rectangular outline from (0, 0) to (width, height). By default it is created in the workspace's projects directory (in a new subdirectory named like the project); pass an absolute 'path' only if the user asked for another location.

- `board_size` (array of number): Board outline size [width, height], default [100, 80] ([x, y] in mm)
- `license` (string): Optional SPDX license identifier, e.g. 'CC0-1.0'
- `name` (string, **required**): Project name, e.g. 'Temperature Sensor'
- `path` (string): Only if the user asked for a specific location: absolute path of the project file (*.lpp) or of its (new or empty) directory. A relative path is relative to the workspace's projects directory

### `project_open`

Open an existing project (*.lpp or *.lppz) in LibrePCB. If it is already open, nothing changes. Relative paths are relative to the workspace's projects directory (see 'status').

- `backup` (`abort` \| `restore` \| `discard`): What to do if an auto-save backup exists (after a crash): 'abort' (default, returns an error), 'restore' or 'discard' it - ask the user
- `path` (string, **required**): Path of the project file (absolute, or relative to the workspace's projects directory)

### `project_save`

Save the project (all schematics and boards) to disk. Do this after finishing a set of changes.

- `project` (string|integer): Project name, path or index; default: the current or only open project

### `project_close`

Close a project. Refuses if it has unsaved changes, unless 'save' (save first) or 'discard' (lose the changes - only if the user wants that) is set.

- `discard` (boolean): Discard unsaved changes
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `save` (boolean): Save before closing

### `project_set`

Change project metadata (name, author, version, attributes - they appear in title blocks and output file names via {{PROJECT}}, {{VERSION}}, ...) and add, rename or remove schematic sheets and boards. Nets with the same name are connected across sheets.

- `add_boards` (array of string): Names of boards to add (empty, without outline)
- `add_sheets` (array of string): Names of schematic sheets to add
- `attributes` (object): Project attributes (replaces all), e.g. {"COMPANY": "ACME"}
- `author` (string): Author
- `name` (string): Project name
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `remove_boards` (array of string): Names of boards to remove
- `remove_sheets` (array of string): Names of schematic sheets to remove (with all their content)
- `version` (string): Version, e.g. 'v1'

### `parts_list` *(read-only)*

List the parts of a project: designator, value, component, device/MPN, the sheet(s) of its symbols and its placement on the boards. With 'designators', details instead: symbols with all pins (name, position, net) and board placement with pads (name, position, net).

- `designators` (array of string): Designators to get details for, e.g. ['U1', 'R3']
- `project` (string|integer): Project name, path or index; default: the current or only open project

### `netlist_get` *(read-only)*

Get the nets of a project with their connected pins ('<designator>.<signal>', e.g. 'U1.OUT'), and the pins which are not connected to any net.

- `nets` (array of string): Only these nets
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `unconnected` (boolean): List unconnected pins, default true

### `net_rename`

Rename a net. If a net with the new name exists already, the net is merged into it (i.e. both get connected).

- `net` (string, **required**): Current net name
- `new_name` (string, **required**): New net name
- `project` (string|integer): Project name, path or index; default: the current or only open project

### `parts_add`

Add parts (components from the workspace libraries) to a schematic sheet. Choose the device now (or later with parts_modify / board_place) to define footprint and part number. Returns the designators and the pin positions of the placed symbols. Leave space between parts for wires and labels (e.g. 10-20 mm).

- `parts` (array of objects, **required**): The parts to add
  - `attributes` (object): Attribute values, with SI prefix/unit, e.g. {"RESISTANCE": "100k"}, {"CAPACITANCE": "4.7u"}, {"VOLTAGE": "16V"}
  - `component` (string, **required**): Name or UUID of the library component, e.g. 'Resistor'
  - `designator` (string): Optional designator, e.g. 'R1' (default: next free one)
  - `device` (string): Optional name or UUID of the library device (defines footprint and part; can also be chosen later)
  - `gates` (array of string): Suffixes of the gates to place, default: all gates (placed relative to 'position' as defined in the component)
  - `manufacturer` (string): Manufacturer of a custom 'mpn' which is not a part of the device
  - `mirror` (boolean): Mirror the symbol(s), default false
  - `mpn` (string): Optional manufacturer part number to order (needs 'device'): one of the device's parts (required if it has several), or any other MPN (e.g. for generic resistors, together with 'manufacturer')
  - `position` (array of number, **required**): Position of the (first) symbol, on the 2.54 mm grid (snapped to it) ([x, y] in mm)
  - `rotation` (number): Rotation in degrees (multiple of 90), default 0
  - `value` (string): Optional value text (default: from the component, e.g. '{{RESISTANCE}}')
  - `variant` (string): Symbol variant name (see library_get), default: the first one
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `sheet` (string|integer): Schematic sheet name or index; default: the current or first one

### `parts_modify`

Modify parts: designator, value, attributes, device/part number, move, rotate or mirror a symbol, or remove parts. Wires attached to moved pins stay attached (net label stubs created by schematic_connect move along); re-check long wires with render.

- `parts` (array of objects, **required**): The modifications
  - `attributes` (object): Set attributes (replaces all), e.g. {"RESISTANCE": "10k"}
  - `designator` (string, **required**): Designator of the part, e.g. 'R1'
  - `device` (string|null): Change the device (name or UUID), null for none. The board footprint is not changed (use board_place)
  - `gate` (string): Gate suffix of the symbol to move (multi-gate parts), default: the first symbol
  - `manufacturer` (string): Manufacturer of a custom 'mpn' which is not a part of the device
  - `mirror` (boolean): Mirror the symbol
  - `mpn` (string): Manufacturer part number to order: one of the device's parts, or any other MPN (e.g. for generic resistors, together with 'manufacturer')
  - `new_designator` (string): Change the designator
  - `position` (array of number): Move the symbol to this position (snapped to the 2.54 mm grid) ([x, y] in mm)
  - `remove` (boolean): Remove the part from schematics and boards (with its wires and traces)
  - `rotation` (number): Rotate the symbol (degrees)
  - `value` (string): Change the value
- `project` (string|integer): Project name, path or index; default: the current or only open project

### `schematic_connect`

Connect pins to nets in a schematic sheet, several connections in one call (one undo step). Pins which are connected to different named nets are only connected if 'merge' is set. Also disconnects pins (removes their wires). Supply nets (GND, VCC, +3V3, VBAT, ...) get supply symbols at each pin automatically (style 'supply'), other nets labels; use 'wire' for neighbouring parts. Returns the resulting nets and the ERC messages (fast; fix them before continuing).

- `connections` (array of objects): The connections
  - `net` (string): Net name, e.g. 'GND' (created if needed). Default: the existing net of the pins, else a new net with automatic name
  - `pins` (array of string, **required**): Pins to connect, as '<designator>.<signal>' with the component signal name (e.g. 'U1.VCC', 'R1.2', 'D1.A')
  - `points` (array of array of number): 'wire' with 2 pins only: corner points of the wire
  - `style` (`label` \| `wire` \| `supply`): 'label': a short wire with a net label at each pin (pins with the same label are connected, also across sheets); 'wire': wires from pin to pin (pins on the same sheet, best for neighbouring parts); 'supply': a supply symbol (GND or VCC style showing the net name) at each pin, pointing away from the part. Default: 'supply' for supply nets (GND*, VSS*, VCC*, VDD*, VBAT*, VIN*, +3V3, 5V, ...), else 'label'
- `disconnect` (array of string): Pins to disconnect (all wires at the pin are removed)
- `merge` (boolean): Allow merging different named nets, default false
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `sheet` (string|integer): Schematic sheet name or index; default: the current or first one

### `board_setup`

Get and change the board setup: outline (rectangle from (0, 0) to [width, height], or a polygon), number of inner copper layers, PCB thickness, design rules (defaults for new traces/vias, stop mask, solder paste, annular rings) and DRC settings (minimum clearances, widths, drills - set them to the capabilities of the PCB manufacturer). Without changes, returns the current setup.

- `board` (string|integer): Board name or index; default: the current or first one
- `design_rules` (object): Design rule values to change (mm or ratio), keys as returned, e.g. {"default_trace_width": 0.25, "default_via_drill_diameter": 0.3}. Nested values as object, e.g. {"stopmask_clearance": {"min": 0.05}}
- `drc` (object): DRC settings to change (mm), keys as returned, e.g. {"min_copper_copper_clearance": 0.15, "min_copper_width": 0.15}
- `inner_layers` (integer): Number of inner copper layers (0 = 2-layer board, 2 = 4-layer board)
- `outline` (array of array of number): Replace the outline by a polygon (closed automatically): vertices [x, y] in mm, or [x, y, angle] for an arc with this angle in degrees (counter-clockwise positive) to the next vertex
- `outline_size` (array of number): Replace the outline by a rectangle from (0, 0) to [width, height] ([x, y] in mm)
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `thickness` (number): PCB thickness in mm

### `board_place`

Place devices (footprints) of parts on a board, or move/rotate/flip already placed ones (attached traces stay connected). Several devices per call. Returns the courtyard box of each device in board coordinates, and warnings for courtyards outside the board outline or overlapping other ones (fix them). Check free space with board_items first.

- `board` (string|integer): Board name or index; default: the current or first one
- `devices` (array of objects, **required**): The devices
  - `bottom` (boolean): Place on the bottom side, default false (or unchanged)
  - `designator` (string, **required**): Designator, e.g. 'U1'
  - `device` (string): Library device name or UUID; default: the device chosen in the schematic
  - `footprint` (string): Footprint name of the package, default: the default footprint
  - `lock` (boolean): Lock the device against accidental moves
  - `position` (array of number): Position of the device origin (usually the package center) ([x, y] in mm)
  - `rotation` (number): Rotation in degrees (counter-clockwise), default 0 (or unchanged)
- `project` (string|integer): Project name, path or index; default: the current or only open project

### `board_route`

Add traces (on one copper layer each, optionally through corners) and through-hole vias (connecting all copper layers) of nets, as one undo step. To change the layer, end a trace at a via and continue from it. Vias are added first, so traces of the same call can start/end at their positions. Ends are pads ('R1.2', or the signal name if it has only one pad), existing vias/junctions, points on traces (T-junction) or free positions; traces at already routed pads are merged into their net segment. Before adding anything, a fast clearance check of the new copper runs (against pads, traces, vias, holes and the outline, with the board's DRC clearances; planes ignored): on violations nothing is changed and they are reported, so retry with other 'points'. This replaces running the DRC after each route; run run_checks 'drc' with 'quick' after a group of routes. Use board_status for the remaining air wires.

- `allow_violations` (boolean): Add the copper even if the clearance check fails, default false
- `board` (string|integer): Board name or index; default: the current or first one
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `traces` (array of objects): Traces to add
  - `from` (string|array, **required**): A pad ('U1.3'), a via or junction id ('via:<uuid>', 'junction:<uuid>'), or a position [x, y] (mm) on a pad, via, junction or trace of the net (traces are split for a T-junction), or anywhere (free trace end)
  - `layer` (string, **required**): Copper layer: 'top', 'bottom', or 'inner1'... 'innerN'
  - `net` (string): Net name (only needed if no end determines it)
  - `points` (array of array of number): Corner points in between
  - `to` (string|array, **required**): A pad ('U1.3'), a via or junction id ('via:<uuid>', 'junction:<uuid>'), or a position [x, y] (mm) on a pad, via, junction or trace of the net (traces are split for a T-junction), or anywhere (free trace end)
  - `width` (number): Trace width in mm, default: the board's default trace width
- `vias` (array of objects): Vias to add
  - `drill` (number): Drill diameter in mm, default: from the design rules
  - `net` (string, **required**): Net name
  - `position` (array of number, **required**): Center ([x, y] in mm)
  - `size` (number): Outer diameter in mm, default: automatic from the design rules

### `board_unroute`

Remove routing (rip-up): all traces and vias of the given 'nets', those within an 'area', or everything with 'all'. Optionally also the planes of these nets (or all planes). One undo step. Use it to redo a messy routing instead of patching it.

- `all` (boolean): Remove all traces and vias of the board, default false
- `area` (array of array of number): Rectangle as two corners [[x1, y1], [x2, y2]]: traces and vias overlapping it are removed
- `board` (string|integer): Board name or index; default: the current or first one
- `nets` (array of string): Net names whose traces and vias are removed
- `planes` (boolean): Also remove the planes of the nets (with 'all': all planes), default false
- `project` (string|integer): Project name, path or index; default: the current or only open project

### `board_items` *(read-only)*

List board items with their ids (UUIDs for 'edit' remove/update) and geometry: devices (with courtyard box), pads, traces (from/to positions), vias, planes, zones, polygons (e.g. outline), texts and holes. Filter by a rectangle 'area' (items whose bounding box overlaps it; then also reports for each copper layer whether the area is free of copper of other nets, and whether it lies inside the outline), by 'net', 'layer' and 'types'. Pads are only listed with 'area', 'net' or types ['pad']. Keep the area small, a whole board gives a long answer.

- `area` (array of array of number): Rectangle as two corners [[x1, y1], [x2, y2]]
- `board` (string|integer): Board name or index; default: the current or first one
- `layer` (string): Only items on this layer, e.g. 'top', 'bottom', 'top_legend'
- `limit` (integer): Maximum number of items, default 200
- `net` (string): Only items of this net (in 'free': copper of this net does not count as blocking)
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `types` (array of string): Only these types: device, pad, trace, via, plane, zone, polygon, text, hole

### `board_status` *(read-only)*

Get the routing status of a board: unplaced parts and the unrouted connections (air wires) per net, with examples (pad references like 'R1.2' or positions, usable as board_route ends). Also lists air wires between pads of the same part, which need traces too.

- `board` (string|integer): Board name or index; default: the current or first one
- `project` (string|integer): Project name, path or index; default: the current or only open project

### `board_order`

Order the PCB: checks the design (saved project, ERC and full DRC without unapproved errors/warnings), then uploads the project (this board only) to the order service configured in LibrePCB and opens the web browser, where the user continues the order (manufacturer, options, payment; nothing is ordered or paid before). Only call it when the user asks to order. When a design is finished (DRC clean, output generated), ask the user whether to order the PCB now. Uploads the design to an external server.

- `board` (string|integer): Board name or index; default: the current or first one
- `ignore_warnings` (boolean): Order despite unapproved ERC/DRC warnings (errors always block), default false. Only if the user agrees
- `open_browser` (boolean): Open the order page in the web browser, default true
- `project` (string|integer): Project name, path or index; default: the current or only open project

### `get_content` *(read-only)*

Get the raw content of a document as S-expression text (LibrePCB file format, mm and degrees, with all UUIDs), e.g. to inspect items before 'edit'. 'what': 'schematic', 'board', 'circuit' (component instances and nets), 'library_element' (an open editor, including unsaved changes; opens the element if 'type' is given and it is not open yet) or 'project_library_element' (the project's copy of a library element, needs 'type' and 'element' as UUID). Filter with 'types' (e.g. ['netsegment']) or 'uuids' to keep the output small.

- `board` (string|integer): Board name or index; default: the current or first one
- `element` (string): Name or UUID of the library element (open editor); default: the editor currently shown
- `max_chars` (integer): Maximum output length, default 30000
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `sheet` (string|integer): Schematic sheet name or index; default: the current or first one
- `type` (`symbol` \| `package` \| `component` \| `device`): Type of the library element, to open it if it is not open yet
- `types` (array of string): Only top-level items of these types, e.g. ['pin', 'polygon']
- `uuids` (array of string): Only the items with these UUIDs (searched recursively)
- `what` (`schematic` \| `board` \| `circuit` \| `library_element` \| `project_library_element`, **required**): What to get

### `edit`

Generic editing of a schematic, board or open library element editor with S-expressions in the LibrePCB file format (mm, degrees), as one undo step: 'add' new items, 'update' existing items (replaced in place by UUID), 'remove' items by UUID (all or nothing; on boards 'remove' is applied first, so a net segment can be replaced in one call). Wires/traces are cleaned up afterwards like in the GUI (redundant junctions merged, segments at shared pads joined), so re-read new net segments before referencing their junctions. Schematic and symbol positions must be on the 2.54 mm grid. Use it for everything without a dedicated tool: e.g. planes, keep-out zones, board/schematic texts, polygons, holes, cutouts, device name/value texts (with 'device'), custom wires, and any symbol/package/component item. Placeholders avoid UUID handling: '$new' or '$new:<name>' (new UUID), '$net:GND', '$part:U1', '$symbol:U1A', '$pin:U1.VCC', '$pad:U1.3' (board) or '$pad:3' (package), '$signal:VCC', '$footprint:default', '$variant:default'. See help('sexpr') for templates of all item types. For library elements, 'set' changes properties/metadata (and for devices the pinout and parts), and the library element check runs afterwards.

- `add` (string): New items as S-expression text, e.g. '(text $new (layer sch_documentation) ...)'
- `board` (string|integer): Board name or index; default: the current or first one
- `device` (string): Boards: designator of the device whose stroke texts are edited
- `element` (string): Name or UUID of the library element (open editor); default: the editor currently shown
- `footprint` (string): Package editors: name or UUID of the footprint whose items are edited (pads, polygons, circles, stroke_texts, zones, holes); omit for package-level items ('pad', 'footprint')
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `remove` (array of string): UUIDs (or placeholders like '$part:R1' for a board device) of items to remove
- `set` (object): Library elements only: properties to set, e.g. {"name": ..., "description": ..., "keywords": ..., "author": ..., "version": ..., "deprecated": ..., "categories": [names or UUIDs]}; packages: assembly_type ('smt', 'tht', 'mixed', 'none', 'other'), min_copper_clearance (mm); components: prefix, default_value, schematic_only, attributes [{name, type, value, unit}]; devices: component, package (names or UUIDs), pinout {"<pad name>": "<signal name>" or null}, parts [{mpn, manufacturer}]
- `sheet` (string|integer): Schematic sheet name or index; default: the current or first one
- `target` (`schematic` \| `board` \| `library_element`, **required**): What to edit
- `type` (`symbol` \| `package` \| `component` \| `device`): Type of the library element, to open it if it is not open yet
- `update` (string): Modified items as S-expression text (complete items with their existing UUIDs)
- `variant` (string): Component editors: name or UUID of the symbol variant whose gates are edited; omit for 'signal' and 'variant' items

### `undo`

Undo (or redo) the last change(s) of a project (including all its schematics and boards) or of a library element editor. Every tool call that modifies something is one (sometimes a few) undo steps.

- `element` (string): Name or UUID of a library element editor (instead of a project)
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `redo` (boolean): Redo instead of undo, default false
- `steps` (integer): Number of steps, default 1

### `run_checks`

Run the electrical rule check of a project ('erc'), the design rule check of a board ('drc', rebuilds planes first; 'quick' for only the most important checks) or the check of a library element editor ('library'). Returns the messages with severity and location (center and size in mm). Approved messages are hidden unless 'include_approved'. Messages can not be approved through this tool: fix them, or explain intended ones to the user.

- `board` (string|integer): Board name or index; default: the current or first one
- `check` (`erc` \| `drc` \| `library`, **required**): Which check
- `details` (boolean): Include the detailed description of each message, default false
- `element` (string): Name or UUID of the library element (open editor); default: the editor currently shown
- `include_approved` (boolean): Include approved messages, default false
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `quick` (boolean): DRC only: run only the most important checks (faster), default false
- `type` (`symbol` \| `package` \| `component` \| `device`): Type of the library element, to open it if it is not open yet

### `render` *(read-only)*

Render a schematic sheet, a board (top or bottom side, optionally realistic) or an open symbol/package editor as PNG image, to review the design visually. Optionally only a 'region' (e.g. at a higher 'dpi' to read details). The result contains the mm coordinates of the image corners (y axis up in LibrePCB coordinates, down in the image). Use 'layers' to render only some layers (names from 'list_layers').

- `board` (string|integer): Board name or index; default: the current or first one
- `bottom` (boolean): Boards: show the bottom side (mirrored, as seen from below), default false
- `dpi` (integer): Maximum resolution, default 300 (reduced automatically to respect 'max_size')
- `element` (string): Name or UUID of the library element (open editor); default: the editor currently shown
- `footprint` (string): Packages: footprint name or UUID; default: the one shown in the editor
- `layers` (array of string): Layer (color role) names to render, top-most first; default: all
- `list_layers` (boolean): Only list the available layer names instead of rendering
- `max_size` (integer): Maximum size of the longest image side in pixels, default 1500 (max. 4000). Render a 'region' to see details at a higher resolution
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `realistic` (boolean): Boards: realistic rendering (solder resist, silkscreen, copper finish), default false
- `region` (array of array of number): Two opposite corners [[x1, y1], [x2, y2]] in mm; default: everything
- `sheet` (string|integer): Schematic sheet name or index; default: the current or first one
- `target` (`schematic` \| `board` \| `library_element`, **required**): What to render
- `type` (`symbol` \| `package` \| `component` \| `device`): Type of the library element, to open it if it is not open yet

### `show`

Show a schematic sheet or board (2D or 3D) to the user in LibrePCB (opens or switches to its tab), and/or set the follow mode. Follow mode (enabled by default): before a tool modifies a schematic or board, LibrePCB switches to it if it is another one than the last modified one, so the user can watch live. Disable it ('follow': false) if the user does not want LibrePCB to switch tabs.

- `board` (string|integer): Board name or index; default: the current or first one
- `follow` (boolean): Enable or disable the follow mode
- `project` (string|integer): Project name, path or index; default: the current or only open project
- `sheet` (string|integer): Schematic sheet name or index; default: the current or first one
- `target` (`schematic` \| `board` \| `board_3d`): What to show now

### `output_jobs_run`

Generate the production data of a project (Gerber/Excellon, assembly and schematic PDFs, pick&place, BOM, archives, ...) into its output directory. Adds the default output jobs if the project has none yet (save the project to keep them) and rebuilds the planes of all boards first. Run the ERC and DRC before. This blocks LibrePCB while running.

- `jobs` (array of string): Names or UUIDs of the jobs to run; default: all
- `project` (string|integer): Project name, path or index; default: the current or only open project

### `rpc_call`

Last resort: call a low-level LibrePCB RPC method directly, for functionality no other tool provides. Units are nanometers and microdegrees (not mm/degrees!), editors are addressed by opaque 'obj' handles (from e.g. 'ProjectEditor.list'). See help('rpc') and help('rpc:<Class>').

- `method` (string, **required**): Method, e.g. 'ProjectEditor.list'
- `params` (object): Named parameters

## 4. Testing status and known gaps

Verified:

- Full CMake build (including Corrosion/cbindgen), `cargo fmt` and
  `cargo clippy --all-targets --features fail-on-warnings` clean for both
  new crates; unit tests (codec, merge, key, S-expressions, base64, help).
- Manually over stdio with `librepcb-cli mcp` against the mock server:
  every tool once with representative arguments (checking the RPC
  requests the bridge sends), plus: LibrePCB not running, authorization
  taking longer than 30 s (`ping` still answered), denial, GUI closing
  mid-session and reconnect, MCP cancellation (forwarded as RPC cancel,
  no response sent), progress notifications. stdout contains only MCP
  messages.

Not verified (no GUI available) — expect fixes when testing with the real
application:

- All S-expressions generated by the composite tools (symbol, package,
  component, device items; schematic stubs/wires; board segments, planes)
  were written after the current file format, but never parsed by the
  real C++ code.
- `board_route` segment merging (remove + add in two edit calls) and
  T-junction splitting; the net segment removal fix in C++.
- Pin direction of label stubs (assumes `SymbolPinInstance.rotation`
  points from the connection point into the symbol, as in symbols).
- Device courtyards via `ProjectEditor.get_library_element` and the
  mirror/rotation transform for bottom-side devices.
- Attribute unit conversion ('100k' -> 100 kiloohm) against the C++
  attribute validation.
- `library_search` SQL against the real database (default locale assumed
  to be stored as `''`).
- MCP clients' behaviour with the 30 s wait (Claude Desktop's timeout is
  larger, others may be shorter) and with image results.

Findings of a first test with a real GUI and a small free LLM (battery,
SMD button, two LEDs), fixed since:

- Pins are addressed by their component signal (`<designator>.<signal>`,
  unique per component; library pin names are only informative), since
  `SymbolPinInstance.name` was the *displayed* pin text (often empty).
  `BoardPad.name` was the displayed pad text (with the net name); now the
  package pad name, plus `signal_name`. Pad geometries only list layers
  the pad exists on (were all layers, partly empty).
- Removing/updating a whole board net segment did nothing ("item exists
  already" on update): `CmdRemoveBoardItems::removeNetSegments()` was
  never implemented. Fixed in C++.
- `board_route` panicked on traces without existing segment at both ends,
  and created a second segment at already routed pads; fixed.
- Over-precise numbers in S-expression text (`26.669999999999998` from
  JavaScript) are rounded; nets created for `$net:` are removed again if
  the edit fails; `mpn` accepts custom part numbers (generic parts had no
  way to get an MPN into the BOM); `board_place` warns about courtyards
  outside the outline or overlapping; `board_status` returns pad
  references and lists air wires between pads of the same part; message
  ids (not usable) were dropped from `run_checks`; several hints.

Second round (layout quality, tested against the real GUI in a temporary
project; the C++ clean-up was not verified there):

- `board_route` no longer runs a DRC: a fast geometric clearance check of
  the new copper only (pads, traces, vias, board and footprint holes,
  outline; DRC clearances; planes ignored, arcs as chords) rejects the
  route with the violations (`allow_violations` to force). The routing is
  applied in one edit call (one undo step). Corner points on the previous
  point or the end are dropped (no zero-length traces).
- New tool `board_unroute` (by nets, area or all, optionally planes).
- `SchematicEditor.edit` / `BoardEditor.edit` have a new `simplify`
  argument (`CmdSimplifySchematicSegments` / `CmdSimplifyBoardNetSegments`
  on all modified segments, same undo step), always passed by the bridge.
  Board edits merge existing segments sharing pads with added segments,
  and apply `remove` first.
- Schematic grid: composite tools snap positions (reported), `edit`
  rejects off-grid junctions/labels (schematics) and pins (symbols).
- `project_create` adds an A4 frame (and replaces the default board
  outline instead of adding a second one, a bug found in the live test);
  `schematic_connect` places supply symbols for supply nets (default
  style), returns the ERC; `parts_add`/`parts_modify` warn about
  overlapping symbols (graphics, pins and name/value texts, approximate)
  and symbols outside the frame or on its title block.
- New elements go into the "Agent Library" by default (created on first
  use, with dependency LibrePCB Base).
- Help topic `strategy` (layout guidelines and when to run which check);
  the instructions state that user instructions (prompt, AGENTS.md,
  skills) override these defaults.

Third round (live watching and ordering; C++ built, not yet tested in the
GUI):

- New RPC methods `SchematicEditor.show` and `BoardEditor.show` (2D or
  3D) open/switch to the tab; `SchematicEditor.create` /
  `BoardEditor.create` open a tab by default (new `show` argument).
- Follow mode in the bridge (`Ctx::rpc_mp`): before a method modifying a
  sheet/board (`*.edit`, `BoardEditor.set`, `SymbolInstance.add/
  add_gate/set`, `DeviceInstance.add/set`), the bridge shows it if it is
  another one than the last modified one, so the user can look elsewhere
  until the agent moves on. New tool `show` (show a sheet/board/3D view
  explicitly, `follow` on/off; the agent disables it on the user's
  request, no application setting). `status` reports `follow`.
- New RPC method `BoardEditor.order` (prepare + upload like the order
  panel, waits for the upload, returns `redirect_url`; `BoardEditor` got
  `orderPcbPrepared`/`orderPcbUploadFinished` signals and retries a
  failed preparation). New tool `board_order`: requires a saved project,
  runs the ERC and full DRC (unapproved errors block, warnings too unless
  `ignore_warnings`), then uploads. No user confirmation in LibrePCB yet
  (planned with the permission system); the docs tell the agent to offer
  ordering after a finished design and to order only on request.

Gaps / simplifications:

- `board_items` overlap tests use bounding boxes (traces are sampled
  along their path); "free" ignores clearances and planes.
- `board_route` only supports through vias (top to bottom) and does not
  use net class trace widths (net classes are not accessible).
- `render` always returns PNG images (no file output); the `region`
  mapping relies on the `regions` result. `max_size` is untested with the
  real C++ export (computed from `GraphicsExport::calcSourceRect`, assuming
  the image size equals the source rect at the given dpi without page
  size and margins).
- `parts_modify` moves only label stubs created by `schematic_connect`;
  other wires stay attached to the pins and may become diagonal.
- Tool schemas list their properties in alphabetical order (`serde_json`
  without `preserve_order`, to avoid the `indexmap` dependency).
- The tool list is ~50 KB of JSON (old: ~52 KB for 58 tools); the
  composite library tools are the largest (package_create ~4.7 KB).
- The rule check approvals do not work yet; `run_checks` does not offer
  them at all (no message ids).
- Pre-existing, unrelated: `cargo clippy --features "ffi fail-on-warnings"`
  of `rust-core` fails on `renumber_components_ffi.rs` (new clippy lint
  `chunks_exact_to_as_chunks`).

## 5. Problems found in the RPC API

1. ~~**`Workspace.get` lacks `projects_path`**~~ — fixed: `projects_path`
   is returned now (`libraries_path` stays unexposed and was removed from
   the YAML). `project_create` creates new projects in
   `<projects_path>/<name>/<name>.lpp` unless an explicit `path` is given;
   relative paths of `project_create`/`project_open` are resolved against
   `projects_path`.
2. **No access to net classes** (`get_circuit` contains them, but they
   cannot be modified, and `board_route` ignores their default trace
   width). Suggestion: `NetClass.add/set` + `Net.set(netclass)` later.
3. **Merging board net segments** needs two edit calls (remove, then add),
   i.e. two undo steps (accepted for now). Suggestion: allow `update` to
   take over items of segments removed in the same call (apply removes of
   segments before updates), or a `BoardEditor.merge_segments`.
4. ~~**`SymbolPinInstance`** has no signal name~~ — fixed: `name` is the
   library pin name now (was the displayed text), plus `signal_name`;
   `BoardPad.name` is the package pad name (was the displayed text), plus
   `signal_name`. Still open: the direction semantics of `rotation` are
   not documented.
5. **`BoardPad` has no pad function/shape and devices have no courtyard**
   in `BoardEditor.get`; solved via `get_library_element`, but a
   `BoardEditor.get_devices` with transformed courtyard/outline would be
   simpler and exact (and handle the device's 3D/footprint choice).
6. **`RuleCheck.set` approvals have no effect** (known); the message
   handles are passed back unchanged as JSON values (must stay JSON
   representable: integers or strings).
7. ~~**`GraphicsExport.run` has no image size limit**~~ — fixed: new
   optional argument `max_size` (longest image side in pixels); the
   resolution is reduced to respect it, and the used resolution is
   returned in the new result field `dpi`. The `render` tool requests
   300 dpi with `max_size` 1500 by default (agent can raise it to 4000),
   so whole sheets/boards come back at a readable overview resolution and
   small regions automatically at full detail. It still blocks the GUI
   while rendering.
8. **No way to know the version-specific file format**: the S-expression
   templates in `help('sexpr')` are hand-written; a method returning a
   default item per type (e.g. `SchematicEditor.get_template("text")`)
   would keep them in sync with the application.
