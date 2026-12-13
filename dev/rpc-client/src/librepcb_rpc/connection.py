"""The MessagePack RPC client for the LibrePCB RPC server.

Implements the wire protocol described in dev/doxygen/pages/rpc_interface.md:
the msgpack envelope (message types 0-3), the initialize/authenticate
handshake, request/response correlation by msgid, streamed result
fragments (merged with the rolling merge from streaming.py) and
cancellation. The public API:

    keypair = librepcb_rpc.generate_keypair()
    conn = librepcb_rpc.connect(name="my-client", keypair=keypair)
    # (Connects to the instance found by librepcb_rpc.find_instance().)
    result = (conn.call("UndoStack/undo", project)
              .on_progress(cb).on_data(cb).on_success(cb)
              .on_error(cb).on_finished(cb).wait(timeout=10))

Connection.call() maps positional arguments to the parameter order of
the specification (the generated api.METHODS) and keyword arguments by
name, so no parameter dicts have to be built by hand. The receiver
handle of non-static methods is just the first positional argument.
"""

import logging
import secrets
import socket
import threading

import umsgpack

from . import api
from .errors import RpcError, error_from_response
from .instance import find_instance
from .streaming import EMPTY, merge

logger = logging.getLogger(__name__)

# Timeout for establishing the TCP connection. Not used for the
# handshake — the confirmation of an unknown client key is interactive
# and may take arbitrarily long.
CONNECT_TIMEOUT = 10.0

# The reserved keys of request-scoped notifications (see the protocol
# documentation); everything else in such a payload is result data.
_PROGRESS_KEYS = ("progress", "step", "steps", "message")


class ProtocolVersionError(RuntimeError):
    """The server negotiated a protocol version which this client cannot
    speak (see the negotiation rules in the RPC server documentation)."""


class ServerVerificationError(RuntimeError):
    """The server could not prove its identity (i.e. it is not the
    LibrePCB instance described by the instance file). Any error response
    received before the identity was verified is attached as __cause__,
    but must not be trusted."""


class Connection:
    """An authenticated connection to a running LibrePCB instance.

    Created (and authenticated) by connect(), not instantiated directly.
    Thread-safe: call() may be used from any number of threads, the
    responses are correlated by msgid.
    """

    def __init__(self, sock):
        self._sock = sock
        self._file = sock.makefile("rb")
        self._send_lock = threading.Lock()
        self._state_lock = threading.Lock()
        self._msgid = 0
        self._pending = {}  # msgid -> RpcRequest
        self._closed = False
        # Filled in by connect():
        self.server_version = None
        self.session = None
        threading.Thread(target=self._read_loop, daemon=True).start()

    # --- Requests -----------------------------------------------------------

    def call(self, method, *args, **kwargs):
        """Send a request and return the pending RpcRequest.

        Positional arguments are mapped to the parameter order of the
        specification, keyword arguments by name (mixing both is
        allowed). A TypeError is raised immediately when positional
        arguments cannot be mapped (unknown method), do not fit, or
        collide with keyword arguments. A call to an unknown method
        with keyword arguments only is passed through unchanged, which
        allows calling methods of newer servers.
        """
        params = dict(kwargs)
        if args:
            names = api.METHODS.get(method)
            if names is None:
                raise TypeError(
                    f"unknown method {method!r}: positional arguments "
                    f"cannot be mapped")
            if len(args) > len(names):
                raise TypeError(
                    f"{method}: too many positional arguments "
                    f"({len(args)} for {len(names)})")
            for name, value in zip(names, args):
                if name in params:
                    raise TypeError(f"{method}: duplicate argument {name!r}")
                params[name] = value
        return self._request(method, params)

    # --- Message handling (reader thread) ----------------------------------

    def _read_loop(self):
        try:
            while True:
                try:
                    message = umsgpack.unpack(self._file)
                except Exception:
                    break  # EOF or decoding error: Connection is broken.
                try:
                    self._dispatch(message)
                except Exception:
                    logger.exception("error while processing a message")
        finally:
            try:
                self._file.close()  # Releases the socket reference.
            except OSError:
                pass
        self._on_closed()

    def _dispatch(self, message):
        if not (isinstance(message, list) and message):
            return
        if message[0] == 1 and len(message) == 4:
            # A response: Exactly one per request, possibly out of order.
            with self._state_lock:
                request = self._pending.pop(message[1], None)
            if request is not None:
                request._finish(message[2], message[3])
        elif message[0] == 2 and len(message) == 3:
            # A request-scoped notification (progress and/or data).
            with self._state_lock:
                request = self._pending.get(message[1])
            if request is not None:
                request._on_notification(message[2])
        else:
            # Type 0/3 messages would be requests/cancels initiated by
            # the application; not supported by this client (yet).
            logger.debug("ignoring message %r", message)

    def _on_closed(self):
        with self._state_lock:
            if self._closed:
                return
            self._closed = True
            pending = list(self._pending.values())
            self._pending.clear()
        for request in pending:
            request._fail(ConnectionError("connection closed"))

    # --- Lifecycle ------------------------------------------------------------

    @property
    def closed(self):
        with self._state_lock:
            return self._closed

    def close(self):
        """Close the connection. Pending requests fail with a
        ConnectionError (from their wait()/callbacks)."""
        # shutdown() takes effect even while the reader thread holds a
        # buffered file on the socket (a plain close() would not), so
        # the reader thread wakes up and notices the closure.
        try:
            self._sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        try:
            self._sock.close()
        except OSError:
            pass
        # Mark the connection closed right away (and fail pending
        # requests) instead of relying on the reader thread noticing
        # the shutdown — it calls _on_closed() again, which is a no-op.
        self._on_closed()

    def __enter__(self):
        return self

    def __exit__(self, *exc_info):
        self.close()

    # --- Internals ---------------------------------------------------------------

    def _request(self, method, params):
        with self._state_lock:
            self._msgid += 1
            msgid = self._msgid
            request = RpcRequest(self, msgid, method)
            self._pending[msgid] = request
        try:
            self._send([0, msgid, method, params])
        except BaseException:
            with self._state_lock:
                self._pending.pop(msgid, None)
            raise
        return request

    def _send(self, message):
        with self._send_lock:
            self._sock.sendall(umsgpack.packb(message))


