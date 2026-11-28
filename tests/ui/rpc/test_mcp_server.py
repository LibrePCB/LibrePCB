#!/usr/bin/env python
# -*- coding: utf-8 -*-

"""
Test the LibrePCB MCP server (dev/librepcb-mcp) against a real
application instance.

The MCP server is spawned as a subprocess (in its own uv environment)
and driven over stdio with a minimal MCP client (JSON-RPC), so this
test needs no MCP SDK installed. Its first connection requires the
interactive confirmation of the client key, so the test clicks the
notification — like test_rpc_server.py does for the raw RPC protocol.
"""

import base64
import json
import os
import subprocess
import threading
import time
from pathlib import Path

REPO_DIR = Path(__file__).resolve().parents[3]
MCP_SERVER_DIR = REPO_DIR / "dev" / "librepcb-mcp"


# --- A minimal MCP stdio client ----------------------------------------------


class McpClient:
    """Drives the MCP server subprocess over stdio (line-delimited JSON)."""

    def __init__(self, config_path):
        # A fresh client key per test run: The connection request pops
        # up in the application and has to be confirmed interactively.
        env = dict(os.environ, LIBREPCB_MCP_CONFIG=str(config_path))
        self.proc = subprocess.Popen(
            ["uv", "--directory", str(MCP_SERVER_DIR), "run",
             "librepcb-mcp"],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, env=env, text=True)
        # Drain stderr continuously (otherwise the server could block
        # on a full pipe) and keep it for diagnostics.
        self.stderr_lines = []
        threading.Thread(target=self._drain_stderr, daemon=True).start()
        self._id = 0
        # The MCP handshake (must not be delayed by the RPC connection,
        # which is established in the background).
        result = self.request("initialize", {
            "protocolVersion": "2024-11-05",
            "capabilities": {},
            "clientInfo": {"name": "pytest", "version": "0"},
        })
        assert result["serverInfo"]["name"] == "librepcb", result
        self.notify("notifications/initialized")

    def request(self, method, params=None):
        """Send a request and return its result."""
        self._id += 1
        message = {"jsonrpc": "2.0", "id": self._id, "method": method}
        if params is not None:
            message["params"] = params
        self._write(message)
        while True:
            line = self.proc.stdout.readline()
            assert line, ("the MCP server closed its stdout — is its "
                          "environment set up? (uv --directory "
                          "dev/librepcb-mcp sync)")
            try:
                response = json.loads(line)
            except json.JSONDecodeError:
                raise AssertionError(
                    f"the MCP server wrote a non-JSON line: {line!r}\n"
                    "--- server stderr (last lines) ---\n"
                    + "".join(self.stderr_lines[-40:]))
            if response.get("id") == message["id"]:
                assert "error" not in response, response
                return response["result"]

    def notify(self, method):
        self._write({"jsonrpc": "2.0", "method": method})

    def call_tool(self, name, arguments=None):
        """Call a tool and return the raw result (content/isError)."""
        return self.request("tools/call", {
            "name": name, "arguments": arguments or {}})

    def close(self):
        self.proc.terminate()
        self.proc.wait(timeout=10)

    def _write(self, message):
        self.proc.stdin.write(json.dumps(message) + "\n")
        self.proc.stdin.flush()

    def _drain_stderr(self):
        for line in self.proc.stderr:
            self.stderr_lines.append(line)


def tool_text(result):
    """The concatenated text content of a tool result."""
    return "\n".join(
        block["text"] for block in result["content"]
        if block.get("type") == "text")


def call_ok(client, name, arguments=None):
    """Call a tool, assert success and return its parsed JSON result."""
    raw = client.call_tool(name, arguments)
    assert not raw.get("isError"), (
        f"tool {name} failed: {tool_text(raw)}\n"
        "--- server stderr (last lines) ---\n"
        + "".join(client.stderr_lines[-40:]))
    return json.loads(tool_text(raw))


def approve_connection(client, app, helpers):
    """Wait for the first-connection approval notification and click it.

    The client key is unknown to the application, so the connection
    request has to be confirmed interactively.
    """
    try:
        notification = helpers.wait_for_notification(
            app, "RPC Connection Request", timeout=30)
    except TimeoutError as e:
        raise AssertionError(
            "The RPC connection request notification did not appear.\n"
            "--- MCP server stderr ---\n"
            + "".join(client.stderr_lines)) from e
    notification.trigger()


