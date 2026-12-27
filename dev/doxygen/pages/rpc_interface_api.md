RPC Interface API {#doc_rpc_api}
================================

[TOC]

This reference documents the data types, error codes and commands (methods)
which the RPC server offers. It is generated from the specification files in
`rpc/api/`. The transport protocol (framing, handshake, conventions) is
described in @ref doc_rpc_interface.

# Error Codes {#doc_rpc_api_errors}

<table>
  <tr>
    <th>Code
    <th>Type
    <th>Message
    <th>Description
  <tr>
    <td>10
    <td>`InvalidMessage`
    <td>Message decoding failed
    <td>The received message could not be decoded (invalid MessagePack or a
        truncated value), so the stream framing is broken and the connection is
        closed without a response.
  <tr>
    <td>11
    <td>`MessageTooLarge`
    <td>Message too large
    <td>The received message exceeded the maximum allowed size, so the
        connection is closed without a response.
  <tr>
    <td>20
    <td>`InvalidRequest`
    <td>Invalid request
    <td>The request doesn't conform to the message envelope.
  <tr>
    <td>30
    <td>`Unauthenticated`
    <td>Connection is not authenticated
    <td>A request other than `initialize` or `authenticate` was sent on a
        connection which is not authenticated yet.
  <tr>
    <td>31
    <td>`MethodNotFound`
    <td>Method not found
    <td>The method was not found, e.g. because it was added in a newer
        application version than the running one, or the method has been removed
        from the application and is no longer available.
  <tr>
    <td>33
    <td>`AccessDenied`
    <td>Access denied
    <td>The authentication failed (e.g. because the provided proof or token was
        invalid, or the connection request was denied by the user), or the
        client lacks a permission for the requested operation (not granted to
        the client, or denied by the user). In the latter case, the error has
        the additional properties `scope` (the missing permission, e.g.
        "project:write") and `path` (the affected project or library, relative
        to the workspace if located in it; "*" for the whole scope). Do not
        retry the operation without asking the user to grant the permission.
  <tr>
    <td>39
    <td>`InternalError`
    <td>Internal error
    <td>An unexpected internal error occurred. This is a bug in LibrePCB, please
        open an issue on GitHub.
  <tr>
    <td>40
    <td>`InvalidArgs`
    <td>Invalid method arguments
    <td>The method arguments are invalid, e.g. wrong value types, missing
        required arguments, invalid values, or unknown enum values.
  <tr>
    <td>41
    <td>`InvalidHandle`
    <td>Invalid object handle
    <td>The provided object handle is invalid or has expired (e.g. object was
        deleted in the mean time). For example, this error is returned when
        accessing a project after it has been closed.
  <tr>
    <td>50
    <td>`UnexpectedState`
    <td>Unexpected state
    <td>The command is not valid for the current state of the application. Check
        which preconditions need to be met for executing this command.
  <tr>
    <td>99
    <td>`Cancelled`
    <td>Request cancelled
    <td>The request was cancelled by the client and the command stopped its
        work.
  <tr>
    <td>100
    <td>`CommandFailed`
    <td>Command failed
    <td>The command execution failed in an unspecified way, i.e. none of the
        specific error codes fit. The message contains details about the
        failure.
</table>

---

# Permissions {#doc_rpc_api_permission_scopes}

Every method requires permissions of the form `<scope>:<level>` (see
@ref doc_rpc_interface_permissions). The levels are ordered, each level includes
all lower levels:

<table>
  <tr>
    <th>Level
    <th>Description
  <tr>
    <td>`none`
    <td>No access at all.
  <tr>
    <td>`read`
    <td>Read access, without modifying anything.
  <tr>
    <td>`write`
    <td>Create and modify things (includes `read`).
  <tr>
    <td>`admin`
    <td>Irreversible operations, e.g. deleting things (includes `write`).
</table>

The scopes, with the directory the permissions are granted for and the
operations covered by each level:

<table>
  <tr>
    <th>Scope
    <th>Directory
    <th>`read`
    <th>`write`
    <th>`admin`
  <tr>
    <td>`project` (Projects)
    <td>The project directory.
    <td>Open projects, read their content, render them, run checks, query part
        information.
    <td>Create, modify and save projects, undo/redo, run output jobs, order
        PCBs, close projects with unsaved changes.
    <td>Delete projects, discard auto-save backups when opening projects.
  <tr>
    <td>`library` (Libraries)
    <td>The library directory (the permissions apply to all elements of the
        library). Only libraries in the workspace's libraries directory are
        accessible, and only local libraries can be modified.
    <td>Read installed libraries and their elements, query the workspace library
        database.
    <td>Create local libraries, create and modify their elements.
    <td>Delete library elements and libraries.
  <tr>
    <td>`remote_library` (Remote Libraries)
    <td>None (the permissions always apply to all remote libraries).
    <td>List the libraries available online.
    <td>Install and update remote libraries, and uninstall libraries which are
        still available online.
    <td>Uninstall libraries which are not available online (anymore).
</table>

---

# Data Types {#doc_rpc_api_types}


# Commands {#doc_rpc_api_commands}

## Protocol-Level Methods {#doc_rpc_api_class_protocol_methods}

Protocol-level methods, e.g. authentication.

### initialize {#doc_rpc_api_method_initialize}

Handshake and protocol version negotiation. The first message of a connection
must be this request. Afterwards, call `authenticate`.

**Permissions:** `none`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`protocol`
    <td>`int`
    <td>The highest protocol version supported by the client. See the transport
        protocol documentation for the negotiation mechanism.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`protocol`
    <td>`int`
    <td>The negotiated protocol version of this connection.
  <tr>
    <td>`nonce`
    <td>`string`
    <td>A fresh random challenge for this connection: The subsequent
        `authenticate` request proves the identity of the client over it (see
        the `proof` and `signature` arguments).
</table>

---

### authenticate {#doc_rpc_api_method_authenticate}

Authenticate the connection and optionally verify the server's identity. Must be
called after `initialize`, before any other request. To authenticate, either a
`token`, or `pubkey` + `signature` + `proof` shall be passed.

**Permissions:** `none`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`name`
    <td>`string`
    <td>An arbitrary name identifying the client application. Must be short and
        consisting only of printable characters, otherwise LibrePCB will
        truncate and/or sanitize it silently.
  <tr>
    <td>`token`
    <td>`string?`
    <td>The token received out-of-band from the application which spawned this
        process. If provided, `pubkey`, `signature` and `proof` are not needed.
        Reserved for the future: LibrePCB does not spawn processes yet, so any
        token is currently rejected.
  <tr>
    <td>`pubkey`
    <td>`string?`
    <td>The Ed25519 public key of an external client, as 64 hex characters. If
        provided, `signature` and `proof` are mandatory.
  <tr>
    <td>`signature`
    <td>`string?`
    <td>The Ed25519 signature (128 hex characters) over the string
        `librepcb-rpc-auth:` followed by the `nonce` from the `initialize`
        response, proving possession of the private key belonging to `pubkey`.
  <tr>
    <td>`proof`
    <td>`string?`
    <td>The instance proof of the client: HMAC-SHA256 (64 lowercase hex
        characters) over the string `librepcb-rpc-client:` followed by the
        `nonce` from the `initialize` response, keyed with the instance secret
        (the decoded `secret` of the instance file). Mandatory for
        authenticating with `pubkey`.
  <tr>
    <td>`nonce`
    <td>`string?`
    <td>A fresh random challenge of the client (32 to 256 characters, at least
        128 bits of randomness, e.g. 64 hex characters). If provided, the server
        proves its identity with the `proof` member in the result.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`server`
    <td>`string`
    <td>Always "LibrePCB".
  <tr>
    <td>`version`
    <td>`string`
    <td>The application version (e.g. "1.2.3-rc4").
  <tr>
    <td>`session`
    <td>`string`
    <td>A random string identifying the running application process (changes on
        every application restart), allowing to detect application restarts.
        Identical to the `session` of the instance file.
  <tr>
    <td>`proof`
    <td>`string?`
    <td>The instance proof of the server (only if the client provided a
        `nonce`): HMAC-SHA256 (64 lowercase hex characters) over the string
        `librepcb-rpc-server:` followed by the client's `nonce`, keyed with the
        instance secret. Clients must verify it before trusting anything else
        received from the server. Note that it is delivered in advance by a
        notification (as partial result, before the user might be asked for
        confirmation), not by the response itself.
</table>

---

### ping {#doc_rpc_api_method_ping}

A request which is answered with an empty result by the server. Useful to test a
client connection.

**Permissions:** `none`

**Since:** 2.2.0

**Params:** None

**Result:** Empty map

---

# Unstable Commands {#doc_rpc_api_unstable_commands}

@warning The following classes are *unstable*: they may change or be removed
in any minor release (see @ref doc_rpc_interface_stability). Their wire names
are prefixed by `~`.

