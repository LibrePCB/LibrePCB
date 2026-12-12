# Phase 1: Analysis and proposal for RPC permissions

I haven't modified anything. Below are what exists today, the threat model, the concepts, the proposed design, the method inventory, effort, and the questions I need you to answer.

## 0. What exists today, and holes I found

**Current authorization** (`protocolrpc.cpp`):
- A client proves two things:
  - It is a process of the same user, by an HMAC computed with the instance secret.
  - It owns an Ed25519 key, by a signature.
- An unknown key triggers a Notification with one button, "Accept Connection". Dismissing it counts as a denial.
- Accepted public keys are stored in **QSettings `rpc/known_clients`** (per user and machine, not per workspace). There is no UI to list or revoke them, and duplicate entries are possible.
- The Rust side only keeps an "authenticated" flag per connection. **C++ doesn't know which client a `connId` belongs to after `authenticate`**, so permissions need a small `connId → key` map.
- The `name` the client sends is self-declared, display only.
- The MCP bridge keeps **one key per config directory**. So Claude Desktop, Claude Code and Cursor all launch `librepcb-mcp` as the **same client**, with the same permissions.
- The MCP bridge has an `rpc_call` tool that exposes the whole API to the agent. Filtering in the bridge would therefore be useless; enforcement has to be in the server.

**Holes that a permission system on its own wouldn't close:**
1. **Library paths aren't confined.** `parseFilePath()` accepts absolute paths and `../`. Libraries are writable unless they're under `remote/`, a check done on the path text without resolving symlinks.
   - So `SymbolEditor/create library="/any/dir"` writes to any library on disk.
   - A symlink `local/x → remote/y` makes a remote library writable.
   - `LibraryElementEditor/open` and `WorkspaceDb/get` accept arbitrary paths in the same way.
2. **`WorkspaceDb/query_sql` reads and writes files** despite `QSQLITE_OPEN_READONLY`. I tested this in a scratch directory with Python's sqlite3:
   - `ATTACH '<file>'` reads any SQLite file (for example browser history), and creates a file if it doesn't exist.
   - `VACUUM INTO '<path>'` writes a file anywhere. `PRAGMA query_only` blocks the copy but still leaves an empty file behind, and doesn't stop `ATTACH`.
3. **`GraphicsExport/run path`** writes or overwrites any absolute path. The MCP bridge doesn't use this parameter.
4. **Destructive calls hidden in "harmless" ones:**
   - `ProjectEditor/close` and `LibraryElementEditor/close` throw away unsaved changes, possibly the user's own.
   - `ProjectEditor/open backup=discard` deletes the auto-save backup.
5. `FilePath::isLocatedInDir()` only compares path text (case-insensitive) and doesn't resolve symlinks. Permission checks need canonical paths.

## 1. Threat model (please confirm)

**What we protect:**
- **(a)** Integrity of your projects and local libraries. This is the main asset.
- **(b)** Confidentiality of project data. Anything an LLM agent reads goes to the cloud provider.
- **(c)** The rest of your file system.
- **(d)** Workspace state: installed libraries.
- **(e)** Effects outside the computer: uploading a project for ordering, opening the browser.

| Actor                                                                                                                 | In scope?          | Notes                                                                                                                                                                        |
| --------------------------------------------------------------------------------------------------------------------- | ------------------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **LLM agent, careless or prompt-injected** (for example via text in a datasheet, a library description or a web page) | **Yes, main case** | It acts with your authority on someone else's instructions. Security people call this a "confused deputy".                                                                   |
| Buggy or overly capable script                                                                                        | Yes                | Same mechanism; mistakes rather than malice.                                                                                                                                 |
| Third-party plugin                                                                                                    | Partly             | The token path isn't implemented yet. It will get the same permission model, but a native plugin runs as your user and can do anything you can.                              |
| Another local process of the **same user**                                                                            | **No**             | It can read the instance file, the MCP key file, and the workspace settings file where permissions will live. The existing docs already say same-user processes are trusted. |
| Process of **another user**                                                                                           | Already handled    | The instance proof stops it.                                                                                                                                                 |

Please confirm this explicitly: **the permission system is a guardrail for clients whose only access is through RPC.** It is not a sandbox.
- An agent that also has shell or file tools (Claude Code, Cursor) can edit project files directly, or edit its own permissions in the settings file.
- Containing that is the job of the agent host's sandbox. Our permissions are only fully effective for agents like Claude Desktop, or for hosts that are sandboxed themselves.

