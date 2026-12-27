//! The RPC server.
//!
//! The protocol and the overall architecture are documented in
//! `dev/doxygen/pages/rpc_interface.md`.
//!
//! # Implementation
//!
//! * Requests are passed to a [DispatchFn] callback (fire-and-forget), and
//!   answered later through [RpcServer::respond] (from any thread). In the
//!   application, the callback is implemented in C++ (see
//!   `ffi/rpc_server_ffi.rs`), which marshals the request to the GUI thread.
//! * This includes the `ping`, `initialize` and `authenticate` requests:
//!   The authentication is implemented on the C++ side, and the reply to an
//!   `authenticate` request implicitly (un-)authenticates the connection
//!   (success/error). While a connection is not authenticated, other
//!   requests are rejected without being dispatched.
//! * The server tracks the pending requests (dispatched, but not replied
//!   yet) per connection to enforce the protocol invariants, e.g. exactly
//!   one response per request, and notifications only while the request
//!   is pending. A msgid is only unique per connection, so all methods
//!   take the connection ID as well.
//!
//! # Threading Model
//!
//! No async runtime is used, just plain threads (the number of local
//! clients is small, so this is by far the simplest option):
//!
//! * The accept loop runs on its own thread, polling the non-blocking
//!   listener. This makes it trivially interruptible on every platform.
//! * Each connection has a reader thread, which blocks on decoding
//!   messages and dispatches them, and a writer thread, which sends the
//!   queued messages. This decouples blocking writes from the rest:
//!   Responses and notifications are only queued, so they can be sent from
//!   any thread at any time and never block.
//! * The reader thread keeps reading (and dispatching) further requests
//!   while previous ones are still being processed (pipelining).

mod codec;
mod connection;
mod protocol;
mod rpc_api;

// Re-Exports
pub use protocol::RpcError;
pub use rpc_api::RpcErrorCode;

use std::collections::HashMap;
use std::io;
use std::net::TcpListener;
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError, RwLock};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use connection::RpcConnection;
use rmpv::Value;

/// Maximum number of simultaneously open connections. Further connections
/// are closed immediately. This bounds the number of threads and the
/// per-connection state, so that a (misbehaving or malicious) local process
/// cannot make the application allocate arbitrary resources just by opening
/// sockets.
const MAX_CONNECTIONS: usize = 30;

/// Poll interval of the non-blocking accept loop.
const ACCEPT_POLL_INTERVAL: Duration = Duration::from_millis(20);

/// Maximum time [RpcServer::stop] waits for the connection threads to
/// finish. After this timeout they are detached (which is fine during
/// application teardown), but only once no callback is being invoked
/// anymore, since callbacks are never invoked once stopping started.
const STOP_TIMEOUT: Duration = Duration::from_secs(3);

/// Generator for connection IDs. Global, so that IDs are unique within the
/// process, even across server restarts.
static NEXT_CONN_ID: AtomicU32 = AtomicU32::new(0);

/// Callback which handles a request: `(conn_id, msgid, method, params)`.
///
/// The params are opaque to the server, they are only interpreted by the
/// command handlers. The callback is invoked on the connection's reader
/// thread, i.e. possibly concurrently from multiple threads, but strictly
/// sequentially per connection, so it must not block (and must not call
/// [RpcServer::stop], which would deadlock). If it returns
/// `Ok(())`, the request must be answered exactly once later (from any
/// thread) with [RpcServer::reply_success], [RpcServer::reply_error] or
/// [RpcServer::respond], unless the msgid is 0 (no response desired).
/// Otherwise the returned error is sent as response immediately (e.g. for
/// params which could not be converted at the FFI boundary).
pub type DispatchFn =
  Box<dyn Fn(u32, u32, &str, &Value) -> Result<(), RpcError> + Send + Sync>;

/// Callback which cancels a pending request: `(conn_id, msgid)`.
///
/// Invoked from the connection's reader thread, only for pending requests
/// (must not call [RpcServer::stop], which would deadlock). The request must still be answered exactly once (typically with a
/// "cancelled" error, or with the normal result if the work already
/// completed). When a connection was closed (by the client or by
/// [RpcServer::close]), it is invoked once with the reserved msgid 0 to
/// cancel all requests of that connection (their responses are dropped).
/// Once [RpcServer::stop] was called, no callbacks are invoked anymore.
pub type CancelFn = Box<dyn Fn(u32, u32) + Send + Sync>;

/// The RPC server, listening on 127.0.0.1.
///
/// All methods may be called from any thread and don't block, except
/// [RpcServer::stop]. The server's threads hold references to it, so
/// dropping it does not stop it: It keeps running until [RpcServer::stop]
/// is called.
pub struct RpcServer {
  /// The port on which the server is listening.
  pub port: u16,
  /// Whether the server is running, i.e. accepts connections and invokes
  /// callbacks (cleared when stopping).
  running: AtomicBool,
  /// The accept loop thread, until the server is stopped.
  accept_thread: Mutex<Option<JoinHandle<()>>>,
  /// Open connections, by connection ID.
  connections: Mutex<HashMap<u32, Arc<RpcConnection>>>,
  /// Number of running connection reader threads.
  active_connections: AtomicUsize,
  /// The request callback.
  dispatch: DispatchFn,
  /// The cancel callback.
  cancel: CancelFn,
  /// Read-locked while invoking a callback, so that [RpcServer::stop] can
  /// wait for callbacks which are currently being invoked.
  invoking: RwLock<()>,
}

