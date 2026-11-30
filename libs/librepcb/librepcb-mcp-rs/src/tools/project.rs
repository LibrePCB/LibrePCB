//! Project tools: create/open/save/close projects, metadata, parts, nets.

use std::collections::{BTreeMap, HashMap};

use serde_json::{json, Map, Value as J};

use super::library::names;
use super::{a, b, e, obj, project_sel, pt, s, Out, Tool};
use crate::bail;
use crate::ctx::Ctx;
use crate::model::{self, content, Circuit, Project};
use crate::sexpr::S;
use crate::util::{
  self, opt_bool, opt_point, opt_str, rect_path, req_str, vertices_sexpr, R,
};

/// Register the tools.
pub fn register(tools: &mut Vec<Tool>) {
  tools.push(Tool {
    name: "project_create",
    description: "Create a new project and open it in LibrePCB, with one schematic sheet \
      ('Main') and one board ('default') with a rectangular outline from (0, 0) to \
      (width, height). By default it is created in the workspace's projects \
      directory, in a new directory named like the project (without spaces, e.g. \
      'My_Board/My_Board.lpp'); pass 'path' only if the user asked for another \
      location.",
    schema: obj(
      vec![
        ("name", s("Project name, e.g. 'Temperature Sensor'")),
        ("path", s("Only if the user asked for a specific location: the (new or empty) project directory, absolute or relative to the workspace's projects directory. The project file inside is named like the directory")),
        ("board_size", pt("Board outline size [width, height], default [100, 80]")),
        ("license", s("Optional SPDX license identifier, e.g. 'CC0-1.0'")),
      ],
      &["name"],
    ),
    read_only: false,
    handler: create,
  });
  tools.push(Tool {
    name: "project_open",
    description: "Open an existing project (*.lpp or *.lppz) in LibrePCB. If it is \
      already open, nothing changes. Relative paths are relative to the workspace's \
      projects directory (see 'status').",
    schema: obj(
      vec![
        ("path", s("Path of the project file (absolute, or relative to the workspace's projects directory)")),
        ("backup", e(&["abort", "restore", "discard"], "What to do if an auto-save backup exists (after a crash): 'abort' (default, returns an error), 'restore' or 'discard' it - ask the user")),
      ],
      &["path"],
    ),
    read_only: false,
    handler: open,
  });
  tools.push(Tool {
    name: "project_save",
    description:
      "Save the project (all schematics and boards) to disk. Do this after \
      finishing a set of changes.",
    schema: obj(vec![("project", project_sel())], &[]),
    read_only: false,
    handler: |ctx, args| {
      let prj = model::project(ctx, args)?;
      ctx.rpc("ProjectEditor/save", json!({"obj": prj.obj}))?;
      Ok(Out::Json(
        json!({"saved": true, "path": prj.details["path"]}),
      ))
    },
  });
  tools.push(Tool {
    name: "project_close",
    description: "Close a project. Refuses if it has unsaved changes, unless 'save' (save \
      first) or 'discard' (lose the changes - only if the user wants that) is set.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("save", b("Save before closing")),
        ("discard", b("Discard unsaved changes")),
      ],
      &[],
    ),
    read_only: false,
    handler: close,
  });
  tools.push(Tool {
    name: "project_set",
    description: "Change project metadata (name, author, version, attributes - they \
      appear in title blocks and output file names via {{PROJECT}}, {{VERSION}}, ...) and \
      add, rename or remove schematic sheets and boards. Nets with the same name are \
      connected across sheets.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("name", s("Project name")),
        ("author", s("Author")),
        ("version", s("Version, e.g. 'v1'")),
        ("attributes", json!({"type": "object", "description": "Project attributes (replaces all), e.g. {\"COMPANY\": \"ACME\"}", "additionalProperties": {"type": "string"}})),
        ("add_sheets", a(s(""), "Names of schematic sheets to add")),
        ("remove_sheets", a(s(""), "Names of schematic sheets to remove (with all their content)")),
        ("add_boards", a(s(""), "Names of boards to add (empty, without outline)")),
        ("remove_boards", a(s(""), "Names of boards to remove")),
      ],
      &[],
    ),
    read_only: false,
    handler: set,
  });
  tools.push(Tool {
    name: "parts_list",
    description: "List the parts of a project: designator, value, component, device/MPN, \
      the sheet(s) of its symbols and its placement on the boards. With 'designators', \
      details instead: symbols with all pins (name, position, net) and board placement \
      with pads (name, position, net).",
    schema: obj(
      vec![("project", project_sel()), ("designators", a(s(""), "Designators to get details for, e.g. ['U1', 'R3']"))],
      &[],
    ),
    read_only: true,
    handler: parts_list,
  });
  tools.push(Tool {
    name: "netlist_get",
    description:
      "Get the nets of a project with their connected pins ('<designator>.<signal>', \
      e.g. 'U1.OUT'), and the pins which are not connected to any net.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("nets", a(s(""), "Only these nets")),
        ("unconnected", b("List unconnected pins, default true")),
      ],
      &[],
    ),
    read_only: true,
    handler: netlist,
  });
  tools.push(Tool {
    name: "net_rename",
    description:
      "Rename a net. If a net with the new name exists already, the net is \
      merged into it (i.e. both get connected). Only nets with a net label or supply \
      symbol can get a manual name (otherwise it would not be visible); new_name '' \
      assigns an automatic name.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("net", s("Current net name")),
        ("new_name", s("New net name, or '' for an automatic name")),
      ],
      &["net", "new_name"],
    ),
    read_only: false,
    handler: net_rename,
  });
}

