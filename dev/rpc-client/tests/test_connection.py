"""Tests for connection.py against the in-process mock RPC server."""

import socket
import threading

import pytest

import librepcb_rpc

from conftest import NONCE, mock_instance


def wait_for(condition, timeout=5.0):
    """Poll a condition (with a deadline) to keep tests fast."""
    import time
    deadline = time.monotonic() + timeout
    while not condition():
        assert time.monotonic() < deadline, "condition not met in time"
        time.sleep(0.001)


# --- connect() ---------------------------------------------------------------


def test_connect_handshake(conn, server, keypair):
    # initialize was called with our protocol version.
    initialize = server.request("initialize")
    assert initialize[3] == {"protocol": 1}
    # authenticate with the instance proof, the derived pubkey and a valid
    # signature (the mock server verifies both over the nonce).
    authenticate = server.request("authenticate")
    assert authenticate[3]["name"] == "test-client"
    assert authenticate[3]["pubkey"] == keypair.pubkey_hex
    assert len(authenticate[3]["signature"]) == 128
    assert authenticate[3]["proof"] == \
        mock_instance(server.port).client_proof(NONCE)
    assert len(authenticate[3]["nonce"]) == 64
    # The server details from the response are exposed.
    assert conn.server_version == "2.2.0-unstable"
    assert conn.session == "session-uuid"
    assert not conn.closed


def test_connect_access_denied(server, keypair):
    handshake = server.handler

    def deny(message):
        if message[0] == 0 and message[2] == "authenticate":
            # The server proves its identity first (as while the user is
            # asked for confirmation), then denies the connection.
            proof = server.server_proof(message[3]["nonce"])
            server.notify(message[1], {"result": {"proof": proof}})
            server.respond(message[1], 33,
                           {"message": "Access denied: nope"})
        else:
            handshake(message)

    server.handler = deny
    with pytest.raises(librepcb_rpc.RpcAccessDenied) as info:
        librepcb_rpc.connect(name="test-client", keypair=keypair,
                             instance=mock_instance(server.port), timeout=5)
    assert info.value.code == 33
    assert info.value.message == "Access denied: nope"


def test_connect_unverified_access_denied(server, keypair):
    """An error from a server which did not prove its identity is not
    trusted (e.g. an impostor pretending a denial of the user)."""
    handshake = server.handler

    def deny(message):
        if message[0] == 0 and message[2] == "authenticate":
            server.respond(message[1], 33,
                           {"message": "Access denied: nope"})
        else:
            handshake(message)

    server.handler = deny
    with pytest.raises(librepcb_rpc.ServerVerificationError) as info:
        librepcb_rpc.connect(name="test-client", keypair=keypair,
                             instance=mock_instance(server.port), timeout=5)
    assert isinstance(info.value.__cause__, librepcb_rpc.RpcAccessDenied)


def test_connect_wrong_secret(server, keypair):
    """A server which does not know the instance secret (e.g. a process
    squatting the port) is rejected."""
    instance = mock_instance(server.port)
    instance.secret = bytes(32)
    with pytest.raises(librepcb_rpc.ServerVerificationError):
        librepcb_rpc.connect(name="test-client", keypair=keypair,
                             instance=instance, timeout=5)


def test_connect_missing_server_proof(server, keypair):
    handshake = server.handler

    def no_proof(message):
        if message[0] == 0 and message[2] == "authenticate":
            server.respond(message[1], 0, {
                "server": "librepcb", "version": "2.2.0",
                "session": "session-uuid"})
        else:
            handshake(message)

    server.handler = no_proof
    with pytest.raises(librepcb_rpc.ServerVerificationError):
        librepcb_rpc.connect(name="test-client", keypair=keypair,
                             instance=mock_instance(server.port), timeout=5)


def test_connect_version_mismatch(server, keypair):
    handshake = server.handler

    def negotiate_higher(message):
        if message[0] == 0 and message[2] == "initialize":
            server.respond(message[1], 0, {"protocol": 99, "nonce": "n"})
        else:
            handshake(message)

    server.handler = negotiate_higher
    with pytest.raises(librepcb_rpc.ProtocolVersionError):
        librepcb_rpc.connect(name="test-client", keypair=keypair,
                             instance=mock_instance(server.port), timeout=5)


