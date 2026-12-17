//! Creating library elements (composite tools) and setting their
//! properties.

use std::collections::HashMap;

use crate::rpc::Value as Mp;
use serde_json::{json, Map, Value as J};

use super::general::check_summary;
use super::library::{bbox, target_library};
use super::{a, b, e, element_sel, n, obj, pt, s, Out, Tool};
use crate::bail;
use crate::ctx::Ctx;
use crate::model::{self, content, lib_find, lib_get};
use crate::sexpr::{self, S};
use crate::util::{
  self, closed_path, fmt, new_uuid, opt_bool, opt_f64, opt_point, opt_str, q,
  rect_path, req_str, vertices_sexpr, ToolError, R,
};

/// Common properties of the create tools.
fn common_props(what: &str) -> Vec<(&'static str, J)> {
  vec![
    ("library", s("Name or path of the local library; default: 'Agent Library' (created if needed). Use another one only if the user asks for it")),
    ("name", s(&format!("{what} name"))),
    ("description", s("Optional description")),
    ("keywords", s("Optional comma-separated keywords")),
    ("categories", a(s(""), "Optional category names or UUIDs (see library_search)")),
    ("keep_open", b("Keep the editor tab open in LibrePCB for further editing (with 'edit'), default false")),
  ]
}

/// Register the tools.
pub fn register(tools: &mut Vec<Tool>) {
  let mut props = common_props("Symbol");
  props.extend([
    (
      "pins",
      a(
        json!({"type": "object", "properties": {
          "name": s("Pin name, e.g. 'VCC' (unique within the symbol)"),
          "position": pt("Outer end of the pin where wires connect, on the 2.54 mm grid (snapped to it)"),
          "rotation": n("Direction from the outer end towards the body in degrees: 0 = to the right (pin on the left side), 180 = to the left (pin on the right side), 90 = up (pin at the bottom), 270 = down (pin at the top)"),
          "length": n("Pin length in mm, default 2.54"),
        }, "required": ["name", "position", "rotation"], "additionalProperties": false}),
        "The pins",
      ),
    ),
    ("body_from", pt("One corner of the body rectangle")),
    ("body_to", pt("Opposite corner of the body rectangle")),
  ]);
  tools.push(Tool {
    name: "symbol_create",
    description: "Create a schematic symbol in a local library: pins and a rectangular \
      body, with name ({{NAME}}) and value ({{VALUE}}) texts on the top-left and \
      bottom-left body corners. Use a 2.54 mm grid (pins and body corners), origin \
      near the body center, ICs with pins on the left and right side only (inputs \
      left, outputs right, grouped by function; see help('library-conventions')). \
      The symbol is saved (needed before using it in a component). Returns the \
      library check result.",
    schema: obj(props, &["name", "pins", "body_from", "body_to"]),
    read_only: false,
    handler: symbol_create,
  });

  let mut props = common_props("Package");
  props.extend([
    (
      "pads",
      a(
        json!({"type": "object", "properties": {
          "name": s("Pad name, e.g. '1' (unique)"),
          "position": pt("Pad center relative to the package origin"),
          "size": pt("Pad size [width, height]"),
          "rotation": n("Rotation in degrees, default 0"),
          "shape": e(&["rect", "roundrect", "round", "octagon", "custom"], "Default: roundrect for SMT, round for THT. 'round' with different width/height is an oblong pad"),
          "drill": n("Drill diameter in mm: makes it a plated THT pad"),
          "slot_length": n("Total length of a slotted drill along the pad's x axis ('drill' is its width)"),
          "side": e(&["top", "bottom"], "Side of an SMT pad, default top"),
          "paste": b("Solder paste on an SMT pad, default true (false e.g. for big thermal pads with custom paste)"),
          "vertices": super::path("Outline of a 'custom' pad relative to the pad center"),
        }, "required": ["name", "position", "size"], "additionalProperties": false}),
        "The pads (copper)",
      ),
    ),
    ("body", pt("Size [width, height] of the package body, centered at the origin; default: around the pads")),
    ("courtyard_margin", n("Courtyard distance to body and pads, default 0.2 (SMT) or 0.4 (THT)")),
    ("legend", b("Draw the body outline and a pin 1 marker on the top silkscreen, default false")),
    ("assembly_type", e(&["smt", "tht", "mixed", "none", "other"], "Default: derived from the pads; 'none' for footprints without part to mount (e.g. test pads, logos)")),
    (
      "holes",
      a(
        json!({"type": "object", "properties": {
          "position": pt("Center"), "diameter": n("Diameter in mm"),
        }, "required": ["position", "diameter"], "additionalProperties": false}),
        "Non-plated holes, e.g. for mounting pegs",
      ),
    ),
    (
      "keepouts",
      a(
        json!({"type": "object", "properties": {
          "vertices": super::path("Area (closed automatically)"),
          "layers": e(&["top", "bottom", "inner", "all"], "Copper layers, default top"),
          "rules": a(e(&["no_copper", "no_planes", "no_exposure", "no_devices"], ""), "Default ['no_copper', 'no_planes']"),
        }, "required": ["vertices"], "additionalProperties": false}),
        "Keep-out zones, e.g. below an antenna",
      ),
    ),
  ]);
  tools.push(Tool {
    name: "package_create",
    description: "Create a package with one footprint ('default') in a local library: \
      pads, package outline and courtyard (from the body size), name/value texts, and \
      optionally holes, keep-outs and a silkscreen outline with pin 1 marker. The origin \
      should be the center of the body; take dimensions from the datasheet's recommended \
      land pattern. The package is saved (needed before using it in a device). Returns \
      the library check result.",
    schema: obj(props, &["name", "pads"]),
    read_only: false,
    handler: package_create,
  });

  let mut props = common_props("Component");
  props.extend([
    ("prefix", s("Designator prefix, e.g. 'U', 'R', 'C', 'J'")),
    ("default_value", s("Default value, default '{{MPN or DEVICE}}'")),
    ("symbol", s("Name or UUID of the symbol of a single-gate component")),
    (
      "gates",
      a(
        json!({"type": "object", "properties": {
          "symbol": s("Name or UUID of the symbol"),
          "suffix": s("Gate suffix, e.g. 'A' (unique)"),
          "position": pt("Position of the gate relative to the first one when placing the part, default [0, 0]"),
        }, "required": ["symbol", "suffix"], "additionalProperties": false}),
        "Gates of a multi-gate component (instead of 'symbol'), e.g. two op-amps and their supply",
      ),
    ),
    ("signals", json!({"type": "object", "description": "Properties per signal name, e.g. {\"VCC\": {\"role\": \"power\", \"required\": true}}. role: passive (default), power, input, output, inout, opendrain", "additionalProperties": {"type": "object", "properties": {"role": e(&["passive", "power", "input", "output", "inout", "opendrain"], ""), "required": b("")}}})),
    ("schematic_only", b("Schematic-only component without device (e.g. a supply symbol), default false")),
  ]);
  tools.push(Tool {
    name: "component_create",
    description: "Create a component (the logical part) from one symbol, or from several \
      gates. One signal is created per symbol pin, named like the pin (a pin name used in \
      several gates gets the gate suffix, e.g. 'OUT_A'). Signals are passive and \
      optional unless set in 'signals' (the ERC reports unconnected required signals). \
      The symbols must be saved. Returns the library check result.",
    schema: obj(props, &["name", "prefix"]),
    read_only: false,
    handler: component_create,
  });

  let mut props = common_props("Device");
  props.extend([
    ("component", s("Name or UUID of the component")),
    ("package", s("Name or UUID of the package")),
    ("pinout", json!({"type": "object", "description": "Signal name per pad name, e.g. {\"1\": \"VIN\", \"2\": \"GND\", \"3\": null}. Default: pads and signals with the same name are connected; unlisted pads stay unconnected", "additionalProperties": {"type": ["string", "null"]}})),
    (
      "parts",
      a(
        json!({"type": "object", "properties": {"mpn": s("Manufacturer part number"), "manufacturer": s("Manufacturer")}, "required": ["mpn"], "additionalProperties": false}),
        "Orderable parts",
      ),
    ),
  ]);
  tools.push(Tool {
    name: "device_create",
    description: "Create a device (the concrete part with footprint) which maps the \
      signals of a component to the pads of a package. Component and package must be \
      saved. Returns unconnected pads/signals and the library check result.",
    schema: obj(props, &["name", "component", "package"]),
    read_only: false,
    handler: device_create,
  });

  tools.push(Tool {
    name: "library_element_save",
    description: "Save an open library element editor to its library (optionally closing \
      the tab) and wait until the element is available in the workspace, e.g. after \
      editing it with 'edit'. Save only when the user wants it saved (when helping in an \
      editor the user opened, ask first).",
    schema: obj(
      vec![("element", element_sel()), ("close", b("Close the editor tab afterwards, default false"))],
      &[],
    ),
    read_only: false,
    handler: save,
  });
}