/// The `project_create` tool.
fn create(ctx: &Ctx, args: &J) -> R<Out> {
  let name = req_str(args, "name")?;
  let dir = match opt_str(args, "path")? {
    // Default: A new directory in the workspace projects directory.
    None => format!("{}/{}", projects_path(ctx)?, file_name(name)),
    Some(p) => {
      if p.to_lowercase().ends_with(".lpp") {
        bail!("'path' must be the project directory, not a *.lpp file (the file is named like the directory).");
      }
      let p = resolve_path(ctx, p)?;
      p.trim_end_matches(['/', '\\']).to_string()
    }
  };
  let base = dir.rsplit(['/', '\\']).next().unwrap_or("");
  let path = format!("{dir}/{}.lpp", file_name(base));
  let mut params = json!({"path": path});
  for key in ["name", "license"] {
    if let Some(v) = opt_str(args, key)? {
      params[key] = json!(v);
    }
  }
  let prj = ctx.rpc("ProjectEditor/create", params)?;
  let obj = prj["obj"].clone();
  ctx.rpc(
    "SchematicEditor/create",
    json!({"obj": obj, "name": "Main"}),
  )?;
  let board =
    ctx.rpc("BoardEditor/create", json!({"obj": obj, "name": "default"}))?;
  // Replace the default outline of the new board.
  let size = opt_point(args, "board_size")?.unwrap_or([100.0, 80.0]);
  let outline = format!(
    "(polygon {} (layer brd_outlines) (width 0.0) (fill false) (grab_area false) (lock false) {})",
    util::new_uuid(),
    vertices_sexpr(&rect_path([0.0, 0.0], size))
  );
  let item = crate::sexpr::parse_one(&outline)?;
  let root = crate::model::content(
    &ctx.rpc("BoardEditor/get", json!({"obj": board["obj"]}))?,
  )?;
  let old: Vec<librepcb_rpc::Value> = root
    .all("polygon")
    .filter(|p| p.val("layer") == Some("brd_outlines"))
    .map(|p| p.uuid().into())
    .collect();
  ctx.rpc_mp(
    "BoardEditor/edit",
    librepcb_rpc::Value::Map(vec![
      ("obj".into(), util::to_mp(&board["obj"])),
      ("add".into(), librepcb_rpc::Value::Array(vec![item.to_mp()])),
      ("remove".into(), librepcb_rpc::Value::Array(old)),
    ]),
  )?;
  // An A4 schematic frame (from LibrePCB Base) on the first sheet.
  let frame =
    super::schematic::add_frame(ctx, prj["path"].as_str().unwrap_or(""));
  ctx.rpc("ProjectEditor/save", json!({"obj": obj}))?;
  let mut result = json!({
    "name": prj["name"], "path": prj["path"], "sheets": ["Main"], "boards": ["default"],
    "board_outline": [[0.0, 0.0], size],
  });
  match frame {
    Ok(()) => result["schematic_frame"] = json!(super::schematic::FRAME_NOTE),
    Err(e) => {
      result["schematic_frame"] = json!(format!(
        "Not added ({}). Install 'LibrePCB Base' and add the component \
         'Schematic Frame' (variant 'A4 Landscape') at [0, 0] with parts_add.",
        e.0
      ))
    }
  }
  Ok(Out::Json(result))
}

