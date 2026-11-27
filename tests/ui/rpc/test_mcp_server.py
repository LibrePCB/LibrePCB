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
                raw = client.call_tool("list_open_projects")
                assert not raw.get("isError"), (
                    tool_text(raw)
                    + "\n--- server stderr (last lines) ---\n"
                    + "".join(client.stderr_lines[-40:]))
                projects = json.loads(tool_text(raw))
                if any(p["name"] == "Empty Project" for p in projects):
                    break
                assert time.time() < deadline, \
                    f"the project did not show up: {result}"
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
