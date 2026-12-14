"""
Test the RPC API methods related to projects
"""

from .rpcclient import RpcClient, Status


def test_project_editor(librepcb, helpers):
    """
    Listing the open projects and getting their details.
    """
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    with librepcb.open():
        instance_file = helpers.wait_for_instance_file(librepcb)
        with RpcClient.authenticated(instance_file) as rpc:
            # ProjectEditor.list → exactly the project opened via the CLI.
            project = rpc.wait_for_project()
            assert project["name"] == "Empty Project"
            for key in ["path", "dirty"]:
                assert key in project, f"missing key {key} in {project!r}"

            # ProjectEditor.get → details with sheets & boards. The object
            # handle is opaque: It's taken from the response as-is and passed
            # back unchanged, without inspecting it.
            result = rpc.call("ProjectEditor/get", obj=project["obj"])
            assert isinstance(result["sheets"], list), result
            assert isinstance(result["boards"], list), result


def test_undo_stack(librepcb, helpers):
    """
    Getting the undo stack state and undoing.
    """
    librepcb.add_project("Empty Project")
    librepcb.set_project("Empty Project/Empty Project.lpp")

    with librepcb.open():
        instance_file = helpers.wait_for_instance_file(librepcb)
        with RpcClient.authenticated(instance_file) as rpc:
            handle = rpc.wait_for_project()["obj"]

            # UndoStack.get → the project was just opened, so the stack is
            # clean and there's nothing to undo/redo.
            result = rpc.call("UndoStack/get", obj=handle)
            assert result["clean"] is True, result
            assert result["prev"] is None and result["next"] is None, result
            assert isinstance(result["id"], int), result

            # UndoStack.undo is allowed without asking the user, but the
            # stack is empty (→ UnexpectedState).
            rpc.call_error(Status.UNEXPECTED_STATE, "UndoStack/undo", obj=handle)
