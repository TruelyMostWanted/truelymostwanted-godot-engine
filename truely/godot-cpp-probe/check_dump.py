#!/usr/bin/env python3
"""Checks an API dump of this fork for extension authors who use an unmodified godot-cpp (#2639, #895).

The dump offers only builtin types that Godot has, no method uses another one, and nothing of Godot is lost.

Usage: check_dump.py <extension_api.json of this engine> <extension_api-4-8.json of godot-cpp>
"""

import json
import re
import sys
from typing import Any

PARTS = ("members", "constants", "operators", "methods", "constructors")


def member_key(member: dict[str, Any]) -> tuple[Any, Any]:
    return member.get("name", member.get("index")), member.get("right_type")


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    with open(sys.argv[1], encoding="utf-8") as file:
        ours = json.load(file)
    with open(sys.argv[2], encoding="utf-8") as file:
        godot = json.load(file)

    known = {c["name"] for c in godot["builtin_classes"]}
    types = next(e for e in ours["global_enums"] if e["name"] == "Variant.Type")["values"]
    last = next(v["value"] for v in types if v["name"] == "TYPE_PACKED_VECTOR4_ARRAY")
    # The builtin types of this fork: TYPE_TIME_SPAN -> "timespan": number.
    fork = {
        v["name"][5:].replace("_", "").lower(): v["value"]
        for v in types
        if v["value"] > last and v["name"] != "TYPE_MAX"
    }
    bad = [f"builtin class {c['name']}" for c in ours["builtin_classes"] if c["name"] not in known]
    for config in ours["builtin_class_sizes"]:
        bad += [f"size {s['name']}" for s in config["sizes"] if s["name"] not in known | {"Object", "Variant"}]

    def walk(value: Any, path: str) -> None:
        if isinstance(value, list):
            for item in value:
                walk(item, path)
        elif isinstance(value, dict):
            path += "/" + str(value.get("name", ""))
            for key, item in value.items():
                if isinstance(item, str) and (key == "type" or key.endswith("_type")):
                    for part in re.split("[:;]", item):
                        if part.lower() in fork or any(part.startswith(f"{n}/") for n in fork.values()):
                            bad.append(f"{path}: {item}")
                walk(item, path)

    walk(ours, "")

    classes = {c["name"]: c for c in ours["builtin_classes"]}
    for c in godot["builtin_classes"]:
        for section in PARTS:
            have = {member_key(m) for m in classes.get(c["name"], {}).get(section, [])}
            bad += [
                f"LOST {c['name']}.{section} {member_key(m)}" for m in c.get(section, []) if member_key(m) not in have
            ]
    classes = {c["name"]: c for c in ours["classes"]}
    for c in godot["classes"]:
        for section in ("methods", "signals", "properties"):
            have = {m["name"] for m in classes.get(c["name"], {}).get(section, [])}
            bad += [f"LOST {c['name']}.{section} {m['name']}" for m in c.get(section, []) if m["name"] not in have]
    if "timespan" not in fork:
        bad.append("LOST TYPE_TIME_SPAN")

    for line in bad[:30]:
        print(f"::error::API dump: {line}")
    print(f"{len(bad)} findings" if bad else f"OK, left out of the dump: {sorted(fork)}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
