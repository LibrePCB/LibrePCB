//! The MCP protocol layer: JSON-RPC 2.0 over stdio (newline delimited).
//!
//! The main thread reads stdin; each `tools/call` runs on its own thread so
//! that `ping` and cancellation keep working while a tool waits for
//! LibrePCB. All output goes through [Output] (stdout is reserved for MCP
//! messages, logging goes to stderr).

use std::collections::HashMap;
use std::io::{BufRead, Write};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;

use serde_json::{json, Value as J};

use crate::ctx::Ctx;
use crate::docs;
use crate::rpc::lock;
use crate::session::Session;
use crate::tools::{self, Out};

/// MCP protocol versions supported by this server (newest first).
const PROTOCOL_VERSIONS: &[&str] =
  &["2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"];

/// The (thread safe) output channel to stdout.
pub struct Output {
  /// Locked stdout.
  stdout: Mutex<std::io::Stdout>,
}

impl Output {
  /// Send a message (one line of JSON).
  pub fn send(&self, msg: &J) {
    let mut line = msg.to_string();
    line.push('\n');
    let mut stdout = lock(&self.stdout);
    if stdout
      .write_all(line.as_bytes())
      .and_then(|_| stdout.flush())
      .is_err()
    {
      eprintln!("Failed to write to stdout.");
    }
  }

  /// Send a result response.
  fn result(&self, id: &J, result: J) {
    self.send(&json!({"jsonrpc": "2.0", "id": id, "result": result}));
  }

  /// Send an error response.
  fn error(&self, id: &J, code: i64, message: &str) {
    self.send(&json!({
      "jsonrpc": "2.0", "id": id,
      "error": {"code": code, "message": message},
    }));
  }
}

/// Run the MCP server until stdin is closed.
pub fn serve(session: Arc<Session>, version: &str) {
  let out = Arc::new(Output {
    stdout: Mutex::new(std::io::stdout()),
  });
  let tools = Arc::new(tools::all());
  let pending: Arc<Mutex<HashMap<String, Arc<AtomicBool>>>> =
    Arc::new(Mutex::new(HashMap::new()));
  let stdin = std::io::stdin();
  for line in stdin.lock().lines() {
    let Ok(line) = line else {
      break;
    };
    if line.trim().is_empty() {
      continue;
    }
    let msg: J = match serde_json::from_str(&line) {
      Ok(msg) => msg,
      Err(_) => {
        out.error(&J::Null, -32700, "Parse error");
        continue;
      }
    };
    let method = msg.get("method").and_then(J::as_str).unwrap_or("");
    let params = msg.get("params").cloned().unwrap_or(json!({}));
    let Some(id) = msg.get("id").cloned() else {
      // Notification.
      if method == "notifications/cancelled" {
        let key = params["requestId"].to_string();
        if let Some(flag) = lock(&pending).get(&key) {
          flag.store(true, Ordering::SeqCst);
        }
      }
      continue;
    };
    match method {
      "initialize" => {
        let requested = params["protocolVersion"].as_str().unwrap_or("");
        let version_ = if PROTOCOL_VERSIONS.contains(&requested) {
          requested
        } else {
          PROTOCOL_VERSIONS[0]
        };
        out.result(
          &id,
          json!({
            "protocolVersion": version_,
            "capabilities": {"tools": {}, "resources": {}, "prompts": {}},
            "serverInfo": {"name": "librepcb", "title": "LibrePCB",
                           "version": version},
            "instructions": docs::INSTRUCTIONS,
          }),
        );
      }
      "ping" => out.result(&id, json!({})),
      "tools/list" => {
        let list: Vec<J> = tools
          .iter()
          .map(|t| {
            json!({
              "name": t.name,
              "description": t.description,
              "inputSchema": t.schema,
              "annotations": {"readOnlyHint": t.read_only},
            })
          })
          .collect();
        out.result(&id, json!({"tools": list}));
      }
      "tools/call" => {
        let name = params["name"].as_str().unwrap_or("").to_string();
        let Some(index) = tools.iter().position(|t| t.name == name) else {
          out.error(&id, -32602, &format!("Unknown tool: {name}"));
          continue;
        };
        let cancel = Arc::new(AtomicBool::new(false));
        let key = id.to_string();
        lock(&pending).insert(key.clone(), cancel.clone());
        let token = params["_meta"].get("progressToken").cloned();
        let args = match params.get("arguments") {
          Some(J::Object(o)) => J::Object(o.clone()),
          _ => json!({}),
        };
        let (out, tools, session, pending) =
          (out.clone(), tools.clone(), session.clone(), pending.clone());
        thread::spawn(move || {
          let ctx = Ctx::new(session.clone(), out.clone(), token, cancel);
          let tool = &tools[index];
          let result = tools::run(tool, &ctx, &args);
          lock(&pending).remove(&key);
          if !ctx.cancel.load(Ordering::SeqCst) {
            out.result(&id, call_result(result, session.take_notice()));
          }
        });
      }
      "resources/list" => {
        let list: Vec<J> = docs::topics()
          .iter()
          .map(|(name, title, _)| {
            json!({
              "uri": format!("librepcb://help/{name}"),
              "name": name,
              "title": title,
              "mimeType": "text/markdown",
            })
          })
          .collect();
        out.result(&id, json!({"resources": list}));
      }
      "resources/read" => {
        let uri = params["uri"].as_str().unwrap_or("");
        let topic = uri.strip_prefix("librepcb://help/").unwrap_or("");
        match docs::help(topic) {
          Ok(text) => out.result(
            &id,
            json!({"contents": [{"uri": uri, "mimeType": "text/markdown",
                                 "text": text}]}),
          ),
          Err(e) => out.error(&id, -32002, &e.0),
        }
      }
      "resources/templates/list" => {
        out.result(&id, json!({"resourceTemplates": []}))
      }
      "prompts/list" => out.result(&id, json!({"prompts": docs::prompts()})),
      "prompts/get" => {
        let name = params["name"].as_str().unwrap_or("");
        match docs::prompt(name, &params["arguments"]) {
          Ok(prompt) => out.result(&id, prompt),
          Err(e) => out.error(&id, -32602, &e.0),
        }
      }
      _ => out.error(&id, -32601, &format!("Method not found: {method}")),
    }
  }
}

/// Build the MCP result of a tool call.
fn call_result(result: Result<Out, String>, notice: Option<String>) -> J {
  let mut content = Vec::new();
  if let Some(notice) = notice {
    content.push(json!({"type": "text", "text": format!("Note: {notice}")}));
  }
  match result {
    Ok(Out::Json(value)) => {
      content.push(json!({"type": "text", "text": value.to_string()}));
    }
    Ok(Out::Text(text)) => content.push(json!({"type": "text", "text": text})),
    Ok(Out::Images(images, info)) => {
      for (data, mime) in images {
        content.push(json!({
          "type": "image", "data": crate::base64::encode(&data),
          "mimeType": mime,
        }));
      }
      content.push(json!({"type": "text", "text": info.to_string()}));
    }
    Err(e) => {
      content.push(json!({"type": "text", "text": e}));
      return json!({"content": content, "isError": true});
    }
  }
  json!({"content": content, "isError": false})
}
