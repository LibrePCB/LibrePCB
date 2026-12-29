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

## Part {#doc_rpc_api_type_Part}

A manufacturer part (MPN).

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`mpn`
    <td>`string`
    <td>Manufacturer part number.
  <tr>
    <td>`manufacturer`
    <td>`string`
    <td>Manufacturer name.
</table>
---

## RemoteLibrarySummary {#doc_rpc_api_type_RemoteLibrarySummary}

A summary of a remote library.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The remote library UUID.
  <tr>
    <td>`name`
    <td>`string`
    <td>The remote library name.
  <tr>
    <td>`description`
    <td>`string`
    <td>The remote library description.
  <tr>
    <td>`path`
    <td>`string`
    <td>The file path of the library directory, relative to the workspace
        libraries root folder (or absolute if it is located outside of it). Only
        meaningful if the library is installed.
  <tr>
    <td>`installed_version`
    <td>`string?`
    <td>The installed version, or nil if not installed.
  <tr>
    <td>`online_version`
    <td>`string?`
    <td>The latest available version, or nil if unknown.
</table>
---

## LibraryElementEditorSummary {#doc_rpc_api_type_LibraryElementEditorSummary}

A summary of an open library element editor.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque handle of the editor.
  <tr>
    <td>`type`
    <td>[`LibraryElementType`](@ref doc_rpc_api_type_LibraryElementType)
    <td>The type of the edited library element (only symbol, package, component
        or device).
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The UUID of the library element.
  <tr>
    <td>`name`
    <td>`string`
    <td>The (default) name of the library element.
  <tr>
    <td>`path`
    <td>`string`
    <td>File path to the library elements directory, relative to the workspace
        libraries root folder. For new elements, this is the path where it will
        be saved to.
  <tr>
    <td>`library`
    <td>`string`
    <td>File path to the library directory which contains the element, relative
        to the workspace libraries root folder.
  <tr>
    <td>`new`
    <td>`bool`
    <td>Whether the element has never been saved yet.
  <tr>
    <td>`dirty`
    <td>`bool`
    <td>Whether the editor has unsaved changes.
  <tr>
    <td>`writable`
    <td>`bool`
    <td>Whether the element can be modified (false e.g. for elements of remote
        libraries).
  <tr>
    <td>`current`
    <td>`bool`
    <td>Whether the editor is the currently active tab in its window, i.e. the
        element the user is currently looking at.
</table>
---

## LibraryElementEditorDetails {#doc_rpc_api_type_LibraryElementEditorDetails}

Details about an open library element editor.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque handle of the editor.
  <tr>
    <td>`type`
    <td>[`LibraryElementType`](@ref doc_rpc_api_type_LibraryElementType)
    <td>The type of the edited library element.
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The UUID of the library element.
  <tr>
    <td>`name`
    <td>`string`
    <td>The (default) name of the library element.
  <tr>
    <td>`path`
    <td>`string`
    <td>See `LibraryElementEditorSummary`.
  <tr>
    <td>`library`
    <td>`string`
    <td>See `LibraryElementEditorSummary`.
  <tr>
    <td>`new`
    <td>`bool`
    <td>Whether the element has never been saved yet.
  <tr>
    <td>`dirty`
    <td>`bool`
    <td>Whether the editor has unsaved changes.
  <tr>
    <td>`writable`
    <td>`bool`
    <td>Whether the element can be modified.
  <tr>
    <td>`current`
    <td>`bool`
    <td>Whether the editor is the currently active tab.
  <tr>
    <td>`content`
    <td>`sexpr`
    <td>The complete library element in its current state (including unsaved
        modifications), as it would be written to its main file (e.g.
        `package.lp`). It contains all metadata and all items with their UUIDs,
        which are needed for `edit`.
</table>
---

## DevicePadSignal {#doc_rpc_api_type_DevicePadSignal}

The assignment of a package pad to a component signal.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`pad`
    <td>`uuid`
    <td>UUID of the package pad.
  <tr>
    <td>`signal`
    <td>`uuid?`
    <td>UUID of the component signal, or nil if the pad is not connected to any
        signal.
</table>
---

## ProjectEditorSummary {#doc_rpc_api_type_ProjectEditorSummary}

A summary of an open project.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque handle of the project (to be passed back in the "obj" key of
        requests targeting this project).
  <tr>
    <td>`name`
    <td>`string`
    <td>The project name.
  <tr>
    <td>`author`
    <td>`string`
    <td>The project author.
  <tr>
    <td>`version`
    <td>`string`
    <td>The project version.
  <tr>
    <td>`path`
    <td>`string`
    <td>The file path of the project file. If the project is located within the
        workspace projects folder, a relative path is returned, otherwise an
        absolute path.
  <tr>
    <td>`dirty`
    <td>`bool`
    <td>Whether the project has unsaved changes (i.e. its undo stack is not
        clean, or any manual, untracked changes have been made).
  <tr>
    <td>`current`
    <td>`bool`
    <td>Whether the project is the currently active project in the current
        window, i.e. the project the user is currently looking at.
</table>
---

## ProjectEditorDetails {#doc_rpc_api_type_ProjectEditorDetails}

Details about an open project.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque handle of the project.
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The project UUID.
  <tr>
    <td>`name`
    <td>`string`
    <td>The project name.
  <tr>
    <td>`author`
    <td>`string`
    <td>The project author.
  <tr>
    <td>`version`
    <td>`string`
    <td>The project version.
  <tr>
    <td>`path`
    <td>`string`
    <td>The absolute path of the project file.
  <tr>
    <td>`dirty`
    <td>`bool`
    <td>Whether the project has unsaved changes (i.e. its undo stack is not
        clean).
  <tr>
    <td>`attributes`
    <td>`[sexpr]`
    <td>The project attributes, as `attribute` S-expressions.
  <tr>
    <td>`locale_order`
    <td>`[string]`
    <td>Locale order.
  <tr>
    <td>`norm_order`
    <td>`[string]`
    <td>Norm order.
  <tr>
    <td>`sheets`
    <td>[`[SchematicEditorSummary]`](@ref doc_rpc_api_type_SchematicEditorSummary)
    <td>All schematic sheets of the project.
  <tr>
    <td>`boards`
    <td>[`[BoardEditorSummary]`](@ref doc_rpc_api_type_BoardEditorSummary)
    <td>All boards of the project.
</table>
---

## SchematicEditorSummary {#doc_rpc_api_type_SchematicEditorSummary}

A summary of a schematic sheet.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque handle of the schematic (see `~SchematicEditor`).
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The schematic UUID.
  <tr>
    <td>`name`
    <td>`string`
    <td>The schematic name.
  <tr>
    <td>`current`
    <td>`bool`
    <td>Whether the schematic is the currently active tab in the current window.
</table>
---

## BoardEditorSummary {#doc_rpc_api_type_BoardEditorSummary}

A summary of a board.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque handle of the board (see `~BoardEditor`).
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The board UUID.
  <tr>
    <td>`name`
    <td>`string`
    <td>The board name.
  <tr>
    <td>`current`
    <td>`bool`
    <td>Whether the board is the currently active (2D) tab in the current
        window.
</table>
---

## NetSummary {#doc_rpc_api_type_NetSummary}

A summary of a net.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The net UUID.
  <tr>
    <td>`name`
    <td>`string`
    <td>The net name.
  <tr>
    <td>`auto_name`
    <td>`bool`
    <td>Whether the name was assigned automatically (e.g. "N3"). Nets with an
        automatic name get renamed when connected to a net label or supply
        symbol of another name.
</table>
---

## SchematicEditorDetails {#doc_rpc_api_type_SchematicEditorDetails}

Details about a schematic sheet.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque handle of the schematic.
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The schematic UUID.
  <tr>
    <td>`name`
    <td>`string`
    <td>The schematic name.
  <tr>
    <td>`content`
    <td>`sexpr`
    <td>The complete schematic in its current state, as it would be written to
        its `schematic.lp` file (symbols with their positions, net segments with
        their junctions, lines and labels, polygons and texts). Pin positions
        are not contained, see `~SymbolInstance.list`.
</table>
---

## SymbolPinInstance {#doc_rpc_api_type_SymbolPinInstance}

A pin of a symbol in a schematic.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The UUID of the library symbol pin.
  <tr>
    <td>`name`
    <td>`string`
    <td>The name of the library symbol pin, e.g. "1" (only informative, symbol
        pins of generic symbols are often just numbered).
  <tr>
    <td>`signal`
    <td>`uuid`
    <td>The UUID of the component signal which the pin is mapped to.
  <tr>
    <td>`signal_name`
    <td>`string`
    <td>The name of the component signal which the pin is mapped to, e.g. "VCC"
        (unique within the component).
  <tr>
    <td>`net`
    <td>`uuid?`
    <td>The UUID of the connected net, or nil if unconnected.
  <tr>
    <td>`wired`
    <td>`bool`
    <td>Whether any wire is attached to the pin.
  <tr>
    <td>`position`
    <td>`Point`
    <td>The position of the pin's connection point in schematic coordinates.
  <tr>
    <td>`rotation`
    <td>`Angle`
    <td>The rotation of the pin in schematic coordinates.
</table>
---

## SymbolInstanceDetails {#doc_rpc_api_type_SymbolInstanceDetails}

Details about a symbol instance.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The symbol instance UUID.
  <tr>
    <td>`component`
    <td>`uuid`
    <td>The UUID of the component instance.
  <tr>
    <td>`gate`
    <td>`uuid`
    <td>The UUID of the component gate.
  <tr>
    <td>`name`
    <td>`string`
    <td>The symbol name (designator plus gate suffix, e.g. "U1A").
  <tr>
    <td>`value`
    <td>`string`
    <td>The component value, in substituted form.
  <tr>
    <td>`position`
    <td>`Point`
    <td>The symbol position.
  <tr>
    <td>`rotation`
    <td>`Angle`
    <td>The symbol rotation.
  <tr>
    <td>`mirror`
    <td>`bool`
    <td>Whether the symbol is mirrored.
  <tr>
    <td>`pins`
    <td>[`[SymbolPinInstance]`](@ref doc_rpc_api_type_SymbolPinInstance)
    <td>All pins of the symbol.
