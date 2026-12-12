#!/usr/bin/env python
# -*- coding: utf-8 -*-

"""
Test the RPC server (msgpack protocol, async dispatch)

Uses the `u-msgpack-python` package for the MessagePack encoding.
"""

import glob
import hashlib
import hmac
import json
import os
import re
import secrets
import socket
import stat
import sys
import time

import slint_testing
import umsgpack
from cryptography.hazmat.primitives.asymmetric.ed25519 import (
    Ed25519PrivateKey,
)
from slint_testing import keys


# --- Instance discovery -----------------------------------------------------


def is_locked(lock_path):
    """Whether the lock file of an instance is locked, i.e. the instance
    is alive (see the endpoint discovery in the RPC server docs)."""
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
            except BlockingIOError:
                return True
        return False
    finally:
        os.close(fd)


def wait_for_instance(librepcb, timeout=30):
    """Wait until the application has written its instance file with the
    RPC port, and return (path, content)."""
    deadline = time.time() + timeout
    while True:
        for path in glob.glob(os.path.join(librepcb.instances_dir, "*.json")):
            try:
                with open(path) as f:
                    data = json.load(f)
            except (OSError, ValueError):
                continue  # Not written yet.
            if data.get("rpc_port") is not None:
                return path, data
        assert time.time() < deadline, "no instance file found"
        time.sleep(0.1)


class Instance:
    """The data of an instance file, used to connect & authenticate."""

    def __init__(self, data):
        self.session = data["session"]
        self.port = data["rpc_port"]
        self.secret = bytes.fromhex(data["secret"])

    def proof(self, prefix, nonce):
        return hmac.new(
            self.secret, (prefix + nonce).encode(), hashlib.sha256
        ).hexdigest()


# --- A minimal RPC client ---------------------------------------------------


def handshake(rpc, msgid, protocol=1):
    """Send the initialize request and return its result."""
    status, result = rpc.request(msgid, "initialize", {"protocol": protocol})
    assert status == 0, f"initialize failed: {result!r}"
    assert result["protocol"] == 1, result
    assert isinstance(result["nonce"], str) and result["nonce"], result
    return result


def auth_params(instance, key, nonce, client_nonce):
    """Build the authenticate arguments: Instance proof, Ed25519 public key
    and signature, and the nonce for the server's proof."""
    from cryptography.hazmat.primitives import serialization

    pubkey = key.public_key().public_bytes(
        serialization.Encoding.Raw, serialization.PublicFormat.Raw
    )
    return {
        "name": "RPC Test",
        "nonce": client_nonce,
        "proof": instance.proof("librepcb-client:", nonce),
        "pubkey": pubkey.hex(),
        "signature": key.sign(str(nonce).encode()).hex(),
    }


def add_rpc_client(librepcb, key, name, levels, on_demand):
    """Add an (already accepted) RPC client to the workspace settings,
    with the given permission levels per scope (e.g. {"project": "read"})."""
    from cryptography.hazmat.primitives import serialization

    pubkey = key.public_key().public_bytes(
        serialization.Encoding.Raw, serialization.PublicFormat.Raw
    )
    scopes = " ".join(f'(scope {k} (path "*" {v}))' for k, v in levels.items())
    on_demand = "true" if on_demand else "false"
    fp = librepcb.get_workspace_path("data/settings.lp")
    with open(fp, "r") as f:
        lines = f.read().splitlines()
    lines.insert(
        1,
        f' (rpc_clients (client "{pubkey.hex()}" (name "{name}")'
        f" (permissions_on_demand {on_demand}) {scopes}))",
    )
    with open(fp, "w") as f:
        f.write("\n".join(lines))


def assert_server_proof(instance, client_nonce, data):
    """Verify the server's proof of identity."""
    expected = instance.proof("librepcb-server:", client_nonce)
    assert data.get("proof") == expected, data


