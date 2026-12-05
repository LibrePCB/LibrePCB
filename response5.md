Your answers settle almost everything. Here is what changes compared with my last summary. Everything not listed stays as proposed. I've also checked your new C++ changes:
- `ProjectEditor`, schematics and boards now report `current`.
- `authenticate` now sends a "Waiting for user confirmation..." notification.
- `RuleCheck.set` no longer fails.

## What's different now

**Crates and dependencies**
- **UUIDs:** I'll use the `uuid` crate with only the `v4` feature, instead of a hand-written generator. Its random source is the small `getrandom` crate (plus `cfg-if` and `libc`). Both are MIT/Apache, so they're fine under GPLv3.
- **Separate MCP crate:** this turned out to be trivial, so I'll do it.
  - `libs/librepcb/librepcb-mcp-rs/` holds the MCP layer, tools and logic, and depends on `librepcb-rpc`, `serde_json` and `uuid`.
  - `rust-core` gets this crate as a path dependency, plus a thin `ffi/mcp_ffi.rs` that calls `librepcb_mcp::run(...)`.
  - The MCP crate needs nothing from rust-core.

**Client key (your question about Q6)**
- The "client key" is the Ed25519 key pair the MCP server uses to log in to the RPC server. The GUI asks the user to accept each new key once and remembers it. It must be stored on disk, otherwise every MCP session would trigger a new "Accept Connection" prompt.
- With `getrandom` already in the build, Rust now creates and stores the key itself, so the C++ side no longer generates it.
- C++ only passes a directory (`QStandardPaths::AppDataLocation`). Rust reads `rpc-client-key` from there, or creates it with 0600 permissions on first use.

**Connection lifecycle**
- A tool call waits up to **30 s** for the user to accept, instead of 20 s.
- The "waiting for user confirmation" notification is now used to give the agent a clear message ("ask the user to click 'Accept Connection' in LibrePCB"). If it isn't sent, the bridge knows the key was already known and just slow.
- The "not reachable" error says: start LibrePCB and enable "Enable RPC Server" in the workspace settings.

**RPC API additions (P2/P3, part of Phase 2)**
- New method `ProjectEditor.get_library_element(type, uuid)`. It returns the content of the project's own copy of a symbol, package, component or device, plus its name, all as `SExpr`. This fixes three gaps:
  - Signal names in the netlist.
  - Component and device names in `parts_list`, even when they aren't installed in the workspace.
  - Device courtyards and outlines for `board_items` and placement.
- I'll write the YAML and the C++ implementation, only until the build succeeds.
- I'll also add the `current` fields to the YAML (`ProjectEditorSummary`, `SchematicEditorSummary`, `BoardEditorSummary`). The bridge then uses "current" as the default project, sheet and board, falling back to "the only one" and then "the first".
- I'll fix the minor spec issues too: the optional `uuid`/`path` arguments and the missing `result` of `RuleCheck.set`.

**Joining two board net segments (P4)**
- `board_route` first calls `edit(remove=[old segments])`, then `edit(add=[merged segment])`. This creates two undo entries, which you said is fine for now.

**Approving rule-check messages (P6)**
- `run_checks` keeps `approve`/`unapprove`. After setting them, it runs the check again and reports the real `approved` state of each message, so the agent never assumes an approval worked.
- The tool description and the instructions say approving doesn't take effect yet. They tell the agent to explain the remaining messages to the user instead of retrying.

**Mock RPC server**
- It stays in Rust, as an `examples/mock_server.rs` of `librepcb-rpc`. It reuses the crate's own codec, so it isn't more work than Python, which would need a msgpack package.

## Remaining question

1. **Running `gen.py`:** the new method in `project_editor.yml` means the generated files need regenerating (C++ header, dispatcher, docs, the Python and Rust files). May I run `uv run --directory rpc gen.py` myself? That's outside `tests/ui/`, so your `uv` restriction doesn't cover it. Or would you rather run it after I've changed the YAML?

I'll wait for your go before I start implementing.