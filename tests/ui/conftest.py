#!/usr/bin/env python

import glob
import http.server
import json
import os
import platform
import re
import shutil
import socket
import socketserver
import sys
import threading
import time
from collections.abc import Iterable
from copy import deepcopy

import pytest
import slint_testing

ROOT_DIR = os.path.dirname(__file__)
TESTS_DIR = os.path.dirname(ROOT_DIR)
REPO_DIR = os.path.dirname(TESTS_DIR)
DATA_DIR = os.path.join(TESTS_DIR, "data")

# Force large enough window size because UI elements are only visible
# if there is enough space for them. However, on the macOS CI runner, there
# seems to be only 1600x653 available (observed 2026-11-01 on macos-15).
WINDOW_SIZE = (1024, 640)

# Ed25519 private key of the RPC client "Test Client", which is registered in
# the test workspace with full access.
RPC_CLIENT_PRIVKEY = "b681889d0725532d7dab0822b6bac2968a7f88ddf220b7ce1803f15b666f6524"


def pytest_addoption(parser):
    parser.addoption(
        "--librepcb-executable",
        action="store",
        help="Path to librepcb executable to test",
    )


def pytest_report_header(config):
    return f"librepcb: {os.path.abspath(config.getoption('--librepcb-executable'))}"


# Avoid errors due to too long file path on Windows :-|
def _long_path(path):
    if os.name == "nt":
        return "\\\\?\\" + path.replace("/", "\\")
    else:
        return path


def _flatten(items):
    for x in items:
        if isinstance(x, Iterable) and not isinstance(x, (str, bytes)):
            yield from _flatten(x)
        else:
            yield x


def _query_children(element, query):
    segment = query[0].split("[")
    segment_name = segment[0]
    if segment_name.startswith("#"):
        segment_name = segment_name[1:]
        children = element.query_descendants().match_type_name(segment_name).find_all()
    elif "{" in segment_name:
        children = []
        start = segment_name.find("{")
        end = segment_name.find("}")
        for value in segment_name[start + 1 : end].split(","):
            name = segment_name[:start] + value + segment_name[end + 1 :]
            children += element.query_descendants().match_id(name).find_all()
    else:
        children = element.query_descendants().match_id(segment_name).find_all()
    if len(segment) > 1:
        index = int(segment[1][:-1])
        children = [children[index]]
    if len(query) > 1:
        children = [_query_children(child, query[1:]) for child in children]
    return children


class Rect:
    """
    Position & size of a UI element
    """

    def __init__(self, pos, size):
        self.pos = pos
        self.size = size

    def position_abs(self, rel_x, rel_y):
        """
        Convert a relative, normalized position to an absolute position

        For example (0, 0) to get the top left, (1, 1) to get the bottom
        right position of the UI element.
        """
        return (
            self.pos.x + self.size.width * rel_x,
            self.pos.y + self.size.height * rel_y,
        )

    @property
    def center_abs(self):
        """
        Get the absolute center position of the UI element
        """
        return self.position_abs(0.5, 0.5)


class Element:
    """
    Wrapper around slint_testing.Element

    Basically this wrapper only provides shorter names for the properties and
    functions, to keep test code as readable as possible.
    """

    def __init__(self, element):
        self._element = element

    @property
    def valid(self):
        return self._element.is_valid

    @property
    def position_abs(self):
        return self._element.absolute_position

    @property
    def size(self):
        return self._element.size

    @property
    def rect(self):
        return Rect(self.position_abs, self.size)

    @property
    def label(self):
        return self._element.accessible_label

    @property
    def placeholder(self):
        return self._element.accessible_placeholder_text

    @property
    def value(self):
        return self._element.accessible_value

    @property
    def checked(self):
        return self._element.accessible_checked

    @property
    def enabled(self):
        return self._element.accessible_enabled

    @property
    def readonly(self):
        return self._element.accessible_read_only

    @property
    def item_index(self):
        return self._element.accessible_item_index

    def trigger(self):
        self._element.invoke_accessible_default_action()

    def expand(self):
        self._element.invoke_accessible_expand_action()

    def increment(self):
        self._element.invoke_accessible_increment_action()

    def decrement(self):
        self._element.invoke_accessible_decrement_action()

    def click(self):
        self._element.single_click(slint_testing.PointerEventButton.Left)

    def mclick(self):
        self._element.single_click(slint_testing.PointerEventButton.Middle)

    def rclick(self):
        self._element.single_click(slint_testing.PointerEventButton.Right)

    def dclick(self):
        self._element.double_click(slint_testing.PointerEventButton.Left)

    def set_value(self, value):
        self._element.accessible_value = value

    def set_checked(self, checked):
        if self._element.accessible_checked != checked:
            self._element.invoke_accessible_default_action()


