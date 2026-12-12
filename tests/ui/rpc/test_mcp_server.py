#!/usr/bin/env python
# -*- coding: utf-8 -*-

"""
Test the LibrePCB MCP server (librepcb-mcp) against a real application
instance.

The MCP server executable is expected next to the LibrePCB executable
(passed with --librepcb-executable). It is spawned as a subprocess and
driven over stdio with a minimal MCP client (JSON-RPC), so this test needs
no MCP SDK installed. Its first connection requires the interactive
confirmation of the client key, so the test clicks the notification —
like test_rpc_server.py does for the raw RPC protocol.
"""

import base64
import json
import os
import queue
import subprocess
import threading
import time

import pytest


@pytest.fixture
def mcp_executable(request):
    """Path to the librepcb-mcp executable next to the LibrePCB executable
    (installation), or in its sibling directory (CMake build directory)."""
    librepcb = os.path.abspath(request.config.getoption("--librepcb-executable"))
    name = "librepcb-mcp" + (".exe" if os.name == "nt" else "")
    directory = os.path.dirname(librepcb)
    candidates = [
        os.path.join(directory, name),
        os.path.join(directory, os.pardir, "librepcb-mcp", name),
    ]
    for path in candidates:
        if os.path.exists(path):
            return os.path.abspath(path)
    raise Exception(f"MCP server executable not found in {candidates}.")


# --- A minimal MCP stdio client ----------------------------------------------


class McpClient:
    """Drives the MCP server subprocess over stdio (line-delimited JSON)."""

    def __init__(self, executable, config_dir, env):
        # A fresh client key per test run: The connection request pops
        # up in the application and has to be confirmed interactively.
        # The environment of the application is used to discover its
        # instance file (in its isolated runtime directory).
        env = dict(env, LIBREPCB_MCP_CONFIG_DIR=str(config_dir))
        self.proc = subprocess.Popen(
            [executable],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=env,
            text=True,
            encoding="utf-8",
        )
        # Drain stderr continuously (otherwise the server could block
        # on a full pipe) and keep it for diagnostics.
        self.stderr_lines = []
        threading.Thread(target=self._drain_stderr, daemon=True).start()
        # Read stdout in the background too, to allow timeouts when the
        # server does not respond (instead of blocking forever).
        self.stdout_lines = queue.Queue()
        threading.Thread(target=self._read_stdout, daemon=True).start()
        self._id = 0
        # The MCP handshake (must not be delayed by the RPC connection,
        # which is established in the background).
        result = self.request(
            "initialize",
            {
                "protocolVersion": "2024-11-05",
                "capabilities": {},
                "clientInfo": {"name": "pytest", "version": "0"},
            },
        )
        assert result["serverInfo"]["name"] == "librepcb", result
        self.notify("notifications/initialized")

    def request(self, method, params=None, timeout=60):
        """Send a request and return its result."""
        self._id += 1
        message = {"jsonrpc": "2.0", "id": self._id, "method": method}
        if params is not None:
            message["params"] = params
        self._write(message)
        deadline = time.time() + timeout
        while True:
            try:
                line = self.stdout_lines.get(
                    timeout=max(deadline - time.time(), 0)
                )
            except queue.Empty:
                raise AssertionError(
                    f"no response to {method} within {timeout}s\n" + self.stderr()
                )
            assert line, "the MCP server closed its stdout\n" + self.stderr()
            try:
                response = json.loads(line)
            except json.JSONDecodeError:
                raise AssertionError(
                    f"the MCP server wrote a non-JSON line: {line!r}\n" + self.stderr()
                )
            if response.get("id") == message["id"]:
                assert "error" not in response, response
                return response["result"]

    def notify(self, method):
        self._write({"jsonrpc": "2.0", "method": method})

    def call_tool(self, name, arguments=None):
        """Call a tool and return the raw result (content/isError)."""
        return self.request("tools/call", {"name": name, "arguments": arguments or {}})

    def stderr(self):
        """The last lines of the server's stderr, for diagnostics."""
        return "--- MCP server stderr ---\n" + "".join(self.stderr_lines[-40:])

    def close(self):
        self.proc.stdin.close()  # The server exits when stdin is closed.
        try:
            self.proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            raise

    def _write(self, message):
        self.proc.stdin.write(json.dumps(message) + "\n")
        self.proc.stdin.flush()

    def _read_stdout(self):
        for line in self.proc.stdout:
            self.stdout_lines.put(line)
        self.stdout_lines.put("")  # EOF

    def _drain_stderr(self):
        for line in self.proc.stderr:
            self.stderr_lines.append(line)


