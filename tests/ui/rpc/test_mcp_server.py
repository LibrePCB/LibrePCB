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


# --- The tests --------------------------------------------------------------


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
            notification = helpers.wait_for_notification(
                app, "RPC Connection Request")
            notification.trigger()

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
            notification = helpers.wait_for_notification(
                app, "RPC Connection Request")
            notification.trigger()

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
