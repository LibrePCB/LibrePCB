//! Client for the RPC server of the LibrePCB application.
//!
//! Implements the transport protocol documented in
//! `dev/doxygen/pages/rpc_interface.md`: MessagePack over TCP, the
//! `initialize`/`authenticate` handshake (instance proofs + Ed25519
//! signature, see [instance] for the discovery), pipelined
//! requests, notifications with the rolling result merge, and cancellation.
//! The available methods are documented in
//! `dev/doxygen/pages/rpc_interface_api.md`.
//!
//! Plain blocking I/O: each [Client] owns a reader thread which dispatches
//! responses and notifications to the waiting [Call]s, so a client can be
//! used from several threads at once.

pub mod codec;
pub mod instance;

use std::collections::HashMap;
use std::fmt;
use std::io::{BufReader, Write};
use std::net::{Shutdown, SocketAddr, TcpStream};
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use std::sync::mpsc::{channel, Receiver, RecvTimeoutError, Sender};
use std::sync::{Arc, Mutex, MutexGuard};
use std::thread;
use std::time::{Duration, Instant};

pub use rmpv::Value;

/// The protocol version spoken by this client.
pub const PROTOCOL_VERSION: i64 = 1;

/// Error code of the server: the connection is not authenticated.
pub const ERROR_UNAUTHENTICATED: i64 = 30;

/// Error code of the server: the method does not exist.
pub const ERROR_METHOD_NOT_FOUND: i64 = 31;

/// Error code of the server: authentication or permission denied.
pub const ERROR_ACCESS_DENIED: i64 = 33;

/// Error code of the server: internal error (a bug in LibrePCB).
pub const ERROR_INTERNAL: i64 = 39;

/// Error code of the server: invalid method arguments.
pub const ERROR_INVALID_ARGS: i64 = 40;

/// Error code of the server: the object handle is invalid.
pub const ERROR_INVALID_HANDLE: i64 = 41;

/// Error code of the server: the application is in an unexpected state.
pub const ERROR_UNEXPECTED_STATE: i64 = 50;

/// Error code of the server: the request was cancelled.
pub const ERROR_CANCELLED: i64 = 99;

/// An error response of the server.
#[derive(Clone, Debug)]
pub struct RpcError {
  /// The error code (see the API specification).
  pub code: i64,
  /// The error message.
  pub message: String,
}

/// Any error of a call.
#[derive(Clone, Debug)]
pub enum Error {
  /// The server responded with an error.
  Rpc(RpcError),
  /// The connection is (or was) closed.
  ConnectionLost(String),
  /// The server violated the protocol.
  Protocol(String),
}

impl fmt::Display for Error {
  fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
    match self {
      Error::Rpc(e) => write!(f, "{} (RPC error {})", e.message, e.code),
      Error::ConnectionLost(msg) => write!(f, "Connection lost: {msg}"),
      Error::Protocol(msg) => write!(f, "Protocol error: {msg}"),
    }
  }
}

impl std::error::Error for Error {}

/// An Ed25519 key pair identifying a client application.
pub struct KeyPair(ed25519_compact::KeyPair);

impl KeyPair {
  /// Create the key pair from a (secret, random) 32-byte seed.
  pub fn from_seed(seed: [u8; 32]) -> Self {
    Self(ed25519_compact::KeyPair::from_seed(
      ed25519_compact::Seed::new(seed),
    ))
  }

  /// The public key as 64 hex characters.
  pub fn pubkey_hex(&self) -> String {
    to_hex(self.0.pk.as_ref())
  }

  /// Sign a message, returning the signature as 128 hex characters.
  pub fn sign_hex(&self, message: &[u8]) -> String {
    to_hex(self.0.sk.sign(message, None).as_ref())
  }
}

/// Encode bytes as lowercase hex string.
pub fn to_hex(bytes: &[u8]) -> String {
  bytes.iter().map(|b| format!("{b:02x}")).collect()
}

/// Messages from the reader thread to a pending call.
enum Msg {
  /// A notification payload.
  Notification(Value),
  /// The final outcome.
  Done(Result<Value, Error>),
}

