//! Schematic tools: add, modify and connect parts.

use librepcb_rpc::Value as Mp;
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
    "attributes": {"type": "object", "description": "Set attributes (replaces all), e.g. {\"RESISTANCE\": \"10k\"}", "additionalProperties": {"type": "string"}},
    "device": {"type": ["string", "null"], "description": "Change the device (name or UUID), null for none. The board footprint is not changed (use board_place)"},
    "mpn": s("Manufacturer part number to order: one of the device's parts, or any other MPN (e.g. for generic resistors, together with 'manufacturer')"),
    "manufacturer": s("Manufacturer of a custom 'mpn' which is not a part of the device"),
    "gate": s("Gate suffix of the symbol to move (multi-gate parts), default: the first symbol"),
    "position": pt("Move the symbol to this position (snapped to the 2.54 mm grid)"),
    "rotation": n("Rotate the symbol (degrees)"),
    "mirror": b("Mirror the symbol"),
    "remove": b("Remove the part from schematics and boards (with its wires and traces)"),
  }, "required": ["designator"], "additionalProperties": false});
  tools.push(Tool {
    name: "parts_modify",
    description: "Modify parts: designator, value, attributes, device/part number, move, \
      rotate or mirror a symbol, or remove parts. Wires attached to moved pins stay \
      attached (net label stubs created by schematic_connect move along); re-check long \
      wires with render.",
    schema: obj(vec![("project", project_sel()), ("parts", a(modify, "The modifications"))], &["parts"]),
    read_only: false,
    handler: parts_modify,
  });
  let conn = json!({"type": "object", "properties": {
    "pins": a(s(""), "Pins to connect, as '<designator>.<signal>' with the component signal name (e.g. 'U1.VCC', 'R1.2', 'D1.A')"),
    "net": s("Net name, e.g. 'GND' (created if needed). Default: the existing net of the pins, else a new net with automatic name"),
    "style": e(&["label", "wire", "supply"], "'label': a short wire with a net label at each pin (pins with the same label are connected, also across sheets); 'wire': wires from pin to pin (pins on the same sheet, best for neighbouring parts); 'supply': a supply symbol (GND or VCC style showing the net name) at each pin, pointing away from the part. Default: 'supply' for supply nets (GND*, VSS*, VCC*, VDD*, VBAT*, VIN*, +3V3, 5V, ...), else 'label'"),
    "points": a(pt(""), "'wire' with 2 pins only: corner points of the wire"),
  }, "required": ["pins"], "additionalProperties": false});
  tools.push(Tool {
    name: "schematic_connect",
    description: "Connect pins to nets in a schematic sheet, several connections in one \
      call (one undo step). Pins which are connected to different named nets are only \
      connected if 'merge' is set. Also disconnects pins (removes their wires). Supply \
      nets (GND, VCC, +3V3, VBAT, ...) get supply symbols at each pin automatically \
      (style 'supply'), other nets labels; use 'wire' for neighbouring parts. Returns \
      the resulting nets and the ERC messages (fast; fix them before continuing).",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("sheet", sheet_sel()),
        ("connections", a(conn, "The connections")),
        ("disconnect", a(s(""), "Pins to disconnect (all wires at the pin are removed)")),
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

/// Build the attributes of a component instance from name->value pairs,
/// typed according to the library component.
fn attributes(lib_cmp: Option<&S>, values: &J) -> R<Vec<J>> {
  let Some(map) = values.as_object() else {
    bail!("'attributes' must be an object.");
  };
  Ok(
    map
      .iter()
      .map(|(name, value)| {
        let value = value.as_str().unwrap_or("").to_string();
        let ty = lib_cmp
          .and_then(|c| c.all("attribute").find(|a| a.first() == Some(name.as_str())))
          .and_then(|a| a.val("type"))
          .unwrap_or("string");
        match parse_value(ty, &value) {
          Some((v, unit)) => json!({"name": name, "type": ty, "value": v, "unit": unit}),
          None => json!({"name": name, "type": "string", "value": value, "unit": null}),
        }
      })
      .collect(),
  )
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
      params["attributes"] = json!(attributes(Some(&cmp), attrs)?);
    }
    let first = ctx.rpc("SymbolInstance/add", params)?;
    added_symbols.push(first["uuid"].as_str().unwrap_or("").to_string());
    let mut symbols = Map::new();
    symbols.insert(
      first["name"].as_str().unwrap_or("").to_string(),
      symbol_pins(&first),
    );
    for g in gates.iter().skip(1) {
      let gp = gate_pos(g);
      let r = ctx.rpc(
        "SymbolInstance/add_gate",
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
  let mut done = Vec::new();
  for p in util::arr(args, "parts")? {
    let circuit = Circuit::load(ctx, &prj.obj)?;
    let des = req_str(p, "designator")?;
    let comp = circuit.comp(des)?.clone();
    if opt_bool(p, "remove")?.unwrap_or(false) {
      ctx.rpc(
        "ComponentInstance/remove",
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
      set["attributes"] = json!(attributes(lib.as_ref(), attrs)?);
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
      ctx.rpc("ComponentInstance/set", set)?;
      done.push(json!(format!("{des} properties set")));
    }
    if p.get("position").is_some()
      || p.get("rotation").is_some()
      || p.get("mirror").is_some()
    {
      done.push(move_symbol(ctx, &prj, &comp.uuid, p)?);
    }
  }
  Ok(Out::Json(json!({"done": done})))
}

/// Move/rotate/mirror a symbol (and the label stubs at its pins).
fn move_symbol(ctx: &Ctx, prj: &model::Project, comp: &str, p: &J) -> R<J> {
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
    let after = ctx.rpc("SymbolInstance/set", set)?;
    // Move label stubs along: re-create them at the new pin positions.
    let root =
      content(&ctx.rpc("SchematicEditor/get", json!({"obj": sheet["obj"]}))?)?;
    let sym_uuid = sym["uuid"].as_str().unwrap_or("");
    let mut add = Vec::new();
    let mut remove = Vec::new();
    for seg in root.all("netsegment") {
      let lines: Vec<&S> = seg.all("line").collect();
      let labels: Vec<&S> = seg.all("label").collect();
      if lines.len() != 1
        || labels.len() != 1
        || seg.all("junction").count() != 1
      {
        continue;
      }
      let from = lines[0].child("from");
      let Some(pin_uuid) = from
        .filter(|f| f.val("symbol") == Some(sym_uuid))
        .and_then(|f| f.val("pin"))
      else {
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
      add.push(stub(net, sym_uuid, pin));
      remove.push(S::A(seg.uuid().to_string()));
    }
    if !add.is_empty() {
      let add: Vec<S> =
        add.iter().map(|t| sexpr::parse_one(t)).collect::<R<_>>()?;
      ctx.rpc_mp(
        "SchematicEditor/edit",
        Mp::Map(vec![
          ("obj".into(), util::to_mp(&sheet["obj"])),
          ("add".into(), Mp::Array(add.iter().map(S::to_mp).collect())),
          (
            "remove".into(),
            Mp::Array(remove.iter().map(S::to_mp).collect()),
          ),
          ("simplify".into(), Mp::Boolean(true)),
        ]),
      )?;
    }
    return Ok({
      let mut r = json!({"moved": after["name"], "symbol": symbol_pins(&after), "stubs_moved": add.len()});
      if let Some(n) = snapped {
        r["snapped"] = json!(n);
      }
      let uuid = after["uuid"].as_str().unwrap_or("").to_string();
      let warnings = schlayout::symbol_boxes(ctx, &prj.obj, &sheet["obj"])
        .map(|b| schlayout::warnings(&b, &[uuid]))
        .unwrap_or_default();
      if !warnings.is_empty() {
        r["warnings"] = json!(warnings);
      }
      r
    });
  }
  bail!(
    "No symbol of {des} found{}.",
    gate
      .map(|g| format!(" with gate '{g}'"))
      .unwrap_or_default()
  )
}

/// A net label stub at a pin: (netsegment) S-expression text.
/// The supply symbol component for a net name, if it is a supply net
/// (e.g. "GND" -> "Supply GND", "VCC", "+3V3" or "VBAT" -> "Supply VCC").
fn supply_component(net: &str) -> Option<&'static str> {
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

/// Add a supply symbol (e.g. GND) 2.54 mm outside of a pin, pointing away
/// from the part, and return the wire from the pin to it.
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
  // Direction from the pin away from the part (the pin rotation points
  // into the symbol).
  let out = (deg(&pin["rotation"]) + 180.0).rem_euclid(360.0).round();
  let (sin, cos) = out.to_radians().sin_cos();
  let d = [cos.round(), sin.round()];
  let p = util::pt(&pin["position"]);
  // The supply pin is 2.54 mm from the symbol origin, opposite of the
  // graphics (GND graphics point down, VCC graphics up by default).
  let origin = [
    util::round(p[0] + 5.08 * d[0]),
    util::round(p[1] + 5.08 * d[1]),
  ];
  let default_dir = if component == "Supply GND" {
    270.0
  } else {
    90.0
  };
  let rotation = (out - default_dir).rem_euclid(360.0);
  let mut params = json!({
    "obj": sheet, "component": cmp_uuid, "representation": variant.uuid(),
    "gate": gate.uuid(), "position": [nm(origin[0]), nm(origin[1])],
    "rotation": udeg(rotation), "mirror": false,
  });
  if component != "Supply GND" {
    params["value"] = json!(net_name);
  }
  let added = ctx.rpc("SymbolInstance/add", params)?;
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

fn stub(net: &str, sym_uuid: &str, pin: &J) -> String {
  let p = util::pt(&pin["position"]);
  // The pin rotation points from the connection point into the symbol,
  // the stub goes outwards.
  let out = (deg(&pin["rotation"]) + 180.0).rem_euclid(360.0);
  let (sin, cos) = out.to_radians().sin_cos();
  let len = 2.54;
  let end = [
    util::round(p[0] + len * cos.round()),
    util::round(p[1] + len * sin.round()),
  ];
  let (rot, mirror) = match out.round() as i64 {
    90 => (90.0, false),
    180 => (0.0, true),
    270 => (90.0, true),
    _ => (0.0, false),
  };
  let j = new_uuid();
  format!(
    "(netsegment {} (net {net}) (junction {j} (position {} {})) (line {} (width {WIRE_WIDTH}) \
     (from (symbol {sym_uuid}) (pin {})) (to (junction {j}))) (label {} (position {} {}) \
     (rotation {}) (mirror {mirror})))",
    new_uuid(),
    fmt(end[0]),
    fmt(end[1]),
    new_uuid(),
    pin["uuid"].as_str().unwrap_or(""),
    new_uuid(),
    fmt(end[0]),
    fmt(end[1]),
    fmt(rot)
  )
}

/// The `schematic_connect` tool.
fn connect(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  let sheet = prj.sheet(args)?;
  let sheet_obj = sheet["obj"].clone();
  let allow_merge = opt_bool(args, "merge")?.unwrap_or(false);
  let mut report = Vec::new();
  let mut add: Vec<String> = Vec::new();
  let mut remove: Vec<String> = Vec::new();

  // Disconnect first.
  let disconnect = util::arr(args, "disconnect")?;
  if !disconnect.is_empty() {
    let circuit = Circuit::load(ctx, &prj.obj)?;
    let symbols = model::symbols(ctx, &sheet_obj)?;
    let root =
      content(&ctx.rpc("SchematicEditor/get", json!({"obj": sheet_obj}))?)?;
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
        if others == 0 || pin_ends <= 1 {
          remove.push(seg.uuid().to_string());
        } else {
          remove.extend(lines.iter().map(|l| l.uuid().to_string()));
        }
      }
      report.push(json!({"disconnected": r, "wires_removed": count}));
    }
  }

  for c in util::arr(args, "connections")? {
    let circuit = Circuit::load(ctx, &prj.obj)?;
    let symbols = model::symbols(ctx, &sheet_obj)?;
    let refs: Vec<&str> =
      util::arr(c, "pins")?.iter().filter_map(J::as_str).collect();
    if refs.is_empty() {
      bail!("A connection needs 'pins'.");
    }
    let pins: Vec<(&J, &J)> = refs
      .iter()
      .map(|r| model::find_pin(&symbols, &circuit, r))
      .collect::<R<_>>()?;
    // Determine the net.
    let mut nets: Vec<&model::Net> = pins
      .iter()
      .filter_map(|(_, p)| p["net"].as_str())
      .filter_map(|n| circuit.nets.iter().find(|x| x.uuid == n))
      .collect();
    nets.sort_by(|a, b| a.uuid.cmp(&b.uuid));
    nets.dedup_by(|a, b| a.uuid == b.uuid);
    let wanted = opt_str(c, "net")?;
    let target = match wanted {
      Some(name) => match circuit.net(name) {
        Some(n) => n.uuid.clone(),
        None => {
          // Rename an existing automatic net, or create a new one.
          if let Some(auto) = nets.iter().find(|n| n.auto) {
            ctx.rpc(
              "Net/set",
              json!({"obj": prj.obj, "uuid": auto.uuid, "name": name}),
            )?;
            auto.uuid.clone()
          } else {
            ctx.rpc("Net/add", json!({"obj": prj.obj, "name": name}))?["uuid"]
              .as_str()
              .unwrap_or("")
              .to_string()
          }
        }
      },
      None => match nets.iter().find(|n| !n.auto).or(nets.first()) {
        Some(n) => n.uuid.clone(),
        None => ctx.rpc("Net/add", json!({"obj": prj.obj}))?["uuid"]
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
        "Net/merge",
        json!({"obj": prj.obj, "uuid": n.uuid, "into": target}),
      )?;
      merged.push(n.name.clone());
    }
    let net_name = Circuit::load(ctx, &prj.obj)?
      .net_name(&target)
      .unwrap_or("")
      .to_string();
    let style = match opt_str(c, "style")? {
      Some(s) => s,
      None if supply_component(&net_name).is_some() => "supply",
      None => "label",
    };
    match style {
      "supply" => {
        let component = supply_component(&net_name).unwrap_or("Supply VCC");
        for (sym, pin) in &pins {
          if pin["wired"] == json!(true) && pin["net"] == target.as_str() {
            continue; // already connected
          }
          add.push(supply(
            ctx, &sheet_obj, component, &net_name, &target, sym, pin,
          )?);
        }
      }
      "label" => {
        for (sym, pin) in &pins {
          if pin["wired"] == json!(true) && pin["net"] == target.as_str() {
            continue; // already connected
          }
          add.push(stub(&target, sym["uuid"].as_str().unwrap_or(""), pin));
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
        for w in pins.windows(2) {
          let (a, b) = (&w[0], &w[1]);
          let pa = util::pt(&a.1["position"]);
          let pb = util::pt(&b.1["position"]);
          let corners: Vec<[f64; 2]> = if !points.is_empty() {
            points.clone()
          } else if pa[0] == pb[0] || pa[1] == pb[1] {
            vec![]
          } else {
            vec![[pb[0], pa[1]]]
          };
          let mut prev = end(a);
          for c in corners {
            let j = new_uuid();
            items.push(format!(
              "(junction {j} (position {} {}))",
              fmt(c[0]),
              fmt(c[1])
            ));
            items.push(format!("(line {} (width {WIRE_WIDTH}) (from {prev}) (to (junction {j})))", new_uuid()));
            prev = format!("(junction {j})");
          }
          items.push(format!(
            "(line {} (width {WIRE_WIDTH}) (from {prev}) (to {}))",
            new_uuid(),
            end(b)
          ));
        }
        add.push(format!(
          "(netsegment {} (net {target}) {})",
          new_uuid(),
          items.join(" ")
        ));
      }
      _ => bail!("Invalid style '{style}'."),
    }
    let mut r = json!({"net": net_name, "pins": refs, "style": style});
    if !merged.is_empty() {
      r["merged_nets"] = json!(merged);
    }
    report.push(r);
  }
  if !add.is_empty() || !remove.is_empty() {
    let add: Vec<S> =
      add.iter().map(|t| sexpr::parse_one(t)).collect::<R<_>>()?;
    remove.sort();
    remove.dedup();
    ctx.rpc_mp(
      "SchematicEditor/edit",
      Mp::Map(vec![
        ("obj".into(), util::to_mp(&sheet_obj)),
        ("add".into(), Mp::Array(add.iter().map(S::to_mp).collect())),
        (
          "remove".into(),
          Mp::Array(remove.iter().map(|u| Mp::from(u.as_str())).collect()),
        ),
        ("simplify".into(), Mp::Boolean(true)),
      ]),
    )?;
  }
  Ok(Out::Json(
    json!({"result": report, "erc": erc_summary(ctx, &prj.obj)?}),
  ))
}

/// A short summary of the ERC (it is fast, so it runs after each
/// connection step).
pub fn erc_summary(ctx: &Ctx, prj: &J) -> R<J> {
  let r = ctx.rpc("RuleCheck/run", json!({"obj": prj}))?;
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