# --- The tests --------------------------------------------------------------

# UUIDs of the library components used by the tests (from the
# "Populated Library" test library, tests/data/libraries).
RESISTOR_UUID = "ef80cd5e-2689-47ee-8888-31d04fc99174"
DEMO_COMPONENT_UUID = "45022bef-9310-4aa2-92ef-acec1b95aa4e"

# UUID of the "LibrePCB Base" library on the test API server (see
# tests/data/server/api/v1/libraries/v1, downloaded from its "blobs").
BASE_LIBRARY_UUID = "a9ddf0c6-9b1c-4730-b300-01b4f192ad40"


def test_mcp_library_tools(librepcb, helpers, tmp_path):
    """The library tools: Listing remote libraries, installing one from
    the (mocked) library server, querying the library database with
    raw SQL, and uninstalling again."""
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    config = tmp_path / ".config.json"

    with librepcb.open() as app:
        client = McpClient(config)
        try:
            approve_connection(client, app, helpers)

            # List the remote libraries (fetched from the API server).
            libraries = []
            deadline = time.time() + 30
            while True:
                libraries = call_ok(client, "list_remote_libraries")
                if libraries:
                    break
                assert time.time() < deadline, "no remote libraries showed up"
                time.sleep(0.5)
            names = {library["name"] for library in libraries}
            assert "LibrePCB Base" in names, libraries
            base = next(library for library in libraries
                        if library["uuid"] == BASE_LIBRARY_UUID)
            assert base["installed_version"] is None, base

            # Installing an unknown library is rejected clearly.
            raw = client.call_tool("install_libraries",
                                   {"libraries": ["Nope"]})
            assert raw["isError"] is True, raw
            assert "no remote library matching 'Nope'" in tool_text(raw)

            # Install by name; the download is served by the mock.
            result = call_ok(client, "install_libraries",
                             {"libraries": ["LibrePCB Base"]})
            assert result["installed"][0]["name"] == "LibrePCB Base", result
            libraries = call_ok(client, "list_remote_libraries")
            base = next(library for library in libraries
                        if library["uuid"] == BASE_LIBRARY_UUID)
            assert base["installed_version"] is not None, base

            # The library content is in the database now.
            rows = call_ok(client, "query_library_database",
                           {"query": "SELECT count(*) AS components "
                                     "FROM components"})
            assert rows[0]["components"] >= 10, rows
            # The schema can be inspected.
            rows = call_ok(client, "query_library_database",
                           {"query": "SELECT count(*) AS tables "
                                     "FROM sqlite_schema "
                                     "WHERE sql IS NOT NULL"})
            assert rows[0]["tables"] >= 10, rows

            # Uninstall again, by UUID.
            result = call_ok(client, "uninstall_libraries",
                             {"libraries": [BASE_LIBRARY_UUID]})
            assert result["uninstalled"][0]["name"] == "LibrePCB Base", result
            libraries = call_ok(client, "list_remote_libraries")
            base = next(library for library in libraries
                        if library["uuid"] == BASE_LIBRARY_UUID)
            assert base["installed_version"] is None, base
            rows = call_ok(client, "query_library_database",
                           {"query": "SELECT count(*) AS components "
                                     "FROM components"})
            assert rows[0]["components"] == 0, rows
        finally:
            client.close()


