//! Layout checks for schematics: the approximate area of each symbol
//! (graphics, pins and its name/value texts) to warn about overlapping
//! symbols and symbols outside of the schematic frame.

use std::collections::HashMap;

use serde_json::{json, Value as J};

use super::library::bbox;
use crate::ctx::Ctx;
use crate::model::{self, content, Circuit};
use crate::sexpr::S;
use crate::util::{self, R};

/// A box (min and max corner).
type BBox = [[f64; 2]; 2];

/// Symbols at least this large are considered schematic frames.
const FRAME_MIN_SIZE: f64 = 100.0;

/// The area of a symbol on a sheet.
pub struct SymBox {
  /// Symbol instance UUID.
  pub uuid: String,
  /// Symbol name, e.g. "U1A".
  pub name: String,
  /// The area (graphics, pins and texts).
  pub bbox: BBox,
  /// The area of the graphics without pins and texts (if any).
  pub body: Option<BBox>,
  /// Whether it is a schematic frame.
  pub frame: bool,
}

/// The local points of a library symbol: graphics and pins.
fn symbol_points(sym: &S) -> (Vec<[f64; 2]>, Vec<[f64; 2]>) {
  let mut pts = Vec::new();
  for p in sym.all("polygon") {
    pts.extend(p.vertices().into_iter().map(|v| [v[0], v[1]]));
  }
  for c in sym.all("circle") {
    if let Some(p) = c.point("position") {
      let r = c.num("diameter").unwrap_or(0.0) / 2.0;
      pts.push([p[0] - r, p[1] - r]);
      pts.push([p[0] + r, p[1] + r]);
    }
  }
  let mut pins = Vec::new();
  for pin in sym.all("pin") {
    if let Some(p) = pin.point("position") {
      let len = pin.num("length").unwrap_or(0.0);
      let (sin, cos) =
        pin.num("rotation").unwrap_or(0.0).to_radians().sin_cos();
      pins.push(p);
      pins.push([p[0] + len * cos, p[1] + len * sin]);
    }
  }
  (pts, pins)
}

/// The approximate box of a text (stroke font, ~0.7 * height per char).
pub fn text_box(t: &S, name: &str, value: &str) -> Option<BBox> {
  let p = t.point("position")?;
  let h = t.num("height").unwrap_or(2.5);
  let text = t
    .val("value")
    .unwrap_or("")
    .replace("{{NAME}}", name)
    .replace("{{VALUE}}", value);
  if text.is_empty() {
    return None;
  }
  let w = 0.7 * h * text.chars().count() as f64;
  let align: Vec<&str> = t
    .child("align")
    .map(|a| a.children().iter().filter_map(S::atom).collect())
    .unwrap_or_default();
  let (hor, ver) = (
    align.first().copied().unwrap_or("left"),
    align.get(1).copied().unwrap_or("bottom"),
  );
  let x0 = match hor {
    "right" => -w,
    "center" => -w / 2.0,
    _ => 0.0,
  };
  // Mirrored texts (bottom side of boards) extend to the other side.
  let x0 = if t.flag("mirror") { -x0 - w } else { x0 };
  let y0 = match ver {
    "top" => -h,
    "center" => -h / 2.0,
    _ => 0.0,
  };
  let rot = t.num("rotation").unwrap_or(0.0).rem_euclid(180.0);
  let (dx, dy) = if (rot - 90.0).abs() < 1.0 {
    ([-y0 - h, -y0], [x0, x0 + w])
  } else {
    ([x0, x0 + w], [y0, y0 + h])
  };
  Some([[p[0] + dx[0], p[1] + dy[0]], [p[0] + dx[1], p[1] + dy[1]]])
}