class RpcRequest:
    """A pending (or completed) request, as returned by Connection.call().

    Callbacks are registered chainably and fire on the connection's
    reader thread — or, when registered after the request completed,
    immediately on the registering thread. Callbacks must not block on
    the connection (they run on the thread which processes the
    responses). Note that wait() may return before late callbacks
    fired; when in doubt, use the callbacks instead of wait().

    wait() returns the complete result — everything which was streamed
    in notifications is merged in (see streaming.py), so the response
    alone is always the complete result.
    """

    def __init__(self, conn, msgid, method):
        self._conn = conn
        self._msgid = msgid
        self.method = method
        self._lock = threading.Lock()
        self._event = threading.Event()
        self._done = False
        self._result = None
        self._error = None
        self._merge_state = EMPTY
        self._progress_callbacks = []
        self._data_callbacks = []
        self._success_callbacks = []
        self._error_callbacks = []
        self._finished_callbacks = []

    # --- Callback registration (chainable) --------------------------------

    def on_progress(self, callback):
        """Register callback(state): the reserved state members of a
        notification (progress/step/steps/message), when present.

        Progress is transient — a callback registered after the
        messages arrived does not fire for them anymore."""
        self._progress_callbacks.append(callback)
        return self

    def on_data(self, callback):
        """Register callback(chunk): the new data of each message — the
        raw fragments (not the rolling merge), including the residual
        data of the final response. All chunks together merge into
        exactly the result of wait()."""
        self._data_callbacks.append(callback)
        return self

    def on_success(self, callback):
        """Register callback(result): the final merged result.

        When the request already completed successfully, the callback
        fires immediately on the registering thread. It never fires for
        failed requests."""
        with self._lock:
            if not self._done:
                self._success_callbacks.append(callback)
                return self
            result, error = self._result, self._error
        if error is None:
            callback(result)
        return self

    def on_error(self, callback):
        """Register callback(error): the RpcError (or a ConnectionError).

        When the request already failed, the callback fires immediately
        on the registering thread. It never fires for successful
        requests."""
        with self._lock:
            if not self._done:
                self._error_callbacks.append(callback)
                return self
            error = self._error
        if error is not None:
            callback(error)
        return self

    def on_finished(self, callback):
        """Register callback(outcome): the result or the error, exactly
        one of them (fired after the success/error callbacks).

        When the request already completed, the callback fires
        immediately on the registering thread."""
        with self._lock:
            if not self._done:
                self._finished_callbacks.append(callback)
                return self
            outcome = self._error if self._error is not None else self._result
        callback(outcome)
        return self

    # --- Waiting ---------------------------------------------------------------

    def wait(self, timeout=None):
        """Block until the request completes, returning the complete
        (rolling-merged) result.

        Raises the matching RpcError subclass when the request failed,
        a ConnectionError when the connection was lost, and a
        TimeoutError on a local timeout — the request stays pending on
        the server in that case, so call cancel() if desired."""
        if not self._event.wait(timeout):
            raise TimeoutError(f"{self.method}: timed out")
        if self._error is not None:
            raise self._error
        return self._result

    def done(self):
        """Whether the request completed (non-blocking poll)."""
        return self._done

    def cancel(self):
        """Ask the server to cancel the request ([3, msgid]).

        Returns False if the request already completed, True when the
        cancel message was sent. The request still completes exactly
        once — with a cancellation error or, when the work already
        finished, with the normal result."""
        if self._done:
            return False
        self._conn._send([3, self._msgid])
        return True

    # --- Completion (called on the reader thread) -----------------------------

    def _finish(self, status, payload):
        """Complete the request from a response message."""
        with self._lock:
            if self._done:
                return  # Exactly-once: Ignore late/duplicate responses.
            error = None
            if status == 0:
                # The response merges into the rolling result and only
                # carries the data which was not delivered yet. A nil
                # response means that there is no data at all.
                if payload is not None:
                    data_callbacks = list(self._data_callbacks)
                    self._merge_state = merge(self._merge_state, payload)
                else:
                    data_callbacks = []
                self._result = self._merge_state
                success_callbacks = list(self._success_callbacks)
            else:
                data_callbacks = []
                success_callbacks = []
                error = error_from_response(status, payload)
                self._error = error
            error_callbacks = (
                list(self._error_callbacks) if error is not None else [])
            finished_callbacks = list(self._finished_callbacks)
            outcome = error if error is not None else self._result
            self._done = True
            self._event.set()
        # Fire outside the lock; wait() may return concurrently.
        for callback in data_callbacks:
            callback(payload)
        for callback in success_callbacks:
            callback(self._result)
        for callback in error_callbacks:
            callback(error)
        for callback in finished_callbacks:
            callback(outcome)

    def _fail(self, error):
        """Complete the request with a local error (connection lost)."""
        with self._lock:
            if self._done:
                return
            self._error = error
            self._done = True
            error_callbacks = list(self._error_callbacks)
            finished_callbacks = list(self._finished_callbacks)
            self._event.set()
        for callback in error_callbacks:
            callback(error)
        for callback in finished_callbacks:
            callback(error)

    def _on_notification(self, payload):
        """Deliver a request-scoped notification (message type 2)."""
        if not isinstance(payload, dict):
            logger.debug("ignoring notification %r", payload)
            return
        with self._lock:
            if self._done:
                return  # Notifications only arrive while pending.
            state = {
                key: payload[key]
                for key in _PROGRESS_KEYS if key in payload
            }
            has_data = "result" in payload
            if has_data:
                self._merge_state = merge(self._merge_state, payload["result"])
            progress_callbacks = (
                list(self._progress_callbacks) if state else [])
            data_callbacks = (
                list(self._data_callbacks) if has_data else [])
        for callback in progress_callbacks:
            callback(state)
        for callback in data_callbacks:
            callback(payload["result"])


