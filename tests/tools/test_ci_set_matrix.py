#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: 2026 CircuitPython contributors
#
# SPDX-License-Identifier: MIT

# Unit tests for tools/ci_set_matrix.py. Run with
# `python3 tests/tools/test_ci_set_matrix.py`.

import os
import subprocess
import sys
import tempfile
import unittest

# Locate tools/ci_set_matrix.py relative to this file.
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import ci_set_matrix

GIT_ENV = {
    "GIT_AUTHOR_NAME": "Test",
    "GIT_AUTHOR_EMAIL": "test@example.com",
    "GIT_COMMITTER_NAME": "Test",
    "GIT_COMMITTER_EMAIL": "test@example.com",
}

CI_ENV_VARS = (
    "BASE_SHA",
    "HEAD_SHA",
    "GITHUB_SHA",
    "GITHUB_EVENT_NAME",
    "CHANGED_FILES",
)


class TestGetChangedFiles(unittest.TestCase):
    def setUp(self):
        self.tmpdir = tempfile.TemporaryDirectory()
        self.repo = self.tmpdir.name
        self.env = {**os.environ, **GIT_ENV}
        self.git("init", "-q")
        self.git("symbolic-ref", "HEAD", "refs/heads/main")
        self.saved_environ = {name: os.environ.get(name) for name in CI_ENV_VARS}
        for name in CI_ENV_VARS:
            os.environ.pop(name, None)
        ci_set_matrix.diff_pattern = "$BASE_SHA...$HEAD_SHA"
        self.old_cwd = os.getcwd()
        os.chdir(self.repo)
        self.commit("base.txt", "base\n", "initial commit")

    def tearDown(self):
        os.chdir(self.old_cwd)
        for name, value in self.saved_environ.items():
            if value is None:
                os.environ.pop(name, None)
            else:
                os.environ[name] = value
        self.tmpdir.cleanup()

    def git(self, *args):
        return subprocess.run(
            ["git", *args],
            cwd=self.repo,
            env=self.env,
            capture_output=True,
            check=True,
            text=True,
        ).stdout.strip()

    def commit(self, filename, content, message):
        with open(os.path.join(self.repo, filename), "w", encoding="utf-8") as f:
            f.write(content)
        self.git("add", filename)
        self.git("commit", "-q", "-m", message)
        return self.git("rev-parse", "HEAD")

    def set_ci_env(self, base_sha, head_sha, github_sha):
        os.environ["BASE_SHA"] = base_sha
        os.environ["HEAD_SHA"] = head_sha
        os.environ["GITHUB_SHA"] = github_sha
        os.environ["GITHUB_EVENT_NAME"] = "pull_request"

    def merge_branch_into_main(self, branch):
        self.git("checkout", "-q", "main")
        self.git("merge", "-q", "--no-ff", "--no-edit", branch)
        return self.git("rev-parse", "HEAD")

    def test_incremental_pull_request(self):
        # A normal PR with a previous commit that already had CI run.
        base = self.git("rev-parse", "HEAD")
        self.git("checkout", "-q", "-b", "pr")
        first = self.commit("a.txt", "a\n", "add a")
        second = self.commit("b.txt", "b\n", "add b")
        github_sha = self.merge_branch_into_main("pr")
        self.set_ci_env(first, second, github_sha)
        self.assertEqual(ci_set_matrix.get_changed_files([]), {"b.txt"})
        self.assertEqual(ci_set_matrix.diff_pattern, "$BASE_SHA...$HEAD_SHA")

        # The base commit is still used when there is no earlier PR commit.
        self.set_ci_env(base, second, github_sha)
        self.assertEqual(ci_set_matrix.get_changed_files([]), {"a.txt", "b.txt"})

    def test_reverted_change_is_excluded(self):
        # A file added in an earlier PR commit (the base) and removed later
        # is excluded by intersecting with the full PR diff.
        self.git("checkout", "-q", "-b", "pr")
        first = self.commit("a.txt", "a\n", "add a")
        self.git("rm", "-q", "a.txt")
        self.git("commit", "-q", "-m", "remove a")
        second = self.commit("b.txt", "b\n", "add b")
        github_sha = self.merge_branch_into_main("pr")
        self.set_ci_env(first, second, github_sha)
        self.assertEqual(ci_set_matrix.get_changed_files([]), {"b.txt"})

    def test_merge_branch_pull_request(self):
        # Simulate a "Merge 9.1.x to main" PR. The last commit with a CI
        # run is on the merged branch, not on HEAD_SHA's first-parent history.
        base = self.git("rev-parse", "HEAD")
        self.git("checkout", "-q", "-b", "9.1.x")
        branch_tip = self.commit("backport.txt", "backport\n", "backport fix")
        self.git("checkout", "-q", "main")
        self.commit("main_only.txt", "main\n", "main change")
        self.git("checkout", "-q", "-b", "merge-91x-main")
        self.git("merge", "-q", "--no-ff", "--no-edit", "9.1.x")
        head = self.git("rev-parse", "HEAD")
        github_sha = self.merge_branch_into_main("merge-91x-main")

        os.environ["BASE_SHA"] = branch_tip
        os.environ["HEAD_SHA"] = head
        os.environ["GITHUB_SHA"] = github_sha
        self.assertEqual(ci_set_matrix.git_diff("$BASE_SHA...$HEAD_SHA"), {"main_only.txt"})
        self.assertEqual(ci_set_matrix.git_diff("$GITHUB_SHA~...$GITHUB_SHA"), {"backport.txt"})

        self.set_ci_env(branch_tip, head, github_sha)
        self.assertEqual(ci_set_matrix.get_changed_files([]), {"backport.txt"})
        self.assertEqual(ci_set_matrix.diff_pattern, "$GITHUB_SHA~...$GITHUB_SHA")

    def test_command_line_and_changed_files_env(self):
        self.assertEqual(
            ci_set_matrix.get_changed_files(["one.txt", "two.txt"]), {"one.txt", "two.txt"}
        )

        os.environ["CHANGED_FILES"] = '["three.txt", "four.txt"]'
        self.assertEqual(ci_set_matrix.get_changed_files([]), {"three.txt", "four.txt"})


if __name__ == "__main__":
    unittest.main()
