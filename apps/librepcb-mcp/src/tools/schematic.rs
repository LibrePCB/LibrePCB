//! Schematic tools: add, modify and connect parts.

use std::collections::HashMap;

use crate::rpc::Value as Mp;
use serde_json::{json, Map, Value as J};

use super::schlayout;
use super::{a, b, e, n, obj, project_sel, pt, s, sheet_sel, Out, Tool};
use crate::bail;
use crate::ctx::Ctx;
use crate::model::{self, content, lib_find, lib_get, Circuit};
use crate::sexpr::{self, S};
use crate::util::{
  self, deg, fmt, new_uuid, nm, opt_bool, opt_f64, opt_point, opt_str, req_str,
  udeg, ToolError, R,
};

/// Width of schematic wires.
const WIRE_WIDTH: &str = "0.15875";

/// Register the tools.
pub fn register(tools: &mut Vec<Tool>) {
  let part = json!({"type": "object", "properties": {
    "component": s("Name or UUID of the library component, e.g. 'Resistor'"),
    "device": s("Optional name or UUID of the library device (defines footprint and part; can also be chosen later)"),
    "mpn": s("Optional manufacturer part number to order (needs 'device'): one of the device's parts (required if it has several), or any other MPN (e.g. for generic resistors, together with 'manufacturer')"),
    "manufacturer": s("Manufacturer of a custom 'mpn' which is not a part of the device"),
    "designator": s("Optional designator, e.g. 'R1' (default: next free one)"),
    "value": s("Optional value text (default: from the component, e.g. '{{RESISTANCE}}')"),
    "attributes": {"type": "object", "description": "Attribute values, with SI prefix/unit, e.g. {\"RESISTANCE\": \"100k\"}, {\"CAPACITANCE\": \"4.7u\"}, {\"VOLTAGE\": \"16V\"}", "additionalProperties": {"type": "string"}},
    "position": pt("Position of the (first) symbol, on the 2.54 mm grid (snapped to it)"),
    "rotation": n("Rotation in degrees (multiple of 90), default 0"),
    "mirror": b("Mirror the symbol(s), default false"),
    "variant": s("Symbol variant name (see library_get), default: the first one"),
    "gates": a(s(""), "Suffixes of the gates to place, default: all gates (placed relative to 'position' as defined in the component)"),
  }, "required": ["component", "position"], "additionalProperties": false});
  tools.push(Tool {
    name: "parts_add",
    description: "Add parts (components from the workspace libraries) to a schematic \
      sheet. Choose the device now (or later with parts_modify / board_place) to define \
      footprint and part number. Returns the designators and the pin positions of the \
      placed symbols. Leave space between parts for wires and labels (e.g. 10-20 mm).",
    schema: obj(vec![("project", project_sel()), ("sheet", sheet_sel()), ("parts", a(part, "The parts to add"))], &["parts"]),
    read_only: false,
    handler: parts_add,
  });
  let modify = json!({"type": "object", "properties": {
    "designator": s("Designator of the part, e.g. 'R1'"),
    "new_designator": s("Change the designator"),
    "value": s("Change the value"),
    "attributes": {"type": "object", "description": "Set attributes (others are kept), e.g. {\"RESISTANCE\": \"10k\"}", "additionalProperties": {"type": "string"}},
    "device": {"type": ["string", "null"], "description": "Change the device (name or UUID), null for none. The board footprint is not changed (use board_place)"},
    "mpn": s("Manufacturer part number to order: one of the device's parts, or any other MPN (e.g. for generic resistors, together with 'manufacturer')"),
    "manufacturer": s("Manufacturer of a custom 'mpn' which is not a part of the device"),
    "gate": s("Gate suffix of the symbol to move (multi-gate parts), default: the first symbol"),
    "position": pt("Move the symbol to this position (snapped to the 2.54 mm grid)"),
    "rotation": n("New absolute rotation of the symbol in degrees, relative to the library orientation (0 = as in the library)"),
    "mirror": b("Mirror the symbol"),
    "remove": b("Remove the part from schematics and boards (with its wires and traces)"),
  }, "required": ["designator"], "additionalProperties": false});
  tools.push(Tool {
    name: "parts_modify",
    description: "Modify parts: designator, value, attributes, device/part number, move, \
      rotate or mirror a symbol, or remove parts. Wires attached to moved pins stay \
      attached (net label stubs and supply symbols created by schematic_connect move \
      along); re-check long wires with render. Returns 'warnings' for moved symbols \
      overlapping others or outside the frame (checked after all moves).",
    schema: obj(vec![("project", project_sel()), ("parts", a(modify, "The modifications"))], &["parts"]),
    read_only: false,
    handler: parts_modify,
  });
  let conn = json!({"type": "object", "properties": {
    "pins": a(s(""), "Pins to connect, as '<designator>.<signal>' with the component signal name (e.g. 'U1.VCC', 'R1.2', 'D1.A')"),
    "net": s("Net name, e.g. 'GND' (created if needed). Only for nets whose name matters: a named net needs a net label or supply symbol, so 'wire' connections with a name get a label. Default: the existing net of the pins, else a new net with automatic name"),
    "style": e(&["label", "wire", "supply"], "'label': a short wire with a net label at each pin (pins with the same label are connected, also across sheets); 'wire': wires from pin to pin (pins on the same sheet, best for neighbouring parts); 'supply': a supply symbol (GND or VCC style showing the net name) at each pin, pointing away from the part. Default: 'supply' for supply nets (GND*, VSS*, VCC*, VDD*, VBAT*, VIN*, +3V3, 5V, ...), else 'label'"),
    "points": a(pt(""), "'wire' with 2 pins only: corner points of the wire"),
  }, "required": ["pins"], "additionalProperties": false});
  tools.push(Tool {
    name: "schematic_connect",
    description: "Connect pins to nets in a schematic sheet, several connections in one \
      call (atomic: on errors nothing is changed; it may make a few undo steps). Pins \
      which are connected to different named nets are only connected if 'merge' is set. \
      Also disconnects pins (removes their wires). Supply nets (GND, VCC, +3V3, VBAT, \
      ...) get supply symbols at each pin automatically (style 'supply'; labels are \
      rejected for them), other nets horizontal labels lying on a short wire; use \
      'wire' for neighbouring parts. Already wired pins get the requested supply \
      symbol/label too. Returns the resulting nets, the ERC messages (fast; fix them \
      before continuing) and layout warnings.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("sheet", sheet_sel()),
        ("connections", a(conn, "The connections")),
        ("disconnect", a(s(""), "Pins to disconnect (all wires at the pin are removed, and supply symbols left unconnected)")),
        ("merge", b("Allow merging different named nets, default false")),
      ],
      &[],
    ),
    read_only: false,
    handler: connect,
  });
}