</table>
---

## BoardEditorDetails {#doc_rpc_api_type_BoardEditorDetails}

Details about a board.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque handle of the board.
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The board UUID.
  <tr>
    <td>`name`
    <td>`string`
    <td>The board name.
  <tr>
    <td>`content`
    <td>`sexpr`
    <td>The complete board in its current state, as it would be written to its
        `board.lp` file (settings, design rules, DRC settings, devices with
        their placement, net segments with their vias, junctions and traces,
        planes, zones, polygons including the board outline and cutouts, texts
        and holes). Pad geometries are not contained, see `get_pads`.
</table>
---

## BoardPadGeometry {#doc_rpc_api_type_BoardPadGeometry}

The geometry of a pad on one layer, in board coordinates.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`layer`
    <td>`string`
    <td>The layer ID, e.g. "top_cu".
  <tr>
    <td>`outlines`
    <td>`[array]`
    <td>The outlines of the copper area, each as an array of `Vertex` (closed
        paths).
  <tr>
    <td>`holes`
    <td>`[array]`
    <td>The holes of the pad, each as `[<diameter>, <path>]` where `<diameter>`
        is a `Length` and `<path>` an array of `Vertex` (a single vertex for
        round holes, more vertices for slots).
</table>
---

## BoardPad {#doc_rpc_api_type_BoardPad}

A pad on a board (of a device or of a net segment).

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The UUID of the pad (the footprint pad UUID for device pads).
  <tr>
    <td>`device`
    <td>`uuid?`
    <td>The UUID of the device (i.e. of its component instance), or nil for pads
        of net segments.
  <tr>
    <td>`package_pad`
    <td>`uuid?`
    <td>The UUID of the package pad which the pad belongs to (nil if not
        connected to a package pad).
  <tr>
    <td>`name`
    <td>`string`
    <td>The name of the package pad, e.g. "1" (empty if not connected to a
        package pad).
  <tr>
    <td>`signal_name`
    <td>`string?`
    <td>The name of the component signal which the pad is connected to, or nil
        if not connected to any signal.
  <tr>
    <td>`net`
    <td>`uuid?`
    <td>The UUID of the connected net, or nil if unconnected.
  <tr>
    <td>`position`
    <td>`Point`
    <td>The pad position in board coordinates.
  <tr>
    <td>`rotation`
    <td>`Angle`
    <td>The pad rotation in board coordinates.
  <tr>
    <td>`mirror`
    <td>`bool`
    <td>Whether the pad is mirrored (i.e. on the bottom side).
  <tr>
    <td>`geometries`
    <td>[`[BoardPadGeometry]`](@ref doc_rpc_api_type_BoardPadGeometry)
    <td>The pad geometry on every layer it exists on.
</table>
---

## BoardAirWire {#doc_rpc_api_type_BoardAirWire}

An unrouted connection (air wire), i.e. two items of the same net which are not
connected by copper yet.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`net`
    <td>`uuid`
    <td>The UUID of the net.
  <tr>
    <td>`from`
    <td>`Point`
    <td>Start position.
  <tr>
    <td>`to`
    <td>`Point`
    <td>End position.
</table>
---

## DeviceInstanceDetails {#doc_rpc_api_type_DeviceInstanceDetails}

Details about a device on a board.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`component`
    <td>`uuid`
    <td>The UUID of the component instance.
  <tr>
    <td>`device`
    <td>`uuid`
    <td>The UUID of the library device.
  <tr>
    <td>`footprint`
    <td>`uuid`
    <td>The UUID of the package footprint.
  <tr>
    <td>`position`
    <td>`Point`
    <td>The device position.
  <tr>
    <td>`rotation`
    <td>`Angle`
    <td>The device rotation.
  <tr>
    <td>`mirror`
    <td>`bool`
    <td>Whether the device is mirrored (i.e. on the bottom side).
  <tr>
    <td>`locked`
    <td>`bool`
    <td>Whether the device is locked.
</table>
---

## UndoStackDetails {#doc_rpc_api_type_UndoStackDetails}

The state of a document's undo stack.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`id`
    <td>`any`
    <td>An opaque identifier which uniquely identifies the current state. This
        can be used for example to detect if there were any changes made between
        two different points in time.
  <tr>
    <td>`clean`
    <td>`bool`
    <td>Whether the stack is in the clean state (the state of the last save).
  <tr>
    <td>`prev`
    <td>`string?`
    <td>The text of the previously executed command, i.e. the command which will
        be reverted by `undo()`. If there is no command to undo, this is `nil`.
  <tr>
    <td>`next`
    <td>`string?`
    <td>The text of the previously undone command, i.e. the command which will
        be executed by `redo()`. If there is no command to redo, this is `nil`.
</table>
---

## RuleCheckMessage {#doc_rpc_api_type_RuleCheckMessage}

A rule check message.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The object handle of the message (a hash of its approval), to be passed
        in the "obj"-like parameters of the `set` method.
  <tr>
    <td>`severity`
    <td>[`RuleCheckSeverity`](@ref doc_rpc_api_type_RuleCheckSeverity)
    <td>The severity of the message.
  <tr>
    <td>`message`
    <td>`string`
    <td>The human-readable message.
  <tr>
    <td>`description`
    <td>`string?`
    <td>An optional, more detailed description of the message, if available.
  <tr>
    <td>`approved`
    <td>`bool`
    <td>Whether the message is currently approved.
  <tr>
    <td>`locations`
    <td>`[array]`
    <td>The locations (areas) the message refers to, each as an array of
        `Vertex` (closed paths) in the coordinates of the checked schematic,
        board or library element. May be empty.
</table>
---

## GraphicsExportLayer {#doc_rpc_api_type_GraphicsExportLayer}

A layer (color role) to render.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`name`
    <td>`string`
    <td>The name of the layer (color role), e.g. "board_copper_top",
        "board_outlines" or "schematic_symbol_outlines". The available names are
        listed by `get_layers`.
  <tr>
    <td>`color`
    <td>`string?`
    <td>Hex RGB(A) color, e.g. "#FF0000" or "#FF000080". If nil or omitted, the
        default color of the layer is used.
</table>
---

## GraphicsExportRegion {#doc_rpc_api_type_GraphicsExportRegion}

The area of the scene which an output file represents. The mapping between
pixels and scene coordinates is linear: the top left corner of the image (pixel
[0, 0]) corresponds to `top_left`, the bottom right corner (pixel [width,
height]) to `bottom_right`. Note that scene coordinates have the y-axis pointing
up, and if the rendering is flipped, the x-coordinate of `top_left` is greater
than the one of `bottom_right`.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`top_left`
    <td>`Point`
    <td>The scene coordinate of the top left image corner.
  <tr>
    <td>`bottom_right`
    <td>`Point`
    <td>The scene coordinate of the bottom right image corner.
</table>
---

## OutputJobSummary {#doc_rpc_api_type_OutputJobSummary}

A summary of an output job.

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The output job UUID.
  <tr>
    <td>`type`
    <td>`string`
    <td>The output job type, e.g. "gerber_excellon".
  <tr>
    <td>`name`
    <td>`string`
    <td>The output job name.
</table>
---

## LibraryElementType (Enum) {#doc_rpc_api_type_LibraryElementType}

The type of a library element.

<table>
  <tr>
    <th>Value
    <th>Description
  <tr>
    <td>`library`
    <td>
  <tr>
    <td>`component_category`
    <td>
  <tr>
    <td>`package_category`
    <td>
  <tr>
    <td>`symbol`
    <td>
  <tr>
    <td>`package`
    <td>
  <tr>
    <td>`component`
    <td>
  <tr>
    <td>`device`
    <td>
  <tr>
    <td>`organization`
    <td>
</table>

---
## PackageAssemblyType (Enum) {#doc_rpc_api_type_PackageAssemblyType}

The assembly type of a package.

<table>
  <tr>
    <th>Value
    <th>Description
  <tr>
    <td>`none`
    <td>Nothing to mount (i.e. not a package, just a footprint).
  <tr>
    <td>`tht`
    <td>Pure THT package.
  <tr>
    <td>`smt`
    <td>Pure SMT package.
  <tr>
    <td>`mixed`
    <td>Mixed THT/SMT package.
  <tr>
    <td>`other`
    <td>Anything special, e.g. mechanical parts.
</table>

---
## BackupRestoreMode (Enum) {#doc_rpc_api_type_BackupRestoreMode}
<table>
  <tr>
    <th>Value
    <th>Description
  <tr>
    <td>`abort`
    <td>Do not attempt to open a file which has an auto-save backup. Abort with
        an error instead.
  <tr>
    <td>`discard`
    <td>Discard the backup, restore and load the last saved state.
  <tr>
    <td>`restore`
    <td>Restore the auto-save backup, if available.
</table>

---
## RuleCheckSeverity (Enum) {#doc_rpc_api_type_RuleCheckSeverity}

The severity of a rule check message.

<table>
  <tr>
    <th>Value
    <th>Description
  <tr>
    <td>`hint`
    <td>
  <tr>
    <td>`warning`
    <td>
  <tr>
    <td>`error`
    <td>
</table>

---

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

## Class ~WorkspaceDb {#doc_rpc_api_class_WorkspaceDbUnstable}

The library database of the currently opened workspace. IMPORTANT: After the app
startup, and after each modification of the local or remote libraries
(install/remove/create/edit), call `wait()` before accessing the database again.
Otherwise, the database may not reflect the changes yet, i.e. returns outdated
information.

