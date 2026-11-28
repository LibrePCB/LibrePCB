# librepcb-mcp

An MCP (Model Context Protocol) server which exposes a running
LibrePCB instance to AI assistants as higher-level tools — schematic
capture and PCB layout by conversation. It is a *client* of
LibrePCB's RPC server and deliberately not a 1:1 bridge: Handles and
EDA units (nanometers, microdegrees) are translated away, and the tools
compose RPC calls into convenient workflows. See
[dev/plans/mcp-server.md](../plans/mcp-server.md) for the design.

**Status: PoC.** The tool surface is limited to what the RPC API
currently provides and grows with it.

## Tools

| Group | Tools |
|---|---|
| Workspace | `get_workspace_info` |
| Projects | `list_open_projects`, `open_project`, `create_project`, `get_project`, `set_project_metadata`, `save_project`, `close_project` (refuses to discard unsaved changes unless forced), `undo`, `redo` |
| Schematics | `find_parts`, `list_symbols`, `add_symbol`, `add_gate` |
| Rule checks | `run_rule_checks` (ERC of a project or DRC of a board), `approve_rule_checks` (by message index) |
| Graphics | `export_graphics` (schematic or board; inline PNG/JPG image, or a file such as PDF/SVG/PNG) |
| Libraries | `list_remote_libraries`, `install_libraries`, `uninstall_libraries` (by name or UUID), `query_library_database` (raw read-only SQL, an unstable interface) |

Conventions: lengths are millimeters and angles degrees. Projects are
referenced by name, UUID, file path or 1-based index; schematics and
boards by name, UUID or index. Omitted references mean the only (or
last used) project and its first schematic/board. Object handles of
the RPC protocol are never exposed.

## Prerequisites

- LibrePCB is running, with the RPC server enabled in the workspace
  settings (off by default).

## Registering with an MCP client

The server speaks stdio and works with any MCP client. For Claude
Desktop, add this to the MCP configuration (adjust the path):

```json
{
  "mcpServers": {
    "librepcb": {
      "command": "uv",
      "args": [
        "--directory", "/path/to/LibrePCB/dev/librepcb-mcp",
        "run", "librepcb-mcp"
      ]
    }
  }
}
```

For ad-hoc testing with the
[MCP Inspector](https://github.com/modelcontextprotocol/inspector):

```bash
npx @modelcontextprotocol/inspector uv --directory dev/librepcb-mcp \
    run librepcb-mcp
```

## First connection: approving the client key

The MCP server authenticates with its own Ed25519 key, stored in a
gitignored `.config.json` next to the sources (delete it to start over
with a fresh key). On the first connection (or with a new key),
LibrePCB shows a notification asking to allow the connection from
"librepcb-mcp" — click **Allow** there, once per key. Known keys are
accepted silently afterwards. If denied, tools will report it.

If LibrePCB is not running when a tool is called, the tools fail with
a hint instead of blocking forever.

## Manual testing

**ATTENTION:** Never launch LibrePCB with its default (production)
workspace for testing. Always pass the prepared test workspace:

```bash
LIBREPCB_WORKSPACE=/home/ubuntu/tmp/LibrePCB-Workspace \
    ./build/agent/apps/librepcb/librepcb
```

Then run the smoke test, which spawns the MCP server over stdio
(official MCP client SDK) and calls its tools — read-only by default,
`--create DIR` additionally creates, modifies and discards a throwaway
project in the given (new) directory:

```bash
uv --directory dev/librepcb-mcp run python smoke.py
uv --directory dev/librepcb-mcp run python smoke.py --create /tmp/mcp-smoke
```

Approve the connection request in LibrePCB if it is the first
connection with this key.

## Automated tests

The system tests in `tests/ui/rpc/test_mcp_server.py` launch the
application with their own isolated workspace (so they are not affected
by the above), drive the MCP server with a minimal stdio client, click
the connection request notification and cover all tool groups, plus
`smoke.py`. Build the application first, then run them like the
other UI tests (see `.github/workflows/linux.yml`), e.g.:

```bash
xvfb-run uv --directory tests/ui run pytest rpc/test_mcp_server.py \
    --librepcb-executable=/path/to/build/apps/librepcb/librepcb
```

## Development notes

- The RPC protocol implementation lives in the shared library
  `dev/rpc-client` (editable path dependency), not in this package.
- The system tests pass `LIBREPCB_MCP_CONFIG` to redirect the client
  key to a temporary file, so they never touch the developer's
  `.config.json`.
- Generated RPC metadata (methods, errors) comes from `rpc/api.yml`
  via `rpc/gen.py`.
