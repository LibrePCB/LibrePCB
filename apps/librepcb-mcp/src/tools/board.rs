//! Board tools: setup, placement, routing, item queries and status.

use std::collections::{HashMap, HashSet};

use crate::rpc::Value as Mp;
use serde_json::{json, Map, Value as J};

use super::clearance::{self, Copper, Shape};
use super::library::bbox;
use super::project::natural_key;
use super::{a, b, board_sel, int, n, obj, project_sel, pt, s, Out, Tool};
use crate::bail;
use crate::ctx::Ctx;
use crate::model::{self, content, Circuit, Project};
use crate::sexpr::{self, S};
use crate::util::{
  self, fmt, new_uuid, nm, opt_bool, opt_f64, opt_point, opt_str, req_str,
  udeg, ToolError, R,
};

/// Position tolerance (mm) for matching existing anchors.
const TOL: f64 = 0.005;

/// Maximum number of pads per device listed in the `board_place` result.
const MAX_PLACED_PADS: usize = 16;

/// Register the tools.
pub fn register(tools: &mut Vec<Tool>) {
  tools.push(Tool {
    name: "board_setup",
    description: "Get and change the board setup: outline (rectangle from (0, 0) to \
      [width, height], or a polygon), number of inner copper layers, PCB thickness, design \
      rules (defaults for new traces/vias, stop mask, solder paste, annular rings) and DRC \
      settings (minimum clearances, widths, drills - set them to the capabilities of the \
      PCB manufacturer). Without changes, returns the current setup.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("board", board_sel()),
        ("outline_size", pt("Replace the outline by a rectangle from (0, 0) to [width, height]")),
        ("outline", super::path("Replace the outline by a polygon (closed automatically)")),
        ("inner_layers", int("Number of inner copper layers (0 = 2-layer board, 2 = 4-layer board)")),
        ("thickness", n("PCB thickness in mm")),
        ("design_rules", json!({"type": "object", "description": "Design rule values to change (mm or ratio), keys as returned, e.g. {\"default_trace_width\": 0.25, \"default_via_drill_diameter\": 0.3}. Nested values as object, e.g. {\"stopmask_clearance\": {\"min\": 0.05}}"})),
        ("drc", json!({"type": "object", "description": "DRC settings to change (mm), keys as returned, e.g. {\"min_copper_copper_clearance\": 0.15, \"min_copper_width\": 0.15}"})),
      ],
      &[],
    ),
    read_only: false,
    handler: setup,
  });
  let text_pos = json!({"type": "object", "properties": {
    "position": pt("Text anchor position"),
    "rotation": n("Rotation in degrees, default 0 (texts are kept readable automatically)"),
    "align": s("Alignment '<left|center|right> <bottom|center|top>', default unchanged"),
  }, "required": ["position"], "additionalProperties": false});
  let dev = json!({"type": "object", "properties": {
    "designator": s("Designator, e.g. 'U1'"),
    "position": pt("Position of the device origin (usually the package center), snapped to the board grid"),
    "rotation": n("Rotation in degrees (counter-clockwise), default 0 (or unchanged)"),
    "bottom": b("Place on the bottom side, default false (or unchanged)"),
    "device": s("Library device name or UUID; default: the device chosen in the schematic"),
    "footprint": s("Footprint name of the package, default: the default footprint"),
    "lock": b("Lock the device against accidental moves"),
    "off_grid": b("Exception only: do not snap 'position' to the board grid"),
    "texts": {"type": "object", "description": "Move the device's name/value texts (only when needed, e.g. after routing: they must not overlap package outlines or pads and must stay on the board), e.g. {\"name\": {\"position\": [x, y], \"rotation\": 0, \"align\": \"center bottom\"}}. Absolute board coordinates", "properties": {
      "name": text_pos.clone(), "value": text_pos.clone(),
    }, "additionalProperties": false},
  }, "required": ["designator"], "additionalProperties": false});
  tools.push(Tool {
    name: "board_place",
    description: "Place devices (footprints) of parts on a board, or move/rotate/flip \
      already placed ones (attached traces stay connected). Several devices per call \
      (one unit: on errors nothing is changed). Positions are snapped to the board grid \
      (see result). Name/value texts keep their default positions from the package; \
      move them with 'texts' only at the end (after routing) where they collide. \
      Returns the courtyard box and the pads (position, net; only for devices with up \
      to 16 pads) of each device in board coordinates, to check the orientation, and \
      warnings for \
      courtyards outside the board outline or overlapping other ones (fix them). Check \
      free space with board_items first.",
    schema: obj(vec![("project", project_sel()), ("board", board_sel()), ("devices", a(dev, "The devices"))], &["devices"]),
    read_only: false,
    handler: place,
  });
  let end = json!({"type": ["string", "array"], "items": {"type": "number"}, "description": "A pad ('U1.3'), a via or junction id ('via:<uuid>', 'junction:<uuid>'), or a position [x, y] (mm) on a pad, via, junction or trace of the net (traces are split for a T-junction), or anywhere (free trace end)"});
  let trace = json!({"type": "object", "properties": {
    "from": end, "to": end,
    "points": a(pt(""), "Corner points in between"),
    "layer": s("Copper layer: 'top', 'bottom', or 'inner1'... 'innerN'"),
    "width": n("Trace width in mm, default: the board's default trace width"),
    "net": s("Net name (only needed if no end determines it)"),
  }, "required": ["from", "to", "layer"], "additionalProperties": false});
  let via = json!({"type": "object", "properties": {
    "position": pt("Center"), "net": s("Net name"),
    "drill": n("Drill diameter in mm, default: from the design rules"),
    "size": n("Outer diameter in mm, default: automatic from the design rules"),
  }, "required": ["position", "net"], "additionalProperties": false});
  tools.push(Tool {
    name: "board_route",
    description: "Add traces (on one copper layer each, optionally through corners) and \
      through-hole vias (connecting all copper layers) of nets, as one undo step. To \
      change the layer, end a trace at a via and continue from it. Vias are added \
      first, so traces of the same call can start/end at their positions. Ends are pads \
      ('R1.2', or the signal name if it has only one pad), existing vias/junctions, \
      points on traces (T-junction) or free positions; traces at already routed pads \
      are merged into their net segment. Segments which are not at 0/45/90 degrees \
      get an extra corner automatically (reported in 'corners_added'). Traces passing \
      over vias of their net are connected to them ('vias_connected'). Before adding \
      anything, a fast clearance check \
      of the new copper runs (against pads, traces, vias, holes and the outline, with \
      the board's DRC clearances; planes ignored): on violations nothing is changed and \
      they are reported, so retry with other 'points'. This replaces running the DRC \
      after each route; run run_checks 'drc' with 'quick' after a group of routes. Use \
      board_status for the remaining air wires.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("board", board_sel()),
        ("vias", a(via, "Vias to add")),
        ("traces", a(trace, "Traces to add")),
        ("allow_violations", b("Add the copper even if the clearance check fails, default false")),
      ],
      &[],
    ),
    read_only: false,
    handler: route,
  });
  tools.push(Tool {
    name: "board_unroute",
    description: "Remove routing (rip-up): all traces and vias of the given 'nets', \
      those within an 'area', the traces at 'pads', or everything with 'all'. Optionally also the planes of \
      these nets (or all planes). One undo step. Use it to redo a messy routing instead \
      of patching it.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("board", board_sel()),
        ("nets", a(s(""), "Net names whose traces and vias are removed")),
        ("area", a(pt(""), "Rectangle as two corners [[x1, y1], [x2, y2]]: traces and vias overlapping it are removed")),
        ("pads", a(s(""), "Pads ('C3.1') or devices ('C3', all pads): their traces are removed, followed through junctions up to the next pads or vias")),
        ("all", b("Remove all traces and vias of the board, default false")),
        ("planes", b("Also remove the planes of the nets (with 'all': all planes), default false")),
      ],
      &[],
    ),
    read_only: false,
    handler: unroute,
  });
  tools.push(Tool {
    name: "board_items",
    description: "List board items with their ids (UUIDs for 'edit' remove/update) and \
      geometry: devices (with courtyard box), pads, traces (from/to positions), vias, \
      planes, zones, polygons (e.g. outline), texts and holes. Filter by a rectangle \
      'area' (items whose bounding box overlaps it; then also reports for each copper \
      layer whether the area is free of copper of other nets, and whether it lies inside \
      the outline), by 'net', 'layer' and 'types'. Pads are only listed with 'area', \
      'net' or types ['pad'], name/value texts of devices only with 'area' or types \
      ['text']. Keep the area small, a whole board gives a long answer.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("board", board_sel()),
        ("area", a(pt(""), "Rectangle as two corners [[x1, y1], [x2, y2]]")),
        ("net", s("Only items of this net (in 'free': copper of this net does not count as blocking)")),
        ("layer", s("Only items on this layer, e.g. 'top', 'bottom', 'top_legend'")),
        ("types", a(s(""), "Only these types: device, pad, trace, via, plane, zone, polygon, text, hole")),
        ("limit", int("Maximum number of items, default 200")),
      ],
      &[],
    ),
    read_only: true,
    handler: items,
  });
  tools.push(Tool {
    name: "board_status",
    description:
      "Get the routing status of a board: unplaced parts and the unrouted \
      connections (air wires) per net, with examples (pad references like 'R1.2' or \
      positions, usable as board_route ends). Also lists air wires between pads of the \
      same part, which need traces too.",
    schema: obj(
      vec![("project", project_sel()), ("board", board_sel())],
      &[],
    ),
    read_only: true,
    handler: status,
  });
  tools.push(Tool {
    name: "board_order",
    description: "Order the PCB: checks the design (saved project, ERC and full DRC \
      without unapproved errors/warnings), then uploads the project (this board only) to \
      the order service configured in LibrePCB and opens the web browser, where the user \
      continues the order (manufacturer, options, payment; nothing is ordered or paid \
      before). Only call it when the user asks to order. When a design is finished \
      (DRC clean, output generated), ask the user whether to order the PCB now. \
      Uploads the design to an external server.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("board", board_sel()),
        ("ignore_warnings", b("Order despite unapproved ERC/DRC warnings (errors always block), default false. Only if the user agrees")),
        ("open_browser", b("Open the order page in the web browser, default true")),
      ],
      &[],
    ),
    read_only: false,
    handler: order,
  });
}

/// Map a user-facing copper layer name to the file format name.
fn cu_layer(name: &str, inner: i64) -> R<String> {
  let l = name.to_lowercase();
  let r = match l.as_str() {
    "top" | "top_cu" | "f.cu" => "top_cu".to_string(),
    "bottom" | "bot" | "bot_cu" | "b.cu" => "bot_cu".to_string(),
    _ => {
      let num = l
        .strip_prefix("inner")
        .or_else(|| l.strip_prefix("in").map(|x| x.trim_end_matches("_cu")))
        .and_then(|x| x.parse::<i64>().ok());
      match num {
        Some(n) if n >= 1 && n <= inner => format!("in{n}_cu"),
        Some(_) => bail!("The board has {inner} inner layers, '{name}' does not exist."),
        None => bail!("Invalid copper layer '{name}', use 'top', 'bottom' or 'inner1'..'inner{inner}'."),
      }
    }
  };
  Ok(r)
}

