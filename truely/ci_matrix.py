#!/usr/bin/env python3
"""Prints a build matrix of .github/matrix/*.yml as the JSON that `fromJSON` reads (plan job of runner.yml, #805).

Usage: python truely/ci_matrix.py <matrix.yml> [--subset pre-release|development|feature]
  no subset             the full CI: every entry except those with `development: only`
  --subset pre-release  only the entries with `pre-release: true`
  --subset development  every entry except those with `development: false` (the development pipeline, #895)
  --subset feature      only the entries with `feature: true` (the small run of one feature, #895)
Exit code 1 when no entry is left.
"""

import argparse
import json
import sys

import yaml  # PyYAML, installed by the plan job.

SUBSETS = {
    "": lambda entry: entry.get("development") != "only",
    "pre-release": lambda entry: entry.get("pre-release") is True,
    "development": lambda entry: entry.get("development") is not False,
    "feature": lambda entry: entry.get("feature") is True,
}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("matrix")
    parser.add_argument("--subset", choices=list(SUBSETS), default="")
    args = parser.parse_args()
    with open(args.matrix, encoding="utf-8") as file:
        entries = [entry for entry in yaml.safe_load(file) if SUBSETS[args.subset](entry)]
    print(json.dumps({"include": entries}, separators=(",", ":")))
    return 0 if entries else 1


if __name__ == "__main__":
    sys.exit(main())
