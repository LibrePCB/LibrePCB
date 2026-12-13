# Task: Design a low-complexity RPC API for LibrePCB

## Context

I am developing an RPC interface for LibrePCB. The goal is to enable access to
LibrePCB from AI agents (through an RPC<->MCP bridge), and later also to act as
a general-purpose interface for plugins, script interpreters etc. to
control/automate the running LibrePCB GUI application.

Relevant files:
- `libs/librepcb/editor/rpc/`: C++ implementation of the RPC
- `dev/doxygen/pages/rpc_server.md`: RPC protocol specification (draft)
- `dev/doxygen/pages/rpc_guidelines.md`: RPC protocol guidelines (draft)
- `dev/plans/rpc-server.md`: architecture plan (draft)
- `rpc/api/api.yml` (and other files in that dir): single source of truth for
  the RPC API

## Problems

Now I don't like the current architecture of the permission prompting system:
- Overall it seems too complicated, requires a lot of code and is hard to
  understand. I wonder of it wouldn't make things simpler if every request is
  executed asynchronously, i.e. makeAsync() being the (enforced) standard
  (but ideally still being able to detect missing request handling, so we can
  send `RpcInternalError` automatically). Maybe some generic concept, which
  just puts every new request into the pending queue, and on any permission
  change, all pending requests will be updated accordingly (released for
  execution, or rejected with AccessDenied)? Maybe the `RpcRequest` needa
  a mechnism to put itself into a "waiting for permission" mode, which can
  also be triggered from within the request? I don't know. Figure out what
  would be a clean, simple, robust solution with low complexity. If multiple
  viable ways exist, list me all of them, weight their
  advantages/disadvantages, and tell me your recommendation.
- While a request is waiting for user approval, any other request requiring
  an improval too, fails. This is not acceptable. A pending approval shall
  queue *all* requests which need approval, and the approval shall release
  (execute) all of them in order then. It is fine for now that the GUI asks
  every approval separate (no batch approval needed for now).
- The class `RpcClients` mixes up several things and feels like an ugly
  architecture. Also it binds the `slint::Model` only to the connected
  clients, and ignores the disconnected clients which have a workspace
  settings entry. The `slint::Model` shall be extraced into a separate class
  (e.g. `RpcClientsModel`), and shall contain only the UI logic, but listing
  *any* of (in this order) *new connection requests*, *connected clients*,
  and *disconnected clients*.
- The UI does not scale well when many clients are connected. It needs a paged
  view (carousel like), where the user can navigate left/right to scroll
  through all clients, showing the connection status of each client
  (new/connected/disconnected).

# Tasks

Analyze the current architecture and figure out ways how to improve it
(cleaner, simpler, robust, less code) and present me the improvement ideas.
Do not implement anything, just explain what needs to be done. You may also
question the current protocol specification about the permission system - if
you have better ideas to approach permissions in a way as simple as possible,
but still powerful enough to limit the power of RPC clients, and suitable for
the MCP use-case but also for plugins, make me a proposal too.

---

Notes:
1. Approving a permission which is configured to "ask", shall *not* change the
   workspace settings from "ask" to "allow"! A permission set to "ask", which
   was accepted by the user, shall be granted only while the client is connected.
   After the next disconnect, that permission shall be dropped (i.e. grant on
   "ask" scopes is only a temporary grant). However, for path-specific
   permissions (project:write, library:write etc.) which are set to "ask", shall
   grant the permissions persistently, but only for that path. Or is that
   confusing? Somehow I don't like the different behavior of "ask" depending
   on the kind of scope (path-related or not), but would there be a better
   way to approach this?
2. I think your proposed solution A) sounds not bad. But a separate method
   `<method>_requirements()` sound not practicable to me, since some of the
   passed arguments have to be evaluated multiple times then (duplicate code,
   risk of inconsistency). Somehow I think it would be more acceptable to have
   command handlers of that structure (as a guideline):

   ```
   // Step 1: Arguments parsing
   // Step 2: Permission check -> return (preferred) or throw when interactive
   // Step 3: Command execution
   ```
   I think the risk of half-done execution is acceptable. But if you have
   other/better ideas, let me know. Actually, is that your option B)?
3. I wonder if we should remove the Notification popup entirely for the RPC
   use-cases, and instead pop up the RPC Clients panel automatically when
   any user interaction is required. Any clients which require a user
   interaction (whether new connection or new permission) will be listed first,
   with the oldest permission request shown in the client popup as some
   "Permission Request" panel, containing "Accept" and "Deny" buttons.
   Clicking any of them will dismiss that request, and show the next one (if
   any). What do you think?
