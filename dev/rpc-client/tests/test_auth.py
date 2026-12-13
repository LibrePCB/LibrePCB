"""Tests for auth.py (keypair handling)."""

import pytest
from nacl.signing import VerifyKey

import librepcb_rpc


def test_generate_keypair():
    keypair = librepcb_rpc.generate_keypair()
    # The public key is 32 raw bytes, i.e. 64 hex characters.
    assert len(keypair.pubkey_hex) == 64
    assert bytes.fromhex(keypair.pubkey_hex)
    # The private key (the seed) is 32 raw bytes.
    assert len(bytes.fromhex(keypair.private_hex)) == 32
    # A signature proves the possession of the private key.
    signature = keypair.sign(b"nonce")
    VerifyKey(bytes.fromhex(keypair.pubkey_hex)).verify(b"nonce", signature)


def test_keypair_from_private_hex():
    keypair = librepcb_rpc.generate_keypair()
    restored = librepcb_rpc.KeyPair.from_private_hex(keypair.private_hex)
    assert restored.private_hex == keypair.private_hex
    assert restored.pubkey_hex == keypair.pubkey_hex
    assert restored.sign(b"x") == keypair.sign(b"x")


def test_keypair_rejects_invalid_hex():
    with pytest.raises(ValueError):
        librepcb_rpc.KeyPair.from_private_hex("not-hex")