/// An editor created by a create tool. Closed on drop unless kept.
struct NewEditor<'a> {
  /// Context.
  ctx: &'a Ctx,
  /// The editor summary.
  ed: J,
  /// Whether to keep the tab open (set on success).
  keep: bool,
}

impl Drop for NewEditor<'_> {
  fn drop(&mut self) {
    if !self.keep {
      let _ = self.ctx.rpc(
        "~LibraryElementEditor/close",
        json!({"obj": self.ed["obj"], "discard": true}),
      );
    }
  }
}

/// Create a new library element editor and set its common properties.
fn create<'a>(ctx: &'a Ctx, args: &J, ty: &str) -> R<NewEditor<'a>> {
  let library = target_library(ctx, args)?;
  let class = editor_class(ty);
  let ed = ctx.rpc(
    &format!("{class}/create"),
    json!({"library": library, "name": req_str(args, "name")?}),
  )?;
  let editor = NewEditor {
    ctx,
    ed,
    keep: false,
  };
  let mut set = Map::new();
  for key in ["description", "keywords"] {
    if let Some(v) = opt_str(args, key)? {
      set.insert(key.into(), json!(v));
    }
  }
  if let Some(c) = args.get("categories") {
    set.insert("categories".into(), c.clone());
  }
  if !set.is_empty() {
    set_properties(ctx, &editor.ed, &J::Object(set))?;
  }
  Ok(editor)
}

