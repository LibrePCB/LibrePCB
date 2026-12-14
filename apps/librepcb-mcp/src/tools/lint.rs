//! Guideline checks ("lint"): conventions which are not covered by the
//! rule checks of LibrePCB (net label usage, grid, trace angles, silkscreen
//! visibility, symbol texts). Reported as warnings by `run_checks` and
//! some modifying tools.

use std::collections::{HashMap, HashSet};

use serde_json::{json, Value as J};

use super::schematic::{label_width, supply_component};
use super::schlayout;
use crate::ctx::Ctx;
use crate::model::{self, content, Circuit, Project};
use crate::sexpr::S;
use crate::util::{self, R};

/// The library components (UUIDs) of the project which force a net name
/// (supply symbols like GND or VCC).
fn forced_components(ctx: &Ctx, prj: &Project, root: &S) -> HashSet<String> {
  let mut forced: HashMap<String, bool> = HashMap::new();
  for c in root.all("component") {
    let lib = c.val("lib_component").unwrap_or("").to_string();
    forced.entry(lib.clone()).or_insert_with(|| {
      model::prj_lib_get(ctx, &prj.obj, "component", &lib).is_ok_and(|l| {
        l.all("signal")
          .any(|s| s.val("forced_net").is_some_and(|n| !n.is_empty()))
      })
    });
  }
  forced.into_iter().filter(|x| x.1).map(|x| x.0).collect()
}

/// The circuit of a project as S-expression.
fn circuit_root(ctx: &Ctx, prj: &Project) -> R<S> {
  content(&ctx.rpc("ProjectEditor/get_circuit", json!({"obj": prj.obj}))?)
}

/// The nets which are connected to a symbol forcing the net name (supply
/// symbols like GND or VCC).
fn supply_nets(ctx: &Ctx, prj: &Project) -> R<HashSet<String>> {
  let root = circuit_root(ctx, prj)?;
  let forced = forced_components(ctx, prj, &root);
  Ok(
    root
      .all("component")
      .filter(|c| forced.contains(c.val("lib_component").unwrap_or("")))
      .flat_map(|c| c.all("signal").filter_map(|s| s.val("net")))
      .filter(|n| *n != "none")
      .map(str::to_string)
      .collect(),
  )
}

/// The nets whose name is visible in the schematics: with a net label or a
/// supply symbol.
fn shown_nets(ctx: &Ctx, prj: &Project) -> R<HashSet<String>> {
  let mut nets = supply_nets(ctx, prj)?;
  for sheet in prj.sheets() {
    let root =
      content(&ctx.rpc("SchematicEditor/get", json!({"obj": sheet["obj"]}))?)?;
    for seg in root.all("netsegment") {
      if seg.all("label").next().is_some() {
        nets.extend(seg.val("net").map(str::to_string));
      }
    }
  }
  Ok(nets)
}

/// Whether the name of a net is visible in the schematics (net label or
/// supply symbol).
pub fn net_shown(ctx: &Ctx, prj: &Project, net: &str) -> R<bool> {
  Ok(shown_nets(ctx, prj)?.contains(net))
}

/// Format a point for messages.
fn p(v: [f64; 2]) -> String {
  format!("[{}, {}]", util::round(v[0]), util::round(v[1]))
}

/// Warnings for the net labels and supply symbols of a sheet: vertical
/// labels, labels of supply nets, labels and supply symbols overlapping
/// symbols.
pub fn label_warnings(ctx: &Ctx, prj: &Project, sheet: &J) -> R<Vec<String>> {
  let circuit = Circuit::load(ctx, &prj.obj)?;
  let root = content(&ctx.rpc("SchematicEditor/get", json!({"obj": sheet}))?)?;
  let boxes = schlayout::symbol_boxes(ctx, &prj.obj, sheet).unwrap_or_default();
  let supply = supply_nets(ctx, prj)?;
  let mut out = Vec::new();
  for seg in root.all("netsegment") {
    let net = seg.val("net").unwrap_or("");
    let name = circuit.net_name(net).unwrap_or("");
    for l in seg.all("label") {
      let pos = l.point("position").unwrap_or([0.0, 0.0]);
      let rot = l.num("rotation").unwrap_or(0.0).rem_euclid(180.0);
      let mirror = l.flag("mirror");
      if supply.contains(net) || supply_component(name).is_some() {
        out.push(format!(
          "Net label '{name}' at {}: supply nets use supply symbols only \
           (schematic_connect style 'supply'), remove the label.",
          p(pos)
        ));
      }
      let (w, h) = (label_width(name), 1.8);
      let b = if (rot - 90.0).abs() < 1.0 {
        out.push(format!(
          "Net label '{name}' at {} is vertical: labels should be horizontal \
           (schematic_connect adds a horizontal wire for them).",
          p(pos)
        ));
        let (y0, y1) = if mirror { (-w, 0.0) } else { (0.0, w) };
        [[pos[0] - h, pos[1] + y0], [pos[0], pos[1] + y1]]
      } else {
        let (x0, x1) = if mirror { (-w, 0.0) } else { (0.0, w) };
        [[pos[0] + x0, pos[1]], [pos[0] + x1, pos[1] + h]]
      };
      for s in boxes.iter().filter(|s| !s.frame) {
        if schlayout::overlap(b, s.bbox) {
          out.push(format!(
            "Net label '{name}' at {} overlaps {} (with its texts): move the \
             part, or the label along its wire.",
            p(pos),
            s.name
          ));
        }
      }
    }
  }
  // Overlapping supply symbols (e.g. at neighbouring pins).
  let croot = circuit_root(ctx, prj)?;
  let forced = forced_components(ctx, prj, &croot);
  let supply_symbols: Vec<String> = model::symbols(ctx, sheet)?
    .iter()
    .filter(|s| {
      circuit
        .comp_by_uuid(s["component"].as_str().unwrap_or(""))
        .is_some_and(|c| forced.contains(&c.lib_component))
    })
    .filter_map(|s| s["uuid"].as_str().map(str::to_string))
    .collect();
  for sb in boxes.iter().filter(|b| supply_symbols.contains(&b.uuid)) {
    for ob in boxes.iter().filter(|o| !o.frame && o.uuid != sb.uuid) {
      let both = supply_symbols.contains(&ob.uuid);
      if (!both || sb.uuid < ob.uuid) && schlayout::overlap(sb.bbox, ob.bbox) {
        out.push(format!(
          "Supply symbol {} overlaps {}: place the parts so it fits (accept \
           only a slight, unavoidable overlap).",
          sb.name, ob.name
        ));
      }
    }
  }
  out.dedup();
  Ok(out)
}