/// Units per attribute type: (base unit, available SI prefixes).
fn units(ty: &str) -> Option<(&'static str, &'static [&'static str])> {
  Some(match ty {
    "resistance" => ("ohm", &["micro", "milli", "", "kilo", "mega"]),
    "capacitance" => ("farad", &["pico", "nano", "micro", "milli", ""]),
    "inductance" => ("henry", &["nano", "micro", "milli", ""]),
    "voltage" => ("volt", &["nano", "micro", "milli", "", "kilo", "mega"]),
    "current" => (
      "ampere",
      &["pico", "nano", "micro", "milli", "", "kilo", "mega"],
    ),
    "power" => (
      "watt",
      &["nano", "micro", "milli", "", "kilo", "mega", "giga"],
    ),
    "frequency" => ("hertz", &["micro", "milli", "", "kilo", "mega", "giga"]),
    _ => return None,
  })
}

/// Parse a value like "4.7u", "100k", "16V", "2R2" into (number, unit).
fn parse_value(ty: &str, text: &str) -> Option<(String, String)> {
  let (base, prefixes) = units(ty)?;
  let t = text.trim().replace(['µ', 'μ'], "u");
  // "2R2" / "4k7" notation.
  let t = match t.find(|c: char| c.is_ascii_alphabetic()) {
    Some(i)
      if i > 0
        && t[i + 1..]
          .chars()
          .next()
          .is_some_and(|c| c.is_ascii_digit()) =>
    {
      format!("{}.{}{}", &t[..i], &t[i + 1..], &t[i..i + 1])
    }
    _ => t,
  };
  let end = t
    .find(|c: char| {
      !(c.is_ascii_digit() || c == '.' || c == '-' || c == '+' || false)
    })
    .unwrap_or(t.len());
  let number: f64 = t[..end].parse().ok()?;
  let suffix = t[end..].trim();
  let prefix = match suffix.chars().next() {
    Some('p') => "pico",
    Some('n') => "nano",
    Some('u') => "micro",
    Some('m') if !suffix.starts_with("meg") => "milli",
    Some('k') | Some('K') => "kilo",
    Some('M') => "mega",
    Some('m') => "mega",
    Some('G') | Some('g') if ty != "frequency" || suffix.len() <= 3 => "giga",
    _ => "",
  };
  if !prefixes.contains(&prefix) {
    return None;
  }
  Some((format!("{number}"), format!("{prefix}{base}")))
}

/// Build the `attributes` argument of the RPC API: The given name->value
/// pairs (typed according to the library component) merged into `base`
/// (the current or default attributes), as `attribute` S-expressions.
fn attributes(mut base: Vec<J>, lib_cmp: Option<&S>, values: &J) -> R<J> {
  let Some(map) = values.as_object() else {
    bail!("'attributes' must be an object.");
  };
  for (name, value) in map {
    let value = value.as_str().unwrap_or("").to_string();
    let ty = lib_cmp
      .and_then(|c| {
        c.all("attribute")
          .find(|a| a.first() == Some(name.as_str()))
      })
      .and_then(|a| a.val("type"))
      .unwrap_or("string");
    let attr = match parse_value(ty, &value) {
      Some((v, unit)) => {
        json!({"name": name, "type": ty, "value": v, "unit": unit})
      }
      None => {
        json!({"name": name, "type": "string", "value": value, "unit": null})
      }
    };
    match base.iter_mut().find(|a| a["name"] == name.as_str()) {
      Some(a) => *a = attr,
      None => base.push(attr),
    }
  }
  Ok(model::attributes_sexpr(&base))
}

/// The part (MPN) to order for a device: one of its library parts, or a
/// custom part if the MPN is not one of them. Returns the part and whether
/// it is a custom one.
fn device_part(dev: &S, args: &J) -> R<(Option<J>, bool)> {
  let mpn = opt_str(args, "mpn")?;
  let manufacturer = opt_str(args, "manufacturer")?;
  let parts: Vec<&S> = dev.all("part").collect();
  let lib_part = |p: &S| json!({"mpn": p.first(), "manufacturer": p.val("manufacturer").unwrap_or("")});
  Ok(match mpn {
    Some(m) => match parts
      .iter()
      .find(|p| p.first().is_some_and(|x| util::eq_ci(x, m)))
    {
      Some(p) => (Some(lib_part(p)), false),
      None => (
        Some(json!({"mpn": m, "manufacturer": manufacturer.unwrap_or("")})),
        true,
      ),
    },
    None if parts.len() == 1 => (Some(lib_part(parts[0])), false),
    None => (None, false),
  })
}

/// Note for a custom part.
fn custom_part_note(des: &str, args: &J) -> String {
  format!(
    "{des}: '{}' is not a part of the library device, added as custom part \
     (make sure it matches the footprint)",
    opt_str(args, "mpn").ok().flatten().unwrap_or("")
  )
}

/// Compact symbol info for results: position and pins.
fn symbol_pins(sym: &J) -> J {
  let pins: Vec<J> = sym["pins"]
    .as_array()
    .into_iter()
    .flatten()
    .map(model::pin_json)
    .collect();
  json!({"position": util::pt(&sym["position"]), "pins": pins})
}

/// The `parts_add` tool.
fn parts_add(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  model::with_rollback(ctx, &prj.obj, || parts_add_impl(ctx, &prj, args))
}

fn parts_add_impl(ctx: &Ctx, prj: &model::Project, args: &J) -> R<Out> {
  let sheet = prj.sheet(args)?;
  let mut results = Vec::new();
  let mut notes = Vec::new();
  let mut added_symbols: Vec<String> = Vec::new();
  for p in util::arr(args, "parts")? {
    let (cmp_uuid, cmp_name) =
      lib_find(ctx, "component", req_str(p, "component")?)?;
    let cmp = lib_get(ctx, "component", &cmp_uuid)?;
    let variant = match opt_str(p, "variant")? {
      Some(v) => cmp.all("variant").find(|x| {
        x.val("name").is_some_and(|n| util::eq_ci(n, v)) || x.uuid() == v
      }),
      None => cmp.all("variant").next(),
    }
    .ok_or_else(|| {
      ToolError(format!(
        "Component '{cmp_name}' has no such symbol variant."
      ))
    })?;
    let mut gates: Vec<&S> = variant.all("gate").collect();
    let wanted: Vec<&str> = util::arr(p, "gates")?
      .iter()
      .filter_map(J::as_str)
      .collect();
    if !wanted.is_empty() {
      gates.retain(|g| {
        wanted
          .iter()
          .any(|w| g.val("suffix").is_some_and(|s| util::eq_ci(s, w)))
      });
      if gates.is_empty() {
        bail!("None of the gates {wanted:?} exist in component '{cmp_name}'.");
      }
    }
    if gates.is_empty() {
      bail!("Component '{cmp_name}' has no gates.");
    }
    let pos = opt_point(p, "position")?.ok_or("Missing 'position'.")?;
    let (pos, note) = util::snap(pos, req_str(p, "component")?);
    notes.extend(note);
    let rot = opt_f64(p, "rotation")?.unwrap_or(0.0);
    let mirror = opt_bool(p, "mirror")?.unwrap_or(false);
    let gate_pos = |g: &S| -> [f64; 2] {
      let o = g.point("position").unwrap_or([0.0, 0.0]);
      let first = gates[0].point("position").unwrap_or([0.0, 0.0]);
      let (dx, dy) = (o[0] - first[0], o[1] - first[1]);
      let (sin, cos) = rot.to_radians().sin_cos();
      let dx = if mirror { -dx } else { dx };
      util::snap(
        [pos[0] + dx * cos - dy * sin, pos[1] + dx * sin + dy * cos],
        "",
      )
      .0
    };
    let mut params = json!({
      "obj": sheet["obj"], "component": cmp_uuid, "representation": variant.uuid(),
      "gate": gates[0].uuid(), "position": [nm(pos[0]), nm(pos[1])],
      "rotation": udeg(rot), "mirror": mirror,
    });
    let mut custom_part = false;
    if let Some(d) = opt_str(p, "device")? {
      let (dev_uuid, _) = lib_find(ctx, "device", d)?;
      let dev = lib_get(ctx, "device", &dev_uuid)?;
      if dev.val("component") != Some(cmp_uuid.as_str()) {
        bail!("Device '{d}' is not a device of component '{cmp_name}' (see library_get of the component).");
      }
      params["device"] = json!(dev_uuid);
      let (part, custom) = device_part(&dev, p)?;
      if let Some(part) = part {
        params["part"] = part;
      }
      custom_part = custom;
    } else if opt_str(p, "mpn")?.is_some() {
      bail!("'mpn' needs a 'device' (the footprint to order the part for).");
    }
    for key in ["designator", "value"] {
      if let Some(v) = opt_str(p, key)? {
        params[if key == "designator" { "name" } else { key }] = json!(v);
      }
    }
    if let Some(attrs) = p.get("attributes").filter(|v| !v.is_null()) {
      params["attributes"] =
        attributes(model::attributes(&cmp), Some(&cmp), attrs)?;
    }
    let first = ctx.rpc("~SymbolInstance/add", params)?;
    added_symbols.push(first["uuid"].as_str().unwrap_or("").to_string());
    let mut symbols = Map::new();
    symbols.insert(
      first["name"].as_str().unwrap_or("").to_string(),
      symbol_pins(&first),
    );
    for g in gates.iter().skip(1) {
      let gp = gate_pos(g);
      let r = ctx.rpc(
        "~SymbolInstance/add_gate",
        json!({
          "obj": sheet["obj"], "component": first["component"], "gate": g.uuid(),
          "position": [nm(gp[0]), nm(gp[1])], "rotation": udeg(rot), "mirror": mirror,
        }),
      )?;
      symbols.insert(
        r["name"].as_str().unwrap_or("").to_string(),
        symbol_pins(&r),
      );
      added_symbols.push(r["uuid"].as_str().unwrap_or("").to_string());
    }
    let designator = first["name"]
      .as_str()
      .unwrap_or("")
      .trim_end_matches(gates[0].val("suffix").unwrap_or(""))
      .to_string();
    if custom_part {
      notes.push(custom_part_note(&designator, p));
    }
    results.push(json!({"designator": designator, "value": first["value"], "symbols": symbols}));
  }
  let mut result = json!({"added": results});
  if !notes.is_empty() {
    result["notes"] = json!(notes);
  }
  let warnings = schlayout::symbol_boxes(ctx, &prj.obj, &sheet["obj"])
    .map(|b| schlayout::warnings(&b, &added_symbols))
    .unwrap_or_default();
  if !warnings.is_empty() {
    result["warnings"] = json!(warnings);
  }
  Ok(Out::Json(result))
}

/// Where to place parts within the A4 schematic frame.
pub const FRAME_NOTE: &str =
  "A4 frame (FRAME1) at [0, 0]: border from [0, 0] to \
  [277, 190], title block from [160, 0] to [277, 15]; place parts within about \
  [10, 20] to [267, 180].";

/// Add an A4 schematic frame at the origin of the first sheet of a project.
pub fn add_frame(ctx: &Ctx, project: &str) -> R<()> {
  parts_add(
    ctx,
    &json!({"project": project, "parts": [{
      "component": "Schematic Frame", "variant": "A4 Landscape", "position": [0, 0],
    }]}),
  )?;
  Ok(())
}

/// The `parts_modify` tool.
fn parts_modify(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  model::with_rollback(ctx, &prj.obj, || parts_modify_impl(ctx, &prj, args))
}

fn parts_modify_impl(ctx: &Ctx, prj: &model::Project, args: &J) -> R<Out> {
  let mut done = Vec::new();
  let mut moved = Vec::new();
  for p in util::arr(args, "parts")? {
    let circuit = Circuit::load(ctx, &prj.obj)?;
    let des = req_str(p, "designator")?;
    let comp = circuit.comp(des)?.clone();
    if opt_bool(p, "remove")?.unwrap_or(false) {
      ctx.rpc(
        "~ComponentInstance/remove",
        json!({"obj": prj.obj, "uuid": comp.uuid}),
      )?;
      done.push(json!(format!("{des} removed")));
      continue;
    }
    let mut set = json!({"obj": prj.obj, "uuid": comp.uuid});
    let mut changed = false;
    if let Some(v) = opt_str(p, "new_designator")? {
      set["name"] = json!(v);
      changed = true;
    }
    if let Some(v) = opt_str(p, "value")? {
      set["value"] = json!(v);
      changed = true;
    }
    if let Some(attrs) = p.get("attributes").filter(|v| !v.is_null()) {
      let lib =
        model::prj_lib_get(ctx, &prj.obj, "component", &comp.lib_component)
          .ok();
      set["attributes"] =
        attributes(comp.attributes.clone(), lib.as_ref(), attrs)?;
      changed = true;
    }
    match p.get("device") {
      Some(J::Null) => {
        set["device"] = J::Null;
        changed = true;
      }
      Some(J::String(d)) => {
        let (dev_uuid, _) = lib_find(ctx, "device", d)?;
        let dev = lib_get(ctx, "device", &dev_uuid)?;
        if dev.val("component") != Some(comp.lib_component.as_str()) {
          bail!("Device '{d}' does not belong to the component of {des}.");
        }
        set["device"] = json!(dev_uuid);
        let (part, custom) = device_part(&dev, p)?;
        if let Some(part) = part {
          set["part"] = part;
        }
        if custom {
          done.push(json!(custom_part_note(des, p)));
        }
        changed = true;
      }
      _ => {
        if opt_str(p, "mpn")?.is_some() {
          let Some(dev_uuid) = &comp.device else {
            bail!(
              "{des} has no device yet, pass 'device' together with 'mpn'."
            );
          };
          let dev = model::prj_lib_get(ctx, &prj.obj, "device", dev_uuid)?;
          set["device"] = json!(dev_uuid);
          let (part, custom) = device_part(&dev, p)?;
          set["part"] = part.unwrap_or(J::Null);
          if custom {
            done.push(json!(custom_part_note(des, p)));
          }
          changed = true;
        }
      }
    }
    if changed {
      ctx.rpc("~ComponentInstance/set", set)?;
      done.push(json!(format!("{des} properties set")));
    }
    if p.get("position").is_some()
      || p.get("rotation").is_some()
      || p.get("mirror").is_some()
    {
      let (result, uuid) = move_symbol(ctx, prj, &comp.uuid, p)?;
      done.push(result);
      moved.push(uuid);
    }
  }
  let mut result = json!({"done": done});
  // Check the layout once all symbols are moved.
  let mut warnings = Vec::new();
  if !moved.is_empty() {
    for sheet in prj.sheets() {
      if let Ok(b) = schlayout::symbol_boxes(ctx, &prj.obj, &sheet["obj"]) {
        warnings.extend(schlayout::warnings(&b, &moved));
      }
    }
  }
  if !warnings.is_empty() {
    result["warnings"] = json!(warnings);
  }
  Ok(Out::Json(result))
}

/// Move/rotate/mirror a symbol (and the label stubs at its pins). Returns
/// the result and the symbol UUID.
fn move_symbol(
  ctx: &Ctx,
  prj: &model::Project,
  comp: &str,
  p: &J,
) -> R<(J, String)> {
  let gate = opt_str(p, "gate")?;
  let des = req_str(p, "designator")?;
  let mut snapped = None;
  for sheet in prj.sheets() {
    let symbols = model::symbols(ctx, &sheet["obj"])?;
    let sym = symbols.iter().find(|s| {
      s["component"] == comp
        && gate
          .is_none_or(|g| s["name"].as_str().is_some_and(|n| n.ends_with(g)))
    });
    let Some(sym) = sym else {
      continue;
    };
    let mut set = json!({"obj": sheet["obj"], "uuid": sym["uuid"]});
    if let Some(pos) = opt_point(p, "position")? {
      let (pos, note) = util::snap(pos, des);
      snapped = note;
      set["position"] = json!([nm(pos[0]), nm(pos[1])]);
    }
    if let Some(r) = opt_f64(p, "rotation")? {
      set["rotation"] = json!(udeg(r));
    }
    if let Some(m) = opt_bool(p, "mirror")? {
      set["mirror"] = json!(m);
    }
    let after = ctx.rpc("~SymbolInstance/set", set)?;
    // Move label stubs along: re-create them at the new pin positions.
    let root =
      content(&ctx.rpc("~SchematicEditor/get", json!({"obj": sheet["obj"]}))?)?;
    let sym_uuid = sym["uuid"].as_str().unwrap_or("");
    let circuit = Circuit::load(ctx, &prj.obj)?;
    let mut add = Vec::new();
    let mut remove = Vec::new();
    for seg in root.all("netsegment") {
      // Label stubs: one label and up to 2 lines, attached to one pin only.
      let lines: Vec<&S> = seg.all("line").collect();
      let pin_ends: Vec<&S> = lines
        .iter()
        .flat_map(|l| [l.child("from"), l.child("to")])
        .flatten()
        .filter(|e| e.child("symbol").is_some())
        .collect();
      if lines.is_empty()
        || lines.len() > 2
        || seg.all("label").count() != 1
        || pin_ends.len() != 1
        || pin_ends[0].val("symbol") != Some(sym_uuid)
      {
        continue;
      }
      let Some(pin_uuid) = pin_ends[0].val("pin") else {
        continue;
      };
      let Some(pin) = after["pins"]
        .as_array()
        .into_iter()
        .flatten()
        .find(|x| x["uuid"] == pin_uuid)
      else {
        continue;
      };
      let net = seg.val("net").unwrap_or("");
      add.push(stub(
        net,
        circuit.net_name(net).unwrap_or(""),
        &after,
        pin,
        0.0,
      ));
      remove.push(S::A(seg.uuid().to_string()));
    }
    // Move supply symbols directly attached to a pin along (one wire).
    let supply_cmps: Vec<(String, bool)> = ["Supply GND", "Supply VCC"]
      .iter()
      .filter_map(|c| {
        lib_find(ctx, "component", c)
          .ok()
          .map(|x| (x.0, *c == "Supply GND"))
      })
      .collect();
    let symbols = model::symbols(ctx, &sheet["obj"])?;
    let mut supplies_moved = 0;
    for seg in root.all("netsegment") {
      let lines: Vec<&S> = seg.all("line").collect();
      if lines.len() != 1 || seg.all("label").count() != 0 {
        continue;
      }
      let ends: Vec<&S> = [lines[0].child("from"), lines[0].child("to")]
        .into_iter()
        .flatten()
        .collect();
      let Some(own) = ends.iter().find(|e| e.val("symbol") == Some(sym_uuid))
      else {
        continue;
      };
      let Some(other) = ends
        .iter()
        .filter_map(|e| e.val("symbol"))
        .find(|s| *s != sym_uuid)
      else {
        continue;
      };
      let Some(gnd) = symbols
        .iter()
        .find(|x| x["uuid"] == other)
        .and_then(|x| {
          circuit.comp_by_uuid(x["component"].as_str().unwrap_or(""))
        })
        .and_then(|c| supply_cmps.iter().find(|s| s.0 == c.lib_component))
        .map(|s| s.1)
      else {
        continue;
      };
      let Some(pin) = after["pins"]
        .as_array()
        .into_iter()
        .flatten()
        .find(|x| Some(x["uuid"].as_str().unwrap_or("")) == own.val("pin"))
      else {
        continue;
      };
      let (origin, rotation) = supply_placement(pin, gnd);
      ctx.rpc(
        "~SymbolInstance/set",
        json!({
          "obj": sheet["obj"], "uuid": other,
          "position": [nm(origin[0]), nm(origin[1])], "rotation": udeg(rotation),
        }),
      )?;
      supplies_moved += 1;
    }
    if !add.is_empty() {
      let add: Vec<S> =
        add.iter().map(|t| sexpr::parse_one(t)).collect::<R<_>>()?;
      ctx.rpc_mp(
        "~SchematicEditor/edit",
        Mp::Map(vec![
          ("obj".into(), util::to_mp(&sheet["obj"])),
          ("add".into(), Mp::Array(add.iter().map(S::to_mp).collect())),
          (
            "remove".into(),
            Mp::Array(remove.iter().map(S::to_mp).collect()),
          ),
        ]),
      )?;
    }
    let mut r = json!({"moved": after["name"], "symbol": symbol_pins(&after), "stubs_moved": add.len()});
    if supplies_moved > 0 {
      r["supply_symbols_moved"] = json!(supplies_moved);
    }
    if let Some(n) = snapped {
      r["snapped"] = json!(n);
    }
    return Ok((r, after["uuid"].as_str().unwrap_or("").to_string()));
  }
  bail!(
    "No symbol of {des} found{}.",
    gate
      .map(|g| format!(" with gate '{g}'"))
      .unwrap_or_default()
  )
}

/// The supply symbol component for a net name, if it is a supply net
/// (e.g. "GND" -> "Supply GND", "VCC", "+3V3" or "VBAT" -> "Supply VCC").
pub fn supply_component(net: &str) -> Option<&'static str> {
  let n = net.to_uppercase();
  let starts = |prefixes: &[&str]| prefixes.iter().any(|p| n.starts_with(p));
  if starts(&["GND", "AGND", "DGND", "PGND", "VSS", "0V"]) {
    Some("Supply GND")
  } else if starts(&["VCC", "VDD", "VBAT", "VBUS", "VIN", "VSYS", "V+", "+"])
    || (n.len() <= 5
      && n.chars().next().is_some_and(|c| c.is_ascii_digit())
      && n.contains('V'))
  {
    Some("Supply VCC")
  } else {
    None
  }
}

