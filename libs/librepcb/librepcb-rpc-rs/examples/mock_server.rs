//! A tiny mock of the LibrePCB RPC server, for manually testing clients
//! (e.g. the MCP server) without the application.
//!
//! Usage:
//!
//!     cargo run --example mock_server -- [--script FILE] [--port N]
//!         [--confirm-delay SECONDS] [--deny]
//!
//! Every request is logged to stderr (method and params as JSON). The
//! responses come from the script, a JSON object mapping method names
//! (e.g. "ProjectEditor/list") to responses. A response is any JSON value
//! (sent as result), or an array of such values wrapped in `{"$seq": [...]}`
//! (consumed one after the other, the last one repeats). Special values:
//!
//! - `{"$error": [code, "message"]}`: an error response.
//! - `{"$sexpr": "(text ...)"}`: an S-expression, sent as `SExpr` tree.
//! - `{"$png": true}`: a tiny PNG image as binary.
//! - `{"$notify": [payload...], "result": value}`: notifications first.
//!
//! Keys of the form `"<method> ~ <substring>"` only match requests whose
//! params (as text) contain the substring; they take precedence.
//!
//! Methods without script entry are answered with nil. The handshake is
//! built in: `authenticate` asks for "user confirmation" (a notification
//! plus `--confirm-delay`) and then succeeds (or fails with `--deny`).