/// The RPC class of an editor type.
fn editor_class(ty: &str) -> &'static str {
  match ty {
    "symbol" => "~SymbolEditor",
    "package" => "~PackageEditor",
    "component" => "~ComponentEditor",
    _ => "~DeviceEditor",
  }
}

/// Add items (S-expression text) to an editor.
fn add_items(
  ctx: &Ctx,
  ed: &J,
  ty: &str,
  scope: Option<(&str, &str)>,
  items: &[String],
) -> R<()> {
  let nodes = sexpr::parse(&items.join("\n"))?;
  let mut params = vec![
    (Mp::from("obj"), util::to_mp(&ed["obj"])),
    (
      "add".into(),
      Mp::Array(nodes.iter().map(S::to_mp).collect()),
    ),
  ];
  if let Some((k, v)) = scope {
    params.push((k.into(), v.into()));
  }
  ctx.rpc_mp(&format!("{}/edit", editor_class(ty)), Mp::Map(params))?;
  Ok(())
}

/// Finish a create tool: check, save, wait, close (unless kept).
fn finish(
  mut editor: NewEditor<'_>,
  args: &J,
  mut result: Map<String, J>,
) -> R<Out> {
  let ctx = editor.ctx;
  result.insert("check".into(), check_summary(ctx, &editor.ed["obj"])?);
  let saved = ctx.rpc(
    "~LibraryElementEditor/save",
    json!({"obj": editor.ed["obj"]}),
  )?;
  ctx.rpc("~WorkspaceDb/wait", json!({}))?;
  editor.keep = opt_bool(args, "keep_open")?.unwrap_or(false);
  result.insert("name".into(), saved["name"].clone());
  result.insert("uuid".into(), saved["uuid"].clone());
  result.insert("path".into(), saved["path"].clone());
  result.insert("saved".into(), json!(true));
  result.insert("editor_open".into(), json!(editor.keep));
  Ok(Out::Json(J::Object(result)))
}

/// A stroke text item for footprints.
fn stroke_text(
  layer: &str,
  value: &str,
  pos: [f64; 2],
  valign: &str,
) -> String {
  format!(
    "(stroke_text {} (layer {layer}) (height 1.0) (stroke_width 0.2) (letter_spacing auto) \
     (line_spacing auto) (align center {valign}) (position {} {}) (rotation 0.0) (lock false) \
     (auto_rotate true) (mirror false) (value {}))",
    new_uuid(),
    fmt(pos[0]),
    fmt(pos[1]),
    q(value)
  )
}

/// A polygon item.
fn polygon(layer: &str, width: f64, fill: bool, path: &[[f64; 3]]) -> String {
  format!(
    "(polygon {} (layer {layer}) (width {}) (fill {fill}) (grab_area false) {})",
    new_uuid(),
    fmt(width),
    vertices_sexpr(path)
  )
}