class RpcClient:
    def __init__(self, port, timeout=30):
        deadline = time.time() + timeout
        while True:
            try:
                self._sock = socket.create_connection(("127.0.0.1", port), timeout=10)
                break
            except ConnectionRefusedError:
                if time.time() > deadline:
                    raise
                time.sleep(0.1)
        self._file = self._sock.makefile("rb")

    def close(self):
        self._file.close()
        self._sock.close()

    def send(self, value):
        self._sock.sendall(umsgpack.packb(value))

    def receive(self):
        """Read one message (blocking). Returns None on EOF."""
        if not self._file.peek(1):
            return None
        try:
            return umsgpack.unpack(self._file)
        except umsgpack.InsufficientDataException as e:
            raise AssertionError(f"truncated message: {e}")

    def request(self, msgid, method, params, ignore_notifications=False):
        self.send([0, msgid, method, params])
        while True:
            message = self.receive()
            assert isinstance(message, list), f"not a response: {message!r}"
            if ignore_notifications and message[0] == 2:
                continue
            assert message[0] in [1, 2], f"not a response: {message!r}"
            assert message[1] == msgid, f"unexpected msgid: {message!r}"
            assert len(message) == 4, f"invalid response: {message!r}"
            return message[2], message[3]  # (status, payload)

    def expect_error(self, msgid, method, params, code, ignore_notifications=False):
        status, payload = self.request(msgid, method, params, ignore_notifications)
        assert status != 0, f"expected error, got result: {payload!r}"
        assert isinstance(payload, dict) and "message" in payload, payload
        assert status == code, f"unexpected error: {status}, {payload!r}"
        return payload


# --- The tests --------------------------------------------------------------


