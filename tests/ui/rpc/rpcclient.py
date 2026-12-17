"""
A minimal RPC client to test the RPC server
"""

import hashlib
import hmac
import secrets
import socket
import time
from enum import IntEnum

import umsgpack
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

from conftest import RPC_CLIENT_PRIVKEY


class Status(IntEnum):
    """
    The status codes of RPC responses (success or error code)
    """

    SUCCESS = 0
    INVALID_MESSAGE = 10
    MESSAGE_TOO_LARGE = 11
    INVALID_REQUEST = 20
    UNAUTHENTICATED = 30
    METHOD_NOT_FOUND = 31
    ACCESS_DENIED = 33
    INTERNAL_ERROR = 39
    INVALID_ARGS = 40
    INVALID_HANDLE = 41
    UNEXPECTED_STATE = 50
    CANCELLED = 99
    COMMAND_FAILED = 100


def get_known_key():
    """
    The key of the client "Test Client", which is registered in the test
    workspace with full access
    """
    return Ed25519PrivateKey.from_private_bytes(bytes.fromhex(RPC_CLIENT_PRIVKEY))


def get_public_key_hex(key):
    """
    The hex encoded public key of an Ed25519 private key
    """
    return (
        key.public_key()
        .public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
        .hex()
    )


class RpcClient:
    """
    A minimal RPC client, connected to the application of an instance file

    Provides a low-level API with explicit msgids and raw messages to test
    the protocol, and a high-level API with automatic msgids (`call()` and
    `call_error()`) to test the application methods.
    """

    def __init__(self, instance_file, secret=None):
        """
        Connect to the application, without authentication

        The instance secret can be overridden with `secret` (hex encoded) to
        test wrong proofs.
        """
        self._secret = bytes.fromhex(secret or instance_file.data["secret"])
        self._msgid = 0
        port = instance_file.data["rpc_port"]
        self._sock = socket.create_connection(("127.0.0.1", port), timeout=10)
        self._file = self._sock.makefile("rb")

    @classmethod
    def authenticated(cls, instance_file, key=None):
        """
        Connect & authenticate a client whose key is known to the application
        (i.e. without interactive confirmation), by default the "Test Client"
        """
        rpc = cls(instance_file)
        try:
            nonce = rpc.initialize()
            rpc.call(
                "authenticate", **rpc.build_auth_params(key or get_known_key(), nonce)
            )
        except BaseException:
            rpc.close()
            raise
        return rpc

    def __enter__(self):
        return self

    def __exit__(self, *exc_info):
        self.close()

    def close(self):
        self._file.close()
        self._sock.close()

    # --- Helpers -------------------------------------------------------------

    def _next_msgid(self):
        self._msgid += 1
        return self._msgid

    def proof(self, prefix, nonce):
        """
        HMAC-SHA256 proof over a nonce, using the instance secret
        """
        message = (prefix + nonce).encode()
        return hmac.new(self._secret, message, hashlib.sha256).hexdigest()

    def assert_server_proof(self, client_nonce, data):
        """
        Verify the server's proof of identity
        """
        expected = self.proof("librepcb-rpc-server:", client_nonce)
        assert data.get("proof") == expected

    def build_auth_params(self, key, nonce, client_nonce=None):
        """
        Build the authenticate arguments: Instance proof, Ed25519 public key
        and signature, and the nonce for the server's proof
        """
        return {
            "name": "RPC Test",
            "nonce": client_nonce or secrets.token_hex(32),
            "proof": self.proof("librepcb-rpc-client:", nonce),
            "pubkey": get_public_key_hex(key),
            "signature": key.sign(f"librepcb-rpc-auth:{nonce}".encode()).hex(),
        }

    def wait_for_disconnect(self, timeout=10.0):
        """
        Wait until the connection has been closed by the server, ignoring
        any messages received meanwhile
        """
        self._sock.settimeout(timeout)
        try:
            while self.receive() is not None:
                pass
        except ConnectionResetError:
            pass  # Closed as well.
        except TimeoutError:
            raise TimeoutError("Server did not close connection.")

    def wait_for_project(self, timeout=10.0):
        """
        Wait until exactly one project is open and return it

        Projects passed on the command line are opened asynchronously after
        startup, so this needs to poll until it shows up.
        """
        start = time.time()
        while True:
            projects = self.call("~ProjectEditor/list")["projects"]
            if projects:
                assert len(projects) == 1, projects
                return projects[0]
            if time.time() > (start + timeout):
                raise TimeoutError("No project opened.")
            time.sleep(0.02)

    # --- Low-level API -------------------------------------------------------

    def send(self, value):
        self._sock.sendall(umsgpack.packb(value))

    def receive(self):
        """
        Read one message (blocking), returns None on EOF
        """
        if not self._file.peek(1):
            return None
        try:
            return umsgpack.unpack(self._file)
        except umsgpack.InsufficientDataException as e:
            raise AssertionError(f"truncated message: {e}")

    def request(self, msgid, method, params, ignore_notifications=False):
        """
        Send a request and return the response as (status, payload)
        """
        self.send([0, msgid, method, params])
        while True:
            message = self.receive()
            assert isinstance(message, list), f"not a response: {message!r}"
            if ignore_notifications and message[0] == 2:
                continue
            assert message[0] in [1, 2], f"not a response: {message!r}"
            assert message[1] == msgid, f"unexpected msgid: {message!r}"
            assert len(message) == 4, f"invalid response: {message!r}"
            return message[2], message[3]

    def request_error(self, msgid, method, params, code, ignore_notifications=False):
        """
        Send a request, check that it fails with the given error code and
        return the error payload
        """
        status, payload = self.request(msgid, method, params, ignore_notifications)
        assert status != Status.SUCCESS, f"expected error, got result: {payload!r}"
        assert isinstance(payload, dict) and "message" in payload
        assert status == code, f"unexpected error: {status}, {payload!r}"
        return payload

    # --- High-level API ------------------------------------------------------

    def call(self, method, **params):
        """
        Call a method, check that it succeeds and return its result
        """
        status, result = self.request(
            self._next_msgid(), method, params, ignore_notifications=True
        )
        assert status == Status.SUCCESS, f"{method} failed: {result!r}"
        return result

    def call_error(self, code, method, **params):
        """
        Call a method, check that it fails with the given error code and
        return the error payload
        """
        return self.request_error(
            self._next_msgid(), method, params, code, ignore_notifications=True
        )

    # --- Protocol Methods ----------------------------------------------------

    def initialize(self, protocol=1):
        """
        Send the initialize request and return the nonce of the server
        """
        result = self.call("initialize", protocol=protocol)
        assert result["protocol"] == 1, result
        assert isinstance(result["nonce"], str) and result["nonce"]
        return result["nonce"]
