//! Workspace library tools: search, inspect, install and create libraries.

use std::collections::HashMap;

use serde_json::{json, Value as J};

use super::{a, b, e, int, obj, s, Out, Tool};
use crate::bail;
use crate::ctx::Ctx;
use crate::model::{self, lib_get, lib_table, query, sql};
use crate::sexpr::S;
use crate::util::{self, opt_bool, opt_str, req_str, ToolError, R};

/// All library element types.
const TYPES: &[&str] = &[
  "component",
  "device",
  "symbol",
  "package",
  "component_category",
  "package_category",
  "library",
];

/// Register the tools.
pub fn register(tools: &mut Vec<Tool>) {
  tools.push(Tool {
    name: "library_search",
    description: "Search the workspace libraries (installed and local ones) by keywords \
      (all words must match the name, description or keywords; devices also by part \
      number). Returns names and UUIDs. Search 'component' to find parts for the \
      schematic (generic ones like 'Resistor', 'Capacitor' exist in the official \
      'LibrePCB ...' libraries, e.g. 'LibrePCB Base'), \
      'device' for a specific package/part number, 'library' to list libraries. An empty \
      query lists all.",
    schema: obj(
      vec![
        ("type", e(TYPES, "Type of library element")),
        ("query", s("Keywords, e.g. 'voltage regulator', or '' for all")),
        ("limit", int("Maximum number of results, default 30")),
        ("offset", int("Results to skip (paging), default 0")),
        ("include_deprecated", b("Also list deprecated elements, default false")),
      ],
      &["type", "query"],
    ),
    read_only: true,
    handler: search,
  });
  tools.push(Tool {
    name: "library_get",
    description: "Get the details of a workspace library element: symbol pins; component \
      prefix, signals, symbol variants with gates (and which symbol pin maps to which \
      signal) and its devices; package pads and footprints (pad geometry, courtyard); \
      device component, package, pinout (pad -> signal) and parts. 'raw' returns the \
      complete S-expression instead.",
    schema: obj(
      vec![
        ("type", e(TYPES, "Type of library element")),
        ("element", s("Name or UUID")),
        ("raw", b("Return the raw S-expression, default false")),
        ("parts_limit", int("Devices: maximum number of listed parts (MPNs), default 10")),
      ],
      &["type", "element"],
    ),
    read_only: true,
    handler: get,
  });
  tools.push(Tool {
    name: "library_list_remote",
    description: "List the libraries available for download from the LibrePCB API \
      server, with installed and available versions. Install them with library_install.",
    schema: obj(vec![("query", s("Optional filter (substring of name or description)"))], &[]),
    read_only: true,
    handler: list_remote,
  });
  tools.push(Tool {
    name: "library_install",
    description: "Download and install (or update) libraries from the LibrePCB API \
      server, including their dependencies, or uninstall them. Waits until the \
      libraries are available in the workspace. The official libraries ('LibrePCB \
      Base', 'LibrePCB Connectors', 'LibrePCB Integrated Circuits', ...) contain \
      common generic parts and are a good start.",
    schema: obj(
      vec![
        ("install", a(s(""), "Names or UUIDs of libraries to install/update")),
        ("uninstall", a(s(""), "Names or UUIDs of libraries to uninstall")),
      ],
      &[],
    ),
    read_only: false,
    handler: install,
  });
  tools.push(Tool {
    name: "library_create",
    description: "Create a new local library in the workspace. Usually not needed: the \
      *_create tools put new elements into the 'Agent Library' by default (created \
      automatically). Create another library only if the user asks for it (e.g. one \
      per project). Use the dependencies to declare libraries whose elements are used \
      (e.g. 'LibrePCB Base' for its categories).",
    schema: obj(
      vec![
        ("name", s("Library name, e.g. 'My Parts'")),
        ("description", s("Optional description")),
        ("author", s("Optional author (default: the workspace user name)")),
        ("dependencies", a(s(""), "Names or UUIDs of libraries used by this library")),
      ],
      &["name"],
    ),
    read_only: false,
    handler: create,
  });
}