def test_mcp_symbol_tools(librepcb, helpers, tmp_path):
    """The symbol tools: Searching the library database for parts,
    placing symbols with default and with explicit representation/gate,
    adding a gate of a multi-gate component, listing and undoing."""
    librepcb.add_local_library_to_workspace("libraries/Populated Library.lplib")
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    config = tmp_path / ".config.json"

    with librepcb.open() as app:
        client = McpClient(config)
        try:
            approve_connection(client, app, helpers)

            # find_parts waits for the library scan (WorkspaceDb/wait),
            # but poll defensively until the resistor shows up.
            parts = []
            deadline = time.time() + 30
            while True:
                parts = [p for p in call_ok(client, "find_parts",
                                            {"query": "resistor"})
                         if p["component"] == RESISTOR_UUID]
                if parts:
                    break
                assert time.time() < deadline, "the resistor did not show up"
                time.sleep(0.5)
            resistor = parts[0]
            assert resistor["name"] == "Resistor", resistor
            assert resistor["prefix"] == "R", resistor
            assert resistor["default_value"] == "{{RESISTANCE}}", resistor
            european = next(
                r for r in resistor["representations"]
                if r["name"] == "European")
            assert european["norm"] == "IEC 60617", european
            assert european["gates"], european
            american = next(
                r for r in resistor["representations"]
                if r["name"] == "American")
            assert american["gates"], american

            # An empty query lists everything, up to the limit.
            parts = call_ok(client, "find_parts", {})
            assert len(parts) == 10, parts

            # Place a resistor with the default representation & gate.
            result = call_ok(client, "add_symbol", {
                "component": RESISTOR_UUID, "x_mm": 10, "y_mm": 5,
                "rotation_deg": 90})
            assert result["name"] == "R1", result
            assert result["x_mm"] == 10, result
            assert result["y_mm"] == 5, result
            assert result["rotation_deg"] == 90, result
            assert result["mirror"] is False, result
            resistor_instance = result["component"]

            # Place another one with an explicit representation & gate.
            result = call_ok(client, "add_symbol", {
                "component": RESISTOR_UUID, "x_mm": 20, "y_mm": 6,
                "representation": american["representation"],
                "gate": american["gates"][0]["gate"]})
            assert result["name"] == "R2", result

            # A multi-gate component: The Demo Component has a variant
            # with two gates, so its second gate can be added separately.
            parts = call_ok(client, "find_parts", {"query": "Demo Component"})
            demo = next(p for p in parts
                         if p["component"] == DEMO_COMPONENT_UUID)
            variant = next(v for v in demo["representations"]
                           if len(v["gates"]) >= 2)
            result = call_ok(client, "add_symbol", {
                "component": DEMO_COMPONENT_UUID, "x_mm": 0, "y_mm": 0})
            demo_instance = result["component"]
            result = call_ok(client, "add_gate", {
                "component_instance": demo_instance,
                "gate": variant["gates"][1]["gate"],
                "x_mm": 50, "y_mm": 50})

            # All four symbols are placed, with converted units.
            symbols = call_ok(client, "list_symbols")
            names = [s["name"] for s in symbols]
            assert len(symbols) == 4, symbols
            assert "R1" in names and "R2" in names, names
            placed = next(s for s in symbols if s["name"] == "R1")
            assert placed["x_mm"] == 10, placed
            assert placed["y_mm"] == 5, placed
            assert placed["rotation_deg"] == 90, placed
            assert placed["component"] == resistor_instance, placed
            demo_symbols = [s for s in symbols
                            if s["component"] == demo_instance]
            assert len(demo_symbols) == 2, symbols

            # The symbol tools work on the project's undo stack.
            state = call_ok(client, "undo")
            assert state["undone"], state
            assert len(call_ok(client, "list_symbols")) == 3
        finally:
            client.close()


def test_mcp_server(librepcb, helpers, tmp_path):
    """Smoke test for the MCP server: MCP handshake, the interactive
    confirmation of the first connection, and the tools working against
    a real application instance."""
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    # Redirect the client key to the test's temporary directory, so the
    # developer's ".config.json" is not touched.
    config = tmp_path / ".config.json"

    with librepcb.open() as app:
        client = McpClient(config)
        try:
            # The server exposes its tools.
            tools = client.request("tools/list")["tools"]
            names = {tool["name"] for tool in tools}
            assert "get_workspace_info" in names, names
            assert "list_open_projects" in names, names

            # The client key is unknown to the application, so the
            # connection request has to be confirmed interactively.
            approve_connection(client, app, helpers)

            # Workspace info → the workspace of this app instance.
            result = tool_text(client.call_tool("get_workspace_info"))
            assert librepcb.workspace_path.replace("\\", "/") in result

            # The project is opened asynchronously after startup, so
            # poll until it shows up in list_open_projects.
            projects = []
            deadline = time.time() + 10
            while True:
                projects = call_ok(client, "list_open_projects")
                if any(p["name"] == "Empty Project" for p in projects):
                    break
                assert time.time() < deadline, \
                    f"the project did not show up: {projects}"
                time.sleep(0.1)
            project = next(p for p in projects
                           if p["name"] == "Empty Project")
            assert project["unsaved_changes"] is False, project
            assert "Empty Project.lpp" in project["path"], project
        finally:
            client.close()


