"""The MCP tools, grouped by topic (one module per group)."""

from . import checks, export, libraries, projects, symbols, workspace


def register(mcp, session):
    """Register all tools on the MCPServer instance."""
    checks.register(mcp, session)
    export.register(mcp, session)
    libraries.register(mcp, session)
    projects.register(mcp, session)
    symbols.register(mcp, session)
    workspace.register(mcp, session)