/// The `library_search` tool.
fn search(ctx: &Ctx, args: &J) -> R<Out> {
  let ty = req_str(args, "type")?;
  let table = lib_table(ty)?;
  let limit = args["limit"].as_u64().unwrap_or(30).clamp(1, 500);
  let offset = args["offset"].as_u64().unwrap_or(0);
  let mut conds = vec!["1".to_string()];
  for word in req_str(args, "query")?.split_whitespace() {
    let pattern = sql(&format!("%{word}%"));
    let mut c = format!(
      "(t.name LIKE {pattern} OR t.description LIKE {pattern} OR t.keywords LIKE {pattern}"
    );
    if ty == "device" {
      c += &format!(
        " OR e.id IN (SELECT device_id FROM parts WHERE mpn LIKE {pattern})"
      );
    }
    c += ")";
    conds.push(c);
  }
  if !opt_bool(args, "include_deprecated")?.unwrap_or(false) {
    conds.push("e.deprecated = 0".into());
  }
  let (extra_cols, extra_join) = if ty == "library" {
    (", e.filepath AS path", "")
  } else {
    (
      ", lt.name AS library",
      " LEFT JOIN libraries l ON l.id = e.library_id LEFT JOIN libraries_tr lt \
        ON lt.element_id = l.id AND lt.locale = ''",
    )
  };
  let dev_cols = if ty == "device" {
    ", (SELECT ct.name FROM components c JOIN components_tr ct ON ct.element_id = c.id \
       AND ct.locale = '' WHERE c.uuid = e.component_uuid LIMIT 1) AS component, \
       (SELECT pt.name FROM packages p JOIN packages_tr pt ON pt.element_id = p.id \
       AND pt.locale = '' WHERE p.uuid = e.package_uuid LIMIT 1) AS package, \
       (SELECT group_concat(mpn, ', ') FROM parts WHERE device_id = e.id) AS parts"
  } else {
    ""
  };
  let rows = query(
    ctx,
    &format!(
      "SELECT e.uuid, t.name, t.description, e.deprecated{extra_cols}{dev_cols} FROM \
       {table} e JOIN {table}_tr t ON t.element_id = e.id AND t.locale = ''{extra_join} \
       WHERE {} GROUP BY e.uuid ORDER BY t.name LIMIT {limit} OFFSET {offset}",
      conds.join(" AND ")
    ),
  )?;
  let results: Vec<J> = rows
    .iter()
    .map(|r| {
      let mut item = json!({"name": r["name"], "uuid": r["uuid"]});
      let desc = r["description"].as_str().unwrap_or("").replace('\n', " ");
      if !desc.is_empty() {
        let short: String = desc.chars().take(100).collect();
        item["description"] = json!(if short.len() < desc.len() {
          format!("{short}...")
        } else {
          short
        });
      }
      for key in ["library", "path", "component", "package", "parts"] {
        if r[key].as_str().is_some_and(|v| !v.is_empty()) {
          item[key] = r[key].clone();
        }
      }
      if r["deprecated"].as_i64() == Some(1) || r["deprecated"] == json!(true) {
        item["deprecated"] = json!(true);
      }
      item
    })
    .collect();
  let more = results.len() as u64 == limit;
  let mut out = json!({"results": results});
  if more {
    out["more"] = json!(format!(
      "More results may exist, use offset {}.",
      offset + limit
    ));
  }
  if rows.is_empty() && offset == 0 {
    out["hint"] = json!(
      "Nothing found. Try fewer or other keywords, or another type. If the workspace has no \
       libraries yet, install some (library_list_remote, library_install)."
    );
  }
  Ok(Out::Json(out))
}

