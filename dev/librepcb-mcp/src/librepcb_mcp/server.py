"""The entry point of the LibrePCB MCP server (stdio).

Exposes a running LibrePCB instance as higher-level MCP tools, see
dev/plans/mcp-server.md. The RPC connection is established in the
background, so the MCP handshake is never delayed by it (the
confirmation of an unknown client key is interactive).
"""

import threading

from mcp.server.mcpserver import MCPServer

from . import tools
from .session import Session, load_keypair


def main():
    """Run the MCP server on stdio."""
    session = Session(load_keypair())
    mcp = MCPServer(
        name="librepcb",
        instructions=(
            "Control LibrePCB, the EDA suite for schematic capture and "
            "PCB layout. The tools operate on a running LibrePCB "
            "instance, so make sure the application is started and the "
            "RPC server is enabled before using them."),
    )
    tools.register(mcp, session)
    threading.Thread(target=session.startup, daemon=True).start()
    mcp.run()  # stdio transport


if __name__ == "__main__":
    main()
