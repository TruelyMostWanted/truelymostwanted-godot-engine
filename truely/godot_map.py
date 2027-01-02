#!/usr/bin/env python3
"""Shows which feature of ours changed which file of Godot, and what to look at again after a merge with a new Godot.

Usage: python truely/godot_map.py                          our changes to Godot's files, and the features behind them
       python truely/godot_map.py --godot upstream/master  also a trial merge with a newer Godot, which changes nothing
       python truely/godot_map.py --out map.md             also write everything to a file (.md: all tables, .tsv: the files)
  --base <ref>   the Godot we stand on (default 4.8-stable)
  --ours <ref>   our engine (default origin/truely-godot-engine)
  --top <n>      rows per table in the console (default 15, 0 for all)
It reads only the local Git history, so fetch before. What the map cannot see: truely/README.md, "Map of our changes to Godot".
"""

import argparse
import io
import re
import subprocess
import sys
from collections import defaultdict
from collections.abc import Iterable
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CARRIED_LIST = ROOT / "truely" / "upstream-prs.tsv"
# A branch of ours: 952-feature-audio-stream-transition.
BRANCH = re.compile(r"(?<![\w#-])(\d+)-[a-z]+-([\w-]+)")
# The issue numbers at the end of a subject: "... (#952)", "... (#896, #902)", "... (#952) (#2839)".
# In the last form the second number is the pull request, so only the first group counts.
NUMBERS_AT_END = re.compile(r"\((#\d+(?:,\s*#\d+)*)\)(?:\s*\(#\d+\))*$")
CARRIED = "carried"
# Files so many features changed that sharing one says nothing about two of them: registrations, project settings, main.cpp.
# They mostly collect entries. They are named in the summary and do not link features.
COLLECTING_FROM = 21

Table = tuple[list[str], list[list[str]]]


def git(*args: str, stdin: str | None = None, ok: tuple[int, ...] = (0,)) -> str:
    result = subprocess.run(
        ["git", "-C", str(ROOT), "-c", "core.quotepath=off", *args],
        input=stdin.encode() if stdin is not None else None,
        capture_output=True,
    )
    if result.returncode not in ok:
        sys.exit(f"git {args[0]} failed: {result.stderr.decode('utf-8', 'replace').strip()}")
    return result.stdout.decode("utf-8", "replace")


def commit_of(ref: str) -> str:
    return git("rev-parse", "--verify", "--end-of-options", ref + "^{commit}").strip()