/// Resolve the names of library elements by UUID (one SQL query).
pub fn names(
  ctx: &Ctx,
  ty: &str,
  uuids: &[&str],
) -> R<HashMap<String, String>> {
  if uuids.is_empty() {
    return Ok(HashMap::new());
  }
  let table = lib_table(ty)?;
  let list: Vec<String> = uuids.iter().map(|u| sql(u)).collect();
  let rows = query(
    ctx,
    &format!(
      "SELECT e.uuid, t.name FROM {table} e JOIN {table}_tr t ON t.element_id = e.id \
       AND t.locale = '' WHERE e.uuid IN ({})",
      list.join(", ")
    ),
  )?;
  Ok(
    rows
      .iter()
      .map(|r| {
        (
          r["uuid"].as_str().unwrap_or("").to_string(),
          r["name"].as_str().unwrap_or("").to_string(),
        )
      })
      .collect(),
  )
}

/// Summarize a symbol.
pub fn symbol_summary(sym: &S) -> J {
  let pins: Vec<J> = sym
    .all("pin")
    .map(|p| {
      json!({
        "name": p.val("name"), "position": p.point("position"),
        "rotation": p.num("rotation"), "length": p.num("length"),
      })
    })
    .collect();
  json!({"pins": pins})
}

/// Summarize a component (symbol names/pins resolved through `get_symbol`).
pub fn component_summary(
  cmp: &S,
  get_symbol: &mut dyn FnMut(&str) -> Option<S>,
) -> J {
  let signal_name: HashMap<&str, &str> = cmp
    .all("signal")
    .map(|s| (s.uuid(), s.val("name").unwrap_or("")))
    .collect();
  let signals: Vec<J> = cmp
    .all("signal")
    .map(|s| {
      let mut j = json!({"name": s.val("name"), "role": s.val("role")});
      if s.flag("required") {
        j["required"] = json!(true);
      }
      j
    })
    .collect();
  let variants: Vec<J> = cmp
    .all("variant")
    .map(|v| {
      let gates: Vec<J> = v
        .all("gate")
        .map(|g| {
          let sym_uuid = g.val("symbol").unwrap_or("");
          let sym = get_symbol(sym_uuid);
          let pin_name = |uuid: &str| -> String {
            sym
              .as_ref()
              .and_then(|s| s.all("pin").find(|p| p.uuid() == uuid))
              .and_then(|p| p.val("name"))
              .unwrap_or(uuid)
              .to_string()
          };
          let pins: serde_json::Map<String, J> = g
            .all("pin")
            .map(|p| {
              let sig = p.val("signal").and_then(|s| signal_name.get(s).copied());
              (pin_name(p.uuid()), json!(sig))
            })
            .collect();
          json!({
            "uuid": g.uuid(), "suffix": g.val("suffix"),
            "symbol": sym.as_ref().and_then(|s| s.val("name")).unwrap_or(sym_uuid),
            "symbol_uuid": sym_uuid, "pin_to_signal": pins,
          })
        })
        .collect();
      json!({"name": v.val("name"), "uuid": v.uuid(), "gates": gates})
    })
    .collect();
  json!({
    "prefix": cmp.val("prefix"), "default_value": cmp.val("default_value"),
    "schematic_only": cmp.flag("schematic_only"), "signals": signals,
    "variants": variants, "attributes": attributes(cmp),
  })
}

/// The attributes of an element.
fn attributes(el: &S) -> J {
  J::Array(
    el.all("attribute")
      .map(|a| json!({"name": a.first(), "value": a.val("value"), "unit": a.val("unit")}))
      .collect(),
  )
}

/// Bounding box [[x0, y0], [x1, y1]] of vertices.
pub fn bbox(points: impl Iterator<Item = [f64; 2]>) -> Option<[[f64; 2]; 2]> {
  let mut r: Option<[[f64; 2]; 2]> = None;
  for p in points {
    let b = r.get_or_insert([p, p]);
    b[0] = [b[0][0].min(p[0]), b[0][1].min(p[1])];
    b[1] = [b[1][0].max(p[0]), b[1][1].max(p[1])];
  }
  r
}