/// Map a user-facing layer name to the file format name (any layer).
fn any_layer(name: &str, inner: i64) -> String {
  cu_layer(name, inner).unwrap_or_else(|_| match name {
    "top_silkscreen" | "top_legend" => "top_legend".into(),
    "bottom_silkscreen" | "bottom_legend" => "bot_legend".into(),
    _ => name.to_string(),
  })
}

/// Get the board content.
fn board_content(ctx: &Ctx, board: &J) -> R<S> {
  content(&ctx.rpc("~BoardEditor/get", json!({"obj": board["obj"]}))?)
}

/// Number of inner layers of a board.
fn inner_layers(root: &S) -> i64 {
  root
    .child("layers")
    .and_then(|l| l.num("inner"))
    .unwrap_or(0.0) as i64
}

/// Call `~BoardEditor.edit`.
fn board_edit(
  ctx: &Ctx,
  board: &J,
  add: &[S],
  update: &[S],
  remove: &[String],
) -> R<()> {
  ctx.rpc_mp(
    "~BoardEditor/edit",
    Mp::Map(vec![
      ("obj".into(), util::to_mp(&board["obj"])),
      ("add".into(), Mp::Array(add.iter().map(S::to_mp).collect())),
      (
        "update".into(),
        Mp::Array(update.iter().map(S::to_mp).collect()),
      ),
      (
        "remove".into(),
        Mp::Array(remove.iter().map(|u| Mp::from(u.as_str())).collect()),
      ),
    ]),
  )?;
  Ok(())
}

/// Apply values (from JSON) to a rules node, recursively.
fn apply_rules(node: &mut S, values: &J, path: &str) -> R<()> {
  let Some(map) = values.as_object() else {
    bail!("'{path}' must be an object.");
  };
  for (key, value) in map {
    let exists = node.child(key).is_some();
    if !exists {
      let keys: Vec<&str> = node
        .children()
        .iter()
        .map(S::name)
        .filter(|n| !n.is_empty() && *n != "approved")
        .collect();
      bail!("Unknown key '{key}' in '{path}'. Keys: {}", keys.join(", "));
    }
    match value {
      J::Object(_) => {
        let children = node.children_mut().ok_or("Invalid node.")?;
        let child = children
          .iter_mut()
          .find(|c| c.name() == key)
          .ok_or("Invalid node.")?;
        apply_rules(child, value, &format!("{path}.{key}"))?;
      }
      J::Number(n) => node.set(key, &[&fmt(n.as_f64().unwrap_or(0.0))]),
      J::String(s) => node.set(key, &[s]),
      J::Bool(b) => node.set(key, &[if *b { "true" } else { "false" }]),
      J::Array(items) => {
        let vals: Vec<String> = items
          .iter()
          .map(|v| {
            v.as_f64()
              .map(fmt)
              .or(v.as_str().map(str::to_string))
              .unwrap_or_default()
          })
          .collect();
        let refs: Vec<&str> = vals.iter().map(String::as_str).collect();
        node.set(key, &refs);
      }
      J::Null => bail!("'{path}.{key}' must not be null."),
    }
  }
  Ok(())
}

/// The `board_setup` tool.
fn setup(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  let board = prj.board(args)?;
  let root = board_content(ctx, &board)?;
  let mut done = Vec::new();
  let outline = match (opt_point(args, "outline_size")?, args.get("outline")) {
    (Some(size), _) => Some(util::rect_path([0.0, 0.0], size)),
    (None, Some(v)) if !v.is_null() => Some(util::closed_path(v, "outline")?),
    _ => None,
  };
  if let Some(path) = outline {
    let old: Vec<String> = root
      .all("polygon")
      .filter(|p| p.val("layer") == Some("brd_outlines"))
      .map(|p| p.uuid().to_string())
      .collect();
    let item = sexpr::parse_one(&format!(
      "(polygon {} (layer brd_outlines) (width 0.0) (fill false) (grab_area false) (lock false) {})",
      new_uuid(),
      util::vertices_sexpr(&path)
    ))?;
    board_edit(ctx, &board, &[item], &[], &old)?;
    done.push("outline replaced");
  }
  let mut set = Map::new();
  if let Some(n) = args.get("inner_layers").and_then(J::as_i64) {
    set.insert("inner_layers".into(), json!(n));
  }
  if let Some(t) = opt_f64(args, "thickness")? {
    set.insert("thickness".into(), json!(nm(t)));
  }
  for (key, node_name, param) in [
    ("design_rules", "design_rules", "design_rules"),
    ("drc", "design_rule_check", "drc_settings"),
  ] {
    if let Some(values) = args.get(key).filter(|v| !v.is_null()) {
      let mut node = root
        .child(node_name)
        .cloned()
        .ok_or_else(|| ToolError(format!("The board has no {node_name}.")))?;
      apply_rules(&mut node, values, key)?;
      set.insert(param.into(), util::to_json(&node.to_mp()));
    }
  }
  if !set.is_empty() {
    set.insert("obj".into(), board["obj"].clone());
    ctx.rpc("~BoardEditor/set", J::Object(set))?;
    done.push("settings changed");
  }
  let root = if done.is_empty() {
    root
  } else {
    board_content(ctx, &board)?
  };
  let outline_bbox = bbox(
    root
      .all("polygon")
      .filter(|p| p.val("layer") == Some("brd_outlines"))
      .flat_map(|p| p.vertices().into_iter().map(|v| [v[0], v[1]])),
  );
  let strip = |name: &str| -> String {
    root
      .child(name)
      .map(|n| {
        let children = n
          .children()
          .iter()
          .filter(|c| c.name() != "approved")
          .cloned()
          .collect();
        S::L(n.name().into(), children).to_line()
      })
      .unwrap_or_default()
  };
  Ok(Out::Json(json!({
    "done": done, "board": board["name"], "inner_layers": inner_layers(&root),
    "thickness": root.num("thickness"), "outline_bbox": outline_bbox,
    "design_rules": strip("design_rules"), "drc": strip("design_rule_check"),
  })))
}

/// Cache of footprint courtyards / package outlines (local coordinates) per
/// (device, footprint, layers).
pub(super) struct Courtyards<'a> {
  /// Context.
  pub ctx: &'a Ctx,
  /// Project handle.
  pub prj: J,
  /// The cache.
  pub cache: HashMap<String, Option<Vec<[f64; 2]>>>,
}

/// Courtyard layers (the package outline if there is no courtyard).
const COURTYARD: &[&str] = &["top_courtyard", "top_package_outlines"];
/// Package outline layers.
const OUTLINE: &[&str] = &["top_package_outlines"];

/// The points of the polygons and circles of a footprint on a layer.
fn shape_points(fpt: &S, layer: &str) -> Vec<[f64; 2]> {
  let mut pts: Vec<[f64; 2]> = fpt
    .all("polygon")
    .filter(|p| p.val("layer") == Some(layer))
    .flat_map(|p| p.vertices().into_iter().map(|v| [v[0], v[1]]))
    .collect();
  for c in fpt.all("circle").filter(|c| c.val("layer") == Some(layer)) {
    let p = c.point("position").unwrap_or([0.0, 0.0]);
    let r = c.num("diameter").unwrap_or(0.0) / 2.0;
    // A polygon around the circle (stays correct when rotated).
    for i in 0..16 {
      let (sin, cos) = (f64::from(i) * 22.5).to_radians().sin_cos();
      pts.push([p[0] + r * cos / 0.981, p[1] + r * sin / 0.981]);
    }
  }
  pts
}

impl Courtyards<'_> {
  /// Create a cache.
  pub fn new<'a>(ctx: &'a Ctx, prj: &J) -> Courtyards<'a> {
    Courtyards {
      ctx,
      prj: prj.clone(),
      cache: HashMap::new(),
    }
  }

  /// The courtyard (or other `layers`, the first one found) points of a
  /// footprint in local coordinates.
  fn local(
    &mut self,
    lib_device: &str,
    footprint: &str,
    layers: &[&str],
  ) -> Option<Vec<[f64; 2]>> {
    let key = format!("{lib_device}/{footprint}/{}", layers.join(","));
    if let Some(c) = self.cache.get(&key) {
      return c.clone();
    }
    let result = (|| {
      let dev =
        model::prj_lib_get(self.ctx, &self.prj, "device", lib_device).ok()?;
      let pkg =
        model::prj_lib_get(self.ctx, &self.prj, "package", dev.val("package")?)
          .ok()?;
      let fpt = pkg.all("footprint").find(|f| f.uuid() == footprint)?;
      layers
        .iter()
        .map(|l| shape_points(fpt, l))
        .find(|pts| !pts.is_empty())
    })();
    self.cache.insert(key, result.clone());
    result
  }

  /// The bounding box of the given layers of a placed device in board
  /// coordinates.
  fn layers_bbox(&mut self, dev: &S, layers: &[&str]) -> Option<BBox> {
    let pos = dev.point("position").unwrap_or([0.0, 0.0]);
    let rot = dev.num("rotation").unwrap_or(0.0).to_radians();
    let flip = dev.flag("flip");
    let pts = self.local(
      dev.val("lib_device").unwrap_or(""),
      dev.val("lib_footprint").unwrap_or(""),
      layers,
    )?;
    let (sin, cos) = rot.sin_cos();
    bbox(pts.into_iter().map(|p| {
      let x = if flip { -p[0] } else { p[0] };
      [pos[0] + x * cos - p[1] * sin, pos[1] + x * sin + p[1] * cos]
    }))
  }

  /// The courtyard bounding box of a placed device in board coordinates
  /// (the pad area if the package has neither courtyard nor outline).
  pub fn bbox(&mut self, dev: &S, pads: &[J]) -> Option<BBox> {
    self
      .layers_bbox(dev, COURTYARD)
      .or_else(|| pad_bbox(dev.uuid(), pads))
  }

  /// The package outline bounding box of a placed device in board
  /// coordinates (if the package has one).
  pub fn outline(&mut self, dev: &S) -> Option<BBox> {
    self.layers_bbox(dev, OUTLINE)
  }
}

/// Bounding box of the pads of a device.
fn pad_bbox(device: &str, pads: &[J]) -> Option<[[f64; 2]; 2]> {
  bbox(
    pads
      .iter()
      .filter(|p| p["device"] == device)
      .flat_map(|p| p["geometries"].as_array().cloned().unwrap_or_default())
      .flat_map(|g| g["outlines"].as_array().cloned().unwrap_or_default())
      .flat_map(|o| o.as_array().cloned().unwrap_or_default())
      .map(|v| util::pt(&v)),
  )
}

/// Round a bounding box for output.
fn rbox(b: Option<[[f64; 2]; 2]>) -> J {
  json!(b.map(|b| b.map(|p| p.map(util::round))))
}

/// The `board_place` tool.
fn place(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  model::with_rollback(ctx, &prj.obj, || place_impl(ctx, &prj, args))
}