use std::collections::HashMap;
use std::io::{BufReader, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::Duration;

use librepcb_rpc::codec::{encode_message, read_message};
use librepcb_rpc::Value;
use serde_json::Value as J;

/// A 1x1 pixel PNG.
const PNG: &[u8] = &[
  0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49,
  0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06,
  0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44,
  0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x00, 0x05, 0x00,
  0x01, 0xff, 0x89, 0x99, 0x3d, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e,
  0x44, 0xae, 0x42, 0x60, 0x82,
];

/// Mock configuration.
struct Config {
  /// The script.
  script: Mutex<HashMap<String, Vec<J>>>,
  /// Delay of the "user confirmation".
  confirm_delay: u64,
  /// Deny authentication.
  deny: bool,
}

fn main() {
  let args: Vec<String> = std::env::args().collect();
  let arg = |name: &str| {
    args
      .iter()
      .position(|a| a == name)
      .and_then(|i| args.get(i + 1))
      .cloned()
  };
  let mut script = HashMap::new();
  if let Some(path) = arg("--script") {
    let text = std::fs::read_to_string(&path).expect("cannot read script");
    let json: J = serde_json::from_str(&text).expect("invalid script JSON");
    for (method, response) in
      json.as_object().expect("script must be an object")
    {
      let seq = match response.get("$seq") {
        Some(J::Array(items)) => items.clone(),
        _ => vec![response.clone()],
      };
      script.insert(method.clone(), seq);
    }
  }
  let config = Arc::new(Config {
    script: Mutex::new(script),
    confirm_delay: arg("--confirm-delay")
      .and_then(|v| v.parse().ok())
      .unwrap_or(0),
    deny: args.iter().any(|a| a == "--deny"),
  });
  let port: u16 = arg("--port")
    .and_then(|v| v.parse().ok())
    .unwrap_or(librepcb_rpc::DEFAULT_PORT);
  let listener =
    TcpListener::bind(("127.0.0.1", port)).expect("cannot bind port");
  eprintln!("Mock RPC server listening on 127.0.0.1:{port}");
  for stream in listener.incoming().flatten() {
    let config = config.clone();
    thread::spawn(move || handle(stream, config));
  }
}

/// Handle one connection.
fn handle(stream: TcpStream, config: Arc<Config>) {
  eprintln!("Client connected.");
  let writer = Arc::new(Mutex::new(stream.try_clone().unwrap()));
  let mut reader = BufReader::new(stream);
  while let Ok(Some(msg)) = read_message(&mut reader) {
    let items = msg.as_array().cloned().unwrap_or_default();
    if items.first().and_then(Value::as_u64) != Some(0) {
      eprintln!("<- (non-request) {msg}");
      continue;
    }
    let id = items.get(1).and_then(Value::as_u64).unwrap_or(0);
    let method = items
      .get(2)
      .and_then(Value::as_str)
      .unwrap_or("")
      .to_string();
    let params = items.get(3).cloned().unwrap_or(Value::Nil);
    eprintln!("<- {method} {}", to_json(&params));
    let (config, writer) = (config.clone(), writer.clone());
    thread::spawn(move || {
      let send = |v: Value| {
        let _ = writer.lock().unwrap().write_all(&encode_message(&v));
      };
      let respond = |status: i64, payload: Value| {
        send(Value::Array(vec![
          1.into(),
          id.into(),
          status.into(),
          payload,
        ]));
      };
      match method.as_str() {
        "initialize" => respond(
          0,
          map(vec![("protocol", 1.into()), ("nonce", "mock-nonce".into())]),
        ),
        "authenticate" => {
          if config.confirm_delay > 0 || config.deny {
            send(Value::Array(vec![
              2.into(),
              id.into(),
              map(vec![("message", "Waiting for user confirmation...".into())]),
            ]));
            thread::sleep(Duration::from_secs(config.confirm_delay));
          }
          if config.deny {
            respond(33, map(vec![("message", "Access denied".into())]));
          } else {
            respond(
              0,
              map(vec![
                ("server", "librepcb".into()),
                ("version", "2.2.0-mock".into()),
                ("session", "11111111-2222-4333-8444-555555555555".into()),
              ]),
            );
          }
        }
        _ => {
          let response = {
            let mut script = config.script.lock().unwrap();
            // Keys "<method> ~ <substring>" match requests whose params
            // contain the substring (checked before the plain method key).
            let params_text = to_json(&params);
            let key = script
              .keys()
              .filter_map(|k| k.split_once(" ~ ").map(|(m, s)| (k, m, s)))
              .find(|(_, m, s)| *m == method && params_text.contains(s))
              .map(|(k, _, _)| k.clone())
              .unwrap_or(method.clone());
            match script.get_mut(&key) {
              Some(seq) if seq.len() > 1 => Some(seq.remove(0)),
              Some(seq) => seq.first().cloned(),
              None => None,
            }
          };
          let Some(response) = response else {
            return respond(0, Value::Nil);
          };
          if let Some(J::Array(err)) = response.get("$error") {
            let code = err.first().and_then(J::as_i64).unwrap_or(100);
            let message = err
              .get(1)
              .and_then(J::as_str)
              .unwrap_or("Error")
              .to_string();
            return respond(code, map(vec![("message", message.into())]));
          }
          let mut result = &response;
          if let Some(J::Array(notifications)) = response.get("$notify") {
            for n in notifications {
              send(Value::Array(vec![2.into(), id.into(), to_mp(n)]));
              thread::sleep(Duration::from_millis(100));
            }
            result = response.get("result").unwrap_or(&J::Null);
          }
          respond(0, to_mp(result));
        }
      }
    });
  }
  eprintln!("Client disconnected.");
}

/// Build a msgpack map.
fn map(items: Vec<(&str, Value)>) -> Value {
  Value::Map(items.into_iter().map(|(k, v)| (k.into(), v)).collect())
}

/// JSON (with the special values) to msgpack.
fn to_mp(v: &J) -> Value {
  match v {
    J::Null => Value::Nil,
    J::Bool(b) => (*b).into(),
    J::Number(n) => n
      .as_i64()
      .map(Value::from)
      .unwrap_or_else(|| n.as_f64().unwrap_or(0.0).into()),
    J::String(s) => s.as_str().into(),
    J::Array(a) => Value::Array(a.iter().map(to_mp).collect()),
    J::Object(o) => {
      if let Some(J::String(text)) = o.get("$sexpr") {
        return parse_sexpr(text);
      }
      if o.contains_key("$png") {
        return Value::Binary(PNG.to_vec());
      }
      Value::Map(
        o.iter()
          .map(|(k, v)| (k.as_str().into(), to_mp(v)))
          .collect(),
      )
    }
  }
}

/// msgpack to JSON (for logging).
fn to_json(v: &Value) -> String {
  v.to_string()
}

/// Minimal S-expression parser (lists, bare tokens, quoted strings).
fn parse_sexpr(text: &str) -> Value {
  let mut tokens = Vec::new();
  let mut chars = text.chars().peekable();
  while let Some(&c) = chars.peek() {
    match c {
      '(' | ')' => {
        tokens.push(c.to_string());
        chars.next();
      }
      '"' => {
        chars.next();
        let mut s = String::from("\"");
        while let Some(c) = chars.next() {
          match c {
            '"' => break,
            '\\' => s.push(chars.next().unwrap_or('\\')),
            c => s.push(c),
          }
        }
        tokens.push(s);
      }
      c if c.is_whitespace() => {
        chars.next();
      }
      _ => {
        let mut s = String::new();
        while let Some(&c) = chars.peek() {
          if c.is_whitespace() || c == '(' || c == ')' {
            break;
          }
          s.push(c);
          chars.next();
        }
        tokens.push(s);
      }
    }
  }
  fn node(tokens: &[String], pos: &mut usize) -> Value {
    let t = &tokens[*pos];
    *pos += 1;
    if t == "(" {
      let mut items = Vec::new();
      while *pos < tokens.len() && tokens[*pos] != ")" {
        items.push(node(tokens, pos));
      }
      *pos += 1;
      Value::Array(items)
    } else {
      Value::from(t.strip_prefix('"').unwrap_or(t))
    }
  }
  node(&tokens, &mut 0)
}
