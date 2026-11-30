"""Discovery of running LibrePCB instances through their instance files.

Every running LibrePCB application announces itself with an instance file
`<session>.json` (plus a lock file `<session>.lock`, locked as long as the
process is alive) in a per-user directory, see the "Endpoint Discovery"
section in dev/doxygen/pages/rpc_server.md. The instance file provides the
RPC port and the instance secret, which is used to verify the identity of
the server and to prove the identity of the client (both with
HMAC-SHA256 proofs over the nonce of the other side).
"""

import hashlib
import hmac
import json
import os
import sys
import tempfile
from dataclasses import dataclass

# The Flatpak application ID and the Snap name of LibrePCB (the instance
# files of sandboxed applications are stored in sandbox-specific
# subdirectories of the runtime directory).
FLATPAK_ID = "org.librepcb.LibrePCB"
SNAP_NAME = "librepcb"

# The supported format of the instance file.
FORMAT = 1

# Environment variable to select the instance to connect to (by its
# session UUID) if several instances are running.
INSTANCE_ENV = "LIBREPCB_INSTANCE"


@dataclass
class Instance:
    """A running LibrePCB instance with enabled RPC server."""

    session: str
    port: int
    secret: bytes
    version: str = ""
    workspace: str = ""
    pid: int = 0
    started: float = 0.0  # Modification time of the lock file.

    def client_proof(self, server_nonce):
        """The proof of the client over the nonce of the server."""
        return self._proof("librepcb-client:", server_nonce)

    def verify_server_proof(self, client_nonce, proof):
        """Check the proof of the server over the nonce of the client."""
        return isinstance(proof, str) and hmac.compare_digest(
            self._proof("librepcb-server:", client_nonce), proof)

    def _proof(self, prefix, nonce):
        message = (prefix + nonce).encode()
        return hmac.new(self.secret, message, hashlib.sha256).hexdigest()


def candidate_dirs():
    """The directories which may contain instance files."""
    if sys.platform in ("win32", "darwin"):
        dirs = [os.path.join(tempfile.gettempdir(), "LibrePCB")]
    elif os.environ.get("XDG_RUNTIME_DIR"):
        runtime = os.environ["XDG_RUNTIME_DIR"]
        dirs = [
            os.path.join(runtime, "LibrePCB"),
            os.path.join(runtime, "app", FLATPAK_ID, "LibrePCB"),
            os.path.join(runtime, f"snap.{SNAP_NAME}", "LibrePCB"),
        ]
    else:
        # Fallback of Qt if XDG_RUNTIME_DIR is not set.
        user = os.environ.get("USER", "")
        dirs = [os.path.join(tempfile.gettempdir(), f"runtime-{user}",
                             "LibrePCB")]
    return [os.path.join(d, "instances") for d in dirs]


def discover(dirs=None):
    """All alive instances with enabled RPC server, the most recently
    started first. `dirs` defaults to candidate_dirs()."""
    instances = []
    for directory in candidate_dirs() if dirs is None else dirs:
        try:
            names = os.listdir(directory)
        except OSError:
            continue
        for name in names:
            if name.endswith(".json"):
                instance = load(os.path.join(directory, name))
                if instance is not None:
                    instances.append(instance)
    return sorted(instances, key=lambda i: i.started, reverse=True)


def find_instance(session=None, dirs=None):
    """The instance to connect to: The one with the given session UUID (or
    the one selected by the LIBREPCB_INSTANCE environment variable), or
    the most recently started one. Raises LookupError if none is found."""
    session = session or os.environ.get(INSTANCE_ENV) or None
    for instance in discover(dirs):
        if session is None or instance.session.lower() == session.lower():
            return instance
    if session is not None:
        raise LookupError(f"no LibrePCB instance with session {session}")
    raise LookupError(
        "no running LibrePCB instance with enabled RPC server found")


def load(path):
    """Load an instance file. Returns None if the instance is not alive
    (stale file) or has no RPC server enabled."""
    lock_path = path[:-len(".json")] + ".lock"
    try:
        if not _is_locked(lock_path):
            return None  # Stale file of a crashed process.
        started = os.path.getmtime(lock_path)
        with open(path, "rb") as f:
            data = json.load(f)
        if data.get("format") != FORMAT or data.get("rpc_port") is None:
            return None
        return Instance(
            session=data["session"],
            port=int(data["rpc_port"]),
            secret=bytes.fromhex(data["secret"]),
            version=data.get("version", ""),
            workspace=data.get("workspace", ""),
            pid=data.get("pid", 0),
            started=started,
        )
    except (OSError, ValueError, KeyError, TypeError):
        return None


def _is_locked(lock_path):
    """Whether the lock file is locked by another process (i.e. the
    instance is alive)."""
    fd = os.open(lock_path, os.O_RDWR)
    try:
        if sys.platform == "win32":
            import msvcrt
            try:
                msvcrt.locking(fd, msvcrt.LK_NBLCK, 1)
            except OSError:
                return True
            msvcrt.locking(fd, msvcrt.LK_UNLCK, 1)
        else:
            import fcntl
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError:
                # Locked by the instance (or locking is not supported by
                # the platform, then assume the instance is alive).
                return True
        return False
    finally:
        os.close(fd)  # Releases our lock, if any.
