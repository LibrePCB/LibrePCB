//! Resolving MCP-level references (names, designators, indices) to RPC
//! handles and UUIDs. Stateless: Everything is re-read through RPC.

use std::collections::HashSet;

use serde_json::{json, Value as J};

use crate::bail;
use crate::ctx::Ctx;
use crate::sexpr::S;
use crate::util::{eq_ci, is_uuid, ToolError, R};

/// Select an item of a list by a JSON selector (name, UUID, path or
/// index). Without selector: the current one, else the only one, else
/// (if `first_ok`) the first one.
pub fn select(list: &[J], sel: Option<&J>, what: &str, first_ok: bool) -> R<J> {
  let names = || {
    list
      .iter()
      .filter_map(|i| i["name"].as_str())
      .map(|n| format!("'{n}'"))
      .collect::<Vec<_>>()
      .join(", ")
  };
  if list.is_empty() {
    bail!("There is no {what}.");
  }
  match sel {
    None | Some(J::Null) => {
      if let Some(i) = list.iter().find(|i| i["current"] == json!(true)) {
        return Ok(i.clone());
      }
      if list.len() == 1 || first_ok {
        return Ok(list[0].clone());
      }
      bail!(
        "Several {what}s exist ({}), specify which one to use.",
        names()
      )
    }
    Some(J::Number(n)) => {
      let i = n.as_u64().unwrap_or(u64::MAX) as usize;
      list.get(i).cloned().ok_or_else(|| {
        ToolError(format!(
          "No {what} with index {i} (there are {}).",
          list.len()
        ))
      })
    }
    Some(J::String(s)) => {
      let found = list.iter().find(|i| {
        i["name"].as_str().is_some_and(|n| eq_ci(n, s))
          || i["uuid"].as_str() == Some(s.as_str())
          || i["path"].as_str().is_some_and(|p| {
            p == s
              || p.ends_with(&format!("/{s}"))
              || p.ends_with(&format!("\\{s}"))
          })
      });
      match found {
        Some(i) => Ok(i.clone()),
        None => bail!("No {what} named '{s}' found (available: {}).", names()),
      }
    }
    Some(_) => bail!("Invalid {what} selector, must be a name or index."),
  }
}

/// A selected project.
pub struct Project {
  /// The handle.
  pub obj: J,
  /// The details (`~ProjectEditor.get`).
  pub details: J,
}

impl Project {
  /// The schematic sheets.
  pub fn sheets(&self) -> &[J] {
    self.details["sheets"]
      .as_array()
      .map(Vec::as_slice)
      .unwrap_or(&[])
  }

  /// The boards.
  pub fn boards(&self) -> &[J] {
    self.details["boards"]
      .as_array()
      .map(Vec::as_slice)
      .unwrap_or(&[])
  }

  /// Select a schematic sheet by the `sheet` argument.
  pub fn sheet(&self, args: &J) -> R<J> {
    select(self.sheets(), args.get("sheet"), "schematic sheet", true)
  }

  /// Select a board by the `board` argument.
  pub fn board(&self, args: &J) -> R<J> {
    select(self.boards(), args.get("board"), "board", true)
  }
}

/// Select an open project by the `project` argument.
pub fn project(ctx: &Ctx, args: &J) -> R<Project> {
  let list = ctx.rpc("~ProjectEditor/list", json!({}))?;
  let list = list["projects"].as_array().cloned().unwrap_or_default();
  if list.is_empty() {
    bail!("No project is open. Open one with project_open or create one with project_create.");
  }
  let p = select(&list, args.get("project"), "open project", false)?;
  let obj = p["obj"].clone();
  let details = ctx.rpc("~ProjectEditor/get", json!({"obj": obj}))?;
  Ok(Project { obj, details })
}

/// Get the S-expression `content` of an RPC result.
pub fn content(result: &J) -> R<S> {
  S::from_mp(&crate::util::to_mp(&result["content"]))
}

/// A component instance of the circuit.
#[derive(Clone, Debug)]
pub struct Comp {
  /// Component instance UUID.
  pub uuid: String,
  /// Designator.
  pub name: String,
  /// Value.
  pub value: String,
  /// Library component UUID.
  pub lib_component: String,
  /// Library device UUID of the first assembly option.
  pub device: Option<String>,
  /// MPN of the first part of the first assembly option.
  pub mpn: Option<String>,
  /// Manufacturer of the first part of the first assembly option.
  pub manufacturer: Option<String>,
  /// Attributes (as name/type/value/unit objects).
  pub attributes: Vec<J>,
}

