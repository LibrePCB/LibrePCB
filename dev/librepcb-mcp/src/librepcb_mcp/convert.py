"""Conversions between the MCP world and the RPC wire format.

The RPC protocol uses plain integers (lengths in nanometers, angles in
microdegrees, see the RPC API documentation), while the MCP tools work
with JSON-friendly floats in millimeters and degrees.
"""


def mm_to_nm(value):
    """Millimeters (float) -> nanometers (int), rounded."""
    return round(value * 1_000_000)


def nm_to_mm(value):
    """Nanometers (int) -> millimeters (float)."""
    return value / 1_000_000


def deg_to_udeg(value):
    """Degrees (float) -> microdegrees (int), rounded."""
    return round(value * 1_000_000)


def udeg_to_deg(value):
    """Microdegrees (int) -> degrees (float)."""
    return value / 1_000_000
