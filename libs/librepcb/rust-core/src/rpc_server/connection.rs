//! A single client connection of the [RpcServer].

use std::collections::HashMap;
use std::io::ErrorKind::{TimedOut, WouldBlock};
use std::io::{self, BufReader, Read, Write};
use std::net::{Shutdown, TcpStream};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{self, Sender};
use std::sync::{Arc, Mutex};
use std::thread;

use rmpv::Value;

use super::codec;
use super::protocol::{
  build_notification, build_response, parse_message, RpcRxMessage,
};
use super::{lock, RpcError, RpcErrorCode, RpcServer};

/// Maximum accepted size of a single message (32 MiB).
const MAX_MESSAGE_SIZE: usize = 32 * 1024 * 1024;

/// Maximum accepted size of a single message on connections which are not
/// authenticated yet (64 KiB). The handshake messages are tiny, and since
/// decoded messages need much more memory than their encoded size,
/// unauthenticated clients must not be able to send large ones.
const MAX_UNAUTHENTICATED_MESSAGE_SIZE: usize = 64 * 1024;

/// Interval in which a waiting reader thread checks whether the connection
/// was closed. Only needed on Windows, where shutting down the socket does
/// not wake it up.
#[cfg(windows)]
const READ_POLL_INTERVAL: std::time::Duration =
  std::time::Duration::from_millis(200);

/// A client connection, served by a reader thread (receiving and
/// dispatching messages) and a writer thread (sending queued messages).
pub(super) struct RpcConnection {
  /// The connection ID.
  id: u32,
  /// Channel to the writer thread.
  tx: Sender<Vec<u8>>,
  /// The socket, used to shut down the connection.
  stream: TcpStream,
  /// Requests which were dispatched but not replied yet, with the
  /// information whether it is an `authenticate` request (its reply sets
  /// [RpcConnection::authenticated]). Locked while queueing responses and
  /// notifications to keep them in order.
  pending: Mutex<HashMap<u32, bool>>,
  /// Whether the connection is authenticated.
  authenticated: AtomicBool,
  /// Whether the connection was closed by [RpcConnection::shutdown].
  closed: AtomicBool,
}

impl RpcConnection {
  /// Register a newly accepted connection in the server and spawn its
  /// threads. The connection unregisters itself once it is closed.
  ///
  /// Registering happens on the accept loop thread, which
  /// [RpcServer::stop] joins before closing the registered connections, so
  /// no connection can be registered after that.
  pub(super) fn open(
    server: &Arc<RpcServer>,
    id: u32,
    stream: TcpStream,
  ) -> io::Result<()> {
    // Accepted sockets may inherit the non-blocking mode of the listener.
    stream.set_nonblocking(false)?;
    #[cfg(windows)]
    stream.set_read_timeout(Some(READ_POLL_INTERVAL))?;
    let mut writer = stream.try_clone()?;
    let (tx, rx) = mpsc::channel::<Vec<u8>>();
    let conn = Arc::new(Self {
      id,
      tx,
      stream,
      pending: Mutex::default(),
      authenticated: AtomicBool::new(false),
      closed: AtomicBool::new(false),
    });
    let writer_thread = thread::Builder::new()
      .name(format!("rpc-{id}-tx"))
      .spawn(move || {
        while let Ok(bytes) = rx.recv() {
          if writer.write_all(&bytes).is_err() {
            break;
          }
        }
      })?;
    lock(&server.connections).insert(id, conn.clone());
    server.active_connections.fetch_add(1, Ordering::SeqCst);
    let thread_server = server.clone();
    let result =
      thread::Builder::new()
        .name(format!("rpc-{id}-rx"))
        .spawn(move || {
          let server = thread_server;
          conn.read_messages(&server);
          // Dropping the last reference closes the channel, which lets the
          // writer thread finish.
          lock(&server.connections).remove(&id);
          drop(conn);
          let _ = writer_thread.join();
          server.invoke_cancel(id, 0);
          server.active_connections.fetch_sub(1, Ordering::SeqCst);
        });
    if let Err(e) = result {
      lock(&server.connections).remove(&id);
      server.active_connections.fetch_sub(1, Ordering::SeqCst);
      return Err(e);
    }
    Ok(())
  }

  /// Send the response of a pending request.
  ///
  /// Returns `false` if the request is not pending (e.g. already replied)
  /// or the connection is closed.
  pub(super) fn respond(
    &self,
    msgid: u32,
    status: u32,
    payload: &Value,
  ) -> bool {
    let mut pending = lock(&self.pending);
    let Some(is_authenticate) = pending.remove(&msgid) else {
      return false;
    };
    if is_authenticate {
      self.authenticated.store(status == 0, Ordering::SeqCst);
    }
    self.send(&build_response(msgid, status, payload))
  }

