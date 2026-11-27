"""The MCP tools, grouped by topic (one module per group)."""

from . import projects, symbols, workspace


def register(mcp, session):
    """Register all tools on the MCPServer instance."""
    projects.register(mcp, session)
    symbols.register(mcp, session)
    workspace.register(mcp, session)
