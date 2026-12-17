//! General tools: status, help, generic content access and editing, undo,
//! rule checks, rendering, output jobs and the RPC passthrough.

use crate::rpc::Value as Mp;
use serde_json::{json, Map, Value as J};

use super::{
  a, b, board_sel, e, element_sel, int, obj, project_sel, s, sheet_sel, Out,
  Tool,
};
use crate::bail;
use crate::ctx::Ctx;
use crate::docs;
use crate::model::{self, content};
use crate::refs::{Refs, Scope};
use crate::sexpr::{self, S};
use crate::util::{
  self, opt_bool, opt_str, pt, req_str, to_json, to_mp, ToolError, R,
};

/// Register the tools shown first.
pub fn register_first(tools: &mut Vec<Tool>) {
  tools.push(Tool {
    name: "status",
    description: "Get the connection state and an overview of the running LibrePCB: \
      version, workspace, open projects (with their schematic sheets, boards, unsaved \
      changes and undo/redo state) and open library element editors. Call this first, \
      and whenever you are unsure what is open or which project/editor is current.",
    schema: obj(
      vec![(
        "reconnect",
        b("After the user denied the connection: show a new connection request in \
           LibrePCB. Only if the user wants that"),
      )],
      &[],
    ),
    read_only: true,
    handler: status,
  });
  tools.push(Tool {
    name: "help",
    description: "Get reference documentation. Topics: 'strategy' (design guidelines: schematic/board layout, when to run which \
      check), 'workflow-project' (complete PCB \
      project, step by step), 'review' (reviewing a circuit and/or board), \
      'workflow-library' (creating/editing symbols, packages, \
      components, devices), 'library-conventions' (naming, symbol and package \
      design rules), 'sexpr' (S-expression item templates for 'edit', with \
      placeholders), 'layers', 'conventions', 'rpc' (the low-level RPC API index for \
      rpc_call) and 'rpc:<Class>' (e.g. 'rpc:BoardEditor').",
    schema: obj(vec![("topic", s("The topic, e.g. 'sexpr'"))], &["topic"]),
    read_only: true,
    handler: |_, args| Ok(Out::Text(docs::help(req_str(args, "topic")?)?)),
  });
}