/// The areas of all symbols of a schematic sheet.
pub fn symbol_boxes(ctx: &Ctx, prj: &J, sheet: &J) -> R<Vec<SymBox>> {
  let circuit = Circuit::load(ctx, prj)?;
  let symbols = model::symbols(ctx, sheet)?;
  let root = content(&ctx.rpc("~SchematicEditor/get", json!({"obj": sheet}))?)?;
  let mut lib_cache: HashMap<String, Option<(Vec<_>, Vec<_>)>> = HashMap::new();
  let mut out = Vec::new();
  for s in &symbols {
    let uuid = s["uuid"].as_str().unwrap_or("");
    let comp_uuid = s["component"].as_str().unwrap_or("");
    let gate = s["gate"].as_str().unwrap_or("");
    let Some(comp) = circuit.comp_by_uuid(comp_uuid) else {
      continue;
    };
    let key = format!("{}/{gate}", comp.lib_component);
    let (graphics, pins) = lib_cache
      .entry(key)
      .or_insert_with(|| {
        let cmp =
          model::prj_lib_get(ctx, prj, "component", &comp.lib_component)
            .ok()?;
        let sym_uuid = cmp
          .all("variant")
          .flat_map(|v| v.all("gate"))
          .find(|g| g.uuid() == gate)?
          .val("symbol")?
          .to_string();
        let sym = model::prj_lib_get(ctx, prj, "symbol", &sym_uuid).ok()?;
        Some(symbol_points(&sym))
      })
      .clone()
      .unwrap_or_default();
    let pos = util::pt(&s["position"]);
    let (sin, cos) = util::deg(&s["rotation"]).to_radians().sin_cos();
    let mirror = s["mirror"] == json!(true);
    let map = |p: &[f64; 2]| {
      let x = if mirror { -p[0] } else { p[0] };
      [pos[0] + x * cos - p[1] * sin, pos[1] + x * sin + p[1] * cos]
    };
    let body = bbox(graphics.iter().map(map));
    let Some(mut b) = bbox(graphics.iter().chain(&pins).map(map)) else {
      continue;
    };
    let frame = b[1][0] - b[0][0] >= FRAME_MIN_SIZE
      && b[1][1] - b[0][1] >= FRAME_MIN_SIZE;
    if !frame {
      let name = s["name"].as_str().unwrap_or("");
      let value = s["value"].as_str().unwrap_or("");
      if let Some(node) = root.all("symbol").find(|n| n.uuid() == uuid) {
        for t in node.all("text") {
          if let Some(tb) = text_box(t, name, value) {
            b = [
              [b[0][0].min(tb[0][0]), b[0][1].min(tb[0][1])],
              [b[1][0].max(tb[1][0]), b[1][1].max(tb[1][1])],
            ];
          }
        }
      }
    }
    out.push(SymBox {
      uuid: uuid.to_string(),
      name: s["name"].as_str().unwrap_or("").to_string(),
      bbox: b,
      body,
      frame,
    });
  }
  Ok(out)
}

/// Whether two boxes overlap by more than a small tolerance.
pub fn overlap(a: BBox, b: BBox) -> bool {
  const TOL: f64 = 0.3;
  a[0][0] < b[1][0] - TOL
    && b[0][0] < a[1][0] - TOL
    && a[0][1] < b[1][1] - TOL
    && b[0][1] < a[1][1] - TOL
}

/// Warnings for the given symbols (by UUID): overlapping other symbols,
/// outside of the frame or overlapping its title block (the bottom right
/// area of LibrePCB frames, up to 15 mm high).
pub fn warnings(boxes: &[SymBox], uuids: &[String]) -> Vec<String> {
  let mut out = Vec::new();
  let frame = boxes.iter().find(|b| b.frame);
  for b in boxes.iter().filter(|b| uuids.contains(&b.uuid) && !b.frame) {
    let r = |x: [[f64; 2]; 2]| json!(x.map(|p| p.map(util::round))).to_string();
    for o in boxes.iter().filter(|o| o.uuid != b.uuid && !o.frame) {
      if overlap(b.bbox, o.bbox) {
        out.push(format!(
          "{} {} (with texts) overlaps {} {}; move it.",
          b.name,
          r(b.bbox),
          o.name,
          r(o.bbox)
        ));
      }
    }
    if let Some(f) = frame {
      let fb = f.bbox;
      let inside = b.bbox[0][0] >= fb[0][0]
        && b.bbox[0][1] >= fb[0][1]
        && b.bbox[1][0] <= fb[1][0]
        && b.bbox[1][1] <= fb[1][1];
      let title_block =
        [[fb[1][0] - 117.0, fb[0][1]], [fb[1][0], fb[0][1] + 15.0]];
      if !inside {
        out.push(format!(
          "{} {} is not inside the schematic frame {}.",
          b.name,
          r(b.bbox),
          r(fb)
        ));
      } else if overlap(b.bbox, title_block) {
        out.push(format!(
          "{} {} overlaps the title block of the frame {}.",
          b.name,
          r(b.bbox),
          r(title_block)
        ));
      }
    }
  }
  out
}