def connect(name, keypair, *, instance=None, timeout=None):
    """Connect to the RPC server of a running LibrePCB instance and
    authenticate (initialize handshake, instance proofs + Ed25519
    signature, see the RPC server documentation).

    Args:
        name: The client name, shown in the connection request
            notification when the key is not confirmed yet.
        keypair: The client identity (see auth.generate_keypair()).
            Where the key is persisted is up to the caller — this
            library does not touch the filesystem.
        instance: The instance to connect to (see instance.py). Defaults
            to instance.find_instance(), i.e. the instance selected by
            the LIBREPCB_INSTANCE environment variable, or the most
            recently started one.
        timeout: Timeout (seconds) for each handshake response. The
            interactive confirmation of an unknown key takes
            arbitrarily long, so the default is to wait forever.

    Returns the authenticated Connection. Raises LookupError if no
    instance was found, ServerVerificationError if the server could not
    prove its identity, the generated error classes on authentication
    failures (e.g. RpcAccessDenied), ProtocolVersionError when the
    negotiated protocol version is not supported by this client, and
    OSError when no server listens.
    """
    if instance is None:
        instance = find_instance()
    sock = socket.create_connection(("127.0.0.1", instance.port),
                                    timeout=CONNECT_TIMEOUT)
    sock.settimeout(None)
    conn = Connection(sock)
    try:
        result = conn.call(
            "initialize", protocol=api.PROTOCOL_VERSION).wait(timeout)
        if result.get("protocol") != api.PROTOCOL_VERSION:
            raise ProtocolVersionError(
                f"the server speaks RPC protocol {result.get('protocol')}, "
                f"this client only supports {api.PROTOCOL_VERSION}")
        nonce = result.get("nonce")
        if not isinstance(nonce, str) or not nonce:
            raise RuntimeError(f"invalid initialize response: {result!r}")

        # The server proves its identity as soon as it has verified our
        # proof (in advance by a notification if the user has to confirm
        # the connection), so nothing received before must be trusted.
        client_nonce = secrets.token_hex(32)
        verified = threading.Event()

        def verify(data):
            if isinstance(data, dict) and instance.verify_server_proof(
                    client_nonce, data.get("proof")):
                verified.set()

        try:
            result = conn.call(
                "authenticate", name=name, nonce=client_nonce,
                proof=instance.client_proof(nonce),
                pubkey=keypair.pubkey_hex,
                signature=keypair.sign(nonce.encode()).hex(),
            ).on_data(verify).wait(timeout)
        except RpcError as e:
            if not verified.is_set():
                raise ServerVerificationError(
                    "the server could not prove its identity") from e
            raise
        verify(result)
        if not verified.is_set():
            raise ServerVerificationError(
                "the server could not prove its identity")
        if result.get("session") != instance.session:
            raise ServerVerificationError(
                f"unexpected session {result.get('session')!r}")
        conn.server_version = result.get("version")
        conn.session = result.get("session")
    except BaseException:
        conn.close()
        raise
    return conn
