"""
Test the LibrePCB MCP server (librepcb-mcp) against a real application
instance.
"""

import base64
import os
import time

from conftest import RPC_CLIENT_PRIVKEY

from .mcpclient import McpClient, get_tool_text

RESISTOR_UUID = "ef80cd5e-2689-47ee-8888-31d04fc99174"
BASE_LIBRARY_UUID = "a9ddf0c6-9b1c-4730-b300-01b4f192ad40"


def test_interactive_connection(librepcb, helpers, mcp_executable):
    """
    Smoke test for the MCP server: MCP handshake, the interactive confirmation
    of the first connection, and the status tool working against a real
    application instance.
    """
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    with (
        librepcb.open() as app,
        McpClient(mcp_executable, librepcb.config_dir, librepcb.env) as client,
    ):
        # The server exposes its tools (without being connected yet).
        tools = client.request("tools/list")["tools"]
        names = {tool["name"] for tool in tools}
        assert {"status", "help", "parts_add", "render"} <= names, names

        # The client key is unknown to the application, so the
        # connection request has to be confirmed interactively.
        helpers.accept_rpc_request(app, "LibrePCB MCP Server")

        # The status reports the workspace and project of this app instance.
        project = client.wait_for_project("Empty Project")
        assert project["unsaved_changes"] is False, project
        assert project["path"].endswith("Empty Project.lpp"), project
        status = client.call("status")
        assert status["connection"] == "connected", status

        # The client key was stored in the configuration directory.
        assert os.path.exists(os.path.join(librepcb.config_dir, "rpc-client-key"))


def test_not_running(librepcb, mcp_executable):
    """
    Without a running application, the tools fail with a readable
    error instead of blocking forever.
    """
    with McpClient(mcp_executable, librepcb.config_dir, librepcb.env) as client:
        status = client.call("status")
        assert status["connection"] == "disconnected", status
        assert "Cannot connect to LibrePCB" in status["error"], status


def test_library_tools(librepcb, mcp_executable):
    """
    The library tools: Listing remote libraries, installing one from
    the (mocked) library server, searching it and uninstalling again.
    """
    with (
        librepcb.open(),
        McpClient(
            mcp_executable,
            librepcb.config_dir,
            librepcb.env,
            key=RPC_CLIENT_PRIVKEY,
        ) as client,
    ):
        # List the remote libraries (fetched from the API server).
        libraries = client.call("library_list_remote")["libraries"]
        base = next(lib for lib in libraries if lib["uuid"] == BASE_LIBRARY_UUID)
        assert base["name"] == "LibrePCB Base", base
        assert base["installed"] is None, base

        # Installing an unknown library is rejected clearly.
        error = client.call_error("library_install", {"install": ["Nope"]})
        assert "No remote library 'Nope'" in error, error

        # Install by name; the download is served by the mock.
        result = client.call("library_install", {"install": ["LibrePCB Base"]})
        assert result["ok"] is True, result
        libraries = client.call("library_list_remote", {"query": "Base"})["libraries"]
        assert libraries[0]["installed"] == base["available"], libraries

        # The library content can be searched (after the library
        # scan, which runs in the background).
        deadline = time.time() + 10
        while True:
            result = client.call("library_search", {"type": "library", "query": ""})
            if any(r["name"] == "LibrePCB Base" for r in result["results"]):
                break
            assert time.time() < deadline, f"library not found: {result}"
            time.sleep(0.01)

        # Uninstall again, by UUID.
        result = client.call("library_install", {"uninstall": [BASE_LIBRARY_UUID]})
        assert result["installed_libraries"] == [], result
        libraries = client.call("library_list_remote", {"query": "Base"})["libraries"]
        assert libraries[0]["installed"] is None, libraries


