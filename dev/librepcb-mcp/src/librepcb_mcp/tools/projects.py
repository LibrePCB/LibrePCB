"""Tools for working with projects."""

import json


def register(mcp, session):

    @mcp.tool()
    def list_open_projects() -> str:
        """List the projects which are currently open in LibrePCB.

        Returns one entry per project with its name, UUID, file path
        and whether it has unsaved changes."""
        result = session.call("ProjectEditor/list")
        projects = [
            {
                # Note: The current RPC implementation does not emit
                # the UUID in the summaries yet (the specification
                # declares it), so it may be null.
                "name": project["name"],
                "uuid": project.get("uuid"),
                "path": project["path"],
                "unsaved_changes": project["dirty"],
            }
            for project in result.get("projects", [])
        ]
        return json.dumps(projects, indent=2)
