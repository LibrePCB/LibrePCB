//! S-expressions: Text format (as shown to and written by the agent), the
//! RPC `S-Expression` representation (nested arrays) and tree query helpers.

use crate::bail;
use crate::rpc::Value as Mp;
use crate::util::{ToolError, R};

/// An S-expression node.
#[derive(Clone, Debug, PartialEq)]
pub enum S {
  /// A list `(name children...)`.
  L(String, Vec<S>),
  /// A token or string leaf (not distinguished by the RPC API).
  A(String),
}

impl S {
  /// The name of a list (empty for atoms).
  pub fn name(&self) -> &str {
    match self {
      S::L(n, _) => n,
      S::A(_) => "",
    }
  }

  /// The children of a list (empty for atoms).
  pub fn children(&self) -> &[S] {
    match self {
      S::L(_, c) => c,
      S::A(_) => &[],
    }
  }

  /// Mutable children of a list.
  pub fn children_mut(&mut self) -> Option<&mut Vec<S>> {
    match self {
      S::L(_, c) => Some(c),
      S::A(_) => None,
    }
  }

  /// The atom value (None for lists).
  pub fn atom(&self) -> Option<&str> {
    match self {
      S::A(a) => Some(a),
      S::L(..) => None,
    }
  }

  /// The first atom child, e.g. the UUID of `(pin <uuid> ...)`.
  pub fn first(&self) -> Option<&str> {
    self.children().iter().find_map(S::atom)
  }

  /// The UUID of the node (its first atom child), or "".
  pub fn uuid(&self) -> &str {
    self.first().unwrap_or("")
  }

  /// The first child list with the given name.
  pub fn child(&self, name: &str) -> Option<&S> {
    self.children().iter().find(|c| c.name() == name)
  }

  /// All child lists with the given name.
  pub fn all<'a>(&'a self, name: &'a str) -> impl Iterator<Item = &'a S> {
    self.children().iter().filter(move |c| c.name() == name)
  }

  /// The atoms of a child list, e.g. `["1.0", "2.0"]` of `(position 1 2)`.
  pub fn args(&self, name: &str) -> Vec<&str> {
    self
      .child(name)
      .map(|c| c.children().iter().filter_map(S::atom).collect())
      .unwrap_or_default()
  }

  /// The first atom of a child list, e.g. "R1" of `(name "R1")`.
  pub fn val(&self, name: &str) -> Option<&str> {
    self.child(name).and_then(S::first)
  }

  /// A numeric child value.
  pub fn num(&self, name: &str) -> Option<f64> {
    self.val(name).and_then(|v| v.parse().ok())
  }

  /// A boolean child value.
  pub fn flag(&self, name: &str) -> bool {
    self.val(name) == Some("true")
  }

  /// A point child value, e.g. `(position 1.0 2.0)`.
  pub fn point(&self, name: &str) -> Option<[f64; 2]> {
    let a = self.args(name);
    if a.len() >= 2 {
      Some([a[0].parse().ok()?, a[1].parse().ok()?])
    } else {
      None
    }
  }

  /// The vertices of a polygon-like node as [x, y, angle].
  pub fn vertices(&self) -> Vec<[f64; 3]> {
    self
      .all("vertex")
      .filter_map(|v| {
        let p = v.point("position")?;
        Some([p[0], p[1], v.num("angle").unwrap_or(0.0)])
      })
      .collect()
  }

  /// Replace (or append) the value(s) of a child list.
  pub fn set(&mut self, name: &str, values: &[&str]) {
    let node = S::L(
      name.into(),
      values.iter().map(|v| S::A(v.to_string())).collect(),
    );
    if let Some(children) = self.children_mut() {
      if let Some(c) = children.iter_mut().find(|c| c.name() == name) {
        *c = node;
      } else {
        children.push(node);
      }
    }
  }

  /// Find a node by UUID, recursively (depth-first).
  pub fn find_uuid(&self, uuid: &str) -> Option<&S> {
    for c in self.children() {
      if let S::L(..) = c {
        if c.first() == Some(uuid) {
          return Some(c);
        }
        if let Some(found) = c.find_uuid(uuid) {
          return Some(found);
        }
      }
    }
    None
  }

  /// Render as text, breaking lines for long lists.
  pub fn to_text(&self) -> String {
    let mut out = String::new();
    write_node(self, 0, &mut out);
    out
  }

