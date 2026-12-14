RPC Interface Guidelines {#doc_rpc_guidelines}
==============================================

[TOC]

This page documents the conventions which the RPC interface follows, as a
guide for **developers** of the interface (i.e. everyone implementing or
designing RPC commands in LibrePCB). **Users** of the interface should
consult @ref doc_rpc_interface (protocol) and @ref doc_rpc_api (reference)
instead.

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
object check the whole scope or a directory with `ctx.access.require()`.

The checks throw if the permission is denied. If the user is asked, they
abort the handler, and **the whole handler is executed again** once the
user allowed it. Therefore **no side effects must happen before the
permission checks** (or they must be reverted).

Handlers run on the **GUI thread** and must **never block**. Long-running
work must be done asynchronously.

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
