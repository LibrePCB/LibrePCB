//! Documentation for the agent: the server instructions, the help topics
//! (also provided as MCP resources) and the MCP prompts.

use serde_json::{json, Value as J};

use crate::util::{ToolError, R};

/// The MCP server instructions.
pub const INSTRUCTIONS: &str = include_str!("../docs/instructions.md");

/// The generated RPC API reference.
const RPC_API: &str =
  include_str!("../../../dev/doxygen/pages/rpc_interface_api.md");

/// The help topics: (name, title, content).
pub fn topics() -> Vec<(&'static str, &'static str, &'static str)> {
  vec![
    (
      "workflow-project",
      "Workflow: complete PCB project",
      include_str!("../docs/workflow-project.md"),
    ),
    (
      "strategy",
      "Design guidelines: schematic and board layout, when to run checks",
      include_str!("../docs/strategy.md"),
    ),
    (
      "review",
      "Workflow: review a design (circuit and/or board)",
      include_str!("../docs/review.md"),
    ),
    (
      "workflow-library",
      "Workflow: library elements",
      include_str!("../docs/workflow-library.md"),
    ),
    (
      "sexpr",
      "S-expression item templates for 'edit'",
      include_str!("../docs/sexpr.md"),
    ),
    (
      "library-conventions",
      "Library conventions: naming, symbol pins/texts, package layers",
      include_str!("../docs/library-conventions.md"),
    ),
    ("layers", "Layer names", include_str!("../docs/layers.md")),
    (
      "conventions",
      "Conventions and pitfalls",
      include_str!("../docs/conventions.md"),
    ),
    ("rpc", "Low-level RPC API index (for rpc_call)", ""),
  ]
}

/// Get a help topic.
pub fn help(topic: &str) -> R<String> {
  let topic = topic.trim();
  if topic == "rpc" {
    return Ok(rpc_index());
  }
  if let Some(class) = topic.strip_prefix("rpc:") {
    return rpc_class(class);
  }
  for (name, _, content) in topics() {
    if name == topic {
      return Ok(content.to_string());
    }
  }
  let names: Vec<&str> = topics().iter().map(|t| t.0).collect();
  Err(ToolError(format!(
    "Unknown help topic '{topic}'. Topics: {}, rpc:<Class>",
    names.join(", ")
  )))
}

/// The MCP prompts (for `prompts/list`).
pub fn prompts() -> J {
  json!([{
    "name": "review",
    "title": "Review design",
    "description": "Review the circuit and/or the board of a LibrePCB project",
    "arguments": [{
      "name": "scope",
      "description": "What to review: 'circuit', 'board' or 'all' (default)",
      "required": false,
    }],
  }])
}

/// Get an MCP prompt with its arguments (for `prompts/get`).
pub fn prompt(name: &str, args: &J) -> R<J> {
  if name != "review" {
    return Err(ToolError(format!("Unknown prompt '{name}'.")));
  }
  let scope = match args["scope"].as_str().unwrap_or("").trim() {
    "" | "all" => "the circuit and the board",
    "circuit" | "schematic" => "the circuit (schematic)",
    "board" => "the board",
    other => return Err(ToolError(format!("Invalid scope '{other}'."))),
  };
  let text = format!(
    "Review {scope} of the current LibrePCB project as described below.\n\n{}",
    help("review")?
  );
  Ok(json!({
    "description": "Review design",
    "messages": [{"role": "user", "content": {"type": "text", "text": text}}],
  }))
}

/// The index of the RPC API: classes with their methods.
fn rpc_index() -> String {
  let mut out = String::from(
    "# RPC API index (for rpc_call)\n\nMethods are called as 'Class.method' \
     with named params, including the '~' prefix of unstable classes (e.g. \
     '~ProjectEditor.list'). Units: lengths in nanometers (1 mm = 1000000), \
     angles in microdegrees, points [x, y]. Editors are passed as opaque 'obj' \
     handles (from e.g. ~ProjectEditor.list / ~ProjectEditor.get). Values inside \
     sexpr trees are nested arrays [name, child...] with strings in mm/degrees. \
     Details per class: help('rpc:<Class>'), data types: help('rpc:Types').\n\n",
  );
  for line in RPC_API.lines() {
    if let Some(rest) = line.strip_prefix("## Class ") {
      out.push_str(&format!("\n{}:", rest.split(" {").next().unwrap_or(rest)));
    } else if let Some(rest) = line.strip_prefix("### ") {
      let name = rest.split(" {").next().unwrap_or(rest);
      if let Some((_, method)) = name.split_once('/') {
        out.push_str(&format!(" {method}"));
      }
    }
  }
  out.push('\n');
  out
}

/// The documentation of one RPC class (or the data types). Unstable classes
/// are also found without their `~` prefix.
fn rpc_class(class: &str) -> R<String> {
  let starts = if class.eq_ignore_ascii_case("types") {
    vec!["# Data Types".to_string()]
  } else {
    vec![format!("## Class {class} "), format!("## Class ~{class} ")]
  };
  let Some((begin, start)) = starts
    .iter()
    .find_map(|s| RPC_API.find(s.as_str()).map(|i| (i, s)))
  else {
    return Err(ToolError(format!(
      "Unknown RPC class '{class}', see help('rpc')."
    )));
  };
  let rest = &RPC_API[begin + start.len()..];
  let end = [rest.find("\n## Class "), rest.find("\n# ")]
    .into_iter()
    .flatten()
    .min()
    .unwrap_or(rest.len());
  Ok(format!("{start}{}", &rest[..end]))
}

#[cfg(test)]
mod tests {
  use super::*;

  #[test]
  fn test_help() {
    assert!(help("sexpr").unwrap().contains("netsegment"));
    assert!(help("rpc").unwrap().contains("~BoardEditor: create"));
    assert!(help("rpc:BoardEditor").unwrap().contains("get_pads"));
    assert!(help("rpc:~BoardEditor").unwrap().contains("get_pads"));
    assert!(!help("rpc:BoardEditor")
      .unwrap()
      .contains("~DeviceInstance/add"));
    assert!(help("rpc:Types").unwrap().contains("BoardPad"));
    assert!(help("foo").is_err());
  }

  #[test]
  fn test_prompt() {
    let p = prompt("review", &json!({"scope": "board"})).unwrap();
    let text = p["messages"][0]["content"]["text"].as_str().unwrap();
    assert!(text.starts_with("Review the board of"));
    assert!(text.contains("## Circuit"));
    assert!(prompt("review", &json!({})).is_ok());
    assert!(prompt("review", &json!({"scope": "foo"})).is_err());
    assert!(prompt("foo", &json!({})).is_err());
  }
}