  /// Render as text on a single line.
  pub fn to_line(&self) -> String {
    let mut out = String::new();
    write_inline(self, &mut out);
    out
  }

  /// Convert to the RPC representation.
  pub fn to_mp(&self) -> Mp {
    match self {
      S::A(a) => Mp::from(a.as_str()),
      S::L(n, c) => {
        let mut items = vec![Mp::from(n.as_str())];
        items.extend(c.iter().map(S::to_mp));
        Mp::Array(items)
      }
    }
  }

  /// Convert from the RPC representation.
  pub fn from_mp(value: &Mp) -> R<S> {
    match value {
      Mp::String(s) => Ok(S::A(s.as_str().unwrap_or("").to_string())),
      Mp::Array(items) => {
        let name = items.first().and_then(Mp::as_str).ok_or_else(|| {
          ToolError::from("Invalid S-Expression: list without name")
        })?;
        let children =
          items[1..].iter().map(S::from_mp).collect::<R<Vec<_>>>()?;
        Ok(S::L(name.to_string(), children))
      }
      Mp::Integer(i) => Ok(S::A(i.to_string())),
      Mp::F64(f) => Ok(S::A(f.to_string())),
      Mp::Boolean(b) => Ok(S::A(b.to_string())),
      _ => bail!("Invalid S-Expression received from LibrePCB."),
    }
  }
}

/// Maximum line width of rendered text.
const WIDTH: usize = 100;

/// Whether an atom needs quotes.
fn needs_quotes(a: &str) -> bool {
  a.is_empty()
    || !a.chars().all(|c| {
      c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.' | '+' | ':')
    })
}

/// Write an atom.
fn write_atom(a: &str, out: &mut String) {
  if needs_quotes(a) {
    out.push_str(&crate::util::q(a));
  } else {
    out.push_str(a);
  }
}

/// Write a node on one line.
fn write_inline(node: &S, out: &mut String) {
  match node {
    S::A(a) => write_atom(a, out),
    S::L(n, c) => {
      out.push('(');
      out.push_str(n);
      for child in c {
        out.push(' ');
        write_inline(child, out);
      }
      out.push(')');
    }
  }
}

/// Write a node, breaking long lists into multiple lines.
fn write_node(node: &S, indent: usize, out: &mut String) {
  let mut line = String::new();
  write_inline(node, &mut line);
  let S::L(name, children) = node else {
    out.push_str(&line);
    return;
  };
  if line.len() + indent <= WIDTH {
    out.push_str(&line);
    return;
  }
  out.push('(');
  out.push_str(name);
  // Atoms (e.g. the UUID) stay on the first line.
  let mut rest = children.iter().peekable();
  while let Some(S::A(a)) = rest.peek() {
    out.push(' ');
    write_atom(a, out);
    rest.next();
  }
  for child in rest {
    out.push('\n');
    out.push_str(&" ".repeat(indent + 1));
    write_node(child, indent + 1, out);
  }
  out.push(')');
}

/// Parse S-expression text containing any number of top-level lists.
pub fn parse(text: &str) -> R<Vec<S>> {
  let mut parser = Parser {
    chars: text.chars().collect(),
    pos: 0,
  };
  let mut items = Vec::new();
  loop {
    parser.skip_ws();
    if parser.pos >= parser.chars.len() {
      break;
    }
    match parser.parse_node(0)? {
      node @ S::L(..) => items.push(node),
      S::A(a) => bail!("Expected '(' but found '{a}'."),
    }
  }
  Ok(items)
}

/// Parse exactly one S-expression list.
pub fn parse_one(text: &str) -> R<S> {
  let mut items = parse(text)?;
  if items.len() != 1 {
    bail!("Expected exactly one S-expression, got {}.", items.len());
  }
  Ok(items.remove(0))
}

/// Simple recursive descent parser.
struct Parser {
  /// The input.
  chars: Vec<char>,
  /// The current position.
  pos: usize,
}

impl Parser {
  /// Skip whitespace.
  fn skip_ws(&mut self) {
    while self.pos < self.chars.len() && self.chars[self.pos].is_whitespace() {
      self.pos += 1;
    }
  }

