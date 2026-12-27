"""
Test the generic functionality of the RPC server: The protocol, the
authentication, the access control and the error handling
"""

import secrets

import umsgpack
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

from .rpcclient import RpcClient, Status


def test_initialize(librepcb, helpers):
    """
    The handshake: Version negotiation and the rejection of requests before
    the authentication.
    """
    with librepcb.open():
        instance_file = helpers.wait_for_instance_file(librepcb)
        with RpcClient(instance_file) as rpc:
            rpc.initialize()

            # The handshake does not authenticate anything yet, so any
            # other request (except ping) is rejected at this point.
            status, payload = rpc.request(2, "ping", {})
            assert status == Status.SUCCESS, payload
            status, payload = rpc.request(3, "~ProjectEditor/list", {})
            assert status == Status.UNAUTHENTICATED, payload

        # Version negotiation: The server never rejects a valid version.
        for offer in (99, 0):
            with RpcClient(instance_file) as rpc:
                rpc.initialize(protocol=offer)

        # A missing, mistyped or negative protocol version is
        # rejected as invalid arguments.
        for params in ({}, {"protocol": "1"}, {"protocol": -1}):
            with RpcClient(instance_file) as rpc:
                rpc.call_error(Status.INVALID_ARGS, "initialize", **params)


def test_authenticate(librepcb, helpers):
    """
    The authentication (Ed25519 with interactive confirmation of unknown
    clients) and the rejection of invalid authentication requests.
    """
    # A fresh client keypair for this test run: Its key is unknown to the
    # server, so the first connection needs an interactive confirmation.
    client_key = Ed25519PrivateKey.generate()

    with librepcb.open():
        instance_file = helpers.wait_for_instance_file(librepcb)

        # An invalid signature is rejected, and the connection stays
        # unauthenticated.
        with RpcClient(instance_file) as rpc:
            params = rpc.build_auth_params(client_key, rpc.initialize())
            params["signature"] = "00" * 64
            rpc.request_error(2, "authenticate", params, Status.ACCESS_DENIED)
            status, payload = rpc.request(3, "~ProjectEditor/list", {})
            assert status == Status.UNAUTHENTICATED, payload

        # A client which cannot prove that it has read the instance
        # file (e.g. a process of another user) is rejected
        # immediately — even with an unknown key, i.e. the user is not
        # asked for confirmation — and the server does not reveal its
        # proof. A too short client nonce is rejected as well.
        unknown_key = Ed25519PrivateKey.generate()
        for secret, client_nonce, code in [
            ("00" * 32, secrets.token_hex(32), Status.ACCESS_DENIED),
            (None, "short", Status.INVALID_ARGS),
        ]:
            with RpcClient(instance_file, secret=secret) as rpc:
                params = rpc.build_auth_params(
                    unknown_key, rpc.initialize(), client_nonce
                )
                payload = rpc.request_error(2, "authenticate", params, code)
                assert "proof" not in payload, payload
        with RpcClient(instance_file) as rpc:
            params = rpc.build_auth_params(unknown_key, rpc.initialize())
            del params["proof"]
            rpc.request_error(2, "authenticate", params, Status.ACCESS_DENIED)

        # Cancelling a pending connection request denies access. This
        # needs another unknown key: The first key was confirmed above,
        # so it would be accepted silently.
        with RpcClient(instance_file) as rpc:
            params = rpc.build_auth_params(unknown_key, rpc.initialize())
            rpc.send([0, 2, "authenticate", params])
            message = rpc.receive()  # Notification with proof
            assert message[0:2] == [2, 2], message
            message = rpc.receive()  # Notification with interactive=True
            assert message[0:2] == [2, 2], message
            rpc.send([3, 2])
            message = rpc.receive()
            assert message[0:2] == [1, 2], message
            assert message[2] == Status.CANCELLED, message
            assert message[3]["message"] == "Request cancelled.", message


def test_errors(librepcb, helpers):
    """
    Error handling, protocol-level methods and pipelining.
    """
    with librepcb.open():
        instance_file = helpers.wait_for_instance_file(librepcb)
        with RpcClient.authenticated(instance_file) as rpc:
            # Unknown method → MethodNotFound, the connection stays open.
            rpc.request_error(7, "Foo/bar", {}, Status.METHOD_NOT_FOUND)

            # Requests with msgid 0 are processed, but never answered — not
            # even with an error (several of them may be processed
            # concurrently), so the next message is the ping response.
            rpc.send([0, 0, "ping", {}])
            rpc.send([0, 0, "ping", {}])
            rpc.send([0, 0, "Foo/bar", {}])
            rpc.send([0, 0, 42, {}])
            status, result = rpc.request(14, "ping", {})
            assert status == Status.SUCCESS
            assert result == {}

            # Invalid envelopes (method not a string, params not a map) →
            # InvalidRequest, the connection stays open.
            for request in ([0, 8, 42, {}], [0, 8, "ping", None]):
                rpc.send(request)
                message = rpc.receive()
                assert message[0:2] == [1, 8], message
                assert message[2] == Status.INVALID_REQUEST, message
                assert message[3]["message"] == "Invalid request.", message

            # MessagePack ext values are not part of the value domain
            # either → InvalidArgs, the connection stays open.
            rpc.send([0, 12, "ping", {"foo": umsgpack.Ext(2, b"\x00" * 16)}])
            message = rpc.receive()
            assert message[0:2] == [1, 12], message
            assert message[2] == Status.INVALID_ARGS, message

            # A cancel for an unknown msgid is ignored (no response).
            rpc.send([3, 999])
            status, result = rpc.request(13, "ping", {})
            assert status == Status.SUCCESS
            assert result == {}

            # Pipelining: Send three requests without waiting for responses;
            # exactly three responses arrive.
            for msgid in (20, 21, 22):
                rpc.send([0, msgid, "ping", {}])
            for msgid in (20, 21, 22):
                message = rpc.receive()
                assert message[0:2] == [1, msgid], message
                assert message[2] == Status.SUCCESS, message
                assert message[3] == {}, message
