//! Documentation for the agent: the server instructions and the help
//! topics (also provided as MCP resources).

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

/// The index of the RPC API: classes with their methods.
fn rpc_index() -> String {
  let mut out = String::from(
    "# RPC API index (for rpc_call)\n\nMethods are called as 'Class.method' \
     with named params. Units: lengths in nanometers (1 mm = 1000000), angles \
     in microdegrees, points [x, y]. Editors are passed as opaque 'obj' \
     handles (from e.g. ProjectEditor.list / ProjectEditor.get). Values inside \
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

/// The documentation of one RPC class (or the data types).
fn rpc_class(class: &str) -> R<String> {
  let start = if class.eq_ignore_ascii_case("types") {
    "# Data Types"
  } else {
    &format!("## Class {class} ")
  };
  let Some(begin) = RPC_API.find(start) else {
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
    assert!(help("rpc").unwrap().contains("BoardEditor: create"));
    assert!(help("rpc:BoardEditor").unwrap().contains("get_pads"));
    assert!(!help("rpc:BoardEditor")
      .unwrap()
      .contains("DeviceInstance/add"));
    assert!(help("rpc:Types").unwrap().contains("BoardPad"));
    assert!(help("foo").is_err());
  }
}