/// Add a supply symbol (e.g. GND) next to a pin and return the wire from
/// the pin to it: a 2.54 mm wire in the pin direction, with the supply
/// symbol pointing in the same direction (away from the part).
fn supply(
  ctx: &Ctx,
  sheet: &J,
  component: &str,
  net_name: &str,
  net: &str,
  sym: &J,
  pin: &J,
) -> R<String> {
  let (cmp_uuid, _) = lib_find(ctx, "component", component)?;
  let cmp = lib_get(ctx, "component", &cmp_uuid)?;
  let variant = cmp
    .all("variant")
    .next()
    .ok_or_else(|| ToolError(format!("'{component}' has no variant.")))?;
  let gate = variant
    .all("gate")
    .next()
    .ok_or_else(|| ToolError(format!("'{component}' has no gate.")))?;
  let gnd = component == "Supply GND";
  let (origin, rotation) = supply_placement(pin, gnd);
  let mut params = json!({
    "obj": sheet, "component": cmp_uuid, "representation": variant.uuid(),
    "gate": gate.uuid(), "position": [nm(origin[0]), nm(origin[1])],
    "rotation": udeg(rotation), "mirror": false,
  });
  if !gnd {
    params["value"] = json!(net_name);
  }
  let added = ctx.rpc("~SymbolInstance/add", params)?;
  let supply_pin = added["pins"]
    .as_array()
    .and_then(|p| p.first())
    .ok_or_else(|| ToolError(format!("'{component}' has no pin.")))?;
  Ok(format!(
    "(netsegment {} (net {net}) (line {} (width {WIRE_WIDTH}) (from (symbol {}) (pin {})) \
     (to (symbol {}) (pin {}))))",
    new_uuid(),
    new_uuid(),
    sym["uuid"].as_str().unwrap_or(""),
    pin["uuid"].as_str().unwrap_or(""),
    added["uuid"].as_str().unwrap_or(""),
    supply_pin["uuid"].as_str().unwrap_or("")
  ))
}