impl RpcServer {
  /// Start a server listening on 127.0.0.1, on a port assigned by the OS.
  pub fn new(dispatch: DispatchFn, cancel: CancelFn) -> io::Result<Arc<Self>> {
    let listener = TcpListener::bind(("127.0.0.1", 0))?;
    let port = listener.local_addr()?.port();
    listener.set_nonblocking(true)?;
    let server = Arc::new(Self {
      port,
      running: AtomicBool::new(true),
      accept_thread: Mutex::default(),
      connections: Mutex::default(),
      active_connections: AtomicUsize::new(0),
      dispatch,
      cancel,
      invoking: RwLock::default(),
    });
    let accept_server = server.clone();
    let handle = thread::Builder::new()
      .name("rpc-listener".to_string())
      .spawn(move || accept_server.accept_loop(listener))?;
    *lock(&server.accept_thread) = Some(handle);
    Ok(server)
  }

  /// Send the success response of a pending request (see [RpcServer::respond]).
  pub fn reply_success(
    &self,
    conn_id: u32,
    msgid: u32,
    result: &Value,
  ) -> bool {
    self.respond(conn_id, msgid, 0, result)
  }

  /// Send the error response of a pending request (see [RpcServer::respond]).
  pub fn reply_error(
    &self,
    conn_id: u32,
    msgid: u32,
    error: &RpcError,
  ) -> bool {
    self.respond(conn_id, msgid, error.code() as u32, &error.to_payload())
  }

  /// Send the response of a pending request, with the status (0 or the
  /// error code) and the payload (the result or the error map).
  ///
  /// Returns `false` (and drops the response) if the request is not pending,
  /// e.g. because it was already replied or the connection was closed.
  pub fn respond(
    &self,
    conn_id: u32,
    msgid: u32,
    status: u32,
    payload: &Value,
  ) -> bool {
    self
      .get_connection(conn_id)
      .is_some_and(|conn| conn.respond(msgid, status, payload))
  }

  /// Send a notification for a pending request.
  ///
  /// Returns `false` (and drops the notification) if the request is not
  /// pending, e.g. because it was already replied or the connection was
  /// closed.
  pub fn notify(&self, conn_id: u32, msgid: u32, payload: &Value) -> bool {
    self
      .get_connection(conn_id)
      .is_some_and(|conn| conn.notify(msgid, payload))
  }

  /// Close a connection (e.g. if the client is no longer authorized). Its
  /// threads finish asynchronously, then the cancel callback is invoked
  /// with msgid 0. Closing an unknown connection is a no-op.
  pub fn close(&self, conn_id: u32) {
    if let Some(conn) = self.get_connection(conn_id) {
      conn.shutdown();
    }
  }

  /// Stop the server: Close the listener and all connections, and wait (with
  /// timeout) for the connection threads to finish. Closing the connections
  /// unblocks the reader threads (EOF) and the writer threads (write error
  /// or closed channel). Callbacks currently being invoked are waited for,
  /// but no new callbacks are invoked (not even the cancel callback for the
  /// closed connections). Calling this on a stopped server is a no-op.
  pub fn stop(&self) {
    self.running.store(false, Ordering::SeqCst);
    // Join the accept loop first, so no connection can be opened after
    // the open connections were closed.
    if let Some(handle) = lock(&self.accept_thread).take() {
      let _ = handle.join();
    }
    for (_, conn) in lock(&self.connections).drain() {
      conn.shutdown();
    }
    let deadline = Instant::now() + STOP_TIMEOUT;
    while self.active_connections.load(Ordering::SeqCst) > 0 {
      if Instant::now() >= deadline {
        eprintln!("RPC: Timeout while stopping connection threads.");
        break;
      }
      thread::sleep(Duration::from_millis(10));
    }
    // Connection threads may outlive this call (after the timeout), but they
    // don't invoke callbacks anymore (see invoke_*()). Wait for callbacks
    // which are currently being invoked (the guard is released immediately,
    // also if the lock is poisoned).
    drop(self.invoking.write());
  }

  /// Invoke the dispatch callback (see [DispatchFn]), unless the server is
  /// being stopped (then the request is silently dropped).
  ///
  /// Note: Callbacks are only invoked while holding the read lock and while
  /// still running. Since [RpcServer::stop] clears the running flag first
  /// and acquires the write lock last, no callback is invoked anymore once
  /// it returned. The flag is needed as the lock alone does not prevent a
  /// callback from being invoked while waiting for the write lock (it is
  /// not fair).
  fn invoke_dispatch(
    &self,
    conn_id: u32,
    msgid: u32,
    method: &str,
    params: &Value,
  ) -> Result<(), RpcError> {
    let _guard = self.invoking.read().unwrap_or_else(PoisonError::into_inner);
    if self.running.load(Ordering::SeqCst) {
      (self.dispatch)(conn_id, msgid, method, params)
    } else {
      Ok(())
    }
  }

