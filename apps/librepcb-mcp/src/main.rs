//! MCP server for LibrePCB.
//!
//! Lets AI agents (MCP clients like Claude Desktop) control the running
//! LibrePCB application: The MCP tools are translated into calls of the
//! RPC server of the application (see [rpc]). The documentation for the
//! agents (server instructions and help topics) is in `docs/`.
//!
//! Started by the MCP client as `librepcb-mcp` (MCP over stdio). stdout is
//! reserved for the MCP protocol, all logging goes to stderr.

// Fail on warnings if feature "fail-on-warnings" is enabled.
#![cfg_attr(feature = "fail-on-warnings", deny(warnings))]

mod base64;
mod ctx;
mod docs;
mod mcp;
mod model;
mod refs;
mod rpc;
mod session;
mod sexpr;
mod tools;
mod util;

use std::path::PathBuf;
use std::process::ExitCode;

/// The application version, passed by CMake (falls back to the crate
/// version for plain Cargo builds).
const VERSION: &str = match option_env!("LIBREPCB_APP_VERSION") {
  Some(v) => v,
  None => env!("CARGO_PKG_VERSION"),
};

/// Environment variable to override the configuration directory.
const CONFIG_DIR_ENV: &str = "LIBREPCB_MCP_CONFIG_DIR";

/// The help text printed with `--help`.
const HELP: &str = "\
Usage: librepcb-mcp [OPTIONS]

Run an MCP server on stdio (for AI agents), connected to the running
LibrePCB application through its RPC server.

ATTENTION: This tool is currently experimental! Use at your own risk. Breaking
changes may be made in future releases.

Options:
  -h, --help     Print this help and exit.
  -V, --version  Print the version and exit.

Environment variables:
  LIBREPCB_MCP_CONFIG_DIR  Directory where the RPC client key is stored.
  LIBREPCB_INSTANCES_DIR   Directory where to look for instance files.";

fn main() -> ExitCode {
  if let Some(arg) = std::env::args().nth(1) {
    match arg.as_str() {
      "-h" | "--help" => println!("{HELP}"),
      "-V" | "--version" => println!("LibrePCB MCP Server {VERSION}"),
      _ => {
        eprintln!("ERROR: Unknown argument '{arg}'.\n\n{HELP}");
        return ExitCode::FAILURE;
      }
    }
    return ExitCode::SUCCESS;
  }
  let Some(config_dir) = config_dir() else {
    eprintln!(
      "ERROR: Could not determine the configuration directory, set \
       {CONFIG_DIR_ENV}."
    );
    return ExitCode::FAILURE;
  };
  let key = match session::load_or_create_key(&config_dir) {
    Ok(key) => key,
    Err(e) => {
      eprintln!("ERROR: {e}");
      return ExitCode::FAILURE;
    }
  };
  let session = session::Session::start(key);
  eprintln!("LibrePCB MCP server started (MCP over stdio).");
  mcp::serve(session, VERSION);
  ExitCode::SUCCESS
}

/// The directory where the RPC client key is stored, so the user has to
/// confirm the connection in the application only once.
///
/// Follows the conventions of Qt's `QStandardPaths::AppConfigLocation`
/// (like the other LibrePCB applications), unless overridden by the
/// environment variable [CONFIG_DIR_ENV].
fn config_dir() -> Option<PathBuf> {
  let env_dir = |name: &str| {
    std::env::var_os(name)
      .map(PathBuf::from)
      .filter(|p| p.is_absolute())
  };
  if let Some(dir) = env_dir(CONFIG_DIR_ENV) {
    return Some(dir);
  }
  let base = if cfg!(windows) {
    env_dir("LOCALAPPDATA")?
  } else if cfg!(target_os = "macos") {
    env_dir("HOME")?.join("Library").join("Preferences")
  } else {
    env_dir("XDG_CONFIG_HOME")
      .or_else(|| Some(env_dir("HOME")?.join(".config")))?
  };
  Some(base.join("LibrePCB").join("librepcb-mcp"))
}