### ~WorkspaceDb/wait {#doc_rpc_api_method_WorkspaceDbUnstable_wait}

Wait for the library rescan to complete. If the database is already up-to-date,
this method returns immediately. If a scan is currently in progress or
scheduled, the method blocks until the scan finished. During the scan, progress
notifications will be emitted.

**Permissions:** `none`

**Since:** 2.2.0

**Params:** None

**Result:** Empty map

---

### ~WorkspaceDb/query_sql {#doc_rpc_api_method_WorkspaceDbUnstable_query_sql}

Query the SQLite database directly (read-only). To inspect the database scheme,
you may use this query: Only queries starting with `SELECT` or `WITH` are
allowed. SELECT sql FROM sqlite_schema WHERE sql IS NOT NULL ATTENTION: This is
a low-level, unstable method! The SQLite database scheme may change between
LibrePCB releases without notice. This method may be removed in future.

**Permissions:** `library:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`query`
    <td>`string`
    <td>SQL query.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`rows`
    <td>`[map]`
    <td>Result rows.
</table>

---

### ~WorkspaceDb/get {#doc_rpc_api_method_WorkspaceDbUnstable_get}

Get the content of a specific library element (e.g. to inspect the pins of a
symbol or the signals of a component). This accesses not only the database, but
also loads the library element from disk. So this is a more heavy operation and
may take a few milliseconds up to maybe a second. The data will be cached - any
further call on the same library element will be responded from memory, as long
as no library rescan was started in the mean time (rescan invalidates the
cache). Note that unsaved modifications in open library element editors are not
contained (use `~LibraryElementEditor.get` instead).

**Permissions:** `library:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`type`
    <td>[`LibraryElementType`](@ref doc_rpc_api_type_LibraryElementType)
    <td>Type of the library element.
  <tr>
    <td>`path`
    <td>`string?`
    <td>File path to the library element directory, relative to the workspace
        libraries root folder (it must be located within). If omitted, the
        `uuid` argument must be passed instead.
  <tr>
    <td>`uuid`
    <td>`uuid?`
    <td>UUID of the library element. If there exist multiple library elements
        with that UUID, the one with the highest version number will be
        returned. If omitted, the `path` argument must be passed instead.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>UUID of the library element.
  <tr>
    <td>`version`
    <td>`string`
    <td>Version of the library element.
  <tr>
    <td>`name`
    <td>`string`
    <td>Name of the library element (default locale).
  <tr>
    <td>`path`
    <td>`string`
    <td>File path to the library elements directory, relative to the workspace
        libraries root folder.
  <tr>
    <td>`content`
    <td>`sexpr`
    <td>The complete library element, as stored in its main file (e.g.
        `symbol.lp`).
</table>

---

## Class ~RemoteLibrary {#doc_rpc_api_class_RemoteLibraryUnstable}

Allows to list, install, update and uninstall remote libraries (i.e. the
libraries provided by the configured API servers). Remote libraries are
identified by their UUID, no object handles are involved.

### ~RemoteLibrary/list {#doc_rpc_api_method_RemoteLibraryUnstable_list}

Fetch all remote libraries. If the application already has the list ready, this
method immediately returns all of them. If the list needs to be fetched from the
configured servers first, an (empty) notification is sent immediately and the
response follows once all libraries are fetched.

**Permissions:** `remote_library:read`

**Since:** 2.2.0

**Params:** None

**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`libraries`
    <td>[`[RemoteLibrarySummary]`](@ref doc_rpc_api_type_RemoteLibrarySummary)
    <td>All remote libraries, in an unspecified (but stable) order.
</table>

---

### ~RemoteLibrary/apply {#doc_rpc_api_method_RemoteLibraryUnstable_apply}

Install/update or uninstall remote libraries in one batch. Note that dependent
libraries will automatically be installed/updated or uninstalled too. This
behavior may change in future releases. Any pending selection made by the user
in the application's library manager is discarded. If the operation takes some
time, an (empty) notification is sent immediately and the response follows once
the operation is finished. Permissions: `remote_library:write`, or
`remote_library:admin` if any library to be uninstalled (including dependent
libraries) is not available online (or the online libraries are not fetched
yet). IMPORTANT: After calling this method, use `~WorkspaceDb.wait()` to wait
for the library changes to appear in the database!

**Permissions:** `remote_library:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`install`
    <td>`[uuid]`
    <td>UUIDs of libraries to install or update (may be empty). Unknown UUIDs
        are rejected.
  <tr>
    <td>`uninstall`
    <td>`[uuid]`
    <td>UUIDs of libraries to uninstall (may be empty). A UUID must not be
        contained in both `install` and `uninstall`.
</table>
**Result:** Empty map

---

## Class ~PartInformation {#doc_rpc_api_class_PartInformationUnstable}

Access to the live parts information (lifecycle status, availability, prices,
datasheets, ...) provided by the configured API server. Received information is
cached by the application for a few hours, so cached parts can be queried
without any limits. However, fetching parts which are not cached yet requests
them from the API server, which is rate limited. Thus the number of parts to
fetch is limited per call and by a global quota shared by all RPC clients.

### ~PartInformation/query {#doc_rpc_api_method_PartInformationUnstable_query}

Get the information about the given parts. Cached parts are returned
immediately. If `fetch` is true, up to 10 parts which are not cached yet are
fetched from the API server (limited by the remaining quota); then an (empty)
notification is sent immediately and the response follows once the parts are
received (or after a timeout). Parts which could not be fetched due to these
limits are not scheduled for fetching, they are returned in `skipped`.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`parts`
    <td>[`[Part]`](@ref doc_rpc_api_type_Part)
    <td>The parts to query. MPN and manufacturer must not be empty. Duplicates
        are ignored.
  <tr>
    <td>`fetch`
    <td>`bool` (default: `false`)
    <td>If true, parts which are not cached are fetched from the API server. If
        false, only cached information is returned. Note that this argument is
        independent of the `autofetch` workspace setting (it's up to the client
        to respect that setting).
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`content`
    <td>`sexpr`
    <td>All available information of the requested parts, as a `(parts (part
        ...) ...)` node in the format of the parts cache file. Parts without
        information (not cached and not fetched, or fetching failed) are not
        contained. A `(results 0)` child means the API server does not know the
        part.
  <tr>
    <td>`skipped`
    <td>[`[Part]`](@ref doc_rpc_api_type_Part)
    <td>The requested parts which are not cached and were not fetched due to
        `fetch` being false, the per-call limit or the quota.
  <tr>
    <td>`available`
    <td>`bool`
    <td>Whether the API server is available, i.e. an API endpoint for parts
        information is configured and (if parts were to be fetched) the service
        became operational. If false, no parts were fetched (they are not
        contained in `skipped` either).
  <tr>
    <td>`autofetch`
    <td>`bool`
    <td>The workspace setting whether live parts information shall be fetched
        automatically. If disabled, clients should fetch parts only on explicit
        user request.
  <tr>
    <td>`quota_remaining`
    <td>`int`
    <td>The number of parts which can still be fetched (global rolling window of
        24 hours).
</table>

---

## Class ~Library {#doc_rpc_api_class_LibraryUnstable}

Create local libraries. Existing libraries are listed by
`~WorkspaceDb.query_sql`, library elements are created and modified with the
library element editors (e.g. `~SymbolEditor`).

### ~Library/create {#doc_rpc_api_method_LibraryUnstable_create}

Create a new, empty local library in the workspace (the same way as the "Create
Library" tab of the application does). Call `~WorkspaceDb.wait()` afterwards
before querying the database. Permissions: `library:write` for the new library
directory, or `library:admin` (requested from the user) if the client has only
`library:read`. Afterwards, the client has `library:admin` permission for the
created library.

**Permissions:** `library:write`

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
    <td>Library name, e.g. "My Parts".
  <tr>
    <td>`description`
    <td>`string` (default: `""`)
    <td>Library description.
  <tr>
    <td>`author`
    <td>`string?`
    <td>Author, defaults to the user name of the workspace.
  <tr>
    <td>`version`
    <td>`string` (default: `"0.1"`)
    <td>Library version.
  <tr>
    <td>`dependencies`
    <td>`[uuid]` (default: `[]`)
    <td>UUIDs of libraries whose elements are used by this library (e.g. the
        "LibrePCB Base" library).
  <tr>
    <td>`directory`
    <td>`string?`
    <td>Directory name of the new library within `local/` of the workspace
        libraries directory, must not exist yet. If omitted, it is derived from
        the name.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`path`
    <td>`string`
    <td>File path to the created library directory, relative to the workspace
        libraries root folder (to be passed to e.g. `~SymbolEditor.create`).
</table>

---

## Class ~LibraryElementEditor {#doc_rpc_api_class_LibraryElementEditorUnstable}

A library element (symbol, package, component or device) opened in an editor tab
of the application. The handle refers to the editor tab: It becomes invalid when
the tab is closed (also if closed by the user). Each editor has its own undo
stack (see `~UndoStack`), and all modifications are done on that stack, visible
to the user in the editor. This class provides the operations common to all
library element types. The type-specific operations are provided by
`~SymbolEditor`, `~PackageEditor`, `~ComponentEditor` and `~DeviceEditor`, which
take the same handle. Modifications fail if the user currently has an active
editor tool (e.g. drawing a polygon), or if the library is read-only (e.g. a
remote library).

### ~LibraryElementEditor/list {#doc_rpc_api_method_LibraryElementEditorUnstable_list}

List all open library element editors (of all windows), e.g. to find the element
the user is currently working on.

**Permissions:** `library:read`

**Since:** 2.2.0

**Params:** None

**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`editors`
    <td>[`[LibraryElementEditorSummary]`](@ref doc_rpc_api_type_LibraryElementEditorSummary)
    <td>All open library element editors.
</table>

---

### ~LibraryElementEditor/open {#doc_rpc_api_method_LibraryElementEditorUnstable_open}

Open an existing library element in an editor tab. If the element is already
open, nothing is changed and the already open editor is returned. Permissions:
`library:read` for the library of the element.

**Permissions:** `library:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`type`
    <td>[`LibraryElementType`](@ref doc_rpc_api_type_LibraryElementType)
    <td>Type of the library element (only symbol, package, component or device).
  <tr>
    <td>`path`
    <td>`string?`
    <td>File path to the library element directory, relative to the workspace
        libraries root folder (it must be located within). If omitted, the
        `uuid` argument must be passed instead.
  <tr>
    <td>`uuid`
    <td>`uuid?`
    <td>UUID of the library element. If there exist multiple library elements
        with that UUID, the one with the highest version number is opened. If
        omitted, the `path` argument must be passed instead.