class ElementQuery:
    """
    Helper to query and validate UI elements

    The `get()` method allows to pass a query string in this form:

        LibrariesPanel::local-libs #LibraryListViewItem *

    Where:

    * Each nesting level is separated by a space. Queries are executed
      recursively, so not every level needs to be supplied.
    * Each string segment matches Slint elements by their ID.
    * Segments starting with "#" match Slint elements by type name rather than
      by ID.
    * String segments to match the ID may contain placeholder like `foo-{a,b}`
      to match *any* of those substrings (i.e. `foo-a` or `foo-b`).
    * Optionally, a last segment can be supplied to specify the expected number
      of Slint elements matching the query. A star "*" means any number of
      result is allowed (0..n). A question mark "?" means any number of result
      is allowed (0..n), and the query shall not be executed yet (must be done
      by calling `wait()` manually). Omitting the suffix means exactly one
      result (==1) is expected. The method raises an exception if there
      are != 1 elements matching the query.

    The suffix also impacts the API of this class. All functions returning
    a value will return a single value if no suffix is provided. If "*" or "?"
    was provided, all methods return a list of values, according to the
    number of elements matching the query.
    """

    def __init__(self, app, window, query=None):
        self._app = app
        self._window = window
        self._query = query or []
        self._results = None
        self._multi_result = False
        suffix = self._query[-1] if len(self._query) else ""
        if suffix == "?":
            self._query = self._query[:-1]
        elif suffix == "*":
            self._query = self._query[:-1]
            self._multi_result = True
            self.refresh()
        else:
            self.wait(1)

    def __len__(self):
        """
        Get the number of results
        """
        return len(self._results)

    def __getitem__(self, index):
        """
        Get a particular result by index (an `Element` object)
        """
        return self._results[index]

    @property
    def window(self):
        return self._app.windows[self._window]

    def get(self, path):
        """
        Query children of this query's results

        See class documentation for details.
        """
        return ElementQuery(self._app, self._window, self._query + path.split(" "))

    def refresh(self, timeout=10.0):
        """
        Re-execute the query (e.g. after the UI has changed)
        """
        start = time.time()
        while True:
            try:
                root = self.window.root_element
                if not self._query:
                    self._results = [root]
                else:
                    self._results = list(_flatten(_query_children(root, self._query)))
                self._results = [Element(x) for x in self._results]
                return
            except slint_testing.RequestError:
                # Element got invalidated during this call -> just try again
                # until reaching the timeout.
                if time.time() > (start + timeout):
                    raise

    def wait(self, min=1, max=-1, timeout=10.0):
        """
        Re-execute the query in a loop until a specific number of results are
        matching the query

        The arguments `min` and `max` are used to specify the number of
        results to wait for. A `max` value of `-1` means `max==min`, i.e.
        a specific count is expected rather than a range. If `max` is `None`,
        any number of results `>=min` are considered as valid.

        The function aborts after the provided timeout in seconds.
        """
        if max == -1:
            max = min
        start = time.time()
        while True:
            self.refresh()
            count = len(self._results)
            if (count >= min) and ((max is None) or (count <= max)):
                return
            if time.time() - start > timeout:
                self.save_screenshot()
                raise TimeoutError(
                    f"Expecting {min}..{max} results, got {count}: {self._query} "
                    + "-- Screenshot saved."
                )
            time.sleep(0.01)

    def wait_for_item(self, test, timeout=10.0):
        start = time.time()
        while True:
            self.refresh()
            for result in self._results:
                if test(result):
                    return result
            if time.time() - start > timeout:
                self.save_screenshot()
                raise TimeoutError(
                    f"Waiting for item timed out: {self._query} "
                    + "-- Screenshot saved."
                )
            time.sleep(0.01)

    def wait_for_no_item(self, test, timeout=10.0):
        """
        Wait until no result of the query matches the given test
        """
        start = time.time()
        while True:
            self.refresh()
            if not any(test(result) for result in self._results):
                return
            if time.time() - start > timeout:
                self.save_screenshot()
                raise TimeoutError(
                    f"Waiting for no item timed out: {self._query} "
                    + "-- Screenshot saved."
                )
            time.sleep(0.01)

    def read(self, keys, indices=None):
        """
        Read several element properties
        """
        if indices is None:
            filtered_results = self._results
        else:
            filtered_results = [self._results[i] for i in indices]
        props = {}
        for key in keys:
            match key:
                case "valid":
                    props[key] = [r.valid for r in filtered_results]
                case "label":
                    props[key] = [r.label for r in filtered_results]
                case "placeholder":
                    props[key] = [r.placeholder for r in filtered_results]
                case "value":
                    props[key] = [r.value for r in filtered_results]
                case "checked":
                    props[key] = [r.checked for r in filtered_results]
                case "enabled":
                    props[key] = [r.enabled for r in filtered_results]
                case "readonly":
                    props[key] = [r.readonly for r in filtered_results]
                case "item_index":
                    props[key] = [r.item_index for r in filtered_results]
                case _:
                    raise ValueError(f"Unknown property: '{key}'")
        return props

    def wait_for(self, timeout=10.0, indices=None, **properties):
        """
        Wait for all query's results to have specific properties set
        """

        def _compare(actual, expected):
            if isinstance(expected, list):
                return actual == expected
            else:
                return all(a == expected for a in actual)

        if ("valid" in properties) and (len(properties) > 1):
            raise ValueError(
                f"Cannot check for other properties in addition to 'valid': {properties}"
            )

        start = time.time()
        while True:
            # In some cases, UI elements temporarily disappear (for example
            # due to model resets). This would invalidate element handles,
            # so we regularly have to re-evaluate the query.
            self.refresh()
            error = None
            try:
                actual_props = self.read(properties.keys(), indices)
                if all(_compare(v, properties[k]) for k, v in actual_props.items()):
                    return self  # Allow method chaining
            except slint_testing.RequestError as e:
                # Element got invalidated between refresh() and reading the
                # properties -> just try again, but memorize the exception.
                error = e
            if time.time() > (start + timeout):
                if error is not None:
                    raise error
                self.save_screenshot()
                raise TimeoutError(
                    f"Timeout while waiting for {properties}, actual {actual_props}: "
                    + f"{self._query} -- Screenshot saved."
                )
            time.sleep(0.01)

    @property
    def valid(self):
        return self._flatten([x.valid for x in self._results])

    @property
    def rect(self):
        return self._flatten([x.rect for x in self._results])

    @property
    def label(self):
        return self._flatten([x.label for x in self._results])

    @property
    def placeholder(self):
        return self._flatten([x.placeholder for x in self._results])

    @property
    def value(self):
        return self._flatten([x.value for x in self._results])

    @property
    def checked(self):
        return self._flatten([x.checked for x in self._results])

    @property
    def enabled(self):
        return self._flatten([x.enabled for x in self._results])

    @property
    def readonly(self):
        return self._flatten([x.readonly for x in self._results])

    @property
    def item_index(self):
        return self._flatten([x.item_index for x in self._results])

    def trigger(self):
        self._call_on_elements(Element.trigger)

    def expand(self):
        self._call_on_elements(Element.expand)

    def increment(self):
        self._call_on_elements(Element.increment)

    def decrement(self):
        self._call_on_elements(Element.decrement)

    def click(self):
        self._call_on_elements(Element.click)

    def mclick(self):
        self._call_on_elements(Element.mclick)

    def rclick(self):
        self._call_on_elements(Element.rclick)

    def dclick(self):
        self._call_on_elements(Element.dclick)

    def set_value(self, value):
        self._call_on_elements(Element.set_value, value)

    def set_checked(self, checked):
        self._call_on_elements(Element.set_checked, checked)

    def save_screenshot(self, fname="screenshot.png"):
        path = os.path.join(ROOT_DIR, fname)
        with open(path, "wb") as f:
            f.write(self.window.grab_window_as_png())

    def _flatten(self, result):
        if self._multi_result or len(result) != 1:
            return result
        else:
            return result[0]

    def _call_on_elements(self, func, *args):
        count = len(self._results)
        for i in range(count):
            func(self._results[i], *args)
            # If there are multiple elements matching the query, an action on
            # one of them can/will invalidate the handles to the other elements.
            # Therefore we have to refresh the results. But if only one element
            # was queried, we cannot do that, since an action may intentionally
            # delete that element.
            if count > 1:
                self.wait(count)


