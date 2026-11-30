//! FFI for `librepcb-cli`, to be used from C++ through cbindgen (`ffi.h`).

use std::ffi::{c_char, CStr};
use std::path::PathBuf;

/// Convert a C string (UTF-8, may be null) to a Rust string.
fn to_string(s: *const c_char) -> String {
  if s.is_null() {
    return String::new();
  }
  // SAFETY: The caller passes a valid, null-terminated string.
  unsafe { CStr::from_ptr(s) }.to_string_lossy().into_owned()
}

/// Run the MCP server on stdio until stdin is closed (blocking).
///
/// - `config_dir`: Directory where the RPC client key is stored (UTF-8).
/// - `version`: The application version (UTF-8).
///
/// Returns the process exit code.
#[no_mangle]
pub extern "C" fn ffi_run_mcp_server(
  config_dir: *const c_char,
  version: *const c_char,
) -> i32 {
  crate::run(&PathBuf::from(to_string(config_dir)), &to_string(version))
}
