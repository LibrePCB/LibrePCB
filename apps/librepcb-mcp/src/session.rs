//! The connection to the LibrePCB application.
//!
//! A background thread connects (and reconnects) to the RPC server and
//! authenticates, so that the user's confirmation request appears in
//! LibrePCB as early as possible. Tool calls obtain the connected client
//! through [Session::client], which waits a limited time for the
//! connection and otherwise returns an error explaining the situation.

use std::fs;
use std::net::{Ipv4Addr, SocketAddr};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Condvar, Mutex, MutexGuard};
use std::thread;
use std::time::{Duration, Instant};

use crate::rpc::instance::{self, Instance};
use crate::rpc::{
  get, to_hex, Client, Error, KeyPair, Value as Mp, ERROR_ACCESS_DENIED,
};

use crate::util::{ToolError, R};
use crate::VERSION;

/// Name of the client as shown to the user in LibrePCB.
const CLIENT_NAME: &str = "LibrePCB MCP Server";

/// How long a tool call waits for the connection to be established.
const CONNECT_WAIT: Duration = Duration::from_secs(30);

/// The error message after the user denied the connection.
const DENIED_MESSAGE: &str = "The user denied the connection request in \
  LibrePCB. Only if the user wants you to access LibrePCB, call 'status' \
  with 'reconnect': true to show a new connection request in LibrePCB, and \
  ask the user to click 'Accept' there (in the 'RPC Clients' popup of the \
  status bar).";

/// The connection state.
#[derive(Clone)]
enum State {
  /// Not connected; the message describes the last failure.
  Disconnected(String),
  /// Connection attempt in progress.
  Connecting,
  /// Waiting for the user to confirm the connection in LibrePCB.
  WaitingForUser,
  /// The user denied the connection (no automatic retry).
  Denied,
  /// Connected and authenticated.
  Connected(Client),
}

/// Mutable session data.
struct Data {
  /// Current connection state.
  state: State,
  /// Number of completed connection attempts.
  attempts: u64,
  /// Set to trigger an immediate connection attempt.
  wake: bool,
  /// The application session UUID of the last connection.
  app_session: Option<String>,
  /// The application version of the last connection.
  app_version: Option<String>,
  /// A notice for the agent (e.g. application restarted), reported once.
  notice: Option<String>,
  /// Whether modified schematics/boards are shown in LibrePCB.
  follow: bool,
  /// The handle of the schematic/board shown last by the follow mode.
  shown: Option<Mp>,
}

/// The session (shared between the connector thread and tool calls).
pub struct Session {
  /// The data.
  data: Mutex<Data>,
  /// Signalled on every state change and wake request.
  cond: Condvar,
  /// The client key.
  key: KeyPair,
}

impl Session {
  /// Create the session and start connecting in the background.
  pub fn start(key: KeyPair) -> Arc<Session> {
    let session = Arc::new(Session {
      data: Mutex::new(Data {
        state: State::Disconnected("Not connected yet.".into()),
        attempts: 0,
        wake: true,
        app_session: None,
        app_version: None,
        notice: None,
        follow: true,
        shown: None,
      }),
      cond: Condvar::new(),
      key,
    });
    let s = session.clone();
    thread::Builder::new()
      .name("connector".into())
      .spawn(move || s.connector_loop())
      .ok();
    session
  }