def tool_text(result):
    """The concatenated text content of a tool result."""
    return "\n".join(
        block["text"] for block in result["content"] if block.get("type") == "text"
    )


def call_ok(client, name, arguments=None):
    """Call a tool, assert success and return its parsed JSON result."""
    raw = client.call_tool(name, arguments)
    assert not raw.get("isError"), (
        f"tool {name} failed: {tool_text(raw)}\n" + client.stderr()
    )
    return json.loads(tool_text(raw))


def call_error(client, name, arguments=None):
    """Call a tool, assert failure and return its error message."""
    raw = client.call_tool(name, arguments)
    assert raw.get("isError") is True, raw
    return tool_text(raw)


def approve_connection(client, app, helpers):
    """Wait for the connection request in the RPC clients popup and accept
    it, allowing to modify projects and libraries without asking.

    The client key is unknown to the application, so the connection
    request has to be confirmed interactively.
    """
    try:
        helpers.accept_rpc_request(
            app,
            "LibrePCB MCP Server",
            levels={
                "Projects": "Write",
                "Libraries": "Write",
                "Remote Libraries": "Write",
            },
            timeout=30,
        )
    except TimeoutError as e:
        raise AssertionError(
            "The RPC connection request did not appear.\n" + client.stderr()
        ) from e


def wait_for_project(client, name, timeout=10):
    """Wait until a project is open (projects passed on the command line
    are opened asynchronously after startup) and return its status."""
    deadline = time.time() + timeout
    while True:
        projects = call_ok(client, "status")["projects"]
        project = next((p for p in projects if p["name"] == name), None)
        if project:
            return project
        assert time.time() < deadline, f"project {name} did not show up"
        time.sleep(0.1)


# --- The tests --------------------------------------------------------------

# UUID of the "Resistor" component of the "Populated Library" test library
# (tests/data/libraries).
RESISTOR_UUID = "ef80cd5e-2689-47ee-8888-31d04fc99174"

# UUID of the "LibrePCB Base" library on the test API server (see
# tests/data/server/api/v1/libraries/v1, downloaded from its "blobs").
BASE_LIBRARY_UUID = "a9ddf0c6-9b1c-4730-b300-01b4f192ad40"


def test_mcp_server(librepcb, helpers, tmp_path, mcp_executable):
    """Smoke test for the MCP server: MCP handshake, the interactive
    confirmation of the first connection, and the status tool working
    against a real application instance."""
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    with librepcb.open() as app:
        # Redirect the client key to the test's temporary directory, so
        # the developer's configuration is not touched.
        client = McpClient(mcp_executable, tmp_path / "config", librepcb.env)
        try:
            # The server exposes its tools (without being connected yet).
            tools = client.request("tools/list")["tools"]
            names = {tool["name"] for tool in tools}
            assert {"status", "help", "parts_add", "render"} <= names, names

            # The client key is unknown to the application, so the
            # connection request has to be confirmed interactively.
            approve_connection(client, app, helpers)

            # The status reports the workspace and project of this app
            # instance.
            project = wait_for_project(client, "Empty Project")
            assert project["unsaved_changes"] is False, project
            assert project["path"].endswith("Empty Project.lpp"), project
            status = call_ok(client, "status")
            assert status["connection"] == "connected", status

            # The client key was stored in the configuration directory.
            assert (tmp_path / "config" / "rpc-client-key").is_file()
        finally:
            client.close()


