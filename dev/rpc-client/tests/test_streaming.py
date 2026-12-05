"""Tests for streaming.py (the rolling merge of result fragments)."""

from librepcb_rpc.streaming import EMPTY, merge


def test_merge_first_fragment():
    assert merge(EMPTY, {"a": 1}) == {"a": 1}
    assert merge(EMPTY, None) is None
    assert merge(EMPTY, [1, 2]) == [1, 2]
    assert merge(EMPTY, 5) == 5


def test_merge_maps_recursively():
    state = {"a": {"x": 1, "y": 2}, "b": 1}
    state = merge(state, {"a": {"y": 3, "z": 4}})
    assert state == {"a": {"x": 1, "y": 3, "z": 4}, "b": 1}


def test_merge_lists_append():
    assert merge({"a": [1]}, {"a": [2, 3]}) == {"a": [1, 2, 3]}


def test_merge_overwrites():
    # Everything which is not map+map or list+list overwrites —
    # including nil (there are no deletion semantics).
    assert merge({"a": 1}, {"a": 2}) == {"a": 2}
    assert merge({"a": 1}, {"a": None}) == {"a": None}
    assert merge({"a": [1]}, {"a": 2}) == {"a": 2}
    assert merge({"a": {"x": 1}}, {"a": None}) == {"a": None}
    assert merge(None, {"a": 1}) == {"a": 1}
    assert merge({"a": 1}, None) is None


def test_merge_does_not_mutate():
    state = {"a": {"x": [1]}}
    merged = merge(state, {"a": {"x": [2]}})
    assert state == {"a": {"x": [1]}}
    assert merged == {"a": {"x": [1, 2]}}
