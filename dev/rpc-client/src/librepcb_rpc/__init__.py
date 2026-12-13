"""A Python client library for the LibrePCB RPC server (protocol v2).

See dev/plans/mcp-server.md for the design and
dev/doxygen/pages/rpc_interface.md for the wire protocol.
"""

from . import errors
from .auth import KeyPair, generate_keypair
from .connection import (
    Connection,
    ProtocolVersionError,
    RpcRequest,
    ServerVerificationError,
    connect,
)
from .instance import Instance, discover, find_instance
from .errors import *  # noqa: F401,F403 — the generated error classes

__all__ = [
    "Connection",
    "Instance",
    "KeyPair",
    "ProtocolVersionError",
    "RpcRequest",
    "ServerVerificationError",
    "connect",
    "discover",
    "find_instance",
    "generate_keypair",
    *errors.__all__,
]