def test_mcp_server_not_running(librepcb, tmp_path, mcp_executable):
    """Without a running application, the tools fail with a readable
    error instead of blocking forever."""
    client = McpClient(mcp_executable, tmp_path / "config", librepcb.env)
    try:
        status = call_ok(client, "status")
        assert status["connection"] == "disconnected", status
        assert "Cannot connect to LibrePCB" in status["error"], status
    finally:
        client.close()


def test_mcp_library_tools(librepcb, helpers, tmp_path, mcp_executable):
    """The library tools: Listing remote libraries, installing one from
    the (mocked) library server, searching it and uninstalling again."""
    with librepcb.open() as app:
        client = McpClient(mcp_executable, tmp_path / "config", librepcb.env)
        try:
            approve_connection(client, app, helpers)

            # List the remote libraries (fetched from the API server).
            libraries = call_ok(client, "library_list_remote")["libraries"]
            base = next(lib for lib in libraries if lib["uuid"] == BASE_LIBRARY_UUID)
            assert base["name"] == "LibrePCB Base", base
            assert base["installed"] is None, base

            # Installing an unknown library is rejected clearly.
            error = call_error(client, "library_install", {"install": ["Nope"]})
            assert "No remote library 'Nope'" in error, error

            # Install by name; the download is served by the mock.
            result = call_ok(client, "library_install", {"install": ["LibrePCB Base"]})
            assert result["ok"] is True, result
            libraries = call_ok(client, "library_list_remote", {"query": "Base"})[
                "libraries"
            ]
            assert libraries[0]["installed"] == base["available"], libraries

            # The library content can be searched (after the library
            # scan, which runs in the background).
            deadline = time.time() + 30
            while True:
                result = call_ok(
                    client, "library_search", {"type": "library", "query": ""}
                )
                if any(r["name"] == "LibrePCB Base" for r in result["results"]):
                    break
                assert time.time() < deadline, f"library not found: {result}"
                time.sleep(0.5)

            # Uninstall again, by UUID.
            result = call_ok(
                client, "library_install", {"uninstall": [BASE_LIBRARY_UUID]}
            )
            assert result["installed_libraries"] == [], result
            libraries = call_ok(client, "library_list_remote", {"query": "Base"})[
                "libraries"
            ]
            assert libraries[0]["installed"] is None, libraries
        finally:
            client.close()


def test_mcp_project_tools(librepcb, helpers, tmp_path, mcp_executable):
    """The project tools: Metadata editing with undo/redo, saving, the
    guarded close, opening by path, creating a new project and explicit
    project selection."""
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    with librepcb.open() as app:
        client = McpClient(mcp_executable, tmp_path / "config", librepcb.env)
        try:
            approve_connection(client, app, helpers)
            project = wait_for_project(client, "Empty Project")
            path = project["path"]
            initial_version = project["version"]

            # Set metadata (the only open project is selected implicitly).
            call_ok(client, "project_set", {"author": "MCP Test", "version": "1.2.3"})
            project = wait_for_project(client, "Empty Project")
            assert project["version"] == "1.2.3", project
            assert project["unsaved_changes"] is True, project

            # Undo reverts, redo re-applies.
            result = call_ok(client, "undo")
            assert result["undone"], result
            assert result["next_redo"] == result["undone"][0], result
            project = wait_for_project(client, "Empty Project")
            assert project["version"] == initial_version, project
            result = call_ok(client, "undo", {"redo": True})
            project = wait_for_project(client, "Empty Project")
            assert project["version"] == "1.2.3", project
            error = call_error(client, "undo", {"redo": True})
            assert "Nothing to redo" in error, error

            # Save clears the unsaved state.
            result = call_ok(client, "project_save")
            assert result["saved"] is True, result
            project = wait_for_project(client, "Empty Project")
            assert project["unsaved_changes"] is False, project

            # Closing a project with unsaved changes is guarded...
            call_ok(client, "project_set", {"version": "lost"})
            error = call_error(client, "project_close")
            assert "unsaved changes" in error, error
            # ...but can be forced.
            result = call_ok(client, "project_close", {"discard": True})
            assert result["closed"] is True, result
            assert call_ok(client, "status")["projects"] == []

            # Reopen by path: The saved (not the discarded) version.
            call_ok(client, "project_open", {"path": path})
            project = wait_for_project(client, "Empty Project")
            assert project["version"] == "1.2.3", project

            # Create another project, now two are open.
            result = call_ok(
                client,
                "project_create",
                {"name": "MCP Test", "path": str(tmp_path / "MCP Test")},
            )
            assert result["name"] == "MCP Test", result
            assert result["boards"] == ["default"], result
            projects = call_ok(client, "status")["projects"]
            assert {p["name"] for p in projects} == {"Empty Project", "MCP Test"}

            # Explicit selection by name; unknown names are rejected.
            call_ok(client, "project_set", {"project": "MCP Test", "version": "v2"})
            project = wait_for_project(client, "MCP Test")
            assert project["version"] == "v2", project
            error = call_error(client, "project_save", {"project": "Nope"})
            assert "Nope" in error, error
        finally:
            client.close()