  /// Invoke the cancel callback (see [CancelFn]), unless the server is
  /// being stopped (see [RpcServer::invoke_dispatch]).
  fn invoke_cancel(&self, conn_id: u32, msgid: u32) {
    let _guard = self.invoking.read().unwrap_or_else(PoisonError::into_inner);
    if self.running.load(Ordering::SeqCst) {
      (self.cancel)(conn_id, msgid);
    }
  }

  /// Get an open connection.
  fn get_connection(&self, conn_id: u32) -> Option<Arc<RpcConnection>> {
    lock(&self.connections).get(&conn_id).cloned()
  }

  /// The accept loop, running on its own thread until the server is stopped.
  fn accept_loop(self: Arc<Self>, listener: TcpListener) {
    while self.running.load(Ordering::SeqCst) {
      match listener.accept() {
        Ok((stream, _)) => {
          if self.active_connections.load(Ordering::SeqCst) >= MAX_CONNECTIONS {
            // Dropping the stream closes the connection, without any message
            // (the connection is not even authenticated yet).
            eprintln!("RPC: Rejecting connection, limit reached.");
            continue;
          }
          let id = NEXT_CONN_ID.fetch_add(1, Ordering::SeqCst);
          if let Err(e) = RpcConnection::open(&self, id, stream) {
            eprintln!("RPC: Failed to open connection: {e}");
          }
        }
        Err(e) if e.kind() == io::ErrorKind::WouldBlock => {
          thread::sleep(ACCEPT_POLL_INTERVAL);
        }
        Err(e) => {
          eprintln!("RPC: Accepting connection failed: {e}");
          break;
        }
      }
    }
  }
}

/// Lock a mutex, ignoring a poisoned state (a panic in another thread
/// doesn't justify failing the whole server).
fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
  mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

#[cfg(test)]
mod tests {
  use super::*;
  use std::io::{BufReader, Write};
  use std::net::TcpStream;
  use std::sync::mpsc;

  /// The token the test's emulated C++ initialize handler accepts.
  const TOKEN: &str = "0123456789abcdef0123456789abcdef";

  /// A TCP client connected to the test server, speaking the msgpack protocol.
  struct TestClient {
    reader: BufReader<TcpStream>,
    writer: TcpStream,
  }

  impl TestClient {
    /// Connect without authenticating.
    fn new_unauthenticated(port: u16) -> Self {
      let stream = TcpStream::connect(("127.0.0.1", port)).unwrap();
      // Timeout to avoid hanging forever if the server does not respond.
      stream
        .set_read_timeout(Some(Duration::from_secs(10)))
        .unwrap();
      Self {
        reader: BufReader::new(stream.try_clone().unwrap()),
        writer: stream,
      }
    }

    /// Connect and authenticate: Send the `initialize` request, emulate
    /// the C++ handshake handler on the forwarded request (reply), then
    /// send the `authenticate` request with the test token, emulate the
    /// C++ authentication handler (validate token, mark authenticated,
    /// reply) and read the responses.
    fn new(server: &RpcServer, dispatch: &TestDispatch) -> Self {
      let mut client = Self::new_unauthenticated(server.port);
      client.send_initialize();
      emulate_cpp_initialize(server, dispatch);
      assert!(client.read_ok(1).is_map(), "initialize failed");
      client.send_authenticate(TOKEN);
      assert!(
        emulate_cpp_authenticate(server, dispatch, TOKEN),
        "authenticate failed"
      );
      assert!(client.read_ok(2).is_map(), "authenticate failed");
      client
    }

    /// Send a message (one msgpack value).
    fn send(&mut self, value: &Value) {
      let bytes = codec::encode_message(value);
      self.writer.write_all(&bytes).unwrap();
      self.writer.flush().unwrap();
    }

    /// Send a request.
    fn send_request(&mut self, msgid: u32, method: &str, params: Value) {
      self.send(&Value::Array(vec![
        Value::from(0),
        Value::from(msgid),
        Value::from(method),
        params,
      ]));
    }

    /// Send an `initialize` request (handshake, no authentication).
    fn send_initialize(&mut self) {
      self.send_request(
        1,
        "initialize",
        Value::Map(vec![(Value::from("protocol"), Value::from(1))]),
      );
    }

    /// Send an `authenticate` request with the given token (msgid 2).
    fn send_authenticate(&mut self, token: &str) {
      self.send_request(
        2,
        "authenticate",
        Value::Map(vec![
          (Value::from("name"), Value::from("test")),
          (Value::from("token"), Value::from(token)),
        ]),
      );
    }

    /// Read one message (blocking, with timeout). Returns `None` on EOF,
    /// i.e. if the server closed the connection.
    fn read(&mut self) -> Option<Value> {
      codec::decode_message(&mut self.reader, &|| usize::MAX)
        .unwrap_or_else(|e| panic!("failed to decode a message: {e}"))
    }

