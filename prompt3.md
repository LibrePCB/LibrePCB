# Task: Design a permission system for the LibrePCB RPC API

## Context

I am developing an RPC interface for LibrePCB. The goal is to enable access to
LibrePCB from AI agents (through an RPC<->MCP bridge), and also to act as a
general-purpose interface for plugins, script interpreters etc. to
control/automate the LibrePCB GUI application.

The RPC remote-controls the running GUI application. It is not a headless
library. Clients can access/modify libraries, projects and other things in the
LibrePCB workspace, and some methods touch the file system and the network
(e.g. exports, creating/opening projects, installing remote libraries).

Relevant files:
- `rpc/api/api.yml` (and other files in that dir): single source of truth for
  the RPC API
- `libs/librepcb/editor/rpc/api/`: C++ implementations of the RPC methods
- `dev/doxygen/pages/rpc_server.md`: RPC protocol specification (draft)
- `dev/doxygen/pages/rpc_guidelines.md`: RPC protocol guidelines (draft)
- `dev/plans/rpc-server.md`: architecture plan (draft)
- `apps/librepcb-mcp`: RPC client providing an MCP server

The API is mostly implemented and works, but has no permission system to limit
what RPC clients (especially MCP users, i.e. LLM agents) can do.

**There is already a first-connection authorization:** the user must approve a
new RPC client in the GUI before it can connect. Read how this works today
(client identification, what is stored where, lifetime) before designing
anything. The permission system must build on it or replace it deliberately,
not duplicate it.

## About me

I have little experience with permission/authorization systems. So besides the
design, I need you to be my guide: explain the relevant concepts in plain
language (short and concise), point out well-known prior art that is worth
learning from, and give a clear, opinionated recommendation instead of a
neutral list of options.

## Goal

Design a permission system for the RPC interface which fits the different
use-cases (MCP agents, plugins, scripts). Keep it as simple as possible, but
powerful enough for the use-cases. Evaluate different concepts, weigh their
advantages/disadvantages, and propose the concept(s) which fulfil our
requirements.

Please start by defining a **threat model** and confirm it with me: whom are we
protecting what against? Candidates are an LLM agent that was prompt-injected
or is simply careless (the main case), a buggy or overly capable script, a
third-party plugin, and another local process that connects to the TCP port.
Note also that project data read by an LLM agent leaves the machine (cloud
LLM provider), which is a privacy concern, not only an integrity concern.

## Requirements

Hard requirements:
- Clients may never have write access to remote (installed) libraries; they are
  read-only by design. (This is about the library elements, not about library
  management like install/update/uninstall.)
- Clients may get write access to either all local libraries, or only to
  specific local libraries.
- Clients may get read access to either all projects, or only specific projects.
- Clients may get write access to either all projects, or only specific
  projects.
- A client without certain write access may still be able to *create* new local
  libraries or projects, which automatically grants it write permission on
  those. (Creating itself should probably be a permission which can be
  denied; evaluate.)
- Clients may or may not be permitted to install/update/uninstall remote
  libraries. Install/update may be a separate permission from uninstall.
- The user configures permissions separately for each client, stored in the
  workspace settings.
- A client must never be able to change its own (or any) permissions through
  the RPC (no self-escalation, e.g. via a generic workspace-settings method).

Assumptions (challenge them if you see a problem, e.g. data exposure):
- Clients always have read-only access to all installed libraries (local and
  remote), because the library database provides read-only access to all of
  them anyway.

Ideas / open questions (evaluate, recommend):
- Let clients ask for permissions interactively, with the user accepting.
  Variants: requested at connect time (declared like a manifest), or asked
  on first use of a restricted operation. Consider timeouts: an MCP client
  may give up while the user has not yet clicked anything.
- Permission presets/profiles (e.g. "read-only", "assistant", "full access")
  so that the user doesn't need to tick many boxes.

## What the design must cover

Besides the requirements, the proposal must explicitly address:
1. **Inventory:** classify *every* existing RPC method (read / write / which
   resource type / side effects). Include non-obvious ones: undo/redo (a write),
   save/close, exports and anything that writes files, anything taking a file
   path (reading or writing anywhere on disk), network access, workspace
   settings, GUI/window control. Report methods that don't fit the model.