class Application(slint_testing.Application):
    def root(self, window=0):
        return ElementQuery(self, window)

    def get(self, path, window=0):
        return self.root(window=window).get(path)

    def trigger_shortcut(self, keys, window=0):
        win = self.windows[window]
        for key in keys:
            win.dispatch_event(slint_testing.KeyPressedEvent(key))
        for key in keys:
            win.dispatch_event(slint_testing.KeyReleasedEvent(key))

    def hover(self, pos, window=0):
        """
        Move the pointer to the given absolute position (in logical window
        coordinates), e.g. to trigger hover effects
        """
        self.windows[window].dispatch_event(
            slint_testing.PointerMoveEvent(slint_testing.LogicalPosition(*pos))
        )

    def drag_and_drop(
        self,
        start,
        end,
        button=slint_testing.PointerEventButton.Left,
        steps=3,
        window=0,
    ):
        self.windows[window].drag_and_drop(
            slint_testing.LogicalPosition(*start),
            slint_testing.LogicalPosition(*end),
            button,
            steps,
        )


class LibrePcbFixture:
    def __init__(self, config, tmpdir):
        super().__init__()
        self.executable = os.path.abspath(config.getoption("--librepcb-executable"))
        if not os.path.exists(self.executable):
            raise Exception(
                f"Executable '{self.executable}' not found. Please pass it with "
                "'--librepcb-executable'."
            )
        self.tmpdir = tmpdir
        # Copy test data to temporary directory to avoid modifications in original data
        shutil.copytree(
            _long_path(os.path.join(DATA_DIR, "workspaces", "Empty Workspace")),
            _long_path(os.path.join(self.tmpdir, "Empty Workspace")),
        )
        # Init members to default values
        self.workspace_path = os.path.join(self.tmpdir, "Empty Workspace")
        self.project_path = None

        # Set environment variables
        self.env = deepcopy(os.environ)
        # Make GUI independent from the system's language
        self.env["LC_ALL"] = "C"
        self.env["LANGUAGE"] = ""  # Make sure only LC_ALL is used
        # Override configuration location to make tests independent of existing configs
        self.config_dir = os.path.join(self.tmpdir, "config")
        self.env["LIBREPCB_CONFIG_DIR"] = self.config_dir
        # Override cache location to make each test indepotent
        self.env["LIBREPCB_CACHE_DIR"] = os.path.join(self.tmpdir, "cache")
        # Isolate the instance files from other LibrePCB processes.
        self.instances_dir = os.path.join(self.tmpdir, "instances")
        self.env["LIBREPCB_INSTANCES_DIR"] = self.instances_dir
        # Use a neutral username
        self.env["USERNAME"] = "testuser"
        # Force window size for reproducible tests
        self.env["LIBREPCB_WINDOW_SIZE"] = "{}x{}".format(*WINDOW_SIZE)
        # Force LibrePCB to use Qt-style file dialogs because native dialogs don't work
        self.env["LIBREPCB_DISABLE_NATIVE_DIALOGS"] = "1"
        # Disable warning about unstable file format, since tests are run also
        # on the (unstable) master branch
        self.env["LIBREPCB_DISABLE_UNSTABLE_WARNING"] = "1"
        # Disable desktop integration by default, since the notification
        # disturbes some tests.
        self.env["LIBREPCB_ENABLE_DESKTOP_INTEGRATION"] = "0"

    def abspath(self, relpath):
        return os.path.join(self.tmpdir, relpath)

    def get_data_path(self, relpath):
        return os.path.join(DATA_DIR, relpath)

    def set_workspace(self, path):
        if not os.path.isabs(path):
            path = self.abspath(path)
        self.workspace_path = path

    def set_library_update_mode(self, mode):
        assert mode in ["disabled", "check", "notify", "install"]
        old_value = "(library_updates check)"
        fp = self.get_workspace_path("data/settings.lp")
        with open(fp, "r") as f:
            content = f.read()
        assert old_value in content
        content = content.replace(old_value, f"(library_updates {mode})")
        with open(fp, "w") as f:
            f.write(content)

    def set_keyboard_shortcut(self, id, shortcut):
        fp = self.get_workspace_path("data/settings.lp")
        with open(fp, "r") as f:
            lines = f.read().splitlines()
        lines.insert(1, f' (keyboard_shortcuts (shortcut {id} "{shortcut}"))')
        with open(fp, "w") as f:
            f.write("\n".join(lines))

    def add_rpc_client(self, pubkey, name, levels, on_demand):
        """
        Add an RPC client to the workspace settings, with the given permission
        levels per scope (e.g. {"project": "read"})
        """
        scopes = " ".join(f'(scope {k} (path "*" {v}))' for k, v in levels.items())
        on_demand = "true" if on_demand else "false"
        fp = self.get_workspace_path("data/settings.lp")
        with open(fp, "r") as f:
            content = f.read()
        old_value = " (rpc_clients\n"
        assert old_value in content
        content = content.replace(
            old_value,
            f' (rpc_clients\n  (client "{pubkey}" (name "{name}")'
            f" (permissions_on_demand {on_demand}) {scopes})\n",
        )
        with open(fp, "w") as f:
            f.write(content)

    def add_project(self, project, as_lppz=False):
        src = os.path.join(DATA_DIR, "projects", project)
        dst = os.path.join(self.tmpdir, project)
        if as_lppz:
            shutil.make_archive(dst, "zip", src)
            shutil.move(dst + ".zip", dst + ".lppz")
        else:
            shutil.copytree(_long_path(src), _long_path(dst))

    def set_project(self, path):
        if not os.path.isabs(path):
            path = self.abspath(path)
        self.project_path = path

    def get_workspace_path(self, relpath):
        return os.path.join(self.workspace_path, relpath)

    def get_workspace_libraries_path(self, subdir=""):
        return os.path.join(self.workspace_path, "data", "libraries", subdir)

    def add_local_library_to_workspace(self, path):
        if not os.path.isabs(path):
            path = os.path.join(DATA_DIR, path)
        dest = self.get_workspace_libraries_path("local")
        dest = os.path.join(dest, os.path.basename(path))
        shutil.copytree(_long_path(path), _long_path(dest))

    def add_remote_library_to_workspace(self, zip_path, mark_outdated=False):
        if not os.path.isabs(zip_path):
            zip_path = os.path.join(DATA_DIR, zip_path)
        outdir = self.get_workspace_libraries_path("remote")
        shutil.unpack_archive(_long_path(zip_path), _long_path(outdir))
        dest = os.path.join(outdir, os.path.basename(zip_path).replace("zip", "lplib"))
        with os.scandir(outdir) as it:
            for entry in it:
                if entry.is_dir() and not entry.name.endswith(".lplib"):
                    os.rename(entry.path, dest)
        if mark_outdated:
            lp_file = os.path.join(dest, "library.lp")
            with open(lp_file, "r") as f:
                content = f.read()
            content = re.sub(
                r" \(version \"(\d+\.?)+\"\)", ' (version "0.0.0.1")', content
            )
            with open(lp_file, "w") as f:
                f.write(content)

    def add_project_to_workspace(self, project):
        src = os.path.join(DATA_DIR, "projects", project)
        dst = os.path.join(self.workspace_path, "projects", project)
        shutil.copytree(_long_path(src), _long_path(dst))

    def open(self):
        self._create_application_config_file()
        return Application([self.executable] + self._args(), env=self.env)

    def _create_application_config_file(self):
        org_dir = "LibrePCB.org" if platform.system() == "Darwin" else "LibrePCB"
        config_dir = os.path.join(self.tmpdir, "config", org_dir)
        config_ini = os.path.join(config_dir, "LibrePCB.ini")
        if not os.path.exists(config_dir):
            os.makedirs(config_dir)
        # Only create config file once per test, so tests can check if settings
        # are stored permanently.
        if not os.path.exists(config_ini):
            with open(config_ini, "w") as f:
                if self.workspace_path:
                    f.write("[workspaces]\n")
                    f.write(
                        'most_recently_used="{}"\n'.format(
                            self.workspace_path.replace("\\", "/")
                        )
                    )

    def _args(self):
        args = []
        if self.project_path:
            args.append(self.project_path)
        return args


