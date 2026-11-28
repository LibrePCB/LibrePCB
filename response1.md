I've finished the Phase 1 analysis: no YAML written yet, nothing changed. The proposal is below, followed by the questions I need you to answer.

# Phase 1: Analysis and proposal

## Findings that shape the design

1. **Editor handles already work safely.** `RpcObjectRegistry` holds QObjects and drops a handle when its object is destroyed, so a closed editor just returns `InvalidHandle`. Each library element tab (`SymbolTab`, `PackageTab`, `ComponentTab`, `DeviceTab`) is a QObject that owns its element and its own undo stack (`LibraryEditorTab::mUndoStack`). So the tab can be the handle, the same way `ProjectEditor` is today. There is no separate "library element editor" object without a tab.
2. **Library editing uses generic commands.** All library edits go through `CmdListElementInsert/Remove<T>` for pins, polygons, circles, texts, package pads, footprint pads, holes, zones, signals, variants, gates, pad–signal maps and parts. Metadata goes through `CmdLibraryElementEdit`, `CmdComponentEdit`, `CmdDeviceEdit` and `CmdPackageEdit`. Adding, removing and replacing an item is the same pattern for every list.
3. **Every item type already has a well-tested S-expression parser and serializer** (the file format). This includes `Polygon`, `Circle`, `Text`, `StrokeText`, `SymbolPin`, `FootprintPad`, `Hole`, `Zone`, `ComponentSignal`, `ComponentSymbolVariant`, `Part`, `BoardPolygonData`, `BoardHoleData`, `BoardStrokeTextData`, `BoardZoneData`, `Via`, `Trace`, `Junction`, `NetLine` and `NetLabel`. All the board/schematic add commands take an object built from these classes, e.g. `CmdBoardPolygonAdd(BI_Polygon&)`, `CmdBoardNetSegmentAdd(BI_NetSegment&)`, `CmdSchematicNetSegmentAdd(SI_NetSegment&)`. `ProjectLoader::loadBoardNetSegment()` / `loadSchematicNetSegment()` / `loadBoardPlane()` already turn S-expressions into complete net segments (vias, junctions, traces, pad anchors), including resolving references.
4. **The core already enforces net consistency.** `BI_Pad::registerNetLine()` and `SI_SymbolPin::registerNetLine()` throw if the net doesn't match. A wrong RPC call therefore fails cleanly instead of corrupting the project.
5. **Some existing code needs non-interactive variants.** These are refactors that move code, not new logic:
   - Opening/creating tabs: `MainWindow::openLibraryElementTab()` and `openNewLibraryElementTab()` are `noexcept` and show a `QMessageBox`.
   - `SymbolTab::save()` and the other tabs' save methods: same problem.
   - Library creation is embedded in `CreateLibraryTab`.
   - The device component/package change logic is mixed into `DeviceTab::selectComponent()` / `selectPackage()` together with the chooser dialogs.
   - **Schematic removal requires a graphics scene:** `CmdRemoveSelectedSchematicItems(SchematicGraphicsScene&)`, and the scene belongs to the tab. It needs splitting into a scene-free `CmdRemoveSchematicItems(Schematic&)` with explicit sets, like `CmdRemoveBoardItems` on the board side. This matters because its `disconnectComponentSignalInstance()` is what removes board traces when a pin loses its last wire.
   - The `ProjectLoader` load functions are private and add items directly; they need splitting into "create" and "add".
6. **Wire replacement can reuse existing logic.** `CmdRemoveSelectedSchematicItems` only disconnects a pin when *all* its net lines are removed (`netlinesToRemove.contains(pin->getNetLines())`). If the new segment is added *before* the old one is removed, pins that stay wired keep their net and their board traces.

## Proposed architecture

