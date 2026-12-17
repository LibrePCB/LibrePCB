"""
Smoke test of all tools of the LibrePCB MCP server (librepcb-mcp), going
through a complete workflow like an agent would do.
"""

import os

from conftest import RPC_CLIENT_PRIVKEY

from .mcpclient import McpClient

# Items to add, update and remove with `edit_items()`, per target. `{x}` is
# 1 when adding and 2 when updating, `{vertices}` a polygon varying with `{x}`.
SYMBOL_ITEMS = [
    """(circle {uuid} (layer sym_outlines) (width 0.2) (fill false)
    (grab_area false) (diameter {x}) (position 0 0))""",
    """(polygon {uuid} (layer sym_outlines) (width 0.2) (fill false)
    (grab_area false) {vertices})""",
    """(text {uuid} (layer sym_names) (value "Smoke") (align left bottom)
    (height {x}) (position 0 5.08) (rotation 0.0) (lock false))""",
]
FOOTPRINT_ITEMS = [
    """(polygon {uuid} (layer top_documentation) (width 0.1) (fill false)
    (grab_area false) {vertices})""",
    """(circle {uuid} (layer top_legend) (width 0.0) (fill true)
    (grab_area false) (diameter {x}) (position -2 1.5))""",
    """(zone {uuid} (no_copper true) (no_planes true) (no_exposure false)
    (no_devices false) (top true) (inner false) (bottom false) {vertices})""",
]
COMPONENT_ITEMS = [
    """(signal {uuid} (name "EXTRA{x}") (role passive) (required false)
    (negated false) (clock false) (forced_net ""))""",
]
SCHEMATIC_ITEMS = [
    """(text {uuid} (layer sch_documentation) (height {x}) (align left bottom)
    (position 20.32 20.32) (rotation 0.0) (lock false) (value "Note"))""",
    """(polygon {uuid} (layer sch_documentation) (width 0.2) (fill false)
    (grab_area false) {vertices})""",
]
BOARD_ITEMS = [
    """(polygon {uuid} (layer brd_cutouts) (width 0.0) (fill false)
    (grab_area false) (lock false) {vertices})""",
    """(plane {uuid} (layer bot_cu) (net $net:GND) (priority 0) (min_width 0.2)
    (min_copper_clearance 0.3) (min_board_clearance 0.5) (min_npth_clearance 0.5)
    (connect_style thermal) (thermal_gap 0.3) (thermal_spoke 0.3)
    (keep_islands false) (lock false) {vertices})""",
    """(zone {uuid} (no_copper true) (no_planes true) (no_exposure false)
    (no_devices false) (layer top_cu) (lock false) {vertices})""",
    """(stroke_text {uuid} (layer top_legend) (height 1.5) (stroke_width 0.2)
    (letter_spacing auto) (line_spacing auto) (align left bottom)
    (position {x} 12) (rotation 0.0) (auto_rotate true) (mirror false)
    (lock false) (value "Smoke"))""",
    """(hole {uuid} (diameter {x}) (stop_mask auto) (lock false)
    (vertex (position 16 3) (angle 0.0)))""",
    """(netsegment {uuid} (net $net:GND) (via $new:via (from top_cu) (to bot_cu)
    (position 18 {x}) (drill 0.3) (size auto) (exposure off)))""",
]