/// The projects directory of the workspace.
fn projects_path(ctx: &Ctx) -> R<String> {
  let ws = ctx.rpc("Workspace/get", json!({}))?;
  match ws["projects_path"].as_str() {
    Some(p) if !p.is_empty() => Ok(p.trim_end_matches(['/', '\\']).to_string()),
    _ => bail!(
      "This LibrePCB version does not report the workspace's projects \
       directory; pass an absolute 'path' (ask the user where to store it)."
    ),
  }
}

/// Whether a path is absolute (on any platform).
fn is_absolute(p: &str) -> bool {
  p.starts_with('/')
    || p.starts_with('\\')
    || (p.len() > 2
      && p.as_bytes()[1] == b':'
      && matches!(p.as_bytes()[2], b'/' | b'\\'))
}

/// Resolve a path relative to the workspace's projects directory.
fn resolve_path(ctx: &Ctx, p: &str) -> R<String> {
  if is_absolute(p) {
    Ok(p.to_string())
  } else {
    Ok(format!(
      "{}/{}",
      projects_path(ctx)?,
      p.trim_start_matches("./")
    ))
  }
}

/// A file/directory name derived from a project name: only ASCII letters,
/// digits, '.', '-' and '_' (others are replaced by '_').
fn file_name(name: &str) -> String {
  let s: String = name
    .trim()
    .chars()
    .map(|c| {
      if c.is_ascii_alphanumeric() || "._-".contains(c) {
        c
      } else {
        '_'
      }
    })
    .collect();
  let s = s.trim_matches(['.', '_']).to_string();
  if s.is_empty() {
    "project".into()
  } else {
    s
  }
}

/// The `project_open` tool.
fn open(ctx: &Ctx, args: &J) -> R<Out> {
  let path = resolve_path(ctx, req_str(args, "path")?)?;
  let mut params = json!({"path": path});
  if let Some(b) = opt_str(args, "backup")? {
    params["backup"] = json!(b);
  }
  let r = ctx.rpc("ProjectEditor/open", params)?;
  let d = ctx.rpc("ProjectEditor/get", json!({"obj": r["obj"]}))?;
  let list = |k: &str| -> Vec<J> {
    d[k]
      .as_array()
      .into_iter()
      .flatten()
      .map(|i| i["name"].clone())
      .collect()
  };
  Ok(Out::Json(json!({
    "name": d["name"], "path": d["path"], "version": d["version"],
    "sheets": list("sheets"), "boards": list("boards"),
  })))
}

/// The `project_close` tool.
fn close(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  if opt_bool(args, "save")?.unwrap_or(false) {
    ctx.rpc("ProjectEditor/save", json!({"obj": prj.obj}))?;
  } else if prj.details["dirty"] == json!(true)
    && !opt_bool(args, "discard")?.unwrap_or(false)
  {
    bail!("The project has unsaved changes. Pass 'save': true to save them, or 'discard': true to lose them (ask the user).");
  }
  ctx.rpc("ProjectEditor/close", json!({"obj": prj.obj}))?;
  Ok(Out::Json(json!({
    "closed": true,
    "note": format!(
      "The project files remain on disk ({}); project_open opens it again.",
      prj.details["path"].as_str().unwrap_or("?")
    ),
  })))
}

