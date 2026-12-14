MCP Server {#doc_mcp_server}
==========

[TOC]

The MCP server lets AI agents (MCP clients like Claude Desktop, Claude
Code or the MCP Inspector) control the *running* LibrePCB application. It
is a standalone executable `librepcb-mcp` (in `apps/librepcb-mcp`, written
entirely in Rust, without Qt), started by the MCP client (MCP over stdio),
and is just a client of the @ref doc_rpc_interface.

Architecture {#doc_mcp_server_architecture}
------------

```
MCP client ──stdio, JSON-RPC 2.0──▶ librepcb-mcp   (apps/librepcb-mcp)
                                      │ main.rs: arguments, configuration directory
                                      │ MCP protocol, tools, conversion logic
                                      │ rpc/: RPC client, TCP 127.0.0.1, MessagePack
                                      ▼
                          LibrePCB GUI (RPC server)
```

- **`src/rpc/`** is the RPC client (no MCP specifics, no `rust-core`
  dependency): instance discovery (`rpc/instance.rs`), message framing,
  the `initialize` / `authenticate` handshake (instance proofs, Ed25519
  key, server verification), pipelined requests with notifications
  (rolling result merge) and cancellation. Plain blocking I/O with one
  reader thread per connection.
- **The rest** is MCP-specific: a hand-written MCP stdio layer
  (`initialize`, `ping`, `tools/list`, `tools/call`, `resources/list`,
  `resources/read`, cancellation, progress), the connection management,
  the tools and all conversion/composition logic.
- The crate is built by CMake through Corrosion and installed next to the
  `librepcb` and `librepcb-cli` executables (on macOS inside the app
  bundle in `LibrePCB.app/Contents/MacOS/`). It runs until stdin is
  closed. stdout is reserved for MCP messages, all logging goes to stderr.

Design principles:

- **Trivial RPC primitives, logic in the bridge:** The RPC API provides
  data access (whole documents as S-expressions) and thin wrappers around
  undo commands. Name resolution, geometry (pad positions, courtyards,
  trace splitting) and multi-step workflows are implemented in the bridge.
- **Stateless:** Nothing is cached between tool calls; handles, UUIDs and
  names are re-resolved through RPC on every call (it's a local
  connection, so this is cheap). This keeps the bridge correct when the
  user changes things in the GUI at the same time.
- **Agent-friendly units and references:** mm and degrees instead of
  nm/µdeg, designators/pin/pad names instead of UUIDs, projects/sheets/
  boards/editors by name with sensible defaults (the one the user looks at).
- **Hybrid tool surface:** Composite tools for the frequent, error-prone
  tasks (`parts_add`, `schematic_connect`, `board_route`,
  `package_create`, ...) plus generic `get_content` / `edit` tools working
  on S-expression *text* in the file format, with placeholders (`$new`,
  `$net:GND`, `$pad:U1.3`, ...) resolved by the bridge, and `rpc_call` as
  last resort. The long reference material (S-expression templates,
  workflows) is provided by the `help` tool (and as MCP resources), so it
  does not occupy the agent's context permanently.

Connection Lifecycle {#doc_mcp_server_connection}
--------------------

A background thread discovers the LibrePCB instance through its instance
file (see @ref doc_instance_file) and connects to its RPC port as soon
as the MCP server starts (so the GUI's connection request appears early) and retries
every 3 seconds while LibrePCB is not reachable. Tool calls wait up to 30
seconds for the connection; otherwise they return an error telling the
agent what the user has to do (start LibrePCB, enable the RPC server,
accept the connection request). A pending authentication request is kept
open, so a later click is not lost. Lost connections are detected and
re-established on the next tool call; the agent is told once when the
connection was lost or LibrePCB was restarted. A denied request is only
retried on the next tool call (with a new request in the GUI).

Permissions are enforced by LibrePCB (see @ref doc_rpc_interface_permissions),
never by the bridge. Calls which wait for the user's confirmation report it
as MCP progress (the `interactive` notification of the RPC server). If the
MCP client cancels such a call, the agent is told that the request is
still shown in LibrePCB; denied permissions are reported with a hint not
to retry without asking the user.

If several LibrePCB instances are running, the most recently started one
is used. Another instance can be selected by its session UUID with the
environment variable `LIBREPCB_INSTANCE`. The identity of the server is
verified with the instance secret; errors received before (e.g. a denial)
are not trusted and just lead to a new connection attempt.

The client key (an Ed25519 seed) is stored in `rpc-client-key` in the
configuration directory of `librepcb-mcp`, so the user has to accept the
connection only once. The directory follows the conventions of Qt's
`QStandardPaths::AppConfigLocation`:

- Linux: `$XDG_CONFIG_HOME/LibrePCB/librepcb-mcp/` (default:
  `~/.config/LibrePCB/librepcb-mcp/`)
- macOS: `~/Library/Preferences/LibrePCB/librepcb-mcp/`
- Windows: `%LOCALAPPDATA%\LibrePCB\librepcb-mcp\`

It can be overridden with the environment variable
`LIBREPCB_MCP_CONFIG_DIR` (used by the system tests).

Running and Testing {#doc_mcp_server_testing}
-------------------

Register the server in an MCP client, e.g. for Claude Desktop
(`claude_desktop_config.json`):

```json
{"mcpServers": {"librepcb": {"command": "/path/to/librepcb-mcp"}}}
```

or with Claude Code: `claude mcp add librepcb -- /path/to/librepcb-mcp`.
With the AppImage, use `/path/to/LibrePCB.AppImage mcp` (or a symlink to
the AppImage which contains "mcp" in its name).
Then start LibrePCB, enable the RPC server in the workspace settings and
accept the connection request (in the "RPC Clients" popup of the status
bar, where also its permissions are chosen) on the first tool call.

The MCP Inspector allows calling the tools manually:

```bash
npx @modelcontextprotocol/inspector /path/to/librepcb-mcp
```

Unit tests: `cargo test` in `apps/librepcb-mcp`. System tests against the
real application: `tests/ui/mcp/test_mcp_server.py` (they use the
`librepcb-mcp` executable next to the `--librepcb-executable`).