def edit_items(client, target, items, **scope):
    """
    Add S-expression items with the 'edit' tool, update them and remove them
    again, checking the result with 'get_content' after each step
    """

    def sexpr(x, uuids):
        points = [(x, x), (8, x), (8, 4), (x, 4), (x, x)]
        vertices = " ".join(
            f"(vertex (position {p[0]} {p[1]}) (angle 0))" for p in points
        )
        return "\n".join(
            t.format(uuid=u, x=x, vertices=vertices) for t, u in zip(items, uuids)
        )

    def get_content(uuids, call=client.call_text):
        args = {k: v for k, v in scope.items() if k != "footprint"}
        return call("get_content", dict(args, what=target, uuids=uuids))

    names = [f"item{i}" for i in range(len(items))]
    result = client.call(
        "edit", dict(scope, target=target, add=sexpr(1, ["$new:" + n for n in names]))
    )
    assert result["counts"]["added"] == len(items), result
    uuids = [result["new_uuids"][n] for n in names]
    added = get_content(uuids)
    assert all(uuid in added for uuid in uuids), added

    client.call("edit", dict(scope, target=target, update=sexpr(2, uuids)))
    updated = get_content(uuids)
    assert all(uuid in updated for uuid in uuids), updated
    assert updated != added

    client.call("edit", dict(scope, target=target, remove=uuids))
    error = get_content(uuids, call=client.call_error)
    assert "No item with UUID" in error, error