/// Position and rotation of a supply symbol at a pin (see `supply()`).
fn supply_placement(pin: &J, gnd: bool) -> ([f64; 2], f64) {
  let d = out_dir(pin);
  let p = util::pt(&pin["position"]);
  // The connection point of the supply symbol.
  let sp = [
    util::round(p[0] + 2.54 * d[0]),
    util::round(p[1] + 2.54 * d[1]),
  ];
  // The supply pin is 2.54 mm from the symbol origin, opposite of the
  // graphics (GND graphics point down, VCC graphics up by default).
  let origin = [
    util::round(sp[0] + 2.54 * d[0]),
    util::round(sp[1] + 2.54 * d[1]),
  ];
  let angle = d[1].atan2(d[0]).to_degrees();
  let default_dir = if gnd { -90.0 } else { 90.0 };
  (origin, (angle - default_dir).rem_euclid(360.0).round())
}

/// The direction from a pin away from its part, as unit vector (the pin
/// rotation points into the symbol).
fn out_dir(pin: &J) -> [f64; 2] {
  let out = (deg(&pin["rotation"]) + 180.0).rem_euclid(360.0);
  let (sin, cos) = out.to_radians().sin_cos();
  [cos.round(), sin.round()]
}

/// A key for the side of a symbol a pin is on (symbol UUID and pin
/// direction).
fn side_key(sym: &J, pin: &J) -> String {
  format!("{}/{:?}", sym["uuid"].as_str().unwrap_or(""), out_dir(pin))
}

