#!/usr/bin/env bash
# Writes the Markdown release notes of .github/workflows/truely_release.yml to stdout.
#
# Usage: .github/truely/release-notes.sh <sha> <tag> <config> [<previous-tag>]
#   sha           the commit the release is built from
#   tag           the new release tag, e.g. truely-0.3.1-godot4.8-rc3
#   config        the Godot base, e.g. 4.8.beta5
#   previous-tag  optional, overrides the search for the previous release (any revision works)
#
# Needs git (full history with tags) and gh (GH_TOKEN or GITHUB_TOKEN in CI). The repository comes
# from GITHUB_REPOSITORY, else from the origin remote.
#
# NO_DOTNET_WEB=1: a commit from before #3234, C# has no Web export there (see package-release.sh).
#
# The Truely version comes from truely/version.txt at <sha> (and at the previous release).
#
# Head: truely/release-head.md of the checkout (intro, banner, highlights) goes in front, and the
# version facts follow "Godot base" under "## Version". Its first line names its version,
# "<!-- version: 0.4.0 -->"; "<!-- stage -->" becomes "This is Beta 2." or "This is RC 1.", by the tag.
# Without the file, or with one of another version, the version facts stand on top, with a warning.
#
# Changes: the first-parent commits since the previous release tag, truely-<truely>-*, truely-v* or the older
# truely-godot* (without one: the last
# 50), "[skip ci]" commits left out. Of the merge commits only those of an issue count: a subject that
# ends with "(#N)" and does not start with "Merge ", or the default merge subject of a
# "<N>-<kind>-<name>" branch of this repository (kinds: ISSUE_BRANCH). The issue number "(#N)" at the
# end of each subject is looked up with gh (a pull request leads to the issue of its branch) and
# grouped by category (Godot's topic groups) and type (Feature, Enhancement, Performance, Bugfix)
# with the rules of .github/truely/changelog-categories.tsv.
set -euo pipefail

SHA="$(git rev-parse "$1^{commit}")"
TAG="$2"
CONFIG="$3"

REPO="${GITHUB_REPOSITORY:-}"
if [ -z "$REPO" ]; then
	REPO="$(git remote get-url origin | sed -E 's#^.*github\.com[:/]##; s#\.git$##')"
fi
URL="https://github.com/$REPO"

# Previous release: the newest release tag (truely-[0-9]*, truely-v*, before #265 truely-godot*) reachable from SHA
# that does not point at SHA itself.
STAGE_TAG='^truely-[0-9.]+-(beta|rc)[0-9]+-godot'
PREV="${4:-}"
[ -n "$PREV" ] || while read -r t; do
	[ -n "$t" ] || continue
	# The notes of a stable release tell everything since the last stable one, not since its own betas.
	if [[ "$t" =~ $STAGE_TAG && ! "$TAG" =~ $STAGE_TAG ]]; then continue; fi
	if [ "$(git rev-parse "$t^{commit}")" != "$SHA" ]; then
		PREV="$t"
		break
	fi
done < <(git tag --merged "$SHA" --sort=-committerdate --list 'truely-[0-9]*' 'truely-v*' 'truely-godot*')

if [ -n "$PREV" ]; then
	RANGE=("$PREV..$SHA")
else
	RANGE=(-n 50 "$SHA")
fi

