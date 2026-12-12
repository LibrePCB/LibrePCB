"""Ed25519 keypairs for RPC client authentication.

The library is storage-agnostic: It creates keypairs, but where the
private key is persisted is entirely up to the client applications (our
own clients use a gitignored ".config.json" in their app directory, see
dev/plans/mcp-server.md). This module never touches the filesystem.

How the authentication works (see the RPC server documentation): The
client sends its public key with the `authenticate` request and proves
possession of the private key by signing the nonce from the `initialize`
response. A key which is unknown to the server is confirmed
interactively by the user; known keys are accepted silently.
"""

from nacl.signing import SigningKey


class KeyPair:
    """An Ed25519 keypair identifying a client application.

    Created with generate_keypair() or loaded from a persisted private
    key with from_private_hex().
    """

    def __init__(self, signing_key):
        self._signing_key = signing_key

    @classmethod
    def from_private_hex(cls, private_hex):
        """Load a keypair from a persisted private key (hex encoded)."""
        return cls(SigningKey(bytes.fromhex(private_hex)))

    @property
    def private_hex(self):
        """The private key (the raw 32-byte seed, hex encoded).

        This is what client applications may persist."""
        return self._signing_key.encode().hex()

    @property
    def pubkey_hex(self):
        """The public key, as sent to the server (64 hex characters)."""
        return self._signing_key.verify_key.encode().hex()

    def sign(self, message):
        """Sign a message (bytes) and return the raw 64-byte signature."""
        return self._signing_key.sign(message).signature


def generate_keypair():
    """Generate a fresh, random keypair."""
    return KeyPair(SigningKey.generate())