**Out of scope, as you suggested:** remote access, DoS and rate limiting, audit logging.
- Two cheap exceptions I'd include:
  - At most one pending permission request per client, against prompt spam.
  - A `qInfo` log line for every denied call and every grant.

## 2. Concepts in plain language

- **Authentication vs. authorization.** Authentication answers "who are you?" (the key approval we already have). Authorization answers "what may you do?" (the new part).
- **Least privilege, deny by default, fail-closed.** A client starts with almost nothing. Anything unknown, including a method nobody classified, is denied.
- **Scope / capability.** A named right such as "may modify projects".
- **ACL (access control list).** A list of resources a right applies to, for example "only projects A and B".
- **Role / preset.** A named bundle of rights, so the user doesn't have to tick ten boxes.
- **Prompt fatigue.** If you ask too often, people click "Allow" blindly. So ask rarely, in context, and with concrete wording.

**Prior art worth learning from:**
- **Deno** (`--allow-read=<path>`, `--allow-net`, plus an interactive prompt on first use). This is the closest match to my recommendation: a few coarse rights, each optionally limited to paths, deny by default, ask at first use.
- **Browser File System Access API, and the "powerbox" pattern in general.** The user picks a folder in a trusted dialog, and that pick is the grant. It is per folder and persisted.
- **Android and iOS runtime permissions.** Asking in context at first use works better than a big manifest at install time, which people approve without reading.
- **OAuth scopes and incremental authorization.** A small set of coarse named scopes; ask for more later when needed.
- **macOS TCC ("Files & Folders").** Per-app grants that the user can see and revoke in one place.
- **MCP tool annotations and Claude Code allow-rules.** These are host-side hints. They complement our checks but can't replace them.

## 3. Concept comparison

| Concept                    | Pros                       | Cons                                                                                               |
| -------------------------- | -------------------------- | -------------------------------------------------------------------------------------------------- |
| A. Per-method allow-list   | Exact                      | 75 methods; users can't reason about them; every new method is a UI change; no per-resource limits |
| B. Global capability flags | Simple, explainable        | Can't express "only project X"                                                                     |
| C. Presets / roles only    | Zero effort for users      | Too rigid on its own                                                                               |
| D. Per-resource ACL        | Expresses "project X only" | Clumsy without a few coarse rights on top                                                          |

**Recommendation: B + D + C, plus requests on demand.**
- B + D means "scoped capabilities": a handful of rights, each set to *none*, *a list of resources*, or *all*.
- C means presets, used only as UI shortcuts.
- A stays internal: every method in `api.yml` gets an annotation mapping it to a right. Users never see methods.

**The model in 2–3 sentences for users:** "Each app connected to LibrePCB has its own permissions. It can always look at libraries. To read or change a project or local library, it needs your permission for that project or library (or for all of them). Creating, installing and removing libraries and projects, and ordering PCBs, are separate switches, and you can review or revoke everything in the workspace settings."

## 4. Proposed design

### Permissions

| Permission          | Scope                                        | Covers                                                            |
| ------------------- | -------------------------------------------- | ----------------------------------------------------------------- |
| `project.read`      | none / list / all                            | Read content, render, run checks, open a project                  |
| `project.write`     | none / list / all (includes read)            | Modify, undo/redo, save, output jobs, close with unsaved changes  |
| `library.write`     | none / list / all — **local libraries only** | Create, modify and save elements, undo/redo                       |
| `project.create`    | on/off                                       | Create a project; the client automatically gets write on it       |
| `library.create`    | on/off                                       | Create a local library; the client automatically gets write on it |
| `library.install`   | on/off                                       | Install or update remote libraries                                |
| `library.uninstall` | on/off                                       | Uninstall remote libraries                                        |
| `board.order`       | on/off                                       | Upload a project to the order service and open the browser        |

- Reading libraries is always allowed. I'd keep your assumption: `query_sql` exposes all libraries anyway, and local libraries are usually less sensitive than projects.
- Remote libraries are hard-coded read-only in the server, whatever the grants say.

### Presets

Presets only pre-fill the settings; the stored data is the expanded list of rights.

|                                     | **Restricted** (default) | **Read-only** | **Assistant**    | **Full access** |
| ----------------------------------- | ------------------------ | ------------- | ---------------- | --------------- |
| Read libraries                      | ✓                        | ✓             | ✓                | ✓               |
| `project.read`                      | asks per project         | all           | all              | all             |
| `project.write`                     | asks                     | —             | asks per project | all             |
| `library.write`                     | asks                     | —             | asks per library | all             |
| `project.create` / `library.create` | —                        | —             | ✓                | ✓               |
| `library.install`                   | —                        | —             | ✓                | ✓               |
| `library.uninstall`                 | —                        | —             | —                | ✓               |
| `board.order`                       | —                        | —             | —                | ✓               |

