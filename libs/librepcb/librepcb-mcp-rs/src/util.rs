//! Small helpers: JSON <-> msgpack conversion, units, argument parsing and
//! the tool error type.

use librepcb_rpc::Value as Mp;
use serde_json::{json, Map, Value as J};

/// The error type of tools: A message for the agent.
#[derive(Debug, Clone)]
pub struct ToolError(pub String);

/// Result type of tools and helpers.
pub type R<T> = Result<T, ToolError>;

impl From<String> for ToolError {
  fn from(s: String) -> Self {
    ToolError(s)
  }
}

impl From<&str> for ToolError {
  fn from(s: &str) -> Self {
    ToolError(s.to_string())
  }
}

/// Return early with a formatted tool error.
#[macro_export]
macro_rules! bail {
  ($($arg:tt)*) => {
    return Err($crate::util::ToolError(format!($($arg)*)))
  };
}

/// Convert a JSON value to msgpack. Integral numbers become ints.
pub fn to_mp(value: &J) -> Mp {
  match value {
    J::Null => Mp::Nil,
    J::Bool(b) => Mp::from(*b),
    J::Number(n) => {
      if let Some(i) = n.as_i64() {
        Mp::from(i)
      } else if let Some(u) = n.as_u64() {
        Mp::from(u)
      } else {
        Mp::from(n.as_f64().unwrap_or(0.0))
      }
    }
    J::String(s) => Mp::from(s.as_str()),
    J::Array(a) => Mp::Array(a.iter().map(to_mp).collect()),
    J::Object(o) => Mp::Map(
      o.iter()
        .map(|(k, v)| (Mp::from(k.as_str()), to_mp(v)))
        .collect(),
    ),
  }
}

/// Convert a msgpack value to JSON. Binary data is replaced by a marker
/// (it is only expected in rendering results, which are handled
/// separately).
pub fn to_json(value: &Mp) -> J {
  match value {
    Mp::Nil => J::Null,
    Mp::Boolean(b) => J::Bool(*b),
    Mp::Integer(i) => {
      if let Some(v) = i.as_i64() {
        json!(v)
      } else {
        json!(i.as_u64().unwrap_or(0))
      }
    }
    Mp::F32(f) => json!(*f as f64),
    Mp::F64(f) => json!(*f),
    Mp::String(s) => J::String(s.as_str().unwrap_or("").to_string()),
    Mp::Binary(b) => J::String(format!("<{} bytes of binary data>", b.len())),
    Mp::Array(a) => J::Array(a.iter().map(to_json).collect()),
    Mp::Map(m) => {
      let mut obj = Map::new();
      for (k, v) in m {
        let key = match k.as_str() {
          Some(s) => s.to_string(),
          None => k.to_string(),
        };
        obj.insert(key, to_json(v));
      }
      J::Object(obj)
    }
    Mp::Ext(..) => J::Null,
  }
}

/// Millimeters to nanometers.
pub fn nm(mm: f64) -> i64 {
  (mm * 1e6).round() as i64
}

/// Nanometers (JSON number) to millimeters, rounded to 1 µm.
pub fn mm(nm: &J) -> f64 {
  round(nm.as_f64().unwrap_or(0.0) / 1e6)
}

/// Degrees to microdegrees.
pub fn udeg(deg: f64) -> i64 {
  (deg * 1e6).round() as i64
}

/// Microdegrees (JSON number) to degrees.
pub fn deg(udeg: &J) -> f64 {
  round(udeg.as_f64().unwrap_or(0.0) / 1e6)
}

/// Round a millimeter value to 1 µm (avoids float noise in outputs).
pub fn round(v: f64) -> f64 {
  let r = (v * 1000.0).round() / 1000.0;
  if r == 0.0 {
    0.0 // no negative zero
  } else {
    r
  }
}

/// A point in nanometers ([x, y] JSON) to millimeters.
pub fn pt(value: &J) -> [f64; 2] {
  [mm(&value[0]), mm(&value[1])]
}

/// Format a number for the file format (mm or degrees).
pub fn fmt(v: f64) -> String {
  let s = format!("{:.6}", round6(v));
  let s = s.trim_end_matches('0');
  let s = if s.ends_with('.') {
    format!("{s}0")
  } else {
    s.to_string()
  };
  if s == "-0.0" {
    "0.0".into()
  } else {
    s
  }
}

/// Round to 6 decimals (nanometer resolution in mm).
fn round6(v: f64) -> f64 {
  (v * 1e6).round() / 1e6
}

/// A new random (version 4) UUID.
pub fn new_uuid() -> String {
  uuid::Uuid::new_v4().to_string()
}

/// Whether a string is a valid UUID.
pub fn is_uuid(s: &str) -> bool {
  s.len() == 36 && uuid::Uuid::parse_str(s).is_ok()
}

// ---------------------------------------------------------------------------
// Argument helpers
// ---------------------------------------------------------------------------

/// Get an optional string argument.
pub fn opt_str<'a>(args: &'a J, key: &str) -> R<Option<&'a str>> {
  match args.get(key) {
    None | Some(J::Null) => Ok(None),
    Some(J::String(s)) => Ok(Some(s.as_str())),
    Some(_) => bail!("Argument '{key}' must be a string."),
  }
}

/// Get a required string argument.
pub fn req_str<'a>(args: &'a J, key: &str) -> R<&'a str> {
  opt_str(args, key)?
    .ok_or_else(|| ToolError(format!("Missing argument '{key}'.")))
}

/// Get an optional number argument.
pub fn opt_f64(args: &J, key: &str) -> R<Option<f64>> {
  match args.get(key) {
    None | Some(J::Null) => Ok(None),
    Some(v) => v
      .as_f64()
      .map(Some)
      .ok_or_else(|| ToolError(format!("Argument '{key}' must be a number."))),
  }
}