/// The approximate width of a net label text (monospace font).
pub fn label_width(name: &str) -> f64 {
  0.85 * name.chars().count() as f64 + 0.5
}

/// The length of a wire carrying a net label: the label width, rounded up
/// to the 2.54 mm grid.
fn label_wire_len(name: &str) -> f64 {
  ((label_width(name) / 2.54).ceil() * 2.54).max(2.54)
}

/// A net label (S-expression text) at the end `at` of a horizontal wire,
/// with the text lying over the wire towards the other end `to`.
fn label_at(at: [f64; 2], to: [f64; 2]) -> String {
  format!(
    "(label {} (position {} {}) (rotation 0.0) (mirror {}))",
    new_uuid(),
    fmt(at[0]),
    fmt(at[1]),
    to[0] < at[0]
  )
}

/// A net label stub at a pin: (netsegment) S-expression text. The label
/// is horizontal and lies over the stub wire (of length `len`, at least the
/// label width): at pins pointing left or right the wire goes straight
/// out, at pins pointing up or down it goes out by 2.54 mm and then
/// sideways (away from the symbol center).
fn stub(net: &str, net_name: &str, sym: &J, pin: &J, len: f64) -> String {
  let p = util::pt(&pin["position"]);
  let d = out_dir(pin);
  let len = len.max(label_wire_len(net_name));
  let pin_end = format!(
    "(symbol {}) (pin {})",
    sym["uuid"].as_str().unwrap_or(""),
    pin["uuid"].as_str().unwrap_or("")
  );
  let mut items = Vec::new();
  let (start, end) = if d[1] == 0.0 {
    (p, [util::round(p[0] + len * d[0]), p[1]])
  } else {
    let corner = [p[0], util::round(p[1] + 2.54 * d[1])];
    let side = if p[0] < util::pt(&sym["position"])[0] {
      -1.0
    } else {
      1.0
    };
    let j = new_uuid();
    items.push(format!(
      "(junction {j} (position {} {}))",
      fmt(corner[0]),
      fmt(corner[1])
    ));
    items.push(format!(
      "(line {} (width {WIRE_WIDTH}) (from {pin_end}) (to (junction {j})))",
      new_uuid()
    ));
    (corner, [util::round(corner[0] + side * len), corner[1]])
  };
  let from = items
    .iter()
    .find_map(|i| i.strip_prefix("(junction ").map(|r| r[..36].to_string()))
    .map(|j| format!("(junction {j})"))
    .unwrap_or(pin_end);
  let j = new_uuid();
  items.push(format!(
    "(junction {j} (position {} {}))",
    fmt(end[0]),
    fmt(end[1])
  ));
  items.push(format!(
    "(line {} (width {WIRE_WIDTH}) (from {from}) (to (junction {j})))",
    new_uuid()
  ));
  items.push(label_at(end, start));
  format!(
    "(netsegment {} (net {net}) {})",
    new_uuid(),
    items.join(" ")
  )
}

