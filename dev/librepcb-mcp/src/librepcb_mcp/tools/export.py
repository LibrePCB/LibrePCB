"""Tools for rendering schematics and boards (graphics export)."""

import json
import os
from pathlib import Path

from mcp.server.mcpserver import Image
from mcp.server.mcpserver.exceptions import ToolError

# Image formats which can be returned inline (as MCP image content).
_INLINE_FORMATS = {"png": "png", "jpg": "jpeg", "jpeg": "jpeg"}

# Resolution defaults: Files are meant for humans (print quality),
# inline images for the model (an A4 sheet at 100 DPI is ~1170x830 px).
_FILE_DPI = 300
_INLINE_DPI = 100

# Exports may take a while for large boards or high resolutions.
EXPORT_TIMEOUT = 300.0


def _output_paths(path, count):
    """The file paths to write `count` exported files to: The given path
    for a single file, numbered paths ("name-2.png", ...) for more."""
    if count == 1:
        return [path]
    return [path.with_name(f"{path.stem}-{i}{path.suffix}")
            for i in range(1, count + 1)]


def register(mcp, session):

    @mcp.tool()
    def export_graphics(schematic: str | int | None = None,
                        board: str | int | None = None,
                        project: str | int | None = None,
                        path: str | None = None,
                        format: str = "png",
                        dpi: int | None = None,
                        bottom_side: bool = False,
                        realistic: bool = False,
                        background: str | None = None) -> list[str | Image]:
        """Render a schematic sheet or a board as an image (or PDF/SVG).

        Renders the given board (by name, UUID or 1-based index) if
        `board` is passed, otherwise the given schematic sheet (default:
        the first sheet). bottom_side (view from the bottom, mirrored)
        and realistic (photo-like rendering) apply to boards only.

        Without `path`, the image is returned inline (format 'png' or
        'jpg', default 100 DPI) so you can look at it. With an absolute
        `path`, the file is written there instead (format from its
        extension, e.g. .png, .svg or .pdf; default 300 DPI) and its
        path is returned. The background is a hex color like '#ffffff'
        or '#00000000' (transparent); inline images default to an opaque
        background, files to a transparent one."""
        if board is not None and schematic is not None:
            raise ToolError("Pass either a schematic or a board, not both.")
        if board is not None:
            handle, document, summary = session.resolve_board(project, board)
            kind = "board"
        else:
            if bottom_side or realistic:
                raise ToolError(
                    "bottom_side and realistic are only supported for "
                    "boards: Pass a board.")
            handle, document, summary = session.resolve_schematic(
                project, schematic)
            kind = "schematic"

        if path is not None:
            target = Path(path).expanduser()
            if not target.is_absolute():
                raise ToolError(f"The path must be absolute: {path!r}")
            fmt = target.suffix.lower().lstrip(".")
            if not fmt:
                raise ToolError(
                    "The path needs a file extension (e.g. .png, .svg or "
                    ".pdf) to determine the format.")
        else:
            fmt = format.lower().lstrip(".")
            if fmt not in _INLINE_FORMATS:
                raise ToolError(
                    f"The format {format!r} cannot be returned inline "
                    "(only 'png' and 'jpg'): Pass a path to write the "
                    "file instead.")
            if background is None:
                # Transparent images are hard to look at; use the
                # background of the respective editor.
                background = "#ffffff" if kind == "schematic" else "#000000"

        kwargs = {
            "format": fmt,
            "dpi": dpi or (_FILE_DPI if path is not None else _INLINE_DPI),
        }
        if kind == "board":
            kwargs["flip"] = bottom_side
            kwargs["realistic"] = realistic
        if background is not None:
            kwargs["background"] = background
        # Note: The RPC "path" argument is not used — the current RPC
        # implementation ignores it and always returns the file contents.
        # Writing the files here works regardless of that.
        result = session.call("GraphicsExport/run", handle,
                              timeout=EXPORT_TIMEOUT, **kwargs)
        files = result.get("files") or []
        if not files:
            raise ToolError("The export did not return any file.")
        info = {
            kind: document.get("name"),
            "project": summary["name"],
            "format": fmt,
            "dpi": kwargs["dpi"],
        }
        if result.get("errors"):
            # The rendering was (partially) incomplete.
            info["errors"] = result["errors"]

        if path is None:
            return [json.dumps(info, indent=2)] + [
                Image(data=data, format=_INLINE_FORMATS[fmt])
                for data in files
            ]
        try:
            target.parent.mkdir(parents=True, exist_ok=True)
            paths = _output_paths(target, len(files))
            for output, data in zip(paths, files):
                output.write_bytes(data)
        except OSError as e:
            raise ToolError(f"Could not write the exported file: {e}") from e
        info["paths"] = [os.fspath(output) for output in paths]
        return [json.dumps(info, indent=2)]
