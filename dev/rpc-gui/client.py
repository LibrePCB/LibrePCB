"""MessagePack RPC client for the RPC GUI (see `dev/plans/rpc-server.md`).

The client is deliberately dumb: It sends requests, assigns msgids and
routes each response back to the handler which was registered for it.
Interpretation of the payloads is up to the pages.
"""

import queue
import secrets
import socket
import threading
import time

import umsgpack
from librepcb_rpc import find_instance


def fmt_value(value):
    """Format a msgpack value into one line (for the log)."""
    return _fmt(value)


def fmt_details(value):
    """Format a response payload as readable, multi-line text."""
    return "\n".join(_detail_lines(value, 0)) or "nil"


def _fmt(value):
    if isinstance(value, dict):
        items = ", ".join(f"{key}: {_fmt(item)}" for key, item in value.items())
        return "{" + items + "}"
    if isinstance(value, (list, tuple)):
        return "[" + ", ".join(_fmt(item) for item in value) + "]"
    if value is None:
        return "nil"
    if isinstance(value, (bytes, bytearray)):
        return f"<binary {len(value)} bytes>"
    if isinstance(value, str):
        # Strings are always printed with single quotes, so they can be
        # distinguished from numbers.
        return "'" + value + "'"
    return str(value)


def _detail_lines(value, indent):
    pad = "  " * indent
    if isinstance(value, dict):
        lines = []
        for key, item in value.items():
            if isinstance(item, (dict, list)) and item:
                lines.append(f"{pad}{key}:")
                lines += _detail_lines(item, indent + 1)
            else:
                lines.append(f"{pad}{key}: {_fmt(item)}")
        return lines
    if isinstance(value, list):
        lines = []
        for item in value:
            if isinstance(item, (dict, list)) and item:
                nested = _detail_lines(item, indent + 1)
                # Put the first nested line on the same line as the dash
                # instead of emitting a bare "-" line.
                nested[0] = f"{pad}- {nested[0].lstrip()}"
                lines += nested
            else:
                lines.append(f"{pad}- {_fmt(item)}")
        return lines
    return [f"{pad}{_fmt(value)}"]


class RpcClient:
    def __init__(self):
        # The instance to connect to, from its instance file (raises
        # LookupError if no instance is running).
        self.instance = find_instance()
        # The challenge for the server's proof of identity.
        self.client_nonce = secrets.token_hex(32)
        self.server_verified = False
        self.sock = socket.create_connection(("127.0.0.1", self.instance.port))
        self.file = self.sock.makefile("rb")
        self.msgid = 0
        self.pending_msgid = None  # The initialize request, for cancelling.
        self.handlers = {}  # msgid -> (method, handler | None, sent_at)
        self.received = queue.Queue()
        threading.Thread(target=self.read_loop, daemon=True).start()

    def read_loop(self):
        while True:
            try:
                msg = umsgpack.unpack(self.file)
            except Exception:
                msg = None
            self.received.put((time.time(), msg))
            if msg is None:
                break
        self.file.close()

    def call(self, method, params, handler=None):
        """Send a request and remember (method, handler) for its response."""
        self.msgid += 1
        msgid = self.msgid
        self.handlers[msgid] = (method, handler, time.time())
        self.sock.sendall(umsgpack.packb([0, msgid, method, params]))
        return msgid

    def cancel(self, msgid):
        self.sock.sendall(umsgpack.packb([3, msgid]))

    def close(self):
        # Note: Just closing the socket does not close the connection while
        # the file returned by makefile() is still open (by the reader
        # thread). Shutting it down closes the connection immediately and
        # lets the reader thread finish (which then closes the file).
        try:
            self.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        try:
            self.sock.close()
        except OSError:
            pass