def test_all_tools(librepcb, mcp_executable):
    """
    Every tool is called at least once (checked at the end), mainly to make
    sure it works with the RPC API of the application. The details are
    covered by the other tests.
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
        # General.
        assert client.call("status")["connection"] == "connected"
        assert "netsegment" in client.call_text("help", {"topic": "sexpr"})
        prompts = client.request("prompts/list")["prompts"]
        assert [p["name"] for p in prompts] == ["review"], prompts
        result = client.request(
            "prompts/get", {"name": "review", "arguments": {"scope": "board"}}
        )
        assert "Review the board" in result["messages"][0]["content"]["text"]
        result = client.call("rpc_call", {"method": "~ProjectEditor.list"})
        assert result == {"projects": []}, result

        # Workspace libraries.
        assert client.call("library_list_remote", {"query": "Base"})["libraries"]
        client.call("library_install", {"install": ["LibrePCB Base"]})
        result = client.call(
            "library_search", {"type": "component", "query": "resistor"}
        )
        assert [r["name"] for r in result["results"]] == ["Resistor"], result
        result = client.call("library_get", {"type": "device", "element": "R-0805"})
        assert result["component"] == "Resistor", result

        # Create library elements.
        client.call(
            "library_create",
            {"name": "Smoke Library", "dependencies": ["LibrePCB Base"]},
        )
        lib = {"library": "Smoke Library"}
        client.call(
            "symbol_create",
            dict(
                lib,
                name="Smoke Symbol",
                pins=[
                    {"name": "A", "position": [-5.08, 0], "rotation": 0},
                    {"name": "C", "position": [5.08, 0], "rotation": 180},
                ],
                body_from=[-2.54, -2.54],
                body_to=[2.54, 2.54],
            ),
        )
        client.call(
            "package_create",
            dict(
                lib,
                name="Smoke Package",
                pads=[
                    {"name": "1", "position": [-1, 0], "size": [1, 1.3]},
                    {"name": "2", "position": [1, 0], "size": [1, 1.3]},
                ],
                body=[2, 1.25],
                legend=True,
                holes=[{"position": [0, 2], "diameter": 0.5}],
                keepouts=[{"vertices": [[-0.3, -0.5], [0.3, -0.5], [0.3, 0.5]]}],
            ),
        )
        client.call(
            "component_create",
            dict(
                lib,
                name="Smoke Component",
                prefix="D",
                symbol="Smoke Symbol",
                signals={"A": {"role": "passive", "required": True}},
            ),
        )
        result = client.call(
            "device_create",
            dict(
                lib,
                name="Smoke Device",
                component="Smoke Component",
                package="Smoke Package",
                pinout={"1": "A", "2": "C"},
                parts=[{"mpn": "SMOKE-LED", "manufacturer": "Smoke Inc."}],
            ),
        )
        assert result["saved"] is True, result
        device = {"type": "device", "element": "Smoke Device", "parts_limit": 0}
        result = client.call("library_get", device)
        assert result["parts"] == [] and result["parts_total"] == 1, result

        # Edit library elements (opened in editors by the 'type' argument).
        symbol = {"type": "symbol", "element": "Smoke Symbol"}
        edit_items(client, "library_element", SYMBOL_ITEMS, **symbol)
        package = {"type": "package", "element": "Smoke Package"}
        edit_items(
            client, "library_element", FOOTPRINT_ITEMS, footprint="default", **package
        )
        component = {"type": "component", "element": "Smoke Component"}
        edit_items(client, "library_element", COMPONENT_ITEMS, **component)
        device = {"type": "device", "element": "Smoke Device"}
        result = client.call(
            "edit", dict(device, target="library_element", set={"description": "x"})
        )
        assert result["properties_set"] is True, result
        result = client.call("undo", {"element": "Smoke Device"})
        assert result["undone"], result
        result = client.call("run_checks", dict(symbol, check="library"))
        assert "messages" in result, result
        raw = client.call_tool("render", dict(package, target="library_element"))
        assert [b["type"] for b in raw["content"]].count("image") == 1, raw
        for element in [symbol, package, component, device]:
            client.call(
                "library_element_save", {"element": element["element"], "close": True}
            )
        assert client.call("status")["library_editors"] == []

        # Create a project with a schematic.
        path = os.path.join(librepcb.tmpdir, "Smoke")
        result = client.call(
            "project_create", {"name": "Smoke", "path": path, "board_size": [20, 15]}
        )
        assert "schematic_frame" in result, result
        client.call(
            "project_set",
            {"author": "Smoke", "add_sheets": ["Extra"], "add_boards": ["Extra"]},
        )
        client.call(
            "project_set", {"remove_sheets": ["Extra"], "remove_boards": ["Extra"]}
        )
        result = client.call(
            "parts_add",
            {
                "parts": [
                    {
                        "component": "Resistor",
                        "device": "R-0805",
                        "attributes": {"RESISTANCE": "1k"},
                        "position": [101.6, 101.6],
                    },
                    {
                        "component": "Smoke Component",
                        "device": "Smoke Device",
                        "position": [152.4, 101.6],
                    },
                    {"component": "Resistor", "position": [101.6, 50.8]},
                ]
            },
        )
        assert [p["designator"] for p in result["added"]] == ["R1", "D1", "R2"]
        client.call(
            "parts_modify",
            {
                "parts": [
                    {"designator": "R1", "value": "{{RESISTANCE}}", "rotation": 0},
                    {"designator": "R2", "remove": True},
                ]
            },
        )
        client.call(
            "schematic_connect",
            {
                "connections": [
                    {"pins": ["R1.2", "D1.A"], "style": "wire"},
                    {"pins": ["R1.1"], "net": "VCC"},
                    {"pins": ["D1.C"], "net": "GND"},
                ]
            },
        )
        client.call("net_rename", {"net": "VCC", "new_name": "VBAT"})
        result = client.call("netlist_get")
        assert result["nets"] == {
            "GND": ["D1.C"],
            "N1": ["D1.A", "R1.2"],
            "VBAT": ["R1.1"],
        }, result
        # Disconnecting removes the orphaned supply symbol (reconnect it).
        result = client.call("schematic_connect", {"disconnect": ["D1.C"]})
        assert {"supply_symbol_removed": "SUPPLY2"} in result["result"], result
        client.call(
            "schematic_connect", {"connections": [{"pins": ["D1.C"], "net": "GND"}]}
        )
        result = client.call("parts_list", {"designators": ["D1"]})
        assert result["parts"][0]["mpn"] == "SMOKE-LED", result
        edit_items(client, "schematic", SCHEMATIC_ITEMS)
        result = client.call("run_checks", {"check": "erc"})
        assert "messages" in result, result
        result = client.call("parts_info")
        part = next(p for p in result["parts"] if p["mpn"] == "SMOKE-LED")
        assert part["state"] == "ok" and part["unit_price"] == 0.5, result

        # Board.
        client.call("show", {"target": "board", "follow": False})
        result = client.call(
            "board_setup", {"design_rules": {"default_trace_width": 0.3}}
        )
        assert "(default_trace_width 0.3)" in result["design_rules"], result
        client.call(
            "board_place",
            {
                "devices": [
                    {"designator": "R1", "position": [5.08, 7.62]},
                    {"designator": "D1", "position": [15.24, 7.62]},
                ]
            },
        )
        result = client.call("board_status")
        assert result["unplaced_parts"] == [], result
        net = result["airwires_by_net"][0]["net"]
        client.call(
            "board_route",
            {
                "vias": [{"position": [10.16, 7.62], "net": net}],
                "traces": [
                    {"from": "R1.2", "to": [10.16, 7.62], "layer": "top"},
                    {"from": [10.16, 7.62], "to": "D1.1", "layer": "top"},
                ],
            },
        )
        items = client.call("board_items", {"types": ["trace", "via"]})["items"]
        assert len(items) == 3, items
        assert client.call("board_status")["complete"] is True
        # Pads are found in an area and checked for clearances.
        area = {"area": [[13, 6], [17, 9]], "types": ["pad"]}
        pads = [i["id"] for i in client.call("board_items", area)["items"]]
        assert sorted(pads) == ["D1.1", "D1.2"], pads
        trace = {"from": [14.24, 5], "to": [14.24, 10], "layer": "top", "net": "GND"}
        error = client.call_error("board_route", {"traces": [trace]})
        assert "violate clearances" in error and "D1.1" in error, error
        # Rule check messages have a location.
        client.call("board_route", {"traces": [trace], "allow_violations": True})
        messages = client.call("run_checks", {"check": "drc", "quick": True})
        centers = [m["location"]["center"] for m in messages["messages"]]
        assert any(abs(x - 14.24) < 2 and abs(y - 7.62) < 3 for x, y in centers)
        client.call("undo")
        # A trace passing over a via of its net is connected to it.
        via = next(i["id"] for i in items if i["type"] == "via")
        trace = {"from": [10.16, 5.08], "to": [10.16, 10.16], "layer": "bottom"}
        trace["net"] = net
        result = client.call("board_route", {"traces": [trace]})
        assert ["via:" + v for v in result["vias_connected"]] == [via], result
        client.call("undo")
        # Rip-up of the traces at a pad (up to the via).
        result = client.call("board_unroute", {"pads": ["D1"]})
        assert result["removed"]["traces"] == 1, result
        client.call("undo")
        client.call("board_unroute", {"all": True})
        assert client.call("board_items", {"types": ["trace", "via"]})["items"] == []
        client.call("undo")
        assert len(client.call("board_items", {"types": ["trace"]})["items"]) == 2
        edit_items(client, "board", BOARD_ITEMS)
        client.call("run_checks", {"check": "drc", "quick": True})
        raw = client.call_tool("render", {"target": "board", "realistic": True})
        assert [b["type"] for b in raw["content"]].count("image") == 1, raw
        layers = ["top_cu", "brd_outlines", "board_vias"]
        raw = client.call_tool("render", {"target": "board", "layers": layers})
        assert [b["type"] for b in raw["content"]].count("image") == 1, raw

        # Production data and ordering (with all check messages approved).
        result = client.call("output_jobs_run")
        assert result["file_count"] > 0, result
        for check in ["erc", "drc"]:
            messages = client.call("run_checks", {"check": check})["messages"]
            ids = [m["id"] for m in messages]
            result = client.call("run_checks", {"check": check, "approve": ids})
            assert result["messages"] == [], result
        client.call("project_save")
        result = client.call("board_order", {"open_browser": False})
        assert result["url"] == "https://example.com/order/123", result

        # Close and reopen the project.
        client.call("project_close")
        client.call("project_open", {"path": os.path.join(path, "Smoke.lpp")})
        parts = client.call("parts_list")["parts"]
        designators = {p["designator"] for p in parts}
        assert designators == {"FRAME1", "R1", "D1", "SUPPLY1", "SUPPLY2"}, parts

        # All tools have been called.
        tools = {tool["name"] for tool in client.request("tools/list")["tools"]}
        assert client.called_tools == tools, tools ^ client.called_tools