/// The grid interval of a board (mm).
pub(super) fn board_grid(root: &S) -> f64 {
  root
    .child("grid")
    .and_then(|g| g.num("interval"))
    .unwrap_or(0.635)
}

/// Move the name/value texts of a placed device (`texts` of board_place).
fn place_texts(ctx: &Ctx, board: &J, root: &S, comp: &str, texts: &J) -> R<()> {
  let Some(dev) = root.all("device").find(|d| d.uuid() == comp) else {
    return Ok(());
  };
  let mut update = Vec::new();
  for (key, value) in [("name", "{{NAME}}"), ("value", "{{VALUE}}")] {
    let Some(t) = texts.get(key).filter(|t| !t.is_null()) else {
      continue;
    };
    let mut items: Vec<S> = dev
      .all("stroke_text")
      .filter(|x| x.val("value") == Some(value))
      .cloned()
      .collect();
    if items.is_empty() {
      bail!("The device has no {value} text.");
    }
    let p = util::point(&t["position"], "texts position")?;
    for item in &mut items {
      item.set("position", &[&util::fmt(p[0]), &util::fmt(p[1])]);
      let rot = t["rotation"].as_f64().unwrap_or(0.0);
      item.set("rotation", &[&util::fmt(rot)]);
      if let Some(a) = t["align"].as_str() {
        let parts: Vec<&str> = a.split_whitespace().collect();
        if parts.len() != 2 {
          bail!("Invalid text 'align' '{a}', e.g. 'center bottom'.");
        }
        item.set("align", &parts);
      }
    }
    update.extend(items);
  }
  if !update.is_empty() {
    ctx.rpc_mp(
      "~BoardEditor/edit",
      Mp::Map(vec![
        ("obj".into(), util::to_mp(&board["obj"])),
        ("device".into(), Mp::from(comp)),
        (
          "update".into(),
          Mp::Array(update.iter().map(S::to_mp).collect()),
        ),
      ]),
    )?;
  }
  Ok(())
}

fn place_impl(ctx: &Ctx, prj: &model::Project, args: &J) -> R<Out> {
  let board = prj.board(args)?;
  let circuit = Circuit::load(ctx, &prj.obj)?;
  let root = board_content(ctx, &board)?;
  let grid = board_grid(&root);
  let mut snapped = Vec::new();
  let mut placed = Vec::new();
  for d in util::arr(args, "devices")? {
    let des = req_str(d, "designator")?;
    let comp = circuit.comp(des)?;
    let exists = root.all("device").any(|x| x.uuid() == comp.uuid);
    let mut params = json!({"obj": board["obj"], "component": comp.uuid});
    let lib_device = match opt_str(d, "device")? {
      Some(name) => {
        let (uuid, _) = model::lib_find(ctx, "device", name)?;
        params["device"] = json!(uuid);
        Some(uuid)
      }
      None => {
        let current = root
          .all("device")
          .find(|x| x.uuid() == comp.uuid)
          .and_then(|x| x.val("lib_device"))
          .map(str::to_string);
        if current.is_none() && comp.device.is_none() {
          bail!("{des} has no device yet: pass 'device' (see library_get of its component for the devices), or set it with parts_modify.");
        }
        current.or(comp.device.clone())
      }
    };
    if let Some(fpt) = opt_str(d, "footprint")? {
      let dev =
        model::lib_get(ctx, "device", lib_device.as_deref().unwrap_or(""))?;
      let pkg =
        model::lib_get(ctx, "package", dev.val("package").unwrap_or(""))?;
      let f = pkg
        .all("footprint")
        .find(|f| {
          f.uuid() == fpt || f.val("name").is_some_and(|n| util::eq_ci(n, fpt))
        })
        .ok_or_else(|| {
          ToolError(format!("The package has no footprint '{fpt}'."))
        })?;
      params["footprint"] = json!(f.uuid());
    }
    if let Some(mut p) = opt_point(d, "position")? {
      if !opt_bool(d, "off_grid")?.unwrap_or(false) {
        let q = p.map(|v| util::snap_to(v, grid));
        if q != p {
          snapped.push(json!(format!(
            "{des}: [{}, {}] -> [{}, {}]",
            util::fmt(p[0]),
            util::fmt(p[1]),
            util::fmt(q[0]),
            util::fmt(q[1])
          )));
        }
        p = q;
      }
      params["position"] = json!([nm(p[0]), nm(p[1])]);
    } else if !exists {
      bail!("{des}: 'position' is required to place a new device.");
    }
    if let Some(r) = opt_f64(d, "rotation")? {
      params["rotation"] = json!(udeg(r));
    }
    if let Some(m) = opt_bool(d, "bottom")? {
      params["mirror"] = json!(m);
    }
    if exists {
      if let Some(l) = opt_bool(d, "lock")? {
        params["locked"] = json!(l);
      }
      ctx.rpc("~DeviceInstance/set", params)?;
    } else {
      ctx.rpc("~DeviceInstance/add", params)?;
      if let Some(true) = opt_bool(d, "lock")? {
        ctx.rpc(
          "~DeviceInstance/set",
          json!({"obj": board["obj"], "component": comp.uuid, "locked": true}),
        )?;
      }
    }
    if let Some(texts) = d.get("texts").filter(|t| !t.is_null()) {
      let root = board_content(ctx, &board)?;
      place_texts(ctx, &board, &root, &comp.uuid, texts)?;
    }
    placed.push((des.to_string(), comp.uuid.clone()));
  }
  let root = board_content(ctx, &board)?;
  let pads = model::pads(ctx, &board["obj"])?;
  let mut cy = Courtyards::new(ctx, &prj.obj);
  // Courtyards of all devices (with side), to check the placement.
  let boxes: Vec<(&S, bool, Option<BBox>)> = root
    .all("device")
    .map(|d| (d, d.flag("flip"), cy.bbox(d, &pads)))
    .collect();
  let outline = outline_bbox(&root);
  let mut result = Vec::new();
  let mut warnings = Vec::new();
  for (des, uuid) in &placed {
    let Some((dev, flip, b)) = boxes.iter().find(|(d, _, _)| d.uuid() == uuid)
    else {
      continue;
    };
    // The pads (to plan the routing), only for small devices.
    let dev_pads: Vec<J> = pads
      .iter()
      .filter(|p| p["device"].as_str() == Some(uuid.as_str()))
      .map(|p| {
        let mut j =
          json!({"pad": p["name"], "position": util::pt(&p["position"])});
        if let Some(net) = p["net"].as_str().and_then(|n| circuit.net_name(n)) {
          j["net"] = json!(net);
        }
        j
      })
      .collect();
    let mut item = json!({
      "designator": des, "position": dev.point("position"), "rotation": dev.num("rotation"),
      "side": if *flip { "bottom" } else { "top" },
      "courtyard": rbox(*b),
    });
    item["pads"] = if dev_pads.len() <= MAX_PLACED_PADS {
      json!(dev_pads)
    } else {
      json!(format!("{} pads, see board_items", dev_pads.len()))
    };
    result.push(item);
    let Some(b) = b else {
      continue;
    };
    if let Some(o) = outline {
      if b[0][0] < o[0][0]
        || b[0][1] < o[0][1]
        || b[1][0] > o[1][0]
        || b[1][1] > o[1][1]
      {
        warnings.push(format!(
          "{des}: the courtyard {} is not inside the board outline {}.",
          rbox(Some(*b)),
          rbox(Some(o))
        ));
      }
    }
    for (other, other_flip, ob) in &boxes {
      if other.uuid() != uuid.as_str()
        && other_flip == flip
        && ob.is_some_and(|ob| overlaps_strictly(*b, ob))
      {
        warnings.push(format!(
          "{des}: the courtyard overlaps the one of {}.",
          circuit.designator(other.uuid())
        ));
      }
    }
  }
  let unplaced = circuit
    .comps
    .iter()
    .filter(|c| {
      c.device.is_some() && !root.all("device").any(|d| d.uuid() == c.uuid)
    })
    .count();
  let mut result = json!({
    "placed": result, "remaining_unplaced_with_device": unplaced,
    "grid": grid,
  });
  if !snapped.is_empty() {
    result["snapped_to_grid"] = json!(snapped);
  }
  if !warnings.is_empty() {
    result["warnings"] = json!(warnings);
  }
  Ok(Out::Json(result))
}

/// A bounding box (min and max corner).
type BBox = [[f64; 2]; 2];

/// The bounding box of the board outline.
fn outline_bbox(root: &S) -> Option<[[f64; 2]; 2]> {
  bbox(
    root
      .all("polygon")
      .filter(|p| p.val("layer") == Some("brd_outlines"))
      .flat_map(|p| p.vertices().into_iter().map(|v| [v[0], v[1]])),
  )
}

/// Whether two boxes overlap with a non-zero area (touching is fine).
fn overlaps_strictly(a: [[f64; 2]; 2], b: [[f64; 2]; 2]) -> bool {
  const EPS: f64 = 1e-6;
  a[0][0] < b[1][0] - EPS
    && b[0][0] < a[1][0] - EPS
    && a[0][1] < b[1][1] - EPS
    && b[0][1] < a[1][1] - EPS
}

/// A net segment in the routing model.
struct Seg {
  /// The segment node (with UUID and net).
  node: S,
  /// Whether it exists on the board.
  orig: bool,
  /// Whether it was merged into another one (to be removed).
  removed: bool,
  /// Whether it was modified.
  dirty: bool,
}

impl Seg {
  /// The net UUID.
  fn net(&self) -> Option<&str> {
    self.node.val("net").filter(|n| *n != "none")
  }

  /// Position of a junction or via of this segment.
  fn anchor_pos(&self, uuid: &str) -> Option<[f64; 2]> {
    self
      .node
      .children()
      .iter()
      .find(|c| matches!(c.name(), "junction" | "via") && c.uuid() == uuid)
      .and_then(|c| c.point("position"))
  }

  /// Add a child item.
  fn push(&mut self, item: S) {
    if let Some(c) = self.node.children_mut() {
      c.push(item);
    }
    self.dirty = true;
  }
}

/// A point of a trace path, optionally at a via (segment index, via UUID).
type PathPoint = ([f64; 2], Option<(usize, String)>);

/// A resolved trace end.
struct End {
  /// The anchor as S-expression text, e.g. `(junction <uuid>)`.
  anchor: String,
  /// The position.
  pos: [f64; 2],
  /// The segment the anchor belongs to (if any).
  seg: Option<usize>,
  /// The net of the anchor (pads and segments).
  net: Option<String>,
  /// Trace to split (segment index, trace UUID) with a new junction.
  split: Option<(usize, String)>,
  /// A new junction needs to be added at `pos` (free end, split).
  new_junction: Option<String>,
}

/// The routing model of a board.
struct Router<'a> {
  /// All segments.
  segs: Vec<Seg>,
  /// All pads.
  pads: &'a [J],
  /// The circuit.
  circuit: &'a Circuit,
}