def test_project_tools(librepcb, mcp_executable):
    """
    The project tools: Metadata editing with undo/redo, saving, the
    guarded close, opening by path, creating a new project and explicit
    project selection.
    """
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    with (
        librepcb.open(),
        McpClient(
            mcp_executable,
            librepcb.config_dir,
            librepcb.env,
            key=RPC_CLIENT_PRIVKEY,
        ) as client,
    ):
        project = client.wait_for_project("Empty Project")
        path = project["path"]
        initial_version = project["version"]

        # Set metadata (the only open project is selected implicitly).
        client.call("project_set", {"author": "MCP Test", "version": "1.2.3"})
        project = client.wait_for_project("Empty Project")
        assert project["version"] == "1.2.3", project
        assert project["unsaved_changes"] is True, project

        # Undo reverts, redo re-applies.
        result = client.call("undo")
        assert result["undone"], result
        assert result["next_redo"] == result["undone"][0], result
        project = client.wait_for_project("Empty Project")
        assert project["version"] == initial_version, project
        result = client.call("undo", {"redo": True})
        project = client.wait_for_project("Empty Project")
        assert project["version"] == "1.2.3", project
        error = client.call_error("undo", {"redo": True})
        assert "Nothing to redo" in error, error

        # Save clears the unsaved state.
        result = client.call("project_save")
        assert result["saved"] is True, result
        project = client.wait_for_project("Empty Project")
        assert project["unsaved_changes"] is False, project

        # Closing a project with unsaved changes is guarded...
        client.call("project_set", {"version": "lost"})
        error = client.call_error("project_close")
        assert "unsaved changes" in error, error
        # ...but can be forced.
        result = client.call("project_close", {"discard": True})
        assert result["closed"] is True, result
        assert client.call("status")["projects"] == []

        # Reopen by path: The saved (not the discarded) version.
        client.call("project_open", {"path": path})
        project = client.wait_for_project("Empty Project")
        assert project["version"] == "1.2.3", project

        # Create another project, now two are open.
        result = client.call(
            "project_create",
            {"name": "MCP Test", "path": os.path.join(librepcb.tmpdir, "MCP Test")},
        )
        assert result["name"] == "MCP Test", result
        assert result["boards"] == ["default"], result
        projects = client.call("status")["projects"]
        assert {p["name"] for p in projects} == {"Empty Project", "MCP Test"}

        # Explicit selection by name; unknown names are rejected.
        client.call("project_set", {"project": "MCP Test", "version": "v2"})
        project = client.wait_for_project("MCP Test")
        assert project["version"] == "v2", project
        error = client.call_error("project_save", {"project": "Nope"})
        assert "Nope" in error, error


def test_schematic_tools(librepcb, mcp_executable):
    """
    The schematic tools: Adding parts from the workspace library
    (snapped to the grid), listing them, running the ERC, rendering the
    schematic and undoing step by step.
    """
    librepcb.add_local_library_to_workspace("libraries/Populated Library.lplib")
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    with (
        librepcb.open(),
        McpClient(
            mcp_executable,
            librepcb.config_dir,
            librepcb.env,
            key=RPC_CLIENT_PRIVKEY,
        ) as client,
    ):
        client.wait_for_project("Empty Project")

        # The component is found in the workspace library.
        result = client.call(
            "library_search", {"type": "component", "query": "resistor"}
        )
        assert [r["uuid"] for r in result["results"]] == [RESISTOR_UUID]

        # Add parts, by name and by UUID.
        result = client.call(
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
        parts = client.call("parts_list")["parts"]
        assert {p["designator"] for p in parts} == {"R1", "R5"}, parts

        # The ERC runs on the project.
        result = client.call("run_checks", {"check": "erc"})
        assert "messages" in result and "counts" in result, result

        # Render the schematic as an image.
        raw = client.call_tool("render", {"target": "schematic", "dpi": 50})
        assert not raw.get("isError"), get_tool_text(raw)
        images = [b for b in raw["content"] if b["type"] == "image"]
        assert len(images) == 1, raw
        assert images[0]["mimeType"] == "image/png", images
        assert base64.b64decode(images[0]["data"])[:4] == b"\x89PNG"

        # An attribute is set on a part, typed according to the library
        # component (transmitted as an S-expression node).
        result = client.call(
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
        client.call("undo")
        parts = client.call("parts_list")["parts"]
        assert [p["designator"] for p in parts] == ["R1", "R5"], parts
        client.call("undo")
        parts = client.call("parts_list")["parts"]
        assert [p["designator"] for p in parts] == ["R1"], parts
        client.call("undo")
        assert client.call("parts_list")["parts"] == []

        # Wires which look wrong are reported as warnings: crossing a symbol,
        # touching a pin of another net, lying on a wire of another net.
        client.call(
            "parts_add",
            {
                "parts": [
                    {"component": "Resistor", "position": [99.06, 99.06]},
                    {
                        "component": "Resistor",
                        "position": [50.8, 101.6],
                        "rotation": 90,
                    },
                    {"component": "Resistor", "position": [76.2, 76.2]},
                ]
            },
        )

        def connect(pins, points):
            result = client.call(
                "schematic_connect",
                {"connections": [{"pins": pins, "style": "wire", "points": points}]},
            )
            return result.get("warnings", [])

        warnings = connect(["R2.2", "R1.2"], [[50.8, 111.76], [104.14, 111.76]])
        assert warnings == [], warnings
        warnings = connect(
            ["R2.1", "R1.1"],
            [[50.8, 91.44], [99.06, 91.44], [99.06, 104.14], [93.98, 104.14]],
        )
        assert len(warnings) == 1 and "crosses the symbol R1" in warnings[0]
        client.call("undo")
        warnings = connect(
            ["R3.2", "R3.1"],
            [[109.22, 76.2], [109.22, 99.06], [104.14, 99.06], [104.14, 111.76]]
            + [[66.04, 111.76], [66.04, 76.2]],
        )
        assert any("touches the pin R1.2" in w for w in warnings), warnings
        assert any("lies on a wire of net" in w for w in warnings), warnings
        # Connected to the same net, nothing looks wrong anymore.
        assert connect(["R3.2", "R1.2"], []) == []
