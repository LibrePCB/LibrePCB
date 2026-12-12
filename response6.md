The MCP server is in place as `librepcb-cli mcp`. Everything builds with the existing CMake build in `build/agent`. It has only been tested against a mock server, never against the real LibrePCB GUI. Nothing is committed.

**What was built**
- **RPC API:** a new method `ProjectEditor.get_library_element`, which returns a symbol, package, component or device from the project's own library. It's in the YAML and implemented in C++.
  - The YAML also gained the `current` fields you added in C++, and a few small spec fixes (optional `uuid`/`path`, `RuleCheck.set` result).
  - I ran `gen.py` and clang-formatted the generated files.
- **CLI:** a new `mcp` command. It calls one FFI function and returns before anything is printed, so stdout only ever carries MCP messages.
- **`libs/librepcb/librepcb-rpc-rs/`:** an independent RPC client crate (handshake, key signing, pipelined calls, progress, cancel). It also contains a small mock server in `examples/` driven by a JSON script.
- **`libs/librepcb/librepcb-mcp-rs/`:** the hand-written MCP layer, the connection handling, and all 35 tools with the conversion logic. `rust-core` depends on it and calls it through `ffi/mcp_ffi.rs`.
- **New Rust dependencies:** only `uuid` and `getrandom` (MIT/Apache).
  - `getrandom` creates the client key. That key is the identity the user accepts in LibrePCB, so the approval happens only once. It is stored in `rpc-client-key` in the CLI's config directory.
  - `Cargo.lock` also lists some wasm-only crates from `uuid`; they are never built on desktop targets.

**What was checked**
- The full CMake build succeeds.
- Both new crates pass `cargo fmt` and `cargo clippy --features fail-on-warnings` with no warnings, and their unit tests pass.
- With `librepcb-cli mcp` against the mock, every tool ran once. I compared the RPC requests in the mock's log with what each tool should send.
- Connection cases that work as designed:
  - LibrePCB not running.
  - The user taking more than 30 s to accept: `ping` is still answered, and the next call goes through.
  - The user denying the connection.
  - LibrePCB closing mid-session, then reconnecting.
  - Cancellation, which reaches the server as an RPC cancel.
  - Progress notifications.

**Not verified (no GUI)**
- No S-expression the composite tools generate has been read by the real C++ code yet.
- Joining two existing board segments in `board_route` (remove, then add, so two undo steps) and splitting a trace for a T-junction are untested.
- I assumed a schematic pin's rotation points into the symbol, as it does in the library. If not, net-label stubs come out on the wrong side.
- Device courtyards on boards (including bottom-side mirroring) and the conversion of values like `100k` are untested.

**Other things you should know**
- `cargo clippy --features "ffi fail-on-warnings"` on `rust-core` fails in `renumber_components_ffi.rs`. That file is untouched; the failure comes from a newer clippy lint.
- The tool list is about 50 KB of JSON (old: about 52 KB for 58 tools). Parameters appear in alphabetical order, to avoid adding `indexmap`.
- Rule-check approvals don't work yet. The tool says so in its description and reports the real approval state after each attempt.

**RPC API problems found** (details and suggested fixes are in the review document):
1. `Workspace.get` doesn't return `projects_path`, so project paths must be absolute and the agent has to ask the user where to save.
2. Net classes can't be read or changed, so `board_route` ignores net-class trace widths.
3. Two board net segments can't be merged in one undo step.
4. The direction of a schematic pin's `rotation` isn't documented, and the pin has no signal name.
5. Board devices have no courtyard data; the bridge now works around this with the new method.
6. Rule-check approvals have no effect (already known).
7. `GraphicsExport.run` has no size limit, so large images can fill the agent's context.
8. The file-format templates in the agent help are hand-written, so they can drift from the application.

To try it with Claude Code: `claude mcp add librepcb -- <path>/librepcb-cli mcp`. Running it with the mock server and the MCP Inspector is described in `mcp_server.md`.

Files are in `dev/`:
- `plans/mcp-server-rust.md` — the review document: old→new tool table with the RPC methods each tool uses, the `instructions` text, all tools with their parameters (generated from `tools/list`), known gaps and the RPC problems
- `doxygen/pages/mcp_server.md` — architecture overview and how to run and test it