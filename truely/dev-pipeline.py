#!/usr/bin/env python3
"""Starts the development pipeline on GitHub Actions, waits for it and downloads the builds (#895).

Usage:
  python truely/dev-pipeline.py --out ../truely-dev-builds         start on truely-godot-engine, wait, download
  python truely/dev-pipeline.py --repair --out <folder>            again after the repair of a red run: same number
  python truely/dev-pipeline.py --dry-run                          only print the name of the next run
  python truely/dev-pipeline.py --run <id> --out <folder>          wait for a run that exists already, download
  python truely/dev-pipeline.py --ref <branch> --features 921 --feature-tests "*[EventServer]*"
                                                                   small run of one feature, nothing to download

The name of a run says what it tests: Truely0.4.0-Dev1 (#123 #193). The version is truely/version.txt of the branch, the
number is the highest one of that version + 1, the issues are those merged since the last development run. With --repair
the number of the last run stays, its issues and the repairs are in the name; a green run was handed out and refuses it.
Prints the link, one line per red job as soon as it is red, and one last line. A red job does not stop the others, so
wait for the last line before you fix. The builds of the green jobs are downloaded after a red run or a timeout too.
GitHub cancels a job that gets no runner for 15 minutes. In a development run such a macOS or iOS job is NOT TESTED,
not red: the next run tries it again. Every other run stays strict.
The web template for C# games also lies there as a .tpz file, for "Install from File..." in the editor of the same run.
Every run gets its own folder in --out, named like the run; older ones are deleted (--keep) once this run has a build.
Needs `gh`, logged in. Exit code: 0 green, 1 red, 2 not started, timeout or download failed.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
import time
import zipfile
from pathlib import Path
from typing import Any

WORKFLOW = "runner.yml"
MARKER = "dev-pipeline.json"
FOLDER = re.compile(r"Truely\d+\.\d+\.\d+-Dev\d+|run-\d+")
DEV_NAME = re.compile(r"Truely(\d+\.\d+\.\d+)-Dev(\d+)\b")
DEV_RUN = re.compile(r"Truely\d+\.\d+\.\d+-Dev")
SCARCE = re.compile(r"\b(macOS|iOS)\b")
ISSUE = re.compile(r"\(#(\d+)\)")
FEATURE_BRANCH = re.compile(r"^Merge pull request #\d+ from [^/]+/0*(\d+)-")
WEB_DOTNET = "web-nothreads-dotnet-template"
WEB_DOTNET_PACK = "web_export-templates_dotnet.tpz"  # The window in the editor names this ending.
BUILDS = [
    "windows-editor-mono",
    "windows-template-mono",
    "windows-template-mono-debug",
    "linux-editor-mono",
    "macos-editor-mono",
    "web-template",
    "web-nothreads-template",
    WEB_DOTNET,
]


class PipelineError(Exception):
    pass


def run_tool(*args: str) -> str:
    result = subprocess.run(args, capture_output=True, encoding="utf-8", errors="replace")
    if result.returncode != 0:
        raise PipelineError((result.stderr or result.stdout).strip() or f"{' '.join(args[:3])} failed")
    return result.stdout


def gh_json(*args: str) -> Any:
    return json.loads(run_tool("gh", *args))


def list_runs(repo: str) -> list[tuple[int, str, str]]:
    """Every run of the workflow that was started by hand: id, name, commit."""
    text = run_tool(
        *(
            "gh",
            "api",
            "--paginate",
            f"repos/{repo}/actions/workflows/{WORKFLOW}/runs?event=workflow_dispatch&per_page=100",
        ),
        *("--jq", ".workflow_runs[] | [.id, .head_sha, .display_title] | @tsv"),
    )
    rows = [line.split("\t", 2) for line in text.splitlines()]
    return [(int(row[0]), row[2], row[1]) for row in rows if len(row) == 3]


def is_ancestor(commit: str, head: str) -> bool:
    return subprocess.run(["git", "merge-base", "--is-ancestor", commit, head], capture_output=True).returncode == 0


def merged_issues(repo: str, base: str, head: str) -> list[int]:
    """The issues of the commits that went directly into the branch, oldest first, without the tracker."""
    found: list[int] = []
    for subject in run_tool("git", "log", "--first-parent", "--reverse", "--format=%s", f"{base}..{head}").splitlines():
        branch = FEATURE_BRANCH.match(subject)
        for number in [branch.group(1)] if branch else ISSUE.findall(subject):
            issue = gh_json("api", f"repos/{repo}/issues/{number}")
            if "pull_request" in issue:
                continue
            if "flag: tracker" not in [label["name"] for label in issue["labels"]] and int(number) not in found:
                found.append(int(number))
            break
    return found


def version_in_work(head: str) -> str:
    version = run_tool("git", "show", f"{head}:truely/version.txt").strip()
    if run_tool("git", "tag", "--list", f"truely-{version}-godot*", f"truely-v{version}-godot*").strip():
        raise PipelineError(
            f"truely/version.txt still says {version}, which is released already. Raise it on the branch first."
        )
    return version


def next_name(repo: str, ref: str, issues: list[int], feature_tests: str, repair: bool) -> str:
    run_tool("git", "fetch", "--quiet", "--tags", "origin", ref)
    head = run_tool("git", "rev-parse", "FETCH_HEAD").strip()
    version = version_in_work(head)
    if feature_tests:
        if not issues:
            raise PipelineError("--feature-tests needs --features with the number of the feature.")
        return f"Truely{version}-Tests ({' '.join(f'#{n}' for n in issues)} {feature_tests})"
    runs = [(run_id, match, commit) for run_id, name, commit in list_runs(repo) if (match := DEV_NAME.match(name))]
    number = max((int(match[2]) for _, match, _ in runs if match[1] == version), default=0) + 1
    if repair:
        number -= 1
        same = [run for run in runs if run[1][1] == version and int(run[1][2]) == number]
        if not same:
            raise PipelineError(f"--repair: {version} has no development run yet.")
        last = gh_json("run", "view", str(max(run[0] for run in same)), "-R", repo, "--json", "status,conclusion")
        if last["status"] != "completed" or last["conclusion"] == "success":
            state = "green" if last["status"] == "completed" else "not finished"
            raise PipelineError(f"--repair: Truely{version}-Dev{number} is {state}, only a red run is repaired.")
        runs = [run for run in runs if run not in same]  # The name tells everything since the number before.
    if not issues:
        tested = [commit for _, _, commit in sorted(runs, key=lambda run: run[0]) if is_ancestor(commit, head)]
        tags = ("--match", "truely-[0-9]*-godot*", "--match", "truely-v*")
        base = tested[-1] if tested else run_tool("git", "describe", "--tags", *tags, "--abbrev=0", head).strip()
        issues = merged_issues(repo, base, head)
        if not issues:
            raise PipelineError(
                f"no feature or fix was merged into {ref} since {base[:20]}. Name them with --features."
            )
    return f"Truely{version}-Dev{number} ({' '.join(f'#{n}' for n in issues)})"


def start(repo: str, ref: str, name: str, feature_tests: str) -> int:
    kind = f"feature-tests={feature_tests}" if feature_tests else "development=true"
    before = max((run_id for run_id, _, _ in list_runs(repo)), default=0)
    run_tool("gh", "workflow", "run", WORKFLOW, "-R", repo, "--ref", ref, "-f", f"name={name}", "-f", kind)
    for _ in range(24):
        time.sleep(5)
        new = [run_id for run_id, title, _ in list_runs(repo) if run_id > before and title == name]
        if new:
            return new[0]
    raise PipelineError("the run was started, but it does not show up. Look at the Actions page, then use --run.")


def judge(jobs: list[dict[str, Any]], development: bool) -> tuple[list[dict[str, Any]], list[str]]:
    """The red jobs, and the names of the jobs of a development run that got no runner."""
    red, not_tested = [], []
    for job in jobs:
        if job["conclusion"] in (None, "", "success", "skipped", "neutral"):
            continue
        if development and job["conclusion"] == "cancelled" and not job["steps"] and SCARCE.search(job["name"]):
            not_tested.append(job["name"])
        else:
            red.append(job)
    return red, not_tested


def verdict(conclusion: str, red: int, not_tested: list[str]) -> str:
    """GitHub calls a run without some of its runners `failure` or `cancelled`, so the jobs decide."""
    if red == 0 and not_tested and conclusion in ("failure", "cancelled"):
        return "success"
    return conclusion


def wait(repo: str, run_id: int, interval: int, hours: float, development: bool) -> tuple[str, int, list[str]]:
    """Prints each red job once. Returns the verdict (or `timeout`), the number of red jobs and the jobs not tested."""
    seen: set[int] = set()
    errors = 0
    not_tested: list[str] = []
    end = time.monotonic() + hours * 3600
    while time.monotonic() < end:
        try:
            run = gh_json("run", "view", str(run_id), "-R", repo, "--json", "status,conclusion,jobs")
            errors = 0
        except (PipelineError, json.JSONDecodeError) as error:  # GitHub answers with a 502 now and then.
            errors += 1
            if errors == 10:
                raise PipelineError(f"ten times in a row: {error}") from error
            time.sleep(interval)
            continue
        red, not_tested = judge(run["jobs"], development)
        for job in red:
            if job["databaseId"] not in seen:
                seen.add(job["databaseId"])
                steps = [step["name"] for step in job["steps"] if step["conclusion"] == "failure"]
                print(f"RED {job['name']}: {', '.join(steps) or job['conclusion']} {job['url']}", flush=True)
        if run["status"] == "completed":
            for name in not_tested:
                print(f"NOT TESTED {name}: no runner", flush=True)
            return verdict(run["conclusion"], len(red), not_tested), len(red), not_tested
        time.sleep(interval)
    return "timeout", len(seen), not_tested


def read_marker(folder: Path) -> int:
    """The run id of a folder that this script made, else 0."""
    try:
        return (
            int(json.loads((folder / MARKER).read_text(encoding="utf-8"))["run"])
            if FOLDER.fullmatch(folder.name)
            else 0
        )
    except (OSError, ValueError, KeyError, TypeError):
        return 0


def templates_version(version_py: str) -> str:
    """The folder in which the .NET editor of a development run looks for its templates, e.g. 4.8.stable.mono."""
    values = dict(re.findall(r'^(\w+) = "?([^"\n]*)"?$', version_py, re.MULTILINE))
    patch = "" if values["patch"] == "0" else f".{values['patch']}"
    return f"{values['major']}.{values['minor']}{patch}.{values['status']}.mono"


def pack_web_dotnet(build: Path, pack: Path, version: str) -> None:
    """Makes a .tpz file like those of a release, with only the web template for C# games."""
    found = list(build.rglob("*.mono.zip"))
    if len(found) != 1:
        raise PipelineError(f"{len(found)} files *.mono.zip in {build}, expected one.")
    part = pack.with_name(f"{pack.name}.part")
    with zipfile.ZipFile(part, "w") as archive:
        archive.writestr("templates/version.txt", version)
        archive.write(found[0], "templates/web_nothreads_dotnet_release.zip")
    part.replace(pack)


