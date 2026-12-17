//! The context of a tool call: RPC calls with cancellation, progress
//! forwarding and error mapping.

use std::cell::{Cell, RefCell};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

use crate::rpc::{
  get, Error, Value as Mp, ERROR_ACCESS_DENIED, ERROR_CANCELLED,
  ERROR_INTERNAL, ERROR_INVALID_ARGS, ERROR_INVALID_HANDLE,
  ERROR_METHOD_NOT_FOUND, ERROR_UNAUTHENTICATED, ERROR_UNEXPECTED_STATE,
};
use serde_json::{json, Value as J};

use crate::mcp::Output;
use crate::session::Session;
use crate::util::{to_json, to_mp, ToolError, R};

/// RPC methods modifying the schematic `obj`, shown by the follow mode.
const SCHEMATIC_METHODS: &[&str] = &[
  "~SchematicEditor/edit",
  "~SymbolInstance/add",
  "~SymbolInstance/add_gate",
  "~SymbolInstance/set",
];

/// RPC methods modifying the board `obj`, shown by the follow mode.
const BOARD_METHODS: &[&str] = &[
  "~BoardEditor/edit",
  "~BoardEditor/set",
  "~DeviceInstance/add",
  "~DeviceInstance/set",
];

/// RPC methods creating a schematic or board (opened in a tab if `show`).
const CREATE_METHODS: &[&str] =
  &["~SchematicEditor/create", "~BoardEditor/create"];

/// How long to wait for the response of an RPC call (without any
/// notification in the meantime) before giving up. Requests are deferred
/// by LibrePCB while a dialog is open, so they could wait forever.
const RPC_TIMEOUT: Duration = Duration::from_secs(60);

/// The timeout for the [LONG_METHODS].
const LONG_RPC_TIMEOUT: Duration = Duration::from_secs(15 * 60);

/// RPC methods which may legitimately take a long time.
const LONG_METHODS: &[&str] = &[
  "~BoardEditor/order",
  "~BoardEditor/rebuild_planes",
  "~GraphicsExport/run",
  "~OutputJobs/run",
  "~PartInformation/query",
  "~ProjectEditor/open",
  "~RemoteLibrary/apply",
  "~RuleCheck/run",
  "~WorkspaceDb/wait",
];