/// The `symbol_create` tool.
fn symbol_create(ctx: &Ctx, args: &J) -> R<Out> {
  let p1 = opt_point(args, "body_from")?.ok_or("Missing 'body_from'.")?;
  let p2 = opt_point(args, "body_to")?.ok_or("Missing 'body_to'.")?;
  let mut items = Vec::new();
  let mut names = Vec::new();
  let mut snapped: Vec<String> = Vec::new();
  for pin in util::arr(args, "pins")? {
    let name = req_str(pin, "name")?;
    if names.contains(&name) {
      bail!("Duplicate pin name '{name}'.");
    }
    names.push(name);
    let pos = util::point(&pin["position"], "position")?;
    let (pos, note) = util::snap(pos, &format!("pin {name}"));
    snapped.extend(note);
    let rot = opt_f64(pin, "rotation")?.unwrap_or(0.0);
    let len = opt_f64(pin, "length")?.unwrap_or(2.54);
    items.push(format!(
      "(pin {} (name {}) (position {} {}) (rotation {}) (length {}) (name_position {} 0.0) \
       (name_rotation 0.0) (name_height 2.5) (name_align left center))",
      new_uuid(),
      q(name),
      fmt(pos[0]),
      fmt(pos[1]),
      fmt(rot),
      fmt(len),
      fmt(len + 1.27)
    ));
  }
  let (x0, y0, y1) = (p1[0].min(p2[0]), p1[1].min(p2[1]), p1[1].max(p2[1]));
  items.push(format!(
    "(polygon {} (layer sym_outlines) (width 0.2) (fill false) (grab_area true) {})",
    new_uuid(),
    vertices_sexpr(&rect_path(p1, p2))
  ));
  for (layer, value, y, valign) in [
    // Library conventions: exactly on the top-left / bottom-left corner.
    ("sym_names", "{{NAME}}", y1, "bottom"),
    ("sym_values", "{{VALUE}}", y0, "top"),
  ] {
    items.push(format!(
      "(text {} (layer {layer}) (value {}) (align left {valign}) (height 2.5) (position {} {}) \
       (rotation 0.0) (lock false))",
      new_uuid(),
      q(value),
      fmt(x0),
      fmt(y)
    ));
  }
  let editor = create(ctx, args, "symbol")?;
  add_items(ctx, &editor.ed, "symbol", None, &items)?;
  let mut result = Map::new();
  if !snapped.is_empty() {
    result.insert("snapped".into(), json!(snapped));
  }
  finish(editor, args, result)
}

