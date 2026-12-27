#!/usr/bin/env python3
"""Compiles changed C++ files with the GCC and Clang flags of the GitHub Actions CI, on Windows with MinGW.

MSVC accepts code that the CI rejects: GCC/Clang warnings as errors (-Werror), symbols that are only unused
in a release build (no DEBUG_ENABLED/TOOLS_ENABLED). This quick check compiles (-c, no link) each changed
.cpp, and each .cpp that directly includes a changed header, in two configurations:

  gcc-template-release  MinGW GCC,   target=template_release   (like "Template w/ GCC" in windows_builds.yml)
  clang-editor          MinGW Clang, target=editor dev_build=yes (like the Clang editor builds in linux_builds.yml)

Both use the CI flags dev_mode=yes (warnings=extra werror=yes tests=yes strict_checks=yes). The compile commands
come from `scons ... compiledb=yes compiledb_gen_only=yes`, cached in .ci-local/<config>/compile_commands.json
and regenerated when a build file (SConstruct, SCsub, *.py) is newer. Link errors, the minimal template and
precision=double need full builds; see truely/PIPELINE-CONVENTIONS.md.

The check skips (exit 0, with a note) on non-Windows hosts, without a MinGW toolchain or without SCons, so the
pre-commit hook never blocks anyone. MinGW (GCC and/or Clang with the MinGW target, e.g. WinLibs or LLVM-MinGW)
is found in this order: --mingw-prefix, the environment variables TRUELY_MINGW_PREFIX and MINGW_PREFIX (the
folder that contains bin/), then PATH.

--full builds what the quick check cannot see (run it before pushing the release branch; it takes long):

  gcc-template-release  MinGW GCC template_release, tests=yes, then `--test` (links: MinGW TLS, release-only code)
  minimal-template      the "Minimal template" flags of linux_builds.yml, then `--headless --test`
  gcc-editor-double     MinGW GCC editor, dev_build scu_build precision=double, then `--headless --test`
  clang-editor          MinGW Clang editor, dev_build (build only)
  csharp-assemblies     in the checkout itself: --generate-mono-glue and --validate-conversion-3to4 with the Mono editor of bin/, then
                        build_assemblies.py --werror (the CI step "Build .NET solutions"); skipped without
                        a Mono editor binary

Each build runs in its own detached git worktree of HEAD (committed state) under .ci-local/full/<build>, so
neither the MSVC build of the checkout nor another configuration shares its generated files; later runs are
incremental. TRUELY_SCONS_CACHE is used
as the SCons cache when set. Logs: .ci-local/logs/<build>.log. Remove the worktrees with --clean.

The quick check also runs build_assemblies.py --werror (with the glue already generated) when a file under
modules/mono/glue/ or modules/mono/editor/Godot.NET.Sdk/ changed and a Mono editor binary is in bin/.

Usage: python truely/ci_local.py [options] <files...>
       python truely/ci_local.py --full [--builds a,b] [--jobs n]
  --mingw-prefix <dir>  MinGW folder (contains bin/)
  --configs <a,b>       quick: subset of gcc-template-release, clang-editor (default: both)
  --builds <a,b>        full: subset of the builds above (default: all)
  --jobs <n>            parallel compiles (default: 0.6 x cores)
  --refresh             regenerate the compile databases
  --strict              exit 1 instead of 0 when the check has to skip
  --clean               remove the worktrees of --full
Exit code 1 when a file does not compile, a build fails or a test fails.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

CI_FLAGS = ["dev_mode=yes", "module_text_server_fb_enabled=yes", "debug_symbols=no"]
# Drivers whose SDKs are downloaded by the CI but rarely installed locally; no fork code lives there.
LOCAL_FLAGS = ["d3d12=no", "accesskit=no"]
CONFIGS = {
    "gcc-template-release": ["platform=windows", "use_mingw=yes", "target=template_release"],
    "clang-editor": ["platform=windows", "use_mingw=yes", "use_llvm=yes", "target=editor", "dev_build=yes"],
}
# --full: (worktree, base flags, override flags after CI_FLAGS like the CI matrix flags, test arguments or None).
MINIMAL_FLAGS = [
    "modules_enabled_by_default=no",
    "module_text_server_fb_enabled=no",
    "disable_3d=yes",
    "disable_advanced_gui=yes",
    "disable_physics_2d=yes",
    "disable_physics_3d=yes",
    "deprecated=no",
    "minizip=no",
    "brotli=no",
]
DOUBLE_FLAGS = ["dev_build=yes", "scu_build=yes", "precision=double", "optimize=debug"]
FULL_BUILDS = {
    "gcc-template-release": ("gcc-template-release", CONFIGS["gcc-template-release"], [], ["--test"]),
    "minimal-template": ("minimal-template", CONFIGS["gcc-template-release"], MINIMAL_FLAGS, ["--headless", "--test"]),
    "gcc-editor-double": (
        "gcc-editor-double",
        ["platform=windows", "use_mingw=yes", "target=editor"],
        DOUBLE_FLAGS,
        ["--headless", "--test"],
    ),
    # Toolchain quirks of a Clang that ships with GCC's libstdc++ (e.g. WinLibs), not of our code: libvpx uses
    # EBUSY without errno.h, and libstdc++ of the POSIX thread model needs winpthread, which GNU ld misorders.
    "clang-editor": (
        "clang-editor",
        CONFIGS["clang-editor"],
        ["cflags=-include errno.h", "linkflags=-fuse-ld=lld -Wl,-Bstatic -lpthread"],
        None,
    ),
}
CSHARP_BUILD = "csharp-assemblies"
MONO_PATHS = ("modules/mono/glue/", "modules/mono/editor/Godot.NET.Sdk/")
BUILD_TIMEOUT = 4 * 3600
TEST_TIMEOUT = 1800
SOURCE_EXT = (".cpp", ".cc", ".cxx", ".c")
HEADER_EXT = (".h", ".hpp", ".hh", ".inc")
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]', re.MULTILINE)
CACHE_DIR = ".ci-local"
MAX_UNITS = 60


def note(msg: str) -> None:
    print(f"ci-local: {msg}", flush=True)


def skip(msg: str, strict: bool) -> int:
    note(f"skipped - {msg}")
    return 1 if strict else 0


def git(root: Path, *args: str) -> str:
    r = subprocess.run(["git", *args], cwd=root, capture_output=True, text=True, encoding="utf-8", errors="replace")
    return r.stdout if r.returncode == 0 else ""


def find_mingw(arg: str | None) -> Path | None:
    candidates = [arg, os.environ.get("TRUELY_MINGW_PREFIX"), os.environ.get("MINGW_PREFIX")]
    for c in candidates:
        if c and (Path(c) / "bin").is_dir():
            return Path(c)
    for tool in ("x86_64-w64-mingw32-g++", "x86_64-w64-mingw32-clang++"):
        found = shutil.which(tool)
        if found:
            return Path(found).resolve().parent.parent
    return None


def has_tool(prefix: Path, names: tuple[str, ...]) -> bool:
    return any((prefix / "bin" / f"{n}.exe").is_file() or (prefix / "bin" / n).is_file() for n in names)


def find_scons() -> list[str] | None:
    exe = shutil.which("scons")
    if exe:
        return [exe]
    r = subprocess.run([sys.executable, "-c", "import SCons"], capture_output=True)
    return [sys.executable, "-m", "SCons"] if r.returncode == 0 else None


def build_files_mtime(root: Path) -> float:
    newest = 0.0
    for name in git(root, "ls-files", "SConstruct", "*SCsub", "*.py").splitlines():
        if name.startswith(("thirdparty/", "misc/", "doc/", "tests/", "truely/")):
            continue
        try:
            newest = max(newest, (root / name).stat().st_mtime)
        except OSError:
            pass
    return newest


def compile_db(
    root: Path, config: str, scons: list[str], prefix: Path, refresh: bool
) -> dict[str, dict[str, str]] | None:
    out_dir = root / CACHE_DIR / config
    db_file = out_dir / "compile_commands.json"
    args = CONFIGS[config] + CI_FLAGS + LOCAL_FLAGS + [f"mingw_prefix={prefix}"]
    stamp_file = out_dir / "args.txt"
    stamp = " ".join(args)
    fresh = (
        not refresh
        and db_file.is_file()
        and stamp_file.is_file()
        and stamp_file.read_text(encoding="utf-8") == stamp
        and db_file.stat().st_mtime >= build_files_mtime(root)
    )
    if not fresh:
        out_dir.mkdir(parents=True, exist_ok=True)
        target = root / "compile_commands.json"
        backup = out_dir / "compile_commands.json.user"
        if target.exists():  # the developer's own database (e.g. for clangd) stays untouched
            shutil.move(str(target), str(backup))
        try:
            note(f"{config}: generating the compile database (scons {stamp})")
            r = subprocess.run(
                scons + args + ["compiledb=yes", "compiledb_gen_only=yes"],
                cwd=root,
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            if r.returncode != 0 or not target.is_file():
                note(f"{config}: scons failed, skipping this configuration:\n{(r.stdout + r.stderr)[-2000:]}")
                return None
            shutil.move(str(target), str(db_file))
            stamp_file.write_text(stamp, encoding="utf-8")
        finally:
            if backup.exists():
                shutil.move(str(backup), str(target))
    entries = json.loads(db_file.read_text(encoding="utf-8"))
    return {norm(e["file"]): e for e in entries}


def norm(path: str) -> str:
    path = path.replace("\\", "/")
    while path.startswith("./"):
        path = path[2:]
    return path


def fork_files(root: Path) -> set[str] | None:
    """Files that differ from upstream Godot (master is a pure copy of upstream/master)."""
    for ref in ("upstream/master", "origin/master", "master"):
        base = git(root, "merge-base", "HEAD", ref).strip()
        if base:
            changed = git(root, "diff", "--name-only", base).splitlines()
            changed += git(root, "ls-files", "--others", "--exclude-standard").splitlines()
            return set(changed)
    return None


def units_for(root: Path, files: list[str], units: set[str]) -> list[str]:
    picked = [f for f in files if f.endswith(SOURCE_EXT)]
    headers = [f for f in files if f.endswith(HEADER_EXT)]
    if headers:
        fork = fork_files(root)
        candidates = sorted(u for u in units if fork is None or u in fork)
        for unit in candidates:
            if unit in picked:
                continue
            try:
                text = (root / unit).read_text(encoding="utf-8", errors="replace")
            except OSError:
                continue
            unit_dir = Path(unit).parent
            for inc in INCLUDE.findall(text):
                resolved = {norm(inc), norm(str(unit_dir / inc))}
                if any(h in resolved for h in headers):
                    picked.append(unit)
                    break
    return picked


def run_compile(entry: dict[str, str], out_dir: Path, path_env: dict[str, str]) -> tuple[bool, str]:
    obj = out_dir / (re.sub(r"[^\w.]", "_", entry["file"]) + ".o")
    command = entry["command"].replace(f"-o {entry['output']}", f"-o {obj}", 1)
    r = subprocess.run(
        command if os.name == "nt" else command.split(),
        cwd=entry["directory"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        env=path_env,
    )
    return r.returncode == 0, (r.stdout + r.stderr).strip()


def run_logged(command: list[str], cwd: Path, log: Path, timeout: int, env: dict[str, str]) -> int:
    """Runs a command with its output appended to the log; on timeout the whole process tree is stopped."""
    with open(log, "a", encoding="utf-8", errors="replace") as out:
        out.write(f"\n> {' '.join(command)}\n")
        out.flush()
        p = subprocess.Popen(command, cwd=cwd, stdout=out, stderr=subprocess.STDOUT, env=env)
        try:
            return p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            if os.name == "nt":
                subprocess.run(["taskkill", "/T", "/F", "/PID", str(p.pid)], capture_output=True)
            else:
                p.kill()
            p.wait()
            out.write(f"\nci-local: stopped after {timeout} s\n")
            return -1


def full_tree(root: Path, name: str) -> Path | None:
    tree = root / CACHE_DIR / "full" / name
    head = git(root, "rev-parse", "HEAD").strip()
    if not (tree / ".git").exists():
        tree.parent.mkdir(parents=True, exist_ok=True)
        r = subprocess.run(
            ["git", "worktree", "add", "--detach", str(tree), head], cwd=root, capture_output=True, text=True
        )
    else:
        r = subprocess.run(["git", "checkout", "--detach", head], cwd=tree, capture_output=True, text=True)
    if r.returncode != 0:
        note(f"worktree {tree}: {r.stderr.strip()}")
        return None
    return tree


def error_lines(log: Path) -> list[str]:
    text = log.read_text(encoding="utf-8", errors="replace").splitlines()
    pattern = re.compile(
        r"error[:\]]|error (?:CS|CA|IDE|MSB|NU)\d+|undefined reference|multiple definition|FAILED|ERROR:"
        r"|\[doctest\] Status: FAILURE"
    )
    found = list(dict.fromkeys(line.strip()[:200] for line in text if pattern.search(line)))
    return found[:6]


def csharp_check(root: Path, regenerate: bool) -> tuple[str, list[str]]:
    """The CI step "Build .NET solutions": build_assemblies.py --werror. Returns (state, error lines)."""
    exes = sorted((root / "bin").glob("godot.windows.editor*.mono.console.exe"), key=lambda e: e.stat().st_mtime)
    if not exes:
        return "SKIP (no Mono editor in bin/: build with module_mono_enabled=yes)", []
    if not shutil.which("dotnet"):
        return "SKIP (dotnet not found)", []
    logs = root / CACHE_DIR / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    log = logs / f"{CSHARP_BUILD}.log"
    log.write_text("", encoding="utf-8")
    env = dict(os.environ)
    if regenerate:
        note(f"{CSHARP_BUILD}: generating the glue with {exes[-1].name} (log {log})")
        command = [str(exes[-1]), "--headless", "--generate-mono-glue", "modules/mono/glue"]
        if run_logged(command, root, log, 900, env) != 0:
            return "FAIL (glue generation)", error_lines(log)
        # The CI step "Test project converter": a new class or method of ours must not clash with renames_map_3_to_4.
        note(f"{CSHARP_BUILD}: --validate-conversion-3to4 (log {log})")
        with tempfile.TemporaryDirectory() as project:
            (Path(project) / "project.godot").write_text("", encoding="utf-8")
            command = [str(exes[-1]), "--headless", "--validate-conversion-3to4"]
            if run_logged(command, Path(project), log, 300, env) != 0:
                return "FAIL (validate-conversion-3to4)", error_lines(log)
    elif not (root / "modules/mono/glue/GodotSharp/GodotSharp/Generated").is_dir():
        return "SKIP (no generated glue: run --full or --generate-mono-glue once)", []
    note(f"{CSHARP_BUILD}: build_assemblies.py --werror (log {log})")
    script = "modules/mono/build_scripts/build_assemblies.py"
    command = [sys.executable, script, "--godot-output-dir=./bin", "--godot-platform=windows", "--werror"]
    code = run_logged(command, root, log, 1800, env)
    return ("PASS", []) if code == 0 else (f"FAIL (exit {code})", error_lines(log))


def empty_default_manifest(root: Path, prefix: Path, path_env: dict[str, str]) -> list[str]:
    """GCC links the toolchain's default-manifest.o; binutils 2.47+ then rejects Godot's own manifest
    (".rsrc merge failure: multiple non-default manifests"). An empty object of that name found first via -B
    keeps Godot's manifest the only one, as with the older MinGW of the CI."""
    if not list(prefix.glob("*/lib/default-manifest.o")):
        return []
    folder = root / CACHE_DIR / "toolchain"
    obj = folder / "default-manifest.o"
    if not obj.is_file():
        folder.mkdir(parents=True, exist_ok=True)
        source = folder / "empty.c"
        source.write_text("/* Replaces the default manifest of MinGW, see truely/ci_local.py. */\n", encoding="utf-8")
        gcc = shutil.which("gcc", path=str(prefix / "bin")) or "gcc"
        r = subprocess.run([gcc, "-c", str(source), "-o", str(obj)], capture_output=True, text=True, env=path_env)
        if r.returncode != 0:
            note(f"empty default manifest: {r.stderr.strip()}")
            return []
    return [f"linkflags=-B{folder.as_posix()}/"]


