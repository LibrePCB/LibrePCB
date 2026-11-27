"""Tools for finding library parts and placing/listing symbols."""

import json

from mcp.server.mcpserver.exceptions import ToolError

from .. import convert


def _symbol(instance, include_details=False):
    """A symbol instance, cleaned for the LLM (no handles, mm/degrees)."""
    x_nm, y_nm = instance.get("position") or (0, 0)
    result = {
        "name": instance.get("name"),
        # The UUID of the component instance in the circuit (for
        # add_gate), not the library component.
        "component": instance.get("component"),
        "x_mm": convert.nm_to_mm(x_nm),
        "y_mm": convert.nm_to_mm(y_nm),
        "rotation_deg": convert.udeg_to_deg(instance.get("rotation") or 0),
        "mirror": instance.get("mirror", False),
    }
    if include_details:
        result["value"] = instance.get("value")
    return result


def _part(row, devices, details):
    """A library part, with everything needed to place it (see add_symbol)."""
    representations = [
        {
            "representation": representation.get("uuid"),
            "norm": representation.get("norm"),
            "name": representation.get("name"),
            "gates": [
                {
                    "gate": gate.get("uuid"),
                    "suffix": gate.get("suffix"),
                    "required": gate.get("required"),
                }
                for gate in representation.get("gates", [])
            ],
        }
        for representation in details.get("representations", [])
    ]
    prefixes = details.get("prefixes") or {}
    return {
        "component": row["uuid"],
        "name": row.get("name"),
        "description": row.get("description"),
        "keywords": row.get("keywords"),
        "schematic_only": details.get("schematic_only"),
        "default_value": details.get("default_value"),
        "prefix": prefixes.get("") or next(iter(prefixes.values()), None),
        "representations": representations,
        "devices": devices,
    }


def _search(session, table, condition, limit):
    """Search a library database table, returning the matched rows."""
    # Note: The database schema is internal and may change between
    # releases (see the RPC API documentation of query_sql). If it ever
    # changes, the queries below have to be adapted.
    columns = {
        "components": (
            "SELECT c.uuid AS uuid, t.name AS name, "
            "t.description AS description, t.keywords AS keywords "
            "FROM components AS c INNER JOIN components_tr AS t "
            "ON t.element_id = c.id AND t.locale = '' "
            f"WHERE {condition} ORDER BY name LIMIT {limit}"),
        "devices": (
            "SELECT d.uuid AS uuid, t.name AS name, "
            "d.component_uuid AS component_uuid "
            "FROM devices AS d INNER JOIN devices_tr AS t "
            "ON t.element_id = d.id AND t.locale = '' "
            f"WHERE {condition} ORDER BY name LIMIT {limit}"),
    }
    rows = session.call("WorkspaceDb/query_sql", query=columns[table])
    return rows.get("rows", [])