/// The attributes of a library component or component instance as
/// name/type/value/unit objects.
pub fn attributes(item: &S) -> Vec<J> {
  item
    .all("attribute")
    .map(|a| {
      let unit = a.val("unit").filter(|u| *u != "none");
      json!({
        "name": a.first().unwrap_or(""), "type": a.val("type").unwrap_or("string"),
        "value": a.val("value").unwrap_or(""), "unit": unit,
      })
    })
    .collect()
}

/// Attributes (as name/type/value/unit objects) as `attribute` S-expression
/// nodes, for the RPC `attributes` arguments.
pub fn attributes_sexpr(attrs: &[J]) -> J {
  J::Array(
    attrs
      .iter()
      .map(|a| {
        json!([
          "attribute",
          a["name"].clone(),
          ["type", a["type"].clone()],
          ["unit", a["unit"].as_str().unwrap_or("none")],
          ["value", a["value"].clone()],
        ])
      })
      .collect(),
  )
}

/// A net of the circuit.
#[derive(Clone, Debug)]
pub struct Net {
  /// UUID.
  pub uuid: String,
  /// Name.
  pub name: String,
  /// Whether the name is automatic.
  pub auto: bool,
}

/// The circuit of a project.
pub struct Circuit {
  /// Component instances.
  pub comps: Vec<Comp>,
  /// Nets.
  pub nets: Vec<Net>,
}

impl Circuit {
  /// Load the circuit of a project.
  pub fn load(ctx: &Ctx, prj: &J) -> R<Circuit> {
    let root =
      content(&ctx.rpc("~ProjectEditor/get_circuit", json!({"obj": prj}))?)?;
    let comps = root
      .all("component")
      .map(|c| {
        let dev = c.child("device");
        let part = dev.and_then(|d| d.child("part"));
        Comp {
          uuid: c.uuid().to_string(),
          name: c.val("name").unwrap_or("").to_string(),
          value: c.val("value").unwrap_or("").to_string(),
          lib_component: c.val("lib_component").unwrap_or("").to_string(),
          device: dev.map(|d| d.uuid().to_string()),
          mpn: part
            .and_then(S::first)
            .filter(|m| !m.is_empty())
            .map(str::to_string),
          manufacturer: part
            .and_then(|p| p.val("manufacturer"))
            .filter(|m| !m.is_empty())
            .map(str::to_string),
          attributes: attributes(c),
        }
      })
      .collect();
    let nets = root
      .all("net")
      .map(|n| Net {
        uuid: n.uuid().to_string(),
        name: n.val("name").unwrap_or("").to_string(),
        auto: n.flag("auto"),
      })
      .collect();
    Ok(Circuit { comps, nets })
  }

  /// Find a component by designator (or UUID).
  pub fn comp(&self, designator: &str) -> R<&Comp> {
    self
      .comps
      .iter()
      .find(|c| c.name == designator || c.uuid == designator)
      .or_else(|| self.comps.iter().find(|c| eq_ci(&c.name, designator)))
      .ok_or_else(|| {
        ToolError(format!("No part with designator '{designator}' exists."))
      })
  }

  /// Find a component by UUID.
  pub fn comp_by_uuid(&self, uuid: &str) -> Option<&Comp> {
    self.comps.iter().find(|c| c.uuid == uuid)
  }

  /// Find a net by name (or UUID).
  pub fn net(&self, name: &str) -> Option<&Net> {
    self
      .nets
      .iter()
      .find(|n| n.name == name || n.uuid == name)
      .or_else(|| self.nets.iter().find(|n| eq_ci(&n.name, name)))
  }

  /// The name of a net by UUID.
  pub fn net_name(&self, uuid: &str) -> Option<&str> {
    self
      .nets
      .iter()
      .find(|n| n.uuid == uuid)
      .map(|n| n.name.as_str())
  }