4. Regarding enable_shared_from_this: Would you recommend to do it? Is it
   the cleaner / simpler design? I guess the risk of a forgotten request is
   the same as with the current supervisor approach?
5. Would it make sense to merge the free functions of RpcPermissions into
   RpcPermissionGate? Just a question...
6. The UI does not need to show the connection count per client (keep is simple).
   Also the public key does not need to be shown (for now). And btw,
   make sure not to use any font-size smaller that what we use typically, the
   texts look a bit too small.
7. Actions identified by key, not row index: Not sure, do we really need this?
   We often hold a std::vector<ItemData> in the model, so it *should* be
   guaranteed that the setter goes back to the right item. Generally I prefer
   actions to be handled through models, not as freestanding functions, when
   possible & reasonable.
8. In the UI, replace the "Remove" button by an IconButton with a trash
   can, on the right side of the client name.
9. In the UI, remove the footer. Move the legend labels inside the content
   panel (bottom left).
10. UI: You want to add a Disconnect button? Why do we need that? If not
    needed, don't add it.
11. UI: OK, add "N requests waiting for approval", but no per-path grants.
    Instead, add a LinkText for "Forget granted directories" or similar (find
    a good name).
12. The scope "library:read" shall be implemented too. It may gate all methods
    which access workspace libraries, including sql_query.
