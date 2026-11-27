"""The connection/session management of the LibrePCB MCP server.

Owns the Ed25519 client identity and a lazily established connection
to the RPC server of a running LibrePCB instance. Anticipated failures
(connection refused, denied access request, timeouts, RPC errors) are
translated into ToolError exceptions, so the model receives readable
messages it can act on.
"""

import json
import os
import sys
import threading
from pathlib import Path

import librepcb_rpc
from mcp.server.mcpserver.exceptions import ToolError

# The application directory (dev/librepcb-mcp) — the client key is
# stored next to the sources, in a gitignored ".config.json".
APP_DIR = Path(__file__).resolve().parents[2]

# Default location of the client key. The LIBREPCB_MCP_CONFIG
# environment variable overrides it (used by the system tests, so they
# do not touch any developer configuration).
CONFIG_FILE = Path(os.environ.get("LIBREPCB_MCP_CONFIG", APP_DIR / ".config.json"))

# Timeout for each RPC request. Generous, since some commands may take
# a while (rule checks, graphics export, library installs).
DEFAULT_TIMEOUT = 120.0

# Timeout for connecting/authenticating. The confirmation of an unknown
# client key is interactive, so this may take a while on first use.
CONNECT_TIMEOUT = 60.0


def load_keypair(config_file=CONFIG_FILE):
    """The client keypair of the MCP server.

    The private key is generated on first use and stored in a
    gitignored ".config.json" in the application directory (so it is
    confirmed by the user only once). Note that the key identifies the
    client, not the user: Delete the file to start over with a fresh
    key which has to be confirmed again.
    """
    try:
        data = json.loads(config_file.read_text(encoding="utf-8"))
        return librepcb_rpc.KeyPair.from_private_hex(data["private_key"])
    except (OSError, ValueError, KeyError):
        keypair = librepcb_rpc.generate_keypair()
        try:
            config_file.write_text(
                json.dumps({"private_key": keypair.private_hex}, indent=2)
                + "\n", encoding="utf-8")
        except OSError as e:
            print(f"Warning: Could not persist the client key ({e}).",
                  file=sys.stderr)
        return keypair


class Session:
    """Manages the connection to a running LibrePCB instance.

    The connection is established lazily (on the first tool call) and
    re-established when LibrePCB was restarted in the meantime. Object
    handles die with the application instance, so any session state
    has to be rebuilt on reconnect (nothing is cached yet).
    """

    def __init__(self, keypair, connect_timeout=CONNECT_TIMEOUT):
        self._keypair = keypair
        self._connect_timeout = connect_timeout
        self._conn = None
        self._connect_lock = threading.Lock()

    def startup(self):
        """Try to connect at server startup (best effort, never fatal).

        Called in a background thread: The confirmation of an unknown
        client key is interactive, so this must not delay the MCP
        handshake.
        """
        try:
            conn = self._connection()
            print(f"Connected to LibrePCB {conn.server_version} "
                  f"(session {conn.session}).", file=sys.stderr)
        except Exception as e:
            print(f"Warning: No LibrePCB connection yet ({e}). "
                  "Retrying on the first tool call.", file=sys.stderr)

    def call(self, method, *args, timeout=DEFAULT_TIMEOUT, **kwargs):
        """Call an RPC method, (re)connecting as needed, and return the
        complete result.

        Raises ToolError with a readable message on every anticipated
        failure, so the model knows what to do about it.
        """
        for attempt in (0, 1):
            try:
                conn = self._connection()
            except TimeoutError as e:
                # Note: TimeoutError is an OSError subclass, so this
                # must be caught before OSError.
                raise ToolError(
                    "The connection to LibrePCB was not authorized in "
                    "time. When connecting the first time (or with a "
                    "new key), click 'Allow' on the connection request "
                    "notification in the LibrePCB window, then try "
                    "again.") from e
            except OSError as e:
                raise ToolError(
                    f"Could not connect to LibrePCB (127.0.0.1:"
                    f"{librepcb_rpc.DEFAULT_PORT}): {e}. Is LibrePCB "
                    "running with the RPC server enabled?") from e
            except librepcb_rpc.RpcAccessDenied as e:
                raise ToolError(
                    "LibrePCB denied the connection request. Allow the "
                    f"client 'librepcb-mcp' in the LibrePCB "
                    f"notification ({e.message}).") from e
            except librepcb_rpc.RpcError as e:
                raise ToolError(
                    f"Could not connect to LibrePCB: {e.message} "
                    f"(RPC error {e.code}).") from e
            except RuntimeError as e:
                # Invalid handshake responses (see librepcb_rpc.connect).
                raise ToolError(
                    f"Unexpected handshake response from LibrePCB: "
                    f"{e}.") from e
            try:
                return conn.call(method, *args, **kwargs).wait(timeout)
            except librepcb_rpc.RpcError as e:
                raise ToolError(
                    f"{e.message} (RPC error {e.code}).") from e
            except TimeoutError:
                raise ToolError(
                    f"{method} did not complete within {timeout} s. Is "
                    "LibrePCB busy or blocked by a modal dialog?") from None
            except ConnectionError:
                if attempt == 0 and conn.closed:
                    continue  # LibrePCB was restarted: Reconnect once.
                raise ToolError(
                    "Lost the connection to LibrePCB. Is the "
                    "application still running?") from None
        raise AssertionError("unreachable")

    def _connection(self):
        """The authenticated connection, connecting if needed.

        Serialized with a lock, so concurrent tool calls share one
        connection (and wait for an in-flight connect instead of
        racing it)."""
        with self._connect_lock:
            conn = self._conn
            if conn is not None and not conn.closed:
                return conn
            conn = librepcb_rpc.connect(
                name="librepcb-mcp", keypair=self._keypair,
                timeout=self._connect_timeout)
            self._conn = conn
            return conn
