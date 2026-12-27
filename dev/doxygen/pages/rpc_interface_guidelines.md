RPC Interface Guidelines {#doc_rpc_guidelines}
==============================================

[TOC]

This page documents the conventions which the RPC interface follows, as a
guide for **developers** of the interface (i.e. everyone implementing or
designing RPC commands in LibrePCB). **Users** of the interface should
consult @ref doc_rpc_interface (protocol) and @ref doc_rpc_api (reference)
instead.

# Stability & Compatibility

Clients are external applications, so their version is not under our
control: old clients shall keep working with new LibrePCB versions and
vice versa. The rules for clients are documented in
@ref doc_rpc_interface_stability; developers of the interface have to
follow these rules:

- **New API is unstable first:** New classes are specified in
  `rpc/api/<class_name>_unstable.yml`, with the class name prefixed by `~`
  (e.g. `"~UndoStack"`).
- **Stabilizing** is a conscious, reviewed step: Design the stable method
  in the stable class (`rpc/api/<class_name>.yml`), with its own `since` if
  the class existed already. Its name and shape may differ from the unstable
  one.
- **Stable classes must not use** the type `sexpr` (it depends on the file
  format) or types defined in unstable files (enforced by `rpc/gen.py`).
- **Only backwards compatible changes** to existing methods: new
  *optional* parameters whose default keeps the previous behavior, new
  result fields, new enum values in results. Never remove or rename
  anything, make parameters required, change types, units or semantics,
  remove result fields or remove accepted enum values.
- **Breaking changes are made by adding a new method** instead (preferably
  with a new descriptive name, otherwise with a `_v2` suffix). This applies
  to unstable methods as well, whenever possible. Old stable methods are
  removed only in major releases (after being deprecated for at least one
  release), unstable ones may be removed in any minor release (preferably
  after being deprecated for one release).
- **Error codes are never reused**, even if the method which introduced
  one has been removed.
- **Type names are not part of the wire format**, so structs and enums may
  be renamed at any time (e.g. if a stable variant needs the name).
- The **protocol version** in `rpc/api/api.yml` covers only the wire
  protocol and is never bumped for API changes.

# Handler Implementation

**Important:** All command handlers have to check the permissions themselves,
using the following pattern:

```cpp
void BoardEditorRpc::set(RpcContext& ctx, RpcRequest& request) {
  // 1. Get the object (checking the permission) and parse the arguments.
  auto& editor = getObject<BoardEditor>(ctx, request, RpcLevel::Write);
  const auto name = getOptionalArg<ElementName>(request, "name");

  // 2. Execute the command.
  ...
}
```

`getObject()` (see `rpc/api/rpchelpers.h`) resolves an object
handle and checks the permission for its project or library. For objects
which are resolved otherwise, use `requireObject()`. Methods without an
object check the whole scope or a directory with `ctx.perms.require()`.

The checks throw if the permission is denied. If the user is asked, they
abort the handler, and **the whole handler is executed again** once the
user allowed it. Therefore **no side effects must happen before the
permission checks** (or they must be reverted).

Handlers run on the **GUI thread** and must **never block**. Long-running
work must be done asynchronously: Make the request asynchronous with
`request.makeAsync()` and connect the continuations (e.g. to the signals of
the long-running operation) with the request as context object. **Each
continuation which might throw must run its code within `request.run()`**,
which replies thrown errors just like for the synchronous part of the
handler (an exception escaping into the Qt event loop would terminate the
application). This is not needed for code which cannot throw, e.g. just
calling `request.send()`:

```cpp
QObject::connect(&drc, &BoardDesignRuleCheck::finished, &request,
                 [&request](const BoardDesignRuleCheck::Result& result) {
                   request.run([&]() {
                     request.send(buildResult(result));  // Might throw.
                   });
                 });
```

Handlers should not run nested event loops (e.g. modal dialogs or
`processEvents()`). If they do anyway, other requests received in the
meantime are not executed before the handler returned, but user
interactions may still modify or delete objects used by the handler.

# Payload Conventions

The commands follow one uniform read pattern, which applies identically to
every object class (projects, schematics, boards, ...):

- Every object class exposes exactly one **`get` member method** returning
  the *details*: its summary plus everything else which is **cheaply
  computable** about the object itself (child summaries, state), so that
  one call yields a complete picture for everyday use. The payload is
  bounded by the object's own size — never the whole project graph.
- **Cheap** means: values which are already held in memory, no scans, no
  blocking work, no data which needs to be computed. Anything not cheap is
  a separate command, never a payload field.
- **Summaries** (returned by `list` methods and embedded in a parent's
  `get` result) carry the minimum to *identify, display and decide*:
  the object handle, name, path and dirty-style state flags. They never
  contain nested collections.

# Enumeration Conventions

Collections of objects have exactly **one enumeration point**, chosen by
their owner:

- The **root collection** (currently: the open projects) is enumerated by
  a **static `list` method** on its class, since no parent exists to ask.
- **Small, bounded child collections** (currently: the schematics and
  boards of a project) are enumerated by their **parent's `get` result**,
  which embeds child summaries — including the child handles.
- **Large or volatile child collections** get their own **`list` member
  method** on the child class (with the parent's handle in `obj`).

# Non-Goals

The following are deliberately *not* part of the interface; do not add
them speculatively:

- **Numeric detail levels** (e.g. a `details` argument with 0 = minimum,
  1 = summary, ...). Depth is modeled with **more object classes**
  (e.g. `Schematic.get`), not with payload variants.
- **Field projection** (`fields` arguments) and **expansion** arguments
  (`include`). The protocol is local, so payload sizes are irrelevant;
  the summaries keep responses small where it matters.
- **Pagination before it is needed**.