</table>
**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

---

### ~LibraryElementEditor/get {#doc_rpc_api_method_LibraryElementEditorUnstable_get}

Get the current state of a library element editor.

**Permissions:** `library:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** [`LibraryElementEditorDetails`](@ref doc_rpc_api_type_LibraryElementEditorDetails)

---

### ~LibraryElementEditor/save {#doc_rpc_api_method_LibraryElementEditorUnstable_save}

Save the library element to disk (into its library). Afterwards, call
`~WorkspaceDb.wait()` before using the element in projects or other library
elements.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

---

### ~LibraryElementEditor/close {#doc_rpc_api_method_LibraryElementEditorUnstable_close}

Close the editor tab. If there are unsaved changes, closing fails unless
`discard` is set (call `save` first, if desired). New elements which were never
saved are lost then. Permissions: `library:read`, or `library:admin` to discard
unsaved changes (they might have been made by the user). For new elements which
were never saved, `library:write` is enough to discard them.

**Permissions:** `library:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`discard`
    <td>`bool`
    <td>Discard unsaved changes. Requires the `library:admin` permission
        (`library:write` for new elements which were never saved).
</table>
**Result:** Empty map

---

## Class ~SymbolEditor {#doc_rpc_api_class_SymbolEditorUnstable}

Create and modify symbols. The handle is a `~LibraryElementEditor` handle of a
symbol editor. Use `~LibraryElementEditor` for opening, reading, saving and
closing.

### ~SymbolEditor/create {#doc_rpc_api_method_SymbolEditorUnstable_create}

Create a new symbol and open it in an editor tab. The symbol is empty and not
saved yet (it will be saved to the given library by
`~LibraryElementEditor.save`). Permissions: `library:write` for the target
library.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`library`
    <td>`string`
    <td>File path to the local library directory, relative to the workspace
        libraries root folder (it must be located within).
  <tr>
    <td>`name`
    <td>`string`
    <td>Symbol name.
</table>
**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

---

### ~SymbolEditor/set {#doc_rpc_api_method_SymbolEditorUnstable_set}

Set the metadata of the symbol. Only the passed properties are modified.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`name`
    <td>`string`
    <td>Name (default locale).
  <tr>
    <td>`description`
    <td>`string`
    <td>Description (default locale).
  <tr>
    <td>`keywords`
    <td>`string`
    <td>Comma-separated keywords (default locale).
  <tr>
    <td>`author`
    <td>`string`
    <td>Author.
  <tr>
    <td>`version`
    <td>`string`
    <td>Version, e.g. "0.1".
  <tr>
    <td>`deprecated`
    <td>`bool`
    <td>Whether the element is deprecated.
  <tr>
    <td>`categories`
    <td>`[uuid]`
    <td>UUIDs of the component categories.
</table>
**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

---

### ~SymbolEditor/edit {#doc_rpc_api_method_SymbolEditorUnstable_edit}