def test_mcp_server_not_running(tmp_path):
    """Without a running application, the tools fail with a readable
    error instead of blocking forever."""
    client = McpClient(tmp_path / ".config.json")
    try:
        result = client.call_tool("get_workspace_info")
        assert result["isError"] is True, result
        assert "Could not connect" in tool_text(result), result
    finally:
        client.close()


def test_mcp_project_tools(librepcb, helpers, tmp_path):
    """The project tools: implicit resolution of the CLI-opened project,
    metadata editing with undo/redo, saving, the guarded close, opening
    by path, creating a new project and explicit resolution."""
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    config = tmp_path / ".config.json"

    with librepcb.open() as app:
        client = McpClient(config)
        try:
            approve_connection(client, app, helpers)

            # The CLI project is opened asynchronously, so poll until it
            # shows up.
            deadline = time.time() + 10
            while not call_ok(client, "list_open_projects"):
                assert time.time() < deadline, "the project did not show up"
                time.sleep(0.1)

            # get_project resolves the only open project implicitly.
            info = call_ok(client, "get_project")
            assert info["name"] == "Empty Project"
            assert info["unsaved_changes"] is False
            assert len(info["sheets"]) == 1, info
            assert len(info["boards"]) == 1, info
            assert info["sheets"][0]["name"], info
            assert info["next_undo"] is None and info["next_redo"] is None
            initial_author = info["author"]
            initial_version = info["version"]
            path = info["path"]
            assert path.endswith("Empty Project.lpp"), path

            # Set metadata: Only the given fields change.
            info = call_ok(client, "set_project_metadata",
                           {"author": "MCP Test", "version": "1.2.3"})
            assert info["author"] == "MCP Test"
            assert info["version"] == "1.2.3"
            assert info["name"] == "Empty Project"  # Untouched.
            assert info["unsaved_changes"] is True

            # Undo reverts, redo re-applies.
            state = call_ok(client, "undo")
            assert state["undone"], state
            info = call_ok(client, "get_project")
            assert info["author"] == initial_author
            assert info["version"] == initial_version
            assert info["next_undo"] is None
            assert info["next_redo"] == state["undone"]
            state = call_ok(client, "redo")
            assert state["redone"] is not None, state
            info = call_ok(client, "get_project")
            assert info["author"] == "MCP Test"

            # Save clears the unsaved state.
            result = call_ok(client, "save_project")
            assert result == {"saved": True, "project": "Empty Project"}
            assert call_ok(client, "get_project")["unsaved_changes"] is False

            # Closing a project with unsaved changes is guarded...
            call_ok(client, "set_project_metadata", {"author": "Lost Author"})
            raw = client.call_tool("close_project")
            assert raw["isError"] is True, raw
            assert "unsaved" in tool_text(raw), tool_text(raw)
            # ...but can be forced.
            result = call_ok(client, "close_project",
                             {"discard_unsaved_changes": True})
            assert result == {"closed": True, "project": "Empty Project"}
            assert call_ok(client, "list_open_projects") == []

            # Reopen by path: The saved (not the discarded) author.
            info = call_ok(client, "open_project", {"path": path})
            assert info["name"] == "Empty Project"
            info = call_ok(client, "get_project")
            assert info["author"] == "MCP Test"
            assert info["unsaved_changes"] is False

            # Create another project — now two are open, so explicit
            # references are needed (by name, index and path).
            new_path = str(tmp_path / "MCP Test Project"
                           / "MCP Test Project.lpp")
            info = call_ok(client, "create_project",
                           {"path": new_path, "name": "MCP Test"})
            assert info["name"] == "MCP Test"
            assert info["path"] == new_path
            projects = call_ok(client, "list_open_projects")
            assert {p["name"] for p in projects} == \
                {"Empty Project", "MCP Test"}
            info = call_ok(client, "get_project", {"project": "MCP Test"})
            assert info["name"] == "MCP Test"
            for index in (1, 2):
                info = call_ok(client, "get_project", {"project": index})
                assert info["name"] in ("Empty Project", "MCP Test")
            # An unknown reference is reported clearly.
            raw = client.call_tool("get_project", {"project": "Nope"})
            assert raw["isError"] is True, raw
            assert "no open project matching 'Nope'" in tool_text(raw)
        finally:
            client.close()


