//! Instance files for the discovery of running application processes.

use std::fs::{self, File, OpenOptions, TryLockError};
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::time::Duration;

/// File extension of the lock file.
const LOCK_EXT: &str = "lock";

/// File extension of the temporary file used for atomic writes.
const TMP_EXT: &str = "tmp";

/// Minimum age of a lock file without content file to be considered as
/// stale. Lock files are created right before they are locked, so a very
/// young lock file without content might belong to a process which is just
/// starting up and must not be removed.
const ORPHANED_LOCK_FILE_MIN_AGE: Duration = Duration::from_secs(60);

/// A file announcing a running process.
///
/// An instance file announces a running process to other processes of the
/// same user (e.g. RPC clients), see the RPC server documentation for
/// details. This module only implements the file mechanics, it does not
/// care about the file content (which is provided by the caller):
///
/// * Every instance is represented by two files in a common directory:
///   `<name>` (the content, e.g. `foo.json`) and `<name>.lock` (an empty
///   lock file, e.g. `foo.json.lock`).
/// * The lock file is created and locked first, and it stays locked for
///   the whole lifetime of the [InstanceFile] object. The operating system
///   releases the lock when the process terminates (even if it crashed),
///   so other processes can detect stale instance files by trying to lock
///   the lock file: If that succeeds, the instance is no longer alive.
/// * The content file is written atomically (temporary file + rename), so
///   readers never see partially written content. It can be updated at any
///   time (see [InstanceFile::update]). The content file itself is never
///   locked since it is replaced on every update, and since locks are
///   mandatory on Windows (i.e. readers could not read it).
/// * The directory is created with permissions 0700 and the files with
///   permissions 0600 (on Unix), as the content may contain secrets.
/// * When the [InstanceFile] object is dropped, both files are removed
///   (the content file first, so readers never see a content file without
///   an alive lock).
/// * When creating a new instance file, stale instance files of other
///   (crashed) processes in the same directory are removed.
#[derive(Debug)]
pub struct InstanceFile {
  /// Path to the content file.
  content_path: PathBuf,
  /// Path to the lock file.
  lock_path: PathBuf,
  /// Path to the temporary file used for atomic writes.
  tmp_path: PathBuf,
  /// The open (and, if supported by the platform, locked) lock file. It
  /// must be kept open as long as the instance is alive since the lock is
  /// released when the file is closed.
  _lock: File,
}

impl InstanceFile {
  /// Create a new instance file.
  ///
  /// * `dir`: The directory to create the files in (created if needed).
  /// * `name`: The file name of the content file. It must be unique per
  ///   process, e.g. a random UUID.
  /// * `content`: The initial file content.
  ///
  /// Stale instance files of other processes are removed from the
  /// directory. If the platform does not support file locking, the
  /// instance file is created anyway, just without lock (and stale files
  /// cannot be detected).
  pub fn new(dir: &Path, name: &str, content: &[u8]) -> io::Result<Self> {
    if name.is_empty()
      || name.starts_with('.')
      || name.contains(['/', '\\', ':'])
    {
      return Err(io::Error::new(
        io::ErrorKind::InvalidInput,
        format!("invalid instance file name: '{name}'"),
      ));
    }
    create_private_dir(dir)?;
    remove_stale_files(dir);

    // Create and lock the lock file *before* writing the content file, so
    // there is never a content file without an alive lock.
    let lock_path = dir.join(format!("{name}.{LOCK_EXT}"));
    let lock = private_options().create_new(true).open(&lock_path)?;
    match lock.try_lock() {
      Ok(()) => {}
      Err(TryLockError::Error(e)) if e.kind() == io::ErrorKind::Unsupported => {
      }
      Err(e) => {
        drop(lock);
        let _ = fs::remove_file(&lock_path);
        return Err(io::Error::other(format!(
          "failed to lock '{}': {e}",
          lock_path.display()
        )));
      }
    }

    let obj = Self {
      content_path: dir.join(name),
      lock_path,
      tmp_path: dir.join(format!("{name}.{TMP_EXT}")),
      _lock: lock,
    };
    // Note: On error, the object is dropped and thus the lock file removed.
    obj.update(content)?;
    Ok(obj)
  }

  /// Get the path to the content file.
  pub fn path(&self) -> &Path {
    &self.content_path
  }

  /// Replace the content of the file atomically.
  pub fn update(&self, content: &[u8]) -> io::Result<()> {
    {
      let mut file = private_options()
        .create(true)
        .truncate(true)
        .open(&self.tmp_path)?;
      file.write_all(content)?;
      file.sync_all()?;
    }
    // On Windows, replacing the file fails while another process has it
    // open without FILE_SHARE_DELETE (e.g. a client which is just reading
    // it), so try a few times before giving up.
    let mut attempts = 0;
    loop {
      match fs::rename(&self.tmp_path, &self.content_path) {
        Ok(()) => return Ok(()),
        Err(_) if cfg!(windows) && (attempts < 10) => {
          attempts += 1;
          std::thread::sleep(Duration::from_millis(20));
        }
        Err(e) => {
          let _ = fs::remove_file(&self.tmp_path);
          return Err(e);
        }
      }
    }
  }
}