/// Register the tools shown last.
pub fn register_last(tools: &mut Vec<Tool>) {
  tools.push(Tool {
    name: "get_content",
    description: "Get the raw content of a document as S-expression text (LibrePCB file \
      format, mm and degrees, with all UUIDs), e.g. to inspect items before 'edit'. \
      'what': 'schematic', 'board', 'circuit' (component instances and nets), \
      'library_element' (an open editor, including unsaved changes; opens the element if \
      'type' is given and it is not open yet) or 'project_library_element' (the \
      project's copy of a library element, needs 'type' and 'element' as UUID). Filter \
      with 'types' (e.g. ['netsegment']) or 'uuids' to keep the output small.",
    schema: obj(
      vec![
        ("what", e(&["schematic", "board", "circuit", "library_element", "project_library_element"], "What to get")),
        ("project", project_sel()),
        ("sheet", sheet_sel()),
        ("board", board_sel()),
        ("element", element_sel()),
        ("type", e(&["symbol", "package", "component", "device"], "Type of the library element, to open it if it is not open yet")),
        ("types", a(s(""), "Only top-level items of these types, e.g. ['pin', 'polygon']")),
        ("uuids", a(s(""), "Only the items with these UUIDs (searched recursively)")),
        ("max_chars", int("Maximum output length, default 30000")),
      ],
      &["what"],
    ),
    read_only: true,
    handler: get_content,
  });
  tools.push(Tool {
    name: "edit",
    description: "Generic editing of a schematic, board or open library element editor \
      with S-expressions in the LibrePCB file format (mm, degrees), as one undo step: \
      'add' new items, 'update' existing items (replaced in place by UUID), 'remove' \
      items by UUID (all or nothing; on boards 'remove' is applied first, so a net \
      segment can be replaced in one call). Wires/traces are cleaned up afterwards \
      like in the GUI (redundant junctions merged, segments at shared pads joined), so \
      re-read new net segments before referencing their junctions. Schematic and \
      symbol positions must be on the 2.54 mm grid. Use it for everything \
      without a dedicated tool: e.g. planes, keep-out zones, board/schematic texts, \
      polygons, holes, cutouts, device name/value texts (with 'device'), custom wires, \
      and any symbol/package/component item. Placeholders avoid UUID handling: '$new' \
      or '$new:<name>' (new UUID), '$net:GND', '$part:U1', '$symbol:U1A', \
      '$pin:U1.VCC', '$pad:U1.3' (board) or '$pad:3' (package), '$signal:VCC', \
      '$footprint:default', '$variant:default'. See help('sexpr') for templates of all \
      item types. For library elements, 'set' changes properties/metadata (and for \
      devices the pinout and parts), and the library element check runs afterwards.",
    schema: obj(
      vec![
        ("target", e(&["schematic", "board", "library_element"], "What to edit")),
        ("project", project_sel()),
        ("sheet", sheet_sel()),
        ("board", board_sel()),
        ("element", element_sel()),
        ("type", e(&["symbol", "package", "component", "device"], "Type of the library element, to open it if it is not open yet")),
        ("footprint", s("Package editors: name or UUID of the footprint whose items are edited (pads, polygons, circles, stroke_texts, zones, holes); omit for package-level items ('pad', 'footprint')")),
        ("variant", s("Component editors: name or UUID of the symbol variant whose gates are edited; omit for 'signal' and 'variant' items")),
        ("device", s("Boards: designator of the device whose stroke texts are edited")),
        ("add", s("New items as S-expression text, e.g. '(text $new (layer sch_documentation) ...)'")),
        ("update", s("Modified items as S-expression text (complete items with their existing UUIDs)")),
        ("remove", a(s(""), "UUIDs (or placeholders like '$part:R1' for a board device) of items to remove")),
        ("set", json!({"type": "object", "description": "Library elements only: properties to set, e.g. {\"name\": ..., \"description\": ..., \"keywords\": ..., \"author\": ..., \"version\": ..., \"deprecated\": ..., \"categories\": [names or UUIDs]}; packages: assembly_type ('smt', 'tht', 'mixed', 'none', 'other'), min_copper_clearance (mm); components: prefix, default_value, schematic_only, attributes [{name, type, value, unit}]; devices: component, package (names or UUIDs), pinout {\"<pad name>\": \"<signal name>\" or null}, parts [{mpn, manufacturer}]"})),
      ],
      &["target"],
    ),
    read_only: false,
    handler: edit,
  });
  tools.push(Tool {
    name: "undo",
    description: "Undo (or redo) the last change(s) of a project (including all its \
      schematics and boards) or of a library element editor. Every tool call that \
      modifies something is one (sometimes a few) undo steps.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("element", s("Name or UUID of a library element editor (instead of a project)")),
        ("redo", b("Redo instead of undo, default false")),
        ("steps", int("Number of steps, default 1")),
      ],
      &[],
    ),
    read_only: false,
    handler: undo,
  });
  tools.push(Tool {
    name: "run_checks",
    description: "Run the electrical rule check of a project ('erc'), the design rule \
      check of a board ('drc', rebuilds planes first; 'quick' for only the most important \
      checks) or the check of a library element editor ('library'). Returns the \
      messages with id, severity and location (center and size in mm). Approved \
      messages are hidden unless 'include_approved'. Fix the messages, or explain \
      intended ones to the user; only if the user agrees that they are acceptable, \
      approve them with 'approve' (the ids of the last run of the same check). Also returns \
      'guideline_warnings' (design conventions not covered by LibrePCB, e.g. net \
      labels, grid, trace angles, silkscreen visibility): fix them too before \
      finishing.",
    schema: obj(
      vec![
        ("check", e(&["erc", "drc", "library"], "Which check")),
        ("project", project_sel()),
        ("board", board_sel()),
        ("element", element_sel()),
        ("type", e(&["symbol", "package", "component", "device"], "Type of the library element, to open it if it is not open yet")),
        ("quick", b("DRC only: run only the most important checks (faster), default false")),
        ("include_approved", b("Include approved messages, default false")),
        ("details", b("Include the detailed description of each message, default false")),
        ("approve", a(s(""), "Ids of messages (from the last run of this check) to approve before running the check. Only if the user agrees")),
        ("unapprove", a(s(""), "Ids of approved messages (from the last run of this check) to unapprove before running the check")),
      ],
      &["check"],
    ),
    read_only: false,
    handler: run_checks,
  });
  tools.push(Tool {
    name: "render",
    description: "Render a schematic sheet, a board (top or bottom side, optionally \
      realistic) or an open symbol/package editor as PNG image, to review the design \
      visually. Optionally only a 'region' (e.g. at a higher 'dpi' to read details). \
      The result contains the mm coordinates of the image corners (y axis up in LibrePCB \
      coordinates, down in the image). Use 'layers' to render only some layers (names \
      from 'list_layers').",
    schema: obj(
      vec![
        ("target", e(&["schematic", "board", "library_element"], "What to render")),
        ("project", project_sel()),
        ("sheet", sheet_sel()),
        ("board", board_sel()),
        ("element", element_sel()),
        ("type", e(&["symbol", "package", "component", "device"], "Type of the library element, to open it if it is not open yet")),
        ("footprint", s("Packages: footprint name or UUID; default: the one shown in the editor")),
        ("region", a(super::pt(""), "Two opposite corners [[x1, y1], [x2, y2]] in mm; default: everything")),
        ("bottom", b("Boards: show the bottom side (mirrored, as seen from below), default false")),
        ("realistic", b("Boards: realistic rendering (solder resist, silkscreen, copper finish), default false")),
        ("dpi", int("Maximum resolution, default 300 (reduced automatically to respect 'max_size')")),
        ("max_size", int("Maximum size of the longest image side in pixels, default 1500 (max. 4000). Render a 'region' to see details at a higher resolution")),
        ("layers", a(s(""), "Layers to render, top-most first, e.g. 'top_cu', 'top_legend', 'brd_outlines', 'sym_outlines', or color roles without layer like 'board_vias', 'schematic_wires' (see list_layers); default: all")),
        ("list_layers", b("Only list the available layer names instead of rendering")),
      ],
      &["target"],
    ),
    read_only: true,
    handler: render,
  });
  tools.push(Tool {
    name: "show",
    description: "Show a schematic sheet or board (2D or 3D) to the user in LibrePCB \
      (opens or switches to its tab), and/or set the follow mode. Follow mode (enabled by \
      default): before a tool modifies a schematic or board, LibrePCB switches to it if \
      it is another one than the last modified one, so the user can watch live. Disable \
      it ('follow': false) if the user does not want LibrePCB to switch tabs.",
    schema: obj(
      vec![
        ("target", e(&["schematic", "board", "board_3d"], "What to show now")),
        ("project", project_sel()),
        ("sheet", sheet_sel()),
        ("board", board_sel()),
        ("follow", b("Enable or disable the follow mode")),
      ],
      &[],
    ),
    read_only: false,
    handler: show,
  });
  tools.push(Tool {
    name: "output_jobs_run",
    description: "Generate the production data of a project (Gerber/Excellon, assembly \
      and schematic PDFs, pick&place, BOM, archives, ...) into its output directory. \
      Adds the default output jobs if the project has none yet (save the project to \
      keep them) and rebuilds the planes of all boards first. Run the ERC and DRC \
      before. This blocks LibrePCB while running.",
    schema: obj(
      vec![
        ("project", project_sel()),
        ("jobs", a(s(""), "Names or UUIDs of the jobs to run; default: all")),
      ],
      &[],
    ),
    read_only: false,
    handler: output_jobs_run,
  });
  tools.push(Tool {
    name: "rpc_call",
    description: "Last resort: call a low-level LibrePCB RPC method directly, for \
      functionality no other tool provides. Units are nanometers and microdegrees (not \
      mm/degrees!), editors are addressed by opaque 'obj' handles (from e.g. \
      '~ProjectEditor.list'). See help('rpc') and help('rpc:<Class>').",
    schema: obj(
      vec![
        ("method", s("Method, e.g. '~ProjectEditor.list'")),
        ("params", json!({"type": "object", "description": "Named parameters"})),
      ],
      &["method"],
    ),
    read_only: false,
    handler: rpc_call,
  });
}

