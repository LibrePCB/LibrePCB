//! Placeholders in S-expressions written by the agent, resolved by the
//! bridge so the agent never needs to generate or look up UUIDs:
//!
//! - `$new` / `$new:<name>`: a new random UUID (same name = same UUID
//!   within one call; the names are reported back).
//! - `$net:<name>`: net UUID (schematics/boards; missing nets are created
//!   in schematics).
//! - `$part:<designator>`: component instance UUID (= board device UUID).
//! - `$symbol:<name>`: symbol instance UUID (e.g. `$symbol:U1A`).
//! - `$pin:<designator>.<signal>`: library pin UUID of a symbol pin.
//! - `$pad:<designator>.<pad>` (boards): footprint pad UUID.
//! - `$pad:<name>` (package editor): package pad UUID.
//! - `$signal:<name>` (component editor): component signal UUID.
//! - `$footprint:<name>` / `$variant:<name>`: package footprint / component
//!   variant UUID (library element editors).
//! - `$$...`: a literal string starting with `$`.

use std::collections::BTreeMap;

use serde_json::{json, Map, Value as J};

use crate::bail;
use crate::ctx::Ctx;
use crate::model::{self, Circuit};
use crate::sexpr::S;
use crate::util::{eq_ci, new_uuid, R};

/// The context in which placeholders are resolved.
pub enum Scope {
  /// A schematic sheet.
  Schematic {
    /// Project handle.
    prj: J,
    /// Schematic handle.
    sheet: J,
  },
  /// A board.
  Board {
    /// Project handle.
    prj: J,
    /// Board handle.
    board: J,
  },
  /// A library element editor with its current content.
  Library(S),
}

/// The placeholder resolver.
pub struct Refs<'a> {
  /// The tool call context.
  ctx: &'a Ctx,
  /// The scope.
  scope: Scope,
  /// Named new UUIDs.
  new: BTreeMap<String, String>,
  /// Nets created on the fly (name, UUID).
  created_nets: Vec<(String, String)>,
  /// Lazily loaded circuit.
  circuit: Option<Circuit>,
  /// Lazily loaded symbols of the schematic.
  symbols: Option<Vec<J>>,
  /// Lazily loaded pads of the board.
  pads: Option<Vec<J>>,
}

impl<'a> Refs<'a> {
  /// Create a resolver.
  pub fn new(ctx: &'a Ctx, scope: Scope) -> Self {
    Self {
      ctx,
      scope,
      new: BTreeMap::new(),
      created_nets: Vec::new(),
      circuit: None,
      symbols: None,
      pads: None,
    }
  }

  /// Pre-define a named UUID (e.g. for composite tools).
  pub fn named(&mut self, name: &str) -> String {
    self
      .new
      .entry(name.to_string())
      .or_insert_with(new_uuid)
      .clone()
  }

  /// Substitute all placeholders in the given nodes.
  pub fn substitute(&mut self, nodes: &mut [S]) -> R<()> {
    for node in nodes {
      self.substitute_node(node)?;
    }
    Ok(())
  }

  /// Substitute placeholders in one node, recursively.
  fn substitute_node(&mut self, node: &mut S) -> R<()> {
    match node {
      S::A(a) if a.starts_with('$') => {
        *a = self.resolve(a)?;
      }
      S::A(_) => {}
      S::L(_, children) => {
        for c in children {
          self.substitute_node(c)?;
        }
      }
    }
    Ok(())
  }

  /// The project handle of the scope.
  fn prj(&self) -> Option<&J> {
    match &self.scope {
      Scope::Schematic { prj, .. } | Scope::Board { prj, .. } => Some(prj),
      _ => None,
    }
  }

  /// The circuit (loaded on first use).
  fn circuit(&mut self) -> R<&Circuit> {
    if self.circuit.is_none() {
      let Some(prj) = self.prj().cloned() else {
        bail!("Net, part, pin and pad placeholders are only available in schematics and boards.");
      };
      self.circuit = Some(Circuit::load(self.ctx, &prj)?);
    }
    Ok(self.circuit.as_ref().unwrap())
  }