impl Drop for InstanceFile {
  fn drop(&mut self) {
    // Remove the content file first, then the lock file (the lock itself is
    // released when the file handle is closed after this function).
    let _ = fs::remove_file(&self.tmp_path);
    let _ = fs::remove_file(&self.content_path);
    let _ = fs::remove_file(&self.lock_path);
  }
}

/// Open options for creating private files (permissions 0600 on Unix).
fn private_options() -> OpenOptions {
  let mut options = OpenOptions::new();
  options.write(true);
  #[cfg(unix)]
  std::os::unix::fs::OpenOptionsExt::mode(&mut options, 0o600);
  options
}

/// Create a directory (and its parents) which is accessible only by the
/// current user (permissions 0700 on Unix).
fn create_private_dir(dir: &Path) -> io::Result<()> {
  let mut builder = fs::DirBuilder::new();
  builder.recursive(true);
  #[cfg(unix)]
  std::os::unix::fs::DirBuilderExt::mode(&mut builder, 0o700);
  builder.create(dir)?;

  // Do not follow symlinks, and make sure the directory is private even if
  // it existed already (fails if it is owned by another user).
  if !fs::symlink_metadata(dir)?.is_dir() {
    return Err(io::Error::other(format!(
      "'{}' is not a directory",
      dir.display()
    )));
  }
  #[cfg(unix)]
  {
    use std::os::unix::fs::PermissionsExt;
    fs::set_permissions(dir, fs::Permissions::from_mode(0o700))?;
  }
  Ok(())
}

/// Remove stale instance files (whose lock is not held anymore) from a
/// directory. Errors are ignored since this is just housekeeping.
fn remove_stale_files(dir: &Path) {
  for entry in fs::read_dir(dir).into_iter().flatten().flatten() {
    let lock_path = entry.path();
    if lock_path.extension().and_then(|e| e.to_str()) != Some(LOCK_EXT) {
      continue;
    }
    let content_path = lock_path.with_extension("");
    if !content_path.exists() {
      // The lock file might belong to a process which is just starting up,
      // so only remove it if it is old enough.
      let age = entry
        .metadata()
        .and_then(|m| m.modified())
        .ok()
        .and_then(|t| t.elapsed().ok());
      if age.is_none_or(|age| age < ORPHANED_LOCK_FILE_MIN_AGE) {
        continue;
      }
    }
    let Ok(lock) = OpenOptions::new().write(true).open(&lock_path) else {
      continue;
    };
    if lock.try_lock().is_ok() {
      // The process owning this instance is no longer alive.
      let _ = fs::remove_file(&content_path);
      let _ = fs::remove_file(lock_path.with_extension(TMP_EXT));
      drop(lock);
      let _ = fs::remove_file(&lock_path);
    }
  }
}

#[cfg(test)]
mod tests {
  use super::*;

  /// A temporary directory which is removed when dropped.
  struct TempDir(PathBuf);

  impl TempDir {
    fn new(name: &str) -> Self {
      let path = std::env::temp_dir().join(format!(
        "librepcb-instance-file-test-{}-{name}",
        std::process::id()
      ));
      let _ = fs::remove_dir_all(&path);
      Self(path)
    }
  }

  impl Drop for TempDir {
    fn drop(&mut self) {
      let _ = fs::remove_dir_all(&self.0);
    }
  }

  /// Check whether a lock file is currently locked (by another handle).
  fn is_locked(path: &Path) -> bool {
    let file = OpenOptions::new().write(true).open(path).unwrap();
    matches!(file.try_lock(), Err(TryLockError::WouldBlock))
  }

  #[test]
  fn test_create_update_drop() {
    let tmp = TempDir::new("create");
    let dir = tmp.0.join("sub").join("instances");
    let content_path = dir.join("foo.json");
    let lock_path = dir.join("foo.json.lock");
    {
      let file = InstanceFile::new(&dir, "foo.json", b"hello").unwrap();
      assert_eq!(file.path(), content_path);
      assert_eq!(fs::read(&content_path).unwrap(), b"hello");
      assert!(is_locked(&lock_path));

      file.update(b"world").unwrap();
      assert_eq!(fs::read(&content_path).unwrap(), b"world");
      assert!(!dir.join("foo.json.tmp").exists());
      assert!(is_locked(&lock_path));
    }
    assert!(!content_path.exists());
    assert!(!lock_path.exists());
    assert!(dir.exists());
  }