def test_rpc_server(librepcb, helpers):
    """
    Smoke test for the RPC server: handshake and authentication (Ed25519
    with interactive confirmation), protocol-level methods, commands with a
    real open project, error handling and pipelining.
    """
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")
    # Note: The RPC server is enabled by the demo workspace settings file
    # (tests/data/workspaces/Empty Workspace).

    # A fresh client keypair for this test run: Its key is unknown to the
    # server, so the first connection needs an interactive confirmation.
    client_key = Ed25519PrivateKey.generate()

    # Another client which is already accepted, but must not modify projects.
    denied_key = Ed25519PrivateKey.generate()
    add_rpc_client(librepcb, denied_key, "Denied", {"project": "read"}, on_demand=False)

    with librepcb.open() as app:  # noqa: F841
        # Discover the RPC port and the instance secret through the
        # instance file (the port is assigned by the operating system).
        _, data = wait_for_instance(librepcb)
        instance = Instance(data)
        rpc = RpcClient(instance.port)
        try:
            # --- Handshake -----------------------------------------------
            nonce = handshake(rpc, 1)["nonce"]

            # The handshake does not authenticate anything yet, so any
            # other request (except ping) is rejected at this point:
            status, payload = rpc.request(20, "ping", None)
            assert status == 0, payload
            status, payload = rpc.request(21, "ProjectEditor/list", None)
            assert status == 30, payload

            # The client key is unknown, so the user has to accept the
            # connection interactively: The server proves its identity
            # right away in a notification, but the response is only
            # sent after accepting the client in the RPC clients popup.
            client_nonce = secrets.token_hex(32)
            rpc.send(
                [
                    0,
                    2,
                    "authenticate",
                    auth_params(instance, client_key, nonce, client_nonce),
                ]
            )
            message = rpc.receive()  # Notification with proof
            assert message[0:2] == [2, 2], message
            assert_server_proof(instance, client_nonce, message[2]["result"])
            message = rpc.receive()  # Notification with interactive=True
            assert message[0:2] == [2, 2], message
            assert message[2]["interactive"] is True, message
            assert message[2]["message"], message
            helpers.accept_rpc_request(app, "RPC Test")
            message = rpc.receive()  # Notification with interactive=False
            assert message[0:2] == [2, 2], message
            assert message[2]["interactive"] is False, message
            message = rpc.receive()  # Response with result
            assert message[0:2] == [1, 2], message
            assert message[2] == 0, message  # Status: success
            result = message[3]
            assert result["server"] == "librepcb", result
            assert isinstance(result["version"], str), result
            assert result["session"] == instance.session, result

            # A second connection with the now-known key is authenticated
            # without any user interaction.
            rpc2 = RpcClient(instance.port)
            try:
                nonce = handshake(rpc2, 1)["nonce"]
                client_nonce = secrets.token_hex(32)
                rpc2.send(
                    [
                        0,
                        2,
                        "authenticate",
                        auth_params(instance, client_key, nonce, client_nonce),
                    ]
                )
                message = rpc2.receive()  # Notification with proof
                assert message[0:2] == [2, 2], message
                assert_server_proof(instance, client_nonce, message[2]["result"])
                message = rpc2.receive()  # Response with result
                assert message[0:2] == [1, 2], message
                assert message[2] == 0, message  # Status: success
            finally:
                rpc2.close()

            # Version negotiation: The server never rejects on version
            # grounds. It clamps the client's offer into its supported
            # range (currently [1, 1]), so a client newer or older than
            # the server detects the mismatch from the negotiated version
            # in the response and closes the connection on its own.
            for offer in (99, 0):
                rpc_v = RpcClient(instance.port)
                try:
                    handshake(rpc_v, 1, protocol=offer)
                finally:
                    rpc_v.close()

            # A missing, mistyped or negative protocol version is
            # rejected as invalid arguments.
            for params in ({}, {"protocol": "1"}, {"protocol": -1}):
                rpc_v = RpcClient(instance.port)
                try:
                    rpc_v.expect_error(1, "initialize", params, 40)
                finally:
                    rpc_v.close()

            # An invalid signature is rejected, and the connection stays
            # unauthenticated.
            rpc3 = RpcClient(instance.port)
            try:
                nonce = handshake(rpc3, 1)["nonce"]
                params = auth_params(instance, client_key, nonce, secrets.token_hex(32))
                params["signature"] = "00" * 64
                rpc3.expect_error(2, "authenticate", params, 33)
                status, payload = rpc3.request(3, "ProjectEditor/list", None)
                assert status == 30, payload
            finally:
                rpc3.close()

            # A client which cannot prove that it has read the instance
            # file (e.g. a process of another user) is rejected
            # immediately — even with an unknown key, i.e. the user is not
            # asked for confirmation — and the server does not reveal its
            # proof. A too short client nonce is rejected as well.
            unknown_key = Ed25519PrivateKey.generate()
            wrong = Instance(dict(data, secret="00" * 32))
            for inst, client_nonce, code in [
                (wrong, secrets.token_hex(32), 33),
                (instance, "short", 40),
            ]:
                rpc_p = RpcClient(instance.port)
                try:
                    nonce = handshake(rpc_p, 1)["nonce"]
                    params = auth_params(inst, unknown_key, nonce, client_nonce)
                    payload = rpc_p.expect_error(2, "authenticate", params, code)
                    assert "proof" not in payload, payload
                finally:
                    rpc_p.close()
            rpc_p = RpcClient(instance.port)
            try:
                nonce = handshake(rpc_p, 1)["nonce"]
                params = auth_params(
                    instance, unknown_key, nonce, secrets.token_hex(32)
                )
                del params["proof"]
                rpc_p.expect_error(2, "authenticate", params, 33)
            finally:
                rpc_p.close()

            # Cancelling a pending connection request denies access. This
            # needs another unknown key: The first key was confirmed above,
            # so it would be accepted silently.
            rpc4 = RpcClient(instance.port)
            try:
                nonce = handshake(rpc4, 1)["nonce"]
                rpc4.send(
                    [
                        0,
                        2,
                        "authenticate",
                        auth_params(
                            instance, unknown_key, nonce, secrets.token_hex(32)
                        ),
                    ]
                )
                message = rpc4.receive()  # Notification with proof
                assert message[0:2] == [2, 2], message
                message = rpc4.receive()  # Notification with interactive=True
                assert message[0:2] == [2, 2], message
                rpc4.send([3, 2])
                message = rpc4.receive()
                assert message[0:2] == [1, 2], message
                assert message[2] == 99, message  # Status: the error code.
                assert message[3]["message"] == "Request cancelled.", message
            finally:
                rpc4.close()

            # --- Protocol-level methods ----------------------------------
            status, result = rpc.request(2, "ping", None)
            assert status == 0
            assert result == {}

            # --- Commands -------------------------------------------------
            # ProjectEditor.list → exactly the project opened via the CLI. Since
            # the application opens command-line projects asynchronously
            # after startup, poll until it shows up (once the "project
            # opened" event exists, clients don't need to poll anymore).
            projects = []
            deadline = time.time() + 10
            while time.time() < deadline:
                status, result = rpc.request(3, "ProjectEditor/list", {})
                assert status == 0
                assert isinstance(result, dict)
                projects = result["projects"]
                assert isinstance(projects, list)
                if projects:
                    break
                time.sleep(0.1)
            assert len(projects) == 1
            project = projects[0]
            assert project["name"] == "Empty Project"
            # The object handle is opaque: it's taken from the response as-is
            # and passed back unchanged, without inspecting it.
            handle = project["obj"]
            for key in ["path", "dirty"]:
                assert key in project, f"missing key {key} in {project!r}"

            # ProjectEditor.get → details with sheets & boards.
            status, result = rpc.request(4, "ProjectEditor/get", {"obj": handle})
            assert status == 0
            assert isinstance(result["sheets"], list)
            assert isinstance(result["boards"], list)

            # UndoStack.get → the project was just opened, so the stack is
            # clean and there's nothing to undo/redo.
            status, result = rpc.request(5, "UndoStack/get", {"obj": handle})
            assert status == 0
            assert result["clean"] is True, result
            assert result["prev"] is None and result["next"] is None, result
            assert isinstance(result["id"], int), result

            # UndoStack.undo modifies the project, which the user has to
            # allow first (clients can only read projects by default, but
            # may request more permissions): The request waits for the
            # user, and is executed once allowed (an empty stack →
            # UnexpectedState).
            rpc.send([0, 6, "UndoStack/undo", {"obj": handle}])
            message = rpc.receive()
            assert message[0:2] == [2, 6], message
            assert message[2]["interactive"] is True, message
            helpers.accept_rpc_request(app, "RPC Test")
            message = rpc.receive()
            assert message[0:2] == [2, 6], message
            assert message[2]["interactive"] is False, message
            message = rpc.receive()
            assert message[0:2] == [1, 6], message
            assert message[2] == 50, message  # Status: UnexpectedState.

            # The permission is remembered for this project.
            rpc.expect_error(14, "UndoStack/undo", {"obj": handle}, 50)

            # A client without the permission (and without being allowed
            # to request it) is denied (AccessDenied), with the missing
            # permission and the affected project as error properties.
            # Reading is still allowed.
            rpc5 = RpcClient(instance.port)
            try:
                nonce = handshake(rpc5, 1)["nonce"]
                status, result = rpc5.request(
                    2,
                    "authenticate",
                    auth_params(instance, denied_key, nonce, secrets.token_hex(32)),
                    ignore_notifications=True,
                )
                assert status == 0, f"authenticate failed: {result!r}"
                payload = rpc5.expect_error(3, "UndoStack/undo", {"obj": handle}, 33)
                assert payload["scope"] == "project:write", payload
                assert payload["path"].endswith("Empty Project"), payload
                status, result = rpc5.request(4, "UndoStack/get", {"obj": handle})
                assert status == 0, result
            finally:
                rpc5.close()

            # --- Error handling -------------------------------------------
            # Unknown method → MethodNotFound (31), the connection
            # stays open.
            rpc.expect_error(7, "Foo/bar", {}, 31)

            # Requests with msgid 0 are processed, but never answered — not
            # even with an error (several of them may be processed
            # concurrently), so the next message is the ping response.
            rpc.send([0, 0, "ping", None])
            rpc.send([0, 0, "ping", None])
            rpc.send([0, 0, "Foo/bar", {}])
            rpc.send([0, 0, 42, {}])
            status, result = rpc.request(14, "ping", None)
            assert status == 0
            assert result == {}

            # Invalid envelope (method not a string) → InvalidRequest
            # (20), the connection stays open.
            rpc.send([0, 8, 42, {}])
            message = rpc.receive()
            assert message[0:2] == [1, 8], message
            assert message[2] == 20, message  # Status: the error code.
            assert message[3]["message"] == "Invalid request.", message

            # Unknown project handle → InvalidHandle (41).
            rpc.send([0, 9, "UndoStack/get", {"obj": "invalid-uuid"}])
            message = rpc.receive()
            assert message[0:2] == [1, 9], message
            assert message[2] == 41, message  # Status: the error code.
            assert message[3]["message"] == "Invalid object handle.", message

            # Large u64 values are valid integers (native msgpack):
            rpc.send([0, 10, "ProjectEditor/list", {"key": 0x8000000000000000}])
            message = rpc.receive()
            assert message[0:2] == [1, 10], message
            assert message[2] == 0, message  # Status: success.
            assert isinstance(message[3], dict), message

            # Params outside the protocol's value domain (non-string map
            # keys) → InvalidArgs (40), the connection stays open (unlike
            # a decode error!).
            rpc.send([0, 11, "ProjectEditor/list", {1: "x"}])  # Non-string map key.
            message = rpc.receive()
            assert message[0:2] == [1, 11], message
            assert message[2] == 40, message  # Status: the error code.

            # MessagePack ext values are not part of the value domain
            # either → InvalidArgs (40), the connection stays open.
            rpc.send([0, 12, "ping", {"foo": umsgpack.Ext(2, b"\x00" * 16)}])
            message = rpc.receive()
            assert message[0:2] == [1, 12], message
            assert message[2] == 40, message  # Status: the error code.

            # A cancel for an unknown msgid is ignored (no response).
            rpc.send([3, 999])
            status, result = rpc.request(13, "ping", None)
            assert status == 0
            assert result == {}

            # --- Pipelining -----------------------------------------------
            # Send three requests without waiting for responses; exactly
            # three responses arrive.
            for msgid in (20, 21, 22):
                rpc.send([0, msgid, "ping", None])
            for msgid in (20, 21, 22):
                message = rpc.receive()
                assert message[0:2] == [1, msgid], message
                assert message[2] == 0, message  # Status: success.
                assert message[3] == {}, message
        finally:
            rpc.close()


