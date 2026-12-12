# Phase 1: Analysis and proposal for the LibrePCB MCP server

I read `response2.md`, `rpc_server.md`, all of `rpc/api/*.yml` and the old tool JSON (58 tools, about 52 KB / 13k tokens of descriptions). I also looked at the rust-core/cbindgen/Corrosion setup, the CLI, the `dev/rpc-client` and `dev/librepcb-mcp` Python PoCs, and parts of the `mcp-server` branch. I haven't implemented anything yet.

## 1. Architecture

```
MCP client ──stdio JSON-RPC──▶ librepcb-cli mcp
                                 │ C++: parse args, load/create the client key, call FFI
                                 ▼
                     rust-core::mcp  (MCP layer, tools, conversion logic)
                                 │
                     librepcb-rpc   (new crate: RPC client, no MCP, no rust-core)
                                 │ TCP 127.0.0.1:19536, MessagePack
                                 ▼
                          LibrePCB GUI (RPC server)
```

- **`libs/librepcb/librepcb-rpc-rs/` (crate `librepcb-rpc`):**
  - Message codec with the 32 MiB limit, built on `rmp`/`rmpv` (both already used).
  - A blocking `Client`: one reader thread, a map of pending msgids, and `call(method, params, on_progress) -> Result<Value, RpcError>`.
  - Rolling merge of streamed results, cancel, handshake and Ed25519 signing via `ed25519-compact` (already a dependency; signing works without new features).
  - The codec is duplicated from the server (about 60 lines), because the crate must not depend on rust-core. They can be merged later.
- **`rust-core/src/mcp/`:**
  - Hand-written JSON-RPC over stdio. One reader thread reads stdin and runs each `tools/call` on a worker thread, so `ping` and cancellation keep working while LibrePCB is busy or waiting for the user.
  - Writes to stdout go through a mutex.
  - It also holds the session (connection state machine), the S-expression text ↔ `SExpr` conversion, the name→UUID resolvers, and the tools.
- **FFI:** `ffi_run_mcp_server(key_seed_hex: &QString, version: &QString) -> i32`. It blocks until stdin hits EOF.
- **C++:** an `mcp` command in `CommandLineInterface` (about 50 lines) and linking `LibrePCB::RustCore` into the CLI.
  - The CLI already sends Qt logging only to stderr. The `mcp` path never calls `print()`.
  - Rust uses only `eprintln!` for logs.

**Why not an MCP SDK:** the official `rmcp` crate pulls in tokio, futures, schemars and more. The subset we need (`initialize`, `ping`, `tools/list`, `tools/call`, `notifications/cancelled`, progress, and optionally `resources/*`) is about 300 lines by hand.

**Dependencies:** `serde_json` is already in `Cargo.lock` (via interactive-html-bom). I'd use `serde_json::Value` with no derive. Base64 for images and the PRNG for UUIDs would be hand-written, about 20 lines each, with the PRNG seeded from std's OS-random `RandomState`. That means no new crates (key seed: see Q7).

## 2. Tool surface draft (35 tools)

The design is a hybrid:
- **Composite tools** cover the frequent, error-prone paths. They use mm and degrees, designators and names.
- **Generic `get_content`/`edit`** cover everything else. They take S-expressions as **text** in file format and mm: LLMs read and write this far better than nested JSON arrays, and it uses fewer tokens.
- **Placeholders** in that text are resolved by the bridge, so agents never invent UUIDs or look them up:
  - `$new` / `$new:name` → a fresh v4 UUID. The same name gives the same UUID within one call, and the mapping is returned.
  - `$net:GND`, `$part:U1`, `$symbol:U1A`, `$pin:U1A.VCC`, `$pad:U1.3`
  - In library editors: `$pad:3`, `$signal:VCC`, `$footprint:default`
- **Targets** are addressed by name: `project` (default: the only open one), `sheet`/`board` (name or index, default: the first), `library_element` (name/UUID, default: the editor currently shown). No handles are exposed and nothing is cached: every call re-reads through RPC.