def download(
    repo: str, run_id: int, name: str, commit: str, out: Path, builds: list[str], keep: int, not_tested: list[str]
) -> bool:
    """False if a build is missing that this run should have."""
    data = gh_json("api", f"repos/{repo}/actions/runs/{run_id}/artifacts?per_page=100")
    there = {artifact["name"] for artifact in data["artifacts"] if not artifact["expired"]}
    match = DEV_NAME.match(name)
    prefix = f"{match[0]}_" if match else ""
    folder = out / (match[0] if match else f"run-{run_id}")
    # The red run before a repair has the same name: its folder goes as soon as this run has a build.
    replaced = 0 < read_marker(folder) < run_id
    if folder.exists() and read_marker(folder) != run_id and not replaced:
        raise PipelineError(f"{folder} belongs to something else. Move it away.")
    complete = True
    loaded = 0
    for build in builds:
        target = folder / (prefix + build)
        if target.exists() and not replaced:
            loaded += 1
        elif target.name not in there:
            if any(build.split("-")[0] in job.casefold() for job in not_tested):
                print(f"NOT TESTED {target.name}: no runner, no build")
                continue
            print(f"MISSING {target.name}: this run has no such build")
            complete = False
        else:
            if replaced:
                shutil.rmtree(folder, ignore_errors=True)
                if folder.exists():
                    raise PipelineError(f"{folder} of the red run is in use. Close its programs, then use --run.")
                replaced = False
            folder.mkdir(parents=True, exist_ok=True)
            marker = {"run": run_id, "name": name, "commit": commit}
            (folder / MARKER).write_text(json.dumps(marker, indent=1), encoding="utf-8")
            part = folder / f"{target.name}.part"
            shutil.rmtree(part, ignore_errors=True)
            try:
                run_tool("gh", "run", "download", str(run_id), "-R", repo, "-n", target.name, "-D", str(part))
                part.rename(target)
                loaded += 1
            except (PipelineError, OSError) as error:
                print(f"MISSING {target.name}: {error}")
                complete = False
    pack = folder / (prefix + WEB_DOTNET_PACK)
    if loaded and WEB_DOTNET in builds and (folder / (prefix + WEB_DOTNET)).is_dir() and not pack.exists():
        try:
            source = f"repos/{repo}/contents/version.py?ref={commit}"
            version_py = run_tool("gh", "api", "-H", "Accept: application/vnd.github.raw", source)
            pack_web_dotnet(folder / (prefix + WEB_DOTNET), pack, templates_version(version_py))
        except (PipelineError, OSError) as error:
            print(f"MISSING {pack.name}: {error}")
            complete = False
    if not loaded:
        print("builds: none, the older ones stay")
        return complete
    # Only folders with the name and the marker file of this script.
    old = sorted(
        (path for path in out.iterdir() if read_marker(path) and path != folder), key=read_marker, reverse=True
    )
    for path in old[keep - 1 :]:
        shutil.rmtree(path, ignore_errors=True)
        print(f"{'NOT DELETED, in use' if path.exists() else 'deleted'}: {path}")
    print(f"builds: {folder}")
    return complete