/// Guideline warnings for the schematics of a project.
pub fn schematic(ctx: &Ctx, prj: &Project) -> R<Vec<String>> {
  let mut out = Vec::new();
  for sheet in prj.sheets() {
    let prefix = if prj.sheets().len() > 1 {
      format!("Sheet '{}': ", sheet["name"].as_str().unwrap_or(""))
    } else {
      String::new()
    };
    out.extend(
      label_warnings(ctx, prj, &sheet["obj"])?
        .into_iter()
        .map(|w| format!("{prefix}{w}")),
    );
  }
  let shown = shown_nets(ctx, prj)?;
  let circuit = Circuit::load(ctx, &prj.obj)?;
  for n in circuit
    .nets
    .iter()
    .filter(|n| !n.auto && !shown.contains(&n.uuid))
  {
    out.push(format!(
      "Net '{}' has a manual name but no net label or supply symbol, so the \
       name is not visible: add a label (schematic_connect style 'label' at \
       one pin) or give it an automatic name (net_rename with new_name '').",
      n.name
    ));
  }
  Ok(out)
}

/// Guideline warnings for an open library element: the name/value texts of
/// rectangular symbols on the body corners.
pub fn library(ctx: &Ctx, editor: &J) -> R<Vec<String>> {
  let data =
    content(&ctx.rpc("LibraryElementEditor/get", json!({"obj": editor}))?)?;
  let mut out = Vec::new();
  if data.name() != "librepcb_symbol" {
    return Ok(out);
  }
  let outlines: Vec<&S> = data
    .all("polygon")
    .filter(|p| p.val("layer") == Some("sym_outlines"))
    .collect();
  let [body] = outlines.as_slice() else {
    return Ok(out);
  };
  let v = body.vertices();
  let xs: HashSet<i64> =
    v.iter().map(|v| (v[0] * 1e4).round() as i64).collect();
  let ys: HashSet<i64> =
    v.iter().map(|v| (v[1] * 1e4).round() as i64).collect();
  if xs.len() != 2 || ys.len() != 2 {
    return Ok(out); // not a rectangle
  }
  let x0 = v.iter().map(|v| v[0]).fold(f64::MAX, f64::min);
  let y0 = v.iter().map(|v| v[1]).fold(f64::MAX, f64::min);
  let y1 = v.iter().map(|v| v[1]).fold(f64::MIN, f64::max);
  for (value, pos, align) in [
    ("{{NAME}}", [x0, y1], "left bottom"),
    ("{{VALUE}}", [x0, y0], "left top"),
  ] {
    for t in data.all("text").filter(|t| t.val("value") == Some(value)) {
      let tp = t.point("position").unwrap_or([0.0, 0.0]);
      let ta: Vec<&str> = t
        .child("align")
        .map(|a| a.children().iter().filter_map(S::atom).collect())
        .unwrap_or_default();
      let same = (tp[0] - pos[0]).abs() < 1e-3 && (tp[1] - pos[1]).abs() < 1e-3;
      if !same || ta.join(" ") != align {
        out.push(format!(
          "Text {value} should be at the body corner {} with align '{align}' \
           (library conventions), not at {} with '{}'.",
          p(pos),
          p(tp),
          ta.join(" ")
        ));
      }
    }
  }
  Ok(out)
}
