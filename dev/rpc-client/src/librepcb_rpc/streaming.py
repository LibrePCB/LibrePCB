"""The rolling merge of streamed result fragments (message type 2).

See the protocol documentation (dev/doxygen/pages/rpc_interface.md):
Request-scoped notifications may carry a "result" member with partial
result data, which is merged into a rolling result on the client side —
maps recursively, arrays appended, everything else (including nil)
overwritten, no deletion semantics. The final response payload merges
into it the same way and only carries the data which was not delivered
yet, so the response alone is always the complete result.
"""

# The internal state before the first fragment arrived.
EMPTY = object()


def merge(current, fragment):
    """Merge a fragment into the rolling result, returning the new state.

    The inputs are not modified. The first fragment (current is EMPTY)
    simply becomes the new state.
    """
    if current is EMPTY:
        return fragment
    if isinstance(current, dict) and isinstance(fragment, dict):
        merged = dict(current)
        for key, value in fragment.items():
            if key in merged:
                merged[key] = merge(merged[key], value)
            else:
                merged[key] = value
        return merged
    if isinstance(current, list) and isinstance(fragment, list):
        return current + fragment
    return fragment