declare -A seen=()
order=()
others=()
# Default merge subjects of the branch of an issue (by gh or GitHub, or a local merge into the engine branch).
ISSUE_BRANCH='0*([0-9]+)-(feature|enhancement|performance|optimize|refactor|bugfix|bug)-'
MERGED_PR="^Merge pull request #[0-9]+ from ${REPO%%/*}/$ISSUE_BRANCH"
MERGED_LOCAL="^Merge (branch ')?$ISSUE_BRANCH[^ ]+ into truely-godot-engine"
while IFS=$'\t' read -r parents subject; do
	case "$subject" in *"[skip ci]"*) continue ;; esac
	# A merge commit has two parents. Syncs with Godot, release branch merges and branch updates stay out.
	if [[ "$parents" == *" "* ]]; then
		if [[ "$subject" =~ $MERGED_PR ]]; then
			subject="Issue merge (#${BASH_REMATCH[1]})"
		elif [[ "$subject" =~ $MERGED_LOCAL ]]; then
			subject="Issue merge (#${BASH_REMATCH[2]})"
		elif [[ "$subject" == "Merge "* || ! "$subject" =~ \(#[0-9]+\)$ ]]; then
			continue
		fi
	fi
	if [[ "$subject" =~ \(#([0-9]+)\)( \(#([0-9]+)\))?$ ]]; then
		for n in "${BASH_REMATCH[1]}" "${BASH_REMATCH[3]}"; do
			[ -n "$n" ] || continue
			if [ -z "${seen[$n]:-}" ]; then
				seen[$n]=1
				order+=("$n")
			fi
		done
	elif [ -n "$PREV" ]; then
		others+=("$subject")
	fi
done < <(git log --first-parent --reverse --format='%p%x09%s' "${RANGE[@]}")

# Category of an issue: its row in changelog-categories.tsv (issue number), else the first label row
# it carries, else Core. "-" leaves the issue out. See that file for the rules.
MAP="$(git show "$SHA:.github/truely/changelog-categories.tsv" 2>/dev/null || true)"
declare -A cat_of_issue=() cat_of_label=()
label_order=()
while IFS=$'	' read -r key cat; do
	case "$key" in '' | '#'*) continue ;; esac
	if [[ "$key" =~ ^[0-9]+$ ]]; then
		cat_of_issue[$key]="$cat"
	else
		cat_of_label[$key]="$cat"
		label_order+=("$key")
	fi
done <<<"$MAP"

# Godot's order of topic groups (interactive changelog), then these types inside each.
CATEGORIES=(2D 3D Animation Audio Buildsystem "C#" Core Editor Export GDExtension GDScript GUI Import Input Navigation Network Physics Platforms Rendering Shaders Tests Thirdparty XR)
TYPES=(Feature Enhancement Performance Bugfix)
declare -A lines=()
# Titles of issues: the symbols of the forms in .github/ISSUE_TEMPLATE, and the type words of older titles.
TITLE_SYMBOLS='⏱|🧩|📐|✨|📈|❌|♻|⚡|✏|🖼|📄|✅|🧠|✒|💡|🔢|🤝|💻|🧱|🎨|🔊|📦|☑|🔍|🎮|🎯'
VARIATION=$'\xef\xb8\x8f' # U+FE0F, the invisible sign behind some symbols
TITLE_TYPES='APPROVE FEATURE|APPROVE TASKS|ART|ASSET|AUDIO|BRAINSTORM|BUGFIX|CODE|CONCEPT|CONTRACT|DATAMODEL|DOCS|ENHANCEMENT|EPIC|ERROR|FEATURE|FILES|FINALIZE|ITERATE|MOCKUP|OPTIMIZE|PERFORMANCE|PLAYTEST|PROOF|REFACTOR|REQUIREMENTS|RESEARCH|REVIEW CODE|REVIEW FEATURE|REVIEW|SPECS|TESTS|TRACKER|UI/UX|UI|UNIT-TESTS|UXREVIEW'
# First every issue is read, then the lines are written: a bugfix task needs to know whether its feature is new here.
declare -A info=()
issues=()
read_issue() {
	# Fails for a number that is no issue of this repository (from merged upstream history).
	gh api "repos/$REPO/issues/$1" --jq '[(if .pull_request then "pr" else "issue" end), .title, .html_url, "," + ([.labels[].name] | join(",")), ((.parent_issue_url // "none") | split("/") | last)] | @tsv' 2>/dev/null
}
for n in "${order[@]}"; do
	row="$(read_issue "$n")" || continue
	if [[ "$row" == pr* ]]; then
		# A squash merge names its pull request after the issue, a merge may name only the pull request:
		# the branch says which issue it belongs to.
		branch="$(gh api "repos/$REPO/pulls/$n" --jq .head.ref 2>/dev/null)" || continue
		[[ "$branch" =~ ^$ISSUE_BRANCH ]] || continue
		n="${BASH_REMATCH[1]}"
		[ -z "${seen[$n]:-}" ] || continue
		seen[$n]=1
		row="$(read_issue "$n")" || continue
	fi
	issues+=("$n")
	info[$n]="$row"
done
for n in "${issues[@]+"${issues[@]}"}"; do
	IFS=$'	' read -r _ title link labels parent <<<"${info[$n]}"
	# Drop the start of the title: its symbol ("✨ "), in older ones the type and its symbol
	# ("FEATURE 📦 ") or "[Feature] ". LC_ALL=C makes every byte of a symbol a non-letter.
	title="$(LC_ALL=C sed -E "s#^(($TITLE_SYMBOLS)($VARIATION)?|($TITLE_TYPES) [^ a-zA-Z0-9]+) +##; s/^\[[^]]*\] *//" <<<"$title")"
	cat="${cat_of_issue[$n]:-}"
	if [ -z "$cat" ]; then
		for l in "${label_order[@]+"${label_order[@]}"}"; do
			case ",$labels," in *",$l,"*) cat="${cat_of_label[$l]}"; break ;; esac
		done
	fi
	[ -n "$cat" ] || cat="Core"
	[ "$cat" != "-" ] || continue
	case ",$labels," in
		*",type: feature,"*) type="Feature" ;;
		*",type: enhancement,"* | *",type: refactor,"*) type="Enhancement" ;;
		*",type: performance,"*) type="Performance" ;;
		*",type: bugfix,"*) type="Bugfix" ;;
		# A mistake of a feature that is new in this release was never released: no line.
		*",task: bugfix,"*) [ -z "${seen[$parent]:-}" ] || continue; type="Bugfix" ;;
		*",task: "* | *",plan: concept,"*) [ -n "${cat_of_issue[$n]:-}" ] || continue; type="Enhancement" ;;
		*) continue ;;
	esac
	lines["$cat|$type"]+="- $type: $title ([#$n]($link))"$'