class InstanceFile:
    """
    The instance file of a running application (see the documentation in
    dev/doxygen/pages/instance_file.md)
    """

    def __init__(self, path):
        self.path = path
        self.lock_path = path + ".lock"
        with open(path) as f:
            self.data = json.load(f)

    def is_locked(self):
        """
        Whether the lock file is locked, i.e. the application is alive
        """
        fd = os.open(self.lock_path, os.O_RDWR)
        try:
            if sys.platform == "win32":
                import msvcrt

                try:
                    msvcrt.locking(fd, msvcrt.LK_NBLCK, 1)
                except OSError:
                    return True
                msvcrt.locking(fd, msvcrt.LK_UNLCK, 1)
            else:
                import fcntl

                try:
                    fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                except BlockingIOError:
                    return True
            return False
        finally:
            os.close(fd)


class Helpers:
    @staticmethod
    def wait_for_file_exists(path, timeout=10.0):
        start = time.time()
        while True:
            if os.path.exists(path):
                return
            if time.time() > (start + timeout):
                raise TimeoutError(f"File does not exist: {path}")
            time.sleep(0.02)

    @staticmethod
    def wait_for_directories(parent, directories, timeout=10.0):
        start = time.time()
        directories = set(directories)
        dirs = None
        while True:
            if os.path.exists(parent):
                dirs = set(os.listdir(parent))
                if dirs == directories:
                    return
            if time.time() > (start + timeout):
                raise TimeoutError(
                    f"Expected directories {directories}, but found {dirs}."
                )
            time.sleep(0.02)

    @staticmethod
    def wait_for_instance_file(librepcb, timeout=10.0):
        """
        Wait until the running application has written its instance file
        """
        start = time.time()
        while True:
            for path in glob.glob(os.path.join(librepcb.instances_dir, "*.json")):
                try:
                    instance_file = InstanceFile(path)
                    if instance_file.is_locked():
                        return instance_file
                except (OSError, ValueError):
                    pass  # Not written yet, or just removed.
            if time.time() > (start + timeout):
                raise TimeoutError(f"No instance file in {librepcb.instances_dir}.")
            time.sleep(0.02)

    @staticmethod
    def wait_for_notification(app, title, visible=True, timeout=10.0):
        start = time.time()
        while True:
            items = app.get("#NotificationsPopup #NotificationItem *")
            for item in items:
                if visible and (item.label == title):
                    return item
            if not visible:
                return None
            if time.time() > (start + timeout):
                raise TimeoutError(f"Notification not emitted: {title}")
            time.sleep(0.02)

    @staticmethod
    def accept_rpc_request(app, name, timeout=10.0):
        """
        Wait until the RPC clients popup shows a connection or permission
        request of the given client and accept the request.
        """
        start = time.time()
        while True:
            items = app.get("#RpcClientsPopup #RpcClientItem *")
            panels = app.get("#RpcClientsPopup #RequestPanel *")
            if any(item.label == name for item in items) and len(panels):
                button = app.get("#RpcClientsPopup #RequestPanel #Button *")
                button.wait_for_item(lambda b: b.label == "Accept" and b.enabled)
                next(b for b in button if b.label == "Accept").trigger()
                return
            if time.time() > (start + timeout):
                raise TimeoutError(f"RPC request not shown: {name}")
            time.sleep(0.02)


