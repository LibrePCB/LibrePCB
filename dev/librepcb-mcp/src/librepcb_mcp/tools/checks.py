"""Tools for the rule checks: The electrical rule check (ERC) of a project
and the design rule check (DRC) of a board, plus approving messages."""

import json

from mcp.server.mcpserver.exceptions import ToolError

# The DRC may take a while on large boards.
DRC_TIMEOUT = 600.0

_KINDS = ("erc", "drc")


def _target(session, check, project, board):
    """Resolve the checked document to (handle, project_handle, info).

    The ERC runs on the project, the DRC on a board (default: the
    first one). The info describes the target for the tool output.
    """
    check = check.lower()
    if check not in _KINDS:
        raise ToolError(
            f"Invalid check {check!r}: Use 'erc' (electrical rule check "
            "of the project) or 'drc' (design rule check of a board).")
    if check == "erc":
        if board is not None:
            raise ToolError(
                "The ERC checks the whole project: Do not pass a board "
                "(or use check='drc').")
        handle, summary = session.resolve_project(project)
        return handle, handle, {"check": "erc", "project": summary["name"]}
    handle, document, summary = session.resolve_board(project, board)
    return handle, summary["obj"], {
        "check": "drc",
        "project": summary["name"],
        "board": document.get("name"),
    }


def _state_id(session, project_handle):
    """The undo stack state of a project, to detect modifications."""
    return session.call("UndoStack/get", project_handle).get("id")


def register(mcp, session):

    @mcp.tool()
    def run_rule_checks(check: str = "erc", project: str | int | None = None,
                        board: str | int | None = None, quick: bool = False,
                        include_approved: bool = False) -> str:
        """Run a rule check and list its messages (errors, warnings and
        hints), each with an index for approve_rule_checks.

        check='erc' runs the electrical rule check of the project
        (e.g. unconnected pins, missing parts), check='drc' runs the
        design rule check of a board (default: the first board; may be
        given by name, UUID or 1-based index). quick=true runs only the
        most important DRC checks (much faster, partial result).

        Approved messages (deliberately accepted by the user) are
        omitted unless include_approved is true; the counts always
        include them. The indices stay valid until the project is
        modified — then run the check again."""
        handle, project_handle, info = _target(session, check, project,
                                               board)
        state = _state_id(session, project_handle)
        if info["check"] == "drc":
            info["quick"] = quick
            result = session.call("RuleCheck/run", handle, quick=quick,
                                  timeout=DRC_TIMEOUT)
        else:
            result = session.call("RuleCheck/run", handle)
        messages = result.get("messages", [])
        session.rule_checks[(info["check"], handle)] = {
            "state": state,
            "messages": messages,
        }
        counts = {"error": 0, "warning": 0, "hint": 0, "approved": 0}
        listed = []
        for index, message in enumerate(messages, start=1):
            if message.get("approved"):
                counts["approved"] += 1
                if not include_approved:
                    continue
            else:
                severity = message.get("severity")
                counts[severity] = counts.get(severity, 0) + 1
            entry = {
                "index": index,
                "severity": message.get("severity"),
                "message": message.get("message"),
                "approved": message.get("approved", False),
            }
            if message.get("description"):
                entry["description"] = message["description"]
            listed.append(entry)
        return json.dumps({
            **info,
            # Counts of the non-approved messages per severity, plus
            # the number of approved ones.
            "counts": counts,
            "messages": listed,
        }, indent=2)

    @mcp.tool()
    def approve_rule_checks(indices: list[int], check: str = "erc",
                            project: str | int | None = None,
                            board: str | int | None = None,
                            approved: bool = True) -> str:
        """Approve (or with approved=false, un-approve) rule check
        messages by their index from the last run_rule_checks call of
        the same check and project/board.

        Approve only messages which are really fine by design (e.g. an
        intentionally unconnected pin) — real problems should be fixed
        instead. Approvals are stored in the project, so save it to
        keep them."""
        if not indices:
            raise ToolError("No message indices given.")
        handle, project_handle, info = _target(session, check, project,
                                               board)
        last = session.rule_checks.get((info["check"], handle))
        if last is None:
            raise ToolError(
                f"The {info['check'].upper()} was not run yet: Call "
                "run_rule_checks first, then approve its messages by "
                "index.")
        if _state_id(session, project_handle) != last["state"]:
            raise ToolError(
                "The project was modified since the last run_rule_checks "
                "call, so its message indices may be outdated: Run the "
                "check again and use the new indices.")
        messages = last["messages"]
        invalid = [i for i in indices if not 1 <= i <= len(messages)]
        if invalid:
            raise ToolError(
                f"Invalid message indices {invalid} (valid: 1-"
                f"{len(messages)}).")
        selected = [messages[i - 1] for i in dict.fromkeys(indices)]
        session.call("RuleCheck/set", handle,
                     messages=[message["obj"] for message in selected],
                     approved=approved)
        for message in selected:
            message["approved"] = approved
        return json.dumps({
            **info,
            "approved" if approved else "unapproved": [
                message.get("message") for message in selected
            ],
        }, indent=2)