def register(mcp, session):

    @mcp.tool()
    def find_parts(query: str = "", limit: int = 10) -> str:
        """Search the installed libraries for parts which can be placed
        in schematics, by component name, description or keywords
        (case-insensitive substring; an empty query lists everything).

        Returns per part: The component UUID (for add_symbol), its
        name, description, the default value and the prefix used for
        instance names, the symbol representations (variants) with
        their gates, and matching devices (pass a device UUID to
        add_symbol to make the part assembled)."""
        if not 1 <= limit <= 50:
            raise ToolError(f"Invalid limit {limit}: Use 1-50.")
        # Make sure the library database is up to date (a no-op when no
        # scan is in progress; on a fresh application start this waits
        # for the initial scan).
        session.call("WorkspaceDb/wait")
        # Escape single quotes, since query_sql takes the SQL as-is.
        escaped = query.replace("'", "''")
        if escaped:
            condition = (
                f"name LIKE '%{escaped}%' OR keywords LIKE "
                f"'%{escaped}%' OR description LIKE '%{escaped}%'")
        else:
            condition = "1"
        components = _search(session, "components", condition, limit)
        devices = _search(session, "devices", condition, limit)
        devices_by_component = {}
        for device in devices:
            devices_by_component.setdefault(
                device.get("component_uuid"), []).append({
                    "device": device.get("uuid"),
                    "name": device.get("name"),
                })
        parts = []
        for row in components:
            # The details come from the library element itself (loaded
            # and cached on the application side, so this is fast).
            try:
                details = session.call("WorkspaceDb/get", type="component",
                                        uuid=row["uuid"])
            except ToolError:
                continue  # The element disappeared since the scan.
            parts.append(_part(row, devices_by_component.get(row["uuid"], []),
                               details))
        return json.dumps(parts, indent=2)

    @mcp.tool()
    def list_symbols(schematic: str | int | None = None,
                     project: str | int | None = None) -> str:
        """List the symbols placed in a schematic sheet, with their
        positions in millimeters, their rotation in degrees and the
        UUID of their component instance (for add_gate).

        The schematic may be given by name, UUID or 1-based index; if
        omitted, the first sheet of the (implicitly resolved) project
        is used."""
        obj, _, _ = session.resolve_schematic(project, schematic)
        result = session.call("SymbolInstance/list", obj)
        symbols = [_symbol(instance)
                   for instance in result.get("symbols", [])]
        return json.dumps(symbols, indent=2)

    @mcp.tool()
    def add_symbol(component: str, x_mm: float, y_mm: float,
                   representation: str | None = None,
                   gate: str | None = None,
                   rotation_deg: float = 0.0, mirror: bool = False,
                   device: str | None = None,
                   schematic: str | int | None = None,
                   project: str | int | None = None) -> str:
        """Place a part from the libraries into a schematic sheet.

        The component is its library UUID, as returned by find_parts.
        By default the first representation (symbol variant) and its
        first gate are used; pass UUIDs from find_parts to select a
        specific one. The position is in millimeters, the rotation in
        degrees (counterclockwise). If a device UUID is given, the part
        becomes an assembled device instead of a schematic-only part.
        The change appears on the project's undo stack."""
        obj, _, _ = session.resolve_schematic(project, schematic)
        if representation is None or gate is None:
            # Look up the representations of the component to fill in
            # the requested defaults.
            details = session.call("WorkspaceDb/get", type="component",
                                   uuid=component)
            representations = details.get("representations", [])
            if representation is None:
                if not representations:
                    raise ToolError(
                        f"The component {component} has no symbol "
                        "representations, so it cannot be placed.")
                selected = representations[0]
            else:
                selected = next(
                    (rep for rep in representations
                     if rep.get("uuid") == representation), None)
                if selected is None:
                    raise ToolError(
                        f"The component {component} has no "
                        f"representation {representation}.")
            representation = selected.get("uuid")
            if gate is None:
                gates = selected.get("gates", [])
                if not gates:
                    raise ToolError(
                        f"The representation {selected.get('uuid')} of "
                        "the component has no gates.")
                gate = gates[0].get("uuid")
        kwargs = {
            "position": [convert.mm_to_nm(x_mm), convert.mm_to_nm(y_mm)],
            "rotation": convert.deg_to_udeg(rotation_deg),
            "mirror": mirror,
            "attributes": [],
        }
        if device is not None:
            kwargs["device"] = device
        result = session.call("SymbolInstance/add", obj, component,
                              representation, gate, **kwargs)
        return json.dumps(_symbol(result, include_details=True), indent=2)

    @mcp.tool()
    def add_gate(component_instance: str, gate: str,
                 x_mm: float, y_mm: float,
                 rotation_deg: float = 0.0, mirror: bool = False,
                 schematic: str | int | None = None,
                 project: str | int | None = None) -> str:
        """Add another gate of an already placed component to a
        schematic sheet (e.g. a second half of an opamp).

        The component_instance is the UUID of the component instance in
        the circuit (as returned by add_symbol or list_symbols), and the
        gate is the gate UUID of that component (see find_parts)."""
        obj, _, _ = session.resolve_schematic(project, schematic)
        result = session.call(
            "SymbolInstance/add_gate", obj, component_instance, gate,
            position=[convert.mm_to_nm(x_mm), convert.mm_to_nm(y_mm)],
            rotation=convert.deg_to_udeg(rotation_deg),
            mirror=mirror)
        return json.dumps(_symbol(result, include_details=True), indent=2)