def test_connect_no_server(keypair):
    # Reserve an ephemeral port and close it again — nothing listens
    # there (well, almost nothing).
    sock = socket.socket()
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
    sock.close()
    with pytest.raises(OSError):
        librepcb_rpc.connect(name="test-client", keypair=keypair,
                             instance=mock_instance(port), timeout=5)


def test_context_manager(server, keypair):
    with librepcb_rpc.connect(name="test-client", keypair=keypair,
                              instance=mock_instance(server.port),
                              timeout=5) as conn:
        assert not conn.closed
    assert conn.closed


# --- Argument mapping ---------------------------------------------------------


def test_call_kwargs(conn, server):
    server.handler = server.handle_echo
    assert conn.call("ProjectEditor/list").wait(timeout=5) == {}
    # An unknown method with keyword arguments is passed through unchanged.
    result = conn.call("SomeNewMethod", x=1, y="z").wait(timeout=5)
    assert result == {"x": 1, "y": "z"}


def test_call_positional(conn, server):
    server.handler = server.handle_echo
    # The receiver handle is the first positional argument ("obj").
    assert conn.call("UndoStack/get", "handle").wait(timeout=5) == \
        {"obj": "handle"}
    # Positional and keyword arguments may be mixed.
    result = conn.call("ProjectEditor/set", "handle", "name",
                       author="me").wait(timeout=5)
    assert result == {"obj": "handle", "name": "name", "author": "me"}


def test_call_positional_full_mapping(conn, server):
    server.handler = server.handle_echo
    result = conn.call("WorkspaceDb/get", "component", "path",
                       "uuid").wait(timeout=5)
    assert result == {"type": "component", "path": "path", "uuid": "uuid"}


def test_call_type_errors(conn):
    # Positional arguments cannot be mapped for unknown methods.
    with pytest.raises(TypeError):
        conn.call("SomeNewMethod", 42)
    # Too many positional arguments for the specification.
    with pytest.raises(TypeError):
        conn.call("WorkspaceDb/get", 1, 2, 3, 4)
    # A positional argument colliding with a keyword argument.
    with pytest.raises(TypeError):
        conn.call("UndoStack/get", "handle", obj="other")


# --- Completion, callbacks & streaming ---------------------------------------


def test_callbacks(conn, server):
    server.handler = server.handle_echo
    events = []
    finished = threading.Event()
    req = (conn.call("ProjectEditor/list")
           .on_success(lambda result: events.append(("success", result)))
           .on_finished(lambda outcome: (events.append(("finished", outcome)),
                                         finished.set())))
    assert req.wait(timeout=5) == {}
    # wait() may return before late callbacks fired, so wait for them.
    assert finished.wait(timeout=5)
    assert events == [("success", {}), ("finished", {})]


def test_callbacks_after_completion(conn, server):
    server.handler = server.handle_echo
    req = conn.call("ProjectEditor/list")
    assert req.wait(timeout=5) == {}
    # Outcome callbacks registered after completion fire immediately.
    called = []
    req.on_success(called.append)
    req.on_finished(called.append)
    assert called == [{}, {}]
    # The error callback does not fire for successful requests.
    req.on_error(lambda error: called.append("error"))
    assert called == [{}, {}]


def test_streaming(conn, server):
    def stream(message):
        if message[0] != 0:
            return
        msgid = message[1]
        server.notify(msgid, {"progress": 0.5, "step": 2, "steps": 4,
                              "message": "working"})
        server.notify(msgid, {"result": {"a": 1}})
        server.notify(msgid, {"result": {"b": [1]}, "step": 3})
        # The response carries the residual data (see the protocol docs).
        server.respond(msgid, 0, {"b": [2], "c": 3})

    server.handler = stream
    progress = []
    chunks = []
    finished = threading.Event()
    req = (conn.call("RuleCheck/run", "handle", quick=True)
           .on_progress(progress.append)
           .on_data(chunks.append)
           .on_finished(lambda outcome: finished.set()))
    result = req.wait(timeout=5)
    assert finished.wait(timeout=5)
    # wait() returns the complete rolling-merged result.
    assert result == {"a": 1, "b": [1, 2], "c": 3}
    # on_data gets every new chunk, including the response's residual.
    assert chunks == [{"a": 1}, {"b": [1]}, {"b": [2], "c": 3}]
    # on_progress gets the reserved members, whenever present.
    assert progress == [
        {"progress": 0.5, "step": 2, "steps": 4, "message": "working"},
        {"step": 3},
    ]


