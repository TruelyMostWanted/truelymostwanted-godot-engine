#!/usr/bin/env python3
"""Prints a build matrix of .github/matrix/*.yml as the JSON that `fromJSON` reads (plan job of runner.yml, #805).

Usage: python truely/ci_matrix.py <matrix.yml> [--pre-release]
  --pre-release  only the entries with `pre-release: true` (the jobs of the workflow_dispatch input `pre-release`)
Exit code 1 when no entry is left.
"""

import json
import sys

import yaml  # PyYAML, installed by the plan job.


def main() -> int:
    args = sys.argv[1:]
    pre_release = "--pre-release" in args
    paths = [a for a in args if not a.startswith("--")]
    if len(paths) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    with open(paths[0], encoding="utf-8") as file:
        entries = yaml.safe_load(file)
    if pre_release:
        entries = [e for e in entries if e.get("pre-release")]
    print(json.dumps({"include": entries}, separators=(",", ":")))
    return 0 if entries else 1


if __name__ == "__main__":
    sys.exit(main())