13. Permission scopes shall be listed in the RPC yaml too, with scope name
    and a description. Documentation for it shall be generated. C++ shall get
    constants for the scopes, so we don't have to write the strings by
    ourselves in the command handlers (avoid using scopes which don't exist).
14. In the workspace settings file, rename the "path" node to "permissions",
    and make sure file paths inside the workspace are stored relative to the
    workspace root (for projects) or the workspace data directory (for
    libraries).
15. For library:read and project:read, visualize in the UI if these permissions
    are given anyway (e.g. grant & disable them whenever another permission is
    set?).
16. Ordering violation: I think, it's not a problem if requests which need
    no more permissions will overtake requests waiting for permissions?
    If a client sends multiple requests without waiting for their reply, I
    guess it is expected that a request may be processed before the previous
    request finished?
17. RpcAccessDenied: I think that's intended. Invalid proof needs no
    dedicated detection, I guess, since it should never occur in practice.
18. Regarding simplification of permissions system: What about a UI where
    each scope has a dropdown, plus a global checkbox:

    Projects: [none | read | write | admin]
    Local Libraries: [none | read | write | admin]
    Remote Libraries: [none | read | write | admin]
    [x] Allow client to ask for more permissions on demand

    "create" permission is now included in "write"; "admin" is meant for
    deletion of things, i.e. very destructive operations. Maybe this concept
    with one of none/read/write/admin is generic enough to also apply for any
    future RPC features? I *guess* we don't need the "deny" state anymore - if
    a user denies an on-demand request, the denial just stays valid for the
    lifetime of the connection, and is forgot after reconnect.

Incorporate these comments/ideas into the design and draft me a new architecture
& design concept, including your feedback, remaining questions, and
recommendations. Don't implement anything yet.

---

- "create" shall grant "admin" permission *for that project or library*,
  independent of the global project/library permission. A client which
  creates a library/element/project shall be able to remove that element
  later.
- remote_library:write should allow to uninstall libraries *if they are
  available for installation again*. Only uninstalling libraries not available
  online anymore, shall need admin permissions.
- Are there alternative name suggestions for `RpcPermissionGate`?
- How will the workspace settings file format look exactly with this system?
- Don't make the UI verbose with "will be remembered for this project" or
  "valid until the client disconnects". Keep it clean.
- Why renaming "scope" to "area"? Does "scope" not fit anymore? I feel like
  "scope" is more descriptive. Ah I see RpcScope still exists - maybe that
  should be RpcPermission? not sure. do we even need this struct?
  No overengineering.
- yml: No shorthands for read/write/admin. No overengineering.
- settings: rename ask_on_demand to permissions_on_demand
- settings: leave (permissions ...) nodes multiline (linebreak after the path)
- settings: with this new concept, would it be cleaner to swap the hierarchy?
  Instead of `(permissions "*" (project admin))`, maybe
  `(permissions (scope project) (path "*" admin))`?
  (each (path ...) on a separate line) - or maybe even more structured:
  `(permissions (scope project) (level read) (override "/project" admin))`
  (but keep the code still simple - if reasonable, pack the global level and
  the overrides in the same data structure)
- can/should we enforce the call to check() at runtime? I mean, if a method
  is set to "custom" in the yml, but the check is not done, it may lead to
  RpcInternalError automatically.
- Agree to the enum class State {}
- UI: Replace [Connected] by an icon only with color (new=info,
  connected=success, disconnected=error)
- BoardEditor.order needs only "write", not "admin". Close with unsaved
  changes also only needs "write". But discarding a backup needs "admin".
- For now, creating a new library or project is allowed to ask for permission
  (admin on that directory) if level is only "read" or "none". With "write",
  creation is allowed, and admin level on that directory is granted automatically.
- Defaults: project:read library:read remote_library:read, on demand yes
- Open once vs. enforce open: open-once is preferred, but only if it is not
  much more code. If clearly simpler, force-open would be acceptable.
- Active window only: Open on *all* windows. But only if that is not more
  complicated than active-window only.
- PartInformation and RemoteLibrary.list gate with "read" level
- Session scope: Per client key

Once again, Incorporate these comments/ideas into the design and draft me a new architecture
& design concept, including your feedback, remaining questions, and
recommendations. Don't implement anything yet.


---
- Change (permissions (scope project) (...)) to (scope project (...))
- Don't support per-library-element permission overrides as that would
  spam the workspace settings. The permissions of a library also apply
  to all of their contained elements. To delete a library element, admin
  will be required on the library. When creating a new library element,
  the client doesn't get admin automatically - it has to request it when needed
  (in contrast to a project).
- Prompt text: Don't do any magic to determine the prompt text. Just ask
  for "admin" rights, if that is what the handler requests.
- Does the access control object really belong to GuiApplication? Or could
  we keep it in RpcServer? Or if on the application, maybe at least pass it to
  the command handlers as method argument, so we don't have to do
  `ac = app.getRpcAccessControl()` every time? Implementing handlers shall be
  as easy as possible. One option could also be to make handler classes
  non-static, with the dispatcher creating a temporary handler object for
  each request, and make app/registry/request/etc. accessible as member
  variables? Think about it, but throw it away if that doesn't make sense.
- To make command handlers simple, maybe the approach with an custom
  exception for Deferred makes sense again? Instead of returning by hand.
  Your decision.
- RpcAccessControl sounds good.
- The "2 more requests waiting for approval" should be removed from the UI.
- Use existing theme colors, no theme extension. I think for an icon, you can
  use the base-text-* colors(?)
- Remote uninstall without list: threat as not available online -> admin right.
- Path matching: Always case-insensitive.

Does this make sense? Summarize only what changes to the previous design.
Post your remaining questions. Wait for my final approve to start the implementation.


To deliver the RPC API as fast as possible, we focus on the MCP use-case first.
The API is experimental and does not need to be stable or architecturally clean
yet. It may be refactored or replaced later, when more use-cases arise.

## Goal

Design an RPC API that **minimizes the complexity of the C++ implementation**
while still being complete enough for an AI agent to create libraries, parts,
projects, schematics, boards and production output files. Completeness
yardstick: the agent must be able to handle a prompt like *"Build me a PCB
which measures temperature and sends data over WiFi and generate all production
data from it."* It must also be possible to ask the agent for help with a
single library element, e.g. *"Help me design this package"* while the package
is open in the editor.

**What "minimal" means here:** it is about complexity, NOT about the number of
methods. Many trivial methods (getters/setters, plain data access) are better
than one clever method that contains a lot of logic. Judge each method by how
much non-trivial C++ it needs and how much risk it carries. Everything that can
live in the RPC<->MCP bridge instead of C++ is a win: searching, filtering,
geometry computation, name/designator lookups, convenience wrappers, layout
helpers, multi-step workflows. The bridge may be hacky for now. The C++ code
must be high quality, since a bug there can compromise the whole application,
so its risk surface must stay minimal.

## Design constraints (hard requirements)

- Reuse existing undo commands 100%. No new low-level logic, no bypassing the
  undo stack. **Every** modification goes through an undo stack, including
  library elements (symbols, packages, components, devices).
- Library elements are created/edited through their **editors** in the GUI (the
  RPC opens/creates the element in an editor, and modifications are executed on
  that editor's undo stack). This also applies when an agent creates library
  elements only for the purpose of building a project: the same API is used
  for both cases. Do not add a second, headless path that writes files directly.
- One RPC call = one undo entry. A call is applied fully or not at all.
  Many small undo entries per agent task are acceptable for now. Do NOT design
  a transaction/grouping mechanism (e.g. lock()/commit()). It may be added later,
  so don't make design choices that would prevent adding it, but don't
  build it or plan for it in the API.
- Address objects by UUID wherever possible/reasonable. No server-side
  handles, no object lifetime management, no risk of dangling pointers.
  (For editors, check how the existing API, e.g. ProjectEditor, already
  handles this and follow that pattern.)
- No overengineering and no unnecessary architectural constructs.
- Error reporting, GUI-thread execution and long-running operations are already
  solved and implemented in the protocol (see `rpc_server.md`). Use what is
  there; do not redesign it.
- Out of scope: workspace settings, `workspace_open` (the GUI app already has a
  workspace open), net classes, undo grouping/transactions, and other advanced
  topics not needed for the yardstick scenario.

## Reference: the existing MCP tools

`rpc/librepcb-mcp-tools.json` was extracted from a CLI-based MCP server
proposal: https://github.com/LibrePCB/LibrePCB/pull/1912 (Git branch
`mcp-server` in this repo). Treat the JSON as the primary reference for
*what capabilities are needed*.

The diff of that branch is large. Do **not** read it in full. The relevant code
is in `libs/librepcb/automation/` on that branch (~6k lines of tool code):
- `librarytools.cpp`, `schematictools.cpp`, `boardtools.cpp`, `projecttools.cpp`:
  one `"tool_name"` string literal per tool; the lambda below it is the
  implementation.
- `toolhelpers.cpp`, `designsession.cpp`: shared helpers.
- Ignore `tests/`, `mcpserver.*` and `mcpstdiotransport.*`.
Use `git diff --stat` and `grep -n '"<tool_name>"'` to find a tool, and read
only the tools you need, and only when the JSON is not enough to understand a
tool's behavior.

How that implementation differs from what we need:
- It runs **headless** with its own `DesignSession` (Workspace + Project +
  UndoStack). Ours runs inside the GUI app, so session handling does not carry
  over.
- Its schematic/board tools already use the existing `editor::Cmd*` undo
  commands (e.g. `CmdSchematicNetSegmentAdd`, `CmdBoardNetSegmentAdd`,
  `CmdRemoveBoardItems`). Use it as a catalog of which commands exist and how
  they are combined.
- Its library tools (`symbol_create`, `package_create`, `component_create`,
  `device_create`) build the element in memory and write it straight to disk,
  **without** undo stack. That is NOT acceptable for us (see constraints).
  Find out how the existing library editors (e.g. symbol/package/component/
  device editors) modify elements and which undo commands they use.
- It addresses objects by name/designator (`'U1.8'`, `'net:VCC'`, boards by name
  or index). We want UUIDs where reasonable. Flag where names are unavoidable
  (e.g. objects that do not exist yet).
- It bundles a lot of logic into single tools (e.g. `board_route` resolves pad
  designators, splits traces and applies default widths; `board_query` does
  geometric overlap computation). This is the kind of logic we want to move
  to the bridge, with the RPC offering simple primitives instead.

## Known problems with the existing MCP tools (requirements)

- `symbol_create` / `package_create` are heavily simplified (e.g.
  `bodyFrom`/`bodyTo`). Acceptable for an initial release, but real polygon
  handling is needed soon. Design so it can grow in that direction.
- `schematic_add_part` cannot handle multi-gate components. The replacement
  must support them.
- Schematic wiring (`schematic_connect` / `schematic_draw_wire` /
  `schematic_disconnect`) needs a refactoring: the API needs a way to draw new
  wires (all at once for a net segment) and a way to atomically *replace* a net
  segment, because removing individual wires would disconnect traces from pads.
- The schematic tools mostly add just stub wires ans a net label to each symbol
  pin, instead of routing proper wires from one part to another. The new
  API should not enforce/promote these stubs, but allow drawing any kind of
  many-to-many-pins wire like humans usually do.
- Removal of objects: boards have `board_remove_items`, but there is no removal
  for schematics, and none for library element objects. Removal is required
  everywhere.
- Library element editing needs to be designed for the editor-based approach
  (see constraints), for symbols, packages, components and devices.

## Open questions (evaluate, discuss trade-offs, give a recommendation, ask me)

These are ideas or unclear points, not decisions:

- Library editors: how should the API open/create a library element in its
  editor, how should modifications be addressed, and how are saving and closing
  handled? (Consider the lifetime and dangling-pointer risks of editors.)
- Can the same primitives (add/edit/remove polygon, circle, text, pin, pad, ...)
  be shared between symbol, package and board editing, or do they need to be
  separate?
- `schematic_move_part`: maybe just a symbol-instance property setter, plus the
  net-segment replacement for cleanup after move/rotate?
- `schematic_set_part_text`: maybe not needed for now?
- `board_set_outline` / `board_add_cutout`: combine into one generic polygon
  drawing method?
- `board_route` / `board_add_via`: combine? Rework via whole-net-segment
  replacement (remove + re-add)? Trace and via handling is complex, so find the
  simplest viable approach.

## Read side

If queries and computations live in the bridge, the RPC must provide the raw
data they need. Design the read side explicitly: the agent must be able to
inspect the current state (what's in this schematic, which symbols/pins exist,
where are the pads, which nets exist, what does this library element contain,
...). Prefer a few generic, trivial read methods that return plain data over
specialized query methods. Filtering, searching and computation belong in the
bridge, so make sure the returned data is rich enough for that (e.g.
geometry of pads/traces/outlines for `board_query`-like logic). The existing
`WorkspaceDb/query_sql` method is a good example for a simple RPC API to
provide generic, multi-purpose access to the workspace library database.
For now, it is good enough to have the raw SQL statements in the RPC<->MCP
bridge.

## Existing API

I think `api.yml` is already good in some areas (RemoteLibrary, maybe
ProjectEditor, GraphicsExport, RuleCheck, UndoStack), so those need little
change. Other areas are incomplete, badly designed and/or not implemented yet;
these are free for complete refactoring. Figure out by yourself which API
design leads to the lowest C++ complexity.

## Workflow

**Phase 1 - Analysis and proposal (do not write any YAML yet):**
1. Read the relevant files and the reference JSON/code (selectively, see above).
2. Check which existing undo commands / editor code paths are available to
   back each method, including those used by the library editors.
3. Report back with: a proposed API architecture (short), the open questions
   above plus any others you find, each with options, trade-offs and your
   recommendation.
Then stop and wait for my answers. Wherever several viable ways exist, ask
instead of assuming. Batch all questions in a single message.

**Phase 2 - Implementation (after my answers):**
Write the API into the YAML files in `rpc/api/` (overwrite them; I'm on a
dedicated branch), then deliver the summary below.

## Deliverables (Phase 2)

1. The updated YAML files.
2. A mapping table: every old MCP tool -> new RPC method(s), "handled in
   bridge" or "dropped" (with reason).
3. A decision log: each design choice, the alternatives rejected and why.
4. A rough implementation effort per RPC method: reuses existing command(s)
   (name them) vs. needs new C++ glue (describe briefly).
5. A short walkthrough of the temperature/WiFi scenario as a sequence of RPC
   calls (including reads and library element creation), proving that the API
   is complete.
6. A short walkthrough of the "help me design this package in the open editor"
   scenario.


--------------------------------------------------------------------------------

Q1: Generally I like the s-expression approach. But would it make sense to
    have a generic S-Expression <-> MsgPack Map converter, so we can transmit
    any S-Expression lossless over the wire, without needing an S-Expression
    library in the bridge? Or is that a bad idea?

Q2: Clearly (a).

Q3: (i) Yes, skip wizard mode.
    (ii) Choose whichever is easier to implement.
    (iii) Library path is enough.

Q4: Agree.

Q5: (i) (b)
    (ii) leave it to the bridge

Q6: Agree.

Q7: Agree.

Q8: Agree (C++ getter).

Q9: I agree when the modifications on existing code is minimal. But where it's
    really not much code to copy, compared to a refactoring, I'd prefer copy
    for now - we can refactor it later. Anyway, relying on open tabs (scene)
    is not an option.

Q10: Hmm generally I don't like client side UUID generation. But if it
     simplifies the C++ code a lot, I can accept it for now.

Q11: OutputJobRunner: Yes, can be blocking.
     Default jobs: Generate it in C++, copying code from OutputJobsDialog.
     Planes: BoardEditor.rebuild_planes sounds reasonable.

Q12: Agree, keep existing methods.

Q13: Your suggestion sounds good. But we don't need manufacturer presets
     for now. Default settings are usually good, but we still need a way
     to tweak certain parameters (e.g. copper clearance).

Out of scope: Agree for now.

Does this make sense? Any other questions open? Summarize the decisions and
the remaining open questions.


--------------------------------------------------------------------------------

R1: (a) - minimal refactor.
R2: Agree - the whole tree.
R3: Combined edit() is fine.
Go ahead.

session: "LibrePCB RPC API for MCP"
