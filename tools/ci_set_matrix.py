#! /usr/bin/env python3

# SPDX-FileCopyrightText: 2021 Scott Shawcroft
# SPDX-FileCopyrightText: 2021 microDev
#
# SPDX-License-Identifier: MIT

"""
This script is used in GitHub Actions to determine what docs/boards are
built based on what files were changed. The base commit varies depending
on the event that triggered run. Pull request runs will compare to the
base branch while pushes will compare to the current ref. We override this
for the adafruit/circuitpython repo so we build all docs/boards for pushes.

When making changes to the script it is useful to manually test it.
You can for instance run
```shell
tools/ci_set_matrix ports/raspberrypi/common-hal/socket/SSLSocket.c
```
and (at the time this comment was written) get a series of messages indicating
that only the single board raspberry_pi_pico_w would be built.
"""

import re
import os
import math
import sys
import json
import pathlib
import subprocess
import tomllib
from concurrent.futures import ThreadPoolExecutor

tools_dir = pathlib.Path(__file__).resolve().parent
top_dir = tools_dir.parent

sys.path.insert(0, str(tools_dir / "adabot"))

# Files that never influence board builds
IGNORE_BOARD = {
    ".devcontainer",
    "conf.py",
    "docs",
    "tests",
    "tools/board_stubs/",
    "tools/ci_changes_per_commit.py",
    "tools/ci_check_duplicate_usb_vid_pid.py",
    "tools/ci_set_matrix.py",
    "tools/shared_bindings_matrix.py",
    ".github/workflows/run-tests.yml",
    ".github/workflows/run-zephyr-tests.yml",
    ".github/workflows/build-board-custom.yml",
    ".github/workflows/zephyr-autogen-pr.yml",
    ".github/workflows/bundle_cron.yml",
    ".github/workflows/create-website-pr.yml",
    ".github/workflows/learn_cron.yml",
    ".github/workflows/notify-on-issue-label.yml",
    ".github/workflows/pre-commit.yml",
    ".github/workflows/reports_cron.yml",
    "ports/zephyr-cp/tests/",
}

PATTERN_DOCS = (
    r"^(?:\.github|docs|extmod\/ulab|tools\/board_stubs\/)|"
    r"^(?:(?:ports\/\w+\/bindings|shared-bindings)\S+\.c|tools\/extract_pyi\.py|tools\/shared_bindings_matrix\.py|\.readthedocs\.yml|conf\.py|requirements-doc\.txt)$|"
    r"(?:-stubs|\.(?:md|MD|mk|rst|RST)|/Makefile)$"
)

GITHUB_MATRIX_LIMIT = 256

# The Zephyr tests build native_sim and the two bsim boards out of the shared sources, so a
# change confined to these cannot reach them: another port, a translation, a frozen library
# (this port has none), documentation, the board stub tools, the unix test suite or the
# autogen PR workflow.
PATTERN_ZEPHYR_TESTS_IGNORE = re.compile(
    r"^(?:docs|frozen|locale|tests|tools/board_stubs)/|^ports/(?!zephyr-cp/)"
    r"|^\.github/workflows/zephyr-autogen-pr\.yml$|^tools/shared_bindings_matrix\.py$"
)

# Files that can't affect the unix coverage tests: other ports and the documentation,
# including the docs' support matrix code and the board stub tools. The tests build nothing
# from ports/ except ports/unix. frozen/ is not on this list, because run-tests.py puts the
# frozen asyncio and Ticks libraries on the module search path.
PATTERN_TESTS_IGNORE = re.compile(
    r"^(?:docs|tools/board_stubs)/|^ports/(?!unix/)|^tools/shared_bindings_matrix\.py$"
)

# Files that can't affect mpy-cross: ports, frozen libraries, the documentation (including
# the support matrix code and the board stub tools) and the tests. The board builds don't
# need the mpy-cross and mpy-cross-mac jobs. They use the mpy-cross that the scheduler job
# builds.
PATTERN_MPY_CROSS_IGNORE = re.compile(
    r"^(?:docs|frozen|ports|tests|tools/board_stubs)/|^tools/shared_bindings_matrix\.py$"
)

