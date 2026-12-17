"""Generate code and documentation for the LibrePCB RPC API.

This needs to be run manually every time after the RPC API YAML files have
been modified.

Usage:

    uv run gen.py
    uv run gen.py --check  # Fail if the generated files are outdated.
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
]


def pascal_case(name):
    """Convert a lower_snake_case wire name into a PascalCase identifier."""
    return "".join(part.capitalize() for part in name.split("_"))


def quote_string(s):
    """Escape a string into a double-quoted string literal (C-like syntax,
    as used by C++, Rust and others)."""
    return '"{}"'.format(s.replace("\\", "\\\\").replace('"', '\\"'))


def wrap(text, prefix):
    """Wrap a text into multiple lines, each prefixed (max. 80 columns).

    Every line, except the first (which continues whatever precedes the
    filter in the template), is prefixed by `prefix`, e.g. " * " for a doc
    comment. An int instead indents by that many spaces, e.g. to continue
    a HTML table cell.
    """
    if isinstance(prefix, int):
        prefix = " " * prefix
    text = re.sub(r"\s+", " ", text or "").strip()
    budget = 80 - len(prefix)
    lines = []
    line = ""
    for word in text.split(" "):
        candidate = f"{line} {word}" if line else word
        if len(candidate) > budget and line:
            lines.append(line)
            line = word
        else:
            line = candidate
    lines.append(line)
    return ("\n" + prefix).join(lines)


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
    unstable_types = set()
    for filename in includes:
        content = yaml.safe_load((SPEC_DIR / filename).read_text(encoding="utf-8"))
        unstable = filename.endswith("_unstable.yml")
        enums = content.pop("enums", None) or []
        structs = content.pop("structs", None) or []
        spec["enums"] += enums
        spec["structs"] += structs
        if unstable:
            unstable_types |= {t["name"] for t in enums + structs}
        if "methods" in content:
            name = content["name"]
            if (name or "").startswith("~") != unstable:
                raise RuntimeError(
                    f"{filename}: Unstable classes must be named '~<Name>' and "
                    "specified in '<name>_unstable.yml', stable ones not."
                )
            content["unstable"] = unstable
            content["cpp_name"] = (
                f"{name[1:]}Unstable" if unstable else (name or "Protocol")
            )
            for method in content["methods"]:
                method["permissions"] = parse_permissions(
                    filename,
                    method,
                    spec["permission_scopes"],
                    spec["permission_levels"],
                )
                if not (method.get("since") or content.get("since")):
                    raise RuntimeError(
                        f"{filename}: Method '{method['name']}' has no 'since'."
                    )
            spec["classes"].append(content)
        elif content:
            raise RuntimeError(f"{filename}: Unexpected content {sorted(content)}")
    validate_names(spec)
    validate_stable_classes(spec, unstable_types)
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


def validate_names(spec):
    """Check that class, method and type names are unique.

    Unique C++ class names imply unique wire class names.
    """
    names = [t["name"] for t in spec["enums"] + spec["structs"]]
    names += [f"{c['cpp_name']}Rpc" for c in spec["classes"]]
    for cls in spec["classes"]:
        names += [f"{cls['name']}/{m['name']}" for m in cls["methods"]]
    duplicates = sorted({n for n in names if names.count(n) > 1})
    if duplicates:
        raise RuntimeError(f"Duplicate names: {duplicates}")


def validate_stable_classes(spec, unstable_types):
    """Check that stable classes do not depend on unstable types or `sexpr`."""
    structs = {s["name"]: s for s in spec["structs"]}

    def type_names(fields):
        """Yield all type names referenced by fields, recursively."""
        for field in fields or []:
            types = field.get("type")
            for t in types if isinstance(types, list) else [types]:
                t = (t or "").rstrip("?")
                yield t
                yield from type_names(structs.get(t, {}).get("fields"))

    for cls in spec["classes"]:
        if cls["unstable"]:
            continue
        for method in cls["methods"]:
            result = method.get("result")
            if isinstance(result, str):
                result = [{"type": result}]
            for t in type_names((method.get("params") or []) + (result or [])):
                if t == "sexpr" or t in unstable_types:
                    raise RuntimeError(
                        f"Stable method '{cls['name']}/{method['name']}' must "
                        f"not use the unstable type '{t}'."
                    )


def outputs(spec):
    """Yield all files to generate as (template, file, overwrite, context)."""
    for template, path, overwrite in OUTPUTS:
        if "{name}" not in path:
            yield template, REPO_DIR / path, overwrite, {}
            continue
        for cls in spec["classes"]:
            name = cls["cpp_name"]
            file = REPO_DIR / path.format(name=name.lower())
            yield template, file, overwrite, {"cls": cls, "class_name": name}


def update_cmakelists(files, check):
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
        name = CMAKELISTS_FILE.relative_to(REPO_DIR)
        if check:
            print(f"{name} is outdated, please run gen.py!")
            sys.exit(1)
        else:
            n = max(
                i for i, line in enumerate(lines) if line.strip().startswith("rpc/")
            )
            lines[n + 1 : n + 1] = missing
            CMAKELISTS_FILE.write_text("".join(lines), encoding="utf-8")
            print(f"Updated {name}")


def main():
    check = "--check" in sys.argv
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
    env.filters["wrap"] = wrap

    files = []
    for template, file, overwrite, context in outputs(spec):
        if overwrite or not file.exists():
            name = file.relative_to(REPO_DIR)
            content = env.get_template(template).render(spec=spec, **context)
            if check:
                print(f"Check {name}")
                if not file.exists() or file.read_text(encoding="utf-8") != content:
                    print("Generated file is outdated, please run gen.py!")
                    sys.exit(1)
            else:
                file.write_text(content, encoding="utf-8")
                print(f"Generated {name}")
        files.append(file)
    update_cmakelists(files, check)
    return 0


if __name__ == "__main__":
    sys.exit(main())
