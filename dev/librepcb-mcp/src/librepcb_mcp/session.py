"""The connection/session management of the LibrePCB MCP server.

Owns the Ed25519 client identity and a lazily established connection
to the RPC server of a running LibrePCB instance. Anticipated failures
(connection refused, denied access request, timeouts, RPC errors) are
translated into ToolError exceptions, so the model receives readable
messages it can act on.
"""

import json
import os
import sys
import threading
import time
from pathlib import Path

import librepcb_rpc
from mcp.server.mcpserver.exceptions import ToolError

# The application directory (dev/librepcb-mcp) — the client key is
# stored next to the sources, in a gitignored ".config.json".
APP_DIR = Path(__file__).resolve().parents[2]

# Default location of the client key. The LIBREPCB_MCP_CONFIG
# environment variable overrides it (used by the system tests, so they
# do not touch any developer configuration).
CONFIG_FILE = Path(os.environ.get("LIBREPCB_MCP_CONFIG", APP_DIR / ".config.json"))

# Timeout for each RPC request. Generous, since some commands may take
# a while (rule checks, graphics export, library installs).
DEFAULT_TIMEOUT = 120.0

# Timeout for connecting/authenticating. The confirmation of an unknown
# client key is interactive, so this may take a while on first use.
CONNECT_TIMEOUT = 60.0

# The RPC error code for an invalid object handle (see rpc/api.yml).
_ERROR_INVALID_HANDLE = 41


class RpcToolError(ToolError):
    """A tool failure caused by an RPC error (see rpc/api.yml).

    The RPC error code is attached, so callers can react to specific
    errors — e.g. re-resolve a stale handle on RpcInvalidHandle.
    """

    def __init__(self, error):
        super().__init__(f"{error.message} (RPC error {error.code}).")
        self.code = error.code


def _project_overview(projects):
    """Format the open projects for an error message."""
    return ", ".join(
        f"{index + 1}: {p['name']} ({p['path']})"
        for index, p in enumerate(projects))


def _match_project(projects, ref, current):
    """Pick one project from a list by reference.

    The ref may be None (the only open project, or the last used one),
    a 1-based index, the project name, its UUID or its file path.
    """
    if not projects:
        raise ToolError(
            "No project is open in LibrePCB. Open one with open_project "
            "or create_project first.")
    if ref is None:
        if len(projects) == 1:
            return projects[0]
        for project in projects:
            if project["obj"] == current:
                return project
        raise ToolError(
            "Multiple projects are open, so the 'project' argument is "
            "required (name, UUID, path or index): "
            + _project_overview(projects))
    if isinstance(ref, int):
        if 1 <= ref <= len(projects):
            return projects[ref - 1]
        raise ToolError(
            f"There is no project with index {ref} (valid: 1-"
            f"{len(projects)}): " + _project_overview(projects))
    for predicate in (
            # By UUID, then by exact path, path basename and name
            # (each step case-insensitive on the name as a fallback).
            lambda p: p.get("uuid") and p["uuid"].lower() == ref.lower(),
            lambda p: p["path"] == ref,
            lambda p: os.path.basename(p["path"]) == ref,
            lambda p: p["name"] == ref,
            lambda p: p["name"].lower() == ref.lower()):
        matches = [p for p in projects if predicate(p)]
        if len(matches) > 1:
            raise ToolError(
                f"The project reference {ref!r} is ambiguous: "
                + _project_overview(matches))
        if matches:
            return matches[0]
    raise ToolError(
        f"There is no open project matching {ref!r}: "
        + _project_overview(projects))


def load_keypair(config_file=CONFIG_FILE):
    """The client keypair of the MCP server.

    The private key is generated on first use and stored in a
    gitignored ".config.json" in the application directory (so it is
    confirmed by the user only once). Note that the key identifies the
    client, not the user: Delete the file to start over with a fresh
    key which has to be confirmed again.
    """
    try:
        data = json.loads(config_file.read_text(encoding="utf-8"))
        return librepcb_rpc.KeyPair.from_private_hex(data["private_key"])
    except (OSError, ValueError, KeyError):
        keypair = librepcb_rpc.generate_keypair()
        try:
            config_file.write_text(
                json.dumps({"private_key": keypair.private_hex}, indent=2)
                + "\n", encoding="utf-8")
        except OSError as e:
            print(f"Warning: Could not persist the client key ({e}).",
                  file=sys.stderr)
        return keypair