class History:
    """Our commits since the base, and the feature each of them belongs to."""

    def __init__(self, base: str, ours: str):
        self.parents: dict[str, list[str]] = {}
        self.subjects: dict[str, str] = {}
        self.files: dict[str, list[str]] = {}
        for entry in git("log", "--no-renames", "--name-only", "--format=%x01%H%x00%P%x00%s", f"{base}..{ours}").split(
            "\x01"
        )[1:]:
            head, _, files = entry.partition("\n")
            commit, parents, subject = head.split("\x00")
            self.parents[commit] = parents.split()
            self.subjects[commit] = subject.replace("[skip ci]", "").strip()
            self.files[commit] = [line for line in files.split("\n") if line]

        self.carried_branches = set()
        for line in CARRIED_LIST.read_text(encoding="utf-8").splitlines():
            if line.strip() and not line.startswith("#"):
                self.carried_branches.add(line.split("\t")[0])

        # Number -> name, for every issue that had a branch. A later number without one is mostly a task of such an issue.
        self.names: dict[str, str] = {}
        self.titles: dict[str, str] = {}
        for commit in reversed(self.subjects):  # The oldest branch of an issue has the name of the feature.
            for number, name in BRANCH.findall(self.subjects[commit]):
                self.names.setdefault(number, name.replace("-", " "))

        # Commit -> the issue of the branch it came with ("" when it came with none).
        self.came_with: dict[str, str] = {}
        # Merges that do not name their source wait: the same commits may also come in with a merge that does.
        waiting = self._claim_merges(self._claim_branch(ours, ""))
        while waiting:
            commit, tip = waiting.pop(0)
            waiting += self._claim_merges(self._claim_branch(tip, self.came_with[commit]))

    def _claim_branch(self, tip: str, feature: str) -> list[str]:
        """Gives the commits of one branch, along the first parents, to a feature. Returns them, oldest first."""
        branch = []
        while tip in self.parents and tip not in self.came_with:
            self.came_with[tip] = feature
            branch.append(tip)
            tip = self.parents[tip][0]
        return branch[::-1]

    def _claim_merges(self, branch: list[str]) -> list[tuple[str, str]]:
        """Follows every merge of a branch that names its source. Returns the others as (merge, merged commit)."""
        waiting = []
        for commit in branch:
            for tip in self.parents[commit][1:]:
                feature = self._source_of_merge(commit, tip)
                if feature:
                    waiting += self._claim_merges(self._claim_branch(tip, feature))
                else:
                    waiting.append((commit, tip))
        return waiting

    def _source_of_merge(self, commit: str, tip: str) -> str:
        subject = self.subjects[commit]
        if subject.startswith("Merge "):
            source = subject.split(" into ")[0]
            if any(branch in source for branch in self.carried_branches):
                return CARRIED
            match = BRANCH.search(source) or re.match(r"Merge #(\d+)", source)
            return match.group(1) if match else ""
        # A pull request merged with a title of its own. Its only number can be the one of the pull request:
        # then the branch is named where it took in our engine, "Merge ... into 929-feature-soundboard-pads".
        numbers = self._numbers(commit)
        if numbers and numbers[0] in self.names:
            return numbers[0]
        while tip in self.parents and tip not in self.came_with:
            match = BRANCH.search(self.subjects[tip].partition(" into ")[2])
            if match:
                return match.group(1)
            tip = self.parents[tip][0]
        return numbers[0] if numbers else ""

    def _numbers(self, commit: str) -> list[str]:
        match = NUMBERS_AT_END.search(self.subjects[commit])
        return re.findall(r"\d+", match.group(1)) if match else []

    def features_of(self, commit: str) -> list[str]:
        """The own number when it had a branch, else the branch the commit came with, else the own number."""
        branch = self.came_with.get(commit, "")
        if branch == CARRIED:
            return [CARRIED]
        numbers = self._numbers(commit)
        known = [number for number in numbers if number in self.names]
        return known or ([branch] if branch else numbers)

    def name_of(self, feature: str) -> str:
        if feature == CARRIED:
            return "pull requests of Godot we carry"
        if feature in self.names:
            return self.names[feature]
        if feature not in self.titles:  # Older issues had no branch in the history: the subject of their first commit.
            first = [self.subjects[c] for c in self.parents if feature in self._numbers(c)][-1]
            self.titles[feature] = NUMBERS_AT_END.sub("", first).strip()
        return self.titles[feature]


