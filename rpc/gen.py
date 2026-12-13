"""Generate code and documentation for the LibrePCB RPC API.

This needs to be run manually every time after the RPC API YAML files have
been modified.

Usage:

    uv run gen.py
"""

import re
import sys
from pathlib import Path

import yaml
from jinja2 import Environment, FileSystemLoader, StrictUndefined

DIR = Path(__file__).resolve().parent
REPO_DIR = DIR.parent
SPEC_DIR = DIR / "api"
SPEC_FILE = SPEC_DIR / "api.yml"
TEMPLATES_DIR = DIR / "templates"
EDITOR_DIR = REPO_DIR / "libs" / "librepcb" / "editor"
CMAKELISTS_FILE = EDITOR_DIR / "CMakeLists.txt"

# The files to generate as (template, output path, overwrite). Paths containing
# "{name}" are generated once per class. Files which are not overwritten are
# hand-written, the template only provides their initial stub.
OUTPUTS = [
    # Documentation
    ("rpc_interface_api.md.j2", "dev/doxygen/pages/rpc_interface_api.md", True),
    # rust-core
    ("rpc_api.rs.j2", "libs/librepcb/rust-core/src/rpc_server/rpc_api.rs", True),
    # librepcb::editor::rpc
    ("rpcerrors.h.j2", "libs/librepcb/editor/rpc/api/rpcerrors.h", True),
    ("rpctypes.h.j2", "libs/librepcb/editor/rpc/api/rpctypes.h", True),
    ("rpccommands.cpp.j2", "libs/librepcb/editor/rpc/api/rpccommands.cpp", True),
    ("rpccommand.cpp.j2", "libs/librepcb/editor/rpc/api/{name}rpc.cpp", False),
    ("rpccommand.h.j2", "libs/librepcb/editor/rpc/api/{name}rpc.h", True),
    # rpc-client
    ("api.py.j2", "dev/rpc-client/src/librepcb_rpc/api.py", True),
    ("errors.py.j2", "dev/rpc-client/src/librepcb_rpc/errors.py", True),
]


def pascal_case(name):
    """Convert a lower_snake_case wire name into a PascalCase identifier."""
    return "".join(part.capitalize() for part in name.split("_"))


def quote_string(s):
    """Escape a string into a double-quoted string literal (C-like syntax,
    as used by C++, Rust and others)."""
    return '"{}"'.format(s.replace("\\", "\\\\").replace('"', '\\"'))


def multiline_comment(text, prefix):
    """Wrap a text into a doc comment (max. 80 columns)."""
    text = re.sub(r"\s+", " ", text).strip()
    lines = []
    line = prefix[:-1]
    for word in text.split(" "):
        if len(line) + 1 + len(word) > 80:
            lines.append(line)
            line = prefix[:-1]
        line += " " + word
    lines.append(line)
    lines[0] = lines[0][len(prefix) :]
    return "\n".join(lines)


def load_spec():
    """Load the specification from `api/api.yml` and its includes."""
    spec = yaml.safe_load(SPEC_FILE.read_text(encoding="utf-8"))
    includes = spec.pop("includes")
    spec["permission_enums"] = [
        {"name": "RpcScope", "values": spec["permission_scopes"]},
        {"name": "RpcLevel", "values": spec["permission_levels"]},
    ]
    spec["enums"] = []
    spec["structs"] = []
    spec["classes"] = []
    for filename in includes:
        content = yaml.safe_load((SPEC_DIR / filename).read_text(encoding="utf-8"))
        spec["enums"] += content.pop("enums", None) or []
        spec["structs"] += content.pop("structs", None) or []
        if "methods" in content:
            for method in content["methods"]:
                method["permissions"] = parse_permissions(
                    filename,
                    method,
                    spec["permission_scopes"],
                    spec["permission_levels"],
                )
            spec["classes"].append(content)
        elif content:
            raise RuntimeError(f"{filename}: Unexpected content {sorted(content)}")
    return spec


def parse_permissions(filename, method, permission_scopes, permission_levels):
    """Return the permissions annotation of a method as a list of strings."""
    scopes = [s["name"] for s in permission_scopes]
    levels = [lvl["name"] for lvl in permission_levels if lvl["name"] != "none"]
    value = method.get("permissions")
    values = value if isinstance(value, list) else [value]
    for v in values:
        if v in ("none", "custom") and len(values) == 1:
            continue
        scope, _, level = str(v).partition(":")
        if (scope not in scopes) or (level not in levels):
            raise RuntimeError(
                f"{filename}: Method '{method['name']}' has "
                f"an invalid or missing permission: {value!r}"
            )
    return values


def outputs(spec):
    """Yield all files to generate as (template, file, overwrite, context)."""
    for template, path, overwrite in OUTPUTS:
        if "{name}" not in path:
            yield template, REPO_DIR / path, overwrite, {}
            continue
        for cls in spec["classes"]:
            name = cls["name"] or "Protocol"
            file = REPO_DIR / path.format(name=name.lower())
            yield template, file, overwrite, {"cls": cls, "class_name": name}


def update_cmakelists(files):
    """Add missing files to the rpc sources of the editor's CMakeLists.txt.

    New entries are not sorted, the code formatter takes care of that.
    """
    lines = CMAKELISTS_FILE.read_text(encoding="utf-8").splitlines(keepends=True)
    existing = {line.strip() for line in lines}
    entries = [
        f.relative_to(EDITOR_DIR).as_posix()
        for f in files
        if f.is_relative_to(EDITOR_DIR)
    ]
    missing = [f"  {entry}\n" for entry in entries if entry not in existing]
    if missing:
        n = max(i for i, line in enumerate(lines) if line.strip().startswith("rpc/"))
        lines[n + 1 : n + 1] = missing
        CMAKELISTS_FILE.write_text("".join(lines), encoding="utf-8")
        print(f"Updated {CMAKELISTS_FILE.relative_to(REPO_DIR)}")


def main():
    spec = load_spec()

    env = Environment(
        loader=FileSystemLoader(TEMPLATES_DIR),
        keep_trailing_newline=True,
        trim_blocks=True,
        lstrip_blocks=True,
        undefined=StrictUndefined,
    )
    env.filters["pascal_case"] = pascal_case
    env.filters["quote_string"] = quote_string
    env.filters["multiline_comment"] = multiline_comment

    files = []
    for template, file, overwrite, context in outputs(spec):
        if overwrite or not file.exists():
            content = env.get_template(template).render(spec=spec, **context)
            file.write_text(content, encoding="utf-8")
            print(f"Generated {file.relative_to(REPO_DIR)}")
        files.append(file)
    update_cmakelists(files)
    return 0


if __name__ == "__main__":
    sys.exit(main())