| #     | Tool                                                                   | Purpose                                                                                                                                                      | RPC methods                                                                                    |
| ----- | ---------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------ | ---------------------------------------------------------------------------------------------- |
| 1     | `status`                                                               | Connection state, app version, workspace, open projects (sheets, boards, counts, dirty, undo text), open library editors                                     | Workspace.get, ProjectEditor.list/get, UndoStack.get, LibraryElementEditor.list                |
| 2     | `help(topic)`                                                          | Workflows, S-expression templates per item type, layers, conventions, RPC reference per class                                                                | none (embedded text)                                                                           |
| 3     | `library_search`                                                       | Keyword search by type (devices also by MPN), paging                                                                                                         | WorkspaceDb.query_sql                                                                          |
| 4     | `library_get`                                                          | Symbol pins; component signals, variants, gates, devices; package pads, footprints; device pinout, parts (`raw` option)                                      | WorkspaceDb.get, query_sql                                                                     |
| 5     | `library_list_remote`                                                  | Remote libraries with installed/online versions                                                                                                              | RemoteLibrary.list                                                                             |
| 6     | `library_install`                                                      | Install/uninstall by name or UUID, then wait                                                                                                                 | RemoteLibrary.list/apply, WorkspaceDb.wait                                                     |
| 7     | `library_create`                                                       | New local library                                                                                                                                            | Library.create, WorkspaceDb.wait                                                               |
| 8–11  | `symbol_create`, `package_create`, `component_create`, `device_create` | Same as the old tools (body, courtyard, legend, pin-1 mark, texts, signals from pins, pad→signal by name)                                                    | *Editor.create/set/edit, RuleCheck.run, LibraryElementEditor.save/close, WorkspaceDb.wait      |
| 12    | `library_element_save`                                                 | Save an editor (optionally close it), then wait                                                                                                              | LibraryElementEditor.save/close, WorkspaceDb.wait                                              |
| 13    | `project_create`                                                       | Project with sheet "Main", board "default", rectangular outline, default output jobs                                                                         | ProjectEditor.create, SchematicEditor.create, BoardEditor.create/edit, OutputJobs.add_defaults |
| 14–16 | `project_open`, `project_save`, `project_close(save?)`                 |                                                                                                                                                              | ProjectEditor.open/save/close                                                                  |
| 17    | `project_set`                                                          | Metadata and attributes; add/remove sheets and boards                                                                                                        | ProjectEditor.set, Schematic/BoardEditor.create/remove                                         |
| 18    | `undo(target, redo?, steps?)`                                          |                                                                                                                                                              | UndoStack.undo/redo                                                                            |
| 19    | `parts_list(designators?)`                                             | Compact table. With filter: details (pins with position and net, board placement, pads). Replaces parts_list, part_get, board_get_part                       | get_circuit, SymbolInstance.list, BoardEditor.get/get_pads, query_sql                          |
| 20    | `netlist_get(nets?)`                                                   | Net → `R1.1`, `U1.VCC` pins and board pads                                                                                                                   | get_circuit, SymbolInstance.list                                                               |
| 21    | `parts_add` (batch)                                                    | Component and device by name, all or chosen gates, returns pins                                                                                              | query_sql, WorkspaceDb.get, SymbolInstance.add/add_gate                                        |
| 22    | `parts_modify` (batch)                                                 | Designator, value, attributes, device/part, move/rotate/mirror, remove                                                                                       | ComponentInstance.set/remove, SymbolInstance.set                                               |
| 23    | `schematic_connect` (batch)                                            | Connect pins as label stubs or wires through corners; `disconnect`                                                                                           | Net.add/merge, SchematicEditor.get/edit, SymbolInstance.list                                   |
| 24    | `net_rename`                                                           | Merges into an existing net of that name                                                                                                                     | Net.set/merge                                                                                  |
| 25    | `board_setup`                                                          | Get/set outline (rectangle or polygon), inner layers, thickness, single design-rule/DRC keys                                                                 | BoardEditor.get/set/edit                                                                       |
| 26    | `board_place` (batch)                                                  | Place or move by designator, top/bottom, lock                                                                                                                | DeviceInstance.add/set                                                                         |
| 27    | `board_route` (batch)                                                  | Traces from pad, via or position (T-split), through corners; vias; default widths; quick clearance check                                                     | BoardEditor.get/get_pads/edit, RuleCheck.run(quick)                                            |
| 28    | `board_items(rect?, net?, types?, layer?)`                             | IDs, positions and free layers in a rectangle. Replaces board_list_items and board_query                                                                     | BoardEditor.get/get_pads                                                                       |
| 29    | `board_status`                                                         | Unplaced parts, air wires per net                                                                                                                            | get_airwires, get_circuit, BoardEditor.get                                                     |
| 30    | `get_content(target, types?, uuids?)`                                  | Raw S-expression text (truncated with a hint)                                                                                                                | Schematic/BoardEditor.get, LibraryElementEditor.open/get, get_circuit                          |
| 31    | `edit(target, scope?, set?, add, update, remove)`                      | Generic editing with placeholders: planes, zones, texts, holes, cutouts, device texts, polygons, custom wires, any library element item; device pinout/parts | Schematic/Board/Symbol/Package/ComponentEditor.edit, *Editor.set                               |
| 32    | `run_checks(target, quick?, approve?, unapprove?)`                     | ERC, DRC or library check; messages with stable IDs (the hash handle) and location boxes in mm                                                               | RuleCheck.set/run                                                                              |
| 33    | `render(target, region?, layers?, side?, realistic?, dpi?)`            | Image content plus the pixel↔mm mapping                                                                                                                      | GraphicsExport.run/get_layers                                                                  |
| 34    | `output_jobs_run(jobs?)`                                               | Adds default jobs if there are none, rebuilds planes, runs, lists files and warnings                                                                         | OutputJobs.*, BoardEditor.rebuild_planes                                                       |
| 35    | `rpc_call(method, params)`                                             | Last-resort passthrough (raw units), documented via `help("rpc:Class")`                                                                                      | any                                                                                            |

