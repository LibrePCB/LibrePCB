import os

import pytest


@pytest.fixture
def mcp_executable(request):
    """Path to the librepcb-mcp executable next to the LibrePCB executable
    (installation), or in its sibling directory (CMake build directory)."""
    librepcb = os.path.abspath(request.config.getoption("--librepcb-executable"))
    name = "librepcb-mcp" + (".exe" if os.name == "nt" else "")
    candidates = [
        os.path.join(os.path.dirname(librepcb), name),
        os.path.join(os.path.dirname(librepcb), os.pardir, "librepcb-mcp", name),
    ]
    for path in candidates:
        if os.path.exists(path):
            return os.path.abspath(path)
    raise Exception(f"MCP server executable not found in {candidates}.")