class Session:
    """Manages the connection to a running LibrePCB instance.

    The connection is established lazily (on the first tool call) and
    re-established when LibrePCB was restarted in the meantime. Object
    handles die with the application instance, so the session state
    which refers to handles (the last used project, the rule check
    results) is dropped on reconnect.
    """

    def __init__(self, keypair, connect_timeout=CONNECT_TIMEOUT):
        self._keypair = keypair
        self._connect_timeout = connect_timeout
        self._conn = None
        self._connect_lock = threading.Lock()
        # The handle of the project used last (for implicit resolution).
        self._current_project = None
        # The messages of the last rule check run per checked document,
        # for approving them by index (see tools/checks.py). Keyed by
        # handles, so dropped on reconnect.
        self.rule_checks = {}

    def startup(self):
        """Try to connect in the background until it works.

        The application may not be running (yet) when the MCP server
        starts — a normal situation, since MCP clients start their
        servers at client startup — so connection attempts are repeated
        until the application is reachable. Tool calls reconnect
        lazily anyway; this just makes the (possibly interactive)
        connection happen early.
        """
        warned = False
        while True:
            try:
                conn = self._connection()
            except TimeoutError as e:
                # The application is running, but the (interactive)
                # authorization did not complete — maybe the user just
                # missed the notification, so ask again later.
                if not warned:
                    print(f"Warning: No LibrePCB connection yet ({e}). "
                          "Retrying in the background.", file=sys.stderr)
                    warned = True
                time.sleep(10.0)
            except OSError as e:
                # Note: TimeoutError is an OSError subclass, so it has
                # to be caught first.
                if not warned:
                    print(f"Warning: No LibrePCB connection yet ({e}). "
                          "Retrying in the background until the "
                          "application is reachable.", file=sys.stderr)
                    warned = True
                time.sleep(1.0)
            except librepcb_rpc.RpcError as e:
                # Access was denied, or the server is not compatible:
                # Retrying makes no sense (tool calls will report it).
                print(f"Warning: No LibrePCB connection ({e.message}).",
                      file=sys.stderr)
                return
            else:
                print(f"Connected to LibrePCB {conn.server_version} "
                      f"(session {conn.session}).", file=sys.stderr)
                return

    def call(self, method, *args, timeout=DEFAULT_TIMEOUT, **kwargs):
        """Call an RPC method, (re)connecting as needed, and return the
        complete result.

        Raises ToolError with a readable message on every anticipated
        failure, so the model knows what to do about it.
        """
        for attempt in (0, 1):
            try:
                conn = self._connection()
            except TimeoutError as e:
                # Note: TimeoutError is an OSError subclass, so this
                # must be caught before OSError.
                raise ToolError(
                    "The connection to LibrePCB was not authorized in "
                    "time. When connecting the first time (or with a "
                    "new key), click 'Allow' on the connection request "
                    "notification in the LibrePCB window, then try "
                    "again.") from e
            except OSError as e:
                raise ToolError(
                    f"Could not connect to LibrePCB (127.0.0.1:"
                    f"{librepcb_rpc.DEFAULT_PORT}): {e}. Is LibrePCB "
                    "running with the RPC server enabled?") from e
            except librepcb_rpc.RpcAccessDenied as e:
                raise ToolError(
                    "LibrePCB denied the connection request. Allow the "
                    f"client 'librepcb-mcp' in the LibrePCB "
                    f"notification ({e.message}).") from e
            except librepcb_rpc.RpcError as e:
                raise ToolError(
                    f"Could not connect to LibrePCB: {e.message} "
                    f"(RPC error {e.code}).") from e
            except RuntimeError as e:
                # Invalid handshake responses (see librepcb_rpc.connect).
                raise ToolError(
                    f"Unexpected handshake response from LibrePCB: "
                    f"{e}.") from e
            try:
                return conn.call(method, *args, **kwargs).wait(timeout)
            except librepcb_rpc.RpcError as e:
                raise RpcToolError(e) from e
            except TimeoutError:
                raise ToolError(
                    f"{method} did not complete within {timeout} s. Is "
                    "LibrePCB busy or blocked by a modal dialog?") from None
            except ConnectionError:
                if attempt == 0 and conn.closed:
                    continue  # LibrePCB was restarted: Reconnect once.
                raise ToolError(
                    "Lost the connection to LibrePCB. Is the "
                    "application still running?") from None
        raise AssertionError("unreachable")

    # --- Project resolution ------------------------------------------------

    def resolve_project(self, ref=None):
        """Resolve a project reference to its (handle, summary).

        The ref may be None (the only open project, or the one used
        last), a 1-based index, the project name, its UUID or its file
        path. The resolved project is remembered for implicit
        resolution by later calls.
        """
        projects = self.call("ProjectEditor/list").get("projects", [])
        summary = _match_project(projects, ref, self._current_project)
        self._current_project = summary["obj"]
        return summary["obj"], summary

    def call_project(self, ref, method, *args, timeout=DEFAULT_TIMEOUT,
                     **kwargs):
        """Call a method on a project (by reference).

        Recovers from a stale handle: Handles die e.g. when the project
        is closed, so an InvalidHandle error re-resolves the reference
        and retries once (the failed command did nothing, so this is
        safe). For an implicit reference (None) the retry is skipped —
        re-resolving it could then pick a different project.
        """
        handle, _ = self.resolve_project(ref)
        try:
            return self.call(method, handle, *args, timeout=timeout,
                             **kwargs)
        except RpcToolError as e:
            if e.code != _ERROR_INVALID_HANDLE or ref is None:
                raise
            handle, _ = self.resolve_project(ref)
            return self.call(method, handle, *args, timeout=timeout,
                             **kwargs)

    def use_project(self, handle):
        """Remember the project used last (for implicit resolution)."""
        self._current_project = handle

    def forget_project(self, handle):
        """Forget the last-used project (e.g. after closing it)."""
        if self._current_project == handle:
            self._current_project = None

    def resolve_schematic(self, project=None, schematic=None):
        """Resolve a schematic sheet to its (handle, sheet, summary).

        The project is resolved as by resolve_project(); the schematic
        ref may be None (the first sheet), a 1-based index, the sheet
        name or its UUID.
        """
        return self._resolve_document(project, "sheets", "schematic",
                                      schematic)

    def resolve_board(self, project=None, board=None):
        """Resolve a board to its (handle, board, summary).

        Like resolve_schematic(), but for the boards of a project (None
        means the first board).
        """
        return self._resolve_document(project, "boards", "board", board)

    def _resolve_document(self, project, key, kind, ref):
        """Resolve a schematic or board (the project details' list
        `key`) by None (the first one), 1-based index, name or UUID."""
        project_handle, summary = self.resolve_project(project)
        details = self.call("ProjectEditor/get", project_handle)
        documents = details.get(key, [])
        if not documents:
            raise ToolError(
                f"The project '{summary['name']}' has no {kind}s.")
        if ref is None:
            document = documents[0]
        elif isinstance(ref, int):
            if not 1 <= ref <= len(documents):
                raise ToolError(
                    f"There is no {kind} with index {ref} (valid: 1-"
                    f"{len(documents)}): " + _document_overview(documents))
            document = documents[ref - 1]
        else:
            matches = [
                document for document in documents
                if document.get("uuid") == ref
                or (document.get("name") or "").lower() == ref.lower()
            ]
            if len(matches) != 1:
                raise ToolError(
                    f"There is no {kind} matching {ref!r}: "
                    + _document_overview(documents))
            document = matches[0]
        return document["obj"], document, summary

    def _connection(self):
        """The authenticated connection, connecting if needed.

        Serialized with a lock, so concurrent tool calls share one
        connection (and wait for an in-flight connect instead of
        racing it)."""
        with self._connect_lock:
            conn = self._conn
            if conn is not None and not conn.closed:
                return conn
            conn = librepcb_rpc.connect(
                name="librepcb-mcp", keypair=self._keypair,
                timeout=self._connect_timeout)
            if self._conn is not None:
                # Handles die with the previous application instance.
                self._current_project = None
                self.rule_checks.clear()
            self._conn = conn
            return conn


def _document_overview(documents):
    """Format the schematics or boards of a project for an error message."""
    return ", ".join(
        f"{index + 1}: {document.get('name')}"
        for index, document in enumerate(documents))