**Old → new:** 39 old tools merge into new ones, 15 are kept but adapted, and 4 are dropped.
- **Merged:** part_get/board_get_part → `parts_list`; erc/drc run+approve → `run_checks`; render_* → `render`; board_add_plane/keepout/text/hole/cutout, board_set_part_text, board_modify_item, board_remove_items, schematic_add_text, schematic_disconnect → `edit` (with templates) and `schematic_connect`; board get/set settings and set_outline → `board_setup`.
- **Dropped:**
  - `workspace_open` and `net_class_set`: no RPC for them.
  - `schematic_set_part_text`: you decided to drop it earlier.
  - The manufacturer presets in `board_set_settings`.
- **Expected context cost:** about 30 KB, versus 52 KB before. The S-expression templates live in `help`, not in the tool descriptions.

**Logic to re-implement in Rust, in simplified form:**
- **`board_items`:** bounding-box overlap instead of real polygon clipping (the old one was about 300 lines of C++ built on clipper). Device boxes come from their pads, because courtyards are not available (see P3).
- **`board_route`:** resolve anchors, split a trace for a T-junction, merge two segments into one when a trace connects them (see P4), and take default widths from `design_rules`.
- **`schematic_connect`:** stub direction from the pin rotation, net decision and merge, and the wire path.
- **The four `*_create` geometry helpers** (body, courtyard, legend).

**Instructions structure:**
- **Server `instructions`** (about 3 KB): what the tools do, the connection/authorization behaviour, units and coordinates (mm, degrees, Y up, 2.54 mm schematic grid), addressing and placeholders, workflow order (libraries → elements → parts → wiring → ERC → board setup → placement → routing → planes → DRC → render → output jobs → save), verification habits, pitfalls (save and wait before using new elements; save the project), and a list of `help` topics.
- **Tool descriptions:** what the tool does, when to use it, and its main pitfall.
- **`help` topics:** the long reference material, loaded only when needed.

