Process Instance File {#doc_instance_file}
==========================================

[TOC]

Every running LibrePCB application announces itself with an *instance file*
in a per-user directory. It allows other processes to detect running
instances, and provides the information needed to communicate with them
(e.g. the port of the @ref doc_rpc_interface).

# Directory {#doc_instance_file_directory}

The application writes its instance file to the first location of the
following table which applies to it. Readers shall scan *all* candidate
directories of their platform, since the application might run in a
sandbox:

<table>
  <tr>
    <th>Platform
    <th>Directory
  <tr>
    <td>Linux, *BSD, Solaris etc.
    <td>`$XDG_RUNTIME_DIR/LibrePCB/instances/`<br>
        or if `XDG_RUNTIME_DIR` is not set:
        `${TMPDIR:-/tmp}/runtime-$USER/LibrePCB/instances/`
  <tr>
    <td>Flatpak (as seen by the host)
    <td>`$XDG_RUNTIME_DIR/app/org.librepcb.LibrePCB/LibrePCB/instances/`
  <tr>
    <td>Snap (as seen by the host)
    <td>`$XDG_RUNTIME_DIR/snap.librepcb/LibrePCB/instances/`
  <tr>
    <td>macOS
    <td>`$TMPDIR/LibrePCB/instances/`
  <tr>
    <td>Windows
    <td>`%%TEMP%\LibrePCB\instances\`
</table>

If `XDG_RUNTIME_DIR` is not set in the reader's environment (e.g. in a
container), readers should also scan `/run/user/<uid>/` (the default of
systemd) instead of `$XDG_RUNTIME_DIR/`.

The directory is created with permissions 0700 and the files with 0600 (on
Unix), i.e. only the current user can access them.

# Files {#doc_instance_file_files}

Every instance creates two files named after its session identifier:

- `<session>.json`: The content (see below). It is replaced atomically
  (temporary file + rename) whenever it changes, so readers never read a
  partially written file. On Windows, keep the file open only briefly
  (the application cannot replace it while it is open).
- `<session>.json.lock`: An empty file which is locked by the application
  as long as it is running (`flock()` on Unix, `LockFileEx()` on Windows).
  The operating system releases the lock when the process terminates,
  even if it crashed. So if a reader *can* acquire the lock (e.g.
  `fcntl.flock(fd, LOCK_EX | LOCK_NB)` in Python), the instance file is
  stale and must be ignored. Readers must release the lock again
  immediately and must not delete any files (stale files are cleaned up
  by the next application instance).

The instance file is created when the application has opened the workspace,
updated whenever the content needs to be changed, and removed when the
application exits. The lock file is only created and removed, but never
updated.

# Content {#doc_instance_file_content}

A JSON object with the following members:

```json
{
  "pid": 4711,
  "session": "783ea436-b2bc-4a1e-95a1-d5600c4a26d6",
  "secret": "<64 hex characters>",
  "version": "2.2.0-rc1",
  "workspace": "/home/user/LibrePCB-Workspace",
  "rpc_port": 41235
}
```

<table>
  <tr>
    <th>Member
    <th>Description
  <tr>
    <td>`pid`
    <td>The process ID. Informational only — within a sandbox (e.g.
        Flatpak) it is the PID in the sandbox's PID namespace.
  <tr>
    <td>`session`
    <td>The session ID of the process (arbitrary string).
  <tr>
    <td>`secret`
    <td>The instance secret: 32 random bytes, hex encoded. It must
        never be transmitted, but is used to prove the identity of
        both sides of a connection to the instance (e.g. see
        @ref doc_rpc_interface_handshake).
  <tr>
    <td>`version`
    <td>The application version.
  <tr>
    <td>`workspace`
    <td>The path to the opened workspace, e.g. to choose between
        several instances.
  <tr>
    <td>`rpc_port`
    <td>The TCP port of the RPC server (see @ref doc_rpc_interface),
        or `null` if the RPC server is disabled.
</table>

# Discovery {#doc_instance_file_discovery}

1. Scan the candidate directories for `*.json` files.
2. Skip stale files (the lock can be acquired).
3. If several instances remain, choose one (e.g. the one with the matching
   `workspace`, or the most recently started one: the modification time of
   the lock file, which is never rewritten).
