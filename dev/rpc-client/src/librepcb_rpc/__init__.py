"""A Python client library for the LibrePCB RPC server (protocol v2).

See dev/plans/mcp-server.md for the design and
dev/doxygen/pages/rpc_server.md for the wire protocol.
"""

from . import errors
from .auth import KeyPair, generate_keypair
from .connection import (
    DEFAULT_PORT,
    Connection,
    ProtocolVersionError,
    RpcRequest,
    connect,
)
from .errors import *  # noqa: F401,F403 — the generated error classes

__all__ = [
    "DEFAULT_PORT",
    "Connection",
    "KeyPair",
    "ProtocolVersionError",
    "RpcRequest",
    "connect",
    "generate_keypair",
    *errors.__all__,
]
