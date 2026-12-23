#!/usr/bin/env python3
"""Syntax check of the changed C++ files with the CI flags (stage "Syntax check" of runner.yml, issue #805).

Generates the compile database of one configuration with `scons ... compiledb=yes compiledb_gen_only=yes`
(no compiling), then runs each changed `.cpp` (and each fork `.cpp` that directly includes a changed header)
with the flags of the database, so `-Werror` of `dev_mode=yes` applies. Clang: `-fsyntax-only`. GCC: `-c -O0
-o /dev/null`, because GCC reports `-Wunused-function` only after the front end (#790 was a GCC failure). No
object files kept, no link: 1-3 minutes instead of the 20-40 minutes of the full builds.

Configurations (the flags of linux_builds.yml):
  editor   target=editor dev_mode=yes (default modules, tests)
  minimal  target=template_release, "Minimal template": modules, 3D, advanced GUI and physics off, tests
Compilers: gcc (default of the platform) and clang (use_llvm=yes).

Before the compile, the generated headers (`*.gen.h`: gdvirtual, gdextension_interface, modules_enabled,
truely_version, shaders, ...) are made: `scons ... -n` (dry run) lists every generated target, then
`scons ... <the *.gen.h targets>` builds only those (small Python generators, no compile, no link).

A file that is not in the database (editor code in the template configuration) is skipped.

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
# `scons -n` prints every action as `builder(["target", ...], [sources])`; the targets of a generator end in .gen.h.
GENERATED_TARGET = re.compile(r'\(\["([^"]+\.gen\.h)"')
MAX_UNITS = 1000  # About 2 units per second on a runner (measured 2026-12-18): 8 of the 30 minutes of the job.


def changed_files(base: str) -> list[str]:
    out = git(Path.cwd(), "diff", "--name-only", "--diff-filter=d", base, "HEAD")
    return [
        norm(f) for f in out.splitlines() if f.endswith(SOURCE_EXT + HEADER_EXT) and not f.startswith("thirdparty/")
    ]


def scons_flags(config: str, compiler: str, platform: str = "linuxbsd") -> list[str]:
    flags = [f"platform={platform}", *CI_FLAGS, *CONFIGS[config]]
    if compiler == "clang":
        flags.append("use_llvm=yes")
    return flags


def generate_headers(flags: list[str]) -> int:
    """Builds every generated `*.gen.h` of the configuration (not the objects) and returns how many."""
    print(f"::group::scons {' '.join(flags)} (list the generated headers)", flush=True)
    dry = subprocess.run(["scons", *flags, "-n", "-Q"], capture_output=True, text=True, errors="replace")
    print("::endgroup::", flush=True)
    targets = sorted(set(GENERATED_TARGET.findall(dry.stdout)))
    if dry.returncode != 0 or not targets:
        sys.exit(f"ci_syntax_check: scons -n listed no generated headers\n{dry.stdout[-2000:]}{dry.stderr[-2000:]}")
    print(f"::group::scons {' '.join(flags)} ({len(targets)} generated headers)", flush=True)
    result = subprocess.run(["scons", *flags, *targets])
    print("::endgroup::", flush=True)
    if result.returncode != 0:
        sys.exit("ci_syntax_check: scons could not generate the headers")
    return len(targets)


def compile_db(config: str, compiler: str) -> dict[str, dict[str, str]]:
    flags = scons_flags(config, compiler)
    command = ["scons", *flags, "compiledb=yes", "compiledb_gen_only=yes"]
    print(f"::group::scons {' '.join(flags)}", flush=True)
    result = subprocess.run(command, text=True)
    print("::endgroup::", flush=True)
    if result.returncode != 0 or not Path("compile_commands.json").is_file():
        sys.exit("ci_syntax_check: scons could not write the compile database")
    generate_headers(flags)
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
    # Clang reports unused functions in the front end, so -fsyntax-only is enough and cheaper. GCC reports them
    # (-Wunused-function) and other late warnings only after the front end, so it compiles the unit for real
    # (-c -O0, the object goes to /dev/null, nothing is linked); -O0 keeps it close to -fsyntax-only in cost.
    if "clang" in Path(out[0]).name:
        return [*out, "-fsyntax-only"]
    return [*out, "-c", "-O0", "-o", os.devnull]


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
                print(text, flush=True)
            failed += state == "FAIL"
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