/// Shared state of a client.
struct Inner {
  /// The stream used for writing.
  writer: Mutex<TcpStream>,
  /// Senders of all pending calls, by msgid.
  pending: Mutex<HashMap<u32, Sender<Msg>>>,
  /// The next msgid to use (0 is reserved).
  next_id: AtomicU32,
  /// Whether the connection is still open.
  alive: AtomicBool,
}

impl Inner {
  /// Send a message, marking the connection as dead on failure.
  fn send(&self, msg: &Value) -> Result<(), Error> {
    let bytes = codec::encode_message(msg);
    let mut writer = lock(&self.writer);
    writer
      .write_all(&bytes)
      .and_then(|_| writer.flush())
      .map_err(|e| {
        self.alive.store(false, Ordering::SeqCst);
        Error::ConnectionLost(e.to_string())
      })
  }

  /// Fail all pending calls (connection closed).
  fn fail_all(&self, reason: &str) {
    self.alive.store(false, Ordering::SeqCst);
    for (_, tx) in lock(&self.pending).drain() {
      let _ = tx.send(Msg::Done(Err(Error::ConnectionLost(reason.into()))));
    }
  }
}

/// A connection to the RPC server.
#[derive(Clone)]
pub struct Client {
  /// Shared state (also referenced by the reader thread).
  inner: Arc<Inner>,
}

impl Client {
  /// Connect to the server (without handshake).
  pub fn connect(addr: SocketAddr, timeout: Duration) -> std::io::Result<Self> {
    let stream = TcpStream::connect_timeout(&addr, timeout)?;
    stream.set_nodelay(true)?;
    let reader = stream.try_clone()?;
    let inner = Arc::new(Inner {
      writer: Mutex::new(stream),
      pending: Mutex::new(HashMap::new()),
      next_id: AtomicU32::new(1),
      alive: AtomicBool::new(true),
    });
    let inner2 = inner.clone();
    thread::Builder::new()
      .name("rpc-client-reader".into())
      .spawn(move || reader_loop(inner2, reader))?;
    Ok(Self { inner })
  }

  /// Whether the connection is still open.
  pub fn is_alive(&self) -> bool {
    self.inner.alive.load(Ordering::SeqCst)
  }

  /// Close the connection (all pending calls fail).
  pub fn close(&self) {
    let _ = lock(&self.inner.writer).shutdown(Shutdown::Both);
    self.inner.fail_all("closed by client");
  }

  /// Start a request. Wait for its outcome with the returned [Call].
  pub fn request(&self, method: &str, params: Value) -> Result<Call, Error> {
    if !self.is_alive() {
      return Err(Error::ConnectionLost("connection is closed".into()));
    }
    let mut id = self.inner.next_id.fetch_add(1, Ordering::SeqCst);
    if id == 0 {
      id = self.inner.next_id.fetch_add(1, Ordering::SeqCst);
    }
    let (tx, rx) = channel();
    lock(&self.inner.pending).insert(id, tx);
    let msg = Value::Array(vec![
      Value::from(0),
      Value::from(id),
      Value::from(method),
      params,
    ]);
    let call = Call {
      inner: self.inner.clone(),
      id,
      rx,
      result: Value::Map(Vec::new()),
      streamed: false,
    };
    self.inner.send(&msg)?;
    Ok(call)
  }

  /// Call a method and block until its (merged) result is available.
  pub fn call(&self, method: &str, params: Value) -> Result<Value, Error> {
    self.request(method, params)?.wait()
  }

  /// Send `initialize` and return the nonce for `authenticate`.
  pub fn initialize(&self) -> Result<String, Error> {
    let result = self.call(
      "initialize",
      Value::Map(vec![("protocol".into(), PROTOCOL_VERSION.into())]),
    )?;
    let protocol = get(&result, "protocol").and_then(Value::as_i64);
    if protocol != Some(PROTOCOL_VERSION) {
      return Err(Error::Protocol(format!(
        "unsupported protocol version {protocol:?}"
      )));
    }
    get(&result, "nonce")
      .and_then(Value::as_str)
      .map(str::to_string)
      .ok_or_else(|| Error::Protocol("no nonce received".into()))
  }