/// The `package_create` tool.
fn package_create(ctx: &Ctx, args: &J) -> R<Out> {
  let mut pkg_pads = Vec::new();
  let mut fpt_items = Vec::new();
  let mut names = Vec::new();
  let mut bounds: Vec<[f64; 2]> = Vec::new();
  let (mut has_tht, mut has_smt) = (false, false);
  let mut pin1: Option<[f64; 2]> = None;
  for pad in util::arr(args, "pads")? {
    let name = req_str(pad, "name")?;
    if names.contains(&name) {
      bail!("Duplicate pad name '{name}'.");
    }
    names.push(name);
    let uuid = new_uuid();
    pkg_pads.push(format!("(pad {uuid} (name {}))", q(name)));
    let pos = util::point(&pad["position"], "position")?;
    if pin1.is_none() || name == "1" {
      pin1 = Some(pos);
    }
    let size = util::point(&pad["size"], "size")?;
    if size[0] <= 0.0 || size[1] <= 0.0 {
      bail!("Pad '{name}': size must be positive.");
    }
    let rot = opt_f64(pad, "rotation")?.unwrap_or(0.0);
    let drill = opt_f64(pad, "drill")?;
    let tht = drill.is_some();
    if tht {
      has_tht = true;
    } else {
      has_smt = true;
    }
    let shape =
      opt_str(pad, "shape")?.unwrap_or(if tht { "round" } else { "roundrect" });
    let (file_shape, radius) = match shape {
      "rect" => ("roundrect", 0.0),
      "roundrect" => {
        let r = (0.5 / size[0].min(size[1])).min(0.5);
        ("roundrect", (r * 100.0).floor() / 100.0)
      }
      "round" => ("roundrect", 1.0),
      "octagon" => ("octagon", 0.0),
      "custom" => ("custom", 0.0),
      _ => bail!("Pad '{name}': invalid shape '{shape}'."),
    };
    let mut outline = String::new();
    let mut local: Vec<[f64; 2]> = vec![
      [-size[0] / 2.0, -size[1] / 2.0],
      [size[0] / 2.0, size[1] / 2.0],
      [-size[0] / 2.0, size[1] / 2.0],
      [size[0] / 2.0, -size[1] / 2.0],
    ];
    if shape == "custom" {
      let path =
        closed_path(pad.get("vertices").unwrap_or(&J::Null), "vertices")?;
      local = path.iter().map(|v| [v[0], v[1]]).collect();
      outline = vertices_sexpr(&path);
    }
    let (sin, cos) = rot.to_radians().sin_cos();
    for p in local {
      bounds.push([
        pos[0] + p[0] * cos - p[1] * sin,
        pos[1] + p[0] * sin + p[1] * cos,
      ]);
    }
    let mut hole = String::new();
    if let Some(d) = drill {
      let path = match opt_f64(pad, "slot_length")? {
        Some(len) if len > d => {
          let h = (len - d) / 2.0;
          vec![[-h, 0.0, 0.0], [h, 0.0, 0.0]]
        }
        Some(_) => {
          bail!("Pad '{name}': 'slot_length' must be larger than 'drill'.")
        }
        None => vec![[0.0, 0.0, 0.0]],
      };
      hole = format!(
        "(hole {} (diameter {}) {})",
        new_uuid(),
        fmt(d),
        vertices_sexpr(&path)
      );
    }
    let paste = if tht || !opt_bool(pad, "paste")?.unwrap_or(true) {
      "off"
    } else {
      "auto"
    };
    let side = opt_str(pad, "side")?.unwrap_or("top");
    fpt_items.push(format!(
      "(pad {uuid} (side {side}) (shape {file_shape}) (position {} {}) (rotation {}) (size {} {}) \
       (radius {}) (stop_mask auto) (solder_paste {paste}) (clearance 0.0) (function unspecified) \
       (package_pad {uuid}) {outline} {hole})",
      fmt(pos[0]),
      fmt(pos[1]),
      fmt(rot),
      fmt(size[0]),
      fmt(size[1]),
      fmt(radius)
    ));
  }
  for h in util::arr(args, "holes")? {
    let pos = util::point(&h["position"], "position")?;
    let d = opt_f64(h, "diameter")?.ok_or("Hole: missing 'diameter'.")?;
    fpt_items.push(format!(
      "(hole {} (diameter {}) (stop_mask auto) {})",
      new_uuid(),
      fmt(d),
      vertices_sexpr(&[[pos[0], pos[1], 0.0]])
    ));
    bounds.push([pos[0] - d / 2.0, pos[1] - d / 2.0]);
    bounds.push([pos[0] + d / 2.0, pos[1] + d / 2.0]);
  }
  let Some(pad_bounds) = bbox(bounds.into_iter()) else {
    bail!("A package needs at least one pad (or hole).");
  };
  let body = match opt_point(args, "body")? {
    Some(sz) => [[-sz[0] / 2.0, -sz[1] / 2.0], [sz[0] / 2.0, sz[1] / 2.0]],
    None => pad_bounds,
  };
  // Library conventions: 0.2 mm for SMT, 0.4 mm for THT packages.
  let margin = opt_f64(args, "courtyard_margin")?.unwrap_or(if has_tht {
    0.4
  } else {
    0.2
  });
  let cy = [
    [
      body[0][0].min(pad_bounds[0][0]) - margin,
      body[0][1].min(pad_bounds[0][1]) - margin,
    ],
    [
      body[1][0].max(pad_bounds[1][0]) + margin,
      body[1][1].max(pad_bounds[1][1]) + margin,
    ],
  ];
  let assembly =
    opt_str(args, "assembly_type")?.unwrap_or(match (has_tht, has_smt) {
      (true, true) => "mixed",
      (true, false) => "tht",
      (false, true) => "smt",
      _ => "none",
    });
  if assembly != "none" {
    fpt_items.push(polygon(
      "top_package_outlines",
      0.0,
      false,
      &rect_path(body[0], body[1]),
    ));
    fpt_items.push(polygon(
      "top_courtyard",
      0.0,
      false,
      &rect_path(cy[0], cy[1]),
    ));
  }
  fpt_items.push(stroke_text(
    "top_names",
    "{{NAME}}",
    [0.0, cy[1][1] + 0.2],
    "bottom",
  ));
  fpt_items.push(stroke_text(
    "top_values",
    "{{VALUE}}",
    [0.0, cy[0][1] - 0.2],
    "top",
  ));
  for k in util::arr(args, "keepouts")? {
    let path = closed_path(k.get("vertices").unwrap_or(&J::Null), "vertices")?;
    let layers = opt_str(k, "layers")?.unwrap_or("top");
    let rules: Vec<&str> = match k.get("rules").and_then(J::as_array) {
      Some(r) => r.iter().filter_map(J::as_str).collect(),
      None => vec!["no_copper", "no_planes"],
    };
    let flag = |r: &str| rules.contains(&r);
    fpt_items.push(format!(
      "(zone {} (no_copper {}) (no_planes {}) (no_exposure {}) (no_devices {}) (top {}) \
       (inner {}) (bottom {}) {})",
      new_uuid(),
      flag("no_copper"),
      flag("no_planes"),
      flag("no_exposure"),
      flag("no_devices"),
      layers == "top" || layers == "all",
      layers == "inner" || layers == "all",
      layers == "bottom" || layers == "all",
      vertices_sexpr(&path)
    ));
  }
  if opt_bool(args, "legend")?.unwrap_or(false) {
    let w = 0.15;
    let lg = [
      [body[0][0] - w, body[0][1] - w],
      [body[1][0] + w, body[1][1] + w],
    ];
    fpt_items.push(polygon("top_legend", w, false, &rect_path(lg[0], lg[1])));
    let p = pin1.unwrap_or(lg[0]);
    let cx = (lg[0][0] + lg[1][0]) / 2.0;
    let cyy = (lg[0][1] + lg[1][1]) / 2.0;
    let x = if p[0] < cx {
      lg[0][0] - 0.4
    } else {
      lg[1][0] + 0.4
    };
    let y = if p[1] < cyy {
      lg[0][1] - 0.4
    } else {
      lg[1][1] + 0.4
    };
    fpt_items.push(format!(
      "(circle {} (layer top_legend) (width 0.0) (fill true) (grab_area false) (diameter 0.4) \
       (position {} {}))",
      new_uuid(),
      fmt(x),
      fmt(y)
    ));
  }
  let editor = create(ctx, args, "package")?;
  ctx.rpc(
    "~PackageEditor/set",
    json!({"obj": editor.ed["obj"], "assembly_type": assembly}),
  )?;
  let data = content(&ctx.rpc(
    "~LibraryElementEditor/get",
    json!({"obj": editor.ed["obj"]}),
  )?)?;
  let mut fpt_uuid = data.all("footprint").next().map(|f| f.uuid().to_string());
  if fpt_uuid.is_none() {
    let uuid = new_uuid();
    add_items(ctx, &editor.ed, "package", None, &[format!(
      "(footprint {uuid} (name \"default\") (description \"\") (3d_position 0.0 0.0 0.0) \
       (3d_rotation 0.0 0.0 0.0))"
    )])?;
    fpt_uuid = Some(uuid);
  }
  let fpt_uuid = fpt_uuid.unwrap_or_default();
  add_items(ctx, &editor.ed, "package", None, &pkg_pads)?;
  add_items(
    ctx,
    &editor.ed,
    "package",
    Some(("footprint", &fpt_uuid)),
    &fpt_items,
  )?;
  let mut result = Map::new();
  result.insert("assembly_type".into(), json!(assembly));
  result.insert("courtyard".into(), json!(cy.map(|p| p.map(util::round))));
  finish(editor, args, result)
}