### Identifying projects and libraries

- **By canonical path**, i.e. with symlinks resolved:
  - for a project: its directory, or the `.lppz` file;
  - for a library: its directory.
- Paths are stored relative to the workspace when the resource is inside it (so the workspace can move), and absolute otherwise.
- **Not by UUID.** Copies share their UUID, so a grant for project A would silently also apply to "A-backup". A folder is also what users have in mind when they grant access.
- Consequences:
  - A moved or renamed project loses its grant (fail-closed; the client simply asks again).
  - A copy is not granted.
  - A symlink is checked against its target.
- The server **only accepts library paths under `<ws>/libraries/`**, which fixes hole 1. Write is only possible under `local/`.

**How every call is mapped to its project or library:** the `obj` handle resolves to one of three kinds, which covers all handle types in use:
- `ProjectEditor` → the project;
- `SchematicEditor` or `BoardEditor` → its project editor;
- a library element tab → its library editor's path.

UUIDs inside an editor never change the resource. Classes that accept several handle types (`UndoStack`, `RuleCheck`, `GraphicsExport`) resolve to whichever kind they get. Methods without a handle name the argument that carries the resource (`path` or `library`).

### File system scope

**No file-system permission is needed.** Instead, I'd remove or confine every way to reach arbitrary paths:
- Drop the `path` argument of `GraphicsExport/run`; results come back as blobs (which the bridge already uses).
- Restrict `ProjectEditor/create` to the workspace's projects folder (question Q3).
- Confine library paths to the libraries folder.
- Harden `query_sql` (`sqlite3_limit(SQLITE_LIMIT_ATTACHED, 0)` plus an authorizer that only allows reading, via `QSqlDriver::handle()`).
- `OutputJobs/run` already can't leave the project's output directory (`OutputDirectoryWriter` checks this).

### Settings format

New workspace settings item, built the same way as `ApiEndpoint` (a struct, a `GenericValueList`, serialize/deserialize):

```lisp
(rpc_clients
 (client 3f2a…e1 (name "LibrePCB MCP Server (claude-code)")
  (project_read (all true))
  (project_write (path "projects/blinky") (path "/home/u/pcb/amp"))
  (library_write (path "libraries/local/MyParts.lplib"))
  (project_create true) (library_create true) (library_install true)
 )
)
```

- Nothing in the RPC API can write this item. There's no generic settings method today, and the guidelines will forbid adding one.

### Flows

- **First connection:** the same Accept notification as now, plus the key fingerprint and the sentence "It will start with *Restricted* permissions and may ask for more."
  - Accepting stores the client with the default preset.
  - A client that knows it needs more calls `Permissions/request` right after connecting. That is the "manifest" variant, using the same mechanism.
- **Permission request:**
  - The client calls `Permissions/request {items: [{permission, resource?}]}`.
  - LibrePCB shows a notification whose text is generated by the server, with no free text from the client: "'X' [3f2a…] wants to **modify** project **blinky** (projects/blinky). [Allow]". Dismissing it denies.
  - The request stays pending until the user decides. If the client cancels (MCP timeout) or disconnects, the **notification stays**, and a later "Allow" is still stored; the client just retries.
  - At most one pending request per client.
- **Grants persist** and can be revoked in the settings.
- **Creating a project or library** adds a write grant to that client's list for it, which survives reconnects and restarts. The grant is visible and removable like any other, and disappears when the client is removed.
- **Runtime changes:** every call is checked against the current settings, so a change takes effect with the next call. Calls already running are not stopped. A removed client gets error 33 on every call.
- **Several clients** are checked independently. Anyone with write access to a project can also undo other clients' or the user's changes on the shared undo stack. I'd document that rather than prevent it.

### Enforcement

- In `api.yml`, each method gets an annotation:
  - `permission: none | read | write | <flag>` or a list of these;
  - optionally `resource: <arg>`, defaulting to `obj`.
- `gen.py` writes a table `{method → handler, access, resourceArg, flags}`. It **refuses to generate without the annotation**, and if a method has none anyway, the generated `Unclassified` value is denied at runtime.
- A unit test walks the generated table and fails if any method is unclassified.
- The **only check is in `RpcServer::handleRequest`, before dispatching.** It looks up the client, resolves the resource, and throws if the right is missing.
- A few checks depend on the call's arguments or state and stay in the handler:
  - closing with unsaved changes;
  - `backup=discard`;
  - the project creation location;
  - adding the grant after creating something.

  They use the same helper and are listed in the guidelines.