  /// Start the `authenticate` request. It might take a long time to
  /// complete if the user has to confirm the connection in the
  /// application first (then a notification is sent).
  ///
  /// `client_nonce` is the challenge for the server proof, which must be
  /// verified by the caller (see [instance::Instance::verify_server_proof]).
  pub fn authenticate(
    &self,
    name: &str,
    key: &KeyPair,
    instance: &instance::Instance,
    nonce: &str,
    client_nonce: &str,
  ) -> Result<Call, Error> {
    self.request(
      "authenticate",
      Value::Map(vec![
        ("name".into(), name.into()),
        ("nonce".into(), client_nonce.into()),
        ("proof".into(), instance.client_proof(nonce).into()),
        ("pubkey".into(), key.pubkey_hex().into()),
        (
          "signature".into(),
          key
            .sign_hex(format!("librepcb-rpc-auth:{nonce}").as_bytes())
            .into(),
        ),
      ]),
    )
  }
}

/// A pending request.
pub struct Call {
  /// Shared client state.
  inner: Arc<Inner>,
  /// The msgid.
  id: u32,
  /// Receives notifications and the outcome.
  rx: Receiver<Msg>,
  /// The rolling result (merged from notification fragments).
  result: Value,
  /// Whether any result fragment was received.
  streamed: bool,
}

impl Call {
  /// Wait up to `timeout` for the outcome. Notification payloads are passed
  /// to `on_notification`. Returns `None` on timeout (the call is still
  /// pending then).
  pub fn wait_timeout(
    &mut self,
    timeout: Duration,
    on_notification: &mut dyn FnMut(&Value),
  ) -> Option<Result<Value, Error>> {
    let deadline = Instant::now() + timeout;
    loop {
      let remaining = deadline.saturating_duration_since(Instant::now());
      let msg = match self.rx.recv_timeout(remaining) {
        Ok(msg) => Ok(msg),
        Err(RecvTimeoutError::Timeout) => return None,
        Err(RecvTimeoutError::Disconnected) => Err(()),
      };
      if let Some(outcome) = self.process(msg, on_notification) {
        return Some(outcome);
      }
    }
  }

  /// Block until the outcome is available.
  pub fn wait(mut self) -> Result<Value, Error> {
    loop {
      let msg = self.rx.recv().map_err(|_| ());
      if let Some(outcome) = self.process(msg, &mut |_| {}) {
        return outcome;
      }
    }
  }

  /// Process a received message (`Err` if the reader stopped). Returns the
  /// outcome if the call is finished.
  fn process(
    &mut self,
    msg: Result<Msg, ()>,
    on_notification: &mut dyn FnMut(&Value),
  ) -> Option<Result<Value, Error>> {
    match msg {
      Ok(Msg::Notification(payload)) => {
        if let Some(fragment) = get(&payload, "result") {
          merge(&mut self.result, fragment);
          self.streamed = true;
        }
        on_notification(&payload);
        None
      }
      Ok(Msg::Done(Ok(payload))) if self.streamed => {
        merge(&mut self.result, &payload);
        Some(Ok(std::mem::replace(&mut self.result, Value::Nil)))
      }
      Ok(Msg::Done(outcome)) => Some(outcome),
      Err(()) => Some(Err(Error::ConnectionLost("reader stopped".into()))),
    }
  }

  /// Ask the server to cancel the request (cooperative, the outcome still
  /// arrives through [Call::wait_timeout]).
  pub fn cancel(&self) {
    let msg = Value::Array(vec![Value::from(3), Value::from(self.id)]);
    let _ = self.inner.send(&msg);
  }
}

impl Drop for Call {
  fn drop(&mut self) {
    lock(&self.inner.pending).remove(&self.id);
  }
}