impl Router<'_> {
  /// The segment which already has traces attached to a device pad (all
  /// traces at a pad must be in the same segment).
  fn pad_seg(&self, pad: &J) -> Option<usize> {
    let (dev, uuid) = (pad["device"].as_str()?, pad["uuid"].as_str()?);
    self.segs.iter().position(|s| {
      !s.removed
        && s.node.all("trace").any(|t| {
          ["from", "to"].iter().any(|k| {
            t.child(k).is_some_and(|e| {
              e.val("device") == Some(dev) && e.val("pad") == Some(uuid)
            })
          })
        })
    })
  }

  /// Position of a trace end anchor (`from`/`to` node).
  fn end_pos(&self, seg: &Seg, end: &S) -> Option<[f64; 2]> {
    if let Some(dev) = end.val("device") {
      let pad = end.val("pad")?;
      return self
        .pads
        .iter()
        .find(|p| p["device"] == dev && p["uuid"] == pad)
        .map(|p| util::pt(&p["position"]));
    }
    let uuid = end.val("junction").or(end.val("via"))?;
    seg.anchor_pos(uuid)
  }

  /// Resolve a trace end specification.
  fn resolve(&self, spec: &J, layer: &str) -> R<End> {
    if let Some(r) = spec.as_str() {
      for kind in ["via", "junction"] {
        if let Some(uuid) = r.strip_prefix(&format!("{kind}:")) {
          for (i, s) in self.segs.iter().enumerate() {
            if let Some(pos) = s.anchor_pos(uuid) {
              return Ok(End {
                anchor: format!("({kind} {uuid})"),
                pos,
                seg: Some(i),
                net: s.net().map(str::to_string),
                split: None,
                new_junction: None,
              });
            }
          }
          bail!("No {kind} with id {uuid} exists on this board.");
        }
      }
      let pad = model::find_pad(self.pads, self.circuit, r)?;
      self.check_pad_layer(pad, r, layer)?;
      return Ok(End {
        anchor: format!(
          "(device {}) (pad {})",
          pad["device"].as_str().unwrap_or(""),
          pad["uuid"].as_str().unwrap_or("")
        ),
        pos: util::pt(&pad["position"]),
        seg: self.pad_seg(pad),
        net: pad["net"].as_str().map(str::to_string),
        split: None,
        new_junction: None,
      });
    }
    let pos = util::point(spec, "trace end")?;
    let near =
      |p: [f64; 2]| (p[0] - pos[0]).abs() < TOL && (p[1] - pos[1]).abs() < TOL;
    // Vias and junctions.
    for (i, s) in self.segs.iter().enumerate() {
      for c in s.node.children() {
        if matches!(c.name(), "via" | "junction")
          && c.point("position").is_some_and(near)
        {
          return Ok(End {
            anchor: format!("({} {})", c.name(), c.uuid()),
            pos,
            seg: Some(i),
            net: s.net().map(str::to_string),
            split: None,
            new_junction: None,
          });
        }
      }
    }
    // Pads.
    if let Some(pad) = self
      .pads
      .iter()
      .find(|p| near(util::pt(&p["position"])) && !p["device"].is_null())
    {
      let r = format!(
        "{}.{}",
        self
          .circuit
          .designator(pad["device"].as_str().unwrap_or("")),
        pad["name"].as_str().unwrap_or("")
      );
      self.check_pad_layer(pad, &r, layer)?;
      return Ok(End {
        anchor: format!(
          "(device {}) (pad {})",
          pad["device"].as_str().unwrap_or(""),
          pad["uuid"].as_str().unwrap_or("")
        ),
        pos,
        seg: self.pad_seg(pad),
        net: pad["net"].as_str().map(str::to_string),
        split: None,
        new_junction: None,
      });
    }
    // Traces on the same layer (T-junction).
    for (i, s) in self.segs.iter().enumerate() {
      for t in s
        .node
        .all("trace")
        .filter(|t| t.val("layer") == Some(layer))
      {
        let (Some(a), Some(b)) = (
          t.child("from").and_then(|e| self.end_pos(s, e)),
          t.child("to").and_then(|e| self.end_pos(s, e)),
        ) else {
          continue;
        };
        let w = t.num("width").unwrap_or(0.2) / 2.0;
        if let Some(p) = project_on_segment(pos, a, b, w.max(TOL)) {
          let j = new_uuid();
          return Ok(End {
            anchor: format!("(junction {j})"),
            pos: p,
            seg: Some(i),
            net: s.net().map(str::to_string),
            split: Some((i, t.uuid().to_string())),
            new_junction: Some(j),
          });
        }
      }
    }
    let j = new_uuid();
    Ok(End {
      anchor: format!("(junction {j})"),
      pos,
      seg: None,
      net: None,
      split: None,
      new_junction: Some(j),
    })
  }

  /// Check that a pad exists on the trace layer.
  fn check_pad_layer(&self, pad: &J, r: &str, layer: &str) -> R<()> {
    let layers: Vec<&str> = pad["geometries"]
      .as_array()
      .into_iter()
      .flatten()
      .filter_map(|g| g["layer"].as_str())
      .collect();
    if !layers.is_empty() && !layers.contains(&layer) {
      bail!("Pad {r} is not on layer {layer} (only on {}); use a via to change the layer.", layers.join(", "));
    }
    Ok(())
  }

  /// Merge segment `from` into segment `into`.
  fn merge(&mut self, into: usize, from: usize) {
    if into == from {
      return;
    }
    let items: Vec<S> = self.segs[from]
      .node
      .children()
      .iter()
      .filter(|c| matches!(c.name(), "via" | "junction" | "trace"))
      .cloned()
      .collect();
    for item in items {
      self.segs[into].push(item);
    }
    self.segs[from].removed = true;
    self.segs[from].dirty = true;
  }

  /// Split a trace at a new junction.
  fn split(&mut self, seg: usize, trace: &str, junction: &str) {
    let node = &mut self.segs[seg].node;
    let Some(children) = node.children_mut() else {
      return;
    };
    let Some(idx) = children
      .iter()
      .position(|c| c.name() == "trace" && c.uuid() == trace)
    else {
      return;
    };
    let old = children[idx].clone();
    let j = S::L("junction".into(), vec![S::A(junction.into())]);
    let mut first = old.clone();
    let mut second = old.clone();
    if let Some(c) = first.children_mut() {
      if let Some(to) = c.iter_mut().find(|x| x.name() == "to") {
        *to = S::L("to".into(), vec![j.clone()]);
      }
    }
    if let Some(c) = second.children_mut() {
      c[0] = S::A(new_uuid());
      if let Some(from) = c.iter_mut().find(|x| x.name() == "from") {
        *from = S::L("from".into(), vec![j]);
      }
    }
    children[idx] = first;
    children.push(second);
    self.segs[seg].dirty = true;
  }

  /// Follow merges: the live segment an index refers to.
  fn live(&self, i: usize, merged_into: &HashMap<usize, usize>) -> usize {
    let mut i = i;
    while let Some(&j) = merged_into.get(&i) {
      i = j;
    }
    i
  }
}

/// Project a point onto a line segment, if within `dist`.
fn project_on_segment(
  p: [f64; 2],
  a: [f64; 2],
  b: [f64; 2],
  dist: f64,
) -> Option<[f64; 2]> {
  let (dx, dy) = (b[0] - a[0], b[1] - a[1]);
  let len2 = dx * dx + dy * dy;
  if len2 == 0.0 {
    return None;
  }
  let t = ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / len2;
  if !(0.0..=1.0).contains(&t) {
    return None;
  }
  let q = [a[0] + t * dx, a[1] + t * dy];
  let d = ((p[0] - q[0]).powi(2) + (p[1] - q[1]).powi(2)).sqrt();
  (d <= dist).then_some([util::round(q[0]), util::round(q[1])])
}