def in_repository(path: Path) -> bool:
    return any((parent / ".git").exists() for parent in [path, *path.parents])


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--repo", default="TruelyMostWanted/truelymostwanted-godot-engine")
    parser.add_argument("--ref", default="truely-godot-engine", help="branch to test, must be pushed")
    parser.add_argument("--features", nargs="+", type=int, default=[], metavar="N", help="issue numbers for the name")
    parser.add_argument("--feature-tests", default="", metavar="FILTER", help="small run, only these unit tests")
    parser.add_argument("--repair", action="store_true", help="after the repair of a red run: keep its number")
    parser.add_argument("--dry-run", action="store_true", help="print the name of the run, start nothing")
    parser.add_argument("--run", type=int, help="do not start a run, wait for this one")
    parser.add_argument("--out", type=Path, help="folder for the builds, outside of every repository")
    parser.add_argument("--builds", nargs="+", default=BUILDS, metavar="NAME", help=f"default: {' '.join(BUILDS)}")
    parser.add_argument("--keep", type=int, default=2, help="how many runs stay in --out, this one included (2)")
    parser.add_argument("--interval", type=int, default=60, help="seconds between two looks (60)")
    parser.add_argument("--hours", type=float, default=8.0, help="give up after this time (8)")
    args = parser.parse_args()

    out = args.out.resolve() if args.out else None
    if out and in_repository(out):
        parser.error(f"--out {out} is inside a repository")
    if args.repair and (args.run or args.feature_tests):
        parser.error("--repair starts a development run, not with --run or --feature-tests")
    if args.keep < 1:
        parser.error("--keep must be at least 1")
    if not (out or args.feature_tests or args.run or args.dry_run):
        parser.error("--out is missing")
    try:
        run_id = args.run
        if not run_id:
            name = next_name(args.repo, args.ref, args.features, args.feature_tests, args.repair)
            if args.dry_run:
                print(name)
                return 0
            run_id = start(args.repo, args.ref, name, args.feature_tests)
        run = gh_json("run", "view", str(run_id), "-R", args.repo, "--json", "headSha,url,displayTitle")
        print(f"{run['displayTitle']} {run['headSha'][:11]} {run['url']}", flush=True)
        name = run["displayTitle"]
        development = bool(DEV_RUN.match(name))
        conclusion, red, not_tested = wait(args.repo, run_id, args.interval, args.hours, development)
        complete = True
        if out:
            complete = download(args.repo, run_id, name, run["headSha"], out, args.builds, args.keep, not_tested)
    except PipelineError as error:
        print(f"ERROR {error}", file=sys.stderr)
        return 2
    if conclusion == "timeout":
        print(f"TIMEOUT: no result after {args.hours} hours, {red} red jobs so far. Go on with --run {run_id}.")
        return 2
    if conclusion != "success":
        print(f"RED: {conclusion}, {red} red jobs. Repair each one with a small pull request, then --repair.")
        return 1
    untested = f", {len(not_tested)} jobs not tested" if not_tested else ""
    print(f"GREEN{untested}" if complete else f"GREEN{untested}, but not every build was downloaded")
    return 0 if complete else 2


if __name__ == "__main__":
    sys.exit(main())