def wait_for_rpc_client_status(app, status, timeout=10):
    """Wait until the client in the RPC clients popup shows the given
    connection status (e.g. "Connected" or "Disconnected")."""
    deadline = time.time() + timeout
    while True:
        items = app.get("#RpcClientsPopup #RpcClientItem #Image *")
        labels = [item.label for item in items if item.label]
        if status in labels:
            return
        assert time.time() < deadline, f"status {status} not shown: {labels}"
        time.sleep(0.05)


def test_rpc_client_disconnect(librepcb, helpers):
    """
    When a client closes its connection, it is shown as disconnected in the
    RPC clients popup.
    """
    client_key = Ed25519PrivateKey.generate()

    with librepcb.open() as app:
        _, data = wait_for_instance(librepcb)
        instance = Instance(data)
        rpc = RpcClient(instance.port)
        try:
            nonce = handshake(rpc, 1)["nonce"]
            rpc.send(
                [
                    0,
                    2,
                    "authenticate",
                    auth_params(instance, client_key, nonce, secrets.token_hex(32)),
                ]
            )
            helpers.accept_rpc_request(app, "RPC Test")
            while True:
                message = rpc.receive()
                assert message is not None, "connection closed"
                if message[0] == 1:
                    break
            assert message[0:3] == [1, 2, 0], message  # Success.
            wait_for_rpc_client_status(app, "Connected")
        finally:
            rpc.close()

        # The client closed the connection on its own.
        wait_for_rpc_client_status(app, "Disconnected")

        # Same for a known client, i.e. without interactive confirmation.
        rpc = RpcClient(instance.port)
        try:
            nonce = handshake(rpc, 1)["nonce"]
            status, result = rpc.request(
                2,
                "authenticate",
                auth_params(instance, client_key, nonce, secrets.token_hex(32)),
                ignore_notifications=True,
            )
            assert status == 0, result
            wait_for_rpc_client_status(app, "Connected")
        finally:
            rpc.close()
        wait_for_rpc_client_status(app, "Disconnected")