### What clients see

- A new error **34 `PermissionDenied`** (separate from 33, which means authentication failed). It carries `{permission, resource, requestable}`.
- `Permissions/get` returns the client's own permissions, so the bridge can tell the agent.
- **List methods:** libraries show everything. `ProjectEditor/list` shows all open projects with an `access: none|read|write` field, so the agent knows what to ask for. Every content call is still checked.

### Defaults and migration

- New clients get **Restricted**.
- The QSettings `rpc/known_clients` entry is ignored and its code deleted. The feature is unreleased, so each client approves once more.

### User interface

| Option  | What it is                                                                                                                                                                                                                                                           |
| ------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Minimal | Notifications for connection and requests, plus editing the settings file by hand                                                                                                                                                                                    |
| Proper  | A "Remote Control" tab in the workspace settings dialog: client list (name and fingerprint), a preset combo box (showing "Custom" after edits), the granted projects and libraries each with a revoke button, a "Remove client" button, and checkboxes for the flags |

**Recommendation for v1:** notifications, plus a cut-down version of that tab: list, preset, revoke grants, remove client. It's about 300 lines in the existing Qt Widgets dialog. Without a way to revoke, persistent grants would be a trap.

## 5. Method inventory (75 methods + 2 new)

Legend:
- **—** = no check.
- **R** / **W** = `project.read` / `project.write`, or `library.write` for library handles, on the resource from `obj` or from the named argument. R on a library handle means "always allowed".
- ⚠ = the method doesn't fit the model as is.