- **Handles only for editors.** `ProjectEditor`, `SchematicEditor` and `BoardEditor` stay as they are; library element tabs are added. Everything inside an editor is addressed by UUID. The existing `SI_Symbol` / `SI_SymbolPin` handles in `SymbolInstance` would be removed.
- **Item payloads are file-format S-expression snippets** (see Q1). One generic method per editor:
  `edit(obj, add: [sexpr], update: [sexpr], remove: [uuid])` → one undo group, applied fully or not at all.
  Internally it is: parse with the existing parser, wrap in the matching `Cmd*Add` / `CmdListElementInsert`, and dispatch on the S-expression tag (`polygon`, `pin`, `netsegment`, …).
- **Structured methods only where an existing command contains logic that must not be bypassed:**
  - adding a component (`CmdAddComponentToCircuit` imports library elements)
  - adding a gate
  - placing a device (`CmdAddDeviceToBoard`)
  - nets: add, rename, merge (`CmdNetSignalAdd/Edit`, `CmdCombineNetSignals`)
  - component instance properties (`CmdComponentInstanceEdit`)
  - symbol/device placement (`CmdSymbolInstanceEditAll`, `CmdDeviceInstanceEditAll`)
  - device set component/package
  - metadata setters
- **Read side:**
  - `get` returns metadata plus the full S-expression of the element, schematic, board or circuit (existing `serialize()`).
  - A few computed, structured reads: schematic pin positions/nets, board pad geometry in board coordinates (`BI_Pad::getGeometries()`), board airwires, and the netlist (already exists).
- **Bridge responsibilities:**
  - name and designator resolution, library search via `query_sql`
  - geometry such as `board_query` overlap checks and splitting traces for T-junctions
  - stub wires and labels, layout helpers
  - default output job set, design rule presets
  - JSON ↔ S-expression conversion and mm ↔ nm conversion

### Draft class list and backing commands

| Class                                                                    | Methods (draft)                                                                                                                                                   | Backed by                                                                                                                    |
| ------------------------------------------------------------------------ | ----------------------------------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------- |
| Protocol, Workspace, RemoteLibrary, UndoStack, RuleCheck, GraphicsExport | unchanged (UndoStack and RuleCheck extended to accept library tab handles)                                                                                        | existing                                                                                                                     |
| WorkspaceDb                                                              | `wait`, `query_sql`, `get` → element S-expression                                                                                                                 | existing + `serialize()`                                                                                                     |
| Library                                                                  | `create(path, name, …)`                                                                                                                                           | extracted from `CreateLibraryTab`                                                                                            |
| SymbolEditor / PackageEditor / ComponentEditor / DeviceEditor            | `list`, `open`, `create`, `get`, `set` (metadata), `edit`, `save`, `close`; DeviceEditor `set` also takes component/package                                       | `CmdListElementInsert/Remove`, `Cmd*Edit`, refactored `DeviceTab` methods                                                    |
| ProjectEditor                                                            | existing, plus `get_circuit` (S-expression), `set(output_jobs)`                                                                                                   | `CmdProjectEdit`                                                                                                             |
| SchematicEditor                                                          | `create`, `get` (S-expression), `remove`, `get_pins`, `edit` (`netsegment`, `polygon`, `text`)                                                                    | `CmdSchematicAdd/Remove`, ProjectLoader split, `CmdSchematicNetSegmentAdd`, `CmdCompSigInstSetNetSignal`, scene-free remover |
| BoardEditor                                                              | `create`, `get`, `set` (layers, thickness, rules), `remove`, `get_pads`, `get_airwires`, `edit` (`netsegment`, `polygon`, `stroke_text`, `hole`, `zone`, `plane`) | `CmdBoardAdd/Remove/Edit`, `CmdBoard*Add`, `CmdRemoveBoardItems`                                                             |
| SymbolInstance                                                           | `add` (exists), `add_gate` (exists), `set` (position/rotation/mirror)                                                                                             | existing glue, `CmdSymbolInstanceEditAll`                                                                                    |
| ComponentInstance                                                        | `set` (name, value, attributes, device/part), `remove`                                                                                                            | `CmdComponentInstanceEdit`, scene-free remover, `CmdRemoveBoardItems`                                                        |
| DeviceInstance                                                           | `add`, `set` (position/rotation/side/footprint)                                                                                                                   | `CmdAddDeviceToBoard`, `CmdDeviceInstanceEditAll`, `CmdReplaceDevice`                                                        |
| Net                                                                      | `add(name?)`, `set(name)`, `merge`, `remove`                                                                                                                      | `CmdNetSignalAdd/Edit/Remove`, `CmdCombineNetSignals`                                                                        |
| OutputJobs                                                               | `run(project, jobs?)`                                                                                                                                             | `OutputJobRunner`                                                                                                            |

