//! Discovery of running LibrePCB instances through their instance files.
//!
//! Every running LibrePCB application announces itself with an instance
//! file `<session>.json` (plus a lock file `<session>.json.lock` which is
//! locked as long as the process is alive) in a per-user directory, see
//! `dev/doxygen/pages/instance_file.md`.
//! The instance file provides the RPC port and the instance secret used to
//! verify the identity of the server (and to prove our own identity).

use std::fs::{self, File, OpenOptions, TryLockError};
use std::path::{Path, PathBuf};
use std::time::SystemTime;

use hmac::{Hmac, KeyInit, Mac};
use sha2::Sha256;

use super::to_hex;

/// The Flatpak application ID of LibrePCB.
const FLATPAK_ID: &str = "org.librepcb.LibrePCB";

/// The Snap name of LibrePCB.
const SNAP_NAME: &str = "librepcb";

/// A running LibrePCB instance with enabled RPC server.
#[derive(Clone, Debug)]
pub struct Instance {
  /// The session UUID of the application process.
  pub session: String,
  /// The TCP port of the RPC server (on 127.0.0.1).
  pub port: u16,
  /// The instance secret.
  pub secret: Vec<u8>,
  /// When the instance was started (modification time of the lock file).
  pub started: SystemTime,
}

impl Instance {
  /// Compute the proof of the client over the server's nonce.
  pub fn client_proof(&self, server_nonce: &str) -> String {
    self.proof("librepcb-client:", server_nonce)
  }

  /// Check the proof of the server over the client's nonce.
  pub fn verify_server_proof(&self, client_nonce: &str, proof: &str) -> bool {
    let mac = self.mac("librepcb-server:", client_nonce);
    from_hex(proof).is_some_and(|bytes| mac.verify_slice(&bytes).is_ok())
  }

  /// Compute a proof as lowercase hex string.
  fn proof(&self, prefix: &str, nonce: &str) -> String {
    to_hex(&self.mac(prefix, nonce).finalize().into_bytes())
  }

  /// Create the HMAC-SHA256 over `prefix` + `nonce`.
  fn mac(&self, prefix: &str, nonce: &str) -> Hmac<Sha256> {
    let mut mac = Hmac::<Sha256>::new_from_slice(&self.secret)
      .expect("HMAC accepts keys of any size");
    mac.update(prefix.as_bytes());
    mac.update(nonce.as_bytes());
    mac
  }
}

/// Get the directories which may contain instance files, in the order of
/// preference.
pub fn candidate_dirs() -> Vec<PathBuf> {
  let mut dirs = Vec::new();
  if let Some(dir) =
    std::env::var_os("LIBREPCB_INSTANCES_DIR").filter(|s| !s.is_empty())
  {
    dirs.push(PathBuf::from(dir));
  } else if cfg!(any(windows, target_os = "macos")) {
    dirs.push(std::env::temp_dir().join("LibrePCB").join("instances"));
  } else {
    for runtime in runtime_dirs() {
      dirs.push(runtime.join("LibrePCB").join("instances"));
      dirs.push(
        runtime
          .join("app")
          .join(FLATPAK_ID)
          .join("LibrePCB")
          .join("instances"),
      );
      dirs.push(
        runtime
          .join(format!("snap.{SNAP_NAME}"))
          .join("LibrePCB")
          .join("instances"),
      );
    }
  }
  dirs
}

/// Get the possible runtime directories of LibrePCB on Unix-like systems.
fn runtime_dirs() -> Vec<PathBuf> {
  if let Some(dir) =
    std::env::var_os("XDG_RUNTIME_DIR").filter(|s| !s.is_empty())
  {
    return vec![PathBuf::from(dir)];
  }
  // XDG_RUNTIME_DIR may be missing in our environment (e.g. in containers)
  // while LibrePCB has it, so try the default of systemd and the fallback
  // of Qt too. Since these are guessed, only directories which can't be
  // created or modified by other users are accepted (like Qt does).
  #[cfg(unix)]
  if let Ok(meta) = fs::metadata("/proc/self") {
    use std::os::unix::fs::MetadataExt;
    let uid = meta.uid();
    let user = std::env::var("USER").unwrap_or_default();
    return [
      PathBuf::from(format!("/run/user/{uid}")),
      std::env::temp_dir().join(format!("runtime-{user}")),
    ]
    .into_iter()
    .filter(|dir| {
      fs::metadata(dir)
        .is_ok_and(|m| (m.uid() == uid) && (m.mode() & 0o022 == 0))
    })
    .collect();
  }
  Vec::new()
}

/// Find all alive instances with enabled RPC server, the most recently
/// started first.
pub fn discover() -> Vec<Instance> {
  let mut instances: Vec<Instance> = candidate_dirs()
    .iter()
    .filter_map(|dir| fs::read_dir(dir).ok())
    .flat_map(|entries| entries.flatten())
    .filter_map(|entry| load(&entry.path()))
    .collect();
  instances.sort_by_key(|i| std::cmp::Reverse(i.started));
  instances
}