# Zephyr boards don't use make, so their module tables can't be computed here. Each
# board's build writes autogen_board_info.toml next to its circuitpython.toml and that
# file is committed; a board whose table is missing, unreadable or doesn't name a
# module is built.
ZEPHYR_BOARDS = tools_dir.parent / "ports" / "zephyr-cp" / "boards"
zephyr_modules = None


def load_zephyr_modules():
    modules = {}
    for board_info in ZEPHYR_BOARDS.glob("*/*/autogen_board_info.toml"):
        board = f"{board_info.parent.parent.name}_{board_info.parent.name}"
        try:
            with board_info.open("rb") as f:
                modules[board] = tomllib.load(f)["modules"]
        except Exception as e:  # noqa: BLE001 -- whatever went wrong, the board gets built
            print(f"  {board}: unusable module table ({e})")
    return modules


def zephyr_board_has_module(board, module):
    """What the board's committed module table says. An unknown board or module counts
    as yes, so the board gets built."""
    global zephyr_modules
    if zephyr_modules is None:
        zephyr_modules = load_zephyr_modules()
    return board not in zephyr_modules or zephyr_modules[board].get(module, True)


def git_diff(pattern: str):
    return set(
        subprocess.run(
            f"git diff {pattern} --name-only",
            capture_output=True,
            shell=True,
        )
        .stdout.decode("utf-8")
        .split("\n")[:-1]
    )


def is_first_parent_ancestor(ancestor: str, descendant: str) -> bool:
    """Return True if ancestor is on descendant's first-parent history."""
    result = subprocess.run(
        ["git", "rev-list", "--first-parent", descendant],
        capture_output=True,
    )
    return result.returncode == 0 and ancestor in result.stdout.decode("utf-8").splitlines()


diff_pattern = "$BASE_SHA...$HEAD_SHA"


def get_changed_files(args):
    global diff_pattern
    if args:
        print("Using files list on commandline")
        return set(args)
    if os.environ.get("BASE_SHA") and os.environ.get("HEAD_SHA"):
        print("Using files list by computing diff")
        changed_files = git_diff("$BASE_SHA...$HEAD_SHA")
        if os.environ.get("GITHUB_EVENT_NAME") == "pull_request":
            pr_diff_pattern = "$GITHUB_SHA~...$GITHUB_SHA"
            # BASE_SHA is the last commit in the PR with a CI run. If it is not on
            # HEAD_SHA's first-parent history, it came from a branch merged into the
            # PR (as in "Merge 9.1.x to main" PRs), so diffing against it does not
            # describe the changes introduced by the PR. Use the full PR diff.
            if is_first_parent_ancestor(os.environ["BASE_SHA"], os.environ["HEAD_SHA"]):
                changed_files.intersection_update(git_diff(pr_diff_pattern))
            else:
                diff_pattern = pr_diff_pattern
                changed_files = git_diff(pr_diff_pattern)
        return changed_files
    print("Using files list in CHANGED_FILES")
    return set(json.loads(os.environ.get("CHANGED_FILES") or "[]"))


def print_enclosed(title, content):
    print("::group::" + title)
    print(content)
    print("::endgroup::")


def set_output(name: str, value):
    if "GITHUB_OUTPUT" in os.environ:
        with open(os.environ["GITHUB_OUTPUT"], "at") as f:
            print(f"{name}={value}", file=f)
    else:
        print(f"Would set GitHub actions output {name} to '{value}'")


