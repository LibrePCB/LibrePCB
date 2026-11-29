//! MCP server for LibrePCB.
//!
//! Lets AI agents (MCP clients like Claude Desktop) control the running
//! LibrePCB application: The MCP tools are translated into calls of the
//! RPC server of the application (see the `librepcb-rpc` crate). The
//! architecture is documented in `dev/doxygen/pages/mcp_server.md`.
//!
//! Started by `librepcb-cli mcp` through the FFI of `librepcb-rust-core`
//! (see [run]). stdout is reserved for the MCP protocol, all logging goes
//! to stderr.

// Fail on warnings if feature "fail-on-warnings" is enabled.
#![cfg_attr(feature = "fail-on-warnings", deny(warnings))]

mod base64;
mod ctx;
mod docs;
mod mcp;
mod model;
mod refs;
mod session;
mod sexpr;
mod tools;
mod util;

use std::path::Path;

/// Run the MCP server on stdio until stdin is closed.
///
/// - `config_dir`: Directory where the client key is stored.
/// - `version`: Version of the application (reported to the MCP client).
///
/// Returns the process exit code.
pub fn run(config_dir: &Path, version: &str) -> i32 {
  let key = match session::load_or_create_key(config_dir) {
    Ok(key) => key,
    Err(e) => {
      eprintln!("ERROR: {e}");
      return 1;
    }
  };
  let session = session::Session::start(key);
  eprintln!("LibrePCB MCP server started (MCP over stdio).");
  mcp::serve(session, version)
}