  /// The designator of a component by UUID.
  pub fn designator(&self, uuid: &str) -> &str {
    self
      .comp_by_uuid(uuid)
      .map(|c| c.name.as_str())
      .unwrap_or("?")
  }
}

/// Remove the components whose library component is schematic-only (e.g.
/// supply symbols and frames, which have no device).
pub fn without_schematic_only<'a>(
  ctx: &Ctx,
  prj: &J,
  comps: Vec<&'a Comp>,
) -> Vec<&'a Comp> {
  let lib_comps: HashSet<&str> =
    comps.iter().map(|c| c.lib_component.as_str()).collect();
  let schematic_only: HashSet<&str> = lib_comps
    .into_iter()
    .filter(|uuid| {
      prj_lib_get(ctx, prj, "component", uuid)
        .is_ok_and(|c| c.flag("schematic_only"))
    })
    .collect();
  comps
    .into_iter()
    .filter(|c| !schematic_only.contains(c.lib_component.as_str()))
    .collect()
}

/// All symbols of a schematic sheet (`~SymbolInstance.list`).
pub fn symbols(ctx: &Ctx, sheet: &J) -> R<Vec<J>> {
  let r = ctx.rpc("~SymbolInstance/list", json!({"obj": sheet}))?;
  Ok(r["symbols"].as_array().cloned().unwrap_or_default())
}

/// The reference of a symbol pin, `<designator>.<signal>` (e.g. "U1.VCC").
pub fn pin_ref(circuit: &Circuit, sym: &J, pin: &J) -> String {
  let comp = sym["component"].as_str().unwrap_or("");
  format!(
    "{}.{}",
    circuit.designator(comp),
    pin["signal_name"].as_str().unwrap_or("")
  )
}

/// A symbol pin for results: its signal, the position, and the library pin
/// name if it differs from the signal (only informative).
pub fn pin_json(pin: &J) -> J {
  let mut j = json!({
    "signal": pin["signal_name"],
    "position": crate::util::pt(&pin["position"]),
  });
  if pin["name"] != pin["signal_name"] {
    j["pin"] = pin["name"].clone();
  }
  j
}

/// Find a pin by its component signal: `<designator>.<signal>` (e.g.
/// "U1.VCC"), or `<symbol>.<signal>` to choose a gate (e.g. "U1A.OUT").
/// As a fallback, a unique library pin name matches too. Returns
/// (symbol, pin).
pub fn find_pin<'a>(
  symbols: &'a [J],
  circuit: &Circuit,
  r: &str,
) -> R<(&'a J, &'a J)> {
  let Some((sym, sig)) = r.split_once('.') else {
    bail!(
      "Invalid pin '{r}', expected '<designator>.<signal>' (e.g. 'U1.VCC')."
    );
  };
  let mut syms: Vec<&J> = symbols.iter().filter(|s| s["name"] == sym).collect();
  if syms.is_empty() {
    if let Ok(comp) = circuit.comp(sym) {
      syms = symbols
        .iter()
        .filter(|s| s["component"] == comp.uuid.as_str())
        .collect();
    }
  }
  if syms.is_empty() {
    bail!("No symbol of '{sym}' on this schematic sheet.");
  }
  let pins = || {
    syms.iter().flat_map(|s| {
      s["pins"]
        .as_array()
        .into_iter()
        .flatten()
        .map(move |p| (*s, p))
    })
  };
  let mut found: Vec<(&J, &J)> =
    pins().filter(|(_, p)| p["signal_name"] == sig).collect();
  if found.is_empty() {
    found = pins().filter(|(_, p)| p["name"] == sig).collect();
    if found.len() > 1 {
      found.clear(); // Pin names are not unique, only signals count.
    }
  }
  match found.len() {
    1 => Ok(found[0]),
    0 => {
      let mut names: Vec<String> =
        pins().map(|(s, p)| pin_ref(circuit, s, p)).collect();
      names.dedup();
      bail!(
        "'{sym}' has no signal '{sig}'. Signals: {}",
        names.join(", ")
      )
    }
    _ => {
      let gates: Vec<&str> = found
        .iter()
        .filter_map(|(s, _)| s["name"].as_str())
        .collect();
      bail!(
        "Signal '{sig}' of '{sym}' has pins in several symbols ({}), use the \
         symbol name, e.g. '{}.{sig}'.",
        gates.join(", "),
        gates[0]
      )
    }
  }
}

