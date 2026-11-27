"""Tools for working with projects (open, inspect, modify, undo/redo)."""

import json

from mcp.server.mcpserver.exceptions import ToolError


def _summary(project):
    """The LLM-facing form of a ProjectEditorSummary (no handles)."""
    return {
        "name": project["name"],
        # Note: The current RPC implementation does not emit the UUID
        # in the summaries yet (the specification declares it), so it
        # may be null.
        "uuid": project.get("uuid"),
        "path": project["path"],
        "unsaved_changes": project["dirty"],
    }


def _details(details):
    """The LLM-facing form of ProjectEditor/get (no handles)."""
    return {
        "name": details["name"],
        "uuid": details.get("uuid"),
        "author": details.get("author"),
        "version": details.get("version"),
        "path": details["path"],
        "unsaved_changes": details["dirty"],
        "attributes": details.get("attributes", []),
        "locale_order": details.get("locale_order", []),
        "norm_order": details.get("norm_order", []),
        "sheets": [
            {"uuid": sheet.get("uuid"), "name": sheet.get("name")}
            for sheet in details.get("sheets", [])
        ],
        "boards": [
            {"uuid": board.get("uuid"), "name": board.get("name")}
            for board in details.get("boards", [])
        ],
    }


def _undo_state(state):
    """The LLM-facing form of UndoStack/get."""
    return {
        "next_undo": state.get("prev"),
        "next_redo": state.get("next"),
    }


def register(mcp, session):

    @mcp.tool()
    def list_open_projects() -> str:
        """List the projects which are currently open in LibrePCB.

        Returns one entry per project with its name, UUID, file path
        and whether it has unsaved changes."""
        result = session.call("ProjectEditor/list")
        projects = [_summary(project)
                    for project in result.get("projects", [])]
        return json.dumps(projects, indent=2)

    @mcp.tool()
    def open_project(path: str, backup_mode: str = "abort") -> str:
        """Open a project by the absolute path of its *.lpp file.

        If the project is already open, nothing changes and its info is
        returned. The backup_mode applies when the project directory
        contains an auto-save backup (i.e. LibrePCB crashed while the
        project had unsaved changes): 'abort' refuses to open it,
        'discard' discards the backup and 'restore' opens the
        auto-saved state."""
        if backup_mode not in ("abort", "discard", "restore"):
            raise ToolError(
                f"Invalid backup_mode {backup_mode!r}: Use 'abort', "
                "'discard' or 'restore'.")
        result = session.call("ProjectEditor/open", path=path,
                              backup=backup_mode)
        # Note: The current RPC implementation answers with the project
        # details instead of the declared summary (which lacks "obj").
        if "obj" in result:
            session.use_project(result["obj"])
        return json.dumps(_details(result), indent=2)

    @mcp.tool()
    def create_project(path: str, name: str | None = None,
                       license: str | None = None) -> str:
        """Create a new project and open it.

        The path is the absolute path of the *.lpp file to create; its
        directory must not exist yet or must be empty. The name
        defaults to the file basename. The license may be given as an
        SPDX identifier of one of the licenses supported by LibrePCB;
        if omitted, no license file is added to the project."""
        kwargs = {}
        if name is not None:
            kwargs["name"] = name
        if license is not None:
            kwargs["license"] = license
        result = session.call("ProjectEditor/create", path=path, **kwargs)
        # Note: The current RPC implementation answers with the project
        # details instead of the declared summary (which lacks "obj").
        if "obj" in result:
            session.use_project(result["obj"])
        return json.dumps(_details(result), indent=2)

    @mcp.tool()
    def get_project(project: str | int | None = None) -> str:
        """Get details about an open project: Its metadata (name, author,
        version, attributes), its schematic sheets and boards, and which
        undo/redo steps are available.

        The project may be given by name, UUID, file path or 1-based
        index (as shown by list_open_projects); if omitted, the only
        open project (or the one used last) is used."""
        handle, _ = session.resolve_project(project)
        details = session.call("ProjectEditor/get", handle)
        undo = session.call("UndoStack/get", handle)
        info = _details(details)
        info.update(_undo_state(undo))
        return json.dumps(info, indent=2)

    @mcp.tool()
    def set_project_metadata(project: str | int | None = None,
                             name: str | None = None,
                             author: str | None = None,
                             version: str | None = None) -> str:
        """Set the metadata (name, author and/or version) of a project.

        Only the given fields are changed. The change appears on the
        project's undo stack, so it can be reverted with undo()."""
        if name is None and author is None and version is None:
            raise ToolError(
                "Nothing to set: Provide at least one of name, author "
                "or version.")
        kwargs = {}
        if name is not None:
            kwargs["name"] = name
        if author is not None:
            kwargs["author"] = author
        if version is not None:
            kwargs["version"] = version
        result = session.call_project(project, "ProjectEditor/set",
                                      **kwargs)
        return json.dumps(_details(result), indent=2)

    @mcp.tool()
    def save_project(project: str | int | None = None) -> str:
        """Save a project (and all its documents) to disk."""
        handle, summary = session.resolve_project(project)
        session.call("ProjectEditor/save", handle)
        return json.dumps({"saved": True, "project": summary["name"]},
                          indent=2)

    @mcp.tool()
    def close_project(project: str | int | None = None,
                      discard_unsaved_changes: bool = False) -> str:
        """Close a project without saving it.

        If the project has unsaved changes, they would be lost — so the
        call is rejected unless discard_unsaved_changes is true. Call
        save_project first if you want to keep them."""
        handle, summary = session.resolve_project(project)
        if summary["dirty"] and not discard_unsaved_changes:
            raise ToolError(
                f"The project '{summary['name']}' has unsaved changes "
                "which would be lost. Call save_project first, or pass "
                "discard_unsaved_changes=true.")
        session.call("ProjectEditor/close", handle)
        session.forget_project(handle)
        return json.dumps({"closed": True, "project": summary["name"]},
                          indent=2)

    @mcp.tool()
    def undo(project: str | int | None = None) -> str:
        """Undo the last change made to a project.

        Fails if there is nothing to undo — see get_project for the
        available undo/redo steps."""
        state = session.call_project(project, "UndoStack/undo")
        return json.dumps({
            "undone": state.get("next"),
            **_undo_state(state),
            "unsaved_changes": not state["clean"],
        }, indent=2)

    @mcp.tool()
    def redo(project: str | int | None = None) -> str:
        """Redo the last undone change of a project.

        Fails if there is nothing to redo — see get_project for the
        available undo/redo steps."""
        state = session.call_project(project, "UndoStack/redo")
        return json.dumps({
            "redone": state.get("prev"),
            **_undo_state(state),
            "unsaved_changes": not state["clean"],
        }, indent=2)
