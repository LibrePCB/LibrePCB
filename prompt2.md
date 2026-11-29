# Task: Implement the LibrePCB MCP server (RPC<->MCP bridge) in Rust

## Context

LibrePCB's GUI application contains an RPC server. It was designed in a previous
session ("LibrePCB RPC API for MCP") with one deliberate principle: the C++ side
exposes many *trivial* primitives (data access, thin wrappers around undo
commands), and all heavy/complex logic lives in a bridge outside of C++. You are
now building that bridge: an MCP server that lets AI agents (Claude Desktop, etc.)
control the running LibrePCB GUI by translating MCP tool calls into RPC calls.

Relevant files:
- `response2.md`: output of the "LibrePCB RPC API for MCP" session. It contains
  the mapping table "old MCP tool -> new RPC method(s) / handled in bridge" and
  walkthroughs of two scenarios (full PCB project; designing a package in an
  open editor). **Read this first**: it describes what the bridge has to do.
- `rpc/api/api.yml` (+ other files in that dir): the RPC API (single source of truth)
- `dev/doxygen/pages/rpc_server.md`: RPC protocol specification (transport,
  framing, default port, authorization, errors, events, long-running
  operations, ...)
- `dev/doxygen/pages/rpc_guidelines.md`: RPC guidelines
- `libs/librepcb/editor/rpc/api/`: C++ implementations (for understanding semantics)
- `rpc/librepcb-mcp-tools.json`: the previous, proven MCP tool set (names,
  descriptions, schemas), extracted from the CLI-based MCP server proposal
  https://github.com/LibrePCB/LibrePCB/pull/1912 (Git branch `mcp-server`)
- `libs/librepcb/rust-core/`: existing Rust library, with a cbindgen-generated
  `ffi.h`; the Rust build (Cargo, Corrosion, CMake) and FFI linking into the C++
  applications already work
- `apps/librepcb-cli/`: the existing C++ `librepcb-cli` application
- `tests/ui/rpc/test_rpc_server.py`: an existing (currently outdated/broken)
  Python system test which starts the GUI and talks to the RPC server. Use it
  at most as a reference for how a client talks to the server. Do not fix or
  extend it.

The RPC API is experimental and fully implemented in C++ (but untested).
Both the bridge and the RPC API may change later. If you find problems in the
RPC API, don't change it silently: report them.

## Goal

Add an MCP server to LibrePCB so that e.g. `librepcb-cli mcp` can be started
by an MCP client over stdio, connects to the running LibrePCB GUI via RPC, and
exposes MCP tools which allow an agent to complete tasks like *"Build me a PCB
which measures temperature and sends data over WiFi and generate all production
data from it."* and *"Help me design this package"* (package open in the editor).

The previous MCP tool set (`librepcb-mcp-tools.json`) is proven to work well
with LLMs, but it was implemented directly in C++ without architectural
constraints. The new MCP interface does not have to copy it. You decide which
tools to keep, adapt, merge, split, add or drop, to get an MCP interface
which makes agents **powerful, reliable and efficient** (few round trips, small
but sufficient responses, helpful errors, hard-to-misuse inputs) and which fits
the new architecture (trivial RPC primitives underneath, logic in the bridge).

## Suggested architecture (a suggestion, not a requirement)

- **C++ CLI:** add an `mcp` command to `librepcb-cli`. C++ parses its arguments
  and then calls a single FFI function, e.g. `ffi_run_mcp_server(...)`, which
  blocks until the session ends and returns an exit code. Extend the existing
  cbindgen-based FFI in `libs/librepcb/rust-core/` (`ffi.h` is generated
  automatically during the build).
- **RPC client crate:** a new, independent Rust crate (e.g.
  `libs/librepcb/librepcb-rpc-rs/`) implementing the LibrePCB RPC client per
  `rpc_server.md`. It must not depend on MCP or on rust-core.
- **MCP server + conversion logic:** in `libs/librepcb/rust-core/`, on top of the
  RPC client crate: the MCP protocol layer, tool definitions, and all
  conversion/composition logic (e.g. resolving designators to UUIDs, geometry
  computations like the old `board_query`, composite tools issuing several RPC
  calls).

If you see an alternative with clearly lower effort / complexity / lines of
code, propose it. A separate binary `librepcb-mcp` instead of a CLI command is
acceptable if it brings clear advantages (explain them).

## Constraints

- Cross-platform (Windows, macOS, Linux) and self-contained. No Python, Node or
  other external runtimes to ship.
- Keep Rust dependencies minimal and lightweight (few transitive dependencies,
  no heavy frameworks). `serde` + `serde_json` are acceptable; justify every
  other dependency, and mind GPLv3 license compatibility. Prefer plain
  blocking I/O and threads over an async runtime unless you can show it is
  clearly needed. Evaluate whether implementing the small subset of MCP needed
  (stdio transport, JSON-RPC 2.0: `initialize`, `tools/list`, `tools/call`,
  `ping`, notifications) by hand is simpler than pulling in an MCP SDK crate.