class ApiServerMock:
    """
    Controller for the test API server, allowing tests to customize the
    response of any endpoint (see the `api_server` fixture below)
    """

    def __init__(self):
        self._responses = {}  # path -> (status, headers, body)

    def set_response(self, path, status=200, headers=None, body=b""):
        """
        Make the endpoint with the given path respond with the given HTTP
        status code, response headers and response body
        """
        self._responses[path] = (status, headers or {}, body)

    def get_response(self, path):
        """Get the custom response for the given path, or None"""
        return self._responses.get(path)


class ApiServerHandler(http.server.SimpleHTTPRequestHandler):
    """
    HTTP request handler for the test server, serving the static files from
    "tests/data/server", optionally customized by an `ApiServerMock`
    """

    # Never modified, only exchanged as a whole (see `api_server` fixture)
    api_mock = ApiServerMock()

    def translate_path(self, path):
        path = super().translate_path(path)
        relpath = os.path.relpath(path, os.curdir)
        return os.path.join(DATA_DIR, "server", relpath)

    def do_GET(self):
        if self._respond_from_mock():
            return
        elif self.path == "/api/v1/parts":
            # Default: The parts information API is available
            self._send_json(
                {
                    "provider_name": "Test Provider",
                    "query_url": "http://localhost:50080/api/v1/parts/query",
                    "max_parts": 10,
                }
            )
        else:
            super().do_GET()

    def do_POST(self):
        content_length = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(content_length)
        if self._respond_from_mock():
            return
        elif self.path == "/api/v1/order/upload":
            # Default: Let uploads succeed, redirecting to this URL
            self._send_json({"redirect_url": "https://example.com/order/123"})
        elif self.path == "/api/v1/parts/query":
            # Default: The same information for any requested part
            parts = json.loads(body)["parts"]
            info = {
                "results": 1,
                "status": "Active",
                "availability": 10,
                "prices": [{"quantity": 1, "price": 0.5}],
                "resources": [
                    {"name": "Datasheet", "url": "https://example.com/ds.pdf"}
                ],
            }
            self._send_json({"parts": [dict(part, **info) for part in parts]})
        else:
            super().do_POST()

    def _send_json(self, data):
        """Respond with the given data as JSON"""
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(json.dumps(data).encode())

    def _respond_from_mock(self):
        """Respond with the custom response for this path, if one is set"""
        response = self.api_mock.get_response(self.path)
        if response is None:
            return False
        status, headers, body = response
        if status >= 400:
            self.send_error(status)
        else:
            self.send_response(status)
            for key, value in headers.items():
                self.send_header(key, value)
            self.end_headers()
            self.wfile.write(body)
        return True


