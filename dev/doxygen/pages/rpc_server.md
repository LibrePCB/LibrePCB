RPC Server API {#doc_rpc_api}
===============

[TOC]

The RPC server allows external tools (e.g. MCP servers, plugins or
scripting libraries) to control a running LibrePCB application. This page
describes the transport protocol of the server; the available commands
(data types, error types, classes with their methods) are documented in
\subpage doc_rpc_api_reference. Guidelines for **developers** of the RPC
interface (payload conventions, object handle handling, ...) are
described in \subpage doc_rpc_guidelines. The MCP server for AI agents,
which is a client of this server, is described in \subpage doc_mcp_server.

The reference is generated from the specification files in `rpc/api/`,
the single source of truth of the API.

> Note: This page is about controlling a *running* LibrePCB application.
> For the *online* REST API used to fetch libraries, see @ref
> doc_server_api.

Architecture {#doc_rpc_api_architecture}
------------

The RPC server is the single entry point for all external tools: MCP
servers, plugins and scripting libraries are just clients of it. It
consists of two layers:

- The **protocol layer** (`libs/librepcb/rust-core/src/rpc_server/`),
  written in pure Rust without any dependency to Qt or the C++ part of
  LibrePCB: It handles the connections, the framing and the message
  envelope, and it enforces the protocol invariants (e.g. exactly one
  response per request). Except for the authentication state, it knows
  nothing about the methods; the `params` are opaque to it.
- The **application layer** (`libs/librepcb/editor/rpc/`), written in
  C++: It implements the handshake, the authentication, the permissions
  and the commands. Each request is executed on the GUI thread, so the
  commands can safely access the application state. Long-running
  commands are executed asynchronously, so further requests are processed
  in the meantime.

Both layers are connected through an FFI
(`libs/librepcb/rust-core/src/ffi/rpc_server_ffi.rs`), which converts the
`params` and payloads between MessagePack values and `QVariant` trees.
Values outside the value domain (see @ref doc_rpc_api_value_domain) are
rejected there.

Transport & Framing {#doc_rpc_api_transport}
-------------------

The RPC server listens on a local TCP socket (`127.0.0.1`) on a port which
is assigned by the operating system (an ephemeral port). Clients discover
the port through the instance file of the application, see
@ref doc_rpc_api_discovery. There is no fixed default port, so no other
process can squat it to impersonate the application.
The wire format is [MessagePack](https://msgpack.org), decoded directly from
the stream (self-delimiting, like the official MessagePack-RPC protocol,
no length prefix). A decoder which blocks mid-value until more bytes
arrive never re-parses partial data. The size of a single message is
limited to 32 MiB (enforced mid-parse). If the stream contains invalid
MessagePack, the framing is broken and the connection is closed without a
response.

At most 30 connections may be open at the same time (which comfortably
exceeds the number of clients the application is intended to serve).
Further connections are closed immediately, without any message.

Endpoint Discovery {#doc_rpc_api_discovery}
------------------

Every running LibrePCB application announces itself with an *instance
file* in a per-user directory (the `DISPLAY`/`SSH_AUTH_SOCK` pattern,
or like the connection files of Jupyter). It is written whether the RPC
server is enabled or not, so it also allows to detect running instances
with disabled RPC server.

**Directory:** The application writes its instance file to the first
location of the following table which applies to it. Clients shall scan
*all* candidate directories of their platform, since the application might
run in a sandbox:

| Platform                       | Directory |
|--------------------------------|-----------|
| Linux, *BSD, Solaris etc.      | `$XDG_RUNTIME_DIR/LibrePCB/instances/`, or (if `XDG_RUNTIME_DIR` is not set) `${TMPDIR:-/tmp}/runtime-$USER/LibrePCB/instances/` (the fallback of Qt) |
| Flatpak (as seen by the host)  | `$XDG_RUNTIME_DIR/app/org.librepcb.LibrePCB/LibrePCB/instances/` |
| Snap (as seen by the host)     | `$XDG_RUNTIME_DIR/snap.librepcb/LibrePCB/instances/` |
| macOS                          | `$TMPDIR/LibrePCB/instances/` (a per-user directory) |
| Windows                        | `%TEMP%\LibrePCB\instances\` (a per-user directory) |

The directory is created with permissions 0700 and the files with 0600 (on
Unix), i.e. only the current user can access them.

**Files:** Every instance creates two files named after its session UUID:

- `<session>.json`: The content (see below). It is replaced atomically
  (temporary file + rename) whenever it changes, so clients never read a
  partially written file. On Windows, keep the file open only briefly
  (the application cannot replace it while it is open).
- `<session>.json.lock`: An empty file which is locked by the application as
  long as it is running (`flock()` on Unix, `LockFileEx()` on Windows).
  The operating system releases the lock when the process terminates,
  even if it crashed. So if a client *can* acquire the lock (e.g.
  `fcntl.flock(fd, LOCK_EX | LOCK_NB)` in Python), the instance file is
  stale and must be ignored. Clients must release the lock again
  immediately and must not delete any files (stale files are cleaned up
  by the next application instance).

**Content:** A JSON object with the following members (clients shall
ignore unknown members):

~~~{.json}
{
  "version": "2.1.0",
  "pid": 4711,
  "session": "783ea436-b2bc-4a1e-95a1-d5600c4a26d6",
  "workspace": "/home/user/LibrePCB-Workspace",
  "rpc_port": 41235,
  "secret": "<64 hex characters>"
}
~~~

| Member      | Description |
|-------------|-------------|
| `version`   | The application version. |
| `pid`       | The process ID — informational only: Within a sandbox (e.g. Flatpak) it is the PID in the sandbox's PID namespace. |
| `session`   | The session UUID of the process (also returned by `authenticate`). |
| `workspace` | The path to the opened workspace (with forward slashes), e.g. to choose between several instances. |
| `rpc_port`  | The TCP port of the RPC server, or `null` if the RPC server is disabled. |
| `secret`    | The instance secret: 32 random bytes, hex encoded. It is never transmitted over the RPC connection, but used to prove the identity of both sides (see @ref doc_rpc_api_handshake). |

**Lifetime:** The instance file is created when the application has opened
the workspace, updated whenever the RPC server is started or stopped (the
`rpc_port` is set to `null` *before* the server stops), and removed when
the application exits.

**Client algorithm:**

1. Scan the candidate directories for `*.json` files.
2. Skip stale files (the lock can be acquired) and files with `rpc_port`
   being `null`.
3. If several instances remain, choose one (e.g. the one with the matching
   `workspace`, or the most recently started one: the modification time of
   the lock file, which is never rewritten). Clients may allow to select
   an instance by its session UUID with the environment variable
   `LIBREPCB_INSTANCE`.
4. Connect to `127.0.0.1:<rpc_port>` and authenticate with the instance
   secret (see @ref doc_rpc_api_handshake), which also verifies that the
   server is really the application which wrote the instance file.

**Security considerations:**

- Only processes of the same user (and the administrator) can read the
  instance file, so only those can authenticate with the instance
  secret. Especially processes of other users cannot even trigger a
  connection request in the application (which a careless user might
  accept).
- A process of another user which binds the RPC port of a crashed (or
  just exited) instance cannot impersonate it, since it does not know
  the secret: The client detects that by the missing (or invalid) proof
  of the server.
- Processes of the same user are trusted anyway (they could read and
  modify any file of the user, including the application's settings).

Handshake {#doc_rpc_api_handshake}
---------

The first message of a connection must be an
[`initialize`](@ref doc_rpc_api_method_initialize) request, followed by an
[`authenticate`](@ref doc_rpc_api_method_authenticate) request. Any other
request (except [`ping`](@ref doc_rpc_api_method_ping)) is answered with
an error response (without being dispatched) and the connection stays
open, but stays unauthenticated.

**Version negotiation:** The client passes the highest protocol version it
supports in the `protocol` argument (a non-negative integer). The server
replies with the *negotiated version*, which the whole connection then
speaks:

> 1. Protocol versions are monotonic integers; every version N is a
>    cumulative superset of all versions < N. Versions may drop features
>    of older versions (then the server still serves them in parallel, see
>    below).
> 2. `initialize` is the mandatory first message and its structure never
>    changes. A missing or unparsable `protocol` argument is answered with
>    [error code 40](@ref doc_rpc_api_errors).
> 3. The negotiated version is `min(client_protocol, server_protocol)`,
>    clamped to the range of versions the server still supports: If the
>    client's offer is below the oldest version still supported, the
>    server responds with that oldest version. The server never rejects
>    on version grounds — a client which cannot speak the negotiated
>    version simply closes the connection.
> 4. All messages on the connection conform to the negotiated version, in
>    both directions. A higher version therefore only means additive,
>    backward-compatible changes *relative to the negotiated version*: A
>    server never emits anything the client's offered version does not
>    cover.

The `initialize` response carries a fresh `nonce` for authenticating.
The verification of the server's identity is part of `authenticate` (see
below), so the frozen handshake stays minimal.

**Authentication** is a separate request, so the handshake stays minimal
and frozen while the authentication flow may evolve:

- **External clients** read the instance file of the application (see
  @ref doc_rpc_api_discovery) and pass:
  - `proof`: The *instance proof* of the client, i.e. the HMAC-SHA256 over
    the string `librepcb-client:` followed by the `nonce` of the
    `initialize` response, keyed with the instance secret (the 32 bytes
    decoded from the hex `secret`), as 64 lowercase hex characters. It
    proves that the client could read the instance file, i.e. that it is
    a process of the same user. It is verified before anything else, and
    an invalid proof is answered with [error code 33]
    (@ref doc_rpc_api_errors) — without asking the user.
  - `pubkey` and `signature`: The client's Ed25519 public key (64 hex
    characters) and its signature (128 hex characters) over the `nonce`.
    If the user has accepted this key before, the connection is
    authenticated silently. If the key is unknown, the application asks
    the user whether to accept the client, and the user chooses its
    permissions (see @ref doc_rpc_api_permissions). Meanwhile, the
    request is pending and reports this with an `interactive`
    notification (see @ref doc_rpc_api_notifications). On acceptance the
    key is remembered (in the workspace settings), the request reports
    the continuation with another `interactive` notification, and the
    connection is authenticated; on denial the request is answered with [error code 33]
    (@ref doc_rpc_api_errors); if the client cancels it, with
    [error code 99](@ref doc_rpc_api_errors). The application stores only
    *public* keys.
  - `nonce`: A fresh random challenge of the client (32 to 256
    characters, at least 128 bits of randomness, e.g. 64 hex characters)
    for the server's proof of identity, see below.
- **Spawned processes** (e.g. plugins started by the application itself)
  simply pass the `token` they received out-of-band (e.g. by an
  environment variable). The application issued that token itself, so no
  instance file and no user interaction is needed (the `proof` is not
  required then). The token is only valid for the lifetime of the
  issuing application instance, and this path requires no cryptography
  at all in the client. *Not implemented yet: No tokens are issued, so
  this argument is currently always rejected.*

**Server verification:** If the client passed a `nonce`, the server proves
its identity with the `proof` member of the result: The HMAC-SHA256 over
the string `librepcb-server:` followed by the client's `nonce`, keyed with
the instance secret (64 lowercase hex characters). The different prefixes
make sure neither proof can be reflected. The server only reveals its
proof after it has verified the client's proof. If the user has to
confirm the connection, the server sends its proof *in advance* as a
result fragment of a notification (`{"result": {"proof": "..."}}`, see
@ref doc_rpc_api_notifications), so the rolling result of the request
always contains it. Clients must verify it before trusting anything
received from the server:

- A notification (e.g. "Waiting for user confirmation") or an error
  response (e.g. access denied) received *before* a valid proof must not
  be trusted: It might come from an impostor (or the client's proof was
  wrong, e.g. due to an outdated instance file). Clients shall not report
  such an error as a denial of the user, but re-discover the instance.
- A successful response without a valid proof (in the response itself or
  received in advance) means the server is not the application which
  wrote the instance file: The client must close the connection.

Connections stay open on all errors; the client closes them.

The `authenticate` success result is a map with application information:

~~~{.msgpack}
[1, 2, 0, {"server": "librepcb", "session":
"783ea436-b2bc-4a1e-95a1-d5600c4a26d6", "version": "2.1.2", "proof":
"<64 hex characters>"}]
~~~

- `server`: Always `"librepcb"`.
- `version`: The application version.
- `session`: A UUID identifying the application *process*: It changes
  whenever the application is restarted, so clients can detect that. It
  is identical to the `session` of the instance file.
- `proof`: The server's proof of identity (see above), unless the client
  did not pass a `nonce`. If the user had to accept the client, it was
  already sent in advance by a notification too.

Clients use `version` together with the per-method `since`
from the specification to determine which methods the server
supports: Methods added after the revision of the client's specification
are unknown to the client (calling them results in
[error code 31](@ref doc_rpc_api_errors)).

Permissions {#doc_rpc_api_permissions}
-----------

Every accepted client has its own permissions, chosen by the user when
accepting the client and editable at any time in the "RPC Clients" popup
of the application's status bar. They are stored in the workspace
settings and can never be changed through the RPC interface itself. The
server checks them before a method modifies or returns anything (see the
`permission` of each method in the @ref doc_rpc_api_reference for the
minimum it requires), so they apply to every
client, no matter how it is implemented. Changes take effect immediately,
also for requests which are waiting for the user.

A permission is a *scope* with a *level*, written as `<scope>:<level>`
(e.g. `project:write`). The levels are ordered (`none` < `read` < `write`
< `admin`), each level includes all lower levels. The scopes and what
each level allows are listed in @ref doc_rpc_api_permission_scopes.

Each client has a level per scope (by default `read`), optionally raised
for single directories (a project or library directory, or any parent
directory of it, with symbolic links resolved): The highest matching
level counts. In the settings file, paths of projects located in the
workspace are stored relative to the workspace directory, paths of
libraries relative to the workspace data directory:

~~~{.lisp}
(rpc_clients
 (client "<public key>"
  (name "LibrePCB MCP Server")
  (permissions_on_demand true)
  (scope project
   (path "*" read)
   (path "projects/blinky" admin)
  )
  (scope library
   (path "*" read)
   (path "libraries/local/My_Library.lplib" write)
  )
  (scope remote_library
   (path "*" read)
  )
 )
)
~~~

If a request needs a higher level than the client has:

- If the client is not allowed to request permissions on demand
  (`permissions_on_demand`, by default allowed), the request is answered
  with [error code 33](@ref doc_rpc_api_errors), with the additional error
  properties `scope` (e.g. `project:write`) and `path` (the directory, or
  `*` for the whole scope).
- Otherwise the user is asked to allow it, and the request is pending
  meanwhile (reported with an `interactive` notification). All requests
  which need the same permission wait for the same decision, and are
  executed in their original order once allowed. Other requests are not
  blocked meanwhile. If the client cancels a waiting request, it is
  answered with [error code 99](@ref doc_rpc_api_errors).
- An approval for a directory is stored persistently (for that directory
  only), an approval for a whole scope is valid until the client
  disconnects (i.e. until its last connection is closed).
- A denial is answered with error code 33, and is valid until the client
  disconnects: Requests which need the same (or a higher) level for the
  same directory are denied without asking the user again.

Creating a project or library is allowed with the `write` level for the
new directory. With only the `read` level, the `admin` level for the new
directory is requested from the user. In both cases, the client gets the
`admin` level for the created project or library persistently. Library
elements are not covered by this rule, their library's permissions
apply.

Methods which take file paths only accept paths within the workspace's
libraries directory for libraries, and project files (`*.lpp`, `*.lppz`)
anywhere for projects, so the permissions cannot be bypassed by writing
other files. File paths in responses are relative to the workspace (or a
directory in it), if located in the workspace.

Messages {#doc_rpc_api_messages}
--------

The protocol is *bidirectional*: Both sides of a connection can initiate
method calls in exactly the same way, using the same message types (this
is what will allow e.g. the application to call methods provided by
plugins). Authentication (see above) applies to client-initiated
requests only.

All messages are MessagePack arrays whose first element is the message
type:

| Type | Message      | Direction     | Shape                         |
|------|--------------|---------------|-------------------------------|
| 0    | Request      | both          | `[0, msgid, method, params]`  |
| 1    | Response     | callee→caller | `[1, msgid, status, payload]` |
| 2    | Notification | callee→caller | `[2, msgid, payload]`         |
| 3    | Cancel       | caller→callee | `[3, msgid]`                  |

The `status` of a response is `0` on success (the payload carries the
result map) or the error code on failure (the payload is
then a map carrying the error `message`, possibly with additional
properties; see @ref doc_rpc_api_errors).

- `msgid` is an unsigned 32-bit integer, unique per connection and
  direction while pending (a response always travels in the opposite
  direction of its request, so msgids of requests pending in both
  directions never collide). A request with a msgid which is already
  pending is answered with [error code 20](@ref doc_rpc_api_errors).
  Responses may be sent in any order (pipelining): Requests are processed
  while previous ones are still being processed.
- Exactly one response is sent per request, enforced by the callee. A
  second response (or a response for an unknown or closed connection) is
  silently dropped.
- A notification (type 2, see @ref doc_rpc_api_notifications) is only
  delivered while the request is pending, i.e. before its response.
- With `[3, msgid]` the caller may cancel a pending request (cancelling
  a request which is not pending is ignored).
  Cancellation is cooperative: The callee stops its work when it can and
  responds with a "cancelled" error; if the work already completed, the
  normal result is sent. Either way, exactly one final response arrives.
- Unknown message types are ignored for forward compatibility. The
  application does not send requests to clients yet, so it ignores
  received responses and notifications as well. A request
  which doesn't conform to the envelope (e.g. a non-string method) is
  answered with an error response ([error code 20]
  (@ref doc_rpc_api_errors)), echoed to the request's msgid — or to the
  reserved msgid 0 if no valid msgid could be determined. The connection
  stays open. However, values outside the protocol's value domain result
  in [error code 40](@ref doc_rpc_api_errors).
- A request with msgid 0 is a method call the sender is not interested in
  a response for: It is processed, but never answered — neither with its
  result nor with an error (not even if it doesn't conform to the
  envelope). Consequently, it can neither be cancelled nor does it receive
  notifications.

Value Domain {#doc_rpc_api_value_domain}
------------

All values crossing the wire are built from the following MessagePack
types:

| Wire type | Notes |
|-----------|-------|
| `nil`     | Also used for absent/unknown values (e.g. optional fields without a value). |
| `bool`    | |
| `int`     | i64, or u64 for values above `i64::MAX`. |
| `float`   | f64. |
| `string`  | UTF-8. |
| `binary`  | Raw bytes (e.g. images) — *not* base64 encoded. |
| `array`   | |
| `map`     | String keys only. |

MessagePack extension types are *not* part of the value domain: Sending
one is rejected with [error code 40](@ref doc_rpc_api_errors).

LibrePCB's domain types are mapped onto these primitive types with fixed
conventions. The exact type and unit of every field is documented in the
[API specification](@ref doc_rpc_api_reference); the conventions are:

| Domain type  | Wire representation |
|--------------|---------------------|
| `Length`     | `int`, nanometers (1 mm = 10⁶ nm). |
| `Angle`      | `int`, microdegrees (1° = 10⁶ µdeg). |
| `Point`      | `array` `[<Length>, <Length>]` — x, y in nanometers. |
| `Vertex`     | `array` `[<Length>, <Length>, <Angle>]` — x, y in nanometers, angle in microdegrees (may be 0). |
| `Ratio`      | `int`, parts per million (100 % = 10⁶ ppm). |
| `Uuid`       | `string`, 36 characters, lowercase hexadecimal with hyphens (RFC 4122). Only version 4 (random, DCE variant) UUIDs are valid; any other version is rejected with [error code 40](@ref doc_rpc_api_errors). |
| `Version`    | `string`, as documented per field (e.g. `1.2.3` or `v1`). |
| `FilePath`   | `string`, forward slashes; absolute or workspace-relative as documented per argument. |
| Enums        | `string`, carrying the lower_snake_case wire value listed in the API specification (unknown values are rejected). |

Object handles are opaque values from this domain (currently plain
integers); clients must not make any assumptions about their
representation (see @ref doc_rpc_api_handles).

Notifications {#doc_rpc_api_notifications}
-------------

While a request is pending, the callee may send notifications (type 2)
to the caller, e.g. to report progress or to stream (partial) result
data. Notifications are only delivered before the response — once the
response (or an error) is sent, no further notifications arrive.

The payload is a map built from the following members (all optional):

| Member     | Type | Description |
|------------|------|-------------|
| `progress` | int (0–100) or float (0.0–100.0) | Progress in percent. It may **decrease** when the callee discovers more work — it is never a completion signal. |
| `step`     | int | The current step of a fixed-step operation, 1-based (e.g. "copying the 3rd of 10 files"). |
| `steps`    | int | The total number of steps (may grow while the operation runs). |
| `message`  | string | An optional human-readable message line (e.g. "Copying can2usb.lpp…"). |
| `interactive` | bool | Whether the request is currently blocked by a user interaction, e.g. waiting for the user to accept the connection or to allow an operation (see @ref doc_rpc_api_permissions). Clients should tell their user, and should not run into a timeout too early. Set to `false` when the request continues. |
| `result`   | map | Partial result data, see below. |

The members `progress`, `step`, `steps`, `message` and `interactive` are *state*: The
latest value replaces the previous one. The `result` member carries
*result data*: Its layout shall be the same as the documented result of
the method, with any subset of members present (data which is not known
yet is simply omitted).

Result data is delivered incrementally: The `result` member of every
notification — as well as the response payload, which is not wrapped in
a `result` member — is merged into a *rolling result* on the client
side, with the following rules:

- Members of maps are merged recursively: A fragment may carry any
  subset of the map's members, and those which it does not carry are
  left untouched.
- Arrays are *appended*: A fragment only carries the items which were
  not delivered yet.
- Any other value — including `nil` — simply *overwrites* the
  corresponding member of the rolling result.

A nil fragment (or a nil response payload) merges nothing. There is no
deletion semantics — `nil` is a regular value, so methods may well
return `nil` members. Note the consequences: A scalar or map member can
be refined by overwriting it, but items already delivered in an array
cannot be revised or retracted — a method which may need to revise a
member must not stream that member.

The response therefore only carries data which has not been delivered by
notifications yet (a fully streamed response carries nil) — data is
never transferred twice. Fragments always arrive in order, before the
response. This has an important consequence for simple clients: **If no
`result` fragment was received for a request, the response alone is the
complete result** — a client which is not interested in partial data
can rely on the response of every method which does not stream, and
detects streaming simply by the arrival of a `result` fragment.

~~~{.msgpack}
# ── Generic shape ──────────────────────────────────────────────
[2, <msgid>, {
    "progress": 42,            # int: percent
    # "progress": 42.5,        # …or float — handled the same way
    "step": 3,                 # 1-based: processing the 3rd of 10 steps
    "steps": 10,               # may grow while the operation runs
    "message": "Copying can2usb.lpp…",
    "result": { … },           # partial result data (see above)
}]

# ── Example: streaming parts of the result ─────────────────────
[2, 7, { "progress": 10, "message": "Fetching libraries…" }]
[2, 7, { "result": { "libraries": [ {…lib 1…} ] } }]
[2, 7, { "result": { "libraries": [ {…lib 2…} ] } }]
[2, 7, { "result": { "count": 5 } }]     # scalars may be refined later
[2, 7, { "result": { "count": 9 } }]

# ── Completion: the response carries only the remainder ────────
[1, 7, 0, { "libraries": [ {…lib 3…} ] }]
# → rolling result = {"libraries": [{…1…}, {…2…}, {…3…}], "count": 9}

# ── Fully streamed response (nothing left to deliver) ──────────
[1, 7, 0, nil]
~~~

Params & Results {#doc_rpc_api_params}
----------------

The `params` of a request are a map (or nil, which means an empty map):
The arguments are passed as named fields. Non-static methods
additionally receive their receiver handle in the reserved key `"obj"`
(an argument may never be named `obj`).

The result of a command is always a map (empty if the command returns
nothing): The fields are documented per command in the reference. Structs are transferred as
such maps (with the documented fields), so they never need a separate
representation.

Object Handles {#doc_rpc_api_handles}
--------------

Object handles are **opaque values**: Clients obtain them from responses
(embedded under the reserved key `"obj"` in maps which represent objects)
and must pass them back unchanged where a receiver handle is required.
Clients must not make any assumptions about the type or value of handles
— the server may use any MessagePack type to represent an object, and the
representation may change from command to command and from app version to
app version. In the specification, handles have the special type
`handle`.

A handle is valid as long as the referenced object exists and the RPC
server keeps running: It survives renames, moves and UUID changes of the
object, but it becomes invalid when the object is deleted, and a server
restart invalidates all handles (re-discover objects after
reconnecting). Handle values are never reused.