/// The `component_create` tool.
fn component_create(ctx: &Ctx, args: &J) -> R<Out> {
  let mut gates: Vec<(String, String, [f64; 2])> = Vec::new(); // symbol, suffix, pos
  if let Some(sym) = opt_str(args, "symbol")? {
    gates.push((sym.to_string(), String::new(), [0.0, 0.0]));
  }
  for g in util::arr(args, "gates")? {
    let pos = opt_point(g, "position")?.unwrap_or([0.0, 0.0]);
    let pos = util::snap(pos, "").0;
    gates.push((
      req_str(g, "symbol")?.to_string(),
      req_str(g, "suffix")?.to_string(),
      pos,
    ));
  }
  let schematic_only = opt_bool(args, "schematic_only")?.unwrap_or(false);
  if gates.is_empty() {
    bail!("Pass 'symbol' (single gate) or 'gates'.");
  }
  // Load the symbols and count pin name usage over all gates.
  let mut symbols = Vec::new();
  let mut usage: HashMap<String, usize> = HashMap::new();
  for (sym, _, _) in &gates {
    let (uuid, _) = lib_find(ctx, "symbol", sym)?;
    let s = lib_get(ctx, "symbol", &uuid)?;
    for p in s.all("pin") {
      *usage
        .entry(p.val("name").unwrap_or("").to_string())
        .or_default() += 1;
    }
    symbols.push((uuid, s));
  }
  let props = args.get("signals").cloned().unwrap_or(json!({}));
  let mut signal_items = Vec::new();
  let mut signal_uuids: HashMap<String, String> = HashMap::new();
  let mut gate_items = Vec::new();
  for ((_, suffix, pos), (sym_uuid, sym)) in gates.iter().zip(&symbols) {
    let mut pins = Vec::new();
    for p in sym.all("pin") {
      let pin_name = p.val("name").unwrap_or("");
      let signal = if usage.get(pin_name).copied().unwrap_or(0) > 1
        && !suffix.is_empty()
      {
        format!("{pin_name}_{suffix}")
      } else {
        pin_name.to_string()
      };
      let uuid = signal_uuids.entry(signal.clone()).or_insert_with(|| {
        let uuid = new_uuid();
        let p = &props[&signal];
        signal_items.push(format!(
          "(signal {uuid} (name {}) (role {}) (required {}) (negated false) (clock false) \
           (forced_net \"\"))",
          q(&signal),
          p["role"].as_str().unwrap_or("passive"),
          p["required"].as_bool().unwrap_or(false)
        ));
        uuid
      });
      pins.push(format!("(pin {} (signal {uuid}) (text pin))", p.uuid()));
    }
    gate_items.push(format!(
      "(gate {} (symbol {sym_uuid}) (position {} {}) (rotation 0.0) (required true) (suffix {}) {})",
      new_uuid(),
      fmt(pos[0]),
      fmt(pos[1]),
      q(suffix),
      pins.join(" ")
    ));
  }
  if let Some(obj) = props.as_object() {
    for key in obj.keys() {
      if !signal_uuids.contains_key(key) {
        let all: Vec<&String> = signal_uuids.keys().collect();
        bail!("'signals' contains unknown signal '{key}'. Signals: {all:?}");
      }
    }
  }
  let editor = create(ctx, args, "component")?;
  let mut set = json!({
    "prefix": req_str(args, "prefix")?,
    "default_value": opt_str(args, "default_value")?.unwrap_or("{{MPN or DEVICE}}"),
  });
  if schematic_only {
    set["schematic_only"] = json!(true);
  }
  set_properties(ctx, &editor.ed, &set)?;
  add_items(ctx, &editor.ed, "component", None, &signal_items)?;
  let data = content(&ctx.rpc(
    "~LibraryElementEditor/get",
    json!({"obj": editor.ed["obj"]}),
  )?)?;
  let variant = match data.all("variant").next() {
    Some(v) => v.uuid().to_string(),
    None => {
      let uuid = new_uuid();
      add_items(
        ctx,
        &editor.ed,
        "component",
        None,
        &[format!(
          "(variant {uuid} (norm \"\") (name \"default\") (description \"\"))"
        )],
      )?;
      uuid
    }
  };
  add_items(
    ctx,
    &editor.ed,
    "component",
    Some(("variant", &variant)),
    &gate_items,
  )?;
  let mut result = Map::new();
  let mut names: Vec<&String> = signal_uuids.keys().collect();
  names.sort();
  result.insert("signals".into(), json!(names));
  finish(editor, args, result)
}