/// Select the instance to connect to: The one with the given session UUID
/// if specified, otherwise the most recently started one.
pub fn select(session: Option<&str>) -> Result<Instance, String> {
  let instances = discover();
  match session {
    Some(session) => instances
      .into_iter()
      .find(|i| i.session.eq_ignore_ascii_case(session))
      .ok_or_else(|| {
        format!("no LibrePCB instance with session {session} found")
      }),
    None => instances.into_iter().next().ok_or_else(|| {
      let dirs: Vec<String> = candidate_dirs()
        .iter()
        .map(|d| d.display().to_string())
        .collect();
      format!(
        "no running LibrePCB instance with enabled RPC server found in {}; \
         if LibrePCB is running, set the environment variable \
         LIBREPCB_INSTANCES_DIR of the MCP server to its instances directory",
        dirs.join(", ")
      )
    }),
  }
}

/// Load an instance file, if it belongs to an alive instance with enabled
/// RPC server.
fn load(path: &Path) -> Option<Instance> {
  if path.extension()? != "json" {
    return None;
  }
  let mut lock_path = path.as_os_str().to_owned();
  lock_path.push(".lock");
  let lock = OpenOptions::new().write(true).open(&lock_path).ok()?;
  if !is_locked(&lock) {
    return None; // Stale file of a crashed process.
  }
  let started = lock.metadata().and_then(|m| m.modified()).ok()?;
  let json: serde_json::Value =
    serde_json::from_slice(&fs::read(path).ok()?).ok()?;
  let str_field = |key: &str| json.get(key)?.as_str().map(str::to_string);
  Some(Instance {
    session: str_field("session")?,
    port: u16::try_from(json.get("rpc_port")?.as_u64()?).ok()?,
    secret: from_hex(&str_field("secret")?)?,
    started,
  })
}

/// Check whether a lock file is locked by another process (i.e. the
/// instance is alive). If locking is not supported by the platform, the
/// instance is considered as alive.
fn is_locked(file: &File) -> bool {
  match file.try_lock() {
    Ok(()) => false, // The lock is released when the file is closed.
    Err(TryLockError::WouldBlock) => true,
    Err(TryLockError::Error(_)) => true,
  }
}

/// Decode a hex string.
fn from_hex(hex: &str) -> Option<Vec<u8>> {
  if !hex.len().is_multiple_of(2) {
    return None;
  }
  (0..hex.len())
    .step_by(2)
    .map(|i| u8::from_str_radix(hex.get(i..i + 2)?, 16).ok())
    .collect()
}

#[cfg(test)]
mod tests {
  use super::*;

  fn instance(secret: &[u8]) -> Instance {
    Instance {
      session: "s".into(),
      port: 1,
      secret: secret.to_vec(),
      started: SystemTime::now(),
    }
  }

  #[test]
  fn test_proofs() {
    // Reference values computed with Python:
    // hmac.new(bytes(32), b"librepcb-client:abc", "sha256").hexdigest()
    let i = instance(&[0u8; 32]);
    let proof = i.client_proof("abc");
    assert_eq!(
      proof,
      "0d2856bc7a42a928b0f844ad668d94bc0f9f4d62e1e3a3e85ec8c0995aa5fbc6"
    );
    let server = i.proof("librepcb-server:", "xyz");
    assert!(i.verify_server_proof("xyz", &server));
    assert!(!i.verify_server_proof("xyz", &proof));
    assert!(!i.verify_server_proof("xy", &server));
    assert!(!instance(&[1u8; 32]).verify_server_proof("xyz", &server));
    assert!(!i.verify_server_proof("xyz", "nothex"));
  }

  #[test]
  fn test_from_hex() {
    assert_eq!(from_hex("00ff10"), Some(vec![0, 255, 16]));
    assert_eq!(from_hex("0"), None);
    assert_eq!(from_hex("zz"), None);
  }

  #[test]
  fn test_load() {
    let dir = std::env::temp_dir()
      .join(format!("librepcb-mcp-instance-test-{}", std::process::id()));
    fs::create_dir_all(&dir).unwrap();
    let json = dir.join("abc.json");
    let lock_path = dir.join("abc.json.lock");
    fs::write(
      &json,
      r#"{"session": "abc", "rpc_port": 1234,
          "secret": "0102", "version": "2.0.0", "workspace": "/ws"}"#,
    )
    .unwrap();

    // No lock file / unlocked lock file → stale.
    assert!(load(&json).is_none());
    let lock = File::create(&lock_path).unwrap();
    assert!(load(&json).is_none());

    // Locked → alive.
    lock.lock().unwrap();
    let i = load(&json).unwrap();
    assert_eq!(i.session, "abc");
    assert_eq!(i.port, 1234);
    assert_eq!(i.secret, vec![1, 2]);

    // RPC server disabled → not usable.
    fs::write(&json, r#"{"session": "abc", "rpc_port": null}"#).unwrap();
    assert!(load(&json).is_none());
    drop(lock);
    let _ = fs::remove_dir_all(&dir);
  }
}