'
done

section() {
	local heading="$1"
	shift
	[ "$#" -gt 0 ] || return 0
	printf '### %s\n\n' "$heading"
	printf '%s\n' "$@"
	printf '\n'
}

# Godot base: number and status at SHA and at the previous release.
base_of() {
	local rev="$1" major minor patch status
	major="$(git show "$rev:version.py" | sed -nE 's/^major = ([0-9]+).*/\1/p')"
	minor="$(git show "$rev:version.py" | sed -nE 's/^minor = ([0-9]+).*/\1/p')"
	patch="$(git show "$rev:version.py" | sed -nE 's/^patch = ([0-9]+).*/\1/p')"
	status="$(git show "$rev:truely/godot-status.txt" 2>/dev/null | tr -d '[:space:]' || true)"
	[ -n "$status" ] || status="$(git show "$rev:version.py" | sed -nE 's/^status = "([^"]*)".*/\1/p')"
	if [ "${patch:-0}" != "0" ]; then
		printf '%s.%s.%s %s' "$major" "$minor" "$patch" "$status"
	else
		printf '%s.%s %s' "$major" "$minor" "$status"
	fi
}

# Truely version (truely/version.txt) at a revision; empty before #265.
truely_of() {
	git show "$1:truely/version.txt" 2>/dev/null | tr -d '[:space:]' || true
}

NOW="$(base_of "$SHA")"
HASH="${SHA:0:9}"
TRUELY="$(truely_of "$SHA")"

version_facts() {
if [ -n "$TRUELY" ]; then
	printf '**Truely v%s**, based on Godot %s, at commit [`%s`](%s/commit/%s).\n' "$TRUELY" "$NOW" "${SHA:0:7}" "$URL" "$SHA"
	if [ -n "$PREV" ]; then
		BEFORE_TRUELY="$(truely_of "$PREV")"
		if [ -n "$BEFORE_TRUELY" ] && [ "$BEFORE_TRUELY" != "$TRUELY" ]; then
			printf 'Truely v%s → v%s.\n' "$BEFORE_TRUELY" "$TRUELY"
		fi
	fi
	printf 'In the engine: `Engine.get_version_info()["truely_version"]`, `--truely-version`.\n'
else
	printf 'Truely Godot Engine at commit [`%s`](%s/commit/%s), based on Godot %s.\n' "${SHA:0:7}" "$URL" "$SHA" "$NOW"
fi
printf 'Version string: `%s.truely.%s` (.NET: `%s.mono.truely.%s`, Godot naming for the .NET build).\n\n' "$CONFIG" "$HASH" "$CONFIG" "$HASH"
}

# The head of the version in work (see the top of this file).
HEAD_FILE="$(git rev-parse --show-toplevel)/truely/release-head.md"
head_version=""
if [ -f "$HEAD_FILE" ]; then
	head_version="$(sed -nE '1s/^<!-- version: ([0-9.]+) -->\r?$/\1/p' "$HEAD_FILE")"
fi
if [ -n "$TRUELY" ] && [ "$head_version" = "$TRUELY" ]; then
	WITH_HEAD=1
	stage=""
	if [[ "$TAG" =~ -(beta|rc)([0-9]+)-godot ]]; then
		word=Beta
		[ "${BASH_REMATCH[1]}" = "beta" ] || word=RC
		stage="This is $word ${BASH_REMATCH[2]}. "
	fi
	sed -e '1d' -e 's/\r$//' -e "s/<!-- stage -->/$stage/" "$HEAD_FILE"
	printf '\n'
else
	WITH_HEAD=""
	echo "release-notes.sh: warning: no truely/release-head.md for Truely ${TRUELY:-?}, notes without head." >&2
	version_facts
fi

printf '## Changes\n\n'
if [ -n "$PREV" ]; then
	printf 'Since [%s](%s/releases/tag/%s).\n\n' "$PREV" "$URL" "$PREV"
else
	printf 'First release: changes of the last 50 commits.\n\n'
fi
for c in "${CATEGORIES[@]}"; do
	body=""
	for t in "${TYPES[@]}"; do body+="${lines["$c|$t"]:-}"; done
	[ -n "$body" ] || continue
	printf '### %s

%s
' "$c" "$body"
done
if [ "${#others[@]}" -gt 0 ]; then
	others_lines=()
	for s in "${others[@]}"; do others_lines+=("- $s"); done
	section "Other commits" "${others_lines[@]}"
fi
printf 'How to use the features from GDScript, C# and GDExtension: [wiki](%s/wiki).\n\n' "$URL"

printf '## Godot base\n\n'
if [ -n "$PREV" ]; then
	BEFORE="$(base_of "$PREV")"
	if [ "$BEFORE" != "$NOW" ]; then
		if [ "${BEFORE%% *}" = "${NOW%% *}" ]; then
			printf 'Godot %s → %s.\n\n' "$BEFORE" "${NOW#* }"
		else
			printf 'Godot %s → %s.\n\n' "$BEFORE" "$NOW"
		fi
	else
		printf 'Godot %s (unchanged).\n\n' "$NOW"
	fi
else
	printf 'Godot %s.\n\n' "$NOW"
fi
carried=()
while IFS=$'\t' read -r branch pr issue title; do
	case "$branch" in '' | '#'*) continue ;; esac
	carried+=("- $title: [godotengine/godot#$pr](https://github.com/godotengine/godot/pull/$pr) ([#$issue]($URL/issues/$issue))")
done < <(git show "$SHA:truely/upstream-prs.tsv" 2>/dev/null || true)
if [ "${#carried[@]}" -gt 0 ]; then
	printf 'Godot pull requests included before Godot merges them:\n\n'
	printf '%s\n' "${carried[@]}"
	printf '\n'
fi

if [ -n "$WITH_HEAD" ]; then
	printf '## Version\n\n'
	version_facts
fi

DOTNET_TEMPLATES="the same, and Web for C# games (experimental)"
DOTNET_WEB="The Web export of C# games is experimental and needs .NET 12 (alpha), which the editor can install."
if [ -n "${NO_DOTNET_WEB:-}" ]; then
	DOTNET_TEMPLATES="the same without Web"
	DOTNET_WEB="The Web export has no C# support."
fi

cat <<EOF
## Downloads

The same set of files as a Godot release. \`*\` stands for the release name (\`Truely<truely>-Godot<godot>-<Status>_<hash>\`); the .NET (C#) files end in \`_dotnet\`.

| Platform | Editor | Editor, .NET |
|---|---|---|
| Windows x86_64, x86_32, arm64 | \`*_windows-x86_64.zip\`, \`*_windows-x86_32.zip\`, \`*_windows-arm64.zip\` | \`*_windows-<arch>_dotnet.zip\` |
| Linux x86_64, x86_32, arm64, arm32 | \`*_linux-x86_64.zip\`, \`*_linux-x86_32.zip\`, \`*_linux-arm64.zip\`, \`*_linux-arm32.zip\` | \`*_linux-<arch>_dotnet.zip\` |
| macOS (Intel and Apple Silicon) | \`*_macos-universal.zip\` | \`*_macos-universal_dotnet.zip\` |
| Android, Horizon OS, PICO OS | \`*_android-editor.apk\`, \`*_android-editor-horizonos.apk\`, \`*_android-editor-picoos.apk\` | – |
| Web | \`*_web-editor.zip\` | – |
| **Export templates** | \`*_export-templates.tpz\`: Windows and Linux (all architectures), macOS, Android (APKs and \`android_source.zip\`), iOS, Web (with and without threads and GDExtension) | \`*_export-templates_dotnet.tpz\`: $DOTNET_TEMPLATES |
| **Checksums** | \`SHA512-SUMS.txt\` (\`sha512sum -c SHA512-SUMS.txt\`) | |

## Install

- **Desktop editors:** unzip and keep the folder together.
- **Self-contained:** every desktop editor folder contains a \`._sc_\` file. Settings, caches and export templates stay in that folder, so this build and the official Godot of the same version never overwrite each other's templates.
- **Export templates:** in the editor: Editor → Manage Export Templates → Install from File, then pick the \`.tpz\` of the same variant as the editor.
- **Unsigned:** no file is signed for a store. macOS: first start with right-click Godot.app → Open; for the self-contained mode, run \`xattr -dr com.apple.quarantine <folder>\` once, otherwise macOS starts the app from a random path and does not find \`._sc_\`. Android: the editor APKs carry a debug key; allow installing from unknown sources. iOS: sign the exported Xcode project with your own team.
- **.NET (C#):** needs the .NET SDK 10 or newer. The editor brings its own Godot NuGet packages (\`GodotSharp/Tools/nupkgs\`). $DOTNET_WEB

EOF
if [ -n "$PREV" ]; then
	printf '**Full diff:** [%s...%s](%s/compare/%s...%s)\n' "$PREV" "$TAG" "$URL" "$PREV" "$TAG"
else
	printf '**Full history:** [%s](%s/commits/%s)\n' "$TAG" "$URL" "$TAG"
fi