def full(root: Path, prefix: Path, scons: list[str], builds: list[str], jobs: int, path_env: dict[str, str]) -> int:
    logs = root / CACHE_DIR / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    cache = os.environ.get("TRUELY_SCONS_CACHE")
    manifest_flags = empty_default_manifest(root, prefix, path_env)
    summary: list[tuple[str, str, str, list[str]]] = []
    for name in builds:
        if name == CSHARP_BUILD:
            state, errors = csharp_check(root, True)
            summary.append((name, state, "-", errors))
            continue
        tree_name, base, extra, test = FULL_BUILDS[name]
        log = logs / f"{name}.log"
        log.write_text("", encoding="utf-8")
        tree = full_tree(root, tree_name)
        if tree is None:
            summary.append((name, "FAIL (worktree)", "-", []))
            continue
        args = (
            base
            + CI_FLAGS
            + LOCAL_FLAGS
            + extra
            + [f"mingw_prefix={prefix}", f"-j{jobs}"]
            + ([f"cache_path={cache}"] if cache else [])
            + ([] if "use_llvm=yes" in base else manifest_flags)
        )
        target = next(a.split("=", 1)[1] for a in args if a.startswith("target="))
        hidden = tree / ".editor-hidden"
        if hidden.is_dir() and not (tree / "editor").exists():
            hidden.rename(tree / "editor")  # left over by a run that was stopped during a template build
        if target != "editor" and (tree / "editor").is_dir():
            (tree / "editor").rename(hidden)  # the CI deletes editor/ for templates: no editor code in a template
        note(f"{name}: building in {tree} (log {log})")
        try:
            built = run_logged(scons + args, tree, log, BUILD_TIMEOUT, path_env) == 0
        finally:
            if hidden.is_dir():
                hidden.rename(tree / "editor")
        tested = "-"
        if built and test:
            exes = sorted((tree / "bin").glob(f"godot.windows.{target}*.console.exe"), key=lambda p: p.stat().st_mtime)
            if not exes:
                tested = "FAIL (no binary)"
            else:
                note(f"{name}: running {exes[-1].name} {' '.join(test)}")
                code = run_logged([str(exes[-1]), *test, "--force-colors"], tree, log, TEST_TIMEOUT, path_env)
                tested = "PASS" if code == 0 else f"FAIL (exit {code})"
        ok = built and not tested.startswith("FAIL")
        summary.append((name, "PASS" if built else "FAIL", tested, [] if ok else error_lines(log)))
    print("\nci-local --full summary (logs in .ci-local/logs/):", flush=True)
    for name, build_state, test_state, errors in summary:
        print(f"  {name:22} build {build_state:16} test {test_state}")
        for line in errors:
            print(f"      {line}")
    failed = any(b.startswith("FAIL") or t.startswith("FAIL") for _, b, t, _ in summary)
    return 1 if failed else 0