def set_boards(build_all: bool):
    import build_board_info
    from shared_bindings_matrix import get_settings_from_makefile

    all_board_ids = set()
    boards_to_build = all_board_ids if build_all else set()

    board_to_port = {}
    port_to_board = {}
    board_setting = {}

    for id, info in build_board_info.get_board_mapping().items():
        if info.get("alias"):
            continue
        port = info["port"]
        all_board_ids.add(id)
        board_to_port[id] = port
        port_to_board.setdefault(port, set()).add(id)

    def compute_board_settings(boards):
        need = set(boards) - set(board_setting.keys())
        if not need:
            return

        def get_settings(board):
            return (
                board,
                get_settings_from_makefile(str(top_dir / "ports" / board_to_port[board]), board),
            )

        with ThreadPoolExecutor(max_workers=os.cpu_count()) as ex:
            board_setting.update(ex.map(get_settings, need))

    if not build_all:
        pattern_port = re.compile(r"^ports/([^/]+)/")
        pattern_board = re.compile(r"^ports/([^/]+)/boards/([^/]+)/")
        pattern_module = re.compile(
            r"^(ports/[^/]+/(?:common-hal|bindings)|shared-bindings|shared-module)/([^/]+)/"
        )

        for file in changed_files:
            if len(all_board_ids) == len(boards_to_build):
                break

            if any([file.startswith(path) for path in IGNORE_BOARD]):
                continue

            # See if it is board specific
            board_matches = pattern_board.search(file)
            if board_matches:
                port = board_matches.group(1)
                board = board_matches.group(2)
                if port == "zephyr-cp":
                    p = pathlib.Path(file)
                    board_id = p.parent.name
                    vendor_id = p.parent.parent.name
                    board = f"{vendor_id}_{board_id}"
                boards_to_build.add(board)
                continue

            # See if it is port specific
            port_matches = pattern_port.search(file)
            module_matches = pattern_module.search(file)
            port = port_matches.group(1) if port_matches else None
            if port and not module_matches:
                # The port may have been removed entirely. In that case, its
                # boards are gone too, so there is nothing to build for it.
                if port != "unix" and port in port_to_board:
                    boards_to_build.update(port_to_board[port])
                continue

            # As a (nearly) last resort, for some certain files, we compute the settings from the
            # makefile for each board and determine whether to build them that way
            if file.startswith("frozen") or file.startswith("supervisor") or module_matches:
                # Take a copy, because we remove items from it below. For
                # instance, if we remove items from, say, all_board_ids, then
                # the logic to build all boards breaks.
                boards = set(port_to_board.get(port, ()) if port else all_board_ids)

                # Zephyr boards don't use make, so decide them here from their committed
                # module table and leave them out of the settings computation below.
                module = module_matches.group(2) if module_matches else None
                for board in list(boards):  # a copy, boards shrinks below
                    if board_to_port[board] != "zephyr-cp":
                        continue
                    boards.remove(board)
                    if file.startswith("frozen"):
                        continue  # the port has no frozen modules
                    if module is None or zephyr_board_has_module(board, module):
                        boards_to_build.add(board)

                for board in boards_to_build:
                    if board in boards:
                        boards.remove(board)
                compute_board_settings(boards)

                for board in boards:
                    settings = board_setting[board]

                    # Check frozen files to see if they are in each board
                    if file.startswith("frozen"):
                        if file in settings["FROZEN_MPY_DIRS"]:
                            boards_to_build.add(board)
                            continue

                    # Check supervisor files
                    # This is useful for limiting workflow changes to the relevant boards
                    if file.startswith("supervisor"):
                        if file in settings["SRC_SUPERVISOR"]:
                            boards_to_build.add(board)
                            continue

                        if file.startswith("supervisor/shared/web_workflow/static/"):
                            web_workflow = settings["CIRCUITPY_WEB_WORKFLOW"]

                            if web_workflow != "0":
                                boards_to_build.add(board)
                                continue

                    # Check module matches
                    if module_matches:
                        module = module_matches.group(2) + "/"
                        if module in settings["SRC_PATTERNS"]:
                            boards_to_build.add(board)
                            continue

                continue

            # Otherwise build it all
            boards_to_build = all_board_ids
            break

    # Append previously failed boards
    boards_to_build.update(last_failed_jobs.get("ports", []))

    print("Building boards:", bool(boards_to_build))

    # Split boards by port
    port_to_boards_to_build = {}

    # Append boards according to job
    for board in sorted(boards_to_build):
        port = board_to_port.get(board)
        # A board can appear due to its _deletion_ (rare)
        # if this happens it's not in `board_to_port`.
        if not port:
            print("skip", board)
            continue
        port_to_boards_to_build.setdefault(port, []).append(board)
        print(" ", board)

    # build-boards.yml runs one matrix per port and GitHub allows 256 jobs per matrix.
    # Split a bigger port into alphabetical runs of equal size, listed like ports;
    # "split_ports" maps a part back to the real port name, which build.yml passes on, so
    # the toolchain setup in build-boards.yml stays unchanged.
    split_ports = {}
    for port, boards in list(port_to_boards_to_build.items()):
        parts = math.ceil(len(boards) / GITHUB_MATRIX_LIMIT)
        if parts > 1:
            del port_to_boards_to_build[port]
            size = math.ceil(len(boards) / parts)
            for index, start in enumerate(range(0, len(boards), size), start=1):
                name = f"{port}-{index}"
                port_to_boards_to_build[name] = boards[start : start + size]
                split_ports[name] = port

    if port_to_boards_to_build:
        port_to_boards_to_build["ports"] = sorted(list(port_to_boards_to_build.keys()))
        port_to_boards_to_build["split_ports"] = split_ports

    # Set the step outputs
    set_output("ports", json.dumps(port_to_boards_to_build))