/// The `status` tool.
fn status(ctx: &Ctx, args: &J) -> R<Out> {
  if opt_bool(args, "reconnect")?.unwrap_or(false) {
    ctx.session.reconnect();
  }
  if let Err(err) = ctx.session.client() {
    let (state, _) = ctx.session.status();
    return Ok(Out::Json(json!({"connection": state, "error": err.0})));
  }
  let (state, version) = ctx.session.status();
  let mut projects = Vec::new();
  let list = ctx.rpc("~ProjectEditor/list", json!({}))?;
  for p in list["projects"].as_array().into_iter().flatten() {
    let d = ctx.rpc("~ProjectEditor/get", json!({"obj": p["obj"]}))?;
    let undo = ctx
      .rpc("~UndoStack/get", json!({"obj": p["obj"]}))
      .unwrap_or(J::Null);
    let names = |key: &str| -> Vec<J> {
      d[key]
        .as_array()
        .into_iter()
        .flatten()
        .map(|i| {
          if i["current"] == json!(true) {
            json!(format!("{} (current)", i["name"].as_str().unwrap_or("")))
          } else {
            i["name"].clone()
          }
        })
        .collect()
    };
    projects.push(json!({
      "name": d["name"], "path": d["path"], "version": d["version"],
      "current": p["current"], "unsaved_changes": d["dirty"],
      "sheets": names("sheets"), "boards": names("boards"),
      "undo": undo["prev"], "redo": undo["next"],
    }));
  }
  let editors: Vec<J> = model::editors(ctx)?
    .iter()
    .map(|e| {
      json!({
        "type": e["type"], "name": e["name"], "uuid": e["uuid"], "library": e["library"],
        "current": e["current"], "unsaved_changes": e["dirty"], "never_saved": e["new"],
        "writable": e["writable"],
      })
    })
    .collect();
  Ok(Out::Json(json!({
    "connection": state, "librepcb_version": version,
    "projects": projects, "library_editors": editors,
    "follow": ctx.session.follow(),
  })))
}

/// Show a schematic or board, and/or set the follow mode.
fn show(ctx: &Ctx, args: &J) -> R<Out> {
  if let Some(follow) = opt_bool(args, "follow")? {
    ctx.session.set_follow(follow);
  }
  let target = opt_str(args, "target")?;
  if let Some(target) = target {
    let prj = model::project(ctx, args)?;
    let (method, obj, view_3d) = match target {
      "schematic" => (
        "~SchematicEditor/show",
        prj.sheet(args)?["obj"].clone(),
        false,
      ),
      "board" | "board_3d" => (
        "~BoardEditor/show",
        prj.board(args)?["obj"].clone(),
        target == "board_3d",
      ),
      _ => bail!("Unknown target '{target}'."),
    };
    let mut params = json!({"obj": obj});
    if view_3d {
      params["view_3d"] = json!(true);
    }
    ctx.rpc(method, params)?;
    ctx.session.set_shown(&to_mp(&obj));
  } else if args.get("follow").is_none() {
    bail!("Pass 'target' and/or 'follow'.");
  }
  Ok(Out::Json(
    json!({"shown": target, "follow": ctx.session.follow()}),
  ))
}