/// The `board_route` tool.
fn route(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  let board = prj.board(args)?;
  let circuit = Circuit::load(ctx, &prj.obj)?;
  let root = board_content(ctx, &board)?;
  let pads = model::pads(ctx, &board["obj"])?;
  let inner = inner_layers(&root);
  let rules = root.child("design_rules");
  let default_width = rules
    .and_then(|r| r.num("default_trace_width"))
    .unwrap_or(0.5);
  let default_drill = rules
    .and_then(|r| r.num("default_via_drill_diameter"))
    .unwrap_or(0.3);
  let mut router = Router {
    segs: root
      .all("netsegment")
      .map(|s| Seg {
        node: s.clone(),
        orig: true,
        removed: false,
        dirty: false,
      })
      .collect(),
    pads: &pads,
    circuit: &circuit,
  };
  let net_uuid = |name: &str| -> R<String> {
    circuit
      .net(name)
      .map(|n| n.uuid.clone())
      .ok_or_else(|| ToolError(format!("No net '{name}' exists.")))
  };
  let mut new_vias = Vec::new();
  let mut new_traces = Vec::new();
  let mut new_copper: Vec<Copper> = Vec::new();
  for v in util::arr(args, "vias")? {
    let pos = util::point(&v["position"], "position")?;
    let net = net_uuid(req_str(v, "net")?)?;
    let drill = opt_f64(v, "drill")?.unwrap_or(default_drill);
    let size_mm = opt_f64(v, "size")?;
    let size = size_mm.map(fmt).unwrap_or("auto".into());
    new_copper.push(Copper {
      shape: Shape::Circle {
        center: pos,
        diameter: size_mm.unwrap_or_else(|| auto_via_size(rules, drill)),
      },
      layer: None,
      net: Some(net.clone()),
      label: format!("via at [{}, {}]", fmt(pos[0]), fmt(pos[1])),
    });
    let uuid = new_uuid();
    let text = format!(
      "(netsegment {} (net {net}) (via {uuid} (from top_cu) (to bot_cu) (position {} {}) (drill {}) (size {size}) (exposure off)))",
      new_uuid(),
      fmt(pos[0]),
      fmt(pos[1]),
      fmt(drill)
    );
    router.segs.push(Seg {
      node: sexpr::parse_one(&text)?,
      orig: false,
      removed: false,
      dirty: true,
    });
    new_vias.push(uuid);
  }
  let mut merged_into: HashMap<usize, usize> = HashMap::new();
  let mut widths = Vec::new();
  // For choosing corners of non-45-degree segments.
  let pre_obstacles = board_copper(&root, &router, &pads, rules);
  let holes = board_holes(ctx, &prj.obj, &root);
  let outlines: Vec<Vec<[f64; 2]>> = root
    .all("polygon")
    .filter(|p| p.val("layer") == Some("brd_outlines"))
    .map(|p| p.vertices().into_iter().map(|v| [v[0], v[1]]).collect())
    .collect();
  let crules = clearance_rules(&root);
  let net_name = |n: Option<&str>| {
    n.and_then(|n| circuit.net_name(n))
      .unwrap_or("no net")
      .to_string()
  };
  let mut corners_added = Vec::new();
  let mut vias_connected: Vec<String> = Vec::new();
  for t in util::arr(args, "traces")? {
    let layer = cu_layer(req_str(t, "layer")?, inner)?;
    let width = opt_f64(t, "width")?.unwrap_or(default_width);
    widths.push(width);
    let from = router.resolve(&t["from"], &layer)?;
    let to = router.resolve(&t["to"], &layer)?;
    // Determine the net.
    let mut net: Option<String> =
      opt_str(t, "net")?.map(net_uuid).transpose()?;
    for (end, label) in [(&from, "from"), (&to, "to")] {
      if let Some(n) = &end.net {
        match &net {
          Some(x) if x != n => bail!(
            "Trace end '{label}' belongs to net '{}', but the trace connects net '{}'. Traces must connect copper of one net.",
            circuit.net_name(n).unwrap_or("?"),
            circuit.net_name(x).unwrap_or("?")
          ),
          _ => net = Some(n.clone()),
        }
      }
    }
    let Some(net) = net else {
      bail!("Cannot determine the net of the trace, pass 'net'.");
    };
    // Determine the target segment and merge the involved ones.
    let segs: Vec<usize> = [from.seg, to.seg]
      .iter()
      .flatten()
      .map(|i| router.live(*i, &merged_into))
      .collect();
    let target = match segs.first() {
      Some(&i) => i,
      None => {
        let text = format!("(netsegment {} (net {net}))", new_uuid());
        router.segs.push(Seg {
          node: sexpr::parse_one(&text)?,
          orig: false,
          removed: false,
          dirty: true,
        });
        router.segs.len() - 1
      }
    };
    for &s in segs.iter().skip(1) {
      if s != target {
        router.merge(target, s);
        merged_into.insert(s, target);
      }
    }
    // Splits and new junctions.
    for end in [&from, &to] {
      if let Some(j) = &end.new_junction {
        router.segs[target].push(sexpr::parse_one(&format!(
          "(junction {j} (position {} {}))",
          fmt(end.pos[0]),
          fmt(end.pos[1])
        ))?);
      }
      if let (Some((_, trace)), Some(j)) = (&end.split, &end.new_junction) {
        router.split(target, trace, j);
      }
    }
    // The traces (corners on the previous point or on the end are skipped,
    // they would only add zero-length traces).
    let mut prev = from.anchor.clone();
    let mut prev_pos = from.pos;
    let near = |a: [f64; 2], b: [f64; 2]| {
      (a[0] - b[0]).abs() < TOL && (a[1] - b[1]).abs() < TOL
    };
    let mut points: Vec<[f64; 2]> = Vec::new();
    for p in util::arr(t, "points")? {
      let p = util::point(p, "points")?;
      if !near(p, *points.last().unwrap_or(&from.pos)) {
        points.push(p);
      }
    }
    while points.last().is_some_and(|p| near(*p, to.pos)) {
      points.pop();
    }
    // Keep 0/45/90 degree angles: add a corner to other segments (the
    // variant with fewer clearance violations).
    let mut path = vec![from.pos];
    path.extend(points);
    path.push(to.pos);
    let mut fixed = vec![from.pos];
    for w in path.windows(2) {
      let (a, b) = (w[0], w[1]);
      if !octilinear(a, b) {
        let violations = |c: [f64; 2]| {
          let copper: Vec<Copper> = [(a, c), (c, b)]
            .iter()
            .map(|(a, b)| Copper {
              shape: Shape::Seg {
                a: *a,
                b: *b,
                width,
              },
              layer: Some(layer.clone()),
              net: Some(net.clone()),
              label: String::new(),
            })
            .collect();
          clearance::check(
            &copper,
            &pre_obstacles,
            &holes,
            &outlines,
            &crules,
            &net_name,
          )
          .len()
        };
        let c = [corner(a, b, true), corner(a, b, false)]
          .into_iter()
          .min_by_key(|c| violations(*c))
          .unwrap_or(a);
        corners_added.push(json!(format!(
          "[{}, {}]-[{}, {}]: corner [{}, {}] added",
          fmt(a[0]),
          fmt(a[1]),
          fmt(b[0]),
          fmt(b[1]),
          fmt(c[0]),
          fmt(c[1])
        )));
        fixed.push(c);
      }
      fixed.push(b);
    }
    // The corner points, plus the vias of the net the path passes over (to
    // connect them, a trace passing over a via is not connected to it).
    let mut points: Vec<PathPoint> = Vec::new();
    for w in fixed.windows(2) {
      let (a, b) = (w[0], w[1]);
      let mut vias: Vec<PathPoint> = Vec::new();
      for (i, s) in router.segs.iter().enumerate() {
        if s.removed || s.net() != Some(net.as_str()) {
          continue;
        }
        for v in s.node.all("via") {
          let Some(p) = v.point("position") else {
            continue;
          };
          if !near(p, a) && !near(p, b) && clearance::point_seg(p, a, b) < TOL {
            vias.push((p, Some((i, v.uuid().to_string()))));
          }
        }
      }
      vias.sort_by(|x, y| {
        clearance::dist(x.0, a).total_cmp(&clearance::dist(y.0, a))
      });
      points.extend(vias);
      points.push((b, None));
    }
    points.pop(); // The end.
    let trace_no = widths.len();
    let mut add_copper = |a: [f64; 2], b: [f64; 2]| {
      new_copper.push(Copper {
        shape: Shape::Seg { a, b, width },
        layer: Some(layer.clone()),
        net: Some(net.clone()),
        label: format!(
          "trace {trace_no} [{}, {}]-[{}, {}]",
          fmt(a[0]),
          fmt(a[1]),
          fmt(b[0]),
          fmt(b[1])
        ),
      });
    };
    for (p, via) in points {
      let anchor = match via {
        Some((i, v)) => {
          let i = router.live(i, &merged_into);
          if i != target {
            router.merge(target, i);
            merged_into.insert(i, target);
          }
          vias_connected.push(v.clone());
          format!("(via {v})")
        }
        None => {
          let j = new_uuid();
          router.segs[target].push(sexpr::parse_one(&format!(
            "(junction {j} (position {} {}))",
            fmt(p[0]),
            fmt(p[1])
          ))?);
          format!("(junction {j})")
        }
      };
      let uuid = new_uuid();
      router.segs[target].push(sexpr::parse_one(&format!(
        "(trace {uuid} (layer {layer}) (width {}) (from {prev}) (to {anchor}))",
        fmt(width)
      ))?);
      new_traces.push(uuid);
      prev = anchor;
      add_copper(prev_pos, p);
      prev_pos = p;
    }
    let uuid = new_uuid();
    router.segs[target].push(sexpr::parse_one(&format!(
      "(trace {uuid} (layer {layer}) (width {}) (from {prev}) (to {}))",
      fmt(width),
      to.anchor
    ))?);
    new_traces.push(uuid);
    add_copper(prev_pos, to.pos);
  }
  if new_vias.is_empty() && new_traces.is_empty() {
    bail!("Nothing to do, pass 'traces' and/or 'vias'.");
  }
  // Check the clearances of the new copper before applying anything.
  let obstacles = board_copper(&root, &router, &pads, rules);
  let violations = clearance::check(
    &new_copper,
    &obstacles,
    &holes,
    &outlines,
    &crules,
    &net_name,
  );
  let allow = opt_bool(args, "allow_violations")?.unwrap_or(false);
  if !violations.is_empty() && !allow {
    let shown: Vec<&String> = violations.iter().take(10).collect();
    bail!(
      "Nothing was changed: the new copper would violate clearances (approximate \
       check against pads, traces, vias, holes and the outline; planes ignored):\n- {}{}\n\
       Choose other corner 'points' (or positions/sides), or pass \
       'allow_violations': true to add it anyway.",
      shown.iter().map(|s| s.as_str()).collect::<Vec<_>>().join("\n- "),
      if violations.len() > shown.len() {
        format!("\n- ... ({} more)", violations.len() - shown.len())
      } else {
        String::new()
      }
    );
  }
  // Apply: the merged and modified segments are removed first (by the RPC
  // in the same call), then added again together with the new ones.
  let mut remove: Vec<String> = Vec::new();
  let mut add: Vec<S> = Vec::new();
  for seg in &router.segs {
    match (seg.orig, seg.removed, seg.dirty) {
      (true, true, _) => remove.push(seg.node.uuid().to_string()),
      (true, false, true) => {
        remove.push(seg.node.uuid().to_string());
        add.push(seg.node.clone());
      }
      (false, false, _) => add.push(seg.node.clone()),
      _ => {}
    }
  }
  board_edit(ctx, &board, &add, &[], &remove)?;
  widths.sort_by(f64::total_cmp);
  widths.dedup();
  let mut result = json!({
    "net_traces_added": new_traces.len(), "vias": new_vias,
    "trace_widths": widths,
  });
  if !violations.is_empty() {
    result["clearance_violations"] = json!(violations);
  }
  if !vias_connected.is_empty() {
    result["vias_connected"] = json!(vias_connected);
  }
  if !corners_added.is_empty() {
    result["corners_added"] = json!(corners_added);
  }
  Ok(Out::Json(result))
}

/// A corner point between `a` and `b` so that both segments have 0/45/90
/// degree angles: straight first then diagonal, or the other way round.
fn corner(a: [f64; 2], b: [f64; 2], straight_first: bool) -> [f64; 2] {
  let (dx, dy) = (b[0] - a[0], b[1] - a[1]);
  let m = dx.abs().min(dy.abs());
  let diag = [m * dx.signum(), m * dy.signum()];
  if straight_first {
    [b[0] - diag[0], b[1] - diag[1]]
  } else {
    [a[0] + diag[0], a[1] + diag[1]]
  }
}