## Questions

**Q1: Item data format (the key decision)**
- **(a) S-expression snippets** for item payloads. Structured maps stay for call arguments, metadata and computed reads.
  - Pros: almost no conversion C++; validation by parsers that every file load already exercises, so the risk is the same as opening a hand-edited file; full feature coverage from day one (arcs, custom pad outlines, every property), which covers "real polygon handling" with no extra C++; reads and writes have the same shape.
  - Cons: the API is tied to the file format version; units are mm decimals instead of the RPC's nm integers; parser error messages are less helpful; the bridge needs an S-expression reader/writer (~100 lines).
- **(b) Structured maps** for every item type.
  - Pros: stable, self-documenting, consistent units.
  - Cons: roughly 25 hand-written to/from converters (around 1000 lines of glue, each a possible bug); each new feature such as arcs or custom pads needs more C++.
- **(c) Hybrid:** S-expression for writes, structured maps for reads.
- **Recommendation: (a).**

**Q2: Granularity of library element edits**
- **(a) Item-level `edit`** (add/update/remove items). Every change is visible and undoable in the open editor.
- **(b) Whole-element `set_content(sexpr)`** with a server-side diff. Convenient, but the diff is clever logic.
- **Recommendation: (a).** For (b), the existing `CmdSymbolReload` / `CmdPackageReload` only reload from disk, so they don't help.
- `update` would be implemented as remove + insert at the same index with the same UUID. That keeps pin and pad UUIDs stable, which component and device maps depend on.

**Q3: Library editor lifecycle**
- `open(path | uuid)` opens the element in the current window. If a tab for it is already open, it returns that tab's handle, like `ProjectEditor.open`.
- `create(library_path, …)` creates a New-mode tab, opening the `LibraryEditor` implicitly.
- `save` would be a new throwing variant of the tab's save. `close` would use `closeEnforced()` and discard unsaved changes, like `ProjectEditor.close`.
- Read-only (remote) libraries → `UnexpectedState`.
- `LibraryElementEditor.list` (static) returns all open element tabs with their type, UUID, path, dirty flag and whether the tab is the active one. This is how the agent finds "this package".
- Sub-questions:
  - (i) Should tabs created via RPC skip the wizard mode? Recommendation: yes.
  - (ii) If the user is in the middle of a tool and a command group is active: fail with `UnexpectedState`, or abort the tool like `commitUiData()` does? Recommendation: fail.
  - (iii) Should a library handle exist at all? Recommendation: no, a library path argument is enough.

**Q4: Sharing primitives between symbol, package and board**
Recommendation: the same method name and shape (`edit`) and the same S-expression item formats, but separate classes per editor, with a shared C++ template helper for the list operations. One generic class dispatching on handle type would put all of it in one large file.

**Q5: Schematic wiring**
- `SchematicEditor.edit(add: [netsegment])`:
  - The S-expression contains the net UUID, junctions, lines anchored to `(symbol, pin)` or a junction, and labels.
  - The C++ first sets the net on unconnected pins (`CmdCompSigInstSetNetSignal`), then adds the segment. Pins already on another net cause an error, raised by the core.
  - Many-to-many wiring and replacing a segment atomically are then natural.