  #[cfg(unix)]
  #[test]
  fn test_permissions() {
    use std::os::unix::fs::PermissionsExt;
    let tmp = TempDir::new("permissions");
    let dir = tmp.0.join("instances");
    fs::create_dir_all(&dir).unwrap();
    fs::set_permissions(&dir, fs::Permissions::from_mode(0o755)).unwrap();
    let _file = InstanceFile::new(&dir, "foo.json", b"{}").unwrap();
    let mode = |p: &Path| fs::metadata(p).unwrap().permissions().mode() & 0o777;
    assert_eq!(mode(&dir), 0o700);
    assert_eq!(mode(&dir.join("foo.json")), 0o600);
    assert_eq!(mode(&dir.join("foo.json.lock")), 0o600);
  }

  #[test]
  fn test_invalid_name() {
    let tmp = TempDir::new("invalid");
    for name in ["", ".foo", "a/b", "a\\b", "c:"] {
      assert!(InstanceFile::new(&tmp.0, name, b"").is_err(), "{name}");
    }
  }

  #[test]
  fn test_duplicate_name() {
    let tmp = TempDir::new("duplicate");
    let _file = InstanceFile::new(&tmp.0, "foo.json", b"1").unwrap();
    assert!(InstanceFile::new(&tmp.0, "foo.json", b"2").is_err());
    assert_eq!(fs::read(tmp.0.join("foo.json")).unwrap(), b"1");
  }

  #[test]
  fn test_create_dir_failure() {
    let tmp = TempDir::new("create-dir-failure");
    // The directory cannot be created since its parent is a file.
    fs::create_dir_all(&tmp.0).unwrap();
    fs::write(tmp.0.join("file"), b"").unwrap();
    let dir = tmp.0.join("file").join("instances");
    assert!(InstanceFile::new(&dir, "foo.json", b"").is_err());
  }

  #[test]
  fn test_write_failure() {
    let tmp = TempDir::new("write-failure");
    // The content file cannot be replaced since it is a directory.
    fs::create_dir_all(tmp.0.join("foo.json").join("sub")).unwrap();
    assert!(InstanceFile::new(&tmp.0, "foo.json", b"").is_err());
    assert!(!tmp.0.join("foo.json.lock").exists());
    assert!(!tmp.0.join("foo.json.tmp").exists());
  }

  #[test]
  fn test_tmp_file_failure() {
    let tmp = TempDir::new("tmp-file-failure");
    // The temporary file cannot be created since it is a directory.
    fs::create_dir_all(tmp.0.join("foo.json.tmp")).unwrap();
    assert!(InstanceFile::new(&tmp.0, "foo.json", b"").is_err());
    assert!(!tmp.0.join("foo.json.lock").exists());
    assert!(!tmp.0.join("foo.json").exists());
  }

  #[cfg(unix)]
  #[test]
  fn test_symlinked_dir() {
    let tmp = TempDir::new("symlink");
    let target = tmp.0.join("target");
    let dir = tmp.0.join("instances");
    fs::create_dir_all(&target).unwrap();
    std::os::unix::fs::symlink(&target, &dir).unwrap();
    assert!(InstanceFile::new(&dir, "foo.json", b"").is_err());
  }

  #[test]
  fn test_remove_stale_files() {
    let tmp = TempDir::new("stale");
    let dir = &tmp.0;
    let alive = InstanceFile::new(dir, "alive.json", b"").unwrap();

    // Stale instance (crashed process): Unlocked lock file + content.
    fs::write(dir.join("stale.json.lock"), b"").unwrap();
    fs::write(dir.join("stale.json"), b"").unwrap();
    // Young lock file without content (process just starting up).
    fs::write(dir.join("young.json.lock"), b"").unwrap();
    // Old lock file without content (process crashed while starting up).
    fs::write(dir.join("old.json.lock"), b"").unwrap();
    let old = std::time::SystemTime::now() - 2 * ORPHANED_LOCK_FILE_MIN_AGE;
    File::options()
      .write(true)
      .open(dir.join("old.json.lock"))
      .and_then(|f| f.set_modified(old))
      .unwrap();
    // Lock file which cannot be opened.
    fs::create_dir(dir.join("dir.json.lock")).unwrap();
    fs::write(dir.join("dir.json"), b"").unwrap();
    // Unrelated file.
    fs::write(dir.join("other.txt"), b"").unwrap();

    let _new = InstanceFile::new(dir, "new", b"").unwrap();
    assert!(!dir.join("stale.json.lock").exists());
    assert!(!dir.join("stale.json").exists());
    assert!(dir.join("young.json.lock").exists());
    assert!(!dir.join("old.json.lock").exists());
    assert!(dir.join("dir.json.lock").exists());
    assert!(dir.join("dir.json").exists());
    assert!(dir.join("other.txt").exists());
    assert!(dir.join("alive.json").exists());
    assert!(dir.join("alive.json.lock").exists());
    assert!(is_locked(&dir.join("alive.json.lock")));
    drop(alive);
  }
}
