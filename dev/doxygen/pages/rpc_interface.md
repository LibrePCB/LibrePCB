RPC Interface {#doc_rpc_interface}
==================================

[TOC]

The RPC server allows external tools (e.g. MCP servers, plugins or scripts)
to control a running LibrePCB application. This page describes the transport
protocol of the server - the available commands (data types, error types,
classes with their methods) are documented in @ref doc_rpc_api. Software
architecture and guidelines for **developers** of the RPC interface are
described in @ref doc_rpc_guidelines.

# Transport & Framing {#doc_rpc_interface_transport}

The RPC interface uses TCP as transport layer, with
[MessagePack](https://msgpack.org) as the wire format (self-delimiting,
no length prefix). Although similar to the official
[MessagePack RPC](https://github.com/msgpack-rpc/msgpack-rpc) protocol,
LibrePCB uses a custom RPC protocol which is similar, but not compatible
(see details below).

The RPC server listens on a local TCP socket (`127.0.0.1`) on a port which
is assigned by the operating system (an ephemeral port). Clients discover
the port through the instance file of the application, see
@ref doc_instance_file. Note that if `rpc_port` in the instance file is
`null`, it means that the RPC server is disabled in the workspace settings.

The size of a single message is limited to 32 MiB. If the stream contains
invalid MessagePack or messages larger than the limit, the framing is broken
and the connection is closed without a response. At most 30 connections may
be open at the same time. Further connections are closed immediately, without
any message.

# Messages {#doc_rpc_interface_messages}

The protocol is *bidirectional*: Both sides of a connection can initiate
method calls in exactly the same way, using the same message types. All
messages are MessagePack arrays whose first element is the message type:

| Type | Message      | Direction       | Shape                         |
|------|--------------|-----------------|-------------------------------|
| 0    | Request      | both            | `[0, msgid, method, params]`  |
| 1    | Response     | callee → caller | `[1, msgid, status, payload]` |
| 2    | Notification | callee → caller | `[2, msgid, payload]`         |
| 3    | Cancel       | caller → callee | `[3, msgid]`                  |

The `status` of a response is `0` on success (the payload carries the result
map) or the error code on failure (the payload is then a map carrying the
error `message`, possibly with additional properties; see
@ref doc_rpc_api_errors).

- `msgid` is an unsigned 32-bit integer, unique per connection and
  direction while pending. The special value `0` specifies that the client
  is not interested in any response (or notifications) for that request, so
  the server will not respond to it.
- For every request, exactly one response will be sent (except for `msgid=0`,
  where no response is sent).
- Notifications are only sent while the request is still pending, i.e. before
  its response.
- With `[3, msgid]` the caller may cancel a pending request. Cancellation is
  cooperative: The callee stops its work when it can and responds with a
  [`Cancelled`](@ref doc_rpc_api_errors) error; if the work already completed,
  or cannot be cancelled, the normal result is sent.

Responses may be sent in any order (pipelining): Requests are processed
while previous ones are still being processed.

## Notifications {#doc_rpc_interface_notifications}

While a request is pending, the callee may send notifications (type 2)
to the caller, e.g. to report progress or to stream (partial) result
data. Notifications are only delivered before the response — once the
response (or an error) is sent, no further notifications arrive.

The payload is a map built from the following members (all optional):

| Member     | Type | Description |
|------------|------|-------------|
| `progress` | int (0–100) or float (0.0–100.0) | Progress in percent. It may **decrease** when the callee discovers more work. It is never a completion signal. |
| `step`     | int | The current step of a fixed-step operation, 1-based (e.g. "copied 3 of 10 files"). |
| `steps`    | int | The total number of steps (may grow while the operation runs). |
| `message`  | string | A short, human-readable message line (e.g. "Copying can2usb.lpp…"). |
| `interactive` | bool | Whether the request is currently blocked by a user interaction, e.g. waiting for the user to accept the connection or to allow an operation (see @ref doc_rpc_interface_permissions). Clients should tell their user, and should not run into a timeout too early. Set to `false` when the request continues. |
| `result`   | map | Partial result data, see below. |

The members `progress`, `step`, `steps`, `message` and `interactive` are
*state*: The latest value replaces the previous one. The `result` member
carries *result data*: Its layout shall be the same as the documented result
of the method, with any subset of members present (data which is not known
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

The response therefore only carries data which has not been delivered by
notifications yet (a fully streamed response carries `nil`) — data is
never transferred twice. Fragments always arrive in order, before the
response.

**Examples:**

```
# Generic shape
[2, <msgid>, {
    "progress": 42,                     # int: percent
  # "progress": 42.5,                   # …or float — handled the same way
    "step": 3,                          # 1-based: processed the 3rd of 10 steps
    "steps": 10,                        # may grow while the operation runs
    "message": "Copying can2usb.lpp…",  # current operation
    "result": { … },                    # partial result data (see above)
}]

# Streaming parts of the result
[2, 7, { "progress": 10, "message": "Fetching libraries…" }]
[2, 7, { "result": { "libraries": [ {…lib 1…} ] } }]
[2, 7, { "result": { "libraries": [ {…lib 2…} ] } }]
[2, 7, { "result": { "count": 5 } }]     # scalars may be refined later
[2, 7, { "result": { "count": 9 } }]

# Completion: the response carries only the remainder
[1, 7, 0, { "libraries": [ {…lib 3…} ] }]
# → rolling result = {"libraries": [{…1…}, {…2…}, {…3…}], "count": 9}

# Fully streamed response (nothing left to deliver)
[1, 7, 0, nil]
```

## Params & Results {#doc_rpc_interface_params}

The `params` of a request are a map (or nil, which means an empty map):
The arguments are passed as named fields. Non-static methods additionally
receive their receiver handle in the reserved key `"obj"`.

The result of a command is always a map (empty if the command returns
nothing): The fields are documented per command in the reference. Structs are
transferred as such maps (with the documented fields).

# Value Domain {#doc_rpc_interface_value_domain}

All values crossing the wire are built from the following MessagePack
types:

| Wire type | Notes |
|-----------|-------|
| `nil`     | |
| `bool`    | |
| `int`     | i64, or u64 for values above `i64::MAX` |
| `float`   | f64 |
| `string`  | UTF-8 |
| `binary`  | Raw bytes (e.g. images) — *not* base64 encoded |
| `array`   | |
| `map`     | String keys only |

MessagePack extension types are *not* used (so far).

LibrePCB's domain types are mapped onto these primitive types with fixed
conventions. The exact type and unit of every field is documented in the
[API specification](@ref doc_rpc_api); the conventions are:

| Domain type  | Wire representation |
|--------------|---------------------|
| `Length`     | `int`, nanometers (1 mm = 10⁶ nm). |
| `Angle`      | `int`, microdegrees (1° = 10⁶ µdeg). |
| `Point`      | `array`: `[<Length>, <Length>]` — x, y in nanometers. |
| `Vertex`     | `array`: `[<Length>, <Length>, <Angle>]` — x, y in nanometers, angle in microdegrees. |
| `Ratio`      | `int`, parts per million (100 % = 10⁶ ppm). |
| `Uuid`       | `string`, 36 characters, lowercase hexadecimal with hyphens (RFC 4122). |
| `Version`    | `string`, e.g. `1.2.3`. |
| Enums        | `string`, carrying the lower_snake_case wire value listed in the API specification (unknown values are rejected). |

## Object Handles {#doc_rpc_interface_handles}

Object handles are **opaque values**: Clients obtain them from responses
(embedded under the reserved key `"obj"` in maps which represent objects)
and must pass them back unchanged where a receiver handle is required.
Clients must not make any assumptions about the type or value of handles
— the server may use any MessagePack type to represent an object, and the
representation may change from command to command and from app version to
app version. In the specification, handles have the special type `handle`.

A handle is valid as long as the referenced object exists and the RPC
server keeps running: It survives renames, moves and UUID changes of the
object, but it becomes invalid when the object is deleted, and a server
restart invalidates all handles (re-discover objects after reconnecting).

# Permissions {#doc_rpc_interface_permissions}

Every accepted client has its own permissions, chosen by the user when
accepting the client and editable at any time. They are stored in the
workspace settings. The server checks them before a method modifies or returns anything (see the `permissions` of each method in the @ref doc_rpc_api for the
minimum it requires).

A permission is a *scope* with a *level*, written as `<scope>:<level>`
(e.g. `project:write`). The levels are ordered (`none` < `read` < `write`
< `admin`), each level includes all lower levels. The scopes and what
each level allows are listed in @ref doc_rpc_api_permission_scopes.

Each client has a level per scope (by default `read`), optionally raised
for specific directories (e.g. a project or library directory).

If a request needs a higher level than the client has:

- If the client is not allowed to request permissions on demand
  (`permissions_on_demand=false`), the request is answered with
  [AccessDenied](@ref doc_rpc_api_errors).
- Otherwise the user is asked to allow it, and the request is pending
  meanwhile (reported with an `interactive` notification).
- An approval for a directory is stored persistently (for that directory
  only), an approval for a whole scope is valid until the client
  disconnects (i.e. until its last connection is closed).
- A denial is answered with [AccessDenied](@ref doc_rpc_api_errors), and is
  valid until the client disconnects: Requests which need the same (or a
  higher) level for the same directory are denied without asking the user
  again.

Creating a project or library is allowed with the `write` level for the
new directory. With only the `read` level, the `admin` level for the new
directory is requested from the user. In both cases, the client gets the
`admin` level for the created project or library persistently. Library
elements are not covered by this rule, their library's permissions
apply.

# Handshake {#doc_rpc_interface_handshake}

The first message of a connection must be an
[`initialize`](@ref doc_rpc_api_method_initialize) request, followed by an
[`authenticate`](@ref doc_rpc_api_method_authenticate) request. Any other
request (except [`ping`](@ref doc_rpc_api_method_ping)) is answered with
an error response.

## Version Negotiation {#doc_rpc_interface_negotiation}

The client passes the highest protocol version it supports in the `protocol`
argument (a non-negative integer). The server replies with the *negotiated
version*, which the client's requested version bound to the server's supported
protocol version range (`server_min <= client_request <= server_max`). The
whole connection then speaks the negotiated protocol version.

*Note: The server (i.e. LibrePCB) always responds with a negotiated protocol
version within its supported range, even if it is newer or older than what
the client requested. It is the client's responsibility to close the connection
if it doesn't support the negotiated protocol version.*

## Client Verification {#doc_rpc_interface_client_verification}

The `initialize` response carries a fresh `nonce`, used for client verification.
The client has to build a HMAC-SHA256 proof over the string `librepcb-client:`
followed by that `nonce`, keyed with the instance secret (the 32 bytes decoded
from the hex `secret` in the @ref doc_instance_file), as 64 lowercase hex
characters. That proof has to be sent to the following `authenticate` request
to proof that the client could read the instance file, i.e. that it is a
process of the same user. It is verified before anything else, and an invalid
proof is answered with [`AccessDenied`](@ref doc_rpc_api_errors).

## Server Verification {#doc_rpc_interface_server_verification}

If the client passed a `nonce` to the `authenticate` request, the server proves
its identity with the `proof` member of the result: The HMAC-SHA256 over
the string `librepcb-server:` followed by the client's `nonce`, keyed with
the instance secret (64 lowercase hex characters). Clients shall verify it
before trusting anything received from the server - whether the result, an error, or notifications. Therefore, the server may send the proof immediately in a
dedicated notification message (`{"result": {"proof": "..."}}`, see
@ref doc_rpc_interface_notifications) in case the user has to approve the
connection request.

## Authentication for External Applications

External clients read the instance file of the application and pass:

- `pubkey`: The client's Ed25519 public key (64 hex characters).
- `signature`:  The Ed25519 signature (128 hex characters) over the `nonce`
  from the `initialize` response.
- `proof`: The client proof, i.e. the HMAC-SHA256 as explained in
  @ref doc_rpc_interface_client_verification.
- `nonce`: A fresh random challenge of the client (32 to 256 characters, at
  least 128 bits of randomness, e.g. 64 hex characters) for the server
  verification as explained in @ref doc_rpc_interface_server_verification.

If the user has accepted the provided pubkey before, the connection is
authenticated silently. If the pubkey is unknown, the application asks
the user whether to accept the client, and the user chooses its permissions
(see @ref doc_rpc_interface_permissions). Meanwhile, the request is pending
and reports this with an `interactive` notification (see
@ref doc_rpc_interface_notifications). On acceptance, the pubkey is remembered
in the workspace settings, the request reports the continuation with another
`interactive` notification, and the connection is authenticated. On denial,
the request is answered with [`AccessDenied`](@ref doc_rpc_api_errors).

## Authentication for Spawned Processes (Plugins)

Plugins started by the application itself simply pass the `token` they
received out-of-band (e.g. by an environment variable). The application issued that token itself, so no instance file and no user interaction is needed. This path requires no cryptography at all in the client.

# Security Considerations {#doc_rpc_interface_security}

- Only processes of the same user can read the instance secret (see
  @ref doc_instance_file), so only those can authenticate. Especially
  processes of other users cannot even trigger a connection request in
  the application (which a careless user might accept).
- A process of another user which binds the RPC port of a crashed (or
  just exited) instance cannot impersonate it, since it does not know
  the secret: The client detects that by the missing (or invalid) proof
  of the server.
