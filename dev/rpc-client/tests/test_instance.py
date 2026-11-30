"""Tests for instance.py (discovery of instance files and proofs)."""

import hashlib
import hmac
import json
import os
import sys

import pytest

import librepcb_rpc
from librepcb_rpc import instance as instance_mod


def write_instance(directory, session, rpc_port=1234, locked=True):
    """Create an instance file (like the application does). Returns the
    open lock file handle, which keeps the lock alive."""
    os.makedirs(directory, exist_ok=True)
    with open(os.path.join(directory, f"{session}.json"), "w") as f:
        json.dump({"format": 1, "version": "2.0.0", "pid": 42,
                   "session": session, "workspace": "/ws",
                   "rpc_port": rpc_port, "secret": "00" * 32}, f)
    lock = open(os.path.join(directory, f"{session}.lock"), "w")
    if locked:
        if sys.platform == "win32":
            import msvcrt
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(lock.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
    return lock


def test_proofs():
    instance = librepcb_rpc.Instance(session="s", port=1, secret=bytes(32))
    expected = hmac.new(bytes(32), b"librepcb-client:abc",
                        hashlib.sha256).hexdigest()
    assert instance.client_proof("abc") == expected
    server = instance._proof("librepcb-server:", "xyz")
    assert instance.verify_server_proof("xyz", server)
    assert not instance.verify_server_proof("xyz", instance.client_proof("xyz"))
    assert not instance.verify_server_proof("xyz", None)


def test_discover(tmp_path):
    directory = str(tmp_path / "instances")
    locks = [
        write_instance(directory, "alive"),
        write_instance(directory, "stale", locked=False),
        write_instance(directory, "disabled", rpc_port=None),
    ]
    try:
        instances = librepcb_rpc.discover([directory])
        assert [i.session for i in instances] == ["alive"]
        assert instances[0].port == 1234
        assert instances[0].secret == bytes(32)
        assert instances[0].workspace == "/ws"

        found = librepcb_rpc.find_instance(dirs=[directory])
        assert found.session == "alive"
        with pytest.raises(LookupError):
            librepcb_rpc.find_instance("other", dirs=[directory])
        with pytest.raises(LookupError):
            librepcb_rpc.find_instance(dirs=[str(tmp_path / "missing")])
    finally:
        for lock in locks:
            lock.close()


def test_candidate_dirs(monkeypatch):
    if sys.platform in ("win32", "darwin"):
        assert len(instance_mod.candidate_dirs()) == 1
    else:
        monkeypatch.setenv("XDG_RUNTIME_DIR", "/run/user/1000")
        assert instance_mod.candidate_dirs() == [
            "/run/user/1000/LibrePCB/instances",
            "/run/user/1000/app/org.librepcb.LibrePCB/LibrePCB/instances",
            "/run/user/1000/snap.librepcb/LibrePCB/instances",
        ]
