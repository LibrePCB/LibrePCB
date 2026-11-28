"""Smoke test of the MCP server against a running LibrePCB instance.

Spawns the MCP server over stdio (like any MCP client does), using the
official MCP client SDK, and exercises its tools:

    uv --directory dev/librepcb-mcp run python smoke.py
    uv --directory dev/librepcb-mcp run python smoke.py --create /tmp/smoke

By default, only read-only tools are called (workspace info, open
projects, rule checks and an inline export of the open projects). With
--create, a throwaway project is created in the given (not yet existing)
directory, modified (a resistor is placed if the libraries contain one),
checked, exported, undone and closed again without saving.

ATTENTION: Run it only against a LibrePCB instance using a test
workspace (LIBREPCB_WORKSPACE=...), never the production workspace.
"""

import argparse
import asyncio
import base64
import json
import os
import sys
from pathlib import Path

from mcp import Client, StdioServerParameters


class Smoke:
    """Calls tools, reports each step and counts failures."""

    def __init__(self, client):
        self.client = client
        self.failures = 0

    async def call(self, name, arguments=None, expect_error=False):
        """Call a tool and print the outcome. Returns the result content
        (parsed JSON of the first text block, plus any images), or None
        on an (unexpected) failure."""
        result = await self.client.call_tool(name, arguments or {})
        texts = [c.text for c in result.content if c.type == "text"]
        images = [c for c in result.content if c.type == "image"]
        ok = bool(result.is_error) == expect_error
        label = f"{name}({json.dumps(arguments or {})})"
        if not ok:
            self.failures += 1
            print(f"FAIL  {label}\n      {' '.join(texts)}")
            return None
        summary = " ".join(texts).replace("\n", " ")
        if len(summary) > 100:
            summary = summary[:97] + "..."
        print(f"ok    {label} -> {summary}")
        if result.is_error:
            return None
        try:
            data = json.loads(texts[0]) if texts else None
        except json.JSONDecodeError:
            data = texts[0]
        return data, images

    def check(self, condition, description):
        """Verify a condition about a result."""
        if not condition:
            self.failures += 1
            print(f"FAIL  {description}")


async def read_only(smoke):
    """Steps which do not modify anything."""
    await smoke.call("get_workspace_info")
    result = await smoke.call("list_open_projects")
    projects = result[0] if result else []
    for index, project in enumerate(projects, start=1):
        await smoke.call("get_project", {"project": index})
        await smoke.call("list_symbols", {"project": index})
        await smoke.call("run_rule_checks", {"project": index})
        result = await smoke.call("export_graphics", {"project": index})
        if result:
            _, images = result
            smoke.check(images and base64.b64decode(images[0].data)
                        .startswith(b"\x89PNG"), "inline export is a PNG")


async def create(smoke, directory):
    """Steps which create, modify and finally discard a project."""
    path = directory / "MCP Smoke Test" / "MCP Smoke Test.lpp"
    result = await smoke.call("create_project", {"path": str(path)})
    if not result:
        return
    project = str(path)
    has_sheets = bool(result[0].get("sheets"))
    has_boards = bool(result[0].get("boards"))
    try:
        await smoke.call("set_project_metadata",
                         {"project": project, "author": "Smoke Test"})
        if has_sheets:
            result = await smoke.call("find_parts", {"query": "resistor"})
            parts = result[0] if result else []
            if parts:
                await smoke.call("add_symbol", {
                    "project": project, "component": parts[0]["component"],
                    "x_mm": 20, "y_mm": 20})
                await smoke.call("list_symbols", {"project": project})
            else:
                print("skip  add_symbol (no resistor in the libraries)")
            result = await smoke.call("export_graphics", {
                "project": project, "path": str(directory / "schematic.pdf")})
            if result:
                smoke.check(Path(result[0]["paths"][0]).read_bytes()
                            .startswith(b"%PDF"), "exported file is a PDF")
        else:
            print("skip  add_symbol, export_graphics (the created project "
                  "has no schematic sheet)")
        await smoke.call("run_rule_checks", {"project": project})
        if has_boards:
            await smoke.call("run_rule_checks", {
                "project": project, "check": "drc", "quick": True})
            await smoke.call("export_graphics", {
                "project": project, "board": 1, "realistic": True})
        else:
            print("skip  DRC, board export (the created project has no "
                  "board)")
        await smoke.call("undo", {"project": project})
        await smoke.call("redo", {"project": project})
        # Unsaved changes: Closing must be refused without the flag.
        await smoke.call("close_project", {"project": project},
                         expect_error=True)
    finally:
        await smoke.call("close_project", {
            "project": project, "discard_unsaved_changes": True})


async def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument(
        "--create", type=Path, metavar="DIR",
        help="also run a write workflow on a throwaway project in DIR "
             "(must not exist yet)")
    args = parser.parse_args()
    if args.create is not None:
        if args.create.exists():
            parser.error(f"{args.create} already exists")
        args.create = args.create.resolve()

    # The SDK passes only a minimal environment to the server, so
    # forward the key file override explicitly (see README.md).
    env = {key: os.environ[key] for key in ("LIBREPCB_MCP_CONFIG",)
           if key in os.environ}
    server = StdioServerParameters(
        command=sys.executable, args=["-m", "librepcb_mcp.server"], env=env)
    async with Client(server) as client:
        tools = await client.list_tools()
        print(f"ok    {len(tools.tools)} tools: "
              + ", ".join(tool.name for tool in tools.tools))
        smoke = Smoke(client)
        await read_only(smoke)
        if args.create is not None:
            await create(smoke, args.create)
    print("PASSED" if smoke.failures == 0
          else f"FAILED ({smoke.failures} failures)")
    return 1 if smoke.failures else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