    /// Read a response, asserting that it is a response for the given
    /// msgid. Returns `(status, payload)` — the status is 0 on success,
    /// otherwise the error code (the payload is then the error map).
    fn read_response(&mut self, msgid: u32) -> (Value, Value) {
      let message = self.read().expect("connection closed unexpectedly");
      let items = message.as_array().unwrap();
      assert_eq!(items[0], Value::from(1), "not a response: {message:?}");
      assert_eq!(
        items[1],
        Value::from(msgid),
        "unexpected msgid: {message:?}"
      );
      assert_eq!(items.len(), 4, "invalid response: {message:?}");
      (items[2].clone(), items[3].clone())
    }

    /// Read a response, asserting that it is a success response (status 0).
    /// Returns the payload.
    fn read_ok(&mut self, msgid: u32) -> Value {
      let (status, payload) = self.read_response(msgid);
      assert_eq!(status, Value::from(0), "expected success: {payload:?}");
      payload
    }

    /// Read a response, asserting that it failed with the given error
    /// code (and carries an error message in the payload).
    fn read_error(&mut self, msgid: u32, code: RpcErrorCode) {
      let (status, payload) = self.read_response(msgid);
      assert_eq!(status, Value::from(code as u32));
      let pairs = payload.as_map().expect("expected an error payload");
      assert!(
        pairs.iter().any(|(key, _)| key.as_str() == Some("message")),
        "error payload without a message: {payload:?}"
      );
    }
  }