/// Summarize a package.
pub fn package_summary(pkg: &S) -> J {
  let pad_name: HashMap<&str, &str> = pkg
    .all("pad")
    .map(|p| (p.uuid(), p.val("name").unwrap_or("")))
    .collect();
  let footprints: Vec<J> = pkg
    .all("footprint")
    .map(|f| {
      let pads: Vec<J> = f
        .all("pad")
        .map(|p| {
          let mut j = json!({
            "name": p.val("package_pad").and_then(|u| pad_name.get(u).copied()),
            "position": p.point("position"), "size": p.point("size"),
            "shape": p.val("shape"),
          });
          if p.num("rotation").unwrap_or(0.0) != 0.0 {
            j["rotation"] = json!(p.num("rotation"));
          }
          if let Some(h) = p.child("hole") {
            j["drill"] = json!(h.num("diameter"));
          } else {
            j["side"] = json!(p.val("side"));
          }
          j
        })
        .collect();
      let courtyard = f
        .all("polygon")
        .filter(|p| p.val("layer").is_some_and(|l| l.ends_with("courtyard")))
        .flat_map(|p| p.vertices().into_iter().map(|v| [v[0], v[1]]))
        .collect::<Vec<_>>();
      json!({
        "name": f.val("name"), "uuid": f.uuid(), "pads": pads,
        "courtyard_bbox": bbox(courtyard.into_iter()),
        "other_items": f.children().iter().filter(|c| matches!(c.name(), "polygon" | "circle" | "stroke_text" | "zone" | "hole")).count(),
      })
    })
    .collect();
  json!({
    "assembly_type": pkg.val("assembly_type"),
    "pads": pkg.all("pad").filter_map(|p| p.val("name")).collect::<Vec<_>>(),
    "footprints": footprints,
  })
}

/// Summarize a device (names resolved through the workspace).
fn device_summary(ctx: &Ctx, dev: &S) -> R<J> {
  let cmp_uuid = dev.val("component").unwrap_or("");
  let pkg_uuid = dev.val("package").unwrap_or("");
  let cmp = lib_get(ctx, "component", cmp_uuid).ok();
  let pkg = lib_get(ctx, "package", pkg_uuid).ok();
  let pinout: serde_json::Map<String, J> = dev
    .all("pad")
    .map(|p| {
      let pad = pkg
        .as_ref()
        .and_then(|k| k.all("pad").find(|x| x.uuid() == p.uuid()))
        .and_then(|x| x.val("name"))
        .unwrap_or(p.uuid())
        .to_string();
      let sig = p.val("signal").filter(|s| *s != "none").map(|s| {
        cmp
          .as_ref()
          .and_then(|c| c.all("signal").find(|x| x.uuid() == s))
          .and_then(|x| x.val("name"))
          .unwrap_or(s)
          .to_string()
      });
      (pad, json!(sig))
    })
    .collect();
  let parts: Vec<J> = dev
    .all("part")
    .map(|p| json!({"mpn": p.first(), "manufacturer": p.val("manufacturer")}))
    .collect();
  Ok(json!({
    "component": cmp.as_ref().and_then(|c| c.val("name")), "component_uuid": cmp_uuid,
    "package": pkg.as_ref().and_then(|p| p.val("name")), "package_uuid": pkg_uuid,
    "pinout": pinout, "parts": parts, "attributes": attributes(dev),
  }))
}