/// All pads of a board (`~BoardEditor.get_pads`).
pub fn pads(ctx: &Ctx, board: &J) -> R<Vec<J>> {
  let r = ctx.rpc("~BoardEditor/get_pads", json!({"obj": board}))?;
  Ok(r["pads"].as_array().cloned().unwrap_or_default())
}

/// Find a pad `<designator>.<pad>` (e.g. "U1.3").
pub fn find_pad<'a>(pads: &'a [J], circuit: &Circuit, r: &str) -> R<&'a J> {
  let Some((des, pad)) = r.split_once('.') else {
    bail!(
      "Invalid pad '{r}', expected '<designator>.<pad name>' (e.g. 'U1.3')."
    );
  };
  let comp = circuit.comp(des)?;
  let of_dev: Vec<&J> = pads
    .iter()
    .filter(|p| p["device"] == comp.uuid.as_str())
    .collect();
  if of_dev.is_empty() {
    bail!("Part '{des}' is not placed on this board (use board_place).");
  }
  if let Some(p) = of_dev.iter().find(|p| p["name"] == pad) {
    return Ok(p);
  }
  // Fallback: the component signal, if only one pad is connected to it.
  let by_signal: Vec<&J> = of_dev
    .iter()
    .filter(|p| p["signal_name"] == pad)
    .copied()
    .collect();
  match by_signal.len() {
    1 => Ok(by_signal[0]),
    0 => {
      let names: Vec<String> = of_dev.iter().map(|p| pad_label(p)).collect();
      bail!(
        "Part '{des}' has no pad '{pad}'. Pads: {}",
        names.join(", ")
      )
    }
    _ => {
      let names: Vec<&str> = by_signal
        .iter()
        .filter_map(|p| p["name"].as_str())
        .collect();
      bail!(
        "Signal '{pad}' of '{des}' has several pads ({}), use the pad name.",
        names.join(", ")
      )
    }
  }
}

/// A pad name with its signal, e.g. "1 (C)".
fn pad_label(pad: &J) -> String {
  let name = pad["name"].as_str().unwrap_or("");
  match pad["signal_name"].as_str() {
    Some(sig) if sig != name => format!("{name} ({sig})"),
    _ => name.to_string(),
  }
}

/// Open library element editors (`~LibraryElementEditor.list`).
pub fn editors(ctx: &Ctx) -> R<Vec<J>> {
  let r = ctx.rpc("~LibraryElementEditor/list", json!({}))?;
  Ok(r["editors"].as_array().cloned().unwrap_or_default())
}

/// Select an open library element editor by the `element` argument (name
/// or UUID; default: the currently shown one). If the element is not open
/// but `type` is given, it is opened from the workspace libraries.
pub fn editor(ctx: &Ctx, args: &J) -> R<J> {
  let list = editors(ctx)?;
  let sel = args.get("element").filter(|v| !v.is_null());
  let ty = args.get("type").and_then(J::as_str);
  if let Some(J::String(s)) = sel {
    let found = list.iter().find(|e| {
      (e["uuid"] == s.as_str()
        || e["name"].as_str().is_some_and(|n| eq_ci(n, s)))
        && ty.is_none_or(|t| e["type"] == t)
    });
    if let Some(e) = found {
      return Ok(e.clone());
    }
    if let Some(ty) = ty {
      let (uuid, _) = lib_find(ctx, ty, s)?;
      return ctx.rpc(
        "~LibraryElementEditor/open",
        json!({"type": ty, "uuid": uuid}),
      );
    }
    bail!(
      "No library element editor for '{s}' is open. Pass 'type' to open it \
       from the workspace libraries."
    );
  }
  if list.is_empty() {
    bail!(
      "No library element editor is open. Pass 'element' and 'type' to open \
       one, or create a new element."
    );
  }
  select(&list, None, "library element editor", false)
}

/// The database table of a library element type.
pub fn lib_table(ty: &str) -> R<&'static str> {
  Ok(match ty {
    "symbol" => "symbols",
    "package" => "packages",
    "component" => "components",
    "device" => "devices",
    "component_category" => "component_categories",
    "package_category" => "package_categories",
    "library" => "libraries",
    _ => bail!("Unknown library element type '{ty}'."),
  })
}