def clean(root: Path) -> int:
    for tree in sorted((root / CACHE_DIR / "full").glob("*")):
        r = subprocess.run(["git", "worktree", "remove", str(tree)], cwd=root, capture_output=True, text=True)
        note(f"removed {tree}" if r.returncode == 0 else f"{tree}: {r.stderr.strip()}")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("files", nargs="*")
    parser.add_argument("--mingw-prefix")
    parser.add_argument("--configs", default=",".join(CONFIGS))
    parser.add_argument("--jobs", type=int, default=max(1, int((os.cpu_count() or 2) * 0.6)))
    parser.add_argument("--refresh", action="store_true")
    parser.add_argument("--strict", action="store_true")
    parser.add_argument("--full", action="store_true")
    parser.add_argument("--builds", default=",".join([*FULL_BUILDS, CSHARP_BUILD]))
    parser.add_argument("--clean", action="store_true")
    a = parser.parse_args()

    root = Path(git(Path.cwd(), "rev-parse", "--show-toplevel").strip() or ".").resolve()
    if a.clean:
        return clean(root)
    all_files = [norm(os.path.relpath(Path(f).resolve(), root)) for f in a.files]
    files = [f for f in all_files if f.endswith(SOURCE_EXT + HEADER_EXT) and not f.startswith("thirdparty/")]
    csharp = any(f.startswith(MONO_PATHS) for f in all_files)
    if not files and not csharp and not a.full:
        return 0
    if a.full:
        a.strict = True  # a release check that silently skips would be worse than none
        unknown = [b for b in a.builds.split(",") if b not in FULL_BUILDS and b != CSHARP_BUILD]
        if unknown:
            note(f"unknown build(s): {', '.join(unknown)}")
            return 2
    if os.name != "nt":
        return skip("the MinGW check runs on Windows hosts only (Linux/macOS compilers match the CI already)", a.strict)
    csharp_failed = False
    if csharp and not a.full:
        state, errors = csharp_check(root, False)
        note(f"{CSHARP_BUILD}: {state}")
        for line in errors:
            print(f"    {line}", flush=True)
        csharp_failed = state.startswith("FAIL")
        if not files:
            return 1 if csharp_failed else 0
    prefix = find_mingw(a.mingw_prefix)
    if prefix is None:
        if csharp_failed:
            return 1
        return skip("no MinGW toolchain (set TRUELY_MINGW_PREFIX or MINGW_PREFIX, or put it on PATH)", a.strict)
    scons = find_scons()
    if scons is None:
        return skip("SCons not found", a.strict)

    path_env = dict(os.environ)
    path_env["PATH"] = str(prefix / "bin") + os.pathsep + path_env.get("PATH", "")
    if a.full:
        return full(root, prefix, scons, a.builds.split(","), a.jobs, path_env)
    failed = 0
    not_compiled = 0  # Changed units without generated headers, or above MAX_UNITS.
    ran = 0  # Configurations with a compile database; none: nothing was checked.
    with tempfile.TemporaryDirectory(prefix="ci-local-") as tmp:
        for config in [c.strip() for c in a.configs.split(",") if c.strip()]:
            if config not in CONFIGS:
                note(f"unknown configuration {config}")
                return 2
            needs = ("g++", "x86_64-w64-mingw32-g++") if "use_llvm=yes" not in CONFIGS[config] else ("clang++",)
            if not has_tool(prefix, needs):
                note(f"{config}: skipped - no {needs[0]} in {prefix / 'bin'}")
                continue
            db = compile_db(root, config, scons, prefix, a.refresh)
            db_time = (root / CACHE_DIR / config / "compile_commands.json").stat().st_mtime if db else 0
            new_units = [f for f in files if f.endswith(SOURCE_EXT) and db is not None and f not in db]
            if any((root / f).is_file() and (root / f).stat().st_mtime > db_time for f in new_units) and not a.refresh:
                db = compile_db(root, config, scons, prefix, True)  # a new .cpp: SCons globs at configure time
            if db is None:
                continue
            ran += 1
            units = [u for u in units_for(root, files, set(db)) if u in db]
            if len(units) > MAX_UNITS:
                note(
                    f"{config}: {len(units)} units include the changed headers, compiling the first {MAX_UNITS};"
                    f" {len(units) - MAX_UNITS} not compiled"
                )
                not_compiled += len(units) - MAX_UNITS
                units = units[:MAX_UNITS]
            if not units:
                note(f"{config}: no changed unit is part of this configuration")
                continue
            out_dir = Path(tmp) / config
            out_dir.mkdir()
            note(f"{config}: compiling {len(units)} unit(s) with {a.jobs} job(s)")
            with ThreadPoolExecutor(max_workers=a.jobs) as pool:
                results = list(pool.map(lambda u: (u, *run_compile(db[u], out_dir, path_env)), units))
            for unit, ok, output in results:
                if ok:
                    continue
                if re.search(r"\.gen\.(h|inc)'?:? No such file|\.gen\.(h|inc)' file not found", output):
                    note(f"{config}: {unit}: generated headers missing, build the engine once (any compiler)")
                    not_compiled += 1
                    continue
                failed += 1
                print(f"\n=== {config}: {unit} FAILED ===\n" + "\n".join(output.splitlines()[:60]), flush=True)
    if csharp_failed:
        failed += 1
    if failed:
        note(f"{failed} unit(s) failed - the GitHub CI would fail the same way (see truely/PIPELINE-CONVENTIONS.md)")
        return 1
    if not ran:
        return skip("no configuration ran (no compile database)", a.strict)
    if not_compiled:
        return skip(f"{not_compiled} unit(s) not compiled, the others passed", a.strict)
    note("passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