/// The `project_set` tool.
fn set(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  let mut params = Map::new();
  for key in ["name", "author", "version"] {
    if let Some(v) = opt_str(args, key)? {
      params.insert(key.into(), json!(v));
    }
  }
  if let Some(attrs) = args.get("attributes").and_then(J::as_object) {
    let list: Vec<J> = attrs
      .iter()
      .map(|(k, v)| json!({"name": k, "type": "string", "value": v.as_str().unwrap_or(""), "unit": null}))
      .collect();
    params.insert("attributes".into(), J::Array(list));
  }
  let mut done = Vec::new();
  if !params.is_empty() {
    params.insert("obj".into(), prj.obj.clone());
    ctx.rpc("ProjectEditor/set", J::Object(params))?;
    done.push("metadata updated".to_string());
  }
  for name in util::arr(args, "add_sheets")? {
    ctx.rpc(
      "SchematicEditor/create",
      json!({"obj": prj.obj, "name": name}),
    )?;
    done.push(format!("sheet {name} added"));
  }
  for name in util::arr(args, "remove_sheets")? {
    let sheet =
      model::select(prj.sheets(), Some(name), "schematic sheet", false)?;
    ctx.rpc("SchematicEditor/remove", json!({"obj": sheet["obj"]}))?;
    done.push(format!("sheet {name} removed"));
  }
  for name in util::arr(args, "add_boards")? {
    ctx.rpc("BoardEditor/create", json!({"obj": prj.obj, "name": name}))?;
    done.push(format!("board {name} added"));
  }
  for name in util::arr(args, "remove_boards")? {
    let board = model::select(prj.boards(), Some(name), "board", false)?;
    ctx.rpc("BoardEditor/remove", json!({"obj": board["obj"]}))?;
    done.push(format!("board {name} removed"));
  }
  if done.is_empty() {
    bail!("Nothing to do.");
  }
  Ok(Out::Json(json!({"done": done})))
}

/// Symbols of all sheets: (sheet name, symbol).
pub fn all_symbols(ctx: &Ctx, prj: &Project) -> R<Vec<(String, J)>> {
  let mut result = Vec::new();
  for sheet in prj.sheets() {
    let name = sheet["name"].as_str().unwrap_or("").to_string();
    for sym in model::symbols(ctx, &sheet["obj"])? {
      result.push((name.clone(), sym));
    }
  }
  Ok(result)
}

/// Placed devices of all boards: (board name, device S-expression).
fn all_devices(ctx: &Ctx, prj: &Project) -> R<Vec<(String, J, S)>> {
  let mut result = Vec::new();
  for board in prj.boards() {
    let root =
      content(&ctx.rpc("BoardEditor/get", json!({"obj": board["obj"]}))?)?;
    let name = board["name"].as_str().unwrap_or("").to_string();
    for dev in root.all("device") {
      result.push((name.clone(), board["obj"].clone(), dev.clone()));
    }
  }
  Ok(result)
}

/// The placement of a device.
fn placement(dev: &S) -> J {
  json!({
    "position": dev.point("position"), "rotation": dev.num("rotation"),
    "side": if dev.flag("flip") { "bottom" } else { "top" },
  })
}

/// Names of library elements by UUID (workspace first, then project
/// library).
pub fn lib_names(
  ctx: &Ctx,
  prj: &J,
  ty: &str,
  uuids: &[&str],
) -> R<HashMap<String, String>> {
  let mut map = names(ctx, ty, uuids)?;
  for u in uuids {
    if !map.contains_key(*u) {
      if let Ok(el) = model::prj_lib_get(ctx, prj, ty, u) {
        map.insert(u.to_string(), el.val("name").unwrap_or("").to_string());
      }
    }
  }
  Ok(map)
}