/// Filter the top-level items of a document.
fn filter(root: &S, args: &J) -> R<Vec<S>> {
  let types: Vec<&str> = util::arr(args, "types")?
    .iter()
    .filter_map(J::as_str)
    .collect();
  let uuids: Vec<&str> = util::arr(args, "uuids")?
    .iter()
    .filter_map(J::as_str)
    .collect();
  if !uuids.is_empty() {
    return uuids
      .iter()
      .map(|u| {
        root
          .find_uuid(u)
          .cloned()
          .ok_or_else(|| ToolError(format!("No item with UUID {u} found.")))
      })
      .collect();
  }
  if !types.is_empty() {
    return Ok(
      root
        .children()
        .iter()
        .filter(|c| types.contains(&c.name()))
        .cloned()
        .collect(),
    );
  }
  Ok(vec![root.clone()])
}

/// The `get_content` tool.
fn get_content(ctx: &Ctx, args: &J) -> R<Out> {
  let what = req_str(args, "what")?;
  let root = match what {
    "schematic" | "board" | "circuit" => {
      let prj = model::project(ctx, args)?;
      match what {
        "schematic" => {
          let sheet = prj.sheet(args)?;
          content(
            &ctx.rpc("~SchematicEditor/get", json!({"obj": sheet["obj"]}))?,
          )?
        }
        "board" => {
          let board = prj.board(args)?;
          content(&ctx.rpc("~BoardEditor/get", json!({"obj": board["obj"]}))?)?
        }
        _ => content(
          &ctx.rpc("~ProjectEditor/get_circuit", json!({"obj": prj.obj}))?,
        )?,
      }
    }
    "library_element" => {
      let ed = model::editor(ctx, args)?;
      content(
        &ctx.rpc("~LibraryElementEditor/get", json!({"obj": ed["obj"]}))?,
      )?
    }
    "project_library_element" => {
      let prj = model::project(ctx, args)?;
      let ty = req_str(args, "type")?;
      let uuid = req_str(args, "element")?;
      content(&ctx.rpc(
        "~ProjectEditor/get_library_element",
        json!({"obj": prj.obj, "type": ty, "uuid": uuid}),
      )?)?
    }
    _ => bail!("Invalid 'what'."),
  };
  let items = filter(&root, args)?;
  if items.is_empty() {
    let mut available: Vec<&str> = root
      .children()
      .iter()
      .filter(|c| matches!(c, S::L(..)))
      .map(S::name)
      .collect();
    available.sort();
    available.dedup();
    return Ok(Out::Text(format!(
      "No items of the requested types exist. Item types present: {}.",
      available.join(", ")
    )));
  }
  let mut text = items.iter().map(S::to_text).collect::<Vec<_>>().join("\n");
  let max = args["max_chars"].as_u64().unwrap_or(30000) as usize;
  if text.len() > max {
    let mut cut = max;
    while !text.is_char_boundary(cut) {
      cut -= 1;
    }
    text.truncate(cut);
    text.push_str(&format!(
      "\n... [truncated at {max} characters; use 'types' or 'uuids' to get specific items]"
    ));
  }
  Ok(Out::Text(text))
}

/// Parse an S-expression argument (string) into items.
fn sexpr_arg(args: &J, key: &str) -> R<Vec<S>> {
  match args.get(key) {
    None | Some(J::Null) => Ok(Vec::new()),
    Some(J::String(text)) => sexpr::parse(text)
      .map_err(|e| ToolError(format!("Invalid '{key}': {}", e.0))),
    Some(J::Array(items)) => {
      let mut all = Vec::new();
      for item in items {
        let Some(text) = item.as_str() else {
          bail!("'{key}' must be S-expression text.");
        };
        all.extend(
          sexpr::parse(text)
            .map_err(|e| ToolError(format!("Invalid '{key}': {}", e.0)))?,
        );
      }
      Ok(all)
    }
    Some(_) => bail!("'{key}' must be S-expression text."),
  }
}

/// Find a child item (footprint/variant) of a library element by name or
/// UUID.
fn lib_child_uuid(content: &S, ty: &str, sel: &str) -> R<String> {
  content
    .all(ty)
    .find(|c| {
      c.uuid() == sel || c.val("name").is_some_and(|n| util::eq_ci(n, sel))
    })
    .map(|c| c.uuid().to_string())
    .ok_or_else(|| ToolError(format!("No {ty} '{sel}' found.")))
}