/// The net segment of a sheet whose lines are attached to a symbol pin.
fn pin_segment<'a>(root: &'a S, sym: &str, pin: &str) -> Option<&'a S> {
  root.all("netsegment").find(|seg| {
    seg.all("line").any(|l| {
      [l.child("from"), l.child("to")]
        .into_iter()
        .flatten()
        .any(|e| e.val("symbol") == Some(sym) && e.val("pin") == Some(pin))
    })
  })
}

/// The symbol UUIDs at the line ends of a net segment.
fn segment_symbols(seg: &S) -> Vec<&str> {
  seg
    .all("line")
    .flat_map(|l| [l.child("from"), l.child("to")])
    .flatten()
    .filter_map(|e| e.val("symbol"))
    .collect()
}

/// The `schematic_connect` tool.
fn connect(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  model::with_rollback(ctx, &prj.obj, || connect_impl(ctx, &prj, args))
}

fn connect_impl(ctx: &Ctx, prj: &model::Project, args: &J) -> R<Out> {
  let sheet = prj.sheet(args)?;
  let sheet_obj = sheet["obj"].clone();
  let allow_merge = opt_bool(args, "merge")?.unwrap_or(false);
  let mut report = Vec::new();
  let mut notes: Vec<String> = Vec::new();
  let mut add: Vec<String> = Vec::new();
  // Supply symbol components, to detect existing supply symbols at pins.
  let supply_uuids: Vec<String> = ["Supply GND", "Supply VCC"]
    .iter()
    .filter_map(|c| lib_find(ctx, "component", c).ok().map(|x| x.0))
    .collect();

  // Disconnect first (as separate step, so the connections see the result).
  let disconnect = util::arr(args, "disconnect")?;
  if !disconnect.is_empty() {
    let mut remove: Vec<String> = Vec::new();
    // Symbols at the removed wires (supply symbols may become orphaned).
    let mut touched: Vec<String> = Vec::new();
    let circuit = Circuit::load(ctx, &prj.obj)?;
    let symbols = model::symbols(ctx, &sheet_obj)?;
    let root =
      content(&ctx.rpc("~SchematicEditor/get", json!({"obj": sheet_obj}))?)?;
    for r in disconnect {
      let r = r.as_str().unwrap_or("");
      let (sym, pin) = model::find_pin(&symbols, &circuit, r)?;
      let (su, pu) = (
        sym["uuid"].as_str().unwrap_or(""),
        pin["uuid"].as_str().unwrap_or(""),
      );
      let attached = |end: Option<&S>| {
        end.is_some_and(|e| {
          e.val("symbol") == Some(su) && e.val("pin") == Some(pu)
        })
      };
      let mut count = 0;
      for seg in root.all("netsegment") {
        let lines: Vec<&S> = seg
          .all("line")
          .filter(|l| attached(l.child("from")) || attached(l.child("to")))
          .collect();
        if lines.is_empty() {
          continue;
        }
        count += lines.len();
        let others = seg.all("line").count() - lines.len();
        let pin_ends = seg
          .all("line")
          .flat_map(|l| [l.child("from"), l.child("to")])
          .filter(|e| e.is_some_and(|e| e.child("symbol").is_some()))
          .count();
        let removed: Vec<&S> = if others == 0 || pin_ends <= 1 {
          remove.push(seg.uuid().to_string());
          seg.all("line").collect()
        } else {
          remove.extend(lines.iter().map(|l| l.uuid().to_string()));
          lines
        };
        touched.extend(
          removed
            .iter()
            .flat_map(|l| [l.child("from"), l.child("to")])
            .filter_map(|e| e?.val("symbol").map(str::to_string)),
        );
      }
      report.push(json!({"disconnected": r, "wires_removed": count}));
    }
    remove.sort();
    remove.dedup();
    if !remove.is_empty() {
      sheet_edit(ctx, &sheet_obj, &[], &remove)?;
    }
    // Remove supply symbols which are not connected anymore.
    for sym in model::symbols(ctx, &sheet_obj)? {
      let comp = sym["component"].as_str().unwrap_or("");
      let orphan = touched.iter().any(|t| sym["uuid"] == t.as_str())
        && circuit
          .comp_by_uuid(comp)
          .is_some_and(|c| supply_uuids.contains(&c.lib_component))
        && sym["pins"]
          .as_array()
          .into_iter()
          .flatten()
          .all(|p| p["wired"] != json!(true));
      if orphan {
        ctx.rpc(
          "~ComponentInstance/remove",
          json!({"obj": prj.obj, "uuid": comp}),
        )?;
        report.push(json!({"supply_symbol_removed": sym["name"]}));
      }
    }
  }
  // Label stubs on the same side of a symbol get the same length (the
  // longest label), for a tidy look.
  let mut stub_lens: HashMap<String, f64> = HashMap::new();
  {
    let circuit = Circuit::load(ctx, &prj.obj)?;
    let symbols = model::symbols(ctx, &sheet_obj)?;
    for c in util::arr(args, "connections")? {
      let Some(name) = opt_str(c, "net")? else {
        continue;
      };
      let default = supply_component(name).map_or("label", |_| "supply");
      if opt_str(c, "style")?.unwrap_or(default) != "label" {
        continue;
      }
      for r in util::arr(c, "pins")?.iter().filter_map(J::as_str) {
        if let Ok((sym, pin)) = model::find_pin(&symbols, &circuit, r) {
          let len = stub_lens.entry(side_key(sym, pin)).or_default();
          *len = len.max(label_wire_len(name));
        }
      }
    }
  }
  for c in util::arr(args, "connections")? {
    let circuit = Circuit::load(ctx, &prj.obj)?;
    let symbols = model::symbols(ctx, &sheet_obj)?;
    let root =
      content(&ctx.rpc("~SchematicEditor/get", json!({"obj": sheet_obj}))?)?;
    let refs: Vec<&str> =
      util::arr(c, "pins")?.iter().filter_map(J::as_str).collect();
    if refs.is_empty() {
      bail!("A connection needs 'pins'.");
    }
    let pins: Vec<(&J, &J)> = refs
      .iter()
      .map(|r| model::find_pin(&symbols, &circuit, r))
      .collect::<R<_>>()?;
    let wanted = opt_str(c, "net")?;
    let style_arg = opt_str(c, "style")?;
    // Supply nets must use supply symbols (labels would hide that they are
    // supply nets and do not force the net name).
    let check_label_style = |name: &str| -> R<()> {
      if style_arg == Some("label") && supply_component(name).is_some() {
        bail!(
          "'{name}' is a supply net: use style 'supply' (supply symbols), not net labels. \
           Supply symbols at pins pointing left/right are placed up (VCC) or down (GND) \
           to avoid overlaps."
        );
      }
      Ok(())
    };
    if let Some(name) = wanted {
      check_label_style(name)?;
    }
    // Determine the net.
    let mut nets: Vec<&model::Net> = pins
      .iter()
      .filter_map(|(_, p)| p["net"].as_str())
      .filter_map(|n| circuit.nets.iter().find(|x| x.uuid == n))
      .collect();
    nets.sort_by(|a, b| a.uuid.cmp(&b.uuid));
    nets.dedup_by(|a, b| a.uuid == b.uuid);
    let target = match wanted {
      Some(name) => match circuit.net(name) {
        Some(n) => n.uuid.clone(),
        None => {
          // Rename an existing automatic net, or create a new one.
          if let Some(auto) = nets.iter().find(|n| n.auto) {
            ctx.rpc(
              "~Net/set",
              json!({"obj": prj.obj, "uuid": auto.uuid, "name": name}),
            )?;
            auto.uuid.clone()
          } else {
            ctx.rpc("~Net/add", json!({"obj": prj.obj, "name": name}))?["uuid"]
              .as_str()
              .unwrap_or("")
              .to_string()
          }
        }
      },
      None => match nets.iter().find(|n| !n.auto).or(nets.first()) {
        Some(n) => n.uuid.clone(),
        None => ctx.rpc("~Net/add", json!({"obj": prj.obj}))?["uuid"]
          .as_str()
          .unwrap_or("")
          .to_string(),
      },
    };
    let mut merged = Vec::new();
    for n in &nets {
      if n.uuid == target {
        continue;
      }
      let target_named =
        circuit.nets.iter().any(|x| x.uuid == target && !x.auto);
      if !n.auto && target_named && !allow_merge {
        bail!(
          "Pins of '{}' are already connected to net '{}', which differs from the target net. \
           Pass 'merge': true to connect both nets, or disconnect the pin first.",
          refs.join(", "),
          n.name
        );
      }
      ctx.rpc(
        "~Net/merge",
        json!({"obj": prj.obj, "uuid": n.uuid, "into": target}),
      )?;
      merged.push(n.name.clone());
    }
    let net_name = Circuit::load(ctx, &prj.obj)?
      .net_name(&target)
      .unwrap_or("")
      .to_string();
    check_label_style(&net_name)?;
    let style = match style_arg {
      Some(s) => s,
      None if supply_component(&net_name).is_some() => "supply",
      None => "label",
    };
    let mut r = json!({"net": net_name, "pins": refs, "style": style});
    let segment_of = |sym: &J, pin: &J| {
      pin_segment(
        &root,
        sym["uuid"].as_str().unwrap_or(""),
        pin["uuid"].as_str().unwrap_or(""),
      )
    };
    match style {
      "supply" => {
        let component = supply_component(&net_name).unwrap_or("Supply VCC");
        for (i, (sym, pin)) in pins.iter().enumerate() {
          let has_supply = segment_of(sym, pin).is_some_and(|seg| {
            seg.all("line").count() > 0
              && pin["net"] == target.as_str()
              && segment_symbols(seg).iter().any(|s| {
                symbols.iter().any(|x| {
                  x["uuid"] == *s
                    && circuit
                      .comp_by_uuid(x["component"].as_str().unwrap_or(""))
                      .is_some_and(|c| supply_uuids.contains(&c.lib_component))
                })
              })
          });
          if has_supply {
            notes.push(format!("{}: has a supply symbol already.", refs[i]));
            continue;
          }
          add.push(supply(
            ctx, &sheet_obj, component, &net_name, &target, sym, pin,
          )?);
        }
      }
      "label" => {
        for (i, (sym, pin)) in pins.iter().enumerate() {
          if segment_of(sym, pin).is_some_and(|s| s.all("label").count() > 0) {
            notes.push(format!("{}: has a net label already.", refs[i]));
            continue;
          }
          let len = stub_lens.get(&side_key(sym, pin)).copied();
          add.push(stub(&target, &net_name, sym, pin, len.unwrap_or(0.0)));
        }
      }
      "wire" => {
        if pins.len() < 2 {
          bail!("'wire' needs at least 2 pins.");
        }
        let points: Vec<[f64; 2]> = util::arr(c, "points")?
          .iter()
          .map(|p| util::point(p, "points"))
          .collect::<R<_>>()?;
        if !points.is_empty() && pins.len() != 2 {
          bail!("'points' is only supported for wires between 2 pins.");
        }
        let end = |(s, p): &(&J, &J)| {
          format!(
            "(symbol {}) (pin {})",
            s["uuid"].as_str().unwrap_or(""),
            p["uuid"].as_str().unwrap_or("")
          )
        };
        let mut items = Vec::new();
        // Horizontal lines (start, end), to place a net label on.
        let mut horizontal: Vec<([f64; 2], [f64; 2])> = Vec::new();
        for w in pins.windows(2) {
          let (a, b) = (&w[0], &w[1]);
          let pa = util::pt(&a.1["position"]);
          let pb = util::pt(&b.1["position"]);
          let corners: Vec<[f64; 2]> = if !points.is_empty() {
            points.clone()
          } else if pa[0] == pb[0] || pa[1] == pb[1] {
            vec![]
          } else {
            // The corner where the wire leaves and enters the pins in their
            // directions (if possible).
            let fits = |c: [f64; 2]| {
              let (da, db) = (out_dir(a.1), out_dir(b.1));
              let dot = |d: [f64; 2], p: [f64; 2], q: [f64; 2]| {
                d[0] * (q[0] - p[0]) + d[1] * (q[1] - p[1]) > 0.0
              };
              dot(da, pa, c) as u8 + dot(db, pb, c) as u8
            };
            let (c1, c2) = ([pb[0], pa[1]], [pa[0], pb[1]]);
            vec![if fits(c2) > fits(c1) { c2 } else { c1 }]
          };
          let mut prev = end(a);
          let mut prev_pos = pa;
          for c in corners {
            let j = new_uuid();
            items.push(format!(
              "(junction {j} (position {} {}))",
              fmt(c[0]),
              fmt(c[1])
            ));
            items.push(format!("(line {} (width {WIRE_WIDTH}) (from {prev}) (to (junction {j})))", new_uuid()));
            if prev_pos[1] == c[1] && prev_pos[0] != c[0] {
              horizontal.push((prev_pos, c));
            }
            prev = format!("(junction {j})");
            prev_pos = c;
          }
          items.push(format!(
            "(line {} (width {WIRE_WIDTH}) (from {prev}) (to {}))",
            new_uuid(),
            end(b)
          ));
          if prev_pos[1] == pb[1] && prev_pos[0] != pb[0] {
            horizontal.push((prev_pos, pb));
          }
        }
        // A manually named net needs a visible name: add a net label.
        let needs_label = wanted.is_some()
          && supply_component(&net_name).is_none()
          && !super::lint::net_shown(ctx, prj, &target)?;
        let longest = horizontal.iter().max_by(|a, b| {
          (a.1[0] - a.0[0]).abs().total_cmp(&(b.1[0] - b.0[0]).abs())
        });
        let mut stub_label = false;
        if needs_label {
          match longest {
            Some((a, b)) => {
              let (l, r) = if a[0] < b[0] { (*a, *b) } else { (*b, *a) };
              items.push(label_at(l, r));
            }
            None => stub_label = true,
          }
          r["label_added"] = json!(true);
        }
        add.push(format!(
          "(netsegment {} (net {target}) {})",
          new_uuid(),
          items.join(" ")
        ));
        if stub_label {
          // No horizontal wire: a label stub at the first pin (merged into
          // the wire's segment).
          add.push(stub(&target, &net_name, pins[0].0, pins[0].1, 0.0));
        }
      }
      _ => bail!("Invalid style '{style}'."),
    }
    if !merged.is_empty() {
      r["merged_nets"] = json!(merged);
    }
    report.push(r);
    // Apply each connection separately, so the next ones see its result
    // (e.g. a wire and a supply symbol at the same pin).
    if !add.is_empty() {
      sheet_edit(ctx, &sheet_obj, &add, &[])?;
      add.clear();
    }
  }
  let mut result =
    json!({"result": report, "erc": erc_summary(ctx, &prj.obj)?});
  if !notes.is_empty() {
    result["notes"] = json!(notes);
  }
  let warnings = super::lint::sheet_warnings(ctx, prj, &sheet_obj)?;
  if !warnings.is_empty() {
    result["warnings"] = json!(warnings);
  }
  Ok(Out::Json(result))
}

