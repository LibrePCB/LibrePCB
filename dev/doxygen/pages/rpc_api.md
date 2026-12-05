RPC API Reference {#doc_rpc_api_reference}
==================

[TOC]

This reference documents the commands (data types, error types, classes with their methods and events) which the RPC server offers. It is generated from the specification files in `rpc/api/`, the single source of truth of the API. The transport protocol (framing, handshake, conventions) is described in @ref doc_rpc_api.

> Note: This reference is about controlling a *running* LibrePCB application. For the *online* REST API used to fetch libraries, see @ref doc_server_api.

# Error Types {#doc_rpc_api_errors}

A failed command responds with the error code as the response status; the
response payload is a map with the keys `message` (and possibly additional
properties, listed below). The message is the canonical
message of the error code, optionally followed by an application-specific
detail (separated by a colon). The codes are grouped by category:
Transport errors are never sent (the connection is closed instead),
protocol errors keep the connection open, and command errors are specific
to the executed command.

| Code | Type | Message | Description |
|------|------|---------|-------------|
| 10 | `InvalidMessage` | Message decoding failed | The received message could not be decoded (invalid MessagePack or a truncated value), so the stream framing is broken and the connection is closed without a response. |
| 11 | `MessageTooLarge` | Message too large | The received message exceeded the maximum size of 32 MiB, so the connection is closed without a response. |
| 20 | `InvalidRequest` | Invalid request | The request doesn't conform to the message envelope. |
| 30 | `Unauthenticated` | Connection is not authenticated | A request other than `initialize` or `authenticate` was sent on a connection which is not authenticated yet. |
| 31 | `MethodNotFound` | Method not found | The method was not found, e.g. because it was added in a newer application version than the running one, or the method has been removed from the application and is no longer available. |
| 33 | `AccessDenied` | Access denied | The authentication failed (e.g. because the provided proof or token was invalid, or the connection request was denied by the user), or the client lacks a permission for the requested operation (not granted to the client, or denied by the user). In the latter case, the error has the additional properties `scope` (the missing permission, e.g. "project:write") and `path` (the affected project or library, relative to the workspace if located in it; "*" for the whole scope). Do not retry the operation without asking the user to grant the permission. |
| 39 | `InternalError` | Internal error | An unexpected internal error occurred, e.g. a command handler returned invalid data. This is a bug in LibrePCB, please open an issue on GitHub. |
| 40 | `InvalidArgs` | Invalid method arguments | The method arguments are invalid, e.g. wrong value types, missing required arguments, invalid values, or unknown enum values. |
| 41 | `InvalidHandle` | Invalid object handle | The provided object handle is invalid or has expired (e.g. object was deleted in the mean time). For example, this error is returned when accessing a project after it has been closed. |
| 50 | `UnexpectedState` | Unexpected state | The command is not valid for the current state of the application. Check which preconditions need to be met for executing this command. |
| 99 | `Cancelled` | Request cancelled | The request was cancelled by the client and the command stopped its work when it could. Note that if the work already completed, the normal result is sent instead (exactly one response per request). |
| 100 | `CommandFailed` | Command failed | The command execution failed in an unspecified way, i.e. none of the specific error codes fit. The message contains details about the failure. |

---

# Permissions {#doc_rpc_api_permission_scopes}

Every method requires permissions of the form `<scope>:<level>` (see
@ref doc_rpc_api_permissions). The levels are ordered, each level includes
all lower levels:

| Level | Description |
|-------|-------------|
| `none` | No access at all. |
| `read` | Read access, without modifying anything. |
| `write` | Create and modify things (includes `read`). |
| `admin` | Irreversible operations, e.g. deleting things (includes `write`). |

The scopes, with the directory the permissions are granted for and the
operations covered by each level:

| Scope | Directory | `read` | `write` | `admin` |
|-------|-----------|--------|---------|---------|
| `project` (Projects) | The project directory. | Open projects, read their content, render them, run checks, query part information. | Create, modify and save projects, undo/redo, run output jobs, order PCBs, close projects with unsaved changes. | Discard auto-save backups when opening projects. |
| `library` (Libraries) | The library directory (the permissions apply to all elements of the library). Only libraries in the workspace's libraries directory are accessible, and only local libraries can be modified. | Read installed libraries and their elements, query the workspace library database. | Create local libraries, create and modify their elements. | Delete library elements and libraries. |
| `remote_library` (Remote Libraries) | None (the permissions always apply to all remote libraries). | List the libraries available online. | Install and update remote libraries, and uninstall libraries which are still available online. | Uninstall libraries which are not available online (anymore). |

---

# Data Types {#doc_rpc_api_types}

## Attribute {#doc_rpc_api_type_Attribute}

An attribute.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `name` | `string` | Attribute name (key). |
| `type` | [`AttributeType`](@ref doc_rpc_api_type_AttributeType) | Type of the attribute. |
| `value` | `string` | Value of the attribute. If type is not string, the value has to be a valid number, otherwise it will be rejected. |
| `unit` | `string?` | Unit of the attribute (e.g. "kiloohm"), must be a valid unit of the attribute type. Nil for attributes without unit (e.g. of type string). |

---

## Part {#doc_rpc_api_type_Part}

A manufacturer part (MPN).

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `mpn` | `string` | Manufacturer part number. |
| `manufacturer` | `string` | Manufacturer name. |

---

## RemoteLibrarySummary {#doc_rpc_api_type_RemoteLibrarySummary}

A summary of a remote library.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `uuid` | `uuid` | The remote library UUID. |
| `name` | `string` | The remote library name. |
| `description` | `string` | The remote library description. |
| `path` | `string` | The file path of the library directory, relative to the workspace libraries root folder (or absolute if it is located outside of it). Only meaningful if the library is installed. |
| `installed_version` | `string?` | The installed version, or nil if not installed. |
| `online_version` | `string?` | The latest available version, or nil if unknown. |

---

## LibraryElementEditorSummary {#doc_rpc_api_type_LibraryElementEditorSummary}

A summary of an open library element editor.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque handle of the editor. |
| `type` | [`LibraryElementType`](@ref doc_rpc_api_type_LibraryElementType) | The type of the edited library element (only symbol, package, component or device). |
| `uuid` | `uuid` | The UUID of the library element. |
| `name` | `string` | The (default) name of the library element. |
| `path` | `string` | File path to the library elements directory, relative to the workspace libraries root folder. For new elements, this is the path where it will be saved to. |
| `library` | `string` | File path to the library directory which contains the element, relative to the workspace libraries root folder. |
| `new` | `bool` | Whether the element has never been saved yet. |
| `dirty` | `bool` | Whether the editor has unsaved changes. |
| `writable` | `bool` | Whether the element can be modified (false e.g. for elements of remote libraries). |
| `current` | `bool` | Whether the editor is the currently active tab in its window, i.e. the element the user is currently looking at. |

---

## LibraryElementEditorDetails {#doc_rpc_api_type_LibraryElementEditorDetails}

Details about an open library element editor.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque handle of the editor. |
| `type` | [`LibraryElementType`](@ref doc_rpc_api_type_LibraryElementType) | The type of the edited library element. |
| `uuid` | `uuid` | The UUID of the library element. |
| `name` | `string` | The (default) name of the library element. |
| `path` | `string` | See `LibraryElementEditorSummary`. |
| `library` | `string` | See `LibraryElementEditorSummary`. |
| `new` | `bool` | Whether the element has never been saved yet. |
| `dirty` | `bool` | Whether the editor has unsaved changes. |
| `writable` | `bool` | Whether the element can be modified. |
| `current` | `bool` | Whether the editor is the currently active tab. |
| `content` | `SExpr` | The complete library element in its current state (including unsaved modifications), as it would be written to its main file (e.g. `package.lp`). It contains all metadata and all items with their UUIDs, which are needed for `edit`. |

---

## DevicePadSignal {#doc_rpc_api_type_DevicePadSignal}

The assignment of a package pad to a component signal.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `pad` | `uuid` | UUID of the package pad. |
| `signal` | `uuid?` | UUID of the component signal, or nil if the pad is not connected to any signal. |

---

## ProjectEditorSummary {#doc_rpc_api_type_ProjectEditorSummary}

A summary of an open project.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque handle of the project (to be passed back in the "obj" key of requests targeting this project). |
| `name` | `string` | The project name. |
| `author` | `string` | The project author. |
| `version` | `string` | The project version. |
| `path` | `string` | The file path of the project file. If the project is located within the workspace projects folder, a relative path is returned, otherwise an absolute path. |
| `dirty` | `bool` | Whether the project has unsaved changes (i.e. its undo stack is not clean, or any manual, untracked changes have been made). |
| `current` | `bool` | Whether the project is the currently active project in the current window, i.e. the project the user is currently looking at. |

---

## ProjectEditorDetails {#doc_rpc_api_type_ProjectEditorDetails}

Details about an open project.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque handle of the project. |
| `uuid` | `uuid` | The project UUID. |
| `name` | `string` | The project name. |
| `author` | `string` | The project author. |
| `version` | `string` | The project version. |
| `path` | `string` | The absolute path of the project file. |
| `dirty` | `bool` | Whether the project has unsaved changes (i.e. its undo stack is not clean). |
| `attributes` | `array` of [`Attribute`](@ref doc_rpc_api_type_Attribute) | Project attributes. |
| `locale_order` | `array` of `string` | Locale order. |
| `norm_order` | `array` of `string` | Norm order. |
| `sheets` | `array` of [`SchematicEditorSummary`](@ref doc_rpc_api_type_SchematicEditorSummary) | All schematic sheets of the project. |
| `boards` | `array` of [`BoardEditorSummary`](@ref doc_rpc_api_type_BoardEditorSummary) | All boards of the project. |

---

## SchematicEditorSummary {#doc_rpc_api_type_SchematicEditorSummary}

A summary of a schematic sheet.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque handle of the schematic (see `SchematicEditor`). |
| `uuid` | `uuid` | The schematic UUID. |
| `name` | `string` | The schematic name. |
| `current` | `bool` | Whether the schematic is the currently active tab in the current window. |

---

## BoardEditorSummary {#doc_rpc_api_type_BoardEditorSummary}

A summary of a board.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque handle of the board (see `BoardEditor`). |
| `uuid` | `uuid` | The board UUID. |
| `name` | `string` | The board name. |
| `current` | `bool` | Whether the board is the currently active (2D) tab in the current window. |

---

## NetSummary {#doc_rpc_api_type_NetSummary}

A summary of a net.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `uuid` | `uuid` | The net UUID. |
| `name` | `string` | The net name. |
| `auto_name` | `bool` | Whether the name was assigned automatically (e.g. "N3"). Nets with an automatic name get renamed when connected to a net label or supply symbol of another name. |

---

## SchematicEditorDetails {#doc_rpc_api_type_SchematicEditorDetails}

Details about a schematic sheet.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque handle of the schematic. |
| `uuid` | `uuid` | The schematic UUID. |
| `name` | `string` | The schematic name. |
| `content` | `SExpr` | The complete schematic in its current state, as it would be written to its `schematic.lp` file (symbols with their positions, net segments with their junctions, lines and labels, polygons and texts). Pin positions are not contained, see `SymbolInstance.list`. |

---

## SymbolPinInstance {#doc_rpc_api_type_SymbolPinInstance}

A pin of a symbol in a schematic.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `uuid` | `uuid` | The UUID of the library symbol pin. |
| `name` | `string` | The name of the library symbol pin, e.g. "1" (only informative, symbol pins of generic symbols are often just numbered). |
| `signal` | `uuid` | The UUID of the component signal which the pin is mapped to. |
| `signal_name` | `string` | The name of the component signal which the pin is mapped to, e.g. "VCC" (unique within the component). |
| `net` | `uuid?` | The UUID of the connected net, or nil if unconnected. |
| `wired` | `bool` | Whether any wire is attached to the pin. |
| `position` | `Point` | The position of the pin's connection point in schematic coordinates. |
| `rotation` | `Angle` | The rotation of the pin in schematic coordinates. |

---

## SymbolInstanceDetails {#doc_rpc_api_type_SymbolInstanceDetails}

Details about a symbol instance.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `uuid` | `uuid` | The symbol instance UUID. |
| `component` | `uuid` | The UUID of the component instance. |
| `gate` | `uuid` | The UUID of the component gate. |
| `name` | `string` | The symbol name (designator plus gate suffix, e.g. "U1A"). |
| `value` | `string` | The component value, in substituted form. |
| `position` | `Point` | The symbol position. |
| `rotation` | `Angle` | The symbol rotation. |
| `mirror` | `bool` | Whether the symbol is mirrored. |
| `pins` | `array` of [`SymbolPinInstance`](@ref doc_rpc_api_type_SymbolPinInstance) | All pins of the symbol. |

---

## BoardEditorDetails {#doc_rpc_api_type_BoardEditorDetails}

Details about a board.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque handle of the board. |
| `uuid` | `uuid` | The board UUID. |
| `name` | `string` | The board name. |
| `content` | `SExpr` | The complete board in its current state, as it would be written to its `board.lp` file (settings, design rules, DRC settings, devices with their placement, net segments with their vias, junctions and traces, planes, zones, polygons including the board outline and cutouts, texts and holes). Pad geometries are not contained, see `get_pads`. |

---

## BoardPadGeometry {#doc_rpc_api_type_BoardPadGeometry}

The geometry of a pad on one layer, in board coordinates.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `layer` | `string` | The layer ID, e.g. "top_cu". |
| `outlines` | `array` of `array` | The outlines of the copper area, each as an array of `Vertex` (closed paths). |
| `holes` | `array` of `array` | The holes of the pad, each as `[<diameter>, <path>]` where `<diameter>` is a `Length` and `<path>` an array of `Vertex` (a single vertex for round holes, more vertices for slots). |

---

## BoardPad {#doc_rpc_api_type_BoardPad}

A pad on a board (of a device or of a net segment).

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `uuid` | `uuid` | The UUID of the pad (the footprint pad UUID for device pads). |
| `device` | `uuid?` | The UUID of the device (i.e. of its component instance), or nil for pads of net segments. |
| `package_pad` | `uuid?` | The UUID of the package pad which the pad belongs to (nil if not connected to a package pad). |
| `name` | `string` | The name of the package pad, e.g. "1" (empty if not connected to a package pad). |
| `signal_name` | `string?` | The name of the component signal which the pad is connected to, or nil if not connected to any signal. |
| `net` | `uuid?` | The UUID of the connected net, or nil if unconnected. |
| `position` | `Point` | The pad position in board coordinates. |
| `rotation` | `Angle` | The pad rotation in board coordinates. |
| `mirror` | `bool` | Whether the pad is mirrored (i.e. on the bottom side). |
| `geometries` | `array` of [`BoardPadGeometry`](@ref doc_rpc_api_type_BoardPadGeometry) | The pad geometry on every layer it exists on. |

---

## BoardAirWire {#doc_rpc_api_type_BoardAirWire}

An unrouted connection (air wire), i.e. two items of the same net which are not connected by copper yet.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `net` | `uuid` | The UUID of the net. |
| `from` | `Point` | Start position. |
| `to` | `Point` | End position. |

---

## DeviceInstanceDetails {#doc_rpc_api_type_DeviceInstanceDetails}

Details about a device on a board.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `component` | `uuid` | The UUID of the component instance. |
| `device` | `uuid` | The UUID of the library device. |
| `footprint` | `uuid` | The UUID of the package footprint. |
| `position` | `Point` | The device position. |
| `rotation` | `Angle` | The device rotation. |
| `mirror` | `bool` | Whether the device is mirrored (i.e. on the bottom side). |
| `locked` | `bool` | Whether the device is locked. |

---

## UndoStackDetails {#doc_rpc_api_type_UndoStackDetails}

The state of a document's undo stack.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `id` | `any` | An opaque identifier which uniquely identifies the current state. This can be used for example to detect if there were any changes made between two different points in time. |
| `clean` | `bool` | Whether the stack is in the clean state (the state of the last save). |
| `prev` | `string?` | The text of the previously executed command, i.e. the command which will be reverted by `undo()`. If there is no command to undo, this is `nil`. |
| `next` | `string?` | The text of the previously undone command, i.e. the command which will be executed by `redo()`. If there is no command to redo, this is `nil`. |

---

## RuleCheckMessage {#doc_rpc_api_type_RuleCheckMessage}

A rule check message.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The object handle of the message (a hash of its approval), to be passed in the "obj"-like parameters of the `set` method. |
| `severity` | [`RuleCheckSeverity`](@ref doc_rpc_api_type_RuleCheckSeverity) | The severity of the message. |
| `message` | `string` | The human-readable message. |
| `description` | `string?` | An optional, more detailed description of the message, if available. |
| `approved` | `bool` | Whether the message is currently approved. |
| `locations` | `array` of `array` | The locations (areas) the message refers to, each as an array of `Vertex` (closed paths) in the coordinates of the checked schematic, board or library element. May be empty. |

---

## GraphicsExportLayer {#doc_rpc_api_type_GraphicsExportLayer}

A layer (color role) to render.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `name` | `string` | The name of the layer (color role), e.g. "board_copper_top", "board_outlines" or "schematic_symbol_outlines". The available names are listed by `get_layers`. |
| `color` | `string?` | Hex RGB(A) color, e.g. "#FF0000" or "#FF000080". If nil or omitted, the default color of the layer is used. |

---

## GraphicsExportRegion {#doc_rpc_api_type_GraphicsExportRegion}

The area of the scene which an output file represents. The mapping between pixels and scene coordinates is linear: the top left corner of the image (pixel [0, 0]) corresponds to `top_left`, the bottom right corner (pixel [width, height]) to `bottom_right`. Note that scene coordinates have the y-axis pointing up, and if the rendering is flipped, the x-coordinate of `top_left` is greater than the one of `bottom_right`.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `top_left` | `Point` | The scene coordinate of the top left image corner. |
| `bottom_right` | `Point` | The scene coordinate of the bottom right image corner. |

---

## OutputJobSummary {#doc_rpc_api_type_OutputJobSummary}

A summary of an output job.

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `uuid` | `uuid` | The output job UUID. |
| `type` | `string` | The output job type, e.g. "gerber_excellon". |
| `name` | `string` | The output job name. |

---

## AttributeType (Enum) {#doc_rpc_api_type_AttributeType}
| Value | Description |
|-------|-------------|
| `string` |  |
| `resistance` |  |
| `capacitance` |  |
| `inductance` |  |
| `voltage` |  |
| `current` |  |
| `power` |  |
| `frequency` |  |

---
## LibraryElementType (Enum) {#doc_rpc_api_type_LibraryElementType}

The type of a library element.

| Value | Description |
|-------|-------------|
| `library` |  |
| `component_category` |  |
| `package_category` |  |
| `symbol` |  |
| `package` |  |
| `component` |  |
| `device` |  |
| `organization` |  |

---
## PackageAssemblyType (Enum) {#doc_rpc_api_type_PackageAssemblyType}

The assembly type of a package.

| Value | Description |
|-------|-------------|
| `none` | Nothing to mount (i.e. not a package, just a footprint). |
| `tht` | Pure THT package. |
| `smt` | Pure SMT package. |
| `mixed` | Mixed THT/SMT package. |
| `other` | Anything special, e.g. mechanical parts. |

---
## BackupRestoreMode (Enum) {#doc_rpc_api_type_BackupRestoreMode}
| Value | Description |
|-------|-------------|
| `abort` | Do not attempt to open a file which has an auto-save backup. Abort with an error instead. |
| `discard` | Discard the backup, restore and load the last saved state. |
| `restore` | Restore the auto-save backup, if available. |

---
## RuleCheckSeverity (Enum) {#doc_rpc_api_type_RuleCheckSeverity}

The severity of a rule check message.

| Value | Description |
|-------|-------------|
| `hint` |  |
| `warning` |  |
| `error` |  |

---

# Commands {#doc_rpc_api_commands}

All commands below are dispatched to the application and executed on its GUI thread. Method names are `ClassName/method_name` (the protocol-level methods are named without a class prefix). Methods which operate on an object instance declare the receiver handle explicitly as their first parameter `obj` (an opaque handle, see @ref doc_rpc_api_handles).

## Protocol-Level Methods {#doc_rpc_api_class_protocol_methods}

Protocol-level methods, which are not assigned to any other class.

### initialize {#doc_rpc_api_method_initialize}

Handshake and version negotiation. The first message of a connection must be this request, and its structure never changes (see the transport protocol documentation). It does not authenticate the connection — call `authenticate` afterwards.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `protocol` | `int` | The highest protocol version supported by the client, as a non-negative integer (see the transport protocol documentation for the negotiation rules). |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `protocol` | `int` | The negotiated protocol version of this connection. |
| `nonce` | `string` | A fresh random challenge for this connection: The subsequent `authenticate` request proves the identity of the client over it (see the `proof` and `signature` arguments). |


**Permission:** `none`
**Since:** 2.2.0

---

### authenticate {#doc_rpc_api_method_authenticate}

Authenticate the connection (and verify the server's identity). Must be called after `initialize`, before any other request. Two mechanisms are planned: External clients prove that they have read the instance file (`proof`) and possession of an Ed25519 private key whose public key the user has accepted in the application (`pubkey` + `signature`). Unknown keys need to be accepted by the user interactively (who also chooses the permissions of the client, see the `interactive` notification), known keys are accepted silently. Processes spawned by the application itself simply pass the token they received out-of-band (e.g. by an environment variable). The spawned-process mechanism is not implemented yet, i.e. the token argument is currently always rejected. See the transport protocol documentation for details about the instance file, the proofs and the permissions.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `name` | `string` | An arbitrary name identifying the client application. |
| `nonce` | `string?` | A fresh random challenge of the client (32 to 256 characters, at least 128 bits of randomness, e.g. 64 hex characters). If provided, the server proves its identity with the `proof` member of the result. |
| `proof` | `string?` | The instance proof of the client: HMAC-SHA256 (64 lowercase hex characters) over the string `librepcb-client:` followed by the `nonce` from the `initialize` response, keyed with the instance secret (the decoded `secret` of the instance file). Mandatory for authenticating with `pubkey`. |
| `pubkey` | `string?` | The Ed25519 public key of an external client, as 64 hex characters. If provided, `signature` and `proof` are mandatory. |
| `signature` | `string?` | The Ed25519 signature (128 hex characters) over the `nonce` from the `initialize` response, proving possession of the private key belonging to `pubkey`. |
| `token` | `string?` | The token received out-of-band from the application which spawned this process. Only valid for the lifetime of the spawning application instance. Not implemented yet: The argument is currently always rejected. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `server` | `string` | Always "librepcb", so clients can verify the server. |
| `version` | `string` | The application version. |
| `session` | `string` | A UUID identifying the running application process (changes on every application restart). Identical to the `session` of the instance file. |
| `proof` | `string?` | The instance proof of the server (only if the client provided a `nonce`): HMAC-SHA256 (64 lowercase hex characters) over the string `librepcb-server:` followed by the client's `nonce`, keyed with the instance secret. Clients must verify it before trusting anything else received from the server. Note that it may be delivered in advance by a notification (e.g. while the user is asked for confirmation). |


**Permission:** `none`
**Since:** 2.2.0

---

### ping {#doc_rpc_api_method_ping}

A request which is answered with an empty result by the server itself, without any further processing. Useful to test a client connection.

**Params:** None

**Result:** Empty map

**Permission:** `none`
**Since:** 2.2.0

---

## Class WorkspaceDb {#doc_rpc_api_class_WorkspaceDb}

The library database of the currently opened workspace.
IMPORTANT: After the app startup, and after each modification of the local or remote libraries (install/remove/create/edit), call `wait()` before accessing the database again. Otherwise, the database may not reflect the changes yet, i.e. returns outdated information.

### WorkspaceDb/wait {#doc_rpc_api_method_WorkspaceDb_wait}

Wait for the library rescan to complete. If the database is already up-to-date, this method returns immediately. If a scan is currently in progress or scheduled, the method blocks until the scan finished. During the scan, progress notifications will be emitted.

**Params:** None

**Result:** Empty map

**Permission:** `none`
**Since:** 2.2.0

---

### WorkspaceDb/query_sql {#doc_rpc_api_method_WorkspaceDb_query_sql}

Query the SQLite database directly (read-only). To inspect the database scheme, you may use this query: Only queries starting with `SELECT` or `WITH` are allowed.

    SELECT sql FROM sqlite_schema WHERE sql IS NOT NULL

ATTENTION: This is a low-level, unstable method! The SQLite database scheme may change between LibrePCB releases without notice. This method may be removed in future.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `query` | `string` | SQL query. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `rows` | `array` of `map` | Result rows. |


**Permission:** `library:read`
**Since:** 2.2.0

---

### WorkspaceDb/get {#doc_rpc_api_method_WorkspaceDb_get}

Get the content of a specific library element (e.g. to inspect the pins of a symbol or the signals of a component). This accesses not only the database, but also loads the library element from disk. So this is a more heavy operation and may take a few milliseconds up to maybe a second. The data will be cached - any further call on the same library element will be responded from memory, as long as no library rescan was started in the mean time (rescan invalidates the cache). Note that unsaved modifications in open library element editors are not contained (use `LibraryElementEditor.get` instead).

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `type` | [`LibraryElementType`](@ref doc_rpc_api_type_LibraryElementType) | Type of the library element. |
| `path` | `string?` | File path to the library element directory, relative to the workspace libraries root folder (it must be located within). If omitted, the `uuid` argument must be passed instead. |
| `uuid` | `uuid?` | UUID of the library element. If there exist multiple library elements with that UUID, the one with the highest version number will be returned. If omitted, the `path` argument must be passed instead. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `uuid` | `uuid` | UUID of the library element. |
| `version` | `string` | Version of the library element. |
| `name` | `string` | Name of the library element (default locale). |
| `path` | `string` | File path to the library elements directory, relative to the workspace libraries root folder. |
| `content` | `SExpr` | The complete library element, as stored in its main file (e.g. `symbol.lp`). |


**Permission:** `library:read`
**Since:** 2.2.0

---

## Class RemoteLibrary {#doc_rpc_api_class_RemoteLibrary}

Allows to list, install, update and uninstall remote libraries (i.e. the libraries provided by the configured API servers). Remote libraries are identified by their UUID, no object handles are involved.

### RemoteLibrary/list {#doc_rpc_api_method_RemoteLibrary_list}

Fetch all remote libraries. If the application already has the list ready, this method immediately returns all of them. If the list needs to be fetched from the configured servers first, an (empty) notification is sent immediately and the response follows once all libraries are fetched.

**Params:** None

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `libraries` | `array` of [`RemoteLibrarySummary`](@ref doc_rpc_api_type_RemoteLibrarySummary) | All remote libraries, in an unspecified (but stable) order. |


**Permission:** `remote_library:read`
**Since:** 2.2.0

---

### RemoteLibrary/apply {#doc_rpc_api_method_RemoteLibrary_apply}

Install/update or uninstall remote libraries in one batch. Note that dependent libraries will automatically be installed/updated or uninstalled too. This behavior may change in future releases. Any pending selection made by the user in the application's library manager is discarded. If the operation takes some time, an (empty) notification is sent immediately and the response follows once the operation is finished. Permissions: `remote_library:write`, or `remote_library:admin` if any library to be uninstalled (including dependent libraries) is not available online (or the online libraries are not fetched yet).
IMPORTANT: After calling this method, use `WorkspaceDb.wait()` to wait for the library changes to appear in the database!

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `install` | `array` of `uuid` | UUIDs of libraries to install or update (may be empty). Unknown UUIDs are rejected. |
| `uninstall` | `array` of `uuid` | UUIDs of libraries to uninstall (may be empty). A UUID must not be contained in both `install` and `uninstall`. |

**Result:** Empty map

**Permission:** `remote_library:read`
**Since:** 2.2.0

---

### RemoteLibrary/get {#doc_rpc_api_method_RemoteLibrary_get}

Get information about a remote library.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `uuid` | The UUID of the remote library (not an object handle). Unknown UUIDs result in error 41 (invalid handle). |

**Result:** [`RemoteLibrarySummary`](@ref doc_rpc_api_type_RemoteLibrarySummary)

**Permission:** `remote_library:read`
**Since:** 2.2.0

---

## Class PartInformation {#doc_rpc_api_class_PartInformation}

Access to the live parts information (lifecycle status, availability, prices, datasheets, ...) provided by the configured API server. Received information is cached by the application for a few hours, so cached parts can be queried without any limits. However, fetching parts which are not cached yet requests them from the API server, which is rate limited. Thus the number of parts to fetch is limited per call and by a global quota shared by all RPC clients.

### PartInformation/query {#doc_rpc_api_method_PartInformation_query}

Get the information about the given parts. Cached parts are returned immediately. If `fetch` is true, up to 10 parts which are not cached yet are fetched from the API server (limited by the remaining quota); then an (empty) notification is sent immediately and the response follows once the parts are received (or after a timeout). Parts which could not be fetched due to these limits are not scheduled for fetching, they are returned in `skipped`.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `parts` | `array` of [`Part`](@ref doc_rpc_api_type_Part) | The parts to query. MPN and manufacturer must not be empty. Duplicates are ignored. |
| `fetch` | `bool` (default: `false`) | If true, parts which are not cached are fetched from the API server. If false, only cached information is returned. Note that this argument is independent of the `autofetch` workspace setting (it's up to the client to respect that setting). |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `content` | `SExpr` | All available information of the requested parts, as a `(parts (part ...) ...)` node in the format of the parts cache file. Parts without information (not cached and not fetched, or fetching failed) are not contained. A `(results 0)` child means the API server does not know the part. |
| `skipped` | `array` of [`Part`](@ref doc_rpc_api_type_Part) | The requested parts which are not cached and were not fetched due to `fetch` being false, the per-call limit or the quota. |
| `available` | `bool` | Whether the API server is available, i.e. an API endpoint for parts information is configured and (if parts were to be fetched) the service became operational. If false, no parts were fetched (they are not contained in `skipped` either). |
| `autofetch` | `bool` | The workspace setting whether live parts information shall be fetched automatically. If disabled, clients should fetch parts only on explicit user request. |
| `quota_remaining` | `int` | The number of parts which can still be fetched (global rolling window of 24 hours). |


**Permission:** `project:read`
**Since:** 2.2.0

---

## Class Library {#doc_rpc_api_class_Library}

Create local libraries. Existing libraries are listed by `WorkspaceDb.query_sql`, library elements are created and modified with the library element editors (e.g. `SymbolEditor`).

### Library/create {#doc_rpc_api_method_Library_create}

Create a new, empty local library in the workspace (the same way as the "Create Library" tab of the application does). Call `WorkspaceDb.wait()` afterwards before querying the database. Permissions: `library:write` for the new library directory, or `library:admin` (requested from the user) if the client has only `library:read`. Afterwards, the client has `library:admin` permission for the created library.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `name` | `string` | Library name, e.g. "My Parts". |
| `description` | `string` (default: `""`) | Library description. |
| `author` | `string?` | Author, defaults to the user name of the workspace. |
| `version` | `string` (default: `"0.1"`) | Library version. |
| `dependencies` | `array` of `uuid` (default: `[]`) | UUIDs of libraries whose elements are used by this library (e.g. the "LibrePCB Base" library). |
| `directory` | `string?` | Directory name of the new library within `local/` of the workspace libraries directory, must not exist yet. If omitted, it is derived from the name. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `path` | `string` | File path to the created library directory, relative to the workspace libraries root folder (to be passed to e.g. `SymbolEditor.create`). |


**Permission:** `library:write`
**Since:** 2.2.0

---

## Class LibraryElementEditor {#doc_rpc_api_class_LibraryElementEditor}

A library element (symbol, package, component or device) opened in an editor tab of the application. The handle refers to the editor tab: It becomes invalid when the tab is closed (also if closed by the user). Each editor has its own undo stack (see `UndoStack`), and all modifications are done on that stack, visible to the user in the editor.
This class provides the operations common to all library element types. The type-specific operations are provided by `SymbolEditor`, `PackageEditor`, `ComponentEditor` and `DeviceEditor`, which take the same handle.
Modifications fail if the user currently has an active editor tool (e.g. drawing a polygon), or if the library is read-only (e.g. a remote library).

### LibraryElementEditor/list {#doc_rpc_api_method_LibraryElementEditor_list}

List all open library element editors (of all windows), e.g. to find the element the user is currently working on.

**Params:** None

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `editors` | `array` of [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary) | All open library element editors. |


**Permission:** `library:read`
**Since:** 2.2.0

---

### LibraryElementEditor/open {#doc_rpc_api_method_LibraryElementEditor_open}

Open an existing library element in an editor tab. If the element is already open, nothing is changed and the already open editor is returned. Permissions: `library:read` for the library of the element.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `type` | [`LibraryElementType`](@ref doc_rpc_api_type_LibraryElementType) | Type of the library element (only symbol, package, component or device). |
| `path` | `string?` | File path to the library element directory, relative to the workspace libraries root folder (it must be located within). If omitted, the `uuid` argument must be passed instead. |
| `uuid` | `uuid?` | UUID of the library element. If there exist multiple library elements with that UUID, the one with the highest version number is opened. If omitted, the `path` argument must be passed instead. |

**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

**Permission:** `library:read`
**Since:** 2.2.0

---

### LibraryElementEditor/get {#doc_rpc_api_method_LibraryElementEditor_get}

Get the current state of a library element editor.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** [`LibraryElementEditorDetails`](@ref doc_rpc_api_type_LibraryElementEditorDetails)

**Permission:** `library:read`
**Since:** 2.2.0

---

### LibraryElementEditor/save {#doc_rpc_api_method_LibraryElementEditor_save}

Save the library element to disk (into its library). Afterwards, call `WorkspaceDb.wait()` before using the element in projects or other library elements.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

**Permission:** `library:write`
**Since:** 2.2.0

---

### LibraryElementEditor/close {#doc_rpc_api_method_LibraryElementEditor_close}

Close the editor tab. Attention: Unsaved changes are discarded (call `save` first, if desired). New elements which were never saved are lost. Permissions: `library:read`, or `library:write` if there are unsaved changes.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** Empty map

**Permission:** `library:read`
**Since:** 2.2.0

---

## Class SymbolEditor {#doc_rpc_api_class_SymbolEditor}

Create and modify symbols. The handle is a `LibraryElementEditor` handle of a symbol editor. Use `LibraryElementEditor` for opening, reading, saving and closing.

### SymbolEditor/create {#doc_rpc_api_method_SymbolEditor_create}

Create a new symbol and open it in an editor tab. The symbol is empty and not saved yet (it will be saved to the given library by `LibraryElementEditor.save`). Permissions: `library:write` for the target library.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `library` | `string` | File path to the local library directory, relative to the workspace libraries root folder (it must be located within). |
| `name` | `string` | Symbol name. |

**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

**Permission:** `library:write`
**Since:** 2.2.0

---

### SymbolEditor/set {#doc_rpc_api_method_SymbolEditor_set}

Set the metadata of the symbol. Only the passed properties are modified.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `name` | `string` | Name (default locale). |
| `description` | `string` | Description (default locale). |
| `keywords` | `string` | Comma-separated keywords (default locale). |
| `author` | `string` | Author. |
| `version` | `string` | Version, e.g. "0.1". |
| `deprecated` | `bool` | Whether the element is deprecated. |
| `categories` | `array` of `uuid` | UUIDs of the component categories. |

**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

**Permission:** `library:write`
**Since:** 2.2.0

---

### SymbolEditor/edit {#doc_rpc_api_method_SymbolEditor_edit}

Add, update and remove items of the symbol, as one undo command (see "Item editing" in the API conventions). Supported S-expression types: `pin`, `polygon`, `circle` and `text` (exactly as within the `symbol.lp` file, see `LibraryElementEditor.get`). Note that updating an item keeps its UUID; pin UUIDs are referenced by components, so prefer updating pins over replacing them.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `add` | `array` of `SExpr` (default: `[]`) | Items to add. |
| `update` | `array` of `SExpr` (default: `[]`) | Items to replace in place, identified by their UUID. |
| `remove` | `array` of `uuid` (default: `[]`) | UUIDs of items to remove. |

**Result:** Empty map

**Permission:** `library:write`
**Since:** 2.2.0

---

## Class PackageEditor {#doc_rpc_api_class_PackageEditor}

Create and modify packages (with their footprints). The handle is a `LibraryElementEditor` handle of a package editor. Use `LibraryElementEditor` for opening, reading, saving and closing.

### PackageEditor/create {#doc_rpc_api_method_PackageEditor_create}

Create a new package and open it in an editor tab. The package is empty and not saved yet (it will be saved to the given library by `LibraryElementEditor.save`). Permissions: `library:write` for the target library.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `library` | `string` | File path to the local library directory, relative to the workspace libraries root folder (it must be located within). |
| `name` | `string` | Package name. |

**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

**Permission:** `library:write`
**Since:** 2.2.0

---

### PackageEditor/set {#doc_rpc_api_method_PackageEditor_set}

Set the metadata and properties of the package. Only the passed properties are modified.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `name` | `string` | Name (default locale). |
| `description` | `string` | Description (default locale). |
| `keywords` | `string` | Comma-separated keywords (default locale). |
| `author` | `string` | Author. |
| `version` | `string` | Version, e.g. "0.1". |
| `deprecated` | `bool` | Whether the element is deprecated. |
| `categories` | `array` of `uuid` | UUIDs of the package categories. |
| `assembly_type` | [`PackageAssemblyType`](@ref doc_rpc_api_type_PackageAssemblyType) | Assembly type. |
| `min_copper_clearance` | `Length` | Minimum copper clearance of the package pads (0 = none, only the board's design rules apply). |

**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

**Permission:** `library:write`
**Since:** 2.2.0

---

### PackageEditor/edit {#doc_rpc_api_method_PackageEditor_edit}

Add, update and remove items of the package, as one undo command (see "Item editing" in the API conventions). The items are exactly as within the `package.lp` file (see `LibraryElementEditor.get`).
Without `footprint`, the items are package-level items: `pad` (package pads, i.e. the logical pads with their names) and `footprint` (whole footprints including their children; updating a footprint replaces all its children, so prefer footprint-level edits instead).
With `footprint`, the items are children of that footprint: `pad` (footprint pads, i.e. the copper of a package pad), `polygon`, `circle`, `stroke_text`, `zone` (keep-out zones) and `hole` (non-plated holes).
Note that updating an item keeps its UUID; package pad UUIDs are referenced by devices, so prefer updating pads over replacing them.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `footprint` | `uuid?` | UUID of the footprint whose children are modified. If omitted (or nil), package-level items are modified. |
| `add` | `array` of `SExpr` (default: `[]`) | Items to add. |
| `update` | `array` of `SExpr` (default: `[]`) | Items to replace in place, identified by their UUID. |
| `remove` | `array` of `uuid` (default: `[]`) | UUIDs of items to remove. |

**Result:** Empty map

**Permission:** `library:write`
**Since:** 2.2.0

---

## Class ComponentEditor {#doc_rpc_api_class_ComponentEditor}

Create and modify components. The handle is a `LibraryElementEditor` handle of a component editor. Use `LibraryElementEditor` for opening, reading, saving and closing.

### ComponentEditor/create {#doc_rpc_api_method_ComponentEditor_create}

Create a new component and open it in an editor tab. The component is empty and not saved yet (it will be saved to the given library by `LibraryElementEditor.save`). Permissions: `library:write` for the target library.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `library` | `string` | File path to the local library directory, relative to the workspace libraries root folder (it must be located within). |
| `name` | `string` | Component name. |

**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

**Permission:** `library:write`
**Since:** 2.2.0

---

### ComponentEditor/set {#doc_rpc_api_method_ComponentEditor_set}

Set the metadata and properties of the component. Only the passed properties are modified.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `name` | `string` | Name (default locale). |
| `description` | `string` | Description (default locale). |
| `keywords` | `string` | Comma-separated keywords (default locale). |
| `author` | `string` | Author. |
| `version` | `string` | Version, e.g. "0.1". |
| `deprecated` | `bool` | Whether the element is deprecated. |
| `categories` | `array` of `uuid` | UUIDs of the component categories. |
| `schematic_only` | `bool` | Whether the component is schematic-only (e.g. a supply symbol or frame, without package). |
| `default_value` | `string` | Default value, e.g. "{{MPN or DEVICE}}". |
| `prefix` | `string` | Designator prefix, e.g. "U". |
| `attributes` | `array` of [`Attribute`](@ref doc_rpc_api_type_Attribute) | Attributes of the component (replaces all existing attributes). |

**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

**Permission:** `library:write`
**Since:** 2.2.0

---

### ComponentEditor/edit {#doc_rpc_api_method_ComponentEditor_edit}

Add, update and remove items of the component, as one undo command (see "Item editing" in the API conventions). The items are exactly as within the `component.lp` file (see `LibraryElementEditor.get`).
Without `variant`, the items are component-level items: `signal` and `variant` (symbol variants, including their gates; updating a variant replaces all its gates).
With `variant`, the items are `gate` items of that symbol variant (each with its symbol UUID, placement, suffix and the mapping of all symbol pins to component signals). Gates of multi-gate components need distinct suffixes (e.g. "A", "B").
Note that updating an item keeps its UUID; signal UUIDs are referenced by devices and projects, so prefer updating signals over replacing them.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `variant` | `uuid?` | UUID of the symbol variant whose gates are modified. If omitted (or nil), component-level items are modified. |
| `add` | `array` of `SExpr` (default: `[]`) | Items to add. |
| `update` | `array` of `SExpr` (default: `[]`) | Items to replace in place, identified by their UUID. |
| `remove` | `array` of `uuid` (default: `[]`) | UUIDs of items to remove. |

**Result:** Empty map

**Permission:** `library:write`
**Since:** 2.2.0

---

## Class DeviceEditor {#doc_rpc_api_class_DeviceEditor}

Create and modify devices. The handle is a `LibraryElementEditor` handle of a device editor. Use `LibraryElementEditor` for opening, reading, saving and closing. Devices have no `edit` method, since their pads are determined by the package (only their signal assignment is set), and their parts have no UUIDs.

### DeviceEditor/create {#doc_rpc_api_method_DeviceEditor_create}

Create a new device and open it in an editor tab. The device is empty and not saved yet (it will be saved to the given library by `LibraryElementEditor.save`). Permissions: `library:write` for the target library.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `library` | `string` | File path to the local library directory, relative to the workspace libraries root folder (it must be located within). |
| `name` | `string` | Device name. |

**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

**Permission:** `library:write`
**Since:** 2.2.0

---

### DeviceEditor/set {#doc_rpc_api_method_DeviceEditor_set}

Set the metadata and properties of the device. Only the passed properties are modified.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `name` | `string` | Name (default locale). |
| `description` | `string` | Description (default locale). |
| `keywords` | `string` | Comma-separated keywords (default locale). |
| `author` | `string` | Author. |
| `version` | `string` | Version, e.g. "0.1". |
| `deprecated` | `bool` | Whether the element is deprecated. |
| `categories` | `array` of `uuid` | UUIDs of the component categories. |
| `component` | `uuid` | UUID of the component. Changing it unassigns all pads from signals which do not exist in the new component. |
| `package` | `uuid` | UUID of the package. Changing it re-creates the pinout for the pads of the new package (all unassigned). Applied before `pinout`. |
| `pinout` | `array` of [`DevicePadSignal`](@ref doc_rpc_api_type_DevicePadSignal) | Signal assignments of pads to modify (pads not contained are kept as they are). |
| `attributes` | `array` of [`Attribute`](@ref doc_rpc_api_type_Attribute) | Attributes of the device (replaces all existing attributes). |
| `parts` | `array` of `SExpr` | Parts of the device as `part` S-expressions (replaces all existing parts). |

**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

**Permission:** `library:write`
**Since:** 2.2.0

---

## Class ProjectEditor {#doc_rpc_api_class_ProjectEditor}

A project opened in the application.

### ProjectEditor/list {#doc_rpc_api_method_ProjectEditor_list}

List all open projects.

**Params:** None

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `projects` | `array` of [`ProjectEditorSummary`](@ref doc_rpc_api_type_ProjectEditorSummary) | All open projects, in the order of their editor tabs. |


**Permission:** `project:read`
**Since:** 2.2.0

---

### ProjectEditor/create {#doc_rpc_api_method_ProjectEditor_create}

Create a new project and open it. The project contains no schematic and no board yet, use `SchematicEditor.create` and `BoardEditor.create` to add them. Permissions: `project:write` for the new project directory, or `project:admin` (requested from the user) if the client has only `project:read`. Afterwards, the client has `project:admin` permission for the created project.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `path` | `string` | The *.lpp file path, either absolute or relative to the workspace's projects directory. Its directory must not exist yet or must be empty. |
| `name` | `string?` | If provided, the project's name will be set. Otherwise, the file basename will be used as project name. |
| `license` | `string?` | SPDX license identifier of the license to set on the project. Note that only a small set of licenses are supported. If omitted, no `LICENSE.txt` will be added to the project. |

**Result:** [`ProjectEditorSummary`](@ref doc_rpc_api_type_ProjectEditorSummary)

**Permission:** `project:write`
**Since:** 2.2.0

---

### ProjectEditor/open {#doc_rpc_api_method_ProjectEditor_open}

Open a project by file path. If the project is already open, nothing is changed and the summary of the already open project is returned. Permissions: `project:read` for the project, or `project:admin` if `backup` is `discard`.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `path` | `string` | The path of the project file (*.lpp or *.lppz), either absolute or relative to the workspace's projects directory. |
| `backup` | [`BackupRestoreMode`](@ref doc_rpc_api_type_BackupRestoreMode) (default: `abort`) | If the project directory contains an auto-save backup (i.e. the application crashed while the project was open and had unsaved modifications), this flag specifies how to proceed in that case. |

**Result:** [`ProjectEditorSummary`](@ref doc_rpc_api_type_ProjectEditorSummary)

**Permission:** `project:read`
**Since:** 2.2.0

---

### ProjectEditor/get {#doc_rpc_api_method_ProjectEditor_get}

Get details about an open project.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** [`ProjectEditorDetails`](@ref doc_rpc_api_type_ProjectEditorDetails)

**Permission:** `project:read`
**Since:** 2.2.0

---

### ProjectEditor/set {#doc_rpc_api_method_ProjectEditor_set}

Set project metadata and settings.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `name` | `string` | Project name. |
| `author` | `string` | Project author. |
| `version` | `string` | Project version. |
| `attributes` | `array` of [`Attribute`](@ref doc_rpc_api_type_Attribute) | Project attributes. |
| `locale_order` | `array` of `string` | Locale order. |
| `norm_order` | `array` of `string` | Norm order. |

**Result:** [`ProjectEditorDetails`](@ref doc_rpc_api_type_ProjectEditorDetails)

**Permission:** `project:write`
**Since:** 2.2.0

---

### ProjectEditor/save {#doc_rpc_api_method_ProjectEditor_save}

Save project to disk.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** Empty map

**Permission:** `project:write`
**Since:** 2.2.0

---

### ProjectEditor/close {#doc_rpc_api_method_ProjectEditor_close}

Close project. Attention: If there were unsaved changes in the project, they will be discarded. Call `save` first, if desired. Permissions: `project:read`, or `project:write` if there are unsaved changes.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** Empty map

**Permission:** `project:read`
**Since:** 2.2.0

---

### ProjectEditor/get_circuit {#doc_rpc_api_method_ProjectEditor_get_circuit}

Get the circuit of the project, i.e. all component instances (with their designators, values, attributes, assembly options and the nets of their signals) and all nets (with their names). This is the netlist of the project, e.g. to look up designators, pins and nets.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `content` | `SExpr` | The complete circuit in its current state, as it would be written to the `circuit/circuit.lp` file. |


**Permission:** `project:read`
**Since:** 2.2.0

---

### ProjectEditor/get_library_element {#doc_rpc_api_method_ProjectEditor_get_library_element}

Get a library element from the project's own library (the copies of the library elements used by the project, which may differ from the workspace libraries), e.g. to look up the signal names of a component or the courtyard of a package used on a board.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `type` | [`LibraryElementType`](@ref doc_rpc_api_type_LibraryElementType) | Type of the library element (only symbol, package, component or device). |
| `uuid` | `uuid` | UUID of the library element. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `uuid` | `uuid` | UUID of the library element. |
| `version` | `string` | Version of the library element. |
| `name` | `string` | Name of the library element (default locale). |
| `content` | `SExpr` | The complete library element, as stored in its main file within the project (e.g. `library/sym/<uuid>/symbol.lp`). |


**Permission:** `project:read`
**Since:** 2.2.0

---

## Class Net {#doc_rpc_api_class_Net}

Add, modify and remove nets (net signals) of a project. The handle is a `ProjectEditor` handle. Nets are listed by `ProjectEditor.get_circuit`.

### Net/add {#doc_rpc_api_method_Net_add}

Add a new, unconnected net to the project (in the default net class). Nets are connected to pins by adding net segments to schematics (see `SchematicEditor.edit`).

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `name` | `string?` | Net name (e.g. "VCC"), must not exist yet. If omitted, an automatic name is assigned. |

**Result:** [`NetSummary`](@ref doc_rpc_api_type_NetSummary)

**Permission:** `project:write`
**Since:** 2.2.0

---

### Net/set {#doc_rpc_api_method_Net_set}

Rename a net.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `uuid` | `uuid` | The net UUID. |
| `name` | `string?` | The new net name, must not exist yet. Nil to assign an automatic name. |

**Result:** [`NetSummary`](@ref doc_rpc_api_type_NetSummary)

**Permission:** `project:write`
**Since:** 2.2.0

---

### Net/merge {#doc_rpc_api_method_Net_merge}

Merge a net into another net (e.g. before wiring two pins of different nets together). All schematic and board items of the merged net are moved to the target net, then the merged net is removed.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `uuid` | `uuid` | The UUID of the net to merge (which will be removed). |
| `into` | `uuid` | The UUID of the net to merge into (which will be kept). |

**Result:** [`NetSummary`](@ref doc_rpc_api_type_NetSummary)

**Permission:** `project:write`
**Since:** 2.2.0

---

### Net/remove {#doc_rpc_api_method_Net_remove}

Remove a net. Fails if the net is still in use (i.e. connected to any pin or contained in any schematic or board).

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `uuid` | `uuid` | The net UUID. |

**Result:** Empty map

**Permission:** `project:write`
**Since:** 2.2.0

---

## Class ComponentInstance {#doc_rpc_api_class_ComponentInstance}

Modify and remove the component instances (parts) of a project's circuit. The handle is a `ProjectEditor` handle. Component instances are listed by `ProjectEditor.get_circuit` and created by `SymbolInstance.add` (together with their first symbol).

### ComponentInstance/set {#doc_rpc_api_method_ComponentInstance_set}

Set properties of a component instance. Only the passed properties are modified.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `uuid` | `uuid` | The component instance UUID. |
| `name` | `string` | The designator, e.g. "R1". Must be unique in the project. |
| `value` | `string` | The value, e.g. "{{RESISTANCE}}" or "LM358". |
| `attributes` | `array` of [`Attribute`](@ref doc_rpc_api_type_Attribute) | The attributes (replaces all existing attributes). |
| `device` | `uuid?` | Library device UUID of the assembly option (replaces all existing assembly options by a single one). Nil to remove all assembly options (no device chosen). The board device is not changed by this, see `DeviceInstance.set`. |
| `part` | `Part?` | The part of the assembly option (only relevant together with `device`). Nil or omitted for none. |

**Result:** Empty map

**Permission:** `project:write`
**Since:** 2.2.0

---

### ComponentInstance/remove {#doc_rpc_api_method_ComponentInstance_remove}

Remove a component instance from the project, including all its symbols (with the wires attached to their pins) in all schematics and its devices (with the traces attached to their pads) in all boards.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `uuid` | `uuid` | The component instance UUID. |

**Result:** Empty map

**Permission:** `project:write`
**Since:** 2.2.0

---

## Class SchematicEditor {#doc_rpc_api_class_SchematicEditor}

A schematic sheet of an open project. The handles are obtained from `ProjectEditor.get`. A handle becomes invalid when the schematic is removed or the project is closed. All modifications are done on the project's undo stack.

### SchematicEditor/create {#doc_rpc_api_method_SchematicEditor_create}

Create a new schematic sheet, adding it to the project.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `name` | `string` | The schematic name, e.g. "Power Supply". |
| `show` | `bool` (default: `True`) | Open the new schematic in a tab of the current window and switch to it (like the "New Sheet" action does), so the user can watch it. |

**Result:** [`SchematicEditorSummary`](@ref doc_rpc_api_type_SchematicEditorSummary)

**Permission:** `project:write`
**Since:** 2.2.0

---

### SchematicEditor/get {#doc_rpc_api_method_SchematicEditor_get}

Get the content of a schematic.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** [`SchematicEditorDetails`](@ref doc_rpc_api_type_SchematicEditorDetails)

**Permission:** `project:read`
**Since:** 2.2.0

---

### SchematicEditor/remove {#doc_rpc_api_method_SchematicEditor_remove}

Remove the schematic sheet from the project, including all its content. Components whose last symbol is removed are removed from the circuit as well.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** Empty map

**Permission:** `project:write`
**Since:** 2.2.0

---

### SchematicEditor/edit {#doc_rpc_api_method_SchematicEditor_edit}

Add, update and remove items of the schematic, as one undo command (see "Item editing" in the API conventions). The items are exactly as within the `schematic.lp` file (see `get`).
Supported S-expression types for `add`: `netsegment`, `polygon` and `text`. For `update`: `polygon` and `text` (net segments can not be updated in place: to modify one, add the new one with a new UUID and remove the old one in the same call; the new one must connect all pins of the old one, and these pins keep their net and their board traces).
Net segments: Each segment belongs to one existing net (see `Net.add`), and contains junctions, lines and labels. Line ends refer to a junction of the same segment or to a symbol pin (`(symbol <symbol-uuid>) (pin <lib-pin-uuid>)`), which allows to draw any kind of wire, from pin to pin or between many pins. Pins which are not connected to any net yet are connected to the net of the segment automatically. Pins which are connected to another net cause an error (use `Net.merge` first). All lines at a pin must be in the same segment: existing segments (of the same net) with lines at pins of a new segment are merged into the new segment, so wires, labels or supply symbols can be added to already wired pins. All lines of a segment must be connected to each other (this is not checked).
`remove` accepts UUIDs of symbols (the symbol and the wires attached to its pins are removed; the component is removed when its last symbol is removed), net segments, lines, labels and junctions within net segments (remaining wires are split into separate net segments automatically), polygons and texts. Pins which lose their last wire are disconnected from their net, which also removes the board traces attached to the corresponding pads.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `add` | `array` of `SExpr` (default: `[]`) | Items to add. |
| `update` | `array` of `SExpr` (default: `[]`) | Items to replace in place, identified by their UUID. |
| `remove` | `array` of `uuid` (default: `[]`) | UUIDs of items to remove. |
| `simplify` | `bool` | Clean up all net segments modified by this call like the wire tool does (merge redundant junctions and collinear lines, remove zero-length lines, split lines at junctions on their path). This may change or remove junctions and lines passed in `add`. |

**Result:** Empty map

**Permission:** `project:write`
**Since:** 2.2.0

---

### SchematicEditor/show {#doc_rpc_api_method_SchematicEditor_show}

Show the schematic to the user: open it in a tab of the current window (if not open yet) and switch to that tab. Useful to let the user watch the modifications done through the API live.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** Empty map

**Permission:** `project:read`
**Since:** 2.2.0

---

## Class SymbolInstance {#doc_rpc_api_class_SymbolInstance}

Read, add and place the symbol instances of a schematic. The handle is a `SchematicEditor` handle, the symbols are addressed by UUID. Symbols are removed by `SchematicEditor.edit` (or together with their component by `ComponentInstance.remove`). Component properties (designator, value, attributes, device) are modified by `ComponentInstance.set`.

### SymbolInstance/list {#doc_rpc_api_method_SymbolInstance_list}

List all symbol instances of a schematic, with their pins.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `symbols` | `array` of [`SymbolInstanceDetails`](@ref doc_rpc_api_type_SymbolInstanceDetails) | All symbol instances. |


**Permission:** `project:read`
**Since:** 2.2.0

---

### SymbolInstance/get {#doc_rpc_api_method_SymbolInstance_get}

Get details about a symbol instance.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `uuid` | `uuid` | The symbol instance UUID. |

**Result:** [`SymbolInstanceDetails`](@ref doc_rpc_api_type_SymbolInstanceDetails)

**Permission:** `project:read`
**Since:** 2.2.0

---

### SymbolInstance/set {#doc_rpc_api_method_SymbolInstance_set}

Move, rotate or mirror a symbol instance. Only the passed properties are modified. Wires attached to the pins follow them (but are not re-routed, update the net segments afterwards if needed).

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `uuid` | `uuid` | The symbol instance UUID. |
| `position` | `Point` | The symbol position. |
| `rotation` | `Angle` | The symbol rotation. |
| `mirror` | `bool` | Whether the symbol is mirrored. |

**Result:** [`SymbolInstanceDetails`](@ref doc_rpc_api_type_SymbolInstanceDetails)

**Permission:** `project:write`
**Since:** 2.2.0

---

### SymbolInstance/add {#doc_rpc_api_method_SymbolInstance_add}

Add a new component to the circuit, and its first gate as symbol to the schematic (the library elements are copied into the project library automatically). For components with several gates, add the other gates with `add_gate`.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `component` | `uuid` | Library component UUID. |
| `representation` | `uuid` | Library component symbol variant UUID. |
| `gate` | `uuid` | Gate UUID (of the symbol variant). |
| `device` | `uuid?` | Library device UUID. If provided, the component becomes a real (assembled) part. If omitted, no device is chosen yet. |
| `part` | `Part?` | The part to add (only relevant together with `device`). |
| `name` | `string` | The designator, e.g. "R1". If omitted, the next free designator is assigned automatically. |
| `value` | `string` | The value. If omitted, the default value of the component is used. |
| `attributes` | `array` of [`Attribute`](@ref doc_rpc_api_type_Attribute) | The attributes of the component instance (replaces all of them). If omitted, the default attributes of the component are used. |
| `position` | `Point` | The symbol position. |
| `rotation` | `Angle` (default: `0`) | The symbol rotation. |
| `mirror` | `bool` (default: `false`) | Whether the symbol is mirrored. |

**Result:** [`SymbolInstanceDetails`](@ref doc_rpc_api_type_SymbolInstanceDetails)

**Permission:** `project:write`, `library:read`
**Since:** 2.2.0

---

### SymbolInstance/add_gate {#doc_rpc_api_method_SymbolInstance_add_gate}

Add a symbol of an already existing component (i.e. another gate of a multi-gate component) to the schematic.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `component` | `uuid` | Component instance UUID. |
| `gate` | `uuid` | Gate UUID (of the component instance's symbol variant). Each gate can be placed only once. |
| `position` | `Point` | The symbol position. |
| `rotation` | `Angle` (default: `0`) | The symbol rotation. |
| `mirror` | `bool` (default: `false`) | Whether the symbol is mirrored. |

**Result:** [`SymbolInstanceDetails`](@ref doc_rpc_api_type_SymbolInstanceDetails)

**Permission:** `project:write`
**Since:** 2.2.0

---

## Class BoardEditor {#doc_rpc_api_class_BoardEditor}

A board of an open project. The handles are obtained from `ProjectEditor.get`. A handle becomes invalid when the board is removed or the project is closed. All modifications are done on the project's undo stack.

### BoardEditor/create {#doc_rpc_api_method_BoardEditor_create}

Create a new board, adding it to the project. The board is empty (no outline, no devices) and has the default settings.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `name` | `string` | The board name, e.g. "default". |
| `show` | `bool` (default: `True`) | Open the new board in a tab of the current window and switch to it (like the "New Board" action does), so the user can watch it. |

**Result:** [`BoardEditorSummary`](@ref doc_rpc_api_type_BoardEditorSummary)

**Permission:** `project:write`
**Since:** 2.2.0

---

### BoardEditor/get {#doc_rpc_api_method_BoardEditor_get}

Get the content of a board.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** [`BoardEditorDetails`](@ref doc_rpc_api_type_BoardEditorDetails)

**Permission:** `project:read`
**Since:** 2.2.0

---

### BoardEditor/set {#doc_rpc_api_method_BoardEditor_set}

Set board settings. Only the passed properties are modified.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `name` | `string` | The board name. |
| `inner_layers` | `int` | Number of inner copper layers (0 for a 2-layer board). |
| `thickness` | `Length` | PCB thickness. |
| `design_rules` | `SExpr` | The design rules (defaults for new traces and vias, stop mask, solder paste, ...) as `design_rules` node, as contained in the `get` result. To change single values, modify the node from `get` and pass it back (all values are replaced). |
| `drc_settings` | `SExpr` | The DRC settings (minimum clearances, widths, drill diameters, ...) as `design_rule_check` node, as contained in the `get` result. To change single values (e.g. the minimum copper clearance), modify the node from `get` and pass it back (all values are replaced; contained message approvals are ignored). |

**Result:** Empty map

**Permission:** `project:write`
**Since:** 2.2.0

---

### BoardEditor/remove {#doc_rpc_api_method_BoardEditor_remove}

Remove the board from the project.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** Empty map

**Permission:** `project:write`
**Since:** 2.2.0

---

### BoardEditor/edit {#doc_rpc_api_method_BoardEditor_edit}

Add, update and remove items of the board, as one undo command (see "Item editing" in the API conventions). The items are exactly as within the `board.lp` file (see `get`). Devices are added and placed by `DeviceInstance` instead.
Without `device`, the supported S-expression types are `netsegment`, `plane`, `zone` (keep-out zones), `polygon` (including the board outline on layer `brd_outlines` and cutouts on layer `brd_cutouts`), `stroke_text` and `hole` (non-plated holes).
With `device`, the items are `stroke_text` items of that device (e.g. to move, resize or hide its name and value texts).
Net segments: Each segment belongs to one net (or none) and contains vias, junctions and traces. Trace ends refer to a junction or via of the same segment, or to a device pad (`(device <component-uuid>) (pad <footprint-pad-uuid>)`). Pads must belong to the net of the segment, otherwise the call fails. All traces attached to a pad must be in the same segment, so existing segments with traces attached to pads used by an added (or updated) segment are merged into it automatically. To modify a route, read the segment with `get`, modify it and pass it in `update`.
In contrast to other editing methods, `remove` is applied first (then `add` and `update`), so a segment can be replaced by removing it and adding the new one in the same call.
`remove` accepts UUIDs of devices (i.e. component instance UUIDs; the device is removed from the board only), net segments, vias, traces and junctions within net segments (remaining traces are split into separate net segments automatically), planes, zones, polygons, stroke texts (with `device`: device texts) and holes.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `device` | `uuid?` | UUID of the device (i.e. of its component instance) whose texts are modified. If omitted (or nil), board items are modified. |
| `add` | `array` of `SExpr` (default: `[]`) | Items to add. |
| `update` | `array` of `SExpr` (default: `[]`) | Items to replace in place, identified by their UUID. |
| `remove` | `array` of `uuid` (default: `[]`) | UUIDs of items to remove. |
| `simplify` | `bool` | Clean up all net segments modified by this call like the trace tool does (merge redundant junctions and collinear traces, remove zero-length traces, split traces at junctions on their path). This may change or remove junctions and traces passed in `add`. |

**Result:** Empty map

**Permission:** `project:write`
**Since:** 2.2.0

---

### BoardEditor/get_pads {#doc_rpc_api_method_BoardEditor_get_pads}

Get all pads of the board with their geometry in board coordinates (e.g. to find positions for traces, or to check for overlaps).

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `pads` | `array` of [`BoardPad`](@ref doc_rpc_api_type_BoardPad) | All pads of the board. |


**Permission:** `project:read`
**Since:** 2.2.0

---

### BoardEditor/get_airwires {#doc_rpc_api_method_BoardEditor_get_airwires}

Get all unrouted connections of the board (the air wires, which are rebuilt before returning them).

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `airwires` | `array` of [`BoardAirWire`](@ref doc_rpc_api_type_BoardAirWire) | All air wires of the board. |


**Permission:** `project:read`
**Since:** 2.2.0

---

### BoardEditor/rebuild_planes {#doc_rpc_api_method_BoardEditor_rebuild_planes}

Rebuild (fill) all planes of the board, and wait until it finished. Call this before generating production data if planes have been added or modified. The DRC rebuilds the planes automatically.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** Empty map

**Permission:** `project:read`
**Since:** 2.2.0

---

### BoardEditor/show {#doc_rpc_api_method_BoardEditor_show}

Show the board to the user: open it in a tab of the current window (if not open yet) and switch to that tab. Useful to let the user watch the modifications done through the API live.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `view_3d` | `bool` | Show the 3D view instead of the 2D view. |

**Result:** Empty map

**Permission:** `project:read`
**Since:** 2.2.0

---

### BoardEditor/order {#doc_rpc_api_method_BoardEditor_order}

Order the PCB, like the "Order" panel of the application does: The project is saved (only with a stable file format), exported as a `*.lppz` file (without the output directory, logs, user settings and other boards) and uploaded to the API server configured in the workspace settings. The order process is then continued in the web browser, at the returned URL. No rule checks are run, the client is responsible to check the project before ordering. The request is pending until the upload succeeded or failed (with progress notifications), the error message of a failure is returned in the error detail.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `open_browser` | `bool` (default: `True`) | Open the returned URL in the web browser after a successful upload. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `redirect_url` | `string` | The URL where the order process is continued in the web browser (e.g. to choose the manufacturer and the options). |


**Permission:** `project:write`
**Since:** 2.2.0

---

## Class DeviceInstance {#doc_rpc_api_class_DeviceInstance}

Add and place the devices (footprints) of component instances on a board. The handle is a `BoardEditor` handle, devices are addressed by the UUID of their component instance. Devices are removed by `BoardEditor.edit`.

### DeviceInstance/add {#doc_rpc_api_method_DeviceInstance_add}

Add the device of a component instance to the board (the library elements are copied into the project library automatically). Each component instance can be added only once per board. Its name and value texts are taken from the footprint.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `component` | `uuid` | The UUID of the component instance. |
| `device` | `uuid?` | The UUID of the library device. If omitted, the device of the component instance's assembly option is used (fails if there is none). |
| `footprint` | `uuid?` | The UUID of the package footprint. If omitted, the default footprint is used. |
| `position` | `Point` | The device position. |
| `rotation` | `Angle` (default: `0`) | The device rotation. |
| `mirror` | `bool` (default: `false`) | Whether to place the device on the bottom side. |

**Result:** [`DeviceInstanceDetails`](@ref doc_rpc_api_type_DeviceInstanceDetails)

**Permission:** `project:write`, `library:read`
**Since:** 2.2.0

---

### DeviceInstance/set {#doc_rpc_api_method_DeviceInstance_set}

Move, rotate, flip or replace a device. Only the passed properties are modified. Traces attached to the pads follow them (but are not re-routed). Replacing the device or footprint removes traces of pads which do not exist anymore.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `component` | `uuid` | The UUID of the component instance. |
| `device` | `uuid` | The UUID of the library device. |
| `footprint` | `uuid` | The UUID of the package footprint. |
| `position` | `Point` | The device position. |
| `rotation` | `Angle` | The device rotation. |
| `mirror` | `bool` | Whether the device is on the bottom side. |
| `locked` | `bool` | Whether the device is locked. |

**Result:** [`DeviceInstanceDetails`](@ref doc_rpc_api_type_DeviceInstanceDetails)

**Permission:** `project:write`, `library:read`
**Since:** 2.2.0

---

## Class UndoStack {#doc_rpc_api_class_UndoStack}

The undo stack of an open document. The handle is either a `ProjectEditor` handle (for the project including all its schematics and boards) or a `LibraryElementEditor` handle.

### UndoStack/get {#doc_rpc_api_method_UndoStack_get}

Get the state of the undo stack. Permissions: `project:read` resp. `library:read` for the project or library of the object.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** [`UndoStackDetails`](@ref doc_rpc_api_type_UndoStackDetails)

**Permission:** `custom`
**Since:** 2.2.0

---

### UndoStack/undo {#doc_rpc_api_method_UndoStack_undo}

Undo the last command, then return the new state. If there is nothing to undo, the command fails with an error. Permissions: `project:write` resp. `library:write` for the project or library of the object.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** [`UndoStackDetails`](@ref doc_rpc_api_type_UndoStackDetails)

**Permission:** `custom`
**Since:** 2.2.0

---

### UndoStack/redo {#doc_rpc_api_method_UndoStack_redo}

Redo the last undone the last command, then return the new state. If there is nothing to redo, the command fails with an error. Permissions: `project:write` resp. `library:write` for the project or library of the object.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:** [`UndoStackDetails`](@ref doc_rpc_api_type_UndoStackDetails)

**Permission:** `custom`
**Since:** 2.2.0

---

## Class RuleCheck {#doc_rpc_api_class_RuleCheck}

Various kinds of rule checks - library element checks, electrical rule check (ERC), and design rule check (DRC). The handle determines the check: a `LibraryElementEditor` handle runs the library element checks, a `ProjectEditor` handle the ERC, and a `BoardEditor` handle the DRC (which rebuilds the planes first).

### RuleCheck/run {#doc_rpc_api_method_RuleCheck_run}

Runs the check and return all emitted messages, together with their approved state. Permissions: `project:read` resp. `library:read` for the project or library of the object.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `quick` | `bool` | Run only the most important checks, not the complete suite of checks. This is much faster than the full check, but will return only a partial result. This flag is only supported for the DRC, not for the other checks. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `messages` | `array` of [`RuleCheckMessage`](@ref doc_rpc_api_type_RuleCheckMessage) |  |


**Permission:** `custom`
**Since:** 2.2.0

---

### RuleCheck/set {#doc_rpc_api_method_RuleCheck_set}

Set the approved state of multiple messages (bulk setter). The handles of a previous `run()` call are only valid as long as the ERC messages did not change. Permissions: `project:write` resp. `library:write` for the project or library of the object.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `messages` | `array` of `handle` | The object handles of the messages to modify. |
| `approved` | `bool` | The approved state to set on all given messages. |

**Result:** Empty map

**Permission:** `custom`
**Since:** 2.2.0

---

## Class GraphicsExport {#doc_rpc_api_class_GraphicsExport}

Provides access to 2D renderings of schematics, boards and library elements, e.g. to review a design visually. The handle determines what is rendered: a `SchematicEditor` handle renders the schematic sheet, a `BoardEditor` handle the board, and a `LibraryElementEditor` handle a symbol or a package footprint (other library element types are not supported).

### GraphicsExport/get_layers {#doc_rpc_api_method_GraphicsExport_get_layers}

Get all layers (color roles) which can be rendered for the given object, with their default colors, in their default paint order (top-most first). Permissions: `project:read` resp. `library:read` for the project or library of the object.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `realistic` | `bool` (default: `false`) | If true, get the layers of the realistic rendering. Only supported for boards. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `layers` | `array` of [`GraphicsExportLayer`](@ref doc_rpc_api_type_GraphicsExportLayer) | All available layers, each with its default color. |


**Permission:** `custom`
**Since:** 2.2.0

---

### GraphicsExport/run {#doc_rpc_api_method_GraphicsExport_run}

Render a schematic sheet, a board, a symbol or a package footprint into image files (or a PDF), returned as binary blobs (to write files into the project, use `OutputJobs`). Rendering errors which allow a partial rendering are streamed in a notification (`errors`); if nothing can be rendered, an RPC error is returned instead. Permissions: `project:read` resp. `library:read` for the project or library of the object.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `format` | `string` (default: `png`) | Image format ("png", "jpg", "svg", "pdf", ...). |
| `dpi` | `int` (default: `300`) | Resolution in pixels per inch (for pixmap formats). May be reduced automatically, see `max_size`. |
| `max_size` | `int?` | Maximum size of the longest image side in pixels (for pixmap formats). If the image would be larger at the requested `dpi`, the resolution is reduced accordingly (see the `dpi` result). Useful to limit the amount of data, e.g. for AI agents. If omitted, the size is not limited. |
| `region` | `array` of `Point` | Region to render, as two opposite corners `[<Point>, <Point>]` in scene coordinates (e.g. to render a detail at a high DPI). If omitted, the bounding rectangle of the whole content is rendered. |
| `layers` | `array` of [`GraphicsExportLayer`](@ref doc_rpc_api_type_GraphicsExportLayer) | Layers to render, ordered from top-most to bottom-most (later layers are painted below earlier ones). If omitted, all default layers with their default colors are rendered (see `get_layers`). |
| `footprint` | `uuid?` | The footprint to render (only for package editors). If omitted, the footprint currently shown in the editor is rendered. |
| `flip` | `bool` (default: `false`) | If true, the rendering is mirrored horizontally, i.e. shows the bottom side as seen from below. Only supported for boards. |
| `realistic` | `bool` (default: `false`) | If true, a realistic rendering will be done (solder resist, silkscreen, copper finish). Only supported for boards. |
| `background` | `string` (default: `#00000000`) | Hex RGB(A) background color. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `files` | `array` of `binary` | Output files (image or PDF) in the requested format as binary blobs. |
| `regions` | `array` of [`GraphicsExportRegion`](@ref doc_rpc_api_type_GraphicsExportRegion) | The scene region represented by each output file (same order as `files`), e.g. to map pixels back to scene coordinates. |
| `dpi` | `int` | The resolution which was actually used (lower than the requested one if limited by `max_size`). |
| `errors` | `array` of `string` | Any occurred rendering errors if the image could be rendered partially (delivered in a notification before the response). |


**Permission:** `custom`
**Since:** 2.2.0

---

## Class OutputJobs {#doc_rpc_api_class_OutputJobs}

Generate production data (Gerber/Excellon, PDFs, pick&place, BOM, archives, ...) with the output jobs of a project. The handle is a `ProjectEditor` handle.

### OutputJobs/list {#doc_rpc_api_method_OutputJobs_list}

List all output jobs of the project.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `jobs` | `array` of [`OutputJobSummary`](@ref doc_rpc_api_type_OutputJobSummary) | All output jobs, in their configured order. |


**Permission:** `project:read`
**Since:** 2.2.0

---

### OutputJobs/add_defaults {#doc_rpc_api_method_OutputJobs_add_defaults}

Add the default set of output jobs to the project (the same as the output jobs dialog of the application adds), e.g. for a new project which has no output jobs yet. The jobs are added as one undo command; save the project to keep them.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `jobs` | `array` of [`OutputJobSummary`](@ref doc_rpc_api_type_OutputJobSummary) | All output jobs of the project afterwards. |


**Permission:** `project:write`
**Since:** 2.2.0

---

### OutputJobs/run {#doc_rpc_api_method_OutputJobs_run}

Run output jobs, writing the files into the output directory of the project. Note that planes are not rebuilt automatically, call `BoardEditor.rebuild_planes` before if needed. This blocks the application until all jobs are finished, which may take some time.

**Params:**

| Name | Type | Description |
|------|------|-------------|
| `obj` | `handle` | The opaque receiver handle of this method. |
| `jobs` | `array` of `uuid` | UUIDs of the jobs to run. If omitted, all jobs of the project are run. |

**Result:**

**Fields:**

| Name | Type | Description |
|------|------|-------------|
| `directory` | `string` | Absolute path to the output directory. |
| `paths` | `array` of `string` | Absolute paths of all written files. |
| `warnings` | `array` of `string` | Warnings emitted while running the jobs. |


**Permission:** `project:write`
**Since:** 2.2.0