/// Compute device pinout entries from pad name -> signal name.
fn pinout(
  cmp: &S,
  pkg: &S,
  map: Option<&J>,
) -> R<(Vec<J>, Vec<String>, Vec<String>)> {
  let signals: Vec<(&str, &str)> = cmp
    .all("signal")
    .map(|s| (s.uuid(), s.val("name").unwrap_or("")))
    .collect();
  let mut entries = Vec::new();
  let mut unconnected = Vec::new();
  let mut used = Vec::new();
  for pad in pkg.all("pad") {
    let pad_name = pad.val("name").unwrap_or("");
    let wanted: Option<String> = match map {
      Some(m) => match m.get(pad_name) {
        Some(J::String(s)) => Some(s.clone()),
        Some(J::Null) | None => None,
        Some(_) => bail!("Pinout values must be signal names or null."),
      },
      None => signals
        .iter()
        .find(|(_, n)| util::eq_ci(n, pad_name))
        .map(|(_, n)| n.to_string()),
    };
    let signal = match wanted {
      Some(w) => {
        match signals.iter().find(|(_, n)| *n == w || util::eq_ci(n, &w)) {
          Some((uuid, n)) => {
            used.push(n.to_string());
            json!(uuid)
          }
          None => {
            let names: Vec<&str> = signals.iter().map(|(_, n)| *n).collect();
            bail!(
              "Pinout: unknown signal '{w}' (signals: {}).",
              names.join(", ")
            );
          }
        }
      }
      None => {
        unconnected.push(pad_name.to_string());
        J::Null
      }
    };
    entries.push(json!({"pad": pad.uuid(), "signal": signal}));
  }
  if let Some(m) = map.and_then(J::as_object) {
    for key in m.keys() {
      if !pkg.all("pad").any(|p| p.val("name") == Some(key.as_str())) {
        bail!("Pinout: the package has no pad '{key}'.");
      }
    }
  }
  let unused: Vec<String> = signals
    .iter()
    .filter(|(_, n)| !used.iter().any(|u| u == n))
    .map(|(_, n)| n.to_string())
    .collect();
  Ok((entries, unconnected, unused))
}

/// The `device_create` tool.
fn device_create(ctx: &Ctx, args: &J) -> R<Out> {
  let (cmp_uuid, _) = lib_find(ctx, "component", req_str(args, "component")?)?;
  let (pkg_uuid, _) = lib_find(ctx, "package", req_str(args, "package")?)?;
  let cmp = lib_get(ctx, "component", &cmp_uuid)?;
  let pkg = lib_get(ctx, "package", &pkg_uuid)?;
  let (entries, unconnected, unused) =
    pinout(&cmp, &pkg, args.get("pinout").filter(|v| !v.is_null()))?;
  let editor = create(ctx, args, "device")?;
  ctx.rpc("~DeviceEditor/set", json!({"obj": editor.ed["obj"], "component": cmp_uuid, "package": pkg_uuid}))?;
  let mut set = json!({"obj": editor.ed["obj"], "pinout": entries});
  let parts = parts_sexpr(util::arr(args, "parts")?)?;
  if !parts.is_empty() {
    set["parts"] = J::Array(parts);
  }
  ctx.rpc("~DeviceEditor/set", set)?;
  let mut result = Map::new();
  result.insert("unconnected_pads".into(), json!(unconnected));
  result.insert("unused_signals".into(), json!(unused));
  finish(editor, args, result)
}