def test_instance_file(librepcb):
    """
    The instance file announcing the application (see the endpoint
    discovery in the RPC server documentation): Its content, permissions
    and lock, the removal on exit, and the stale detection after a crash.
    """
    with librepcb.open() as app:
        path, data = wait_for_instance(librepcb)
        lock_path = path + ".lock"
        assert sorted(os.listdir(librepcb.instances_dir)) == sorted(
            [os.path.basename(path), os.path.basename(lock_path)]
        )
        assert os.path.basename(path) == data["session"] + ".json"
        assert isinstance(data["version"], str) and data["version"], data
        assert data["pid"] == app.process.pid, data
        assert re.fullmatch(r"[0-9a-f-]{36}", data["session"]), data
        workspace = librepcb.workspace_path.replace("\\", "/")
        assert data["workspace"] == workspace, data
        assert isinstance(data["rpc_port"], int), data
        assert re.fullmatch(r"[0-9a-f]{64}", data["secret"]), data
        assert set(data) == {
            "version",
            "pid",
            "session",
            "workspace",
            "rpc_port",
            "secret",
        }, data

        # The instance is alive, i.e. its lock file is locked.
        assert is_locked(lock_path)

        # Only the current user can access the files.
        if sys.platform != "win32":
            mode = lambda p: stat.S_IMODE(os.stat(p).st_mode)  # noqa: E731
            assert mode(librepcb.instances_dir) == 0o700
            assert mode(path) == 0o600
            assert mode(lock_path) == 0o600

    # The test framework terminated the application without a proper
    # shutdown (like a crash), so the files are still there, but the
    # operating system released the lock: Clients detect the stale file.
    app.process.wait(10)
    assert os.path.exists(path)
    assert not is_locked(lock_path)

    # A new instance removes the stale files, and on a proper shutdown it
    # removes its own files too.
    with librepcb.open() as app:
        new_path, _ = wait_for_instance(librepcb)
        assert new_path != path
        assert not os.path.exists(path)
        assert not os.path.exists(lock_path)
        if sys.platform == "linux":  # Default shortcut of Quit: Ctrl+Q
            try:
                app.trigger_shortcut([keys.Control, "q"])
            except slint_testing.RequestError:
                pass  # The window was closed before the keys were released.
            app.process.wait(10)
            assert os.listdir(librepcb.instances_dir) == []