/// Escape a string for an SQL literal.
pub fn sql(s: &str) -> String {
  format!("'{}'", s.replace('\'', "''"))
}

/// Query the workspace library database.
pub fn query(ctx: &Ctx, sql: &str) -> R<Vec<J>> {
  let r = ctx.rpc("~WorkspaceDb/query_sql", json!({"query": sql}))?;
  Ok(r["rows"].as_array().cloned().unwrap_or_default())
}

/// Find a library element in the workspace by name or UUID. Returns
/// (uuid, name). Exact (case-insensitive) name matches are preferred.
pub fn lib_find(ctx: &Ctx, ty: &str, name: &str) -> R<(String, String)> {
  let table = lib_table(ty)?;
  let cond = if is_uuid(name) {
    format!("e.uuid = {}", sql(name))
  } else {
    format!("t.name LIKE {}", sql(name))
  };
  let rows = query(
    ctx,
    &format!(
      "SELECT e.uuid, t.name, e.version FROM {table} e JOIN {table}_tr t \
       ON t.element_id = e.id AND t.locale = '' WHERE {cond} ORDER BY \
       e.deprecated, t.name LIMIT 20"
    ),
  )?;
  let mut uuids: Vec<&str> =
    rows.iter().filter_map(|r| r["uuid"].as_str()).collect();
  uuids.dedup();
  match (rows.first(), uuids.len()) {
    (Some(r), 1) => Ok((
      r["uuid"].as_str().unwrap_or("").to_string(),
      r["name"].as_str().unwrap_or("").to_string(),
    )),
    (None, _) => bail!(
      "No {ty} named '{name}' found in the workspace libraries (use \
       library_search; after creating or installing libraries, elements \
       appear only once saved)."
    ),
    _ => bail!(
      "Several {ty}s named '{name}' exist, use the UUID instead: {}",
      uuids.join(", ")
    ),
  }
}

/// Get a library element from the workspace (`~WorkspaceDb.get`).
pub fn lib_get(ctx: &Ctx, ty: &str, uuid: &str) -> R<S> {
  content(&ctx.rpc("~WorkspaceDb/get", json!({"type": ty, "uuid": uuid}))?)
}

/// Get a library element of the project library, falling back to the
/// workspace libraries.
pub fn prj_lib_get(ctx: &Ctx, prj: &J, ty: &str, uuid: &str) -> R<S> {
  match ctx.rpc(
    "~ProjectEditor/get_library_element",
    json!({"obj": prj, "type": ty, "uuid": uuid}),
  ) {
    Ok(r) => content(&r),
    Err(_) => lib_get(ctx, ty, uuid),
  }
}

/// Run a composite modification of a project as one unit: if it fails,
/// the undo steps it made are reverted (so nothing is left behind).
///
/// Only the own undo steps are reverted, and only as long as they are on
/// top of the undo stack: if the project was modified in the meantime (by
/// the user or another tool call), the rollback stops there.
pub fn with_rollback<T>(ctx: &Ctx, prj: &J, f: impl FnOnce() -> R<T>) -> R<T> {
  let state = |ctx: &Ctx| -> R<J> {
    Ok(ctx.rpc("~UndoStack/get", json!({"obj": prj}))?["id"].clone())
  };
  let (result, mut ids) = ctx.record_undo_steps(prj, state(ctx)?, f);
  let Err(e) = result else {
    return result;
  };
  let steps = ids.len().saturating_sub(1);
  while ids.len() > 1 && state(ctx).ok().as_ref() == ids.last() {
    if ctx.rpc("~UndoStack/undo", json!({"obj": prj})).is_err() {
      break;
    }
    ids.pop();
  }
  let remaining = ids.len().saturating_sub(1);
  if steps == 0 {
    Err(e)
  } else if remaining == 0 {
    Err(crate::util::ToolError(format!(
      "{} (The partial changes of this call were undone, nothing changed.)",
      e.0
    )))
  } else {
    Err(crate::util::ToolError(format!(
      "{} (Only {} of the {steps} partial changes of this call could be \
       undone because the project was modified in the meantime, the others \
       were kept. Check the state with 'status'.)",
      e.0,
      steps - remaining
    )))
  }
}
