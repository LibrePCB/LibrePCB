"""
A minimal MCP client to test the MCP server
"""

import json
import queue
import subprocess
import threading
import time
from pathlib import Path


def get_tool_text(result):
    """
    Get the concatenated text content of a tool result
    """
    return "\n".join(
        block["text"] for block in result["content"] if block.get("type") == "text"
    )


class McpClient:
    """
    A minimal MCP client, driving the MCP server subprocess over stdio
    (line-delimited JSON-RPC)

    Provides a low-level API to send raw requests (`request()` and
    `call_tool()`) and a high-level API to call tools with checked results
    (`call()` and `call_error()`).
    """

    def __init__(self, executable, config_dir, env, key=None):
        """
        Start the MCP server and perform the MCP handshake

        Without a given key (hex encoded seed), a fresh client key is
        created: The connection request pops up in the application and has
        to be confirmed interactively. The environment of the application
        is used to discover its instance file (in its isolated runtime
        directory).
        """
        if key is not None:
            (Path(config_dir) / "rpc-client-key").write_text(key)
        self.proc = subprocess.Popen(
            [executable],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=dict(env, LIBREPCB_MCP_CONFIG_DIR=str(config_dir)),
            text=True,
            encoding="utf-8",
        )
        # Drain stderr continuously (otherwise the server could block
        # on a full pipe) and keep it for diagnostics.
        self.stderr_lines = []
        threading.Thread(target=self._drain_stderr, daemon=True).start()
        # Read stdout in the background too, to allow timeouts when the
        # server does not respond (instead of blocking forever).
        self.stdout_lines = queue.Queue()
        threading.Thread(target=self._read_stdout, daemon=True).start()
        self._id = 0
        self.called_tools = set()  # Names of all called tools
        try:
            # The MCP handshake (must not be delayed by the RPC connection,
            # which is established in the background).
            result = self.request(
                "initialize",
                {
                    "protocolVersion": "2024-11-05",
                    "capabilities": {},
                    "clientInfo": {"name": "pytest", "version": "0"},
                },
            )
            assert result["serverInfo"]["name"] == "librepcb", result
            self.notify("notifications/initialized")
        except BaseException:
            self.close()
            raise

    def __enter__(self):
        return self

    def __exit__(self, *exc_info):
        self.close()

    def close(self):
        self.proc.stdin.close()  # The server exits when stdin is closed.
        try:
            self.proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            raise

    # --- Helpers -------------------------------------------------------------

    def stderr(self):
        """
        The last lines of the server's stderr, for diagnostics
        """
        return "--- MCP server stderr ---\n" + "".join(self.stderr_lines[-40:])

    def wait_for_project(self, name, timeout=10):
        """
        Wait until a project is open and return its status

        Projects passed on the command line are opened asynchronously after
        startup, so this needs to poll until it shows up.
        """
        deadline = time.time() + timeout
        while True:
            projects = self.call("status")["projects"]
            project = next((p for p in projects if p["name"] == name), None)
            if project:
                return project
            assert time.time() < deadline, f"project {name} did not show up"
            time.sleep(0.1)

    def _write(self, message):
        self.proc.stdin.write(json.dumps(message) + "\n")
        self.proc.stdin.flush()

    def _read_stdout(self):
        for line in self.proc.stdout:
            self.stdout_lines.put(line)
        self.stdout_lines.put("")  # EOF

    def _drain_stderr(self):
        for line in self.proc.stderr:
            self.stderr_lines.append(line)

    # --- Low-level API -------------------------------------------------------

    def notify(self, method):
        """
        Send a notification (without response)
        """
        self._write({"jsonrpc": "2.0", "method": method})

    def request(self, method, params=None, timeout=30):
        """
        Send a request and return its result
        """
        self._id += 1
        message = {"jsonrpc": "2.0", "id": self._id, "method": method}
        if params is not None:
            message["params"] = params
        self._write(message)
        deadline = time.time() + timeout
        while True:
            line = self.stdout_lines.get(timeout=max(deadline - time.time(), 0))
            assert line, "the MCP server closed its stdout\n" + self.stderr()
            response = json.loads(line)
            if response.get("id") == message["id"]:
                assert "error" not in response, response
                return response["result"]

    def call_tool(self, name, arguments=None):
        """
        Call a tool and return the raw result (content/isError)
        """
        self.called_tools.add(name)
        return self.request("tools/call", {"name": name, "arguments": arguments or {}})

    # --- High-level API ------------------------------------------------------

    def call(self, name, arguments=None):
        """
        Call a tool, check that it succeeds and return its parsed JSON result
        """
        return json.loads(self.call_text(name, arguments))

    def call_text(self, name, arguments=None):
        """
        Call a tool, check that it succeeds and return its text result
        """
        raw = self.call_tool(name, arguments)
        assert not raw.get("isError"), (
            f"tool {name} failed: {get_tool_text(raw)}\n" + self.stderr()
        )
        return get_tool_text(raw)

    def call_error(self, name, arguments=None):
        """
        Call a tool, check that it fails and return its error message
        """
        raw = self.call_tool(name, arguments)
        assert raw.get("isError") is True, raw
        return get_tool_text(raw)