  /// Parse one node.
  fn parse_node(&mut self, depth: usize) -> R<S> {
    if depth > 100 {
      bail!("S-expression nested too deeply.");
    }
    self.skip_ws();
    match self.chars.get(self.pos) {
      None => bail!("Unexpected end of S-expression (missing ')'?)."),
      Some('(') => {
        self.pos += 1;
        self.skip_ws();
        let name = match self.parse_node(depth + 1)? {
          S::A(a) => a,
          S::L(..) => bail!("A list must start with a name, not with '('."),
        };
        let mut children = Vec::new();
        loop {
          self.skip_ws();
          match self.chars.get(self.pos) {
            None => bail!("Unexpected end of S-expression in '({name}'."),
            Some(')') => {
              self.pos += 1;
              return Ok(S::L(name, children));
            }
            _ => children.push(self.parse_node(depth + 1)?),
          }
        }
      }
      Some(')') => bail!("Unexpected ')' at position {}.", self.pos),
      Some('"') => {
        self.pos += 1;
        let mut s = String::new();
        loop {
          match self.chars.get(self.pos) {
            None => bail!("Unterminated string \"{s}..."),
            Some('"') => {
              self.pos += 1;
              return Ok(S::A(s));
            }
            Some('\\') => {
              self.pos += 1;
              match self.chars.get(self.pos) {
                Some('n') => s.push('\n'),
                Some('t') => s.push('\t'),
                Some(c) => s.push(*c),
                None => bail!("Unterminated string."),
              }
              self.pos += 1;
            }
            Some(c) => {
              s.push(*c);
              self.pos += 1;
            }
          }
        }
      }
      Some(_) => {
        let start = self.pos;
        while let Some(c) = self.chars.get(self.pos) {
          if c.is_whitespace() || *c == '(' || *c == ')' || *c == '"' {
            break;
          }
          self.pos += 1;
        }
        let token: String = self.chars[start..self.pos].iter().collect();
        Ok(S::A(normalize_number(token)))
      }
    }
  }
}

/// Round over-precise numbers (e.g. "26.669999999999998" from floating
/// point arithmetic, or "1e-7") to the precision of the file format (nm and
/// µdeg), since LibrePCB rejects them. Other tokens are kept as they are.
fn normalize_number(token: String) -> String {
  let numeric = token.starts_with(|c: char| c.is_ascii_digit() || c == '-')
    && token.contains(|c: char| c.is_ascii_digit())
    && token.chars().all(|c| "0123456789.-+eE".contains(c));
  let over_precise = token
    .split_once('.')
    .is_some_and(|(_, frac)| frac.len() > 6)
    || token.contains(['e', 'E']);
  match token.parse::<f64>() {
    Ok(v) if numeric && over_precise && v.is_finite() => crate::util::fmt(v),
    _ => token,
  }
}

#[cfg(test)]
mod tests {
  use super::*;

  #[test]
  fn test_normalize_number() {
    let n = |s: &str| normalize_number(s.to_string());
    assert_eq!(n("26.669999999999998"), "26.67");
    assert_eq!(n("-0.1000000001"), "-0.1");
    assert_eq!(n("1e-7"), "0.0");
    assert_eq!(n("2.54"), "2.54");
    assert_eq!(n("0.000001"), "0.000001");
    assert_eq!(
      n("2e4f8b10-ad5a-443e-b408-e183efaa4758"),
      "2e4f8b10-ad5a-443e-b408-e183efaa4758"
    );
    assert_eq!(n("1.2.3"), "1.2.3");
    assert_eq!(n("inf"), "inf");
  }

  #[test]
  fn test_roundtrip() {
    let text = r#"(pin 1d2 (name "VCC 1") (position 1.0 -2.54) (x ""))"#;
    let node = parse_one(text).unwrap();
    assert_eq!(node.val("name"), Some("VCC 1"));
    assert_eq!(node.point("position"), Some([1.0, -2.54]));
    assert_eq!(node.to_line(), text);
    assert_eq!(S::from_mp(&node.to_mp()).unwrap(), node);
  }

  #[test]
  fn test_errors() {
    assert!(parse("(a (b)").is_err());
    assert!(parse("(a))").is_err());
    assert!(parse("foo").is_err());
    assert!(parse("((a))").is_err());
    assert_eq!(parse(" (a) (b \"x\\\"y\")").unwrap().len(), 2);
  }

  #[test]
  fn test_wrap() {
    let long = format!("(a {} (b {}) (c x))", "u", "y".repeat(120));
    let text = parse_one(&long).unwrap().to_text();
    assert!(text.starts_with("(a u\n (b "));
  }
}