  /// Send a notification for a pending request.
  ///
  /// Returns `false` if the request is not pending (e.g. already replied)
  /// or the connection is closed.
  pub(super) fn notify(&self, msgid: u32, payload: &Value) -> bool {
    let pending = lock(&self.pending);
    pending.contains_key(&msgid)
      && self.send(&build_notification(msgid, payload))
  }

  /// Shut down the socket, which makes both threads finish.
  pub(super) fn shutdown(&self) {
    self.closed.store(true, Ordering::SeqCst);
    let _ = self.stream.shutdown(Shutdown::Both);
  }

  /// Read and process messages until the connection is closed or the
  /// stream is broken.
  ///
  /// Received messages never close the connection, only decode errors do
  /// (invalid msgpack, a truncated or an oversized message): The framing is
  /// broken then, so the connection must be dropped instead of trying to
  /// recover. A message which is never completed (e.g. a client which
  /// stalls in the middle of a message) blocks until the connection is
  /// closed. Until the connection is authenticated, only small messages are
  /// accepted (see [MAX_UNAUTHENTICATED_MESSAGE_SIZE]).
  fn read_messages(&self, server: &RpcServer) {
    let mut reader = BufReader::new(self);
    // Note: The connection gets authenticated *before* the `authenticate`
    // response is sent, so messages sent by the client after receiving the
    // response get the larger limit (the limit is determined once the
    // message starts to arrive).
    let max_size = || {
      if self.authenticated.load(Ordering::SeqCst) {
        MAX_MESSAGE_SIZE
      } else {
        MAX_UNAUTHENTICATED_MESSAGE_SIZE
      }
    };
    loop {
      match codec::decode_message(&mut reader, &max_size) {
        Ok(Some(message)) => self.process_message(server, message),
        Ok(None) => break,
        Err(e) => {
          eprintln!("RPC: Dropping broken connection: {e}");
          break;
        }
      }
    }
  }

  /// Process a received message.
  fn process_message(&self, server: &RpcServer, message: Value) {
    match parse_message(message) {
      RpcRxMessage::Request {
        msgid,
        method,
        params,
      } => {
        if let Err(error) = self.dispatch(server, msgid, &method, &params) {
          if msgid != 0 {
            self.send_error(msgid, &error);
          }
        }
      }
      RpcRxMessage::Cancel { msgid } => {
        if lock(&self.pending).contains_key(&msgid) {
          server.invoke_cancel(self.id, msgid);
        }
      }
      RpcRxMessage::Invalid { msgid } => {
        if msgid != Some(0) {
          let error = RpcError::new(RpcErrorCode::InvalidRequest);
          self.send_error(msgid.unwrap_or(0), &error);
        }
      }
      RpcRxMessage::Ignored => {}
    }
  }

  /// Mark a request as pending (unless its msgid is 0, i.e. it must not be
  /// replied) and pass it to the dispatch callback.
  ///
  /// The request is marked pending *before* the callback is invoked, so a
  /// reply from within the callback works as well. The `ping`, `initialize`
  /// and `authenticate` requests are always dispatched, all others only if
  /// the connection is authenticated.
  fn dispatch(
    &self,
    server: &RpcServer,
    msgid: u32,
    method: &str,
    params: &Value,
  ) -> Result<(), RpcError> {
    let is_authenticate = method == "authenticate";
    if !self.authenticated.load(Ordering::SeqCst)
      && method != "ping"
      && method != "initialize"
      && !is_authenticate
    {
      return Err(RpcError::new(RpcErrorCode::Unauthenticated));
    }
    if msgid != 0 {
      let mut pending = lock(&self.pending);
      if pending.contains_key(&msgid) {
        return Err(
          RpcError::new(RpcErrorCode::InvalidRequest)
            .with_message("The msgid is already in use by a pending request"),
        );
      }
      pending.insert(msgid, is_authenticate);
    }
    let result = server.invoke_dispatch(self.id, msgid, method, params);
    if result.is_err() {
      lock(&self.pending).remove(&msgid);
    }
    result
  }

  /// Send an error response, without any pending state check.
  fn send_error(&self, msgid: u32, error: &RpcError) {
    let status = error.code() as u32;
    self.send(&build_response(msgid, status, &error.to_payload()));
  }

  /// Queue a message for the writer thread. Returns `false` if the
  /// connection is closed.
  fn send(&self, message: &Value) -> bool {
    self.tx.send(codec::encode_message(message)).is_ok()
  }
}

/// Reading from the socket returns EOF once the connection is closed.
impl Read for &RpcConnection {
  fn read(&mut self, buf: &mut [u8]) -> io::Result<usize> {
    loop {
      match (&self.stream).read(buf) {
        Err(e) if matches!(e.kind(), WouldBlock | TimedOut) => {
          if self.closed.load(Ordering::SeqCst) {
            return Ok(0);
          }
        }
        result => return result,
      }
    }
  }
}