/// Get an optional bool argument.
pub fn opt_bool(args: &J, key: &str) -> R<Option<bool>> {
  match args.get(key) {
    None | Some(J::Null) => Ok(None),
    Some(J::Bool(b)) => Ok(Some(*b)),
    Some(_) => bail!("Argument '{key}' must be a boolean."),
  }
}

/// Get an optional array argument (empty if missing).
pub fn arr<'a>(args: &'a J, key: &str) -> R<&'a [J]> {
  match args.get(key) {
    None | Some(J::Null) => Ok(&[]),
    Some(J::Array(a)) => Ok(a.as_slice()),
    Some(_) => bail!("Argument '{key}' must be an array."),
  }
}

/// Parse a point `[x, y]` (mm).
pub fn point(value: &J, what: &str) -> R<[f64; 2]> {
  let a = value.as_array().filter(|a| a.len() == 2);
  match a.map(|a| (a[0].as_f64(), a[1].as_f64())) {
    Some((Some(x), Some(y))) => Ok([x, y]),
    _ => bail!("'{what}' must be a point [x, y] in mm."),
  }
}

/// Get an optional point argument.
pub fn opt_point(args: &J, key: &str) -> R<Option<[f64; 2]>> {
  match args.get(key) {
    None | Some(J::Null) => Ok(None),
    Some(v) => point(v, key).map(Some),
  }
}

/// Parse a vertex `[x, y]` or `[x, y, angle]` (mm, degrees).
pub fn vertex(value: &J, what: &str) -> R<[f64; 3]> {
  let a = value
    .as_array()
    .filter(|a| a.len() == 2 || a.len() == 3)
    .ok_or_else(|| {
      ToolError(format!("'{what}' must be [x, y] or [x, y, angle]."))
    })?;
  let num = |i: usize| a.get(i).map(|v| v.as_f64()).unwrap_or(Some(0.0));
  match (num(0), num(1), num(2)) {
    (Some(x), Some(y), Some(angle)) => Ok([x, y, angle]),
    _ => bail!("'{what}' must contain numbers only."),
  }
}

/// Parse a list of vertices and close the path (if not closed yet).
pub fn closed_path(value: &J, what: &str) -> R<Vec<[f64; 3]>> {
  let items = value.as_array().ok_or_else(|| {
    ToolError(format!("'{what}' must be an array of vertices."))
  })?;
  let mut path = items
    .iter()
    .map(|v| vertex(v, what))
    .collect::<R<Vec<_>>>()?;
  if path.len() < 3 {
    bail!("'{what}' needs at least 3 vertices.");
  }
  let (first, last) = (path[0], path[path.len() - 1]);
  if (first[0], first[1]) != (last[0], last[1]) {
    path.push([first[0], first[1], 0.0]);
  }
  Ok(path)
}

/// S-expression vertices of a path.
pub fn vertices_sexpr(path: &[[f64; 3]]) -> String {
  path
    .iter()
    .map(|v| {
      format!(
        "(vertex (position {} {}) (angle {}))",
        fmt(v[0]),
        fmt(v[1]),
        fmt(v[2])
      )
    })
    .collect::<Vec<_>>()
    .join(" ")
}

/// A closed rectangle path from two corners.
pub fn rect_path(a: [f64; 2], b: [f64; 2]) -> Vec<[f64; 3]> {
  let (x0, x1) = (a[0].min(b[0]), a[0].max(b[0]));
  let (y0, y1) = (a[1].min(b[1]), a[1].max(b[1]));
  vec![
    [x0, y1, 0.0],
    [x1, y1, 0.0],
    [x1, y0, 0.0],
    [x0, y0, 0.0],
    [x0, y1, 0.0],
  ]
}

/// Quote a string for the S-expression file format.
pub fn q(s: &str) -> String {
  let mut out = String::with_capacity(s.len() + 2);
  out.push('"');
  for c in s.chars() {
    match c {
      '"' => out.push_str("\\\""),
      '\\' => out.push_str("\\\\"),
      '\n' => out.push_str("\\n"),
      '\t' => out.push_str("\\t"),
      c => out.push(c),
    }
  }
  out.push('"');
  out
}

/// Case-insensitive equality.
pub fn eq_ci(a: &str, b: &str) -> bool {
  a.eq_ignore_ascii_case(b) || a.to_lowercase() == b.to_lowercase()
}

/// The grid of schematics and symbols (pins, wires, symbol positions).
pub const GRID: f64 = 2.54;

/// Whether a value is on the schematic grid.
pub fn on_grid(v: f64) -> bool {
  ((v / GRID).round() * GRID - v).abs() < 1e-6
}

/// Snap a point to the schematic grid. Returns the snapped point and a
/// note if it was moved.
pub fn snap(p: [f64; 2], what: &str) -> ([f64; 2], Option<String>) {
  let s = p.map(|v| round6((v / GRID).round() * GRID) + 0.0);
  if on_grid(p[0]) && on_grid(p[1]) {
    (p, None)
  } else {
    let note = format!(
      "{what}: [{}, {}] snapped to the 2.54 mm grid: [{}, {}]",
      fmt(p[0]),
      fmt(p[1]),
      fmt(s[0]),
      fmt(s[1])
    );
    (s, Some(note))
  }
}

/// Snap a value to a grid interval (nanometer resolution).
pub fn snap_to(v: f64, grid: f64) -> f64 {
  if grid <= 0.0 {
    return v;
  }
  round6((v / grid).round() * grid) + 0.0
}

/// Whether a value is on a grid interval.
pub fn on_grid_of(v: f64, grid: f64) -> bool {
  grid <= 0.0 || ((v / grid).round() * grid - v).abs() < 1e-6
}
