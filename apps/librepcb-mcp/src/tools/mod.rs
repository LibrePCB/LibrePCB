//! The MCP tools.

mod board;
mod clearance;
mod general;
mod libcreate;
mod library;
mod lint;
mod partinfo;
mod project;
mod schematic;
mod schlayout;

use serde_json::{json, Map, Value as J};

use crate::ctx::Ctx;
use crate::util::R;

/// The output of a tool.
pub enum Out {
  /// A JSON value (rendered compactly as text).
  Json(J),
  /// Plain text.
  Text(String),
  /// Images (data, MIME type) plus JSON information.
  Images(Vec<(Vec<u8>, String)>, J),
}

/// A tool handler.
pub type Handler = fn(&Ctx, &J) -> R<Out>;

/// An MCP tool.
pub struct Tool {
  /// Name.
  pub name: &'static str,
  /// Description.
  pub description: &'static str,
  /// JSON schema of the arguments.
  pub schema: J,
  /// Whether the tool does not modify anything.
  pub read_only: bool,
  /// The handler.
  pub handler: Handler,
}

/// All tools, in a logical order (the order of the workflow).
pub fn all() -> Vec<Tool> {
  let mut tools = Vec::new();
  general::register_first(&mut tools);
  library::register(&mut tools);
  libcreate::register(&mut tools);
  project::register(&mut tools);
  partinfo::register(&mut tools);
  schematic::register(&mut tools);
  board::register(&mut tools);
  general::register_last(&mut tools);
  tools
}

/// Run a tool, catching panics (the server must never crash).
pub fn run(tool: &Tool, ctx: &Ctx, args: &J) -> Result<Out, String> {
  validate(&tool.schema, args)?;
  let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
    (tool.handler)(ctx, args)
  }));
  match result {
    Ok(Ok(out)) => Ok(out),
    Ok(Err(e)) => Err(e.0),
    Err(_) => Err(format!(
      "Internal error in the MCP server (tool '{}' panicked). This is a \
       bug, please report it. Check the LibrePCB state with 'status'.",
      tool.name
    )),
  }
}

/// Minimal argument validation: Unknown and missing required top-level
/// arguments (gives the agent clear errors for typos).
fn validate(schema: &J, args: &J) -> Result<(), String> {
  let props = schema["properties"].as_object();
  if let (Some(props), Some(args)) = (props, args.as_object()) {
    for key in args.keys() {
      if !props.contains_key(key) {
        let known: Vec<&str> = props.keys().map(String::as_str).collect();
        return Err(format!(
          "Unknown argument '{key}'. Known arguments: {}",
          known.join(", ")
        ));
      }
    }
  }
  for req in schema["required"].as_array().into_iter().flatten() {
    let key = req.as_str().unwrap_or("");
    if args.get(key).is_none_or(J::is_null) {
      return Err(format!("Missing required argument '{key}'."));
    }
  }
  Ok(())
}

// ---------------------------------------------------------------------------
// Schema helpers
// ---------------------------------------------------------------------------

/// An object schema with properties and required keys.
pub fn obj(props: Vec<(&str, J)>, required: &[&str]) -> J {
  let mut map = Map::new();
  for (k, v) in props {
    map.insert(k.to_string(), v);
  }
  json!({
    "type": "object",
    "properties": map,
    "required": required,
    "additionalProperties": false,
  })
}

/// A string property.
pub fn s(desc: &str) -> J {
  json!({"type": "string", "description": desc})
}

/// A number property.
pub fn n(desc: &str) -> J {
  json!({"type": "number", "description": desc})
}

/// An integer property.
pub fn int(desc: &str) -> J {
  json!({"type": "integer", "description": desc})
}

/// A boolean property.
pub fn b(desc: &str) -> J {
  json!({"type": "boolean", "description": desc})
}

/// An enum property.
pub fn e(values: &[&str], desc: &str) -> J {
  json!({"type": "string", "enum": values, "description": desc})
}

/// An array property.
pub fn a(items: J, desc: &str) -> J {
  json!({"type": "array", "items": items, "description": desc})
}

/// A point property ([x, y] in mm).
pub fn pt(desc: &str) -> J {
  json!({
    "type": "array", "items": {"type": "number"}, "minItems": 2,
    "maxItems": 2, "description": format!("{desc} ([x, y] in mm)"),
  })
}

/// A path property (vertices [x, y] or [x, y, arc angle]).
pub fn path(desc: &str) -> J {
  a(
    json!({"type": "array", "items": {"type": "number"}, "minItems": 2, "maxItems": 3}),
    &format!(
      "{desc}: vertices [x, y] in mm, or [x, y, angle] for an arc with \
       this angle in degrees (counter-clockwise positive) to the next vertex"
    ),
  )
}

/// A name-or-index selector property.
pub fn sel(desc: &str) -> J {
  json!({"type": ["string", "integer"], "description": desc})
}

/// The `project` selector.
pub fn project_sel() -> J {
  sel("Project name, path or index; default: the current or only open project")
}

/// The `sheet` selector.
pub fn sheet_sel() -> J {
  sel("Schematic sheet name or index; default: the current or first one")
}

/// The `board` selector.
pub fn board_sel() -> J {
  sel("Board name or index; default: the current or first one")
}

/// The `element` selector of library element editors.
pub fn element_sel() -> J {
  s("Name or UUID of the library element (open editor); default: the editor currently shown")
}

#[cfg(test)]
mod tests {
  use super::*;

  /// The valid JSON schema types.
  const TYPES: &[&str] = &[
    "object", "array", "string", "number", "integer", "boolean", "null",
  ];

  /// Check a (sub)schema recursively: valid types, and required keys
  /// which exist as properties.
  fn check_schema(schema: &J, path: &str) {
    let types = match &schema["type"] {
      J::Array(types) => types.clone(),
      t => vec![t.clone()],
    };
    for t in types {
      assert!(
        TYPES.contains(&t.as_str().unwrap_or("")),
        "{path}: type {t}"
      );
    }
    let props = schema["properties"].as_object();
    for req in schema["required"].as_array().into_iter().flatten() {
      let key = req.as_str().unwrap_or("");
      assert!(props.is_some_and(|p| p.contains_key(key)), "{path}: {key}");
    }
    for (key, prop) in props.into_iter().flatten() {
      check_schema(prop, &format!("{path}.{key}"));
    }
    for key in ["items", "additionalProperties"] {
      if schema[key].is_object() {
        check_schema(&schema[key], &format!("{path}.{key}"));
      }
    }
  }

  #[test]
  fn test_tools() {
    let tools = all();
    let mut names: Vec<&str> = tools.iter().map(|t| t.name).collect();
    names.sort();
    names.dedup();
    assert_eq!(names.len(), tools.len(), "duplicate tool names");
    for tool in &tools {
      let name = tool.name;
      assert!(!tool.description.is_empty(), "{name}: no description");
      assert_eq!(tool.schema["type"], "object", "{name}");
      assert_eq!(tool.schema["additionalProperties"], false, "{name}");
      for (key, prop) in tool.schema["properties"].as_object().unwrap() {
        let desc = prop["description"].as_str().unwrap_or("");
        assert!(!desc.is_empty(), "{name}.{key}: no description");
      }
      check_schema(&tool.schema, name);
    }
  }
}