2. **Resources and identity:** how a "specific project" or "specific local
   library" is identified persistently (path? UUID? what if it is moved,
   copied, renamed, or addressed through a symlink?), and how every RPC call
   (including those addressing sub-objects or editors by UUID) is mapped back to
   its owning project/library.
3. **File system scope:** whether and how permissions restrict file paths (e.g.
   exports, project creation location), since otherwise "no write access to
   project X" can be bypassed by writing files elsewhere.
4. **Ownership of created things:** how long automatic write access to
   created projects/libraries lasts (session only? persisted per client?), and
   what happens on reconnect, app restart, or client removal.
5. **Enforcement:** where checks happen. Strongly preferred: one central
   check in the dispatcher driven by a permission annotation per method in
   `api.yml`, fail-closed (an unclassified new method is denied), with a test
   which fails for unclassified methods.
6. **Client-visible behavior:** the error for a denied call (distinguishable
   code, names the missing permission and whether it can be requested), a way
   for a client to query its own permissions (so the bridge can tell the agent),
   and whether list/query methods hide or reveal items the client may not access.
7. **Changes at runtime:** what happens to open sessions when the user changes
   or revokes permissions (effective immediately?). Multi-client: several
   clients on the same project/shared undo stack.
8. **Defaults and migration:** default permissions for a new client (I'd
   expect deny-by-default / read-only), and what happens to already-authorized
   clients when the feature ships.
9. **User interface:** where the user sees and edits permissions, and how the
   approval dialog(s) look and work. Say what a minimal UI (even just the
   workspace settings file + the first-connection dialog) would look like
   versus a proper UI, and give a recommendation for the first version.
10. **Out of scope unless you find a reason:** remote (non-localhost) access,
    rate limiting/DoS protection, audit logging. Say briefly if you think one
    of them needs to be included anyway.

## Design constraints

- Keep the C++ complexity and the amount of code minimal, as in the previous
  tasks: no overengineering, no new low-level logic, reuse existing mechanisms
  (existing authorization, workspace settings, existing dialogs). Complex
  logic belongs outside C++ where that is possible and safe. Note however that
  enforcement must be in the server (C++): never rely on the bridge to enforce
  anything.
- The API is still experimental, so breaking changes are fine.
- Prefer a model I can explain to a user in 2-3 sentences.

## Workflow

**Phase 1 - Analysis and proposal (do not modify anything):**
1. Read the relevant files, including the current authorization mechanism and
   the full list of RPC methods.
2. Report back with:
   - the threat model (to be confirmed by me),
   - the concept comparison in plain language (2-4 candidate concepts, e.g.
     per-method allow-lists, capability scopes/flags, presets/roles, per-resource
     ACLs, and combinations), with pros/cons and your recommendation,
   - the proposed design: permission list, preset definitions, resource
     identification, data model/settings format, the flows (first connection,
     permission request, revocation, creating a project), enforcement
     architecture, error/discovery behavior,
   - the method inventory (table: method -> permission),
   - a rough C++ effort estimate per component,
   - open questions with options, trade-offs and a recommendation.
Then stop and wait for my answers. Wherever several viable ways exist, ask
instead of assuming. Batch all questions in a single message.

**Phase 2 - Implementation (after my answers):**
- Update the documentation and the interface specification (`api.yml`,
  `rpc_server.md`, guidelines, plan) accordingly.
- Implement the permission system on the server side.
- Update the Rust RPC client / MCP bridge (error handling, permission
  discovery, helpful messages for the agent, client identification), and
  tests (unit tests for the permission checks at least, including the
  "every method is classified" test).

## Deliverables (Phase 2)

1. The implementation and the updated docs/specification.
2. The final permission list and presets, as a table I can review easily.
3. A short decision log (choices, rejected alternatives, why).
4. A summary of what the user sees and does (the user-facing explanation), and
   known gaps/limitations of the first version.




-----------------------

Answers:
1. I agree it's a guardrail, not a sandbox. But if a user sandboxes an RPC
   client properly (i.e. denying access to the file system), our RPC shall
   not provide ways for that client to escape its sandbox without explicit
   user confirmation of the permissions. In addition, even if an RPC client
   has file access, maybe we should try to hide absolute file paths, to not give
   LLM agents the idea to access the files directly (security by obscurity)?
   However, I'm not sure if that works at all, since the workspace path
   is already included in the instance file... What do you think?
