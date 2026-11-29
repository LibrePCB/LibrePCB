# Task: Design a low-complexity RPC API for LibrePCB (MCP use-case)

## Context

I am developing an RPC interface for LibrePCB. The goal is to enable access to
LibrePCB from AI agents (through an RPC<->MCP bridge), and later also to act as
a general-purpose interface for plugins, script interpreters etc. to
control/automate the LibrePCB GUI application.

Important: the RPC **remote-controls the running GUI application**. It is not
a headless library. Objects are created and modified the same way a user would
do it: by opening editors (project editor, schematic/board editors, library
element editors) and executing undo commands on their undo stacks.

Relevant files:
- `rpc/api/api.yml` (and other files in that dir): single source of truth for
  the RPC API
- `libs/librepcb/editor/rpc/api/`: C++ implementations of the RPC methods
- `dev/doxygen/pages/rpc_server.md`: RPC protocol specification (draft)
- `dev/doxygen/pages/rpc_guidelines.md`: RPC protocol guidelines (draft)
- `dev/plans/rpc-server.md`: architecture plan (draft)
- `rpc/librepcb-mcp-tools.json`: reference set of MCP tools, known to be
  complete enough for prompts like the example below (see "Reference" section)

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

claude --resume 7c92d3ca-a9f3-4e78-bd9c-c83d25e58991
"LibrePCB RPC API for MCP"