/// The undo steps made during [Ctx::record_undo_steps].
struct UndoLog {
  /// The handle of the undo stack (e.g. a project).
  obj: J,
  /// The undo stack state IDs: the initial one, then the one after each
  /// modification.
  ids: Vec<J>,
}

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
  progress: Cell<u64>,
  /// The undo steps being recorded (if any).
  undo_log: RefCell<Option<UndoLog>>,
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
      progress: Cell::new(0),
      undo_log: RefCell::new(None),
    }
  }

  /// Run `f` and record the undo stack states of `obj` after each RPC call
  /// modifying it. Returns the result of `f` and the recorded state IDs,
  /// starting with `initial` (the state before `f`).
  pub fn record_undo_steps<T>(
    &self,
    obj: &J,
    initial: J,
    f: impl FnOnce() -> T,
  ) -> (T, Vec<J>) {
    let log = UndoLog {
      obj: obj.clone(),
      ids: vec![initial],
    };
    let outer = self.undo_log.replace(Some(log));
    let result = f();
    let log = self.undo_log.replace(outer);
    (result, log.map(|l| l.ids).unwrap_or_default())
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
  pub fn rpc_mp(&self, method: &str, params: Mp) -> R<Mp> {
    let result = self.rpc_follow(method, params);
    self.log_undo_step(method);
    result
  }

  /// Call an RPC method with msgpack params, implementing the follow mode.
  fn rpc_follow(&self, method: &str, mut params: Mp) -> R<Mp> {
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
      Some("~SchematicEditor/show")
    } else if BOARD_METHODS.contains(&method) {
      Some("~BoardEditor/show")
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

  /// If undo steps are recorded, record the undo stack state after a
  /// (possibly) modifying RPC call.
  fn log_undo_step(&self, method: &str) {
    let mut log = self.undo_log.borrow_mut();
    let Some(log) = log.as_mut() else {
      return;
    };
    let action = method.rsplit('/').next().unwrap_or("");
    if method.starts_with("~UndoStack/")
      || ["get", "list", "show"].contains(&action)
      || action.starts_with("get_")
    {
      return;
    }
    let params = Mp::Map(vec![("obj".into(), to_mp(&log.obj))]);
    if let Some(id) = self
      .rpc_raw("~UndoStack/get", params)
      .ok()
      .and_then(|r| get(&r, "id").map(to_json))
    {
      if log.ids.last() != Some(&id) {
        log.ids.push(id);
      }
    }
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
    let timeout = if LONG_METHODS.contains(&method) {
      LONG_RPC_TIMEOUT
    } else {
      RPC_TIMEOUT
    };
    let mut cancelled = false;
    let mut interactive = false;
    let mut last_activity = Instant::now();
    loop {
      if !cancelled && self.cancel.load(Ordering::SeqCst) {
        call.cancel();
        cancelled = true;
      }
      let outcome = call.wait_timeout(Duration::from_millis(200), &mut |n| {
        if let Some(i) = get(n, "interactive").and_then(Mp::as_bool) {
          interactive = i;
        }
        last_activity = Instant::now();
        self.progress(n)
      });
      match outcome {
        Some(Err(Error::Rpc(e)))
          if interactive && (e.code == ERROR_CANCELLED) =>
        {
          return Err(ToolError(format!(
            "Cancelled while LibrePCB was waiting for the user to allow \
             {method}. The request is still shown in LibrePCB: Ask the user \
             to allow it there, then retry."
          )));
        }
        Some(Err(Error::Rpc(e))) if e.code == ERROR_UNAUTHENTICATED => {
          // Let the connector establish a new connection.
          client.close();
          return Err(rpc_error(method, Error::Rpc(e)));
        }
        Some(r) => return r.map_err(|e| rpc_error(method, e)),
        None if !interactive && (last_activity.elapsed() >= timeout) => {
          // A cancelled request is not executed anymore if it is still
          // waiting in LibrePCB.
          call.cancel();
          return Err(ToolError(format!(
            "LibrePCB did not respond to {} within {} seconds: probably a \
             dialog is open in LibrePCB (requests wait until it is closed), \
             or LibrePCB is busy. The request was cancelled, but if it was \
             already running, it might still be completed. Ask the user to \
             close open dialogs in LibrePCB, check the state with 'status', \
             then retry.",
            method.replace('/', "."),
            timeout.as_secs()
          )));
        }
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
    ERROR_UNAUTHENTICATED => {
      "The connection to LibrePCB was reset, it is re-established \
       automatically. Retry."
    }
    ERROR_METHOD_NOT_FOUND => {
      "This LibrePCB version does not support this operation (too old?)."
    }
    ERROR_ACCESS_DENIED => {
      "This client lacks the permission (or the user denied it). Do not \
       retry; if needed, ask the user to change the permissions of this \
       client in LibrePCB (status bar, RPC clients)."
    }
    ERROR_INTERNAL => "This is a bug in LibrePCB.",
    ERROR_INVALID_ARGS => {
      "Check the arguments (and the S-expression syntax/units: mm, degrees)."
    }
    ERROR_INVALID_HANDLE => {
      "The object no longer exists (closed or removed in the meantime). \
       Re-check with 'status'."
    }
    ERROR_UNEXPECTED_STATE => {
      "LibrePCB is not in a state to do this. If the user is currently \
       using a tool in the affected editor (e.g. drawing), ask them to \
       finish or abort it (Esc) first."
    }
    ERROR_CANCELLED => "The operation was cancelled.",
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