  /// Lock the data.
  fn lock(&self) -> MutexGuard<'_, Data> {
    self.data.lock().unwrap_or_else(|e| e.into_inner())
  }

  /// Set the state and notify waiters.
  fn set_state(&self, state: State) {
    let mut data = self.lock();
    data.state = state;
    self.cond.notify_all();
  }

  /// Take the pending notice (if any).
  pub fn take_notice(&self) -> Option<String> {
    self.lock().notice.take()
  }

  /// Whether the follow mode is enabled.
  pub fn follow(&self) -> bool {
    self.lock().follow
  }

  /// Enable or disable the follow mode.
  pub fn set_follow(&self, follow: bool) {
    let mut data = self.lock();
    data.follow = follow;
    data.shown = None; // Show the next modified document again.
  }

  /// Remember the document shown in LibrePCB. Returns whether it is a
  /// different one than before.
  pub fn set_shown(&self, obj: &Mp) -> bool {
    let mut data = self.lock();
    if data.shown.as_ref() == Some(obj) {
      return false;
    }
    data.shown = Some(obj.clone());
    true
  }

  /// A short status description.
  pub fn status(&self) -> (String, Option<String>) {
    let data = self.lock();
    let state = match &data.state {
      State::Connected(_) => "connected",
      State::Connecting => "connecting",
      State::WaitingForUser => "waiting_for_user_confirmation",
      State::Denied => "denied_by_user",
      State::Disconnected(_) => "disconnected",
    };
    (state.to_string(), data.app_version.clone())
  }

  /// Get the connected client, waiting up to 30 seconds for the
  /// connection to be established.
  pub fn client(&self) -> R<Client> {
    let deadline = Instant::now() + CONNECT_WAIT;
    let mut data = self.lock();
    if let State::Connected(c) = &data.state {
      if c.is_alive() {
        return Ok(c.clone());
      }
    }
    if let State::Denied = data.state {
      return Err(ToolError(DENIED_MESSAGE.into()));
    }
    let start_attempts = data.attempts;
    if let State::Disconnected(_) = data.state {
      data.wake = true;
      self.cond.notify_all();
    }
    loop {
      match &data.state {
        State::Connected(c) if c.is_alive() => return Ok(c.clone()),
        State::Denied => return Err(ToolError(DENIED_MESSAGE.into())),
        State::Disconnected(msg) if data.attempts > start_attempts => {
          return Err(ToolError(format!(
            "Cannot connect to LibrePCB ({msg}). Ask the user to start the \
             LibrePCB application and to enable the RPC server in its \
             workspace settings ('Enable RPC Server'), then retry."
          )));
        }
        _ => {}
      }
      let now = Instant::now();
      if now >= deadline {
        return Err(ToolError(match data.state {
          State::WaitingForUser => {
            "Waiting for the user to accept the connection request in \
             LibrePCB. Ask the user to choose the permissions and click \
             'Accept' in the 'RPC Clients' popup shown in the LibrePCB \
             window (it appears only on the first connection), then retry. \
             The request stays open."
              .into()
          }
          _ => "Timeout while connecting to LibrePCB. Is the application \
                busy or blocked by a dialog? Retry later."
            .into(),
        }));
      }
      data = self
        .cond
        .wait_timeout(data, deadline - now)
        .unwrap_or_else(|e| e.into_inner())
        .0;
    }
  }

  /// Ask the user again for the connection after they denied it (no-op
  /// otherwise).
  pub fn reconnect(&self) {
    let mut data = self.lock();
    if let State::Denied = data.state {
      data.state = State::Disconnected(String::new());
      data.wake = true;
      self.cond.notify_all();
    }
  }

  /// The background connector loop.
  fn connector_loop(self: Arc<Self>) {
    loop {
      // Wait until a connection attempt is needed.
      {
        let mut data = self.lock();
        loop {
          match &data.state {
            State::Connected(c) if c.is_alive() => {}
            State::Connected(_) => {
              data.state =
                State::Disconnected("connection to LibrePCB lost".into());
              data.notice = Some(
                "The connection to LibrePCB was lost in the meantime (the \
                 application was closed or the RPC server was disabled)."
                  .into(),
              );
              self.cond.notify_all();
              continue;
            }
            State::Disconnected(_) if data.wake => break,
            _ => {}
          }
          data = self
            .cond
            .wait_timeout(data, Duration::from_millis(500))
            .unwrap_or_else(|e| e.into_inner())
            .0;
        }
        data.wake = false;
        data.state = State::Connecting;
        self.cond.notify_all();
      }
      let outcome = self.connect();
      let mut data = self.lock();
      data.attempts += 1;
      match outcome {
        Ok((client, session, version)) => {
          let mut notices = Vec::new();
          if data.app_session.is_some()
            && data.app_session != Some(session.clone())
          {
            notices.push(
              "LibrePCB was restarted since the last tool call. Projects \
               and editors may have been closed; re-check with 'status'."
                .to_string(),
            );
          }
          eprintln!("Connected to LibrePCB {version}.");
          // The unstable RPC API used by this server may differ between
          // versions, so warn once per connected version.
          if version != VERSION && data.app_version.as_ref() != Some(&version) {
            eprintln!("Warning: This server belongs to LibrePCB {VERSION}.");
            notices.push(format!(
              "The running LibrePCB {version} differs from the version of \
               this MCP server ({VERSION}), so some tools may fail. If they \
               do, ask the user to use the MCP server of the same LibrePCB \
               installation."
            ));
          }
          if !notices.is_empty() {
            data.notice = Some(notices.join(" "));
          }
          data.app_session = Some(session);
          data.app_version = Some(version);
          data.state = State::Connected(client);
        }
        Err(Error::Rpc(e)) if e.code == ERROR_ACCESS_DENIED => {
          eprintln!("Connection denied by LibrePCB: {}", e.message);
          data.state = State::Denied;
        }
        Err(Error::ConnectionLost(msg)) => {
          data.state = State::Disconnected(msg);
        }
        Err(e) => {
          data.state = State::Disconnected(e.to_string());
        }
      }
      self.cond.notify_all();
      let retry = matches!(data.state, State::Disconnected(_));
      drop(data);
      if retry {
        // Retry periodically while LibrePCB is not reachable.
        thread::sleep(Duration::from_secs(3));
        self.lock().wake = true;
      }
    }
  }

  /// One connection attempt: discover the instance, connect, initialize,
  /// authenticate (incl. verifying the identity of the server).
  fn connect(&self) -> Result<(Client, String, String), Error> {
    let instance = instance::select(None).map_err(Error::ConnectionLost)?;
    let addr = SocketAddr::from((Ipv4Addr::LOCALHOST, instance.port));
    let client = Client::connect(addr, Duration::from_secs(2))
      .map_err(|e| Error::ConnectionLost(e.to_string()))?;
    match self.authenticate(&client, &instance) {
      Ok(result) => {
        let field = |k: &str| {
          get(&result, k)
            .and_then(|v| v.as_str())
            .unwrap_or("")
            .to_string()
        };
        Ok((client, field("session"), field("version")))
      }
      Err(e) => {
        client.close();
        Err(e)
      }
    }
  }

  /// Run the handshake on a new connection and return the result of the
  /// `authenticate` request.
  fn authenticate(
    &self,
    client: &Client,
    instance: &Instance,
  ) -> Result<Mp, Error> {
    let nonce = client.initialize()?;
    let mut seed = [0u8; 32];
    getrandom::fill(&mut seed)
      .map_err(|e| Error::Protocol(format!("no random source: {e}")))?;
    let client_nonce = to_hex(&seed);
    let mut call = client.authenticate(
      CLIENT_NAME,
      &self.key,
      instance,
      &nonce,
      &client_nonce,
    )?;

    // The server proves its identity as soon as it has verified our proof
    // (in a notification if the user has to confirm the connection), so
    // nothing received before must be trusted.
    let verify = |v: &Mp| {
      get(v, "proof")
        .and_then(Mp::as_str)
        .is_some_and(|p| instance.verify_server_proof(&client_nonce, p))
    };
    let mut verified = false;
    let outcome = loop {
      let outcome = call.wait_timeout(Duration::from_millis(500), &mut |n| {
        verified |= get(n, "result").is_some_and(verify);
        if verified && get(n, "interactive").and_then(Mp::as_bool) == Some(true)
        {
          // LibrePCB asks the user for confirmation.
          self.set_state(State::WaitingForUser);
        }
      });
      if let Some(r) = outcome {
        break r;
      }
    };
    let result = match outcome {
      Ok(result) => result,
      // An error from an unverified server (or a rejected proof, e.g. if
      // the instance file was replaced meanwhile) is not trustworthy, so
      // it must not be reported as a denial of the user.
      Err(Error::Rpc(e)) if !verified => {
        return Err(Error::Protocol(format!(
          "the server could not prove its identity ({})",
          e.message
        )));
      }
      Err(e) => return Err(e),
    };
    if !verify(&result) {
      return Err(Error::Protocol(
        "the server could not prove its identity".into(),
      ));
    }
    if get(&result, "session").and_then(Mp::as_str) != Some(&instance.session) {
      return Err(Error::Protocol("unexpected session of the server".into()));
    }
    Ok(result)
  }
}

