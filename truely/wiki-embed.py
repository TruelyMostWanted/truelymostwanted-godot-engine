#!/usr/bin/env python3
"""Embed lines of engine files into wiki pages as code blocks.

GitHub shows code previews of permalinks only in issues, pull requests and
discussions, not in the wiki. This script does the same for wiki pages: a page
contains a marker pair

    <!-- embed: scene/resources/cutscene.h#L40-L87 -->
    <!-- /embed -->

and the script fills the space between the markers with a fenced code block of
those lines and a permalink below it. The path is relative to the repository
root; `#L5` embeds one line, no `#L...` the whole file. Common indentation is
removed and tabs become 4 spaces. Running the script again refreshes every
block, so a page can be moved to a newer commit at any time.

Usage:
    python truely/wiki-embed.py [--commit <sha>] <wiki-folder-or-page.md>...
The default commit is HEAD of this repository. Pages starting with "_" are skipped.
"""

import argparse
import re
import subprocess
import sys
import textwrap
from pathlib import Path

REPO_URL = "https://github.com/TruelyMostWanted/truelymostwanted-godot-engine"
ROOT = Path(__file__).resolve().parent.parent
BLOCK = re.compile(r"<!-- embed: (?P<target>[^\s>]+) -->.*?<!-- /embed -->", re.S)
TARGET = re.compile(r"^(?P<path>[^#]+)(?:#L(?P<start>\d+)(?:-L(?P<end>\d+))?)?$")
LANGUAGES = {
    ".h": "cpp",
    ".hpp": "cpp",
    ".cpp": "cpp",
    ".inc": "cpp",
    ".c": "c",
    ".mm": "objectivec",
    ".py": "python",
    ".cs": "csharp",
    ".gd": "gdscript",
    ".xml": "xml",
    ".json": "json",
    ".ps1": "powershell",
    ".sh": "bash",
    ".yml": "yaml",
    ".yaml": "yaml",
    ".md": "markdown",
    ".svg": "xml",
    ".glsl": "glsl",
    ".toml": "toml",
    ".ini": "ini",
    ".cfg": "ini",
}


def git(*args: str) -> str:
    return subprocess.run(
        ["git", "-C", str(ROOT), *args], capture_output=True, check=True, text=True, encoding="utf-8"
    ).stdout


def render(target: str, commit: str, cache: dict[str, list[str]]) -> str:
    m = TARGET.match(target)
    if not m:
        raise ValueError(f"bad embed target: {target}")
    path = m.group("path")
    if path not in cache:
        cache[path] = git("show", f"{commit}:{path}").split("\n")
    lines = cache[path]
    start = int(m.group("start") or 1)
    end = int(m.group("end") or m.group("start") or len(lines))
    if start < 1 or end > len(lines) or start > end:
        raise ValueError(f"lines out of range: {target} (file has {len(lines)} lines)")
    code = textwrap.dedent("\n".join(lines[start - 1 : end]).expandtabs(4)).rstrip()
    language = LANGUAGES.get(Path(path).suffix.lower(), "")
    anchor = "" if not m.group("start") else f"#L{start}" if start == end else f"#L{start}-L{end}"
    where = f"lines {start}–{end}" if start != end else f"line {start}"
    where = where if m.group("start") else "whole file"
    link = f"{REPO_URL}/blob/{commit}/{path}{anchor}"
    return (
        f"<!-- embed: {target} -->\n```{language}\n{code}\n```\n<sub>[`{path}`, {where}]({link})</sub>\n<!-- /embed -->"
    )


def process(page: Path, commit: str, cache: dict[str, list[str]]) -> bool:
    text = page.read_text(encoding="utf-8")
    new = BLOCK.sub(lambda m: render(m.group("target"), commit, cache), text)
    if new != text:
        page.write_text(new, encoding="utf-8", newline="\n")
        return True
    return False


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--commit", default="HEAD", help="commit to embed from (default: HEAD)")
    parser.add_argument("paths", nargs="+")
    args = parser.parse_args()
    commit = git("rev-parse", args.commit).strip()
    pages: list[Path] = []
    for arg in args.paths:
        p = Path(arg)
        pages += sorted(p.glob("*.md")) if p.is_dir() else [p]
    cache: dict[str, list[str]] = {}
    failed = False
    for page in pages:
        if page.name.startswith("_"):
            continue
        try:
            if process(page, commit, cache):
                print(f"updated: {page}")
        except (ValueError, subprocess.CalledProcessError) as error:
            print(f"error in {page}: {error}", file=sys.stderr)
            failed = True
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
