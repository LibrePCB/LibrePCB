//! FFI for the MCP server (crate `librepcb-mcp`).

use super::cpp_ffi::*;

/// Run the MCP server on stdio until stdin is closed (blocking).
///
/// - `config_dir`: Directory where the RPC client key is stored.
/// - `version`: The application version.
///
/// Returns the process exit code.
#[no_mangle]
extern "C" fn ffi_run_mcp_server(
  config_dir: &QString,
  version: &QString,
) -> i32 {
  let dir = std::path::PathBuf::from(from_qstring(config_dir));
  librepcb_mcp::run(&dir, &from_qstring(version))
}