/// The `parts_list` tool.
fn parts_list(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  let circuit = Circuit::load(ctx, &prj.obj)?;
  let symbols = all_symbols(ctx, &prj)?;
  let devices = all_devices(ctx, &prj)?;
  let mut cmp_uuids: Vec<&str> = circuit
    .comps
    .iter()
    .map(|c| c.lib_component.as_str())
    .collect();
  cmp_uuids.sort();
  cmp_uuids.dedup();
  let mut dev_uuids: Vec<&str> = circuit
    .comps
    .iter()
    .filter_map(|c| c.device.as_deref())
    .collect();
  dev_uuids.sort();
  dev_uuids.dedup();
  let cmp_names = lib_names(ctx, &prj.obj, "component", &cmp_uuids)?;
  let dev_names = lib_names(ctx, &prj.obj, "device", &dev_uuids)?;
  let wanted: Vec<&str> = util::arr(args, "designators")?
    .iter()
    .filter_map(J::as_str)
    .collect();
  for w in &wanted {
    circuit.comp(w)?;
  }
  let pads_by_board: HashMap<String, Vec<J>> = if wanted.is_empty() {
    HashMap::new()
  } else {
    prj
      .boards()
      .iter()
      .map(|b| {
        Ok((
          b["name"].as_str().unwrap_or("").to_string(),
          model::pads(ctx, &b["obj"])?,
        ))
      })
      .collect::<R<_>>()?
  };
  let mut parts = Vec::new();
  for c in &circuit.comps {
    if !wanted.is_empty()
      && !wanted
        .iter()
        .any(|w| circuit.comp(w).is_ok_and(|x| x.uuid == c.uuid))
    {
      continue;
    }
    let syms: Vec<&(String, J)> = symbols
      .iter()
      .filter(|(_, s)| s["component"] == c.uuid.as_str())
      .collect();
    let value = syms
      .first()
      .map(|(_, s)| s["value"].clone())
      .unwrap_or(json!(c.value));
    let mut part = json!({
      "designator": c.name, "value": value,
      "component": cmp_names.get(&c.lib_component),
    });
    if let Some(d) = &c.device {
      part["device"] = json!(dev_names.get(d).cloned().unwrap_or(d.clone()));
    }
    if let Some(m) = &c.mpn {
      part["mpn"] = json!(m);
    }
    if let Some(m) = &c.manufacturer {
      part["manufacturer"] = json!(m);
    }
    let devs: Vec<&(String, J, S)> = devices
      .iter()
      .filter(|(_, _, d)| d.uuid() == c.uuid)
      .collect();
    if wanted.is_empty() {
      let mut sheets: Vec<&str> =
        syms.iter().map(|(n, _)| n.as_str()).collect();
      sheets.dedup();
      part["sheets"] = json!(sheets);
      let boards: Map<String, J> = devs
        .iter()
        .map(|(b, _, d)| (b.clone(), placement(d)))
        .collect();
      part["boards"] = J::Object(boards);
    } else {
      part["symbols"] = J::Array(
        syms
          .iter()
          .map(|(sheet, s)| {
            let pins: Vec<J> = s["pins"]
              .as_array()
              .into_iter()
              .flatten()
              .map(|p| {
                let mut j = model::pin_json(p);
                j["net"] = json!(p["net"].as_str().and_then(|n| circuit.net_name(n)));
                j
              })
              .collect();
            json!({
              "name": s["name"], "sheet": sheet, "position": util::pt(&s["position"]),
              "rotation": util::deg(&s["rotation"]), "mirror": s["mirror"], "pins": pins,
            })
          })
          .collect(),
      );
      part["boards"] = J::Array(
        devs
          .iter()
          .map(|(board, _, d)| {
            let pads: Vec<J> = pads_by_board
              .get(board)
              .into_iter()
              .flatten()
              .filter(|p| p["device"] == c.uuid.as_str())
              .map(|p| {
                json!({
                  "name": p["name"], "signal": p["signal_name"], "position": util::pt(&p["position"]),
                  "net": p["net"].as_str().and_then(|n| circuit.net_name(n)),
                  "layers": p["geometries"].as_array().into_iter().flatten().map(|g| g["layer"].clone()).collect::<Vec<_>>(),
                })
              })
              .collect();
            let mut j = placement(d);
            j["board"] = json!(board);
            j["locked"] = json!(d.flag("lock"));
            j["pads"] = J::Array(pads);
            j
          })
          .collect(),
      );
    }
    parts.push(part);
  }
  parts.sort_by(|a, b| {
    natural_key(a["designator"].as_str().unwrap_or(""))
      .cmp(&natural_key(b["designator"].as_str().unwrap_or("")))
  });
  Ok(Out::Json(json!({"parts": parts})))
}