class GodotMap:
    def __init__(self, base: str, ours: str, newer: str):
        self.base, self.ours = commit_of(base), commit_of(ours)
        if git("merge-base", self.base, self.ours).strip() != self.base:
            sys.exit(f"{base} is not part of {ours}: name the Godot it stands on with --base.")
        self.history = History(self.base, self.ours)

        # File of Godot -> lines added and removed by us. Files we added are not Godot's, files we deleted are.
        self.changed: dict[str, tuple[int, int]] = {}
        status: dict[str, str] = {}
        for line in git("diff", "--no-renames", "--name-status", self.base, self.ours).splitlines():
            kind, path = line.split("\t")
            status[path] = kind
        for line in git("diff", "--no-renames", "--numstat", self.base, self.ours).splitlines():
            added, removed, path = line.split("\t")
            if status[path] != "A":
                self.changed[path] = (0, 0) if added == "-" else (int(added), int(removed))  # "-": a binary file.
        self.added_files = list(status.values()).count("A")
        self.deleted = [path for path in self.changed if status[path] == "D"]

        # File -> features, for all files. A merge itself counts as no change.
        self.features: defaultdict[str, set[str]] = defaultdict(set)
        commits = [commit for commit, parents in self.history.parents.items() if len(parents) < 2]
        self.commits, self.carried_commits = len(commits), 0
        self.without: list[str] = []
        for commit in commits:
            features = self.history.features_of(commit)
            self.carried_commits += features == [CARRIED]
            if not features:
                self.without.append(commit)
            for path in self.history.files[commit]:
                self.features[path].update(features)

        self.collecting = {path for path in self.changed if len(self.features[path]) >= COLLECTING_FROM}

        self.newer = commit_of(newer) if newer else ""
        self.conflicts: dict[str, int] = {}  # File of Godot, or ours -> places with a conflict.
        self.both: list[str] = []  # Changed on both sides, merged without a conflict.
        if self.newer:
            self._trial_merge()

    def _trial_merge(self) -> None:
        """Merges in Git's object store only: no checkout, no index, no branch. Needs Git 2.38."""
        fork_point = git("merge-base", self.ours, self.newer).strip()
        old_names: dict[str, str] = {}
        godot_changed = set()
        for line in git("diff", "-M", "--name-status", fork_point, self.newer).splitlines():
            kind, path, *new = line.split("\t")
            godot_changed.add(path)
            if kind.startswith("R"):
                old_names[new[0]] = path

        merged = git(
            "merge-tree", "--write-tree", "-z", "--name-only", "--no-messages", self.ours, self.newer, ok=(0, 1)
        )
        tree, *paths = [part for part in merged.split("\0") if part]
        places: dict[str, int] = {}
        for start in range(0, len(paths), 200):  # A command line on Windows holds about 32,000 characters.
            part = [f":(literal){path}" for path in paths[start : start + 200]]
            found = git("grep", "-I", "-c", "-E", "^<{7,} ", tree, "--", *part, ok=(0, 1))
            for line in found.splitlines():
                path, _, count = line.removeprefix(tree + ":").rpartition(":")
                places[path] = int(count)
        for path in paths:  # A file that is binary, or gone on one side, is a conflict without a place.
            self.conflicts[old_names.get(path, path)] = places.get(path, 0)
        self.both = sorted(path for path in self.changed if path in godot_changed and path not in self.conflicts)

    def label(self, features: set[str]) -> str:
        return " ".join(f"#{f}" if f != CARRIED else f for f in sorted(features, key=by_number)) or "-"

    def file_table(self) -> Table:
        """The files to begin with stand first: most places with a conflict, then most features, then most lines."""
        order = sorted(
            self.changed,
            key=lambda path: (-self.conflicts.get(path, 0), -len(self.features[path]), -sum(self.changed[path]), path),
        )
        rows = []
        for path in order:
            added, removed = self.changed[path]
            merge = "conflict" if path in self.conflicts else "both changed it" if path in self.both else ""
            row = [path, str(added), str(removed), str(len(self.features[path])), self.label(self.features[path])]
            rows.append(row + [str(self.conflicts.get(path, 0)), merge] if self.newer else row)
        head = ["File of Godot", "Added", "Removed", "Count", "Features"]
        return head + ["Places", "Merge"] if self.newer else head, rows

    def feature_table(self) -> Table:
        files = self._files_by_feature(self.changed)
        rows = []
        for feature in sorted(files, key=lambda f: (-len(files[f]), by_number(f))):
            shared: defaultdict[str, int] = defaultdict(int)
            for path in files[feature]:
                for other in self.features[path] - {feature} if path not in self.collecting else ():
                    shared[other] += 1
            partners = sorted(shared, key=lambda f: (-shared[f], by_number(f)))
            shares = " ".join(f"{self.label({other})}({shared[other]})" for other in partners)
            name = self.history.name_of(feature)
            rows.append([self.label({feature}), name, str(len(files[feature])), str(len(shared)), shares or "-"])
        return ["Feature", "Name", "Files", "Others", "Shares files with (how many)"], rows

    def look_again_table(self) -> Table:
        """Without the collecting files: one conflict in the project settings would name 90 features."""
        conflicts = self._files_by_feature(path for path in self.conflicts if path not in self.collecting)
        both = self._files_by_feature(path for path in self.both if path not in self.collecting)
        rows = []
        for feature in sorted(
            conflicts.keys() | both.keys(), key=lambda f: (-len(conflicts[f]), -len(both[f]), by_number(f))
        ):
            name = self.history.name_of(feature)
            files = " ".join(sorted(conflicts[feature])) or "-"
            rows.append([self.label({feature}), name, str(len(conflicts[feature])), str(len(both[feature])), files])
        return ["Feature", "Name", "Conflicts", "Both", "Files with a conflict"], rows

    def _files_by_feature(self, paths: Iterable[str]) -> defaultdict[str, list[str]]:
        files: defaultdict[str, list[str]] = defaultdict(list)
        for path in paths:
            for feature in self.features[path]:
                files[feature].append(path)
        return files

    def summary(self) -> list[str]:
        only_carried = sum(self.features[path] == {CARRIED} for path in self.changed)
        unknown = [path for path in self.changed if not self.features[path]]
        issues = {feature for path in self.changed for feature in self.features[path]} - {CARRIED}
        code = [lines for path, lines in self.changed.items() if re.search(r"\.(cpp|h|hpp|inc|mm|m|c)$", path)]
        lines = [
            f"Ours {self.ours[:10]} on Godot {self.base[:10]}.",
            f"{len(self.changed)} files of Godot changed ({len(self.deleted)} of them deleted), {self.added_files} files added.",
            f"{len(code)} of the changed ones are C++: +{sum(a for a, _ in code)} / -{sum(r for _, r in code)} lines.",
            f"{len(issues)} features or issues changed them; {only_carried} files only by pull requests of Godot we carry.",
            f"{self.commits} commits without the merges: {self.carried_commits} come with the carried pull requests, "
            f"{len(self.without)} of ours have no issue number. Files with only such commits: {len(unknown)}.",
            f"Collecting files, changed by more than {COLLECTING_FROM - 1} features, so they link no features: "
            f"{', '.join(sorted(self.collecting)) or 'none'}.",
        ]
        if self.newer:
            lines += [
                f"Trial merge with Godot {self.newer[:10]}: {len(self.conflicts)} files with a conflict, "
                f"{sum(self.conflicts.values())} places; {len(self.both)} more files changed on both sides merge by themselves.",
            ]
        return lines