def wait_for_part(client, component, query, timeout=30):
    """Wait until find_parts finds a library component (the library
    scan runs in the background after the application startup)."""
    deadline = time.time() + timeout
    while True:
        parts = [p for p in call_ok(client, "find_parts", {"query": query})
                 if p["component"] == component]
        if parts:
            return parts[0]
        assert time.time() < deadline, f"part {component} did not show up"
        time.sleep(0.5)


def test_mcp_rule_checks(librepcb, helpers, tmp_path):
    """The rule check tools: Running the ERC & DRC, approving and
    un-approving messages by index, and rejecting outdated indices."""
    librepcb.add_local_library_to_workspace("libraries/Populated Library.lplib")
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    config = tmp_path / ".config.json"

    with librepcb.open() as app:
        client = McpClient(config)
        try:
            approve_connection(client, app, helpers)

            # Approving before any run is rejected with a hint.
            raw = client.call_tool("approve_rule_checks", {"indices": [1]})
            assert raw["isError"] is True, raw
            assert "run_rule_checks first" in tool_text(raw)

            # A placed but unconnected resistor yields ERC messages.
            wait_for_part(client, RESISTOR_UUID, "resistor")
            call_ok(client, "add_symbol", {
                "component": RESISTOR_UUID, "x_mm": 10, "y_mm": 5})
            erc = call_ok(client, "run_rule_checks")
            assert erc["check"] == "erc", erc
            assert erc["project"] == "Empty Project", erc
            messages = erc["messages"]
            assert messages, erc
            assert [m["index"] for m in messages] == \
                list(range(1, len(messages) + 1)), messages
            for message in messages:
                assert message["severity"] in ("error", "warning", "hint")
                assert message["message"], message
                assert message["approved"] is False, message
            assert erc["counts"]["approved"] == 0, erc
            total = len(messages)

            # Invalid indices are rejected.
            raw = client.call_tool("approve_rule_checks",
                                   {"indices": [total + 1]})
            assert raw["isError"] is True, raw
            assert "Invalid message indices" in tool_text(raw)

            # Approve the first message: It disappears from the list
            # (unless approved ones are requested).
            result = call_ok(client, "approve_rule_checks", {"indices": [1]})
            assert result["approved"] == [messages[0]["message"]], result
            erc = call_ok(client, "run_rule_checks")
            assert erc["counts"]["approved"] == 1, erc
            assert len(erc["messages"]) == total - 1, erc
            erc = call_ok(client, "run_rule_checks",
                          {"include_approved": True})
            approved = [m for m in erc["messages"] if m["approved"]]
            assert [m["message"] for m in approved] == \
                [messages[0]["message"]], erc

            # Modifying the project invalidates the indices.
            call_ok(client, "set_project_metadata", {"author": "MCP"})
            raw = client.call_tool("approve_rule_checks",
                                   {"indices": [1], "approved": False})
            assert raw["isError"] is True, raw
            assert "Run the check again" in tool_text(raw)

            # Re-run, then un-approve the approved message again.
            erc = call_ok(client, "run_rule_checks",
                          {"include_approved": True})
            index = next(m["index"] for m in erc["messages"]
                         if m["approved"])
            result = call_ok(client, "approve_rule_checks",
                             {"indices": [index], "approved": False})
            assert result["unapproved"] == [messages[0]["message"]], result
            erc = call_ok(client, "run_rule_checks")
            assert erc["counts"]["approved"] == 0, erc
            assert len(erc["messages"]) == total, erc

            # The DRC of the (only, empty) board complains about the
            # missing board outline.
            drc = call_ok(client, "run_rule_checks",
                          {"check": "drc", "quick": True})
            assert drc["check"] == "drc", drc
            assert drc["board"] == "default", drc
            assert drc["quick"] is True, drc
            drc = call_ok(client, "run_rule_checks",
                          {"check": "drc", "board": 1})
            assert drc["quick"] is False, drc
            assert drc["counts"]["error"] >= 1, drc
            assert any(m["message"] == "Missing device: 'R1'"
                       for m in drc["messages"]), drc
            index = drc["messages"][0]["index"]
            # Note: RuleCheck/set currently applies DRC approvals but
            # answers with an InternalError (see rulecheckrpc.cpp), so
            # only its effect is checked here. Once fixed, use call_ok().
            client.call_tool("approve_rule_checks", {
                "check": "drc", "indices": [index]})
            drc = call_ok(client, "run_rule_checks", {"check": "drc"})
            assert drc["counts"]["approved"] == 1, drc

            # Invalid arguments are reported clearly.
            raw = client.call_tool("run_rule_checks", {"check": "nope"})
            assert raw["isError"] is True, raw
            assert "Invalid check 'nope'" in tool_text(raw)
            raw = client.call_tool("run_rule_checks",
                                   {"check": "drc", "board": "Nope"})
            assert raw["isError"] is True, raw
            assert "no board matching 'Nope'" in tool_text(raw)
        finally:
            client.close()


