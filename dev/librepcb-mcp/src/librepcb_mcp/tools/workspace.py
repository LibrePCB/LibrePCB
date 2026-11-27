"""Tools for workspace-related information."""

import json


def register(mcp, session):

    @mcp.tool()
    def get_workspace_info() -> str:
        """Get information about the workspace which is currently
        opened in LibrePCB: the workspace path and the directory where
        its projects are stored."""
        return json.dumps(session.call("Workspace/get"), indent=2)