def set_docs(run: bool):
    if not run:
        if last_failed_jobs.get("docs"):
            run = True
        else:
            pattern_doc = re.compile(PATTERN_DOCS)
            github_workspace = os.environ.get("GITHUB_WORKSPACE") or ""
            github_workspace = github_workspace and github_workspace + "/"
            for file in changed_files:
                if pattern_doc.search(file) and (
                    (
                        subprocess.run(
                            rf"git diff -U0 {diff_pattern} {github_workspace + file} | grep -o -m 1 '^[+-]\/\/|'",
                            capture_output=True,
                            shell=True,
                        ).stdout
                    )
                    if file.endswith(".c")
                    else True
                ):
                    run = True
                    break

    # Set the step outputs
    print("Building docs:", run)
    set_output("docs", run)


def set_zephyr_tests(run: bool):
    if not run:
        if any(job.startswith("zephyr-tests") for job in last_failed_jobs):
            run = True
        else:
            for file in changed_files:
                if not PATTERN_ZEPHYR_TESTS_IGNORE.match(file):
                    run = True
                    break

    # Set the step outputs
    print("Running Zephyr tests:", run)
    set_output("zephyr-tests", run)


# These don't check last_failed_jobs. If a tests or mpy-cross job failed on the last checked
# commit, ci_changes_per_commit.py reports no commit, so all the pull request's changes are
# checked again.
def set_tests(run: bool):
    if not run:
        run = any(not PATTERN_TESTS_IGNORE.match(file) for file in changed_files)

    # Set the step outputs
    print("Running tests:", run)
    set_output("tests", run)


def set_mpy_cross(run: bool):
    if not run:
        run = any(not PATTERN_MPY_CROSS_IGNORE.match(file) for file in changed_files)

    # Set the step outputs
    print("Building mpy-cross:", run)
    set_output("mpy-cross", run)


def main():
    global compute_diff, changed_files, last_failed_jobs
    compute_diff = bool(os.environ.get("BASE_SHA") and os.environ.get("HEAD_SHA"))
    changed_files = get_changed_files(sys.argv[1:])
    print_enclosed("Log: changed_files", changed_files)
    print("Using jobs list in LAST_FAILED_JOBS")
    last_failed_jobs = json.loads(os.environ.get("LAST_FAILED_JOBS") or "{}")
    print_enclosed("Log: last_failed_jobs", last_failed_jobs)

    run_all = not changed_files and not compute_diff
    print("Running: " + ("all" if run_all else "conditionally"))
    # Set jobs
    set_docs(run_all)
    set_zephyr_tests(run_all)
    set_tests(run_all)
    # Pushes upload each version's mpy-cross binaries to S3, so build them every time.
    set_mpy_cross(run_all or os.environ.get("GITHUB_EVENT_NAME") == "push")
    set_boards(run_all)


if __name__ == "__main__":
    main()