def by_number(feature: str) -> tuple[bool, int]:
    return (feature == CARRIED, 0 if feature == CARRIED else int(feature))


def print_table(title: str, table: Table, top: int) -> None:
    head, rows = table
    shown = rows[:top] if top else rows
    print(f"\n{title} ({len(shown)} of {len(rows)})")
    cells = [[cell if len(cell) <= 64 else cell[:61] + "..." for cell in row] for row in [head, *shown]]
    widths = [max(len(row[i]) for row in cells) for i in range(len(head))]
    for row in cells:
        print("  " + "  ".join(cell.ljust(width) for cell, width in zip(row, widths)).rstrip())


def write(path: Path, summary: list[str], tables: list[tuple[str, Table]], files: Table) -> None:
    if path.suffix == ".tsv":
        text = "\n".join("\t".join(row) for row in [files[0], *files[1]]) + "\n"
    else:
        text = "# Map of our changes to Godot\n\n" + "\n".join(f"- {line}" for line in summary) + "\n"
        for title, (head, rows) in tables:
            text += f"\n## {title}\n\n| {' | '.join(head)} |\n|{'---|' * len(head)}\n"
            text += "".join(f"| {' | '.join(cell.replace('|', chr(92) + '|') for cell in row)} |\n" for row in rows)
    path.write_text(text, encoding="utf-8", newline="\n")
    print(f"\nWritten: {path}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--base", default="4.8-stable")
    parser.add_argument("--ours", default="origin/truely-godot-engine")
    parser.add_argument("--godot", default="", metavar="REF")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--top", type=int, default=15)
    args = parser.parse_args()
    if args.out and args.out.suffix not in (".md", ".tsv"):
        parser.error("--out takes a .md or a .tsv file.")
    if isinstance(sys.stdout, io.TextIOWrapper):
        sys.stdout.reconfigure(encoding="utf-8")

    godot_map = GodotMap(args.base, args.ours, args.godot)
    files = godot_map.file_table()
    tables = [("Files of Godot we changed", files), ("Features", godot_map.feature_table())]
    if args.godot:
        tables.append(("Look at again after the merge", godot_map.look_again_table()))
    summary = godot_map.summary()
    print("\n".join(summary))
    for title, table in tables:
        print_table(title, table, args.top)
    if args.out:
        write(args.out, summary, tables, files)


if __name__ == "__main__":
    main()
