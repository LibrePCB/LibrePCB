MCP Server {#doc_mcp_server}
==========

[TOC]

The MCP server lets AI agents (MCP clients like Claude Desktop, Claude
Code or the MCP Inspector) control the *running* LibrePCB application. It
is started by the MCP client as `librepcb-cli mcp` (MCP over stdio) and is
just a client of the @ref doc_rpc_api.

Architecture {#doc_mcp_server_architecture}
------------

```
MCP client ──stdio, JSON-RPC 2.0──▶ librepcb-cli mcp
                                      │ C++: CommandLineInterface::runMcpServer()
                                      │ FFI: ffi_run_mcp_server(config_dir, version)
                                      ▼
                          libs/librepcb/librepcb-mcp-rs   (crate librepcb-mcp)
                                      │ MCP protocol, tools, conversion logic
                                      ▼
                          libs/librepcb/librepcb-rpc-rs   (crate librepcb-rpc)
                                      │ RPC client: TCP 127.0.0.1:19536, MessagePack
                                      ▼
                          LibrePCB GUI (RPC server)
```

- **`librepcb-rpc`** is an independent RPC client crate (no MCP, no
  `rust-core` dependency): message framing, the `initialize` /
  `authenticate` handshake with an Ed25519 key, pipelined requests with
  notifications (rolling result merge) and cancellation. Plain blocking I/O
  with one reader thread per connection. It also contains a small mock
  server (`examples/mock_server.rs`) for manual testing.
- **`librepcb-mcp`** contains everything MCP-specific: a hand-written MCP
  stdio layer (`initialize`, `ping`, `tools/list`, `tools/call`,
  `resources/list`, `resources/read`, cancellation, progress), the
  connection management, the tools and all conversion/composition logic.
  It is a separate Corrosion crate with its own cbindgen-generated
  `ffi.h` (function `ffi_run_mcp_server()`, plain UTF-8 C strings, no Qt),
  linked only into `librepcb-cli` (not into the GUI application, and
  independent of `rust-core`).
- **`librepcb-cli mcp`** only determines the configuration directory and
  calls the FFI function, which blocks until stdin is closed. stdout is
  reserved for MCP messages (the command never prints anything itself),
  all logging goes to stderr.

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

A background thread connects to the default RPC port as soon as the MCP
server starts (so the GUI's connection request appears early) and retries
every 3 seconds while LibrePCB is not reachable. Tool calls wait up to 30
seconds for the connection; otherwise they return an error telling the
agent what the user has to do (start LibrePCB, enable the RPC server,
accept the connection request). A pending authentication request is kept
open, so a later click is not lost. Lost connections are detected and
re-established on the next tool call; the agent is told once when the
connection was lost or LibrePCB was restarted. A denied request is only
retried on the next tool call (with a new request in the GUI).

The client key (an Ed25519 seed) is stored in `rpc-client-key` in the
configuration directory of `librepcb-cli` (e.g.
`~/.config/LibrePCB/LibrePCB CLI/` on Linux), so the user has to accept the
connection only once.

Running and Testing {#doc_mcp_server_testing}
-------------------

Register the server in an MCP client, e.g. for Claude Desktop
(`claude_desktop_config.json`):

```json
{"mcpServers": {"librepcb": {"command": "/path/to/librepcb-cli", "args": ["mcp"]}}}
```

or with Claude Code: `claude mcp add librepcb -- /path/to/librepcb-cli mcp`.
Then start LibrePCB, enable the RPC server in the workspace settings and
accept the connection request on the first tool call.

The MCP Inspector allows calling the tools manually:

```bash
npx @modelcontextprotocol/inspector /path/to/librepcb-cli mcp
```

Without the GUI, the mock server answers requests with scripted responses
(see the documentation in `examples/mock_server.rs`):

```bash
cd libs/librepcb/librepcb-rpc-rs
cargo run --example mock_server -- --script examples/mock_script.json --confirm-delay 3
# In another terminal, e.g. with the MCP Inspector:
npx @modelcontextprotocol/inspector /path/to/librepcb-cli mcp
```

Unit tests: `cargo test` in both crate directories.