def test_mcp_schematic_tools(librepcb, helpers, tmp_path, mcp_executable):
    """The schematic tools: Adding parts from the workspace library
    (snapped to the grid), listing them, running the ERC, rendering the
    schematic and undoing step by step."""
    librepcb.add_local_library_to_workspace("libraries/Populated Library.lplib")
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    with librepcb.open() as app:
        client = McpClient(mcp_executable, tmp_path / "config", librepcb.env)
        try:
            approve_connection(client, app, helpers)
            wait_for_project(client, "Empty Project")

            # The component is found in the workspace library.
            result = call_ok(
                client, "library_search", {"type": "component", "query": "resistor"}
            )
            assert [r["uuid"] for r in result["results"]] == [RESISTOR_UUID]

            # Add parts, by name and by UUID.
            result = call_ok(
                client,
                "parts_add",
                {
                    "parts": [
                        {"component": "Resistor", "position": [100, 100]},
                        {
                            "component": RESISTOR_UUID,
                            "designator": "R5",
                            "position": [50.8, 101.6],
                            "rotation": 90,
                        },
                    ]
                },
            )
            added = {p["designator"]: p for p in result["added"]}
            assert set(added) == {"R1", "R5"}, result
            assert added["R1"]["symbols"]["R1"]["position"] == [99.06, 99.06]
            assert added["R5"]["symbols"]["R5"]["position"] == [50.8, 101.6]
            assert any("snapped" in note for note in result["notes"]), result
            parts = call_ok(client, "parts_list")["parts"]
            assert {p["designator"] for p in parts} == {"R1", "R5"}, parts

            # The ERC runs on the project.
            result = call_ok(client, "run_checks", {"check": "erc"})
            assert "messages" in result and "counts" in result, result

            # Render the schematic as an image.
            raw = client.call_tool("render", {"target": "schematic", "dpi": 50})
            assert not raw.get("isError"), tool_text(raw)
            images = [b for b in raw["content"] if b["type"] == "image"]
            assert len(images) == 1, raw
            assert images[0]["mimeType"] == "image/png", images
            assert base64.b64decode(images[0]["data"])[:4] == b"\x89PNG"

            # An attribute is set on a part, typed according to the library
            # component (transmitted as an S-expression node).
            result = call_ok(
                client,
                "parts_modify",
                {
                    "parts": [
                        {
                            "designator": "R1",
                            "attributes": {"RESISTANCE": "10k"},
                        }
                    ]
                },
            )
            assert result["done"] == ["R1 properties set"], result

            # Each modification and added part is a separate undo step.
            call_ok(client, "undo")
            parts = call_ok(client, "parts_list")["parts"]
            assert [p["designator"] for p in parts] == ["R1", "R5"], parts
            call_ok(client, "undo")
            parts = call_ok(client, "parts_list")["parts"]
            assert [p["designator"] for p in parts] == ["R1"], parts
            call_ok(client, "undo")
            assert call_ok(client, "parts_list")["parts"] == []
        finally:
            client.close()
