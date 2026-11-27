"""Tools for workspace libraries: Remote library management and raw
SQL access to the library database."""

import json

from mcp.server.mcpserver.exceptions import ToolError


def _summary(library):
    """The LLM-facing form of a RemoteLibrarySummary (no handles)."""
    return {
        "uuid": library.get("uuid"),
        "name": library.get("name"),
        "description": library.get("description"),
        "installed_version": library.get("installed_version"),
        "latest_version": library.get("online_version"),
    }


def _resolve(session, libraries):
    """Resolve library references (UUID or name) to their UUIDs."""
    result = session.call("RemoteLibrary/list")
    available = result.get("libraries", [])
    uuids = []
    for ref in libraries:
        match = next((lib for lib in available if lib.get("uuid") == ref),
                     None)
        if match is None:
            matches = [
                lib for lib in available
                if (lib.get("name") or "").lower() == str(ref).lower()
            ]
            if len(matches) > 1:
                raise ToolError(
                    f"The library name {ref!r} is ambiguous: Use its UUID.")
            match = matches[0] if matches else None
        if match is None:
            names = ", ".join(sorted(
                lib.get("name") or "?" for lib in available))
            raise ToolError(
                f"There is no remote library matching {ref!r}. "
                f"Available: {names}")
        uuids.append(match["uuid"])
    return uuids


def _refreshed(session, uuids):
    """The current state of the given libraries (after an operation)."""
    result = session.call("RemoteLibrary/list")
    return [_summary(library) for library in result.get("libraries", [])
            if library.get("uuid") in uuids]


def register(mcp, session):

    @mcp.tool()
    def list_remote_libraries() -> str:
        """List the remote libraries available for installation, with
        their name, UUID, description, the installed version (if any)
        and the latest available version.

        The list is fetched from the configured library server, so the
        first call may take a moment."""
        result = session.call("RemoteLibrary/list")
        libraries = [_summary(library)
                     for library in result.get("libraries", [])]
        return json.dumps(libraries, indent=2)

    @mcp.tool()
    def install_libraries(libraries: list[str]) -> str:
        """Install or update remote libraries, given by name or UUID
        (see list_remote_libraries). Dependent libraries are installed
        automatically. Waits until the library database is updated."""
        if not libraries:
            raise ToolError("No libraries given.")
        uuids = _resolve(session, libraries)
        session.call("RemoteLibrary/apply", install=uuids, uninstall=[])
        # Make the library database reflect the changes (a no-op when
        # no scan is in progress).
        session.call("WorkspaceDb/wait")
        return json.dumps({"installed": _refreshed(session, uuids)},
                          indent=2)

    @mcp.tool()
    def uninstall_libraries(libraries: list[str]) -> str:
        """Uninstall remote libraries, given by name or UUID. Dependent
        libraries are uninstalled automatically. Waits until the
        library database is updated."""
        if not libraries:
            raise ToolError("No libraries given.")
        uuids = _resolve(session, libraries)
        session.call("RemoteLibrary/apply", install=[], uninstall=uuids)
        session.call("WorkspaceDb/wait")
        return json.dumps({"uninstalled": _refreshed(session, uuids)},
                          indent=2)

    @mcp.tool()
    def query_library_database(query: str) -> str:
        """Run a raw SQL query against the library database of the
        workspace (read-only; an internal interface which may change
        between releases, so do not rely on it in permanent workflows).

        To inspect the schema:
            SELECT sql FROM sqlite_schema WHERE sql IS NOT NULL
        Use LIMIT on large tables to keep the result small."""
        result = session.call("WorkspaceDb/query_sql", query=query)
        return json.dumps(result.get("rows", []), indent=2)
