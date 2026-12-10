#!/usr/bin/env python3
"""Runs actionlint with shellcheck, so the hook finds what the CI "Static checks" find (issue #805).

actionlint checks the `run:` scripts of a workflow with shellcheck, but only when it finds a shellcheck binary.
The pre-commit hook installs both (actionlint-py, shellcheck-py); this wrapper passes the binary explicitly and
fails when it is missing instead of silently skipping the script checks (SC2086, SC2166, SC2069 ...).

Usage: python truely/run_actionlint.py [workflow files...]   (no files: every workflow, the config is found by actionlint)
"""

from __future__ import annotations

import shutil
import subprocess
import sys


def main() -> int:
    actionlint, shellcheck = shutil.which("actionlint"), shutil.which("shellcheck")
    if not actionlint or not shellcheck:
        print(
            "run_actionlint: actionlint and shellcheck are required (pip install actionlint-py shellcheck-py); "
            f"found actionlint={actionlint}, shellcheck={shellcheck}",
            file=sys.stderr,
        )
        return 1
    return subprocess.run([actionlint, "-shellcheck", shellcheck, *sys.argv[1:]]).returncode


if __name__ == "__main__":
    sys.exit(main())