/// The reader thread: dispatches incoming messages to the pending calls.
fn reader_loop(inner: Arc<Inner>, stream: TcpStream) {
  let mut reader = BufReader::new(stream);
  let reason = loop {
    let msg = match codec::read_message(&mut reader) {
      Ok(Some(msg)) => msg,
      Ok(None) => break "closed by server".to_string(),
      Err(e) => break e.to_string(),
    };
    let Some(items) = msg.as_array() else {
      continue;
    };
    let kind = items.first().and_then(Value::as_u64);
    let id = items.get(1).and_then(Value::as_u64).unwrap_or(0) as u32;
    match kind {
      Some(0) => {
        // Server-initiated requests are not supported by this client.
        let _ = inner.send(&Value::Array(vec![
          Value::from(1),
          Value::from(id),
          Value::from(31),
          Value::Map(vec![("message".into(), "Method not found".into())]),
        ]));
      }
      Some(1) => {
        let status = items.get(2).and_then(Value::as_i64).unwrap_or(-1);
        let payload = items.get(3).cloned().unwrap_or(Value::Nil);
        let outcome = if status == 0 {
          Ok(payload)
        } else {
          let message = get(&payload, "message")
            .and_then(Value::as_str)
            .unwrap_or("Unknown error")
            .to_string();
          Err(Error::Rpc(RpcError {
            code: status,
            message,
          }))
        };
        if let Some(tx) = lock(&inner.pending).remove(&id) {
          let _ = tx.send(Msg::Done(outcome));
        }
      }
      Some(2) => {
        let payload = items.get(2).cloned().unwrap_or(Value::Nil);
        if let Some(tx) = lock(&inner.pending).get(&id) {
          let _ = tx.send(Msg::Notification(payload));
        }
      }
      _ => {} // Unknown message types are ignored.
    }
  };
  inner.fail_all(&reason);
}

/// Get a member of a map value by key.
pub fn get<'a>(value: &'a Value, key: &str) -> Option<&'a Value> {
  value
    .as_map()?
    .iter()
    .find(|(k, _)| k.as_str() == Some(key))
    .map(|(_, v)| v)
}

/// Merge a result fragment into the rolling result: maps recursively,
/// arrays are appended, anything else (including nil) overwrites.
pub fn merge(dst: &mut Value, src: &Value) {
  match (dst, src) {
    (Value::Map(d), Value::Map(s)) => {
      for (key, value) in s {
        if let Some((_, existing)) = d.iter_mut().find(|(k, _)| k == key) {
          merge(existing, value);
        } else {
          d.push((key.clone(), value.clone()));
        }
      }
    }
    (Value::Array(d), Value::Array(s)) => d.extend(s.iter().cloned()),
    (d, s) => *d = s.clone(),
  }
}

/// Lock a mutex, ignoring poisoning (the protected data stays consistent).
pub fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
  mutex.lock().unwrap_or_else(|e| e.into_inner())
}

#[cfg(test)]
mod tests {
  use super::*;

  fn map(items: Vec<(&str, Value)>) -> Value {
    Value::Map(items.into_iter().map(|(k, v)| (k.into(), v)).collect())
  }

  #[test]
  fn test_merge() {
    let mut r = Value::Map(Vec::new());
    merge(&mut r, &map(vec![("libs", Value::Array(vec![1.into()]))]));
    merge(&mut r, &map(vec![("libs", Value::Array(vec![2.into()]))]));
    merge(&mut r, &map(vec![("count", 5.into())]));
    merge(&mut r, &map(vec![("name", "x".into())]));
    merge(&mut r, &map(vec![])); // Fully streamed response.
    merge(&mut r, &map(vec![("count", 9.into())]));
    merge(&mut r, &map(vec![("name", Value::Nil)]));
    assert_eq!(
      r,
      map(vec![
        ("libs", Value::Array(vec![1.into(), 2.into()])),
        ("count", 9.into()),
        ("name", Value::Nil)
      ])
    );
  }

  #[test]
  fn test_keypair() {
    let key = KeyPair::from_seed([7; 32]);
    assert_eq!(key.pubkey_hex().len(), 64);
    assert_eq!(key.sign_hex(b"nonce").len(), 128);
  }
}