/// The `edit` tool.
fn edit(ctx: &Ctx, args: &J) -> R<Out> {
  let target = req_str(args, "target")?;
  let mut result = Map::new();
  let (method, obj_handle, scope, extra) = match target {
    "schematic" => {
      let prj = model::project(ctx, args)?;
      let sheet = prj.sheet(args)?;
      let scope = Scope::Schematic {
        prj: prj.obj.clone(),
        sheet: sheet["obj"].clone(),
      };
      (
        "~SchematicEditor/edit",
        sheet["obj"].clone(),
        scope,
        Map::new(),
      )
    }
    "board" => {
      let prj = model::project(ctx, args)?;
      let board = prj.board(args)?;
      let mut extra = Map::new();
      if let Some(des) = opt_str(args, "device")? {
        let circuit = model::Circuit::load(ctx, &prj.obj)?;
        extra.insert("device".into(), json!(circuit.comp(des)?.uuid));
      }
      let scope = Scope::Board {
        prj: prj.obj.clone(),
        board: board["obj"].clone(),
      };
      ("~BoardEditor/edit", board["obj"].clone(), scope, extra)
    }
    "library_element" => {
      let ed = model::editor(ctx, args)?;
      if let Some(set) = args.get("set").filter(|v| !v.is_null()) {
        super::libcreate::set_properties(ctx, &ed, set)?;
        result.insert("properties_set".into(), json!(true));
      }
      let data = content(
        &ctx.rpc("~LibraryElementEditor/get", json!({"obj": ed["obj"]}))?,
      )?;
      let mut extra = Map::new();
      let method = match ed["type"].as_str().unwrap_or("") {
        "symbol" => "~SymbolEditor/edit",
        "package" => {
          if let Some(fpt) = opt_str(args, "footprint")? {
            extra.insert(
              "footprint".into(),
              json!(lib_child_uuid(&data, "footprint", fpt)?),
            );
          }
          "~PackageEditor/edit"
        }
        "component" => {
          if let Some(v) = opt_str(args, "variant")? {
            extra.insert(
              "variant".into(),
              json!(lib_child_uuid(&data, "variant", v)?),
            );
          }
          "~ComponentEditor/edit"
        }
        _ => "",
      };
      (method, ed["obj"].clone(), Scope::Library(data), extra)
    }
    _ => bail!("Invalid 'target'."),
  };
  let mut add = sexpr_arg(args, "add")?;
  let mut update = sexpr_arg(args, "update")?;
  // Schematics and symbols must stay on the grid.
  let grid_items: &[&str] = match method {
    "~SchematicEditor/edit" => &["junction", "label"],
    "~SymbolEditor/edit" => &["pin"],
    _ => &[],
  };
  for item in add.iter().chain(update.iter()) {
    check_grid(item, grid_items)?;
  }
  let mut remove: Vec<S> = util::arr(args, "remove")?
    .iter()
    .map(|v| {
      v.as_str()
        .map(|s| S::A(s.to_string()))
        .ok_or_else(|| ToolError::from("'remove' must contain strings."))
    })
    .collect::<R<_>>()?;
  let has_items = !(add.is_empty() && update.is_empty() && remove.is_empty());
  if has_items {
    if method.is_empty() {
      bail!("Devices have no items, use 'set' (pinout, parts) instead.");
    }
    let mut refs = Refs::new(ctx, scope);
    let r = (|| -> R<()> {
      refs.substitute(&mut add)?;
      refs.substitute(&mut update)?;
      refs.substitute(&mut remove)?;
      let mut params: Vec<(Mp, Mp)> = vec![
        ("obj".into(), to_mp(&obj_handle)),
        ("add".into(), Mp::Array(add.iter().map(S::to_mp).collect())),
        (
          "update".into(),
          Mp::Array(update.iter().map(S::to_mp).collect()),
        ),
        (
          "remove".into(),
          Mp::Array(remove.iter().map(S::to_mp).collect()),
        ),
      ];
      for (k, v) in &extra {
        params.push((k.as_str().into(), to_mp(v)));
      }
      ctx.rpc_mp(method, Mp::Map(params))?;
      Ok(())
    })();
    if let Err(e) = r {
      // Nothing was changed, so remove the nets created for it.
      refs.rollback();
      return Err(e);
    }
    result.insert("ok".into(), json!(true));
    result.insert(
      "counts".into(),
      json!({"added": add.len(), "updated": update.len(), "removed": remove.len()}),
    );
    refs.report(&mut result);
  } else if !result.contains_key("properties_set") {
    bail!("Nothing to do: pass 'add', 'update', 'remove' (or 'set' for library elements).");
  }
  if target == "library_element" {
    result.insert("check".into(), check_summary(ctx, &obj_handle)?);
  }
  Ok(Out::Json(J::Object(result)))
}

/// Check that the positions of the given item types (recursively) are on
/// the 2.54 mm grid.
fn check_grid(node: &S, types: &[&str]) -> R<()> {
  if types.contains(&node.name()) {
    if let Some(p) = node.point("position") {
      if !(util::on_grid(p[0]) && util::on_grid(p[1])) {
        let (s, _) = util::snap(p, "");
        bail!(
          "The position [{}, {}] of {} {} is not on the 2.54 mm grid (nearest: \
           [{}, {}]). Schematic wires, labels and symbol pins must be on the grid.",
          util::fmt(p[0]),
          util::fmt(p[1]),
          node.name(),
          node.uuid(),
          util::fmt(s[0]),
          util::fmt(s[1])
        );
      }
    }
  }
  for c in node.children() {
    check_grid(c, types)?;
  }
  Ok(())
}

