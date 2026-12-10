#!/usr/bin/env python3
"""Syntax check of the changed C++ files with the CI flags (stage "Syntax check" of runner.yml, issue #805).

Generates the compile database of one configuration with `scons ... compiledb=yes compiledb_gen_only=yes`
(no compiling), then runs each changed `.cpp` (and each fork `.cpp` that directly includes a changed header)
with `-fsyntax-only` and the flags of the database, so `-Werror` of `dev_mode=yes` applies. No object files,
no link: 1-3 minutes instead of the 20-40 minutes of the full builds.

Configurations (the flags of linux_builds.yml):
  editor   target=editor dev_mode=yes (default modules, tests)
  minimal  target=template_release, "Minimal template": modules, 3D, advanced GUI and physics off, tests
Compilers: gcc (default of the platform) and clang (use_llvm=yes).

A file that is not in the database (editor code in the template configuration) is skipped. A file that needs a
generated header (`*.gen.h` that scons builds, not writes while it reads the build files) is reported as skipped,
not as failed: only the full builds can check it.

Usage: python truely/ci_syntax_check.py --config editor|minimal --compiler gcc|clang [--base <ref>] [files...]
  --base <ref>   check the files that differ from <ref> (default: HEAD~1)
  --db <file>    use an existing compile database instead of running scons (for tests)
Exit code 1 when a file does not compile.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shlex
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ci_local import HEADER_EXT, MINIMAL_FLAGS, SOURCE_EXT, git, norm, units_for  # noqa: E402

CI_FLAGS = ["dev_mode=yes", "module_text_server_fb_enabled=yes", "debug_symbols=no", "accesskit=no"]
CONFIGS = {
    "editor": ["target=editor"],
    "minimal": ["target=template_release", *MINIMAL_FLAGS],
}
# Compiler flags that only matter for the object file; -fsyntax-only writes none.
DROP_WITH_ARGUMENT = {"-o", "-MF", "-MT", "-MQ"}
DROP = {"-MD", "-MMD", "-MP", "-c"}
MISSING_GENERATED = re.compile(r"fatal error: [^\n]*\.gen\.h[^\n]*: No such file")
MAX_UNITS = 300


def changed_files(base: str) -> list[str]:
    out = git(Path.cwd(), "diff", "--name-only", "--diff-filter=d", base, "HEAD")
    return [
        norm(f) for f in out.splitlines() if f.endswith(SOURCE_EXT + HEADER_EXT) and not f.startswith("thirdparty/")
    ]


def compile_db(config: str, compiler: str) -> dict[str, dict[str, str]]:
    flags = ["platform=linuxbsd", *CI_FLAGS, *CONFIGS[config]]
    if compiler == "clang":
        flags.append("use_llvm=yes")
    command = ["scons", *flags, "compiledb=yes", "compiledb_gen_only=yes"]
    print(f"::group::scons {' '.join(flags)}", flush=True)
    result = subprocess.run(command, text=True)
    print("::endgroup::", flush=True)
    if result.returncode != 0 or not Path("compile_commands.json").is_file():
        sys.exit("ci_syntax_check: scons could not write the compile database")
    return load_db(Path("compile_commands.json"))


def load_db(path: Path) -> dict[str, dict[str, str]]:
    return {norm(e["file"]): e for e in json.loads(path.read_text(encoding="utf-8"))}


def syntax_command(entry: dict[str, str]) -> list[str]:
    words = shlex.split(entry["command"])
    out, skip_next = [], False
    for word in words:
        if skip_next:
            skip_next = False
        elif word in DROP_WITH_ARGUMENT:
            skip_next = True
        elif word not in DROP:
            out.append(word)
    return [*out, "-fsyntax-only"]


def check_unit(entry: dict[str, str]) -> tuple[str, str, str]:
    try:
        result = subprocess.run(
            syntax_command(entry), cwd=entry.get("directory") or ".", capture_output=True, text=True, errors="replace"
        )
    except OSError as error:
        return entry["file"], "FAIL", f"cannot start the compiler: {error}"
    text = (result.stdout + result.stderr).strip()
    if result.returncode == 0:
        return entry["file"], "ok", text
    if MISSING_GENERATED.search(text):
        return entry["file"], "skipped", text
    return entry["file"], "FAIL", text


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("files", nargs="*")
    parser.add_argument("--config", choices=list(CONFIGS), required=True)
    parser.add_argument("--compiler", choices=["gcc", "clang"], required=True)
    parser.add_argument("--base", default="HEAD~1")
    parser.add_argument("--db")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    a = parser.parse_args()

    files = [norm(f) for f in a.files] or changed_files(a.base)
    if not files:
        print("No C++ files changed, nothing to check.")
        return 0
    database = load_db(Path(a.db)) if a.db else compile_db(a.config, a.compiler)
    units = units_for(Path.cwd(), files, set(database))
    units = [u for u in units if u in database]
    if len(units) > MAX_UNITS:
        print(f"::warning::{len(units)} units changed, checking the first {MAX_UNITS}")
        units = units[:MAX_UNITS]
    absent = [f for f in files if f.endswith(SOURCE_EXT) and f not in database]
    if absent:
        print(f"Not part of this configuration ({a.config}): {', '.join(absent)}")
    print(f"Syntax check {a.config}/{a.compiler}: {len(units)} unit(s)", flush=True)

    failed = 0
    with ThreadPoolExecutor(max_workers=a.jobs) as pool:
        for name, state, text in pool.map(check_unit, [database[u] for u in units]):
            print(f"{state:8} {name}", flush=True)
            if state != "ok" and text:
                print(f"::group::{name}\n{text}\n::endgroup::" if state == "skipped" else text, flush=True)
            failed += state == "FAIL"
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