  /// Resolve one placeholder.
  fn resolve(&mut self, a: &str) -> R<String> {
    if let Some(rest) = a.strip_prefix("$$") {
      return Ok(format!("${rest}"));
    }
    if a == "$new" {
      return Ok(new_uuid());
    }
    let Some((kind, key)) = a[1..].split_once(':') else {
      bail!("Unknown placeholder '{a}' (use e.g. '$new' or '$net:GND', or '$$' for a literal '$').");
    };
    match kind {
      "new" => Ok(self.named(key)),
      "net" => self.net(key),
      "part" | "device" | "component" => {
        Ok(self.circuit()?.comp(key)?.uuid.clone())
      }
      "symbol" => {
        let symbols = self.symbols()?;
        if let Some(s) = symbols.iter().find(|s| s["name"] == key) {
          return Ok(s["uuid"].as_str().unwrap_or("").to_string());
        }
        bail!("No symbol named '{key}' on this schematic sheet.")
      }
      "pin" => {
        let symbols = self.symbols()?.clone();
        let circuit = self.circuit()?;
        let (_, pin) = model::find_pin(&symbols, circuit, key)?;
        Ok(pin["uuid"].as_str().unwrap_or("").to_string())
      }
      "pad" => self.pad(key),
      "signal" => self.lib_item("signal", key),
      "footprint" => self.lib_item("footprint", key),
      "variant" => self.lib_item("variant", key),
      _ => bail!("Unknown placeholder kind '${kind}:'."),
    }
  }

  /// Resolve (or create) a net.
  fn net(&mut self, name: &str) -> R<String> {
    if let Some(n) = self.circuit()?.net(name) {
      return Ok(n.uuid.clone());
    }
    let Scope::Schematic { prj, .. } = &self.scope else {
      bail!("Net '{name}' does not exist (nets are created in the schematic).");
    };
    let r = self
      .ctx
      .rpc("~Net/add", json!({"obj": prj, "name": name}))?;
    let uuid = r["uuid"].as_str().unwrap_or("").to_string();
    self.created_nets.push((name.to_string(), uuid.clone()));
    self.circuit = None; // reload on next use
    Ok(uuid)
  }

  /// The symbols of the schematic (loaded on first use).
  fn symbols(&mut self) -> R<&Vec<J>> {
    if self.symbols.is_none() {
      let Scope::Schematic { sheet, .. } = &self.scope else {
        bail!("Symbol and pin placeholders are only available in schematics.");
      };
      self.symbols = Some(model::symbols(self.ctx, sheet)?);
    }
    Ok(self.symbols.as_ref().unwrap())
  }

  /// Resolve a pad.
  fn pad(&mut self, key: &str) -> R<String> {
    if let Scope::Library(_) = self.scope {
      return self.lib_item("pad", key);
    }
    let Scope::Board { board, .. } = &self.scope else {
      bail!("Pad placeholders are only available in boards and packages.");
    };
    if self.pads.is_none() {
      self.pads = Some(model::pads(self.ctx, &board.clone())?);
    }
    let pads = self.pads.clone().unwrap_or_default();
    let circuit = self.circuit()?;
    let pad = model::find_pad(&pads, circuit, key)?;
    Ok(pad["uuid"].as_str().unwrap_or("").to_string())
  }

  /// Resolve an item of the library element by its name.
  fn lib_item(&self, ty: &str, name: &str) -> R<String> {
    let Scope::Library(content) = &self.scope else {
      bail!(
        "'${ty}:' placeholders are only available in library element editors."
      );
    };
    let found = content
      .all(ty)
      .find(|i| i.val("name").is_some_and(|n| eq_ci(n, name)));
    match found {
      Some(i) => Ok(i.uuid().to_string()),
      None => {
        let names: Vec<&str> =
          content.all(ty).filter_map(|i| i.val("name")).collect();
        bail!(
          "No {ty} named '{name}' exists (available: {}).",
          names.join(", ")
        )
      }
    }
  }

  /// A report of the created UUIDs and nets (for tool results).
  pub fn report(&self, result: &mut Map<String, J>) {
    if !self.new.is_empty() {
      result.insert("new_uuids".into(), json!(self.new));
    }
    if !self.created_nets.is_empty() {
      let names: Vec<&str> =
        self.created_nets.iter().map(|(n, _)| n.as_str()).collect();
      result.insert("created_nets".into(), json!(names));
    }
  }

  /// Remove the nets created on the fly again (after a failed edit).
  pub fn rollback(&mut self) {
    let Scope::Schematic { prj, .. } = &self.scope else {
      return;
    };
    for (_, uuid) in self.created_nets.drain(..) {
      let _ = self
        .ctx
        .rpc("~Net/remove", json!({"obj": prj, "uuid": uuid}));
    }
  }
}