/// The `board_unroute` tool.
fn unroute(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  let board = prj.board(args)?;
  let circuit = Circuit::load(ctx, &prj.obj)?;
  let root = board_content(ctx, &board)?;
  let all = opt_bool(args, "all")?.unwrap_or(false);
  let mut nets = Vec::new();
  for n in util::arr(args, "nets")?.iter().filter_map(J::as_str) {
    nets.push(
      circuit
        .net(n)
        .ok_or_else(|| ToolError(format!("No net '{n}' exists.")))?
        .uuid
        .clone(),
    );
  }
  let area = match util::arr(args, "area")? {
    [] => None,
    [p0, p1] => {
      Some(norm_box(util::point(p0, "area")?, util::point(p1, "area")?))
    }
    _ => bail!("'area' must be two corners [[x1, y1], [x2, y2]]."),
  };
  let pads = model::pads(ctx, &board["obj"])?;
  // Pads (device, pad UUID) whose traces are removed.
  let mut pad_ids: Vec<(&str, &str)> = Vec::new();
  for r in util::arr(args, "pads")?.iter().filter_map(J::as_str) {
    let found: Vec<&J> = if r.contains('.') {
      vec![model::find_pad(&pads, &circuit, r)?]
    } else {
      let dev = circuit.comp(r)?.uuid.clone();
      pads
        .iter()
        .filter(|p| p["device"] == dev.as_str())
        .collect()
    };
    pad_ids.extend(found.iter().map(|p| {
      (
        p["device"].as_str().unwrap_or(""),
        p["uuid"].as_str().unwrap_or(""),
      )
    }));
  }
  if !all && nets.is_empty() && area.is_none() && pad_ids.is_empty() {
    bail!("Pass 'nets', 'area', 'pads' or 'all'.");
  }
  let router = Router {
    segs: Vec::new(),
    pads: &pads,
    circuit: &circuit,
  };
  let mut remove: Vec<String> = Vec::new();
  let (mut traces, mut vias) = (0, 0);
  for seg in root.all("netsegment") {
    let in_net = seg.val("net").is_some_and(|n| nets.iter().any(|x| x == n));
    if all || in_net {
      traces += seg.all("trace").count();
      vias += seg.all("via").count();
      remove.push(seg.uuid().to_string());
      continue;
    }
    let mut removed: HashSet<&str> = HashSet::new();
    // Traces at the pads, followed through junctions (up to the next pads
    // or vias).
    let at_pad = |e: Option<&S>| {
      e.is_some_and(|e| {
        pad_ids
          .iter()
          .any(|(d, p)| e.val("device") == Some(d) && e.val("pad") == Some(p))
      })
    };
    let mut junctions: HashSet<&str> = HashSet::new();
    let mut changed = true;
    while changed {
      changed = false;
      for t in seg.all("trace") {
        let ends = [t.child("from"), t.child("to")];
        let ends_junctions = ends.map(|e| e.and_then(|e| e.val("junction")));
        let attached = ends.iter().any(|e| at_pad(*e))
          || ends_junctions
            .iter()
            .flatten()
            .any(|j| junctions.contains(j));
        if attached && removed.insert(t.uuid()) {
          junctions.extend(ends_junctions.into_iter().flatten());
          changed = true;
        }
      }
    }
    if let Some(area) = area {
      let rs = Seg {
        node: seg.clone(),
        orig: true,
        removed: false,
        dirty: false,
      };
      for t in seg.all("trace") {
        let (Some(a), Some(b)) = (
          t.child("from").and_then(|e| router.end_pos(&rs, e)),
          t.child("to").and_then(|e| router.end_pos(&rs, e)),
        ) else {
          continue;
        };
        if segment_touches(a, b, 0.0, area) {
          removed.insert(t.uuid());
        }
      }
      for v in seg.all("via") {
        if v
          .point("position")
          .is_some_and(|p| segment_touches(p, p, 0.0, area))
        {
          vias += 1;
          remove.push(v.uuid().to_string());
        }
      }
    }
    traces += removed.len();
    remove.extend(removed.iter().map(|t| t.to_string()));
  }
  let mut planes = 0;
  if opt_bool(args, "planes")?.unwrap_or(false) {
    for p in root.all("plane") {
      if all || p.val("net").is_some_and(|n| nets.iter().any(|x| x == n)) {
        planes += 1;
        remove.push(p.uuid().to_string());
      }
    }
  }
  if remove.is_empty() {
    return Ok(Out::Json(
      json!({"removed": {"traces": 0, "vias": 0, "planes": 0}}),
    ));
  }
  board_edit(ctx, &board, &[], &[], &remove)?;
  Ok(Out::Json(
    json!({"removed": {"traces": traces, "vias": vias, "planes": planes}}),
  ))
}

/// Minimum clearances from the DRC settings of a board.
fn clearance_rules(root: &S) -> clearance::Rules {
  let drc = root.child("design_rule_check");
  let get =
    |key: &str, default: f64| drc.and_then(|d| d.num(key)).unwrap_or(default);
  clearance::Rules {
    copper: get("min_copper_copper_clearance", 0.2),
    board: get("min_copper_board_clearance", 0.3),
    npth: get("min_copper_npth_clearance", 0.25),
  }
}

/// The diameter of a via with automatic size, from the design rules.
fn auto_via_size(rules: Option<&S>, drill: f64) -> f64 {
  let ring = rules.and_then(|r| r.child("via_annular_ring"));
  let get =
    |key: &str, default: f64| ring.and_then(|r| r.num(key)).unwrap_or(default);
  let annular =
    (drill * get("ratio", 0.25)).clamp(get("min", 0.2), get("max", 2.0));
  drill + 2.0 * annular
}

/// The existing copper of a board (pads, traces and vias), for the
/// clearance check.
fn board_copper(
  root: &S,
  router: &Router,
  pads: &[J],
  rules: Option<&S>,
) -> Vec<Copper> {
  let mut out = Vec::new();
  for p in pads {
    let label = format!(
      "pad {}.{}",
      router
        .circuit
        .designator(p["device"].as_str().unwrap_or("")),
      p["name"].as_str().unwrap_or("")
    );
    for g in p["geometries"].as_array().into_iter().flatten() {
      let Some(layer) = g["layer"].as_str().filter(|l| l.ends_with("_cu"))
      else {
        continue;
      };
      for o in g["outlines"].as_array().into_iter().flatten() {
        let pts: Vec<[f64; 2]> =
          o.as_array().into_iter().flatten().map(util::pt).collect();
        out.push(Copper {
          shape: Shape::Poly(pts),
          layer: Some(layer.to_string()),
          net: p["net"].as_str().map(str::to_string),
          label: label.clone(),
        });
      }
    }
  }
  for seg in root.all("netsegment") {
    let net = seg.val("net").filter(|n| *n != "none").map(str::to_string);
    let rs = Seg {
      node: seg.clone(),
      orig: true,
      removed: false,
      dirty: false,
    };
    for t in seg.all("trace") {
      let (Some(a), Some(b)) = (
        t.child("from").and_then(|e| router.end_pos(&rs, e)),
        t.child("to").and_then(|e| router.end_pos(&rs, e)),
      ) else {
        continue;
      };
      out.push(Copper {
        shape: Shape::Seg {
          a,
          b,
          width: t.num("width").unwrap_or(0.2),
        },
        layer: t.val("layer").map(str::to_string),
        net: net.clone(),
        label: format!("trace {}", t.uuid()),
      });
    }
    for v in seg.all("via") {
      let Some(center) = v.point("position") else {
        continue;
      };
      let drill = v.num("drill").unwrap_or(0.3);
      out.push(Copper {
        shape: Shape::Circle {
          center,
          diameter: v
            .num("size")
            .unwrap_or_else(|| auto_via_size(rules, drill)),
        },
        layer: None,
        net: net.clone(),
        label: format!("via:{}", v.uuid()),
      });
    }
  }
  out
}

/// The non-plated holes of a board: board holes and footprint holes
/// (center, diameter). Slots are approximated by their first vertex.
fn board_holes(ctx: &Ctx, prj: &J, root: &S) -> Vec<([f64; 2], f64)> {
  let mut out: Vec<([f64; 2], f64)> = root
    .all("hole")
    .filter_map(|h| {
      let v = h.vertices();
      Some(([v.first()?[0], v.first()?[1]], h.num("diameter")?))
    })
    .collect();
  let mut cache: HashMap<String, Vec<([f64; 2], f64)>> = HashMap::new();
  for dev in root.all("device") {
    let (Some(lib_dev), Some(fpt)) =
      (dev.val("lib_device"), dev.val("lib_footprint"))
    else {
      continue;
    };
    let local = cache
      .entry(format!("{lib_dev}/{fpt}"))
      .or_insert_with(|| {
        (|| {
          let d = model::prj_lib_get(ctx, prj, "device", lib_dev).ok()?;
          let pkg =
            model::prj_lib_get(ctx, prj, "package", d.val("package")?).ok()?;
          let f = pkg.all("footprint").find(|f| f.uuid() == fpt)?;
          Some(
            f.all("hole")
              .filter_map(|h| {
                let v = h.vertices();
                Some(([v.first()?[0], v.first()?[1]], h.num("diameter")?))
              })
              .collect(),
          )
        })()
        .unwrap_or_default()
      })
      .clone();
    let pos = dev.point("position").unwrap_or([0.0, 0.0]);
    let (sin, cos) = dev.num("rotation").unwrap_or(0.0).to_radians().sin_cos();
    let flip = dev.flag("flip");
    for (p, d) in local {
      let x = if flip { -p[0] } else { p[0] };
      out.push((
        [pos[0] + x * cos - p[1] * sin, pos[1] + x * sin + p[1] * cos],
        d,
      ));
    }
  }
  out
}

/// Whether two boxes overlap.
fn overlaps(a: [[f64; 2]; 2], b: [[f64; 2]; 2]) -> bool {
  a[0][0] <= b[1][0]
    && b[0][0] <= a[1][0]
    && a[0][1] <= b[1][1]
    && b[0][1] <= a[1][1]
}

/// Normalize a box from two corners.
fn norm_box(a: [f64; 2], b: [f64; 2]) -> [[f64; 2]; 2] {
  [
    [a[0].min(b[0]), a[1].min(b[1])],
    [a[0].max(b[0]), a[1].max(b[1])],
  ]
}

/// Whether a line segment (with half width) touches a box.
fn segment_touches(
  a: [f64; 2],
  b: [f64; 2],
  hw: f64,
  bx: [[f64; 2]; 2],
) -> bool {
  let bx = [
    [bx[0][0] - hw, bx[0][1] - hw],
    [bx[1][0] + hw, bx[1][1] + hw],
  ];
  let inside = |p: [f64; 2]| {
    p[0] >= bx[0][0] && p[0] <= bx[1][0] && p[1] >= bx[0][1] && p[1] <= bx[1][1]
  };
  if inside(a) || inside(b) {
    return true;
  }
  // Sample along the segment (good enough for small boxes).
  let len = ((b[0] - a[0]).powi(2) + (b[1] - a[1]).powi(2)).sqrt();
  let step = ((bx[1][0] - bx[0][0]).min(bx[1][1] - bx[0][1]) / 2.0).max(0.01);
  let n = ((len / step).ceil() as usize).min(100_000);
  (1..n).any(|i| {
    let t = i as f64 / n as f64;
    inside([a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])])
  })
}