@pytest.fixture(scope="session")
def librepcb_server():
    """
    Fixture which provides a HTTP server at localhost:50080

    All tests should use this server instead of the official LibrePCB API server
    or GitHub for downloading libraries.
    """
    # Set SO_REUSEADDR option to avoid "port already in use" errors
    httpd = socketserver.TCPServer(
        ("", 50080), ApiServerHandler, bind_and_activate=False
    )
    httpd.socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    httpd.server_bind()
    httpd.server_activate()
    thread = threading.Thread(target=httpd.serve_forever)
    thread.daemon = True
    thread.start()
    time.sleep(0.2)  # wait a bit to make sure the server is ready


@pytest.fixture
def api_server(librepcb_server):
    """
    Fixture providing an `ApiServerMock` to control the endpoints of the
    test server (gets reset to the default behavior after the test)
    """
    ApiServerHandler.api_mock = ApiServerMock()
    yield ApiServerHandler.api_mock
    ApiServerHandler.api_mock = ApiServerMock()


@pytest.fixture(scope="session")
def check_resolution(request, tmp_path_factory):
    """
    Fixture which just fails the complete session if the screen resolution is
    not sufficient (some tests require a large enough screen)
    """
    path = tmp_path_factory.mktemp("check_resolution")
    with LibrePcbFixture(request.config, path).open() as app:
        win_size = app.first_window.size
        if (win_size.width < WINDOW_SIZE[0]) or (win_size.height < WINDOW_SIZE[1]):
            pytest.exit(
                f"Screen resolution is {win_size}, requires minimum {WINDOW_SIZE}.",
                returncode=1,
            )


@pytest.fixture
def create_librepcb(request, tmpdir, librepcb_server, check_resolution):
    """
    Fixture allowing to create multiple application instances
    """

    def _create():
        return LibrePcbFixture(request.config, str(tmpdir))

    return _create


@pytest.fixture
def librepcb(create_librepcb):
    """
    Fixture allowing to create one application instance
    """
    yield create_librepcb()


@pytest.fixture(scope="session")
def helpers():
    """
    Fixture providing some helper functions
    """
    return Helpers()