/// The `library_get` tool.
fn get(ctx: &Ctx, args: &J) -> R<Out> {
  let ty = req_str(args, "type")?;
  let (uuid, _) = model::lib_find(ctx, ty, req_str(args, "element")?)?;
  let r = ctx.rpc("~WorkspaceDb/get", json!({"type": ty, "uuid": uuid}))?;
  let el = model::content(&r)?;
  if opt_bool(args, "raw")?.unwrap_or(false) {
    return Ok(Out::Text(el.to_text()));
  }
  let mut out = json!({
    "type": ty, "name": r["name"], "uuid": r["uuid"], "version": r["version"],
    "path": r["path"], "description": el.val("description"),
  });
  if el.flag("deprecated") {
    out["deprecated"] = json!(true);
  }
  let mut details = match ty {
    "symbol" => symbol_summary(&el),
    "component" => {
      let mut j =
        component_summary(&el, &mut |u| lib_get(ctx, "symbol", u).ok());
      let rows = query(
        ctx,
        &format!(
          "SELECT e.uuid, t.name, (SELECT pt.name FROM packages p JOIN packages_tr pt ON \
           pt.element_id = p.id AND pt.locale = '' WHERE p.uuid = e.package_uuid LIMIT 1) \
           AS package FROM devices e JOIN devices_tr t ON t.element_id = e.id AND t.locale \
           = '' WHERE e.component_uuid = {} AND e.deprecated = 0 ORDER BY t.name LIMIT 50",
          sql(&uuid)
        ),
      )?;
      j["devices"] = J::Array(
        rows.iter().map(|r| json!({"name": r["name"], "uuid": r["uuid"], "package": r["package"]})).collect(),
      );
      j
    }
    "package" => package_summary(&el),
    "device" => device_summary(ctx, &el)?,
    _ => json!({}),
  };
  let limit = args["parts_limit"].as_u64().unwrap_or(10) as usize;
  if let Some(parts) = details.get_mut("parts").and_then(J::as_array_mut) {
    if parts.len() > limit {
      out["parts_total"] = json!(parts.len());
      parts.truncate(limit);
    }
  }
  if let (J::Object(o), J::Object(d)) = (&mut out, details) {
    o.extend(d);
  }
  Ok(Out::Json(out))
}

/// The `library_list_remote` tool.
fn list_remote(ctx: &Ctx, args: &J) -> R<Out> {
  let filter = opt_str(args, "query")?.unwrap_or("").to_lowercase();
  let r = ctx.rpc("~RemoteLibrary/list", json!({}))?;
  let libs: Vec<J> = r["libraries"]
    .as_array()
    .into_iter()
    .flatten()
    .filter(|l| {
      filter.is_empty()
        || l["name"]
          .as_str()
          .unwrap_or("")
          .to_lowercase()
          .contains(&filter)
        || l["description"]
          .as_str()
          .unwrap_or("")
          .to_lowercase()
          .contains(&filter)
    })
    .map(|l| {
      let desc: String = l["description"]
        .as_str()
        .unwrap_or("")
        .chars()
        .take(80)
        .collect();
      json!({
        "name": l["name"], "uuid": l["uuid"], "description": desc,
        "installed": l["installed_version"], "available": l["online_version"],
      })
    })
    .collect();
  Ok(Out::Json(json!({"libraries": libs})))
}

/// Resolve remote library names to UUIDs.
fn remote_uuids(list: &J, names: &[J]) -> R<Vec<String>> {
  names
    .iter()
    .map(|n| {
      let n = n.as_str().unwrap_or("");
      list["libraries"]
        .as_array()
        .into_iter()
        .flatten()
        .find(|l| {
          l["uuid"] == n
            || l["name"].as_str().is_some_and(|x| util::eq_ci(x, n))
        })
        .and_then(|l| l["uuid"].as_str())
        .map(str::to_string)
        .ok_or_else(|| {
          ToolError(format!(
            "No remote library '{n}' (see library_list_remote)."
          ))
        })
    })
    .collect()
}