/// Build `part` S-expressions (as JSON arrays) from {mpn, manufacturer}.
fn parts_sexpr(parts: &[J]) -> R<Vec<J>> {
  parts
    .iter()
    .map(|p| {
      let mpn = req_str(p, "mpn")?;
      let mfr = opt_str(p, "manufacturer")?.unwrap_or("");
      Ok(util::to_json(
        &S::L(
          "part".into(),
          vec![
            S::A(mpn.into()),
            S::L("manufacturer".into(), vec![S::A(mfr.into())]),
          ],
        )
        .to_mp(),
      ))
    })
    .collect()
}

/// Resolve category names/UUIDs.
fn categories(ctx: &Ctx, ty: &str, value: &J) -> R<Vec<String>> {
  let cat_type = if ty == "package" {
    "package_category"
  } else {
    "component_category"
  };
  value
    .as_array()
    .ok_or_else(|| ToolError::from("'categories' must be an array."))?
    .iter()
    .map(|c| Ok(lib_find(ctx, cat_type, c.as_str().unwrap_or(""))?.0))
    .collect()
}

/// Set properties of a library element editor (used by `edit` and the
/// create tools), translating names and units.
pub fn set_properties(ctx: &Ctx, ed: &J, set: &J) -> R<()> {
  let Some(set) = set.as_object() else {
    bail!("'set' must be an object.");
  };
  let ty = ed["type"].as_str().unwrap_or("").to_string();
  let class = editor_class(&ty);
  let mut params = Map::new();
  params.insert("obj".into(), ed["obj"].clone());
  let mut pinout_map = None;
  for (key, value) in set {
    let v = match (ty.as_str(), key.as_str()) {
      (
        _,
        "name" | "description" | "keywords" | "author" | "version"
        | "deprecated",
      ) => value.clone(),
      (_, "categories") => json!(categories(ctx, &ty, value)?),
      ("package", "assembly_type") => value.clone(),
      ("package", "min_copper_clearance") => json!(util::nm(
        value
          .as_f64()
          .ok_or("min_copper_clearance must be a number (mm).")?
      )),
      ("component", "schematic_only" | "default_value" | "prefix") => {
        value.clone()
      }
      ("component" | "device", "attributes") => {
        let attrs: Vec<J> = value
          .as_array()
          .ok_or("'attributes' must be an array.")?
          .iter()
          .map(|a| {
            let mut a = a.clone();
            if a.get("type").is_none() {
              a["type"] = json!("string");
            }
            a
          })
          .collect();
        model::attributes_sexpr(&attrs)
      }
      ("device", "component") => {
        json!(lib_find(ctx, "component", value.as_str().unwrap_or(""))?.0)
      }
      ("device", "package") => {
        json!(lib_find(ctx, "package", value.as_str().unwrap_or(""))?.0)
      }
      ("device", "parts") => J::Array(parts_sexpr(
        value.as_array().ok_or("'parts' must be an array.")?,
      )?),
      ("device", "pinout") => {
        pinout_map = Some(value.clone());
        continue;
      }
      _ => bail!("Property '{key}' cannot be set for a {ty}."),
    };
    params.insert(key.clone(), v);
  }
  if params.len() > 1 {
    ctx.rpc(&format!("{class}/set"), J::Object(params))?;
  }
  if let Some(map) = pinout_map {
    let data = content(
      &ctx.rpc("~LibraryElementEditor/get", json!({"obj": ed["obj"]}))?,
    )?;
    let cmp = lib_get(ctx, "component", data.val("component").unwrap_or(""))?;
    let pkg = lib_get(ctx, "package", data.val("package").unwrap_or(""))?;
    // Only modify the listed pads.
    let (entries, _, _) = pinout(&cmp, &pkg, Some(&map))?;
    let listed: Vec<String> = pkg
      .all("pad")
      .filter(|p| map.get(p.val("name").unwrap_or("")).is_some())
      .map(|p| p.uuid().to_string())
      .collect();
    let entries: Vec<J> = entries
      .into_iter()
      .filter(|e| listed.iter().any(|u| e["pad"] == u.as_str()))
      .collect();
    ctx.rpc(
      "~DeviceEditor/set",
      json!({"obj": ed["obj"], "pinout": entries}),
    )?;
  }
  Ok(())
}

/// The `library_element_save` tool.
fn save(ctx: &Ctx, args: &J) -> R<Out> {
  let ed = model::editor(ctx, args)?;
  let r = ctx.rpc("~LibraryElementEditor/save", json!({"obj": ed["obj"]}))?;
  ctx.rpc("~WorkspaceDb/wait", json!({}))?;
  let close = opt_bool(args, "close")?.unwrap_or(false);
  if close {
    ctx.rpc("~LibraryElementEditor/close", json!({"obj": ed["obj"]}))?;
  }
  Ok(Out::Json(
    json!({"saved": true, "name": r["name"], "uuid": r["uuid"], "path": r["path"], "closed": close}),
  ))
}