def test_streaming_nil_response(conn, server):
    def stream(message):
        if message[0] != 0:
            return
        server.notify(message[1], {"result": {"a": 1}})
        server.respond(message[1], 0, None)

    server.handler = stream
    chunks = []
    req = conn.call("RuleCheck/run", "handle").on_data(chunks.append)
    # A nil response carries no data — everything was streamed before.
    assert req.wait(timeout=5) == {"a": 1}
    assert chunks == [{"a": 1}]


def test_no_data_callback_without_streaming(conn, server):
    server.handler = server.handle_echo
    chunks = []
    req = conn.call("ProjectEditor/list").on_data(chunks.append)
    assert req.wait(timeout=5) == {}
    assert chunks == [{}]


def test_error_response(conn, server):
    server.handler = lambda message: server.respond(
        message[1], 41,
        {"message": "Invalid object handle: project closed"})
    req = conn.call("UndoStack/get", "handle")
    with pytest.raises(librepcb_rpc.RpcInvalidHandle) as info:
        req.wait(timeout=5)
    assert info.value.code == 41
    assert info.value.canonical == "Invalid object handle"
    assert info.value.message == "Invalid object handle: project closed"
    assert info.value.payload == {
        "message": "Invalid object handle: project closed"}
    # The error is delivered to the callbacks, and it is raised again
    # on every wait().
    errors = []
    req.on_error(errors.append)
    assert errors == [info.value]
    with pytest.raises(librepcb_rpc.RpcInvalidHandle):
        req.wait(timeout=5)


def test_unknown_error_code(conn, server):
    server.handler = lambda message: server.respond(
        message[1], 555, {"message": "Some future error"})
    with pytest.raises(librepcb_rpc.RpcError) as info:
        conn.call("ping").wait(timeout=5)
    # Codes unknown to this specification revision fall back to the base
    # class, with the code attached.
    assert type(info.value) is librepcb_rpc.RpcError
    assert info.value.code == 555
    assert info.value.message == "Some future error"


def test_wait_timeout_and_late_response(conn, server):
    state = {}

    def slow(message):
        if message[0] == 0:
            state["msgid"] = message[1]  # No response yet.

    server.handler = slow
    req = conn.call("ping")
    with pytest.raises(TimeoutError):
        req.wait(timeout=0.2)
    assert not req.done()
    # The request stays pending — a late response still completes it.
    server.respond(state["msgid"], 0, {"late": True})
    assert req.wait(timeout=5) == {"late": True}


def test_cancel(conn, server):
    state = {}

    def on_cancel(message):
        if message[0] == 0:
            state["msgid"] = message[1]
        elif message[0] == 3:
            server.respond(message[1], 99, {"message": "Request cancelled"})

    server.handler = on_cancel
    req = conn.call("RuleCheck/run", "handle")
    assert req.cancel()
    with pytest.raises(librepcb_rpc.RpcCancelled) as info:
        req.wait(timeout=5)
    assert info.value.code == 99
    # A completed request cannot be cancelled anymore.
    assert req.cancel() is False


def test_connection_closed(server, keypair):
    conn = librepcb_rpc.connect(name="test-client", keypair=keypair,
                                instance=mock_instance(server.port),
                                timeout=5)
    server.handler = lambda message: None  # No response.
    req = conn.call("ping")
    server.close()
    with pytest.raises(ConnectionError):
        req.wait(timeout=5)
    assert conn.closed
    conn.close()


def test_concurrent_calls(conn, server):
    server.handler = lambda message: server.respond(
        message[1], 0, message[3].get("i"))
    # Pipelined requests are correlated by msgid, in any order.
    requests = [conn.call("ping", i=i) for i in range(10)]
    assert [req.wait(timeout=5) for req in requests] == list(range(10))
