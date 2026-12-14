//! The context of a tool call: RPC calls with cancellation, progress
//! forwarding and error mapping.

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;

use crate::rpc::{get, Error, Value as Mp};
use serde_json::{json, Value as J};

use crate::mcp::Output;
use crate::session::Session;
use crate::util::{to_json, to_mp, ToolError, R};

/// RPC methods modifying the schematic `obj`, shown by the follow mode.
const SCHEMATIC_METHODS: &[&str] = &[
  "SchematicEditor/edit",
  "SymbolInstance/add",
  "SymbolInstance/add_gate",
  "SymbolInstance/set",
];

/// RPC methods modifying the board `obj`, shown by the follow mode.
const BOARD_METHODS: &[&str] = &[
  "BoardEditor/edit",
  "BoardEditor/set",
  "DeviceInstance/add",
  "DeviceInstance/set",
];

/// RPC methods creating a schematic or board (opened in a tab if `show`).
const CREATE_METHODS: &[&str] =
  &["SchematicEditor/create", "BoardEditor/create"];

/// The context of one tool call.
pub struct Ctx {
  /// The session.
  pub session: Arc<Session>,
  /// The MCP output (for progress notifications).
  pub out: Arc<Output>,
  /// The MCP progress token of the call (if requested by the client).
  pub progress_token: Option<J>,
  /// Set when the MCP client cancelled the call.
  pub cancel: Arc<AtomicBool>,
  /// Progress counter (MCP requires increasing progress values).
  progress: std::cell::Cell<u64>,
}

impl Ctx {
  /// Create a context.
  pub fn new(
    session: Arc<Session>,
    out: Arc<Output>,
    progress_token: Option<J>,
    cancel: Arc<AtomicBool>,
  ) -> Self {
    Self {
      session,
      out,
      progress_token,
      cancel,
      progress: std::cell::Cell::new(0),
    }
  }

  /// Call an RPC method with JSON params (`obj` handles included).
  pub fn rpc(&self, method: &str, params: J) -> R<J> {
    Ok(to_json(&self.rpc_mp(method, to_mp(&params))?))
  }

  /// Call an RPC method with msgpack params, returning the raw result.
  ///
  /// Implements the follow mode: before a schematic or board is modified,
  /// it is shown in LibrePCB (if it is another one than the last modified
  /// one), so the user can watch the agent working.
  pub fn rpc_mp(&self, method: &str, mut params: Mp) -> R<Mp> {
    let follow = self.session.follow();
    if CREATE_METHODS.contains(&method) {
      let has_show = get(&params, "show").is_some();
      if let (Mp::Map(m), false) = (&mut params, has_show) {
        m.push(("show".into(), follow.into()));
      }
      let result = self.rpc_raw(method, params)?;
      if let (true, Some(obj)) = (follow, get(&result, "obj")) {
        self.session.set_shown(obj);
      }
      return Ok(result);
    }
    let show = if SCHEMATIC_METHODS.contains(&method) {
      Some("SchematicEditor/show")
    } else if BOARD_METHODS.contains(&method) {
      Some("BoardEditor/show")
    } else {
      None
    };
    if let (true, Some(show), Some(obj)) = (follow, show, get(&params, "obj")) {
      if self.session.set_shown(obj) {
        // Not critical, e.g. if no window is open.
        let args = Mp::Map(vec![("obj".into(), obj.clone())]);
        self.rpc_raw(show, args).ok();
      }
    }
    self.rpc_raw(method, params)
  }

  /// Call an RPC method with msgpack params (without follow mode).
  fn rpc_raw(&self, method: &str, params: Mp) -> R<Mp> {
    if self.cancel.load(Ordering::SeqCst) {
      return Err(ToolError("Cancelled.".into()));
    }
    let client = self.session.client()?;
    let mut call = client
      .request(method, params)
      .map_err(|e| rpc_error(method, e))?;
    let mut cancelled = false;
    let mut interactive = false;
    loop {
      if !cancelled && self.cancel.load(Ordering::SeqCst) {
        call.cancel();
        cancelled = true;
      }
      let outcome = call.wait_timeout(Duration::from_millis(200), &mut |n| {
        if let Some(i) = get(n, "interactive").and_then(Mp::as_bool) {
          interactive = i;
        }
        self.progress(n)
      });
      match outcome {
        Some(Err(Error::Rpc(e))) if interactive && (e.code == 99) => {
          return Err(ToolError(format!(
            "Cancelled while LibrePCB was waiting for the user to allow \
             {method}. The request is still shown in LibrePCB: Ask the user \
             to allow it there, then retry."
          )));
        }
        Some(r) => return r.map_err(|e| rpc_error(method, e)),
        None => {}
      }
    }
  }

  /// Forward an RPC notification as MCP progress notification.
  fn progress(&self, notification: &Mp) {
    let Some(token) = &self.progress_token else {
      return;
    };
    let n = self.progress.get() + 1;
    self.progress.set(n);
    let mut message = get(notification, "message")
      .and_then(Mp::as_str)
      .unwrap_or("")
      .to_string();
    if let Some(p) = get(notification, "progress").and_then(Mp::as_f64) {
      message = format!("{p:.0}% {message}").trim().to_string();
    }
    self.out.send(&json!({
      "jsonrpc": "2.0",
      "method": "notifications/progress",
      "params": {"progressToken": token, "progress": n, "message": message},
    }));
  }
}

/// Turn an RPC error into a helpful tool error.
pub fn rpc_error(method: &str, e: Error) -> ToolError {
  let Error::Rpc(e) = e else {
    return ToolError(format!(
      "{e}. LibrePCB was probably closed (or the RPC server disabled). If \
       the call modified something, it may or may not have been applied: \
       check the state with 'status' after reconnecting."
    ));
  };
  let hint = match e.code {
    31 => "This LibrePCB version does not support this operation (too old?).",
    33 => {
      "This client lacks the permission (or the user denied it). Do not \
       retry; if needed, ask the user to change the permissions of this \
       client in LibrePCB (status bar, RPC clients)."
    }
    39 => "This is a bug in LibrePCB.",
    40 => {
      "Check the arguments (and the S-expression syntax/units: mm, degrees)."
    }
    41 => {
      "The object no longer exists (closed or removed in the meantime). \
       Re-check with 'status'."
    }
    50 => {
      "LibrePCB is not in a state to do this. If the user is currently \
       using a tool in the affected editor (e.g. drawing), ask them to \
       finish or abort it (Esc) first."
    }
    99 => "The operation was cancelled.",
    _ => "",
  };
  // Hints for specific, common mistakes.
  let hint = if e.message.contains("traces from multiple net segments") {
    "All traces at a pad must be in one net segment: 'update' the existing \
     segment with the new traces, or use board_route (merges automatically)."
  } else if e.message.contains("already contains a LibrePCB project") {
    "Open it with project_open, or choose another name or path."
  } else {
    hint
  };
  let method = method.replace('/', ".");
  ToolError(
    format!("LibrePCB error in {method}: {} {hint}", e.message)
      .trim()
      .to_string(),
  )
}
