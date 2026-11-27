# librepcb-mcp

An MCP (Model Context Protocol) server which exposes a running
LibrePCB instance to AI assistants as higher-level tools — schematic
capture and PCB layout by conversation. It is a *client* of
LibrePCB's RPC server and deliberately not a 1:1 bridge: Handles and
EDA units (nanometers, microdegrees) are translated away, and the tools
compose RPC calls into convenient workflows. See
[dev/plans/mcp-server.md](../plans/mcp-server.md) for the design.

**Status: PoC.** The tool surface is still small (workspace info,
projects, symbols and remote libraries so far) and grows with the RPC
API.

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

The automated system test (`tests/ui/rpc/test_mcp_server.py`) launches
the application with its own isolated workspace instead, so it is not
affected by this.

## Development notes

- The RPC protocol implementation lives in the shared library
  `dev/rpc-client` (editable path dependency), not in this package.
- The system tests pass `LIBREPCB_MCP_CONFIG` to redirect the client
  key to a temporary file, so they never touch the developer's
  `.config.json`.
- Generated RPC metadata (methods, errors) comes from `rpc/api.yml`
  via `rpc/gen.py`.
