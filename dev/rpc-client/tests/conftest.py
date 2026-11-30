"""Shared fixtures: an in-process mock RPC server (msgpack envelope).

The mock server records every received message and dispatches each one
to `handler`, a function taking the raw message. By default it performs
the initialize/authenticate handshake; tests replace `handler` to script
custom server behavior.
"""

import socket
import threading

import pytest
import umsgpack
from nacl.signing import VerifyKey

import librepcb_rpc

# The nonce which the mock server challenges every client with.
NONCE = "mock-nonce"

# The instance secret and session of the mock server.
SECRET = bytes(range(32))
SESSION = "session-uuid"


def mock_instance(port):
    """The instance file data of the mock server."""
    return librepcb_rpc.Instance(session=SESSION, port=port, secret=SECRET)


class MockServer:
    """A minimal RPC server for testing the client library."""

    def __init__(self, port=0):
        self.received = []
        self.handler = self.handle_handshake
        self._listener = socket.socket()
        self._listener.bind(("127.0.0.1", port))
        self._listener.listen(1)
        self.port = self._listener.getsockname()[1]
        self._sock = None
        threading.Thread(target=self._run, daemon=True).start()

    # --- Server-side behavior ----------------------------------------------

    def handle_handshake(self, message):
        """The default handler: handshake + Ed25519 authentication."""
        if message[0] != 0:
            return
        if message[2] == "initialize":
            self.respond(message[1], 0, {"protocol": 1, "nonce": NONCE})
        elif message[2] == "authenticate":
            params = message[3]
            instance = mock_instance(self.port)
            try:
                if params["proof"] != instance.client_proof(NONCE):
                    raise ValueError("invalid instance proof")
                verify_key = VerifyKey(bytes.fromhex(params["pubkey"]))
                verify_key.verify(NONCE.encode(),
                                 bytes.fromhex(params["signature"]))
            except Exception:
                self.respond(message[1], 33,
                             {"message": "Access denied: invalid proof"})
                return
            self.respond(message[1], 0, {
                "server": "librepcb", "version": "2.2.0-unstable",
                "session": SESSION,
                "proof": self.server_proof(params["nonce"])})

    def server_proof(self, client_nonce):
        """The proof of the server over the nonce of the client."""
        return mock_instance(self.port)._proof("librepcb-server:",
                                               client_nonce)

    def handle_echo(self, message):
        """Respond with the request params as the result."""
        if message[0] == 0:
            self.respond(message[1], 0, message[3])

    # --- Test helpers ------------------------------------------------------

    def respond(self, msgid, status, payload):
        self.send([1, msgid, status, payload])

    def notify(self, msgid, payload):
        self.send([2, msgid, payload])

    def send(self, message):
        self._sock.sendall(umsgpack.packb(message))

    def close(self):
        for sock in (self._sock, self._listener):
            try:
                if sock is not None:
                    # shutdown() wakes up the client even if it holds
                    # buffered files on its socket (see Connection).
                    sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            try:
                if sock is not None:
                    sock.close()
            except OSError:
                pass

    def request(self, method):
        """The most recent request message for a method (or None)."""
        for message in reversed(self.received):
            if message[0] == 0 and message[2] == method:
                return message
        return None

    # --- The reader thread ---------------------------------------------------

    def _run(self):
        self._sock, _ = self._listener.accept()
        sock_file = self._sock.makefile("rb")
        try:
            while True:
                try:
                    message = umsgpack.unpack(sock_file)
                except Exception:
                    break  # The client closed the connection.
                self.received.append(message)
                handler = self.handler
                try:
                    handler(message)
                except Exception as e:
                    # A bug in a test's handler, not in the library —
                    # but it must not kill the reader silently.
                    self.respond(message[1], 39, {
                        "message": f"Internal error: {e!r}"})
        finally:
            sock_file.close()


@pytest.fixture
def keypair():
    return librepcb_rpc.generate_keypair()


@pytest.fixture
def server():
    mock = MockServer()
    yield mock
    mock.close()


@pytest.fixture
def conn(server, keypair):
    """An authenticated connection to the mock server."""
    connection = librepcb_rpc.connect(
        name="test-client", keypair=keypair,
        instance=mock_instance(server.port), timeout=5)
    yield connection
    connection.close()
