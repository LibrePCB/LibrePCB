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
            "PCB layout. The tools operate on a running LibrePCB instance, "
            "the user has to start the application manually and needs to "
            "enable the RPC server before tools can be used. Don't start the "
            "application on your own unless instructed to do so. Lengths are "
            "in millimeters, angles in degrees. Typical workflow: "
            "list_open_projects or open_project, find_parts + add_symbol "
            "to place parts, run_rule_checks to verify, export_graphics "
            "to look at the result, save_project to persist. Every "
            "change can be reverted with undo. Projects, schematics and "
            "boards are referenced by name, UUID or 1-based index; if "
            "omitted, the only (or last used) project and the first "
            "schematic/board are used."),
    )
    tools.register(mcp, session)
    threading.Thread(target=session.startup, daemon=True).start()
    mcp.run()  # stdio transport


if __name__ == "__main__":
    main()