2. Maybe clients could already post their desired permissions in the
   authorize call, so the prompt for authorization + permissions can be
   combined in a single UI interaction? No permissions requested = restricted.
   They can still require more permissions later.
3. Anywhere, as long as the directory is new or empty.
4. Keep all libraries readable.
5. (a)
6. Maybe (c) for now, to keep it simple.
7. (a)
8. yes, automated grants
9. (c)
10. remove path
11. agree to your recommendation
12. (b)
13. your recommendation
14. your recommendation
15. yes, fix them

Other notes:

A. If we hide absolute file paths in the RPC, should we make it a permission
scope to allow clients to still see the absolute file paths? There might
be valid use-cases where RPC clients will need absolute file access. But on
the other hand, I don't want to make things unnecessary complicated. Any
opinion?

B. Somehow I don't like the file format of the new workspace settings. It is
not generic enough. I want a generic, backward/forward-compatible format (as
far as reasonable), means that scopes should be stored as plain strings. And
projects/libraries as a generic list of file paths? Maybe we don't even
need to distinguish between libraries and projects? E.g. something like that:

```
(rpc_clients
 (client "<pubkey>"
  (name "<name>")
  (scope "library:write" deny)
  (scope "project:read" allow)
  (scope "project:order" ask)
  (path "projects/blinky" (read allow))
  (path "libraries/local/MyParts.lplib" (write allow))
  (path "libraries/local/Confidential.lplib" (read deny) (write deny))
 )
)
```

(just an idea - feel free to make improvements)

C. Try to keep things as simple as possible for now, with the ability to extend
it some day later. For example, I think at the moment it is fine if the access
prompt in the UI always shows a popup where the user can choose the permissions,
independent of what permissions the client actually requires. Also, maybe
we don't need a permission system baked into the yml (with a generic checker)
yet - implementation per method may be good enough. But if the generic system
is actually simpler / less code, that's good.

Incorporate these comments and summarize your new design proposal and all
remaining questions. Keep it short and concise (no unnecessary explanations),
but still complete enough to give me a full picture of the new feature.


-------------------------

Answers:
1. yes, folders sounds good.
2. Review... is good.
3. leave it for later.
4. OK.
5. OK.

Comments:

A. I think for the MCP use-case it would be too cumbersome for users to
   add every library/project to the workspace settings manually. We need
   a better solution for that. Maybe later there will be other RPC use-cases
   which require some interactive action (like granting a permission, but
   could also be something else). What about a special RPC notification message,
   e.g. a map entry "interactive: 'Waiting for user confirmation.'"? So clients
   know when a call is blocked by an interactive operation. With this, MCP
   clients can just try to open/write any library/project they want, and the
   server will respond "interactive: '...'" if the permission isn't granted
   yet, and AccessDenied if it was rejected. What do you think?

B. With the above suggestion, workspace settings dialog doesn't need to provide
   a way to add granted paths manually. For now, I think we can just hide the
   per-path permisions in the UI.

C. Drop presents. Just sane default permissions.

D. Add linebreaks to the workspace settings file format: (path "..:" on one
   line, then each (scope ...) on a separate line.

E. Maybe the settings file format could be simplified by using a single
   (path "*") entry for all the default/fallback permissions?

F. No Permissions/get method for now. No access field in ProjectEditor/list for
   now.

Incorporate these comments and summarize your new design proposal and all
remaining questions. Keep it short and concise (no unnecessary explanations),
but still complete enough to give me a full picture of the new feature.

---

1. No, keep "Review..." to avoid the notification spam after an agent starts
   working. Default shall not be "ask" for everything, but something reasonable.
   Allow: *:create, *:read, library:manage, project:order
2. Deny only that call.
3. See 1)
4. I have another idea: Don't add the clients list to the workspace settings,
   that dialog is already too full. Instead, show an icon in the window status
   bar (only if the RPC server is enabled). The icon shall indicate if clients
   are connected or not. If any is connected, it can be clicked to show the
   connected clients (popup like notifications), with some way to modify
   permissions for each client. On any modification, workspace settings are
   updated and saved automatically.
5. Change "interactive:" to be a boolean, and use "message" for the human
   readable message.
6. Don't add any tests to test *every* method. Just single tests to verify
   that the system works.
7. Try to keep the C++ implementation as simple and small as possible. 1100 lines
   sound like a lot.

If everything is clear, do the implementation now. If questions are remaining,
batch them all in a single message now before starting the implementation.