- MCP transport: stdio only. Tools are the priority. Resources and prompts are
  not out of scope: add them if they make the agent more effective (e.g.
  workflow guidance, reference data), but don't gold-plate.
- stdout is reserved exclusively for MCP protocol messages. All logging goes to
  stderr. Make sure that nothing on the C++ side of the `mcp` command writes to
  stdout either.
- Connection to LibrePCB: the GUI is already running. The user has to enable the
  RPC server in the GUI manually. The spec defines a default TCP port; use only
  that one, hardcoded. No discovery, no multi-instance support, no launching of
  the GUI. On the first connection of a new RPC client, the user has to
  authorize it in the GUI, and the client has to wait for that approval
  (see `rpc_server.md`). The bridge must handle this gracefully, since an MCP
  client may time out and the agent needs to understand what is going on.
- The code does not need high quality standards for now: hacky is OK as long as
  it works and is understandable. Unit tests are optional (write some if they
  help you). Full-stack system tests are explicitly NOT part of this task.
- Code must be `cargo fmt` and `clippy` clean.
- Error handling: RPC errors must be turned into helpful MCP tool errors (so the
  agent can recover), and the server must never panic or crash on bad input
  or on a lost/not-yet-available GUI connection.
- No changes to the RPC API/C++ implementation unless unavoidable. If you
  think a change is needed, report it in Phase 1 instead of making it.

## Design questions to settle (evaluate, recommend, ask me)

- **MCP tool surface:** which tools exist, at which granularity, and how they
  map to RPC calls. Handwritten, or generated/derived from `api.yml`
  (build-time codegen or embedded YAML), possibly a generic RPC passthrough
  plus a smaller set of handwritten composite tools? Choose what minimizes
  total code while giving the best agent experience. Consider the cost of
  many tools in the agent's context (tool descriptions are not free).
- Which old MCP tools are kept 1:1, which are adapted, which are dropped.
- How designator/name -> UUID resolution works, and where state/caching lives
  (prefer stateless: re-read via RPC rather than caching).
- Which logic from the old C++ tools (`board_query`, `board_route`,
  `schematic_connect`, ...) must be re-implemented in Rust, and in what simplest
  form. For reference, read the corresponding tools in
  `libs/librepcb/automation/*.cpp` on the `mcp-server` branch (selectively:
  `grep -n '"<tool_name>"'`, do not read the whole branch).
- **Connection lifecycle:** connect at startup or lazily on the first tool call?
  How to behave while waiting for the user's authorization in the GUI, when the
  RPC server is not enabled/reachable, and when the GUI closes mid-session
  (reconnect?). What should the agent see in each case?
- **Server `instructions` and tool descriptions:** these are the main
  "documentation" the agent gets. Consult `api.yml` and PR #1912 for the old
  texts, but improve and extend them substantially: workflow order (e.g.
  library elements before parts before schematic before board), conventions
  (units, coordinates, layers, naming), common pitfalls, and how to verify work
  (ERC/DRC, exports). Propose how to structure them (instructions string vs.
  tool descriptions vs. MCP resources/prompts).
- Whether MCP resources/prompts are worth it for LibrePCB, and if so, for what.

## Workflow

**Phase 1 - Analysis and proposal (no implementation yet):**
1. Read `response2.md`, `rpc_server.md`, `api.yml`, the reference JSON, and the
   existing rust-core / CLI / CMake-cargo-cbindgen integration.
2. Report back with: a short architecture proposal, the build/FFI integration
   plan, a draft of the MCP tool list (names + one-line purpose + RPC methods
   used), the design questions above (plus others you find) with options,
   trade-offs and a recommendation, and a rough size estimate (LoC) per
   component.
Then stop and wait for my answers. Where several viable ways exist, ask instead
of assuming. Batch all questions in a single message.

**Phase 2 - Implementation (after my answers):**
Implement the plan. Make sure it builds with the existing CMake build including
the Rust parts. No GUI is available to you for testing, so verify as far as
possible by talking to the MCP server manually over stdio against a minimal
**mock RPC server** (preferred over reviving the Python system test). The mock
should be tiny, answering only what is needed to exercise the client and a few
representative tools, and may live in the repository as a test/dev utility if
that is cheap.

## Deliverables (Phase 2)

1. The implementation (CLI command, FFI, RPC client crate, MCP server).
2. A short architecture overview (a few paragraphs, put it into `dev/plans/` or
   the doxygen pages, where it fits).
3. A table: every old MCP tool -> new MCP tool(s) (passthrough / composite /
   dropped), with the RPC methods each one uses.
4. The final MCP `instructions` text and the tool list with descriptions,
   in a form that I can review easily.
5. How to run and manually test it (including with an MCP client or the MCP
   inspector), and known gaps / untested areas.
6. A list of problems found in the RPC API (if any), with suggested fixes.