def test_mcp_export_graphics(librepcb, helpers, tmp_path):
    """The graphics export: Inline images (MCP image content) and files
    in various formats, for schematics and boards."""
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    config = tmp_path / ".config.json"

    with librepcb.open() as app:
        client = McpClient(config)
        try:
            approve_connection(client, app, helpers)

            # Inline: A JSON info block plus the image itself.
            raw = client.call_tool("export_graphics")
            assert not raw.get("isError"), raw
            text, image = raw["content"]
            info = json.loads(text["text"])
            assert info["schematic"] == "Main", info
            assert info["format"] == "png", info
            assert info["dpi"] == 100, info
            assert image["type"] == "image", image
            assert image["mimeType"] == "image/png", image
            assert base64.b64decode(image["data"]).startswith(b"\x89PNG")

            raw = client.call_tool("export_graphics", {
                "board": "default", "format": "jpg", "realistic": True})
            assert not raw.get("isError"), raw
            image = raw["content"][1]
            assert image["mimeType"] == "image/jpeg", image
            assert base64.b64decode(image["data"]).startswith(b"\xff\xd8")

            # Files: The format is determined by the extension.
            pdf = tmp_path / "out" / "board.pdf"
            info = call_ok(client, "export_graphics", {
                "board": 1, "path": str(pdf), "bottom_side": True})
            assert info["paths"] == [str(pdf)], info
            assert pdf.read_bytes().startswith(b"%PDF")
            svg = tmp_path / "out" / "schematic.svg"
            info = call_ok(client, "export_graphics", {
                "schematic": "Main", "path": str(svg), "dpi": 150})
            assert info["paths"] == [str(svg)], info
            assert info["dpi"] == 150, info
            assert b"<svg" in svg.read_bytes()

            # Invalid arguments are reported clearly.
            for arguments, error in [
                    ({"format": "pdf"}, "cannot be returned inline"),
                    ({"path": "relative.png"}, "must be absolute"),
                    ({"realistic": True}, "only supported for boards"),
                    ({"board": 1, "schematic": 1}, "not both")]:
                raw = client.call_tool("export_graphics", arguments)
                assert raw["isError"] is True, (arguments, raw)
                assert error in tool_text(raw), (arguments, raw)
        finally:
            client.close()


def test_mcp_smoke_script(librepcb, helpers, tmp_path):
    """The smoke test script (dev/librepcb-mcp/smoke.py) passes, incl.
    its write workflow — keeps the script working as the tools evolve."""
    librepcb.add_local_library_to_workspace("libraries/Populated Library.lplib")
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    env = dict(os.environ, LIBREPCB_MCP_CONFIG=str(tmp_path / ".config.json"))
    with librepcb.open() as app:
        proc = subprocess.Popen(
            ["uv", "--directory", str(MCP_SERVER_DIR), "run", "python",
             "smoke.py", "--create", str(tmp_path / "smoke")],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env,
            text=True)
        try:
            notification = helpers.wait_for_notification(
                app, "RPC Connection Request", timeout=30)
            notification.trigger()
            output, _ = proc.communicate(timeout=120)
        finally:
            if proc.poll() is None:
                proc.kill()
        assert proc.returncode == 0, output
        assert "PASSED" in output, output
        assert "ok    create_project" in output, output
        assert "ok    export_graphics" in output, output