/// The `library_install` tool.
fn install(ctx: &Ctx, args: &J) -> R<Out> {
  let list = ctx.rpc("~RemoteLibrary/list", json!({}))?;
  let install = remote_uuids(&list, util::arr(args, "install")?)?;
  let uninstall = remote_uuids(&list, util::arr(args, "uninstall")?)?;
  if install.is_empty() && uninstall.is_empty() {
    bail!("Nothing to do, pass 'install' and/or 'uninstall'.");
  }
  ctx.rpc(
    "~RemoteLibrary/apply",
    json!({"install": install, "uninstall": uninstall}),
  )?;
  ctx.rpc("~WorkspaceDb/wait", json!({}))?;
  let after = ctx.rpc("~RemoteLibrary/list", json!({}))?;
  let installed: Vec<J> = after["libraries"]
    .as_array()
    .into_iter()
    .flatten()
    .filter(|l| !l["installed_version"].is_null())
    .map(|l| {
      json!(format!(
        "{} {}",
        l["name"].as_str().unwrap_or(""),
        l["installed_version"].as_str().unwrap_or("")
      ))
    })
    .collect();
  Ok(Out::Json(
    json!({"ok": true, "installed_libraries": installed}),
  ))
}

/// Resolve a workspace library by name, UUID or path.
pub fn library_uuid_and_path(ctx: &Ctx, sel: &str) -> R<(String, String)> {
  let rows = query(
    ctx,
    &format!(
      "SELECT e.uuid, e.filepath, t.name FROM libraries e JOIN libraries_tr t ON \
       t.element_id = e.id AND t.locale = '' WHERE t.name LIKE {0} OR e.uuid = {0} OR \
       e.filepath = {0}",
      sql(sel)
    ),
  )?;
  match rows.as_slice() {
    [r] => Ok((
      r["uuid"].as_str().unwrap_or("").to_string(),
      r["filepath"].as_str().unwrap_or("").to_string(),
    )),
    [] => bail!("No library '{sel}' found in the workspace (library_search with type 'library')."),
    _ => bail!("Several libraries match '{sel}', use the UUID."),
  }
}

/// Resolve a local (writable) library to its path.
pub fn local_library(ctx: &Ctx, sel: &str) -> R<String> {
  let (_, path) = library_uuid_and_path(ctx, sel)?;
  if !path.starts_with("local/") {
    bail!("Library '{sel}' is not a local library (remote libraries are read-only). Create one with library_create.");
  }
  Ok(path)
}

/// The default library for elements created by agents.
pub const AGENT_LIBRARY: &str = "Agent Library";

/// The local library to create an element in: the one given by the
/// `library` argument, or the "Agent Library" (created if it does not exist
/// yet). Returns the library path.
pub fn target_library(ctx: &Ctx, args: &J) -> R<String> {
  if let Some(sel) = opt_str(args, "library")? {
    return local_library(ctx, sel);
  }
  if let Ok(path) = local_library(ctx, AGENT_LIBRARY) {
    return Ok(path);
  }
  let deps: Vec<String> = library_uuid_and_path(ctx, "LibrePCB Base")
    .map(|(uuid, _)| vec![uuid])
    .unwrap_or_default();
  let r = ctx.rpc(
    "~Library/create",
    json!({
      "name": AGENT_LIBRARY, "dependencies": deps,
      "description": "Library elements created by AI agents (LibrePCB MCP server).",
    }),
  )?;
  ctx.rpc("~WorkspaceDb/wait", json!({}))?;
  Ok(r["path"].as_str().unwrap_or("").to_string())
}

/// The `library_create` tool.
fn create(ctx: &Ctx, args: &J) -> R<Out> {
  let mut deps = Vec::new();
  for d in util::arr(args, "dependencies")? {
    deps.push(library_uuid_and_path(ctx, d.as_str().unwrap_or(""))?.0);
  }
  let mut params =
    json!({"name": req_str(args, "name")?, "dependencies": deps});
  if let Some(d) = opt_str(args, "description")? {
    params["description"] = json!(d);
  }
  if let Some(author) = opt_str(args, "author")? {
    params["author"] = json!(author);
  }
  let r = ctx.rpc("~Library/create", params)?;
  ctx.rpc("~WorkspaceDb/wait", json!({}))?;
  Ok(Out::Json(json!({"ok": true, "path": r["path"]})))
}