Add, update and remove items of the symbol, as one undo command (see "Item
editing" in the API conventions). Supported S-expression types: `pin`,
`polygon`, `circle` and `text` (exactly as within the `symbol.lp` file, see
`~LibraryElementEditor.get`). Note that updating an item keeps its UUID; pin
UUIDs are referenced by components, so prefer updating pins over replacing them.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`add`
    <td>`[sexpr]` (default: `[]`)
    <td>Items to add.
  <tr>
    <td>`update`
    <td>`[sexpr]` (default: `[]`)
    <td>Items to replace in place, identified by their UUID.
  <tr>
    <td>`remove`
    <td>`[uuid]` (default: `[]`)
    <td>UUIDs of items to remove.
</table>
**Result:** Empty map

---

## Class ~PackageEditor {#doc_rpc_api_class_PackageEditorUnstable}

Create and modify packages (with their footprints). The handle is a
`~LibraryElementEditor` handle of a package editor. Use `~LibraryElementEditor`
for opening, reading, saving and closing.

### ~PackageEditor/create {#doc_rpc_api_method_PackageEditorUnstable_create}

Create a new package and open it in an editor tab. The package is empty and not
saved yet (it will be saved to the given library by
`~LibraryElementEditor.save`). Permissions: `library:write` for the target
library.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`library`
    <td>`string`
    <td>File path to the local library directory, relative to the workspace
        libraries root folder (it must be located within).
  <tr>
    <td>`name`
    <td>`string`
    <td>Package name.
</table>
**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

---

### ~PackageEditor/set {#doc_rpc_api_method_PackageEditorUnstable_set}

Set the metadata and properties of the package. Only the passed properties are
modified.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`name`
    <td>`string`
    <td>Name (default locale).
  <tr>
    <td>`description`
    <td>`string`
    <td>Description (default locale).
  <tr>
    <td>`keywords`
    <td>`string`
    <td>Comma-separated keywords (default locale).
  <tr>
    <td>`author`
    <td>`string`
    <td>Author.
  <tr>
    <td>`version`
    <td>`string`
    <td>Version, e.g. "0.1".
  <tr>
    <td>`deprecated`
    <td>`bool`
    <td>Whether the element is deprecated.
  <tr>
    <td>`categories`
    <td>`[uuid]`
    <td>UUIDs of the package categories.
  <tr>
    <td>`assembly_type`
    <td>[`PackageAssemblyType`](@ref doc_rpc_api_type_PackageAssemblyType)
    <td>Assembly type.
  <tr>
    <td>`min_copper_clearance`
    <td>`Length`
    <td>Minimum copper clearance of the package pads (0 = none, only the board's
        design rules apply).
</table>
**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

---

### ~PackageEditor/edit {#doc_rpc_api_method_PackageEditorUnstable_edit}

Add, update and remove items of the package, as one undo command (see "Item
editing" in the API conventions). The items are exactly as within the
`package.lp` file (see `~LibraryElementEditor.get`). Without `footprint`, the
items are package-level items: `pad` (package pads, i.e. the logical pads with
their names) and `footprint` (whole footprints including their children;
updating a footprint replaces all its children, so prefer footprint-level edits
instead). With `footprint`, the items are children of that footprint: `pad`
(footprint pads, i.e. the copper of a package pad), `polygon`, `circle`,
`stroke_text`, `zone` (keep-out zones) and `hole` (non-plated holes). Note that
updating an item keeps its UUID; package pad UUIDs are referenced by devices, so
prefer updating pads over replacing them.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`footprint`
    <td>`uuid?`
    <td>UUID of the footprint whose children are modified. If omitted (or nil),
        package-level items are modified.
  <tr>
    <td>`add`
    <td>`[sexpr]` (default: `[]`)
    <td>Items to add.
  <tr>
    <td>`update`
    <td>`[sexpr]` (default: `[]`)
    <td>Items to replace in place, identified by their UUID.
  <tr>
    <td>`remove`
    <td>`[uuid]` (default: `[]`)
    <td>UUIDs of items to remove.
</table>
**Result:** Empty map

---

## Class ~ComponentEditor {#doc_rpc_api_class_ComponentEditorUnstable}

Create and modify components. The handle is a `~LibraryElementEditor` handle of
a component editor. Use `~LibraryElementEditor` for opening, reading, saving and
closing.

### ~ComponentEditor/create {#doc_rpc_api_method_ComponentEditorUnstable_create}

Create a new component and open it in an editor tab. The component is empty and
not saved yet (it will be saved to the given library by
`~LibraryElementEditor.save`). Permissions: `library:write` for the target
library.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`library`
    <td>`string`
    <td>File path to the local library directory, relative to the workspace
        libraries root folder (it must be located within).
  <tr>
    <td>`name`
    <td>`string`
    <td>Component name.
</table>
**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

---

### ~ComponentEditor/set {#doc_rpc_api_method_ComponentEditorUnstable_set}

Set the metadata and properties of the component. Only the passed properties are
modified.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`name`
    <td>`string`
    <td>Name (default locale).
  <tr>
    <td>`description`
    <td>`string`
    <td>Description (default locale).
  <tr>
    <td>`keywords`
    <td>`string`
    <td>Comma-separated keywords (default locale).
  <tr>
    <td>`author`
    <td>`string`
    <td>Author.
  <tr>
    <td>`version`
    <td>`string`
    <td>Version, e.g. "0.1".
  <tr>
    <td>`deprecated`
    <td>`bool`
    <td>Whether the element is deprecated.
  <tr>
    <td>`categories`
    <td>`[uuid]`
    <td>UUIDs of the component categories.
  <tr>
    <td>`schematic_only`
    <td>`bool`
    <td>Whether the component is schematic-only (e.g. a supply symbol or frame,
        without package).
  <tr>
    <td>`default_value`
    <td>`string`
    <td>Default value, e.g. "{{MPN or DEVICE}}".
  <tr>
    <td>`prefix`
    <td>`string`
    <td>Designator prefix, e.g. "U".
  <tr>
    <td>`attributes`
    <td>`[sexpr]`
    <td>Attributes of the component as `attribute` S-expressions (replaces all
        existing attributes).
</table>
**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

---

### ~ComponentEditor/edit {#doc_rpc_api_method_ComponentEditorUnstable_edit}

Add, update and remove items of the component, as one undo command (see "Item
editing" in the API conventions). The items are exactly as within the
`component.lp` file (see `~LibraryElementEditor.get`). Without `variant`, the
items are component-level items: `signal` and `variant` (symbol variants,
including their gates; updating a variant replaces all its gates). With
`variant`, the items are `gate` items of that symbol variant (each with its
symbol UUID, placement, suffix and the mapping of all symbol pins to component
signals). Gates of multi-gate components need distinct suffixes (e.g. "A", "B").
Note that updating an item keeps its UUID; signal UUIDs are referenced by
devices and projects, so prefer updating signals over replacing them.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`variant`
    <td>`uuid?`
    <td>UUID of the symbol variant whose gates are modified. If omitted (or
        nil), component-level items are modified.
  <tr>
    <td>`add`
    <td>`[sexpr]` (default: `[]`)
    <td>Items to add.
  <tr>
    <td>`update`
    <td>`[sexpr]` (default: `[]`)
    <td>Items to replace in place, identified by their UUID.
  <tr>
    <td>`remove`
    <td>`[uuid]` (default: `[]`)
    <td>UUIDs of items to remove.
</table>
**Result:** Empty map

---

## Class ~DeviceEditor {#doc_rpc_api_class_DeviceEditorUnstable}

Create and modify devices. The handle is a `~LibraryElementEditor` handle of a
device editor. Use `~LibraryElementEditor` for opening, reading, saving and
closing. Devices have no `edit` method, since their pads are determined by the
package (only their signal assignment is set), and their parts have no UUIDs.

### ~DeviceEditor/create {#doc_rpc_api_method_DeviceEditorUnstable_create}

Create a new device and open it in an editor tab. The device is empty and not
saved yet (it will be saved to the given library by
`~LibraryElementEditor.save`). Permissions: `library:write` for the target
library.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`library`
    <td>`string`
    <td>File path to the local library directory, relative to the workspace
        libraries root folder (it must be located within).
  <tr>
    <td>`name`
    <td>`string`
    <td>Device name.
</table>
**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

---

### ~DeviceEditor/set {#doc_rpc_api_method_DeviceEditorUnstable_set}

Set the metadata and properties of the device. Only the passed properties are
modified.

**Permissions:** `library:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`name`
    <td>`string`
    <td>Name (default locale).
  <tr>
    <td>`description`
    <td>`string`
    <td>Description (default locale).
  <tr>
    <td>`keywords`
    <td>`string`
    <td>Comma-separated keywords (default locale).
  <tr>
    <td>`author`
    <td>`string`
    <td>Author.
  <tr>
    <td>`version`
    <td>`string`
    <td>Version, e.g. "0.1".
  <tr>
    <td>`deprecated`
    <td>`bool`
    <td>Whether the element is deprecated.
  <tr>
    <td>`categories`
    <td>`[uuid]`
    <td>UUIDs of the component categories.
  <tr>
    <td>`component`
    <td>`uuid`
    <td>UUID of the component. Changing it unassigns all pads from signals which
        do not exist in the new component.
  <tr>
    <td>`package`
    <td>`uuid`
    <td>UUID of the package. Changing it re-creates the pinout for the pads of
        the new package (all unassigned). Applied before `pinout`.
  <tr>
    <td>`pinout`
    <td>[`[DevicePadSignal]`](@ref doc_rpc_api_type_DevicePadSignal)
    <td>Signal assignments of pads to modify (pads not contained are kept as
        they are).
  <tr>
    <td>`attributes`
    <td>`[sexpr]`
    <td>Attributes of the device as `attribute` S-expressions (replaces all
        existing attributes).
  <tr>
    <td>`parts`
    <td>`[sexpr]`
    <td>Parts of the device as `part` S-expressions (replaces all existing
        parts).
</table>
**Result:** [`LibraryElementEditorSummary`](@ref doc_rpc_api_type_LibraryElementEditorSummary)

---

## Class ~ProjectEditor {#doc_rpc_api_class_ProjectEditorUnstable}

A project opened in the application.

### ~ProjectEditor/list {#doc_rpc_api_method_ProjectEditorUnstable_list}

List all open projects.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:** None

**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`projects`
    <td>[`[ProjectEditorSummary]`](@ref doc_rpc_api_type_ProjectEditorSummary)
    <td>All open projects, in the order of their editor tabs.
</table>

---

### ~ProjectEditor/create {#doc_rpc_api_method_ProjectEditorUnstable_create}

Create a new project and open it. The project contains no schematic and no board
yet, use `~SchematicEditor.create` and `~BoardEditor.create` to add them.
Permissions: `project:write` for the new project directory, or `project:admin`
(requested from the user) if the client has only `project:read`. Afterwards, the
client has `project:admin` permission for the created project.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`path`
    <td>`string`
    <td>The *.lpp file path, either absolute or relative to the workspace's
        projects directory. Its directory must not exist yet or must be empty.
  <tr>
    <td>`name`
    <td>`string?`
    <td>If provided, the project's name will be set. Otherwise, the file
        basename will be used as project name.
  <tr>
    <td>`license`
    <td>`string?`
    <td>SPDX license identifier of the license to set on the project. Note that
        only a small set of licenses are supported. If omitted, no `LICENSE.txt`
        will be added to the project.
</table>
**Result:** [`ProjectEditorSummary`](@ref doc_rpc_api_type_ProjectEditorSummary)

---

### ~ProjectEditor/open {#doc_rpc_api_method_ProjectEditorUnstable_open}

Open a project by file path. If the project is already open, nothing is changed
and the summary of the already open project is returned. Permissions:
`project:read` for the project, or `project:admin` if `backup` is `discard`.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`path`
    <td>`string`
    <td>The path of the project file (*.lpp or *.lppz), either absolute or
        relative to the workspace's projects directory.
  <tr>
    <td>`backup`
    <td>[`BackupRestoreMode`](@ref doc_rpc_api_type_BackupRestoreMode) (default: `abort`)
    <td>If the project directory contains an auto-save backup (i.e. the
        application crashed while the project was open and had unsaved
        modifications), this flag specifies how to proceed in that case.
</table>
**Result:** [`ProjectEditorSummary`](@ref doc_rpc_api_type_ProjectEditorSummary)

---

### ~ProjectEditor/get {#doc_rpc_api_method_ProjectEditorUnstable_get}

Get details about an open project.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** [`ProjectEditorDetails`](@ref doc_rpc_api_type_ProjectEditorDetails)

---

### ~ProjectEditor/set {#doc_rpc_api_method_ProjectEditorUnstable_set}

Set project metadata and settings.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`name`
    <td>`string`
    <td>Project name.
  <tr>
    <td>`author`
    <td>`string`
    <td>Project author.
  <tr>
    <td>`version`
    <td>`string`
    <td>Project version.
  <tr>
    <td>`attributes`
    <td>`[sexpr]`
    <td>Project attributes as `attribute` S-expressions (replaces all existing
        attributes).
  <tr>
    <td>`locale_order`
    <td>`[string]`
    <td>Locale order. Must be valid locales, e.g. `["de_CH", "en_US"]`.
  <tr>
    <td>`norm_order`
    <td>`[string]`
    <td>Norm order, e.g. `["IEEE 315", "IEC 60617"]`.
</table>
**Result:** [`ProjectEditorDetails`](@ref doc_rpc_api_type_ProjectEditorDetails)

---

### ~ProjectEditor/save {#doc_rpc_api_method_ProjectEditorUnstable_save}

Save project to disk.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** Empty map

---

### ~ProjectEditor/close {#doc_rpc_api_method_ProjectEditorUnstable_close}

Close project. If there are unsaved changes in the project, closing fails unless
`discard` is set (call `save` first, if desired). Permissions: `project:read`,
or `project:admin` to discard unsaved changes (they might have been made by the
user).

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`discard`
    <td>`bool`
    <td>Discard unsaved changes. Requires the `project:admin` permission.
</table>
**Result:** Empty map

---

### ~ProjectEditor/get_circuit {#doc_rpc_api_method_ProjectEditorUnstable_get_circuit}

Get the circuit of the project, i.e. all component instances (with their
designators, values, attributes, assembly options and the nets of their signals)
and all nets (with their names). This is the netlist of the project, e.g. to
look up designators, pins and nets.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`content`
    <td>`sexpr`
    <td>The complete circuit in its current state, as it would be written to the
        `circuit/circuit.lp` file.
</table>

---

### ~ProjectEditor/get_library_element {#doc_rpc_api_method_ProjectEditorUnstable_get_library_element}

Get a library element from the project's own library (the copies of the library
elements used by the project, which may differ from the workspace libraries),
e.g. to look up the signal names of a component or the courtyard of a package
used on a board.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`type`
    <td>[`LibraryElementType`](@ref doc_rpc_api_type_LibraryElementType)
    <td>Type of the library element (only symbol, package, component or device).
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>UUID of the library element.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>UUID of the library element.
  <tr>
    <td>`version`
    <td>`string`
    <td>Version of the library element.
  <tr>
    <td>`name`
    <td>`string`
    <td>Name of the library element (default locale).
  <tr>
    <td>`content`
    <td>`sexpr`
    <td>The complete library element, as stored in its main file within the
        project (e.g. `library/sym/<uuid>/symbol.lp`).
</table>

---

## Class ~Net {#doc_rpc_api_class_NetUnstable}

Add, modify and remove nets (net signals) of a project. The handle is a
`~ProjectEditor` handle. Nets are listed by `~ProjectEditor.get_circuit`.

### ~Net/add {#doc_rpc_api_method_NetUnstable_add}

Add a new, unconnected net to the project (in the default net class). Nets are
connected to pins by adding net segments to schematics (see
`~SchematicEditor.edit`).

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`name`
    <td>`string?`
    <td>Net name (e.g. "VCC"), must not exist yet. If omitted, an automatic name
        is assigned.
</table>
**Result:** [`NetSummary`](@ref doc_rpc_api_type_NetSummary)

---

### ~Net/set {#doc_rpc_api_method_NetUnstable_set}

Rename a net.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The net UUID.
  <tr>
    <td>`name`
    <td>`string?`
    <td>The new net name, must not exist yet. Nil to assign an automatic name.
</table>
**Result:** [`NetSummary`](@ref doc_rpc_api_type_NetSummary)

---

### ~Net/merge {#doc_rpc_api_method_NetUnstable_merge}

Merge a net into another net (e.g. before wiring two pins of different nets
together). All schematic and board items of the merged net are moved to the
target net, then the merged net is removed.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The UUID of the net to merge (which will be removed).
  <tr>
    <td>`into`
    <td>`uuid`
    <td>The UUID of the net to merge into (which will be kept).
</table>
**Result:** [`NetSummary`](@ref doc_rpc_api_type_NetSummary)

---

### ~Net/remove {#doc_rpc_api_method_NetUnstable_remove}

Remove a net. Fails if the net is still in use (i.e. connected to any pin or
contained in any schematic or board).

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The net UUID.
</table>
**Result:** Empty map

---

## Class ~ComponentInstance {#doc_rpc_api_class_ComponentInstanceUnstable}

Modify and remove the component instances (parts) of a project's circuit. The
handle is a `~ProjectEditor` handle. Component instances are listed by
`~ProjectEditor.get_circuit` and created by `~SymbolInstance.add` (together with
their first symbol).

### ~ComponentInstance/set {#doc_rpc_api_method_ComponentInstanceUnstable_set}

Set properties of a component instance. Only the passed properties are modified.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The component instance UUID.
  <tr>
    <td>`name`
    <td>`string`
    <td>The designator, e.g. "R1". Must be unique in the project.
  <tr>
    <td>`value`
    <td>`string`
    <td>The value, e.g. "{{RESISTANCE}}" or "LM358".
  <tr>
    <td>`attributes`
    <td>`[sexpr]`
    <td>The attributes as `attribute` S-expressions (replaces all existing
        attributes).
  <tr>
    <td>`device`
    <td>`uuid?`
    <td>Library device UUID of the assembly option (replaces all existing
        assembly options by a single one). Nil to remove all assembly options
        (no device chosen). The board device is not changed by this, see
        `~DeviceInstance.set`. Setting a device requires the `library:read`
        permission additionally.
  <tr>
    <td>`part`
    <td>`Part?`
    <td>The part of the assembly option (only relevant together with `device`).
        Nil or omitted for none.
</table>
**Result:** Empty map

---

### ~ComponentInstance/remove {#doc_rpc_api_method_ComponentInstanceUnstable_remove}

Remove a component instance from the project, including all its symbols (with
the wires attached to their pins) in all schematics and its devices (with the
traces attached to their pads) in all boards.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The component instance UUID.
</table>
**Result:** Empty map

---

## Class ~SchematicEditor {#doc_rpc_api_class_SchematicEditorUnstable}

A schematic sheet of an open project. The handles are obtained from
`~ProjectEditor.get`. A handle becomes invalid when the schematic is removed or
the project is closed. All modifications are done on the project's undo stack.

### ~SchematicEditor/create {#doc_rpc_api_method_SchematicEditorUnstable_create}

Create a new schematic sheet, adding it to the project.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`name`
    <td>`string`
    <td>The schematic name, e.g. "Power Supply".
  <tr>
    <td>`show`
    <td>`bool` (default: `True`)
    <td>Open the new schematic in a tab of the current window and switch to it
        (like the "New Sheet" action does), so the user can watch it.
</table>
**Result:** [`SchematicEditorSummary`](@ref doc_rpc_api_type_SchematicEditorSummary)

---

### ~SchematicEditor/get {#doc_rpc_api_method_SchematicEditorUnstable_get}

Get the content of a schematic.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** [`SchematicEditorDetails`](@ref doc_rpc_api_type_SchematicEditorDetails)

---

### ~SchematicEditor/remove {#doc_rpc_api_method_SchematicEditorUnstable_remove}

Remove the schematic sheet from the project, including all its content.
Components whose last symbol is removed are removed from the circuit as well.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** Empty map

---

### ~SchematicEditor/edit {#doc_rpc_api_method_SchematicEditorUnstable_edit}

Add, update and remove items of the schematic, as one undo command (see "Item
editing" in the API conventions). The items are exactly as within the
`schematic.lp` file (see `get`). Supported S-expression types for `add`:
`netsegment`, `polygon` and `text`. For `update`: `polygon` and `text` (net
segments can not be updated in place: to modify one, add the new one with a new
UUID and remove the old one in the same call; the new one must connect all pins
of the old one, and these pins keep their net and their board traces). Net
segments: Each segment belongs to one existing net (see `~Net.add`), and
contains junctions, lines and labels. Line ends refer to a junction of the same
segment or to a symbol pin (`(symbol <symbol-uuid>) (pin <lib-pin-uuid>)`),
which allows to draw any kind of wire, from pin to pin or between many pins.
Pins which are not connected to any net yet are connected to the net of the
segment automatically. Pins which are connected to another net cause an error
(use `~Net.merge` first). All lines at a pin must be in the same segment:
existing segments (of the same net) with lines at pins of a new segment are
merged into the new segment, so wires, labels or supply symbols can be added to
already wired pins. All lines of a segment must be connected to each other (this
is not checked). `remove` accepts UUIDs of symbols (the symbol and the wires
attached to its pins are removed; the component is removed when its last symbol
is removed), net segments, lines, labels and junctions within net segments
(remaining wires are split into separate net segments automatically), polygons
and texts. Pins which lose their last wire are disconnected from their net,
which also removes the board traces attached to the corresponding pads. All net
segments modified by this call are cleaned up like the wire tool does (merge
redundant junctions and collinear lines, remove zero-length lines, split lines
at junctions on their path). This may change or remove junctions and lines
passed in `add`. The UUIDs of new items (incl. junctions, lines and labels of
net segments) must be unique within the schematic.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`add`
    <td>`[sexpr]` (default: `[]`)
    <td>Items to add.
  <tr>
    <td>`update`
    <td>`[sexpr]` (default: `[]`)
    <td>Items to replace in place, identified by their UUID.
  <tr>
    <td>`remove`
    <td>`[uuid]` (default: `[]`)
    <td>UUIDs of items to remove.
</table>
**Result:** Empty map

---

### ~SchematicEditor/show {#doc_rpc_api_method_SchematicEditorUnstable_show}

Show the schematic to the user: open it in a tab of the current window (if not
open yet) and switch to that tab. Useful to let the user watch the modifications
done through the API live.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** Empty map

---

## Class ~SymbolInstance {#doc_rpc_api_class_SymbolInstanceUnstable}

Read, add and place the symbol instances of a schematic. The handle is a
`~SchematicEditor` handle, the symbols are addressed by UUID. Symbols are
removed by `~SchematicEditor.edit` (or together with their component by
`~ComponentInstance.remove`). Component properties (designator, value,
attributes, device) are modified by `~ComponentInstance.set`.

### ~SymbolInstance/list {#doc_rpc_api_method_SymbolInstanceUnstable_list}

List all symbol instances of a schematic, with their pins.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`symbols`
    <td>[`[SymbolInstanceDetails]`](@ref doc_rpc_api_type_SymbolInstanceDetails)
    <td>All symbol instances.
</table>

---

### ~SymbolInstance/set {#doc_rpc_api_method_SymbolInstanceUnstable_set}

Move, rotate or mirror a symbol instance. Only the passed properties are
modified. Wires attached to the pins follow them (but are not re-routed, update
the net segments afterwards if needed).

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`uuid`
    <td>`uuid`
    <td>The symbol instance UUID.
  <tr>
    <td>`position`
    <td>`Point`
    <td>The symbol position.
  <tr>
    <td>`rotation`
    <td>`Angle`
    <td>The symbol rotation.
  <tr>
    <td>`mirror`
    <td>`bool`
    <td>Whether the symbol is mirrored.
</table>
**Result:** [`SymbolInstanceDetails`](@ref doc_rpc_api_type_SymbolInstanceDetails)

---

### ~SymbolInstance/add {#doc_rpc_api_method_SymbolInstanceUnstable_add}

Add a new component to the circuit, and its first gate as symbol to the
schematic (the library elements are copied into the project library
automatically). For components with several gates, add the other gates with
`add_gate`.

**Permissions:** `project:write`, `library:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`component`
    <td>`uuid`
    <td>Library component UUID.
  <tr>
    <td>`representation`
    <td>`uuid`
    <td>Library component symbol variant UUID.
  <tr>
    <td>`gate`
    <td>`uuid`
    <td>Gate UUID (of the symbol variant).
  <tr>
    <td>`device`
    <td>`uuid?`
    <td>Library device UUID. If provided, the component becomes a real
        (assembled) part. If omitted, no device is chosen yet.
  <tr>
    <td>`part`
    <td>`Part?`
    <td>The part to add (only relevant together with `device`).
  <tr>
    <td>`name`
    <td>`string`
    <td>The designator, e.g. "R1". If omitted, the next free designator is
        assigned automatically.
  <tr>
    <td>`value`
    <td>`string`
    <td>The value. If omitted, the default value of the component is used.
  <tr>
    <td>`attributes`
    <td>`[sexpr]`
    <td>The attributes of the component instance as `attribute` S-expressions
        (replaces all of them). If omitted, the default attributes of the
        component are used.
  <tr>
    <td>`position`
    <td>`Point`
    <td>The symbol position.
  <tr>
    <td>`rotation`
    <td>`Angle` (default: `0`)
    <td>The symbol rotation.
  <tr>
    <td>`mirror`
    <td>`bool` (default: `false`)
    <td>Whether the symbol is mirrored.
</table>
**Result:** [`SymbolInstanceDetails`](@ref doc_rpc_api_type_SymbolInstanceDetails)

---

### ~SymbolInstance/add_gate {#doc_rpc_api_method_SymbolInstanceUnstable_add_gate}

Add a symbol of an already existing component (i.e. another gate of a multi-gate
component) to the schematic.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`component`
    <td>`uuid`
    <td>Component instance UUID.
  <tr>
    <td>`gate`
    <td>`uuid`
    <td>Gate UUID (of the component instance's symbol variant). Each gate can be
        placed only once.
  <tr>
    <td>`position`
    <td>`Point`
    <td>The symbol position.
  <tr>
    <td>`rotation`
    <td>`Angle` (default: `0`)
    <td>The symbol rotation.
  <tr>
    <td>`mirror`
    <td>`bool` (default: `false`)
    <td>Whether the symbol is mirrored.
</table>
**Result:** [`SymbolInstanceDetails`](@ref doc_rpc_api_type_SymbolInstanceDetails)

---

## Class ~BoardEditor {#doc_rpc_api_class_BoardEditorUnstable}

A board of an open project. The handles are obtained from `~ProjectEditor.get`.
A handle becomes invalid when the board is removed or the project is closed. All
modifications are done on the project's undo stack.

### ~BoardEditor/create {#doc_rpc_api_method_BoardEditorUnstable_create}

Create a new board, adding it to the project. The board is empty (no outline, no
devices) and has the default settings.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`name`
    <td>`string`
    <td>The board name, e.g. "default".
  <tr>
    <td>`show`
    <td>`bool` (default: `True`)
    <td>Open the new board in a tab of the current window and switch to it (like
        the "New Board" action does), so the user can watch it.
</table>
**Result:** [`BoardEditorSummary`](@ref doc_rpc_api_type_BoardEditorSummary)

---

### ~BoardEditor/get {#doc_rpc_api_method_BoardEditorUnstable_get}

Get the content of a board.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** [`BoardEditorDetails`](@ref doc_rpc_api_type_BoardEditorDetails)

---

### ~BoardEditor/set {#doc_rpc_api_method_BoardEditorUnstable_set}

Set board settings. Only the passed properties are modified.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`name`
    <td>`string`
    <td>The board name.
  <tr>
    <td>`inner_layers`
    <td>`int`
    <td>Number of inner copper layers (0 for a 2-layer board).
  <tr>
    <td>`thickness`
    <td>`Length`
    <td>PCB thickness.
  <tr>
    <td>`design_rules`
    <td>`sexpr`
    <td>The design rules (defaults for new traces and vias, stop mask, solder
        paste, ...) as `design_rules` node, as contained in the `get` result. To
        change single values, modify the node from `get` and pass it back (all
        values are replaced).
  <tr>
    <td>`drc_settings`
    <td>`sexpr`
    <td>The DRC settings (minimum clearances, widths, drill diameters, ...) as
        `design_rule_check` node, as contained in the `get` result. To change
        single values (e.g. the minimum copper clearance), modify the node from
        `get` and pass it back (all values are replaced; contained message
        approvals are ignored).
</table>
**Result:** Empty map

---

### ~BoardEditor/remove {#doc_rpc_api_method_BoardEditorUnstable_remove}

Remove the board from the project.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** Empty map

---

### ~BoardEditor/edit {#doc_rpc_api_method_BoardEditorUnstable_edit}

Add, update and remove items of the board, as one undo command (see "Item
editing" in the API conventions). The items are exactly as within the `board.lp`
file (see `get`). Devices are added and placed by `~DeviceInstance` instead.
Without `device`, the supported S-expression types are `netsegment`, `plane`,
`zone` (keep-out zones), `polygon` (including the board outline on layer
`brd_outlines` and cutouts on layer `brd_cutouts`), `stroke_text` and `hole`
(non-plated holes). With `device`, the items are `stroke_text` items of that
device (e.g. to move, resize or hide its name and value texts). Net segments:
Each segment belongs to one net (or none) and contains vias, junctions and
traces. Trace ends refer to a junction or via of the same segment, or to a
device pad (`(device <component-uuid>) (pad <footprint-pad-uuid>)`). Pads must
belong to the net of the segment, otherwise the call fails. All traces attached
to a pad must be in the same segment, so existing segments with traces attached
to pads used by an added (or updated) segment are merged into it automatically.
To modify a route, read the segment with `get`, modify it and pass it in
`update`. In contrast to other editing methods, `remove` is applied first (then
`add` and `update`), so a segment can be replaced by removing it and adding the
new one in the same call. `remove` accepts UUIDs of devices (i.e. component
instance UUIDs; the device is removed from the board only), net segments, vias,
traces and junctions within net segments (remaining traces are split into
separate net segments automatically), planes, zones, polygons, stroke texts
(with `device`: device texts) and holes. All net segments modified by this call
are cleaned up like the trace tool does (merge redundant junctions and collinear
traces, remove zero-length traces, split traces at junctions on their path).
This may change or remove junctions and traces passed in `add`. The UUIDs of new
items (incl. pads, vias, junctions and traces of net segments) must be unique
within the board.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`device`
    <td>`uuid?`
    <td>UUID of the device (i.e. of its component instance) whose texts are
        modified. If omitted (or nil), board items are modified.
  <tr>
    <td>`add`
    <td>`[sexpr]` (default: `[]`)
    <td>Items to add.
  <tr>
    <td>`update`
    <td>`[sexpr]` (default: `[]`)
    <td>Items to replace in place, identified by their UUID.
  <tr>
    <td>`remove`
    <td>`[uuid]` (default: `[]`)
    <td>UUIDs of items to remove.
</table>
**Result:** Empty map

---

### ~BoardEditor/get_pads {#doc_rpc_api_method_BoardEditorUnstable_get_pads}

Get all pads of the board with their geometry in board coordinates (e.g. to find
positions for traces, or to check for overlaps).

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`pads`
    <td>[`[BoardPad]`](@ref doc_rpc_api_type_BoardPad)
    <td>All pads of the board.
</table>

---

### ~BoardEditor/get_airwires {#doc_rpc_api_method_BoardEditorUnstable_get_airwires}

Get all unrouted connections of the board (the air wires, which are rebuilt
before returning them).

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`airwires`
    <td>[`[BoardAirWire]`](@ref doc_rpc_api_type_BoardAirWire)
    <td>All air wires of the board.
</table>

---

### ~BoardEditor/rebuild_planes {#doc_rpc_api_method_BoardEditorUnstable_rebuild_planes}

Rebuild (fill) all planes of the board, and wait until it finished. Call this
before generating production data if planes have been added or modified. The DRC
rebuilds the planes automatically.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** Empty map

---

### ~BoardEditor/show {#doc_rpc_api_method_BoardEditorUnstable_show}

Show the board to the user: open it in a tab of the current window (if not open
yet) and switch to that tab. Useful to let the user watch the modifications done
through the API live.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`view_3d`
    <td>`bool`
    <td>Show the 3D view instead of the 2D view.
</table>
**Result:** Empty map

---

### ~BoardEditor/order {#doc_rpc_api_method_BoardEditorUnstable_order}

Order the PCB, like the "Order" panel of the application does: The project is
saved (only with a stable file format), exported as a `*.lppz` file (without the
output directory, logs, user settings and other boards) and uploaded to the API
server configured in the workspace settings. The order process is then continued
in the web browser, at the returned URL. No rule checks are run, the client is
responsible to check the project before ordering. The request is pending until
the upload succeeded or failed (with progress notifications), the error message
of a failure is returned in the error detail.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`open_browser`
    <td>`bool` (default: `True`)
    <td>Open the returned URL in the web browser after a successful upload.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`redirect_url`
    <td>`string`
    <td>The URL where the order process is continued in the web browser (e.g. to
        choose the manufacturer and the options).
</table>

---

## Class ~DeviceInstance {#doc_rpc_api_class_DeviceInstanceUnstable}

Add and place the devices (footprints) of component instances on a board. The
handle is a `~BoardEditor` handle, devices are addressed by the UUID of their
component instance. Devices are removed by `~BoardEditor.edit`.

### ~DeviceInstance/add {#doc_rpc_api_method_DeviceInstanceUnstable_add}

Add the device of a component instance to the board (the library elements are
copied into the project library automatically). Each component instance can be
added only once per board. Its name and value texts are taken from the
footprint.

**Permissions:** `project:write`, `library:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`component`
    <td>`uuid`
    <td>The UUID of the component instance.
  <tr>
    <td>`device`
    <td>`uuid?`
    <td>The UUID of the library device. If omitted, the device of the component
        instance's assembly option is used (fails if there is none).
  <tr>
    <td>`footprint`
    <td>`uuid?`
    <td>The UUID of the package footprint. If omitted, the default footprint is
        used.
  <tr>
    <td>`position`
    <td>`Point`
    <td>The device position.
  <tr>
    <td>`rotation`
    <td>`Angle` (default: `0`)
    <td>The device rotation.
  <tr>
    <td>`mirror`
    <td>`bool` (default: `false`)
    <td>Whether to place the device on the bottom side.
</table>
**Result:** [`DeviceInstanceDetails`](@ref doc_rpc_api_type_DeviceInstanceDetails)

---

### ~DeviceInstance/set {#doc_rpc_api_method_DeviceInstanceUnstable_set}

Move, rotate, flip or replace a device. Only the passed properties are modified.
Traces attached to the pads follow them (but are not re-routed). Replacing the
device or footprint removes traces of pads which do not exist anymore.

**Permissions:** `project:write`, `library:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`component`
    <td>`uuid`
    <td>The UUID of the component instance.
  <tr>
    <td>`device`
    <td>`uuid`
    <td>The UUID of the library device.
  <tr>
    <td>`footprint`
    <td>`uuid`
    <td>The UUID of the package footprint.
  <tr>
    <td>`position`
    <td>`Point`
    <td>The device position.
  <tr>
    <td>`rotation`
    <td>`Angle`
    <td>The device rotation.
  <tr>
    <td>`mirror`
    <td>`bool`
    <td>Whether the device is on the bottom side.
  <tr>
    <td>`locked`
    <td>`bool`
    <td>Whether the device is locked.
</table>
**Result:** [`DeviceInstanceDetails`](@ref doc_rpc_api_type_DeviceInstanceDetails)

---

## Class ~UndoStack {#doc_rpc_api_class_UndoStackUnstable}

The undo stack of an open document. The handle is either a `~ProjectEditor`
handle (for the project including all its schematics and boards) or a
`~LibraryElementEditor` handle.

### ~UndoStack/get {#doc_rpc_api_method_UndoStackUnstable_get}

Get the state of the undo stack. Permissions: `project:read` resp.
`library:read` for the project or library of the object.

**Permissions:** `custom`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** [`UndoStackDetails`](@ref doc_rpc_api_type_UndoStackDetails)

---

### ~UndoStack/undo {#doc_rpc_api_method_UndoStackUnstable_undo}

Undo the last command, then return the new state. If there is nothing to undo,
the command fails with an error. Permissions: `project:write` resp.
`library:write` for the project or library of the object.

**Permissions:** `custom`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** [`UndoStackDetails`](@ref doc_rpc_api_type_UndoStackDetails)

---

### ~UndoStack/redo {#doc_rpc_api_method_UndoStackUnstable_redo}

Redo the last undone the last command, then return the new state. If there is
nothing to redo, the command fails with an error. Permissions: `project:write`
resp. `library:write` for the project or library of the object.

**Permissions:** `custom`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:** [`UndoStackDetails`](@ref doc_rpc_api_type_UndoStackDetails)

---

## Class ~RuleCheck {#doc_rpc_api_class_RuleCheckUnstable}

Various kinds of rule checks - library element checks, electrical rule check
(ERC), and design rule check (DRC). The handle determines the check: a
`~LibraryElementEditor` handle runs the library element checks, a
`~ProjectEditor` handle the ERC, and a `~BoardEditor` handle the DRC (which
rebuilds the planes first).

### ~RuleCheck/run {#doc_rpc_api_method_RuleCheckUnstable_run}

Runs the check and return all emitted messages, together with their approved
state. Permissions: `project:read` resp. `library:read` for the project or
library of the object.

**Permissions:** `custom`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`quick`
    <td>`bool`
    <td>Run only the most important checks, not the complete suite of checks.
        This is much faster than the full check, but will return only a partial
        result. This flag is only supported for the DRC, not for the other
        checks.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`messages`
    <td>[`[RuleCheckMessage]`](@ref doc_rpc_api_type_RuleCheckMessage)
    <td>
</table>

---

### ~RuleCheck/set {#doc_rpc_api_method_RuleCheckUnstable_set}

Set the approved state of multiple messages (bulk setter). The handles of a
previous `run()` call are only valid as long as the messages did not change.
Handles of non-existent messages are rejected (for the DRC, the messages of the
last run are considered). Permissions: `project:write` resp. `library:write` for
the project or library of the object.

**Permissions:** `custom`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`messages`
    <td>`[handle]`
    <td>The object handles of the messages to modify.
  <tr>
    <td>`approved`
    <td>`bool`
    <td>The approved state to set on all given messages.
</table>
**Result:** Empty map

---

## Class ~GraphicsExport {#doc_rpc_api_class_GraphicsExportUnstable}

Provides access to 2D renderings of schematics, boards and library elements,
e.g. to review a design visually. The handle determines what is rendered: a
`~SchematicEditor` handle renders the schematic sheet, a `~BoardEditor` handle
the board, and a `~LibraryElementEditor` handle a symbol or a package footprint
(other library element types are not supported).

### ~GraphicsExport/get_layers {#doc_rpc_api_method_GraphicsExportUnstable_get_layers}

Get all layers (color roles) which can be rendered for the given object, with
their default colors, in their default paint order (top-most first).
Permissions: `project:read` resp. `library:read` for the project or library of
the object.

**Permissions:** `custom`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`realistic`
    <td>`bool` (default: `false`)
    <td>If true, get the layers of the realistic rendering. Only supported for
        boards.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`layers`
    <td>[`[GraphicsExportLayer]`](@ref doc_rpc_api_type_GraphicsExportLayer)
    <td>All available layers, each with its default color.
</table>

---

### ~GraphicsExport/run {#doc_rpc_api_method_GraphicsExportUnstable_run}

Render a schematic sheet, a board, a symbol or a package footprint into image
files (or a PDF), returned as binary blobs (to write files into the project, use
`~OutputJobs`). Rendering errors which allow a partial rendering are streamed in
a notification (`errors`); if nothing can be rendered, an RPC error is returned
instead. Permissions: `project:read` resp. `library:read` for the project or
library of the object.

**Permissions:** `custom`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`format`
    <td>`string` (default: `png`)
    <td>Image format ("png", "jpg", "svg", "pdf", ...).
  <tr>
    <td>`dpi`
    <td>`int` (default: `300`)
    <td>Resolution in pixels per inch (for pixmap formats). May be reduced
        automatically, see `max_size`.
  <tr>
    <td>`max_size`
    <td>`int` (default: `4096`)
    <td>Maximum size of the longest image side in pixels (for pixmap formats),
        in the range 1..8192. If the image would be larger at the requested
        `dpi`, the resolution is reduced accordingly (see the `dpi` result).
        Useful to limit the amount of data, e.g. for AI agents.
  <tr>
    <td>`region`
    <td>`[Point]`
    <td>Region to render, as two opposite corners `[<Point>, <Point>]` in scene
        coordinates (e.g. to render a detail at a high DPI). If omitted, the
        bounding rectangle of the whole content is rendered.
  <tr>
    <td>`layers`
    <td>[`[GraphicsExportLayer]`](@ref doc_rpc_api_type_GraphicsExportLayer)
    <td>Layers to render, ordered from top-most to bottom-most (later layers are
        painted below earlier ones). If omitted, all default layers with their
        default colors are rendered (see `get_layers`).
  <tr>
    <td>`footprint`
    <td>`uuid?`
    <td>The footprint to render (only for package editors). If omitted, the
        footprint currently shown in the editor is rendered.
  <tr>
    <td>`flip`
    <td>`bool` (default: `false`)
    <td>If true, the rendering is mirrored horizontally, i.e. shows the bottom
        side as seen from below. Only supported for boards.
  <tr>
    <td>`realistic`
    <td>`bool` (default: `false`)
    <td>If true, a realistic rendering will be done (solder resist, silkscreen,
        copper finish). Only supported for boards.
  <tr>
    <td>`background`
    <td>`string` (default: `#00000000`)
    <td>Hex RGB(A) background color.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`files`
    <td>`[binary]`
    <td>Output files (image or PDF) in the requested format as binary blobs.
  <tr>
    <td>`regions`
    <td>[`[GraphicsExportRegion]`](@ref doc_rpc_api_type_GraphicsExportRegion)
    <td>The scene region represented by each output file (same order as
        `files`), e.g. to map pixels back to scene coordinates.
  <tr>
    <td>`dpi`
    <td>`int`
    <td>The resolution which was actually used (lower than the requested one if
        limited by `max_size`).
  <tr>
    <td>`errors`
    <td>`[string]`
    <td>Any occurred rendering errors if the image could be rendered partially
        (delivered in a notification before the response).
</table>

---

## Class ~OutputJobs {#doc_rpc_api_class_OutputJobsUnstable}

Generate production data (Gerber/Excellon, PDFs, pick&place, BOM, archives, ...)
with the output jobs of a project. The handle is a `~ProjectEditor` handle.

### ~OutputJobs/list {#doc_rpc_api_method_OutputJobsUnstable_list}

List all output jobs of the project.

**Permissions:** `project:read`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`jobs`
    <td>[`[OutputJobSummary]`](@ref doc_rpc_api_type_OutputJobSummary)
    <td>All output jobs, in their configured order.
</table>

---

### ~OutputJobs/add_defaults {#doc_rpc_api_method_OutputJobsUnstable_add_defaults}

Add the default set of output jobs to the project (the same as the output jobs
dialog of the application adds) to a project which has no output jobs yet (fails
otherwise). The jobs are added as one undo command; save the project to keep
them.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`jobs`
    <td>[`[OutputJobSummary]`](@ref doc_rpc_api_type_OutputJobSummary)
    <td>All output jobs of the project afterwards.
</table>

---

### ~OutputJobs/run {#doc_rpc_api_method_OutputJobsUnstable_run}

Run output jobs, writing the files into the output directory of the project.
Note that planes are not rebuilt automatically, call
`~BoardEditor.rebuild_planes` before if needed. This blocks the application
until all jobs are finished, which may take some time.

**Permissions:** `project:write`

**Since:** 2.2.0

**Params:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`obj`
    <td>`handle`
    <td>The opaque receiver handle of this method.
  <tr>
    <td>`jobs`
    <td>`[uuid]`
    <td>UUIDs of the jobs to run. If omitted, all jobs of the project are run.
</table>
**Result:**

<table>
  <tr>
    <th>Name
    <th>Type
    <th>Description
  <tr>
    <td>`directory`
    <td>`string`
    <td>Absolute path to the output directory.
  <tr>
    <td>`paths`
    <td>`[string]`
    <td>Absolute paths of all written files.
  <tr>
    <td>`warnings`
    <td>`[string]`
    <td>Warnings emitted while running the jobs.
</table>

---