/// Run the library element check and summarize it.
pub fn check_summary(ctx: &Ctx, handle: &J) -> R<J> {
  let r = ctx.rpc("~RuleCheck/run", json!({"obj": handle}))?;
  let msgs: Vec<J> = r["messages"]
    .as_array()
    .into_iter()
    .flatten()
    .filter(|m| m["approved"] != json!(true))
    .map(|m| {
      json!(format!(
        "{}: {}",
        m["severity"].as_str().unwrap_or(""),
        m["message"].as_str().unwrap_or("")
      ))
    })
    .collect();
  let mut msgs = msgs;
  if msgs
    .iter()
    .any(|m| m.as_str().is_some_and(|m| m.contains("No categories set")))
  {
    msgs.push(json!(
      "hint: set categories with the 'categories' argument of the *_create tools, \
       or with edit target 'library_element' ('type', 'element') and set \
       {\"categories\": [...]} plus library_element_save; find categories with \
       library_search type 'component_category' / 'package_category'"
    ));
  }
  Ok(if msgs.is_empty() {
    json!("no issues")
  } else {
    json!(msgs)
  })
}

/// The `undo` tool.
fn undo(ctx: &Ctx, args: &J) -> R<Out> {
  let handle = if args.get("element").is_some_and(|v| !v.is_null()) {
    model::editor(ctx, args)?["obj"].clone()
  } else {
    model::project(ctx, args)?.obj
  };
  let redo = opt_bool(args, "redo")?.unwrap_or(false);
  let steps = args["steps"].as_u64().unwrap_or(1).clamp(1, 100);
  let method = if redo {
    "~UndoStack/redo"
  } else {
    "~UndoStack/undo"
  };
  let mut done = Vec::new();
  for _ in 0..steps {
    let before = ctx.rpc("~UndoStack/get", json!({"obj": handle}))?;
    let text = if redo {
      before["next"].clone()
    } else {
      before["prev"].clone()
    };
    if text.is_null() {
      break;
    }
    ctx.rpc(method, json!({"obj": handle}))?;
    done.push(text);
  }
  if done.is_empty() {
    bail!("Nothing to {}.", if redo { "redo" } else { "undo" });
  }
  let state = ctx.rpc("~UndoStack/get", json!({"obj": handle}))?;
  Ok(Out::Json(json!({
    if redo { "redone" } else { "undone" }: done,
    "next_undo": state["prev"], "next_redo": state["next"],
  })))
}

/// Determine the handle for rule checks, rendering etc.
fn target_handle(ctx: &Ctx, args: &J, target: &str) -> R<J> {
  Ok(match target {
    "erc" => model::project(ctx, args)?.obj,
    "schematic" => model::project(ctx, args)?.sheet(args)?["obj"].clone(),
    "drc" | "board" => model::project(ctx, args)?.board(args)?["obj"].clone(),
    _ => model::editor(ctx, args)?["obj"].clone(),
  })
}

/// A compact location (bounding box) of rule check locations.
fn location(locations: &J) -> J {
  let mut pts = Vec::new();
  for path in locations.as_array().into_iter().flatten() {
    for v in path.as_array().into_iter().flatten() {
      pts.push(pt(v));
    }
  }
  if pts.is_empty() {
    return J::Null;
  }
  let (mut x0, mut y0, mut x1, mut y1) =
    (f64::MAX, f64::MAX, f64::MIN, f64::MIN);
  for p in &pts {
    x0 = x0.min(p[0]);
    y0 = y0.min(p[1]);
    x1 = x1.max(p[0]);
    y1 = y1.max(p[1]);
  }
  json!({
    "center": [util::round((x0 + x1) / 2.0), util::round((y0 + y1) / 2.0)],
    "size": [util::round(x1 - x0), util::round(y1 - y0)],
  })
}

/// The `run_checks` tool.
fn run_checks(ctx: &Ctx, args: &J) -> R<Out> {
  let check = req_str(args, "check")?;
  let handle = target_handle(ctx, args, check)?;
  let mut params = json!({"obj": handle});
  if check == "drc" && opt_bool(args, "quick")?.unwrap_or(false) {
    params["quick"] = json!(true);
  }
  for (key, approved) in [("approve", true), ("unapprove", false)] {
    let ids = util::arr(args, key)?;
    if !ids.is_empty() {
      ctx.rpc(
        "~RuleCheck/set",
        json!({"obj": handle, "messages": ids, "approved": approved}),
      )?;
    }
  }
  let r = ctx.rpc("~RuleCheck/run", params)?;
  let include_approved = opt_bool(args, "include_approved")?.unwrap_or(false);
  let details = opt_bool(args, "details")?.unwrap_or(false);
  let all = r["messages"].as_array().cloned().unwrap_or_default();
  let mut counts: Map<String, J> = Map::new();
  let mut messages = Vec::new();
  let mut approved_count = 0;
  for m in &all {
    if m["approved"] == json!(true) {
      approved_count += 1;
      if !include_approved {
        continue;
      }
    }
    let sev = m["severity"].as_str().unwrap_or("?").to_string();
    *counts.entry(sev.clone()).or_insert(json!(0)) =
      json!(counts.get(&sev).and_then(J::as_u64).unwrap_or(0) + 1);
    let mut msg =
      json!({"id": m["obj"], "severity": sev, "message": m["message"]});
    let loc = location(&m["locations"]);
    if !loc.is_null() {
      msg["location"] = loc;
    }
    if m["approved"] == json!(true) {
      msg["approved"] = json!(true);
    }
    if details && !m["description"].is_null() {
      msg["description"] = m["description"].clone();
    }
    messages.push(msg);
  }
  let mut result = json!({"counts": counts, "approved_hidden": if include_approved { 0 } else { approved_count }, "messages": messages});
  // Guideline checks of the MCP server (conventions not covered by LibrePCB).
  let guidelines = match check {
    "erc" => super::lint::schematic(ctx, &model::project(ctx, args)?)?,
    "drc" => {
      let prj = model::project(ctx, args)?;
      let board = prj.board(args)?;
      super::board::lint(ctx, &prj, &board)?
    }
    _ => super::lint::library(ctx, &handle)?,
  };
  if !guidelines.is_empty() {
    result["guideline_warnings"] = json!(guidelines);
  }
  Ok(Out::Json(result))
}