/// The `board_items` tool.
fn items(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  let board = prj.board(args)?;
  let circuit = Circuit::load(ctx, &prj.obj)?;
  let root = board_content(ctx, &board)?;
  let pads = model::pads(ctx, &board["obj"])?;
  let inner = inner_layers(&root);
  let area = match util::arr(args, "area")? {
    [] => None,
    [p0, p1] => {
      Some(norm_box(util::point(p0, "area")?, util::point(p1, "area")?))
    }
    _ => bail!("'area' must be two corners [[x1, y1], [x2, y2]]."),
  };
  let net_filter = match opt_str(args, "net")? {
    Some(n) => Some(
      circuit
        .net(n)
        .ok_or_else(|| ToolError(format!("No net '{n}' exists.")))?
        .uuid
        .clone(),
    ),
    None => None,
  };
  let layer_filter = opt_str(args, "layer")?.map(|l| any_layer(l, inner));
  let types: Vec<&str> = util::arr(args, "types")?
    .iter()
    .filter_map(J::as_str)
    .collect();
  let want = |t: &str| types.is_empty() || types.contains(&t);
  let limit = args["limit"].as_u64().unwrap_or(200) as usize;
  let in_area = |b: Option<[[f64; 2]; 2]>| match (area, b) {
    (Some(a), Some(b)) => overlaps(a, b),
    (Some(_), None) => false,
    (None, _) => true,
  };
  let net_ok =
    |n: Option<&str>| net_filter.as_deref().is_none_or(|f| n == Some(f));
  let layer_ok =
    |l: Option<&str>| layer_filter.as_deref().is_none_or(|f| l == Some(f));
  let net_name =
    |n: Option<&str>| n.and_then(|n| circuit.net_name(n)).map(str::to_string);
  let mut out: Vec<J> = Vec::new();
  // Copper per layer which blocks the area (other nets).
  let mut blocked: HashMap<String, Vec<String>> = HashMap::new();
  let mut block = |layer: &str, what: String, net: Option<&str>| {
    if area.is_some() && (net_filter.is_none() || net != net_filter.as_deref())
    {
      blocked.entry(layer.to_string()).or_default().push(what);
    }
  };
  let mut cy = Courtyards::new(ctx, &prj.obj);
  if want("device") {
    for d in root.all("device") {
      let b = cy.bbox(d, &pads);
      if in_area(b) && net_filter.is_none() {
        out.push(json!({
          "type": "device", "designator": circuit.designator(d.uuid()), "id": d.uuid(),
          "position": d.point("position"), "rotation": d.num("rotation"),
          "side": if d.flag("flip") { "bottom" } else { "top" }, "courtyard": rbox(b), "locked": d.flag("lock"),
        }));
      }
    }
  }
  for p in &pads {
    let net = p["net"].as_str();
    let r = format!(
      "{}.{}",
      circuit.designator(p["device"].as_str().unwrap_or("")),
      p["name"].as_str().unwrap_or("")
    );
    for g in p["geometries"].as_array().into_iter().flatten() {
      let layer = g["layer"].as_str().unwrap_or("");
      let gb = bbox(
        g["outlines"]
          .as_array()
          .into_iter()
          .flatten()
          .flat_map(|o| o.as_array().cloned().unwrap_or_default())
          .map(|v| util::pt(&v)),
      );
      if area.is_some() && in_area(gb) && layer.ends_with("_cu") {
        block(layer, format!("pad {r}"), net);
      }
    }
    let layers: Vec<&str> = p["geometries"]
      .as_array()
      .into_iter()
      .flatten()
      .filter_map(|g| g["layer"].as_str())
      .collect();
    let pb = bbox(
      p["geometries"]
        .as_array()
        .into_iter()
        .flatten()
        .flat_map(|g| g["outlines"].as_array().cloned().unwrap_or_default())
        .flat_map(|o| o.as_array().cloned().unwrap_or_default())
        .map(|v| util::pt(&v)),
    );
    // Pads only if asked for explicitly or filtered (there are many).
    if want("pad")
      && (area.is_some() || net_filter.is_some() || types.contains(&"pad"))
      && in_area(pb)
      && net_ok(net)
      && layer_filter.as_deref().is_none_or(|f| layers.contains(&f))
    {
      out.push(json!({"type": "pad", "id": r, "position": util::pt(&p["position"]), "net": net_name(net), "layers": layers}));
    }
  }
  let pos_of = |seg: &S, end: Option<&S>| -> Option<[f64; 2]> {
    let end = end?;
    if let Some(dev) = end.val("device") {
      let pad = end.val("pad")?;
      return pads
        .iter()
        .find(|p| p["device"] == dev && p["uuid"] == pad)
        .map(|p| util::pt(&p["position"]));
    }
    let uuid = end.val("junction").or(end.val("via"))?;
    seg
      .children()
      .iter()
      .find(|c| c.uuid() == uuid)
      .and_then(|c| c.point("position"))
  };
  let end_name = |end: Option<&S>| -> J {
    match end {
      Some(e) if e.child("device").is_some() => {
        let dev = e.val("device").unwrap_or("");
        let pad = pads.iter().find(|p| {
          p["device"] == dev && p["uuid"] == e.val("pad").unwrap_or("")
        });
        json!(format!(
          "{}.{}",
          circuit.designator(dev),
          pad.and_then(|p| p["name"].as_str()).unwrap_or("?")
        ))
      }
      Some(e) => json!(e.children().first().map(|c| format!(
        "{}:{}",
        c.name(),
        c.uuid()
      ))),
      None => J::Null,
    }
  };
  for seg in root.all("netsegment") {
    let net = seg.val("net").filter(|n| *n != "none");
    for v in seg.all("via") {
      let p = v.point("position").unwrap_or([0.0, 0.0]);
      let r = v.num("drill").unwrap_or(0.3);
      let b = Some([[p[0] - r, p[1] - r], [p[0] + r, p[1] + r]]);
      if area.is_some() && in_area(b) {
        for l in std::iter::once("top_cu".to_string())
          .chain((1..=inner).map(|i| format!("in{i}_cu")))
          .chain(std::iter::once("bot_cu".to_string()))
        {
          block(&l, "via".into(), net);
        }
      }
      if want("via")
        && in_area(b)
        && net_ok(net)
        && layer_filter.as_deref().is_none_or(|f| f.ends_with("_cu"))
      {
        out.push(json!({"type": "via", "id": format!("via:{}", v.uuid()), "position": p, "net": net_name(net), "drill": v.num("drill"), "size": v.val("size")}));
      }
    }
    for t in seg.all("trace") {
      let (Some(a), Some(b)) =
        (pos_of(seg, t.child("from")), pos_of(seg, t.child("to")))
      else {
        continue;
      };
      let layer = t.val("layer").unwrap_or("");
      let w = t.num("width").unwrap_or(0.0);
      let touches = area.is_none_or(|bx| segment_touches(a, b, w / 2.0, bx));
      if area.is_some() && touches {
        block(
          layer,
          format!("trace of net {}", net_name(net).unwrap_or_default()),
          net,
        );
      }
      if want("trace") && touches && net_ok(net) && layer_ok(Some(layer)) {
        out.push(json!({
          "type": "trace", "id": t.uuid(), "net": net_name(net), "layer": layer, "width": w,
          "from": a, "to": b, "from_anchor": end_name(t.child("from")), "to_anchor": end_name(t.child("to")),
        }));
      }
    }
  }
  let vbox = |n: &S| bbox(n.vertices().into_iter().map(|v| [v[0], v[1]]));
  for (ty, name) in [
    ("plane", "plane"),
    ("zone", "zone"),
    ("polygon", "polygon"),
    ("text", "stroke_text"),
    ("hole", "hole"),
  ] {
    if !want(ty) {
      continue;
    }
    for item in root.all(name) {
      let layer = item.val("layer");
      let mut b = vbox(item);
      if name == "stroke_text" {
        b = super::schlayout::text_box(item, "", "");
      }
      if name == "hole" {
        let d = item.num("diameter").unwrap_or(0.0) / 2.0;
        b = b.map(|b| [[b[0][0] - d, b[0][1] - d], [b[1][0] + d, b[1][1] + d]]);
      }
      let net = item.val("net");
      if !in_area(b)
        || !(net_filter.is_none() || (name == "plane" && net_ok(net)))
        || !layer_ok(layer) && layer_filter.is_some()
      {
        continue;
      }
      let mut j = json!({"type": ty, "id": item.uuid(), "bbox": rbox(b)});
      if let Some(l) = layer {
        j["layer"] = json!(l);
      }
      match name {
        "plane" => {
          j["net"] = json!(net_name(net));
          j["priority"] = json!(item.num("priority"));
        }
        "zone" => {
          j["rules"] =
            json!(["no_copper", "no_planes", "no_exposure", "no_devices"]
              .iter()
              .filter(|r| item.flag(r))
              .collect::<Vec<_>>());
          if layer.is_none() {
            j["layers"] = json!(["top", "inner", "bottom"]
              .iter()
              .filter(|r| item.flag(r))
              .collect::<Vec<_>>());
          }
        }
        "stroke_text" => {
          j["text"] = json!(item.val("value"));
          j["position"] = json!(item.point("position"));
        }
        "hole" => j["diameter"] = json!(item.num("diameter")),
        _ => {}
      }
      out.push(j);
    }
  }
  // Device texts (name/value) only if asked for explicitly or in an area
  // (there are many).
  if want("text")
    && (area.is_some() || types.contains(&"text"))
    && net_filter.is_none()
  {
    for d in root.all("device") {
      let des = circuit.designator(d.uuid());
      let value = comp_value(&circuit, des);
      for t in d.all("stroke_text") {
        let b = super::schlayout::text_box(t, des, &value);
        if in_area(b) && layer_ok(t.val("layer")) {
          out.push(json!({"type": "device_text", "device": des, "id": t.uuid(), "layer": t.val("layer"), "text": t.val("value"), "position": t.point("position"), "bbox": rbox(b)}));
        }
      }
    }
  }
  let total = out.len();
  out.truncate(limit);
  let mut result = json!({"items": out});
  if total > limit {
    result["truncated"] = json!(format!(
      "{total} items, only {limit} shown; use a smaller area or filters"
    ));
  }
  if let Some(a) = area {
    let mut free = Map::new();
    let layers: Vec<String> = std::iter::once("top_cu".to_string())
      .chain((1..=inner).map(|i| format!("in{i}_cu")))
      .chain(std::iter::once("bot_cu".to_string()))
      .collect();
    for l in layers {
      let blockers = blocked.get(&l).cloned().unwrap_or_default();
      free.insert(
        l,
        if blockers.is_empty() {
          json!(true)
        } else {
          json!(blockers.into_iter().take(5).collect::<Vec<_>>())
        },
      );
    }
    result["free"] = J::Object(free);
    let outline = outline_bbox(&root);
    let in_cutout = root
      .all("polygon")
      .filter(|p| p.val("layer") == Some("brd_cutouts"))
      .any(|p| vbox(p).is_some_and(|b| overlaps(a, b)));
    result["within_board"] = json!(
      outline.is_some_and(|o| a[0][0] >= o[0][0]
        && a[0][1] >= o[0][1]
        && a[1][0] <= o[1][0]
        && a[1][1] <= o[1][1])
        && !in_cutout
    );
  }
  Ok(Out::Json(result))
}