/// Sort key for designators ("R2" before "R10").
pub fn natural_key(s: &str) -> (String, u64, String) {
  let prefix: String = s.chars().take_while(|c| !c.is_ascii_digit()).collect();
  let rest = &s[prefix.len()..];
  let digits: String =
    rest.chars().take_while(|c| c.is_ascii_digit()).collect();
  let num = digits.parse().unwrap_or(0);
  (prefix, num, rest[digits.len()..].to_string())
}

/// The `netlist_get` tool.
fn netlist(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  let circuit = Circuit::load(ctx, &prj.obj)?;
  let wanted: Vec<&str> = util::arr(args, "nets")?
    .iter()
    .filter_map(J::as_str)
    .collect();
  let mut nets: BTreeMap<String, Vec<String>> = BTreeMap::new();
  for n in &circuit.nets {
    if wanted.is_empty() || wanted.iter().any(|w| util::eq_ci(w, &n.name)) {
      nets.insert(n.name.clone(), Vec::new());
    }
  }
  let mut unconnected = Vec::new();
  for (_, sym) in all_symbols(ctx, &prj)? {
    for pin in sym["pins"].as_array().into_iter().flatten() {
      let r = model::pin_ref(&circuit, &sym, pin);
      match pin["net"].as_str().and_then(|n| circuit.net_name(n)) {
        Some(net) => {
          if let Some(list) = nets.get_mut(net) {
            if !list.contains(&r) {
              list.push(r);
            }
          }
        }
        None => {
          if !unconnected.contains(&r) {
            unconnected.push(r)
          }
        }
      }
    }
  }
  for list in nets.values_mut() {
    list.sort_by_key(|a| natural_key(a));
  }
  unconnected.sort_by_key(|a| natural_key(a));
  let mut out = json!({"nets": nets});
  if opt_bool(args, "unconnected")?.unwrap_or(true) && wanted.is_empty() {
    out["unconnected_pins"] = json!(unconnected);
  }
  Ok(Out::Json(out))
}

/// The `net_rename` tool.
fn net_rename(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  let circuit = Circuit::load(ctx, &prj.obj)?;
  let name = req_str(args, "net")?;
  let new_name = req_str(args, "new_name")?;
  let Some(net) = circuit.net(name) else {
    bail!("No net '{name}' exists.");
  };
  if let Some(target) = circuit.net(new_name).filter(|n| n.uuid != net.uuid) {
    ctx.rpc(
      "Net/merge",
      json!({"obj": prj.obj, "uuid": net.uuid, "into": target.uuid}),
    )?;
    return Ok(Out::Json(json!({"merged_into": target.name})));
  }
  if new_name.trim().is_empty() {
    let r = ctx.rpc(
      "Net/set",
      json!({"obj": prj.obj, "uuid": net.uuid, "name": null}),
    )?;
    return Ok(Out::Json(json!({"renamed": r["name"], "automatic": true})));
  }
  if !super::lint::net_shown(ctx, &prj, &net.uuid)? {
    bail!(
      "Net '{name}' has no net label or supply symbol, so a manual name would not        be visible in the schematic. Add a net label first (schematic_connect with        'net': '{new_name}' and style 'label' at one of its pins renames it too)."
    );
  }
  let r = ctx.rpc(
    "Net/set",
    json!({"obj": prj.obj, "uuid": net.uuid, "name": new_name}),
  )?;
  Ok(Out::Json(json!({"renamed": r["name"]})))
}

#[cfg(test)]
mod tests {
  use super::*;

  #[test]
  fn test_paths() {
    assert_eq!(file_name(" My: Board/v1 "), "My__Board_v1");
    assert_eq!(file_name("555 Blinker"), "555_Blinker");
    assert_eq!(file_name("..."), "project");
    assert!(is_absolute("/home/x.lpp"));
    assert!(is_absolute("C:\\x\\y.lpp"));
    assert!(is_absolute("C:/x/y.lpp"));
    assert!(!is_absolute("Demo/Demo.lpp"));
    assert!(!is_absolute("C:"));
  }
}