/// The color role of a layer (e.g. 'top_cu' -> 'board_copper_top'); other
/// names (e.g. color roles like 'board_vias') are returned unchanged.
fn color_role(layer: &str) -> String {
  let inner = layer
    .strip_prefix("in")
    .and_then(|l| l.strip_suffix("_cu"))
    .filter(|n| n.parse::<u32>().is_ok());
  let side = |l: &str| match l {
    "cu" => "copper".to_string(),
    l => l.to_string(),
  };
  if let Some(n) = inner {
    format!("board_copper_inner_{n}")
  } else if let Some(l) = layer.strip_prefix("top_") {
    format!("board_{}_top", side(l))
  } else if let Some(l) = layer.strip_prefix("bot_") {
    format!("board_{}_bottom", side(l))
  } else if layer == "brd_cutouts" {
    "board_outlines".to_string()
  } else if let Some(l) = layer.strip_prefix("brd_") {
    format!("board_{l}")
  } else if let Some(l) = layer
    .strip_prefix("sch_")
    .or_else(|| layer.strip_prefix("sym_"))
  {
    format!("schematic_{l}")
  } else {
    layer.to_string()
  }
}

/// The `render` tool.
fn render(ctx: &Ctx, args: &J) -> R<Out> {
  let target = req_str(args, "target")?;
  let handle = target_handle(ctx, args, target)?;
  let realistic = opt_bool(args, "realistic")?.unwrap_or(false);
  if opt_bool(args, "list_layers")?.unwrap_or(false) {
    let r = ctx.rpc(
      "~GraphicsExport/get_layers",
      json!({"obj": handle, "realistic": realistic}),
    )?;
    let names: Vec<J> = r["layers"]
      .as_array()
      .into_iter()
      .flatten()
      .map(|l| l["name"].clone())
      .collect();
    return Ok(Out::Json(json!({"layers": names})));
  }
  let dpi = args["dpi"].as_u64().unwrap_or(300).clamp(10, 2400);
  let max_size = args["max_size"].as_u64().unwrap_or(1500).clamp(100, 4000);
  let background = if target == "board" && !realistic {
    "#000000"
  } else {
    "#ffffff"
  };
  let mut params = json!({
    "obj": handle, "format": "png", "dpi": dpi, "max_size": max_size,
    "background": background,
  });
  if target == "board" {
    params["flip"] = json!(opt_bool(args, "bottom")?.unwrap_or(false));
    params["realistic"] = json!(realistic);
  }
  if let Some(region) = args.get("region").and_then(J::as_array) {
    if region.len() != 2 {
      bail!("'region' must be two corners [[x1, y1], [x2, y2]].");
    }
    let p0 = util::point(&region[0], "region")?;
    let p1 = util::point(&region[1], "region")?;
    params["region"] = json!([
      [util::nm(p0[0]), util::nm(p0[1])],
      [util::nm(p1[0]), util::nm(p1[1])]
    ]);
  }
  let layers = util::arr(args, "layers")?;
  if !layers.is_empty() {
    params["layers"] = J::Array(
      layers
        .iter()
        .map(|l| json!({"name": color_role(l.as_str().unwrap_or(""))}))
        .collect(),
    );
  } else if target == "board" && realistic {
    // Only the layers of the visible side (not the mirrored other side).
    let side = if params["flip"] == json!(true) {
      "bot"
    } else {
      "top"
    };
    let mut layers = vec![json!({"name": color_role("brd_outlines")})];
    layers.extend(
      ["cu", "stop_mask", "legend", "solder_paste"]
        .map(|l| json!({"name": color_role(&format!("{side}_{l}"))})),
    );
    params["layers"] = J::Array(layers);
  }
  if let Some(fpt) = opt_str(args, "footprint")? {
    let ed = model::editor(ctx, args)?;
    let data = content(
      &ctx.rpc("~LibraryElementEditor/get", json!({"obj": ed["obj"]}))?,
    )?;
    params["footprint"] = json!(lib_child_uuid(&data, "footprint", fpt)?);
  }
  let r = ctx.rpc_mp("~GraphicsExport/run", to_mp(&params))?;
  let mut images = Vec::new();
  if let Some(files) = crate::rpc::get(&r, "files").and_then(Mp::as_array) {
    for f in files {
      if let Mp::Binary(data) = f {
        images.push((data.clone(), "image/png".to_string()));
      }
    }
  }
  if images.is_empty() {
    bail!("LibrePCB returned no image.");
  }
  let r = to_json(&r);
  let regions: Vec<J> = r["regions"]
    .as_array()
    .into_iter()
    .flatten()
    .map(|reg| json!({"top_left_mm": pt(&reg["top_left"]), "bottom_right_mm": pt(&reg["bottom_right"])}))
    .collect();
  // The resolution actually used (older LibrePCB versions without
  // `max_size` support do not report it).
  let used_dpi = r["dpi"].as_u64().unwrap_or(dpi);
  let mut info = json!({"dpi": used_dpi, "regions": regions});
  if used_dpi < dpi {
    info["note"] = json!(format!(
      "Resolution reduced from {dpi} to {used_dpi} dpi to respect max_size \
       ({max_size} px); render a smaller 'region' for details."
    ));
  }
  if let Some(errors) = r["errors"].as_array().filter(|e| !e.is_empty()) {
    info["errors"] = J::Array(errors.clone());
  }
  Ok(Out::Images(images, info))
}

