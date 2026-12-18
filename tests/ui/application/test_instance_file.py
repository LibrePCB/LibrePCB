"""
Test the instance file announcing the running application to other processes
"""

import os
import re
import stat
import sys

import slint_testing
from slint_testing import keys


def test(librepcb, helpers):
    with librepcb.open() as app:
        instance_file = helpers.wait_for_instance_file(librepcb)
        path = instance_file.path
        lock_path = instance_file.lock_path
        data = instance_file.data

        # Check files.
        assert os.path.basename(path) == data["session"] + ".json"
        assert sorted(os.listdir(librepcb.instances_dir)) == sorted(
            [os.path.basename(path), os.path.basename(lock_path)]
        )
        assert instance_file.is_locked()

        # Check file permissions.
        if sys.platform != "win32":
            mode = lambda p: stat.S_IMODE(os.stat(p).st_mode)
            assert mode(librepcb.instances_dir) == 0o700
            assert mode(path) == 0o600
            assert mode(lock_path) == 0o600

        # Check content.
        assert data["pid"] == app.process.pid
        assert re.fullmatch(r"[0-9a-f-]{36}", data["session"])
        assert re.fullmatch(r"[0-9a-f]{64}", data["secret"])
        assert isinstance(data["version"], str) and data["version"]
        assert data["workspace"] == librepcb.workspace_path.replace("\\", "/")
        assert isinstance(data["rpc_port"], int)
        assert set(data) == {
            "pid",
            "session",
            "secret",
            "version",
            "workspace",
            "rpc_port",
        }

    # The test framework terminates the application without a proper
    # shutdown (like a crash), so the files are still there, but the
    # operating system released the lock.
    app.process.wait(10)
    assert os.path.exists(path)
    assert not instance_file.is_locked()

    # A new instance removes the stale files, and on a proper shutdown it
    # removes its own files too.
    with librepcb.open() as app:
        assert helpers.wait_for_instance_file(librepcb).path != path
        assert not os.path.exists(path)
        assert not os.path.exists(lock_path)
        try:
            app.trigger_shortcut([keys.Control, "q"])
        except slint_testing.RequestError:
            pass  # The window was closed before the keys were released.
        app.process.wait(10)
        assert os.listdir(librepcb.instances_dir) == []