/// Load the client key from `dir`, or create a new one.
pub fn load_or_create_key(dir: &Path) -> Result<KeyPair, String> {
  let path: PathBuf = dir.join("rpc-client-key");
  if let Ok(text) = fs::read_to_string(&path) {
    if let Some(seed) = parse_seed(text.trim()) {
      return Ok(KeyPair::from_seed(seed));
    }
    eprintln!("Invalid key file {}, creating a new one.", path.display());
  }
  let mut seed = [0u8; 32];
  getrandom::fill(&mut seed).map_err(|e| format!("No random source: {e}"))?;
  fs::create_dir_all(dir)
    .map_err(|e| format!("Failed to create {}: {e}", dir.display()))?;
  write_private(&path, &crate::rpc::to_hex(&seed))
    .map_err(|e| format!("Failed to write {}: {e}", path.display()))?;
  Ok(KeyPair::from_seed(seed))
}

/// Parse a hex encoded 32-byte seed.
fn parse_seed(hex: &str) -> Option<[u8; 32]> {
  if hex.len() != 64 {
    return None;
  }
  let mut seed = [0u8; 32];
  for (i, b) in seed.iter_mut().enumerate() {
    *b = u8::from_str_radix(hex.get(i * 2..i * 2 + 2)?, 16).ok()?;
  }
  Some(seed)
}

/// Write a file readable only by the current user.
fn write_private(path: &Path, content: &str) -> std::io::Result<()> {
  use std::io::Write;
  let mut options = fs::OpenOptions::new();
  options.write(true).create(true).truncate(true);
  #[cfg(unix)]
  {
    use std::os::unix::fs::OpenOptionsExt;
    options.mode(0o600);
  }
  options.open(path)?.write_all(content.as_bytes())
}