## 3. Connection lifecycle (recommendation)

- **Startup:**
  - Connect and authenticate in the background right away, so the GUI's "Accept Connection" notification appears while the agent is still reading the tools.
  - Retry every 3 s while LibrePCB can't be reached.
  - Never block `initialize` or `tools/list`.
- **Tool call while waiting for the user:**
  - The call waits up to 20 s, then returns an error that tells the agent to ask the user to click "Accept Connection" in LibrePCB and then retry.
  - The `authenticate` request stays open, so a later click still counts.
  - The bridge never stacks up several requests.
- **Not reachable:** immediate error ("LibrePCB is not running or its RPC server is disabled", with how to enable it).
- **Denied (error 33):** an error that tells the agent to ask the user. The bridge only tries again on the next tool call.
- **GUI closed mid-session:**
  - Calls in progress fail with "connection lost; the change may or may not have been applied, check with status/undo".
  - The next call reconnects; known keys are accepted silently.
  - If the session UUID changed, the result says once that LibrePCB was restarted.
- **Long calls:** RPC progress notifications are forwarded as MCP `notifications/progress` when the client sends a progress token. This keeps clients that reset their timeout on progress from timing out. MCP cancellation is mapped to RPC cancel.
- **Port:** only 19536. The bridge checks that the server reports `server == "librepcb"`.

## 4. Size estimate (Rust unless noted)

| Component                                                                             | LoC             |
| ------------------------------------------------------------------------------------- | --------------- |
| C++ `mcp` command, key file, CMake                                                    | 80              |
| FFI                                                                                   | 40              |
| `librepcb-rpc` (codec, client, auth, errors, unit tests)                              | 600             |
| MCP stdio layer (threads, cancel, progress)                                           | 350             |
| Session (connect state machine, error mapping)                                        | 250             |
| S-expression text ↔ tree, tree query helpers, placeholders                            | 400             |
| Resolvers (project, sheet, board, editor, designator, pin, pad, net, library element) | 350             |
| Library tools, including the 4 composites                                             | 1300            |
| Project, schematic and circuit tools                                                  | 800             |
| Board tools (route, items, setup, place, status)                                      | 1000            |
| Checks, render, output jobs, generic get/edit, passthrough                            | 400             |
| Instructions, descriptions, help texts                                                | 900             |
| Mock RPC server (Rust example binary in the client crate, scripted from JSON)         | 250             |
| **Total**                                                                             | **about 6,700** |

## 5. Problems found in the RPC API

1. **(Blocker for UX) There is no GUI switch for the RPC server.** It can only be enabled through `enable_rpc_server` in the workspace settings. Fix: a checkbox in the workspace settings dialog.
2. **`get_circuit` has no signal names** (only library signal UUIDs), and the project library can't be read over RPC. Effects:
   - The bridge falls back to `SymbolInstance.list` pin names.
   - Component and device names come from the workspace, so they're missing for projects whose parts aren't installed.
   - Fix: `ProjectEditor.get_library_element(type, uuid)`.
3. **Device courtyards and outlines aren't available on boards**, so placement checks are only approximate. The same fix as #2 would solve this.
4. **There is no atomic way to merge two board net segments.** "Trace ends refer to items of the same segment", and edits are applied add → update → remove. The bridge would have to add a merged copy with new UUIDs and remove both old segments, which briefly attaches pads twice. This needs checking in the GUI, or a rule from the server.
5. **The `authenticate` request gives no signal while it waits for the user.** Fix: send a notification `{message: "waiting for user confirmation"}`, so clients can tell the difference and tell the agent.
6. **`RuleCheck.set` returns `InternalError` on success for DRC** (known bug), and its spec has no `result`. I'd add a temporary workaround in the bridge.
7. **Minor:**
   - `ProjectEditor.list` has no `current` flag, so "this board" can't be resolved.
   - `uuid`/`path` in `WorkspaceDb.get` and `LibraryElementEditor.open` are typed as required but described as optional.