- Nets are referenced by UUID: the bridge calls `Net.add` first. That makes two undo entries, which is acceptable.
- Sub-questions:
  - (i) Replace semantics:
    - **(a)** `update` with the same UUID: plain remove, then add, then disconnect pins that lost all wires, reusing `disconnectComponentSignalInstance()`. About 25 lines of glue, the riskiest piece.
    - **(b)** Remove the old UUID and add the new one in the same call, executed add-first. No new logic, but replaced segments get new UUIDs.
    - Recommendation: **(b)**.
  - (ii) If a segment's wires are not all connected to each other:
    - reject it (needs a connectivity check)
    - split it with the existing `SchematicNetSegmentSplitter`
    - leave it to the bridge
    - Recommendation: leave it to the bridge and document it.

**Q6: `schematic_move_part` and `schematic_set_part_text`**
- Recommendation: a `SymbolInstance.set` setter only. Attached wires follow the pins automatically; the bridge cleans up with a segment replace.
- Drop `schematic_set_part_text` for now. Symbol texts live inside `SI_Symbol`, and remove + add on a symbol instance is too risky.

**Q7: Board edits**
- Board outline and cutouts become one generic `polygon` item on `brd_outlines` / `brd_cutouts`.
- `board_route` and `board_add_via` become one `netsegment` item (vias, junctions, traces with pad/via/junction anchors). It is built with the extracted `ProjectLoader` code and `CmdBoardNetSegmentAdd`.
- Extending a route means: the bridge reads the segment, modifies it, and replaces it using the Q5(i) semantics; splitting a trace for a T-junction happens in the bridge.
- Board trace removal never disconnects anything in the circuit, so the board side has no tricky logic. Recommendation: yes to both.

**Q8: Pad geometry**
- Option 1: `BoardEditor.get_pads` in C++, a simple getter over `BI_Pad`.
- Option 2: the bridge transforms library footprint pads itself, which needs the device transform and a rebuilt pad-geometry computation.
- Recommendation: the C++ getter.

**Q9: Refactoring existing GUI/core code**
Are you OK with the refactors from finding 5? GUI behaviour would stay unchanged:
- non-interactive tab open/create/save
- library creation extracted from `CreateLibraryTab`
- the `DeviceTab` component/package change logic extracted
- scene-free `CmdRemoveSchematicItems`
- the `ProjectLoader` create/add split

Without them, the RPC would need to duplicate this code or depend on open tabs and scenes. Recommendation: yes.

**Q10: UUIDs for new items**
- Client-generated, inside the S-expression; the server rejects duplicates.
- Objects that don't exist yet are then referenced by their client UUID within the same call, so names are never needed. Server-generated UUIDs would need index-based mapping in C++.
- Names stay unavoidable only for layers (layer IDs), library paths and new net names.
- Recommendation: client-generated.

**Q11: Output jobs and planes**
- `OutputJobRunner` is synchronous, so it blocks the GUI for a few seconds. Should we accept that for now? Recommendation: yes.
- Default jobs: the bridge sends them through `ProjectEditor.set(output_jobs: sexpr)` (no C++), or a C++ helper `add_default_jobs` (~15 lines copied from the mcp branch). Recommendation: the bridge.
- Planes:
  - an async `BoardEditor.rebuild_planes` (waits for the existing `planesUpdated` signal), or
  - `OutputJobs.run` rebuilding the planes itself.
  - Recommendation: the separate method.

**Q12: Component and symbol placement**
- Keep the existing combined `SymbolInstance.add` (component and first gate in one call) plus `add_gate` for further gates? This is already implemented and handles multi-gate components.
- The alternative is a split into `ComponentInstance.add` and `SymbolInstance.add`: cleaner, but two undo entries for every part.
- Recommendation: keep the existing methods.

**Q13: Board settings**
- `BoardEditor.set` with structured inner layer count and thickness, and design rules / DRC settings as S-expression, via `CmdBoardEdit`.
- Manufacturer presets stay in the bridge.
- Should these go in, or is the default board setup enough for now?

Out of scope unless you say otherwise: buses, images, net classes, assembly variants, project library management, and the library element 3D models.