/// The `board_status` tool.
fn status(ctx: &Ctx, args: &J) -> R<Out> {
  let prj: Project = model::project(ctx, args)?;
  let board = prj.board(args)?;
  let circuit = Circuit::load(ctx, &prj.obj)?;
  let root = board_content(ctx, &board)?;
  let unplaced_comps = circuit
    .comps
    .iter()
    .filter(|c| !root.all("device").any(|d| d.uuid() == c.uuid))
    .collect();
  let mut unplaced: Vec<J> =
    model::without_schematic_only(ctx, &prj.obj, unplaced_comps)
      .iter()
      .map(|c| json!({"designator": c.name, "has_device": c.device.is_some()}))
      .collect();
  unplaced.sort_by_key(|a| natural_key(a["designator"].as_str().unwrap_or("")));
  let r = ctx.rpc("~BoardEditor/get_airwires", json!({"obj": board["obj"]}))?;
  let pads = model::pads(ctx, &board["obj"])?;
  // The device pad at an air wire end, if any.
  let pad_at = |p: [f64; 2]| {
    pads.iter().find(|x| {
      let q = util::pt(&x["position"]);
      !x["device"].is_null()
        && (q[0] - p[0]).abs() < TOL
        && (q[1] - p[1]).abs() < TOL
    })
  };
  let pad_ref = |pad: &J| {
    format!(
      "{}.{}",
      circuit.designator(pad["device"].as_str().unwrap_or("")),
      pad["name"].as_str().unwrap_or("")
    )
  };
  let mut by_net: HashMap<String, Vec<J>> = HashMap::new();
  let mut same_part = Vec::new();
  let wires = r["airwires"].as_array().cloned().unwrap_or_default();
  for w in &wires {
    let name = w["net"]
      .as_str()
      .and_then(|n| circuit.net_name(n))
      .unwrap_or("?")
      .to_string();
    let (from, to) = (util::pt(&w["from"]), util::pt(&w["to"]));
    let (pf, pt) = (pad_at(from), pad_at(to));
    // Pad references where possible (usable as board_route ends).
    let end = |pos: [f64; 2], pad: Option<&J>| match pad {
      Some(p) => json!(pad_ref(p)),
      None => json!(pos),
    };
    if let (Some(a), Some(b)) = (pf, pt) {
      if a["device"] == b["device"] {
        same_part.push(json!(format!("{} - {}", pad_ref(a), pad_ref(b))));
      }
    }
    by_net
      .entry(name)
      .or_default()
      .push(json!([end(from, pf), end(to, pt)]));
  }
  let mut nets: Vec<J> = by_net
    .into_iter()
    .map(|(net, list)| json!({"net": net, "count": list.len(), "examples": list.into_iter().take(3).collect::<Vec<_>>()}))
    .collect();
  nets.sort_by(|a, b| a["net"].as_str().cmp(&b["net"].as_str()));
  let mut result = json!({
    "board": board["name"], "placed_devices": root.all("device").count(),
    "unplaced_parts": unplaced, "airwires_total": wires.len(), "airwires_by_net": nets,
    "complete": unplaced.is_empty() && wires.is_empty(),
  });
  if !same_part.is_empty() {
    result["same_part_airwires"] = json!(same_part);
    result["same_part_note"] = json!(
      "Pads of the same signal of one part (e.g. the 4 pads of a tactile switch) \
       are not connected inside the part for LibrePCB: route traces between them too."
    );
  }
  Ok(Out::Json(result))
}

/// The unapproved errors (and warnings) of a rule check, as messages.
fn blocking_messages(r: &J, what: &str, warnings: bool) -> Vec<String> {
  r["messages"]
    .as_array()
    .into_iter()
    .flatten()
    .filter(|m| m["approved"] != json!(true))
    .filter(|m| {
      m["severity"] == json!("error")
        || (warnings && m["severity"] == json!("warning"))
    })
    .map(|m| {
      format!(
        "{what} {}: {}",
        m["severity"].as_str().unwrap_or(""),
        m["message"].as_str().unwrap_or("")
      )
    })
    .collect()
}

/// The `board_order` tool.
fn order(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  if prj.boards().len() > 1 && args.get("board").is_none() {
    bail!(
      "The project has several boards: pass 'board' (ask the user which one)."
    );
  }
  let board = prj.board(args)?;
  if prj.details["dirty"] == json!(true) {
    bail!(
      "The project has unsaved changes, but the saved state is uploaded: \
       project_save first."
    );
  }
  let warnings = !opt_bool(args, "ignore_warnings")?.unwrap_or(false);
  let erc = ctx.rpc("~RuleCheck/run", json!({"obj": prj.obj}))?;
  let drc = ctx.rpc("~RuleCheck/run", json!({"obj": board["obj"]}))?;
  let mut issues = blocking_messages(&erc, "ERC", warnings);
  issues.extend(blocking_messages(&drc, "DRC", warnings));
  if !issues.is_empty() {
    let n = issues.len();
    issues.truncate(10);
    bail!(
      "Not ordered, the design has {n} unapproved issue(s): {}{} Fix them \
       (run_checks 'erc'/'drc' for details). Issues which are acceptable \
       can be approved (run_checks 'approve'), or warnings ignored with \
       'ignore_warnings', if the user agrees.",
      issues.join("; "),
      if n > 10 { "; ..." } else { "." }
    );
  }
  let open_browser = opt_bool(args, "open_browser")?.unwrap_or(true);
  let r = ctx.rpc(
    "~BoardEditor/order",
    json!({"obj": board["obj"], "open_browser": open_browser}),
  )?;
  let note = if open_browser {
    "Uploaded. The order page was opened in the web browser: the user \
     continues there (manufacturer, options, payment). Nothing is ordered yet."
  } else {
    "Uploaded. Give the user the URL to continue the order in the web \
     browser (manufacturer, options, payment). Nothing is ordered yet."
  };
  Ok(Out::Json(json!({
    "board": board["name"], "url": r["redirect_url"], "note": note,
  })))
}

/// Whether a segment from `a` to `b` is horizontal, vertical or diagonal
/// (45 degrees).
fn octilinear(a: [f64; 2], b: [f64; 2]) -> bool {
  let (dx, dy) = ((b[0] - a[0]).abs(), (b[1] - a[1]).abs());
  dx < 1e-4 || dy < 1e-4 || (dx - dy).abs() < 1e-4
}

/// Guideline warnings for a board: devices off the grid, traces not at
/// 0/45/90 degrees, silkscreen texts hidden under packages, outside the
/// board or upside-down.
pub(super) fn lint(ctx: &Ctx, prj: &Project, board: &J) -> R<Vec<String>> {
  let circuit = Circuit::load(ctx, &prj.obj)?;
  let root = board_content(ctx, board)?;
  let pads = model::pads(ctx, &board["obj"])?;
  let grid = board_grid(&root);
  let r =
    |v: [f64; 2]| format!("[{}, {}]", util::round(v[0]), util::round(v[1]));
  let mut out = Vec::new();
  // Grid.
  let off: Vec<String> = root
    .all("device")
    .filter_map(|d| {
      let p = d.point("position")?;
      (!(util::on_grid_of(p[0], grid) && util::on_grid_of(p[1], grid)))
        .then(|| format!("{} {}", circuit.designator(d.uuid()), r(p)))
    })
    .collect();
  if !off.is_empty() {
    out.push(format!(
      "Devices not on the board grid ({grid} mm): {}. Place devices on the grid \
       (board_place snaps automatically) unless intended as exception.",
      off.join(", ")
    ));
  }
  // Trace angles.
  let pos_of = |seg: &S, end: Option<&S>| -> Option<[f64; 2]> {
    let end = end?;
    if let Some(dev) = end.val("device") {
      let pad = end.val("pad")?;
      return pads
        .iter()
        .find(|p| p["device"] == dev && p["uuid"] == pad)
        .map(|p| util::pt(&p["position"]));
    }
    let uuid = end.val("junction").or(end.val("via"))?;
    seg
      .children()
      .iter()
      .find(|c| c.uuid() == uuid)
      .and_then(|c| c.point("position"))
  };
  let mut odd = Vec::new();
  for seg in root.all("netsegment") {
    let net = circuit.net_name(seg.val("net").unwrap_or("")).unwrap_or("");
    for t in seg.all("trace") {
      if let (Some(a), Some(b)) =
        (pos_of(seg, t.child("from")), pos_of(seg, t.child("to")))
      {
        if !octilinear(a, b) {
          odd.push(format!("{net} {} -> {}", r(a), r(b)));
        }
      }
    }
  }
  if !odd.is_empty() {
    let n = odd.len();
    odd.truncate(8);
    out.push(format!(
      "{n} trace(s) not at 0/45/90 degrees: {}{}. Re-route them with corner points \
       (board_unroute + board_route).",
      odd.join("; "),
      if n > 8 { "; ..." } else { "" }
    ));
  }
  // Silkscreen texts.
  let layers = |key: &str| -> Vec<String> {
    root
      .child(key)
      .map(|l| {
        l.children()
          .iter()
          .filter_map(S::atom)
          .map(str::to_string)
          .collect()
      })
      .unwrap_or_default()
  };
  let top = layers("silkscreen_layers_top");
  let bot = layers("silkscreen_layers_bot");
  let mut cy = Courtyards::new(ctx, &prj.obj);
  let outlines: Vec<(&S, bool, Option<BBox>)> = root
    .all("device")
    .map(|d| (d, d.flag("flip"), cy.outline(d)))
    .collect();
  let board_box = outline_bbox(&root);
  let mut texts: Vec<(&S, String)> = Vec::new();
  for d in root.all("device") {
    let des = circuit.designator(d.uuid()).to_string();
    texts.extend(d.all("stroke_text").map(|t| (t, des.clone())));
  }
  texts.extend(root.all("stroke_text").map(|t| (t, String::new())));
  for (t, des) in texts {
    let layer = t.val("layer").unwrap_or("");
    let bottom = bot.iter().any(|l| l == layer);
    if !bottom && !top.iter().any(|l| l == layer) {
      continue;
    }
    let value = comp_value(&circuit, &des);
    let Some(tb) = super::schlayout::text_box(t, &des, &value) else {
      continue;
    };
    let text = t
      .val("value")
      .unwrap_or("")
      .replace("{{NAME}}", &des)
      .replace("{{VALUE}}", &value);
    let what = if des.is_empty() {
      format!("Silkscreen text '{text}' at {}", r(tb[0]))
    } else {
      format!("Silkscreen text '{text}' of {des}")
    };
    for (d, flip, ob) in &outlines {
      if *flip == bottom && ob.is_some_and(|ob| overlaps_strictly(tb, ob)) {
        out.push(format!(
          "{what} lies over the package outline of {} (not visible after \
           assembly): move it (board_place 'texts').",
          circuit.designator(d.uuid())
        ));
      }
    }
    if let Some(o) = board_box {
      if tb[0][0] < o[0][0]
        || tb[0][1] < o[0][1]
        || tb[1][0] > o[1][0]
        || tb[1][1] > o[1][1]
      {
        out.push(format!("{what} is outside of the board outline: move it."));
      }
    }
    let rot = t.num("rotation").unwrap_or(0.0).rem_euclid(360.0);
    let rot = if bottom {
      (360.0 - rot).rem_euclid(360.0)
    } else {
      rot
    };
    if !t.flag("auto_rotate") && rot > 90.5 && rot < 270.5 {
      out.push(format!(
        "{what} is upside-down (rotation {rot}): rotate it by 180 degrees."
      ));
    }
  }
  Ok(out)
}

/// The value text of a part (attributes are not substituted, only for the
/// approximate text size).
fn comp_value(circuit: &Circuit, des: &str) -> String {
  circuit
    .comps
    .iter()
    .find(|c| c.name == des)
    .map(|c| c.value.clone())
    .unwrap_or_default()
}