  /// Get a field of a map value.
  fn field<'a>(value: &'a Value, key: &str) -> Option<&'a Value> {
    value
      .as_map()?
      .iter()
      .find(|(k, _)| k.as_str() == Some(key))
      .map(|(_, v)| v)
  }

  /// Wait until a condition is fulfilled, panicking after a timeout.
  fn wait_until(what: &str, condition: impl Fn() -> bool) {
    let deadline = Instant::now() + Duration::from_secs(10);
    while !condition() {
      assert!(Instant::now() < deadline, "timeout: {what}");
      thread::sleep(Duration::from_millis(10));
    }
  }

  /// A dispatch handler which forwards all requests into a channel (to be
  /// replied by the test code, just like the C++ integration would).
  type TestDispatch = mpsc::Receiver<(u32, u32, String, Value)>;

  /// Create a dispatch + cancel callback pair which forward the calls
  /// into channels.
  fn forwarding_handlers() -> (
    DispatchFn,
    CancelFn,
    TestDispatch,
    mpsc::Receiver<(u32, u32)>,
  ) {
    let (dispatch_tx, dispatch_rx) = mpsc::channel();
    let (cancel_tx, cancel_rx) = mpsc::channel();
    (
      Box::new(
        move |conn_id: u32, msgid: u32, method: &str, params: &Value| {
          let _ = dispatch_tx.send((
            conn_id,
            msgid,
            method.to_string(),
            params.clone(),
          ));
          Ok(())
        },
      ),
      Box::new(move |conn_id: u32, msgid: u32| {
        let _ = cancel_tx.send((conn_id, msgid));
      }),
      dispatch_rx,
      cancel_rx,
    )
  }

  /// Create a started test server with forwarding handlers.
  fn spawn_server() -> (Arc<RpcServer>, TestDispatch, mpsc::Receiver<(u32, u32)>)
  {
    let (dispatch, cancel, dispatch_rx, cancel_rx) = forwarding_handlers();
    let server = spawn_server_with_handlers(dispatch, cancel);
    (server, dispatch_rx, cancel_rx)
  }

  /// Create a started test server with the given handlers.
  fn spawn_server_with_handlers(
    dispatch: DispatchFn,
    cancel: CancelFn,
  ) -> Arc<RpcServer> {
    RpcServer::new(dispatch, cancel).unwrap()
  }

  /// Emulate the C++ handshake handler on a forwarded `initialize`
  /// request: Reply with the negotiated version (does not authenticate).
  fn emulate_cpp_initialize(server: &RpcServer, dispatch: &TestDispatch) {
    let (conn_id, msgid, method, params) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(method, "initialize");
    assert_eq!(field(&params, "protocol"), Some(&Value::from(1)));
    server.reply_success(
      conn_id,
      msgid,
      &Value::Map(vec![(Value::from("protocol"), Value::from(1))]),
    );
  }

  /// Emulate the C++ authentication handler on a forwarded `authenticate`
  /// request: Validate the token and reply. The server authenticates the
  /// connection implicitly from the reply (success/error).
  /// Returns whether the token was accepted.
  fn emulate_cpp_authenticate(
    server: &RpcServer,
    dispatch: &TestDispatch,
    expected_token: &str,
  ) -> bool {
    let (conn_id, msgid, method, params) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(method, "authenticate");
    let token = field(&params, "token").and_then(Value::as_str);
    let authenticated = token == Some(expected_token);
    if authenticated {
      server.reply_success(conn_id, msgid, &Value::Map(Vec::new()));
    } else {
      server.reply_error(
        conn_id,
        msgid,
        &RpcError::new(RpcErrorCode::AccessDenied),
      );
    }
    authenticated
  }

  /// Emulate the C++ ping handler on a forwarded request (empty result).
  fn emulate_cpp_ping(server: &RpcServer, dispatch: &TestDispatch) {
    let (conn_id, msgid, method, _params) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(method, "ping");
    server.reply_success(conn_id, msgid, &Value::Map(Vec::new()));
  }

  /// Emulate a C++ action method handler, named "action".
  fn emulate_cpp_action(server: &RpcServer, dispatch: &TestDispatch) {
    let (conn_id, msgid, method, _params) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(method, "action");
    server.reply_success(conn_id, msgid, &Value::Map(Vec::new()));
  }

  #[test]
  fn test_initialize_and_authenticate() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new_unauthenticated(server.port);
    // The handshake is dispatched to the handler, with the format in the
    // params. Its reply does NOT authenticate the connection:
    client.send_initialize();
    let (conn_id, msgid, method, params) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(method, "initialize");
    assert_eq!(field(&params, "protocol"), Some(&Value::from(1)));
    server.reply_success(
      conn_id,
      msgid,
      &Value::Map(vec![(Value::from("protocol"), Value::from(1))]),
    );
    assert!(client.read_ok(1).is_map());
    client.send_request(2, "action", Value::Map(Vec::new()));
    client.read_error(2, RpcErrorCode::Unauthenticated);
    // The authentication is dispatched with the token in the params (the
    // whole validation is up to the C++ side) — its reply authenticates:
    client.send_authenticate(TOKEN);
    let (conn_id, msgid, method, params) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(method, "authenticate");
    assert_eq!(field(&params, "token"), Some(&Value::from(TOKEN)));
    server.reply_success(conn_id, msgid, &Value::Map(Vec::new()));
    assert!(client.read_ok(2).is_map());
    // The connection is now usable:
    client.send_request(3, "action", Value::Map(Vec::new()));
    emulate_cpp_action(&server, &dispatch);
    assert!(client.read_ok(3).is_map());
  }

  #[test]
  fn test_authenticate_with_wrong_token() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new_unauthenticated(server.port);
    client.send_initialize();
    emulate_cpp_initialize(&server, &dispatch);
    assert!(client.read_ok(1).is_map());
    // The C++ side rejects the wrong token. The connection stays open,
    // but any other request is rejected:
    client.send_authenticate("wrong");
    assert!(!emulate_cpp_authenticate(&server, &dispatch, TOKEN));
    client.read_error(2, RpcErrorCode::AccessDenied);
    client.send_request(3, "action", Value::Map(Vec::new()));
    client.read_error(3, RpcErrorCode::Unauthenticated);
  }

  #[test]
  fn test_authenticate_with_wrong_token_after_auth() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new_unauthenticated(server.port);
    client.send_initialize();
    emulate_cpp_initialize(&server, &dispatch);
    assert!(client.read_ok(1).is_map());
    client.send_authenticate(TOKEN);
    assert!(emulate_cpp_authenticate(&server, &dispatch, TOKEN));
    assert!(client.read_ok(2).is_map());
    // Re-authenticate with a wrong token → the C++ side un-authenticates
    // the connection and replies with an error. The connection stays
    // open, but further requests are rejected:
    client.send_authenticate("wrong");
    assert!(!emulate_cpp_authenticate(&server, &dispatch, TOKEN));
    client.read_error(2, RpcErrorCode::AccessDenied);
    client.send_request(3, "action", Value::Map(Vec::new()));
    client.read_error(3, RpcErrorCode::Unauthenticated);
    // However, authenticating correctly again works:
    client.send_authenticate(TOKEN);
    assert!(emulate_cpp_authenticate(&server, &dispatch, TOKEN));
    assert!(client.read_ok(2).is_map());
  }

  #[test]
  fn test_first_request_not_initialize() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new_unauthenticated(server.port);
    // A request other than ping/initialize/authenticate on an
    // unauthenticated connection is rejected without being dispatched, and
    // the connection stays open:
    client.send_request(1, "action", Value::Map(Vec::new()));
    client.read_error(1, RpcErrorCode::Unauthenticated);
    assert!(dispatch.try_recv().is_err());
    // A ping is dispatched even without authentication:
    client.send_request(2, "ping", Value::Map(Vec::new()));
    emulate_cpp_ping(&server, &dispatch);
    assert!(client.read_ok(2).is_map());
    // Handshaking and authenticating afterwards works:
    client.send_initialize();
    emulate_cpp_initialize(&server, &dispatch);
    assert!(client.read_ok(1).is_map());
    client.send_authenticate(TOKEN);
    assert!(emulate_cpp_authenticate(&server, &dispatch, TOKEN));
    assert!(client.read_ok(2).is_map());
  }

  #[test]
  fn test_request_without_response() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    // A request with msgid 0 is dispatched, but never answered:
    client.send_request(0, "action", Value::Map(Vec::new()));
    let (conn_id, msgid, method, _) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!((msgid, method.as_str()), (0, "action"));
    assert!(!server.reply_success(conn_id, msgid, &Value::Map(Vec::new())));
    // Neither are errors (here: invalid params), so the next message is
    // the ping response:
    client.send_request(0, "action", Value::from(42));
    client.send_request(2, "ping", Value::Map(Vec::new()));
    emulate_cpp_ping(&server, &dispatch);
    client.read_ok(2);
  }

  #[test]
  fn test_ping() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    client.send_request(5, "ping", Value::Map(Vec::new()));
    emulate_cpp_ping(&server, &dispatch);
    assert!(client.read_ok(5).is_map());
  }

  #[test]
  fn test_dispatch_and_reply() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    let params = Value::Map(vec![
      (Value::from("obj"), Value::from("some-uuid")),
      (Value::from("x"), Value::from(1)),
    ]);
    client.send_request(42, "Project/get", params.clone());
    // The dispatch handler received the request...
    let (conn_id, msgid, method, received_params) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(msgid, 42);
    assert_eq!(method, "Project/get");
    assert_eq!(received_params, params);
    // ...and we reply asynchronously, just like the C++ integration does:
    let result = server.reply_success(
      conn_id,
      msgid,
      &Value::Map(vec![(Value::from("name"), Value::from("Test"))]),
    );
    assert!(result);
    assert_eq!(
      field(&client.read_ok(42), "name"),
      Some(&Value::from("Test"))
    );
  }

  #[test]
  fn test_dispatch_immediate_error() {
    // A handler which rejects every request with an error (e.g. params
    // conversion failures at the FFI boundary). Since `initialize` is
    // rejected as well, the connection can never be authenticated — which
    // is fine for this test.
    let dispatch: DispatchFn =
      Box::new(|_, _, _, _| Err(RpcError::new(RpcErrorCode::InvalidArgs)));
    let cancel: CancelFn = Box::new(|_, _| {});
    let server = spawn_server_with_handlers(dispatch, cancel);
    let mut client = TestClient::new_unauthenticated(server.port);
    // No error response is sent if no response is desired (msgid 0), so the
    // next message is the error response of the second request:
    client.send_request(0, "initialize", Value::Map(Vec::new()));
    client.send_initialize();
    client.read_error(1, RpcErrorCode::InvalidArgs);
  }

  #[test]
  fn test_exactly_one_reply() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    client.send_request(1, "action", Value::Map(Vec::new()));
    let (conn_id, msgid, _, _) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    // The first reply is sent, a second one for the same msgid is dropped:
    assert!(server.reply_success(conn_id, msgid, &Value::Map(Vec::new())));
    assert!(!server.reply_success(conn_id, msgid, &Value::Map(Vec::new())));
    assert!(client.read_ok(1).is_map());
    // No second response arrives, i.e. the next message is the ping
    // response:
    client.send_request(2, "ping", Value::Map(Vec::new()));
    emulate_cpp_ping(&server, &dispatch);
    client.read_response(2);
  }

  #[test]
  fn test_reply_for_unknown_msgid() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    // A reply for a msgid which was never dispatched:
    assert!(!server.reply_success(u32::MAX, 123, &Value::Map(Vec::new())));
    // A reply for a valid connection, but an unknown msgid:
    client.send_request(1, "action", Value::Map(Vec::new()));
    let (conn_id, msgid, _, _) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    assert!(!server.reply_success(
      conn_id,
      msgid + 100,
      &Value::Map(Vec::new())
    ));
    // The pending request is still pending, i.e. it can be replied:
    assert!(server.reply_success(conn_id, msgid, &Value::Map(Vec::new())));
    assert!(client.read_ok(1).is_map());
  }

  #[test]
  fn test_reply_after_connection_closed() {
    let (server, dispatch, cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    client.send_request(1, "action", Value::Map(Vec::new()));
    let (conn_id, msgid, _, _) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    // Close the connection and wait until the server processed it (the
    // cancel callback is invoked once the connection was removed).
    drop(client);
    let closed = cancel.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(closed, (conn_id, 0));
    // The reply is silently dropped instead of panicking:
    assert!(!server.reply_success(conn_id, msgid, &Value::Map(Vec::new())));
  }

  #[test]
  fn test_notify_only_while_pending() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    client.send_request(1, "action", Value::Map(Vec::new()));
    let (conn_id, msgid, _, _) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    // While the request is pending, request messages (type 2) arrive:
    let progress = Value::Map(vec![
      (Value::from("percent"), Value::from(50)),
      (Value::from("message"), Value::from("Working")),
    ]);
    assert!(server.notify(conn_id, msgid, &progress));
    let message = client.read().unwrap();
    let items = message.as_array().unwrap();
    assert_eq!(items[0], Value::from(2));
    assert_eq!(items[1], Value::from(1));
    assert_eq!(field(&items[2], "percent"), Some(&Value::from(50)));
    // After the response was sent, no further messages are accepted:
    assert!(server.reply_success(conn_id, msgid, &Value::Map(Vec::new())));
    assert!(!server.notify(conn_id, msgid, &progress));
    client.read_response(1);
  }

  #[test]
  fn test_cancel_is_forwarded() {
    let (server, dispatch, cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    client.send_request(1, "action", Value::Map(Vec::new()));
    let (conn_id, msgid, _, _) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    // Cancel the pending request → the cancel handler is invoked...
    client.send(&Value::Array(vec![Value::from(3), Value::from(1)]));
    let (cancelled_conn, cancelled_msgid) =
      cancel.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!((cancelled_conn, cancelled_msgid), (conn_id, msgid));
    // ...and we reply with a "cancelled" error, as the C++ side would:
    assert!(server.reply_error(
      conn_id,
      msgid,
      &RpcError::new(RpcErrorCode::Cancelled)
    ));
    client.read_error(1, RpcErrorCode::Cancelled);
  }

  #[test]
  fn test_cancel_for_unknown_msgid_is_ignored() {
    let (server, dispatch, cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    // Cancel a msgid which was never dispatched: ignored (no cancel
    // callback, no response) — the next message is the ping response.
    client.send(&Value::Array(vec![Value::from(3), Value::from(123)]));
    client.send_request(2, "ping", Value::Map(Vec::new()));
    emulate_cpp_ping(&server, &dispatch);
    client.read_response(2);
    assert!(cancel.try_recv().is_err());
  }

  #[test]
  fn test_close_connection() {
    let (server, dispatch, cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    // Closing an unknown connection is a no-op.
    server.close(u32::MAX);
    client.send_request(1, "action", Value::Map(Vec::new()));
    let (conn_id, _, _, _) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    // Closing the connection notifies the closed connection with msgid 0.
    server.close(conn_id);
    let closed = cancel.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(closed, (conn_id, 0));
    assert!(client.read().is_none());
  }

  #[test]
  fn test_pipelining_requests() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    // Send three requests without waiting for responses. Since dispatch
    // is asynchronous, all of them are dispatched before any reply:
    for msgid in 1..=3u32 {
      client.send_request(msgid, "action", Value::Map(Vec::new()));
    }
    let mut requests = Vec::new();
    for _ in 0..3 {
      requests.push(dispatch.recv_timeout(Duration::from_secs(10)).unwrap());
    }
    // Reply in reverse order — responses may arrive in any order:
    for (conn_id, msgid, _, _) in requests.iter().rev() {
      assert!(server.reply_success(*conn_id, *msgid, &Value::from(*msgid)));
    }
    for msgid in (1..=3u32).rev() {
      assert_eq!(client.read_ok(msgid), Value::from(msgid));
    }
  }

  #[test]
  fn test_duplicate_msgid_is_rejected() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    client.send_request(1, "action", Value::Map(Vec::new()));
    let (conn_id, msgid, _, _) =
      dispatch.recv_timeout(Duration::from_secs(10)).unwrap();
    // A second request with the same msgid while the first one is still
    // pending is a protocol violation and answered with an error, without
    // being dispatched:
    client.send_request(1, "action", Value::Map(Vec::new()));
    client.read_error(1, RpcErrorCode::InvalidRequest);
    // The first request is still pending and can be replied:
    assert!(server.reply_success(conn_id, msgid, &Value::Map(Vec::new())));
    assert!(client.read_ok(1).is_map());
  }

  #[test]
  fn test_invalid_messages() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    // An invalid request (method not a string) is answered with an error,
    // but only if a response is desired (msgid != 0):
    client.send(&Value::Array(vec![Value::from(0), Value::from(0)]));
    client.send(&Value::Array(vec![
      Value::from(0),
      Value::from(3),
      Value::from(42),
    ]));
    client.read_error(3, RpcErrorCode::InvalidRequest);
  }

  #[test]
  fn test_ignored_messages() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    // An unknown message type is ignored without response, the connection
    // stays open — the next message is the ping response.
    client.send(&Value::Array(vec![Value::from(99)]));
    client.send_request(4, "ping", Value::Map(Vec::new()));
    emulate_cpp_ping(&server, &dispatch);
    client.read_response(4);
  }

  #[test]
  fn test_broken_message() {
    let (server, _dispatch, cancel) = spawn_server();
    let mut client = TestClient::new_unauthenticated(server.port);
    // A truncated message (array of 3 elements, only 1 following) breaks
    // the framing, so the server drops the connection.
    client.writer.write_all(&[0x93, 0x01]).unwrap();
    client.writer.shutdown(std::net::Shutdown::Write).unwrap();
    assert!(client.read().is_none());
    let (_, msgid) = cancel.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(msgid, 0);
  }

  #[test]
  fn test_message_size_limited_until_authenticated() {
    let (server, dispatch, _cancel) = spawn_server();
    let params = Value::Map(vec![(
      Value::from("data"),
      Value::Binary(vec![0; 64 * 1024]),
    )]);
    // An unauthenticated connection is dropped (without dispatching the
    // request), since the message exceeds the limit of 64 KiB. Depending on the
    // timing, the client sees either EOF or a connection reset.
    let mut client = TestClient::new_unauthenticated(server.port);
    client.send_request(1, "ping", params.clone());
    let result = codec::decode_message(&mut client.reader, &|| usize::MAX);
    assert!(!matches!(result, Ok(Some(_))), "{result:?}");
    assert!(dispatch.try_recv().is_err());
    // An authenticated connection accepts the message.
    let mut client = TestClient::new(&server, &dispatch);
    client.send_request(3, "ping", params);
    emulate_cpp_ping(&server, &dispatch);
    client.read_ok(3);
  }

  #[test]
  fn test_stop_closes_connections() {
    let (server, dispatch, _cancel) = spawn_server();
    let mut client = TestClient::new(&server, &dispatch);
    server.stop();
    assert!(client.read().is_none());
    // Stopping again is a no-op (and must not hang):
    server.stop();
  }

  #[test]
  fn test_stop_waits_for_callbacks() {
    // A dispatch callback which blocks until released (which it must not
    // do) keeps the connection thread alive beyond the timeout. Stopping
    // nevertheless waits until the callback returned, and once stopping
    // started, no callbacks are invoked anymore (the callback context may
    // be destroyed after stopping), even though the connection thread is
    // still running.
    let released = Arc::new(AtomicBool::new(false));
    let (entered_tx, entered_rx) = mpsc::channel();
    let (cancel_tx, cancel_rx) = mpsc::channel();
    let server = spawn_server_with_handlers(
      Box::new({
        let released = released.clone();
        move |_, _, _, _| {
          let _ = entered_tx.send(());
          while !released.load(Ordering::SeqCst) {
            thread::sleep(Duration::from_millis(10));
          }
          Ok(())
        }
      }),
      Box::new(move |conn_id, msgid| {
        let _ = cancel_tx.send((conn_id, msgid));
      }),
    );
    let mut client = TestClient::new_unauthenticated(server.port);
    // Send two requests at once, so the second one is already received
    // when stopping, and gets processed after the first callback returned.
    let mut bytes = Vec::new();
    for msgid in 1..=2u32 {
      bytes.extend(codec::encode_message(&Value::Array(vec![
        Value::from(0),
        Value::from(msgid),
        Value::from("ping"),
        Value::Map(Vec::new()),
      ])));
    }
    client.writer.write_all(&bytes).unwrap();
    entered_rx.recv_timeout(Duration::from_secs(10)).unwrap();
    // Release the callback (also any further invocations) only once stopping
    // started (so the second request must not be dispatched anymore) and
    // timed out.
    let releaser = {
      let server = server.clone();
      let released = released.clone();
      thread::spawn(move || {
        wait_until("stopping started", || {
          !server.running.load(Ordering::SeqCst)
        });
        thread::sleep(STOP_TIMEOUT + Duration::from_secs(1));
        released.store(true, Ordering::SeqCst);
      })
    };
    server.stop();
    assert!(released.load(Ordering::SeqCst), "stop() did not wait");
    releaser.join().unwrap();
    // The connection thread finishes as well, but must neither invoke the
    // dispatch callback for the second request nor the cancel callback.
    wait_until("connection thread finished", || {
      server.active_connections.load(Ordering::SeqCst) == 0
    });
    assert!(entered_rx.try_recv().is_err());
    assert!(cancel_rx.try_recv().is_err());
  }

  #[test]
  fn test_reply_on_closed_socket() {
    // A dispatch callback which blocks until released, so the connection
    // stays registered (and the request pending) after closing it.
    let (entered_tx, entered_rx) = mpsc::channel();
    let (release_tx, release_rx) = mpsc::channel::<()>();
    let release_rx = Mutex::new(release_rx);
    let (cancel_tx, cancel_rx) = mpsc::channel();
    let server = spawn_server_with_handlers(
      Box::new(move |conn_id, msgid, _, _| {
        let _ = entered_tx.send((conn_id, msgid));
        let _ = lock(&release_rx).recv();
        Ok(())
      }),
      Box::new(move |conn_id, msgid| {
        let _ = cancel_tx.send((conn_id, msgid));
      }),
    );
    let mut client = TestClient::new_unauthenticated(server.port);
    client.send_request(1, "ping", Value::Map(Vec::new()));
    let (conn_id, msgid) =
      entered_rx.recv_timeout(Duration::from_secs(10)).unwrap();
    // The reply is still accepted, but writing it to the closed socket
    // fails, which makes the writer thread finish.
    server.close(conn_id);
    assert!(server.reply_success(conn_id, msgid, &Value::Map(Vec::new())));
    release_tx.send(()).unwrap();
    let closed = cancel_rx.recv_timeout(Duration::from_secs(10)).unwrap();
    assert_eq!(closed, (conn_id, 0));
    assert!(client.read().is_none());
  }

  #[test]
  fn test_two_servers_get_different_ports() {
    let (server1, _dispatch1, _cancel1) = spawn_server();
    let (server2, _dispatch2, _cancel2) = spawn_server();
    // The ports are assigned by the operating system.
    assert_ne!(server1.port, server2.port);
  }

  /// Connections beyond the limit are rejected: The server closes the
  /// socket immediately, without any protocol-level message (the
  /// connection was not even authenticated, so there is no reply to
  /// negotiate an error response with).
  #[test]
  fn test_connection_limit() {
    let (server, _dispatch, _cancel) = spawn_server();
    // Open connections up to the limit. Note that the accept loop polls, so
    // wait until all of them were actually accepted before going beyond
    // the limit.
    let mut connections = Vec::new();
    for _ in 0..MAX_CONNECTIONS {
      connections.push(TestClient::new_unauthenticated(server.port));
    }
    wait_until("connections accepted", || {
      server.active_connections.load(Ordering::SeqCst) == MAX_CONNECTIONS
    });
    // The next connection is closed by the server right away, i.e. the
    // client reads EOF without ever receiving a message.
    let mut rejected = TestClient::new_unauthenticated(server.port);
    assert!(rejected.read().is_none());
  }
}