| Class                              | Method → permission                                                                                                                                                                                                                                               |
| ---------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Protocol                           | `initialize`, `authenticate`, `ping` → —                                                                                                                                                                                                                          |
| Workspace                          | `get` → — (shows workspace paths)                                                                                                                                                                                                                                 |
| WorkspaceDb                        | `wait`, `get` → — (confine `path` ⚠); `query_sql` → — ⚠ **must be hardened** (ATTACH / VACUUM INTO)                                                                                                                                                               |
| RemoteLibrary                      | `list`, `get` → — (reads public lists over the network); `apply` → `library.install` and/or `library.uninstall` depending on arguments ⚠ (Q9)                                                                                                                     |
| PartInformation                    | `query` → — (`fetch=true` uses the network and API quota; I'd accept that)                                                                                                                                                                                        |
| Library                            | `create` → `library.create`, then grant W                                                                                                                                                                                                                         |
| LibraryElementEditor               | `list`, `get` → —; `open` → — (confine `path` ⚠); `save` → W; `close` → —, or W if there are unsaved changes ⚠                                                                                                                                                    |
| Symbol-, Package-, ComponentEditor | `create` → W(`library`); `set`, `edit` → W                                                                                                                                                                                                                        |
| DeviceEditor                       | `create` → W(`library`); `set` → W                                                                                                                                                                                                                                |
| ProjectEditor                      | `list` → — (+ `access` field); `create` → `project.create` + location check ⚠, then grant W; `open` → R(`path`), or W if `backup=discard` ⚠; `get`, `get_circuit`, `get_library_element` → R; `set`, `save` → W; `close` → R, or W if there are unsaved changes ⚠ |
| Net                                | `add`, `set`, `merge`, `remove` → W                                                                                                                                                                                                                               |
| ComponentInstance                  | `set`, `remove` → W                                                                                                                                                                                                                                               |
| SchematicEditor                    | `get`, `show` → R; `create`, `remove`, `edit` → W                                                                                                                                                                                                                 |
| SymbolInstance                     | `list`, `get` → R; `set`, `add`, `add_gate` → W                                                                                                                                                                                                                   |
| BoardEditor                        | `get`, `get_pads`, `get_airwires`, `rebuild_planes` (no undo command, nothing marked as modified), `show` → R; `create`, `set`, `remove`, `edit` → W; `order` → W + `board.order` ⚠ (saves, uploads the project, opens the browser)                               |
| DeviceInstance                     | `add`, `set` → W                                                                                                                                                                                                                                                  |
| UndoStack                          | `get` → R(owner); `undo`, `redo` → W(owner)                                                                                                                                                                                                                       |
| RuleCheck                          | `run` → R(owner); `set` (approvals) → W(owner)                                                                                                                                                                                                                    |
| GraphicsExport                     | `get_layers` → R(owner); `run` → R(owner), with `path` removed ⚠                                                                                                                                                                                                  |
| OutputJobs                         | `list` → R; `add_defaults`, `run` → W                                                                                                                                                                                                                             |
| **Permissions** (new)              | `get` → —; `request` → — (it only creates a prompt for the user)                                                                                                                                                                                                  |

Methods that don't fit cleanly:
- `RemoteLibrary/apply`: two permissions, depending on its arguments.
- `GraphicsExport/run path`: writes to arbitrary paths.
- `query_sql`: reaches the file system.
- `close` and `open backup=discard`: discard user data.
- `ProjectEditor/create`: can create projects anywhere.
- `BoardEditor/order`: needs two permissions and sends data off the machine.
- The library path arguments: escape the libraries folder.
- The polymorphic handle classes (`UndoStack`, `RuleCheck`, `GraphicsExport`): these fit through the generic owner lookup.

## 6. Rough effort

| Component                                                                                                        | Size                       |
| ---------------------------------------------------------------------------------------------------------------- | -------------------------- |
| `api.yml` annotations, `gen.py` and template (table, fail on missing annotation)                                 | ~80 lines + 77 annotations |
| core: `RpcClient` struct and settings item (`ApiEndpoint` pattern)                                               | ~120                       |
| editor: permission checks, resource resolution, canonical paths, grants, presets                                 | ~250                       |
| `RpcServer` and `authenticate` integration (`connId → key`, central check, error 34)                             | ~80                        |
| `Permissions/get` and `Permissions/request`                                                                      | ~150                       |
| Handler fixes (paths, close/discard, create grants, remove export path, `query_sql`, possibly splitting `apply`) | ~150                       |
| v1 settings tab (Qt Widgets)                                                                                     | ~300                       |
| C++ unit tests (checks, symlinks, created grants, every method classified) + `tests/ui/rpc` cases                | ~400                       |
| Rust bridge (error 34, auto-request with progress and timeout, permissions in `status`, one identity per host)   | ~250                       |

## 7. Questions (with my recommendation first)

1. **Threat model:** confirm section 1, including that the system is a guardrail and not a sandbox, and that same-user processes are out of scope.
2. **Default for new clients:**
   - **(a) Restricted, asking per project** (recommended). This protects privacy, and it's one click in context.
   - (b) Read-only, so all projects are readable without asking.
3. **Where `project.create` may create projects:**
   - **(a) Only in the workspace's projects folder** (recommended).
   - (b) Anywhere, as long as the directory is new or empty.
   - (c) Anywhere, but only for clients with `project.write: all`.
4. **Reading libraries:** **keep "all libraries readable"** (recommended), or add per-library read for local libraries. That second option would mean filtering `query_sql`, which I don't think is realistic.
5. **`ProjectEditor/list`:** **(a) show all open projects with an `access` field** (recommended), or (b) hide projects the client can't read. That would hide their names, but the agent couldn't ask for "the project the user has open".
6. **Requests at runtime:**
   - **(a) An explicit `Permissions/request`, with the notification outliving a client timeout, and the bridge asking automatically on error 34 and waiting about 45 s** (recommended).
   - (b) Block the original call while asking. This runs into MCP timeouts.
   - (c) No requests; the user edits the settings.
   - Related: should the client be allowed a free-text "reason" in the prompt? I recommend **no**, because it's an easy channel for social engineering.
7. **How long grants from prompts last:** **(a) persistent, revocable in the settings** (recommended); (b) session only; (c) both options in the prompt. That needs two buttons, which notifications don't have.
8. **Created projects and libraries:** **automatic write grant stored in the settings** (recommended), or for the session only.
9. **`RemoteLibrary/apply`:** **(a) split it into `install` and `uninstall`** (recommended, a breaking change), (b) keep it and check the arguments in the handler, or (c) merge the two rights into one `library.manage`.
10. **`GraphicsExport/run path`:** **remove it** (recommended), or keep it behind a new `files.write` right.
11. **Closing with unsaved changes / discarding backups:** **requires write only when data would be lost** (recommended), or `close` always requires write.
12. **MCP identity:** **(a) one key per MCP host**, named after the `clientInfo.name` the host sends in MCP's `initialize` (e.g. "LibrePCB MCP Server (claude-code)") (recommended); (b) one shared identity as today; (c) only selectable via `LIBREPCB_MCP_CONFIG_DIR`.
13. **UI for v1:** **notifications plus the cut-down settings tab** (recommended), or notifications plus editing the file by hand.
14. **Migration:** **drop the QSettings known clients** (recommended), or migrate them with the Restricted preset.
15. **Holes from section 0** (library paths, `query_sql`): **fix them as part of this work** (recommended), or as separate changes.

Once you've answered, Phase 2 also writes the final design into `dev/plans/` and the guidelines.