/// The `output_jobs_run` tool.
fn output_jobs_run(ctx: &Ctx, args: &J) -> R<Out> {
  let prj = model::project(ctx, args)?;
  let mut jobs =
    ctx.rpc("~OutputJobs/list", json!({"obj": prj.obj}))?["jobs"].clone();
  let mut notes = Vec::new();
  if jobs.as_array().is_none_or(Vec::is_empty) {
    jobs = ctx.rpc("~OutputJobs/add_defaults", json!({"obj": prj.obj}))?
      ["jobs"]
      .clone();
    notes.push(
      "The default output jobs were added; save the project to keep them.",
    );
  }
  let mut selected = Vec::new();
  for name in util::arr(args, "jobs")? {
    let name = name.as_str().unwrap_or("");
    let job = jobs.as_array().into_iter().flatten().find(|j| {
      j["uuid"] == name
        || j["name"].as_str().is_some_and(|n| util::eq_ci(n, name))
    });
    match job {
      Some(j) => selected.push(j["uuid"].clone()),
      None => {
        let names: Vec<&str> = jobs
          .as_array()
          .into_iter()
          .flatten()
          .filter_map(|j| j["name"].as_str())
          .collect();
        bail!("No output job '{name}'. Available: {}", names.join(", "));
      }
    }
  }
  for board in prj.boards() {
    ctx.rpc("~BoardEditor/rebuild_planes", json!({"obj": board["obj"]}))?;
  }
  let mut params = json!({"obj": prj.obj});
  if !selected.is_empty() {
    params["jobs"] = J::Array(selected);
  }
  let r = ctx.rpc("~OutputJobs/run", params)?;
  let dir = r["directory"].as_str().unwrap_or("").to_string();
  let files: Vec<J> = r["paths"]
    .as_array()
    .into_iter()
    .flatten()
    .filter_map(J::as_str)
    .map(|p| {
      json!(p
        .strip_prefix(&dir)
        .unwrap_or(p)
        .trim_start_matches(['/', '\\']))
    })
    .collect();
  let count = files.len();
  Ok(Out::Json(json!({
    "directory": dir, "file_count": count,
    "files": files.into_iter().take(100).collect::<Vec<_>>(),
    "warnings": r["warnings"], "notes": notes,
    "jobs": jobs.as_array().into_iter().flatten().map(|j| j["name"].clone()).collect::<Vec<_>>(),
  })))
}

/// The `rpc_call` tool.
fn rpc_call(ctx: &Ctx, args: &J) -> R<Out> {
  let method = req_str(args, "method")?.replace('.', "/");
  let params = args.get("params").cloned().unwrap_or(json!({}));
  if ["initialize", "authenticate"].contains(&method.as_str()) {
    bail!("The method '{method}' is used internally by the MCP server.");
  }
  // Recursive queries can run forever and block LibrePCB.
  if method == "~WorkspaceDb/query_sql"
    && params["query"]
      .as_str()
      .is_some_and(|q| q.to_uppercase().contains("RECURSIVE"))
  {
    bail!("Recursive SQL queries are not allowed.");
  }
  Ok(Out::Json(ctx.rpc(&method, params)?))
}

#[cfg(test)]
mod tests {
  use super::*;

  #[test]
  fn test_color_role() {
    assert_eq!(color_role("top_cu"), "board_copper_top");
    assert_eq!(color_role("bot_legend"), "board_legend_bottom");
    assert_eq!(color_role("in2_cu"), "board_copper_inner_2");
    assert_eq!(color_role("brd_cutouts"), "board_outlines");
    assert_eq!(color_role("brd_plated_cutouts"), "board_plated_cutouts");
    assert_eq!(color_role("sym_pin_names"), "schematic_pin_names");
    assert_eq!(color_role("sch_frames"), "schematic_frames");
    assert_eq!(color_role("board_vias"), "board_vias");
  }
}