/// Add and remove items of a schematic sheet (one undo step), with the
/// modified net segments simplified.
fn sheet_edit(
  ctx: &Ctx,
  sheet: &J,
  add: &[String],
  remove: &[String],
) -> R<()> {
  let add: Vec<S> =
    add.iter().map(|t| sexpr::parse_one(t)).collect::<R<_>>()?;
  ctx.rpc_mp(
    "~SchematicEditor/edit",
    Mp::Map(vec![
      ("obj".into(), util::to_mp(sheet)),
      ("add".into(), Mp::Array(add.iter().map(S::to_mp).collect())),
      (
        "remove".into(),
        Mp::Array(remove.iter().map(|u| Mp::from(u.as_str())).collect()),
      ),
    ]),
  )?;
  Ok(())
}

/// A short summary of the ERC (it is fast, so it runs after each
/// connection step).
pub fn erc_summary(ctx: &Ctx, prj: &J) -> R<J> {
  let r = ctx.rpc("~RuleCheck/run", json!({"obj": prj}))?;
  let msgs: Vec<String> = r["messages"]
    .as_array()
    .into_iter()
    .flatten()
    .filter(|m| m["approved"] != json!(true))
    .map(|m| {
      format!(
        "{}: {}",
        m["severity"].as_str().unwrap_or(""),
        m["message"].as_str().unwrap_or("")
      )
    })
    .collect();
  if msgs.is_empty() {
    return Ok(json!("no issues"));
  }
  let mut shown: Vec<J> = msgs.iter().take(8).map(|m| json!(m)).collect();
  if msgs.len() > 8 {
    shown.push(json!(format!(
      "... {} more (run_checks 'erc')",
      msgs.len() - 8
    )));
  }
  Ok(J::Array(shown))
}