## 6. Questions

1. **Binary:** add `librepcb-cli mcp` (recommended: no new executable to package or sign) or a standalone pure-Rust `librepcb-mcp` (no Qt startup, but a new packaging path)?
2. **Tool surface:** the hybrid above (recommended), or more dedicated tools for board items (add_plane, keepout, text, hole: +8 tools, about +700 lines, more context)?
3. **S-expressions for the agent:** as text with `$…` placeholders (recommended), or as JSON nested arrays?
4. **Passthrough:** include `rpc_call` (recommended, marked last-resort), or leave it out?
5. **Library element composites:** keep the four `*_create` tools (recommended)? By default they would save, close the tab and wait (recommended), with a `keep_open` option. Or should tabs stay open for the user?
6. **Client key:** C++ creates it with `QRandomGenerator::system()` at `<AppDataLocation>/rpc-client-key` and passes the seed (recommended, no new crate), or Rust uses the `getrandom` crate?
7. **Resources/prompts:** only the `help` tool, mirrored as MCP resources (recommended, about 20 lines), and no prompts? Many clients (e.g. Claude Desktop) don't let the agent read resources by itself, which is why `help` is a tool.
8. **Waiting for authorization:** is 20 s per tool call OK? Should progress and cancellation be mapped from the start (recommended)?
9. **P1 (the missing switch):** should the "not reachable" error tell the user to edit `enable_rpc_server` in the workspace `settings.lp` for now? Or will you add a GUI switch, which I could also do as one small, separate C++ change?
10. **Dropped tools:** do you agree with dropping `workspace_open`, `net_class_set`, `schematic_set_part_text` and the DRC manufacturer presets?
11. **Mock server:** a Rust example binary in `librepcb-rpc` (recommended), or something else?



--------------------------------------------------------------------------------

General notes:
- Don't build UUIDs by hand. Use a library for this (ideally something
  lightweight).
- Just in case it would be trivial, the mcp rust code may even be in a separate
  crate, e.g. `libs/librepcb/librepcb-mcp-rs`, referenced by `rust-core` so we
  still can use the existing FFI mechanism. It would be nice separation, but
  only do this if it's trivial and reasonable.

Problems resolutions:
1. Just assume there is a "Enable RPC Server" in the workspace settings GUI.
   I will add it soon.
2. Add it to your implementation phase (phase 2) to also implement the
   missing RPC methods and their C++ implementations. Just the implementation,
   until the build succeeds - no tests.
3. Get this fixed by #2.
4. If that is a real problem, maybe just call edit(remove) first to remove the
   whole segment, and then edit(add) to add the new one? For now it's not a
   problem if this leads to two undo commands.
5. Good point, I've now implemented the message in C++.
6. I've adjusted the C++ implementation of RuleCheck.set. It now succeeds
   (no error anymore), but still doesn't work. Handle it in the bridge
   accordingly (e.g. mention in instructions that it doesn't work yet).
7. I've adjusted the C++ implementation. ProjectEditor, schematics and boards
   have now a "current" property. Just adjust the yml accordingly und feel free
   to use those new properties.

Answers to questions:
1. librepcb-cli mcp as recommended
2. hybrid as recommended
3. s-expressions as recommended
4. yes, as recommended
5. as recommended
6. i don't understand, what client key do you mean?
7. no opinion. just do what makes sense.
8. maybe wait up to 30s. progress and cancellation, yes.
9. as answered above
10. agree
11. as recommended. however, it may also be done in python, if that is much simpler

Summarize your new conclusions, i.e. what will differ from your last summary.
Ask the remaining questions, if any. Then wait for my confirmation before
starting the implementation.
