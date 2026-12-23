#!/usr/bin/env python3
"""Runs only the unit tests of one feature and is red when the filter matches no test case (#895).

doctest itself ends green with "test cases: 0", so a typo in the filter would look like a passed run.

Usage: TEST_FILTER="*[EventServer]*" python truely/ci_feature_tests.py <godot binary> [--allow-none]
  TEST_FILTER   filter of `--test-case`, several separated by commas; each one must match (environment
                variable, so that a text from outside never becomes shell code)
  --allow-none  no match is only a warning (templates build without the editor and without optional modules)
"""

import os
import re
import subprocess
import sys

ANSI = re.compile(r"\x1b\[[0-9;]*m")
SUMMARY = re.compile(r"test cases:\s*(\d+)")


def run(binary: str, test_filter: str) -> "tuple[int, int]":
    """Returns the exit code and the number of test cases that ran."""
    command = [os.path.abspath(binary), "--headless", "--test", "--force-colors", f"--test-case={test_filter}"]
    process = subprocess.Popen(
        command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace"
    )
    count = 0
    assert process.stdout is not None
    for line in process.stdout:
        print(line, end="", flush=True)
        match = SUMMARY.search(ANSI.sub("", line))
        if match:
            count = int(match.group(1))
    return process.wait(), count


def main() -> int:
    arguments = [a for a in sys.argv[1:] if a != "--allow-none"]
    filters = [part.strip() for part in os.environ.get("TEST_FILTER", "").split(",") if part.strip()]
    if len(arguments) != 1 or not filters:
        print(__doc__, file=sys.stderr)
        return 2
    red = False
    for test_filter in filters:
        code, count = run(arguments[0], test_filter)
        if code != 0:
            print(f"::error::Unit tests {test_filter}: exit code {code}.")
            red = True
        elif count == 0:
            allowed = "--allow-none" in sys.argv
            print(f"::{'warning' if allowed else 'error'}::The filter {test_filter} matches no test case.")
            red = red or not allowed
    return 1 if red else 0


if __name__ == "__main__":
    sys.exit(main())
