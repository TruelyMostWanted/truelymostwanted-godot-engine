# Truely Godot Engine

Our own version of the Godot Engine. It stays in sync with [godotengine/godot](https://github.com/godotengine/godot).
Read this file for branches, remotes, the daily commands, syncing with Godot and releases.

## Branches

```
upstream/master
 │
 └─► master                               pure copy of upstream, no own commits
      ├─► 195-feature-opus-audio, …        carried Godot PRs (upstream-prs.tsv), merge-chain.ps1
      ├─► <pr-branch>                      contribution to Godot  ──► PR to godotengine/godot
      └──(merge)──► truely-godot-engine    our own engine: development, no CI, no releases
                      ├─► <nn>-feature-…   feature branches (merge commit, are kept)
                      │                    a task is one commit on it, no branch of its own
                      └──(fast-forward, release.ps1)──► truely-godot-engine-releases
                                                         approved states: CI → builds → release
```

| Branch                | Branches off from     | Merged into                                       |
|-----------------------|-----------------------|---------------------------------------------------|
| `master`              | `upstream/master`     | only fast-forward from upstream                   |
| `truely-godot-engine` | `master`              | – (receives `master`, PR branches and feature branches) |
| PR branch             | `master`              | PR to Godot **and** `truely-godot-engine`         |
| Feature branch        | `truely-godot-engine` | `truely-godot-engine`                             |
| `truely-godot-engine-releases` | `truely-godot-engine` | – (only fast-forward by `release.ps1`; a green CI run publishes) |

- Feature branches start with the number of their issue, at least two digits, e.g. `01-feature-resource-paths-retrieval` (see `CONVENTIONS.md`).
- PR branch names are free. Prefixes like `pr/…` or `feature/…` are optional. Many Git tools show them as folders.
- There is no branch per version: every release is kept by its tag. Only when an old version has to be repaired, a branch such as `0.4.x` is made from the tag of that release, and the patch release (0.4.1) comes from there.

**Why PR branches must branch off `master`:** A PR contains all commits of its branch that are not yet in `upstream/master`. A branch from `truely-godot-engine` would pull all our own features into the PR.

## Remotes

- `origin`: our own fork. Push here.
- `upstream`: godotengine/godot. Fetch only, push is disabled (`DISABLED`).

## Daily commands

```powershell
# Merge upstream and the carried Godot PRs in a fixed order
./truely/merge-chain.ps1 -Check     # check only
./truely/merge-chain.ps1 -Push

# only master and engine (without carried PRs)
./truely/sync-upstream.ps1 -MergeIntoEngine -Push

# Feature only for our own engine
git switch -c mein-feature truely-godot-engine
git push -u origin mein-feature
gh pr create --base truely-godot-engine                         # PR inside the fork

# Contribution to Godot
git switch -c mein-beitrag master
git push -u origin mein-beitrag
gh pr create --repo godotengine/godot --base master             # PR to Godot
git switch truely-godot-engine; git merge mein-beitrag          # use it in our own engine right away

# Build
./truely/build.ps1                            # editor
./truely/build.ps1 -Target template_release   # export template
```

When Godot merges a PR, it reaches our engine through `master` anyway. You can delete the PR branch afterwards.

## Sync to a release tag

When `upstream/master` is already the next dev version (e.g. 4.9-dev while we ship 4.8), do not merge it. Sync to the release tag instead:

```bash
git fetch upstream --tags
git checkout truely-godot-engine   # or the issue branch
git merge --no-ff 4.8-stable       # merge the tag
git checkout master
git merge --ff-only 4.8-stable     # fast-forward master to the tag, no own commits
```

- Set `truely/godot-status.txt` to the new state (`stable`). Never edit `version.py` by hand; it comes with the tag.
- A `stable` build produces the C# packages `4.8.0` (no suffix), so the `.csproj` uses `Godot.NET.Sdk/4.8.0`.
- After every sync, play the change between two skies again in Forward+, Mobile and Compatibility: grey becomes blue over 3 seconds, with no black, doubled or cut sky and no error line. Our `RenderingServer.sky_set_blend()` draws a sky twice with Godot's own sky code. If Godot changes that code, the mix can look wrong with no error, and the unit tests have no renderer.
- After every sync, read the layout of `Node` and `CanvasItem` again, for 64 and 32 bit: `tagged_index` and `open_draw_batches` fill gaps between Godot's fields, and on 32 bit nothing reports a lost gap. `clang++ -fsyntax-only -Xclang -fdump-record-layouts-complete` on a file that includes both headers prints it, with a 32-bit `--target` the second one. Without our fields and with them, `Node` may differ by 8 bytes (the tag mask) and `CanvasItem` by no more than `Node`.
- Conflicts with a new Godot: how to sort and solve them, and the order of the steps, in [`GODOT-UPDATE.md`](GODOT-UPDATE.md); every place of the 4.9-dev1 trial merge in [`godot-updates/4.9.md`](godot-updates/4.9.md).

## Map of our changes to Godot

[`godot_map.py`](godot_map.py) shows which feature changed which file of Godot, which features share a file, and what to look at again after a merge with a new Godot (#3199). It takes some seconds, reads only the local history and needs no checkout.

```powershell
python truely/godot_map.py                          # files and features, 15 rows per table (--top 0: all)
python truely/godot_map.py --godot upstream/master  # also a trial merge with this Godot, it changes no file and no branch
python truely/godot_map.py --out ../map.md          # everything into a file: .md all tables, .tsv only the files
```

- Run `git fetch` before. After a sync to a new Godot name its tag: `--base 4.9-stable`.
- **Feature of a commit:** the number at the end of its subject when that issue had a branch, else the branch it was merged from, else the number itself. So a few old numbers are tasks or pull requests. Commits of carried Godot PRs show as `carried`.
- **Collecting files** (registrations, `ProjectSettings.xml`, `main.cpp`): more than 20 features changed them. They are listed, but they do not link features. Look at a conflict there by hand.
- **Look at again:** features with a conflict in one of their files first, then those with a file that both sides changed and that merges by itself.

**What the map cannot see:**

- Two features can need each other without sharing a file of Godot: one calls the other, or both share only a file of ours.
- It knows files, not lines. A feature stands at a file with a conflict even when its own lines are not in it, or are gone again.
- A change that breaks without a conflict, such as a control of Godot that behaves differently now: [What no conflict shows](GODOT-UPDATE.md#what-no-conflict-shows).

## Carried Godot PRs

Open Godot PRs that our engine contains before Godot merges them are listed in [`upstream-prs.tsv`](upstream-prs.tsv) (branch, PR number, issue). `merge-chain.ps1` does this in order:

1. `fetch` from `origin` and `upstream`.
2. `master` ← `upstream/master` (fast-forward only).
3. `truely-godot-engine` ← `master`.
4. For each row of the list: branch ← `refs/pull/<pr>/head` (fast-forward; if the PR was rebased, a merge commit, never `--force`), then `truely-godot-engine` ← branch.
5. With `-Push`: everything to `origin`.

- On a conflict the script stops. Resolve it, commit, start again (finished steps do nothing).
- A PR that builds on another one comes after it in the list.
- When Godot has merged a PR, remove its row. `master` then brings it in.

## Releases

Development and publishing are separate:

- `truely-godot-engine` is the development state: merges, checked locally with the Windows .NET build, then with the development pipeline. **No** releases.
- `truely-godot-engine-releases` holds only approved states.

```powershell
./truely/release.ps1                  # release the tip of origin/truely-godot-engine
./truely/release.ps1 -Commit 3acb141  # release a specific commit that was tested green
```

### Development pipeline

```powershell
python truely/dev-pipeline.py --dry-run                      # name of the next run, starts nothing
python truely/dev-pipeline.py --out ../../truely-dev-builds  # start, wait, download (folder outside of every repository)
```

- One run of `runner.yml` when a build of the stage is due ([`AGENTS.md`](../AGENTS.md), Stages of a version), with the input `development` (#895). It never starts a release and makes no tag.
- **Name:** `Truely0.4.0-Dev1 (#123 #193)`. The artifacts and the folder of the download start with `Truely0.4.0-Dev1`.
- **To download, kept for 5 days:** editor with .NET for Windows, Linux and macOS, .NET templates for Windows (debug and release), Web template with and without threads. The Android and iOS builds are on the page of the run.
- **Without a runner:** GitHub cancels a macOS or iOS job that waits 15 minutes. The script says `NOT TESTED`, the run can still be green, and the next run tries it again.
- **Not in it:** the standard Windows editor and template (the .NET ones build the same files and more), clang-cl, the Linux .NET templates. The full CI before a release builds them.
- **C# projects** need the packages of the downloaded editor: `GodotSharp/Tools/nupkgs` next to the editor is the NuGet source.
- Linux and macOS: run `chmod +x` on the editor after the download, artifacts lose that bit.

### How a release happens

- The script moves the release branch to the commit by fast-forward.
- The push starts the full CI on `truely-godot-engine-releases`.
- Stages of that run (`runner.yml`, #805): *Static checks* (prek hooks, gitleaks over the pushed commits) -> *Syntax check* (four parallel jobs, 1-3 min: the changed C++ files with `-fsyntax-only` and the CI flags, GCC and Clang, editor and Linux minimal template; `truely/ci_syntax_check.py`) -> the 20 builds. A build error that GCC or Clang finds in a changed file stops the run after minutes, not after 20-40 minutes.
- Pre-release subset: *Actions -> GHA -> Run workflow* with `pre-release` (or `gh workflow run runner.yml --ref <branch> -f pre-release=true`, also on a feature or batch branch). It runs the stages above and only these builds: Linux minimal template, ThreadSanitizer (tests in two parts), clang ASAN+UBSAN, GCC doubles with sanitizers, Windows Template w/ GCC. Its name is `Truely<version>-PreRelease (...)`. `truely_release.yml` releases only after a run named `Truely<version>-FullCI (...)`. The jobs come from `.github/matrix/*.yml` (`pre-release: true`).
- When the CI is green, the workflow [`truely_release.yml`](../.github/workflows/truely_release.yml) (`workflow_run`) starts and builds exactly this commit (`head_sha`).
- It releases only if files other than `*.md` and `.agents/` changed since the last release tag (`truely-<truely>-*`, older `truely-v*` and `truely-godot*`). `doc/classes/` counts.
- By hand: *Actions → 📦 Truely Release → Run workflow* (option `draft` for a draft). This always releases.
- A commit from before #2680 runs as `🔗 GHA` and releases nothing: start *Truely Release* by hand.

### Release notes

[`release-notes.sh`](../.github/truely/release-notes.sh) writes them from the Git history.

- **Commits:** first-parent commits since the last release tag (without a tag: the last 50), without `[skip ci]` commits. Merge commits count only for issues: a subject that ends with `(#N)` and does not start with "Merge", or the default merge subject of a `<N>-<kind>-<name>` branch (feature, enhancement, performance, optimize, refactor, bugfix, bug). Syncs with Godot and branch updates stay out.
- **Issue lookup:** the issue number `(#N)` at the end of the subject line is looked up with `gh`. A pull request leads to the issue of its branch.
- **Grouping:** by topic, in the order of Godot's interactive changelog (2D, 3D, Animation, Audio, ..., Core, Editor, ..., XR). Inside a topic the order is Feature (`type: feature`), Enhancement (`type: enhancement`, `type: refactor`), Performance (`type: performance`), Bugfix (`type: bugfix`). A `task: bugfix` appears only when its feature is not new in the same release.
- **Topic of an issue:** its row in [`changelog-categories.tsv`](../.github/truely/changelog-categories.tsv) (an issue number overrides), else the first label row it matches, else "Core". The category `-` leaves an issue out. Every other `task: ...` and `plan: concept` appear only with an override there.
- **Head:** [`release-head.md`](release-head.md) (intro, banner, highlights of the version in work) stands on top; `<!-- stage -->` in it becomes "This is Beta 2." or "This is RC 1.", by the tag. Its first line `<!-- version: 0.4.0 -->` must match `version.txt`, so write it anew for each version; without it the notes come without a head, with a warning, and the version facts on top.
- **Facts:** the Truely version (e.g. "Truely v0.1.0 → v0.2.0", from `truely/version.txt`; under "## Version" below "Godot base" when there is a head), a link to the wiki, the Godot base (e.g. "Godot 4.8 beta4 → beta5", from `version.py` and `godot-status.txt`), the carried Godot PRs from [`upstream-prs.tsv`](upstream-prs.tsv), install notes and the link to the full diff.
- **Test locally** (Git Bash, `gh` logged in): `bash .github/truely/release-notes.sh HEAD <tag> 4.8.beta5 [<previous-tag>]`.

### Pre-release and latest

- If the status is not `stable`, the release is created as a pre-release and is not "Latest".
- Only `stable` becomes "Latest".
- **Beta and RC of our version:** `gh workflow run truely_release.yml --ref truely-godot-engine -f stage=Beta1 -f name=Beta1`. Always a pre-release, never "Latest", tag `truely-0.4.0-beta1-godot4.8`, files `Truely0.4.0-Beta1-Godot4.8_a1b2c3d_...`. Its notes start at the tag before it, those of the stable release at the last stable one. Without a macOS runner publish it with `truely_release_update.yml` and the ID of the run.

### Contents and names

- **Contents:** editors (standard and Mono) for Windows, Linux and macOS (universal, with `lipo`), a web editor and Android editor, and export templates (`.tpz` with `templates/version.txt`) for Windows, Linux, macOS and web, with and without threads. Built with `production=yes`, without SCons cache.
- **Names (since #760):** `Truely<Truely>-Godot<Godot>-<Status>_<Hash>_<platform>-<arch>[_dotnet]`. Order: our own version, Godot base (Godot's short form `4.8`, `4.8.1`), Godot status as Godot writes it (`RC3`, `Beta5`, `Dev1`; none for stable), commit, platform.
- **Examples:**
  - `Truely0.3.1-Godot4.8-RC3_a1b2c3d_windows-x86_64.zip`
  - `Truely0.3.1-Godot4.8-RC3_a1b2c3d_windows-x86_64_dotnet.zip`
  - `Truely0.3.1-Godot4.8-RC3_a1b2c3d_export-templates.tpz`
  - `Truely0.3.1-Godot4.8-RC3_a1b2c3d_export-templates_dotnet.tpz`
- **"dotnet" instead of "mono" (#337):** in all our own names. The engine binaries keep Godot's `.mono`.
- **Tag and title:** tag `truely-0.3.1-godot4.8-rc3` (lower case, without hash, points to the commit), title "Truely 0.3.1 (Godot 4.8 RC3, a1b2c3d)"; stable: `Truely0.4.0-Godot4.8_a1b2c3d…`, tag `truely-0.4.0-godot4.8`.
- **Older releases** keep their names (`Truely-v0.2.2_Godot4.8-rc1_…`, tag `truely-v…`; `Truely_Godot…`, tag `truely-godot…`); all three tag forms are found.

### Truely version

The engine shows its version like Godot does, with the stage and the commit: `Truely0.4.0-Dev4 (Godot 4.8.0-stable-dotnet) [837078339]`. Without .NET there is no `-dotnet`, without git no commit.

| Stage | Shown | Set by |
|---|---|---|
| Development | `Truely0.4.0-Dev4` | the name of the development run |
| Beta | `Truely0.4.0-Beta1` | input `stage` of `truely_release.yml` |
| Release candidate | `Truely0.4.0-RC1` | input `stage` of `truely_release.yml` |
| Stable (release) | `Truely0.4.0-Stable` | `truely_release.yml` |
| Local build | `Truely0.4.0-Dev11` | `build.ps1`: the newest development, beta or RC run of the version, or `-Stage` |
| None: any other run, no answer of GitHub | `Truely0.4.0` | |

The stage reaches the build as `TRUELY_STAGE`. SCons stops on an unknown value. The commit in the name tells a local build from the one of the pipeline.

- **File:** [`version.txt`](version.txt), SemVer `MAJOR.MINOR.PATCH`, start `0.1.0`. Raise it with `python truely/pipeline_lint.py --set-version <x.y.z>`, which also writes the names of the CI runs.
- **MINOR** for new features. **PATCH** only for bug fixes. **MAJOR** when the Godot base moves to a new major/minor (4.8 → 4.9) or for incompatible API changes.
- **Raised once per release,** when the first change after a release is merged (rule in `FEATURE-WORKFLOW.md`, 2.5). If the tag already exists on another commit, `release.ps1` and the workflow stop with "Raise truely/version.txt".
- **In the build:** it reads the file into `core/truely_version.gen.h` and the stage into `core/truely_version_stage.gen.h` (`core/truely_version_builders.py`). `truely_version_label()` puts the parts together.
- **In the engine:** `Engine.get_version_info()` (`truely_major`, `truely_minor`, `truely_patch`, `truely_hex`, `truely_version`), the editor (About dialog, bottom bar, project manager, window title, Output panel, Copy System Info), crash reports, the startup line and `--truely-version`.
- `--version` stays Godot's one-line output, because tools parse it. Scripts find the complete version in the first line of `--headless --quit`.

### Godot base status

- **File:** [`godot-status.txt`](godot-status.txt) (e.g. `beta5`). `build.ps1` uses it when `-Status` is missing; the workflow always uses it.
- **After a sync** that moves Godot to a new state (`beta6`, `rc1`, `stable`), update the file. `merge-chain.ps1` reminds you at the end.
- **Version string:** `4.8.beta5.truely.<hash>` (Mono: `4.8.beta5.mono.truely.<hash>`).

### Platform notes

- **Self-contained:** each editor zip contains a folder with the editor and `._sc_`. Settings and export templates stay in that folder, so Truely and the official Godot of the same version do not overwrite each other's templates.
- **macOS:** unsigned (ad-hoc signature only). First start: right-click → Open. For self-contained mode run `xattr -dr com.apple.quarantine <folder>` once.

### Packing

- **Locally:** `./truely/pack-release.ps1` packs the Windows builds from `bin/` with the same names to `P:/Projects/GitHub/truely-releases/<name>/` (parameter `-OutDir`).
  - The name comes from `<exe> --truely-version` and `<exe> --version`. Builds from before #265 abort; to test, use `-TruelyVersion 0.1.0 -Version 4.8.beta5.truely.<hash>`.
  - **Local packs contain Windows templates only.**
  - Build with `production=yes` first. For Mono, run glue and `build_assemblies.py` afterwards (`FEATURE-WORKFLOW.md`, section 3).
  - After a status change, build without SCons cache (`$env:TRUELY_SCONS_CACHE = ''`), otherwise old version strings end up in the build.
- **In the workflow:** [`package-release.sh`](../.github/truely/package-release.sh) assembles the artifacts of the build jobs into zips and `.tpz` files.

## Glossary

[`GLOSSARY.md`](../GLOSSARY.md) explains the terms of this fork and maps features to their files (file index). New public terms get an entry there.

## Important

- **PRs on GitHub:** before you submit, check the *base repository*: `TruelyMostWanted/truelymostwanted-godot-engine` for internal PRs, `godotengine/godot` only for contributions. `gh` is set to the fork with `gh repo set-default`.
- **Keep PR branches current:** on conflicts with Godot, rebase the PR branch on `upstream/master` (`git rebase upstream/master`), then `git push --force-with-lease`.
- **Shared SCons cache:** if `TRUELY_SCONS_CACHE` is set (once per machine: `setx TRUELY_SCONS_CACHE P:\scons-cache`), `build.ps1` adds `cache_path=<folder>` and `cache_limit=40` (GiB, change with `TRUELY_SCONS_CACHE_LIMIT`). All work trees, including the agents' Git worktrees, then share the same object files and build only what changed.
- **Version identifier:** `build.ps1` sets `BUILD_NAME` and `GODOT_VERSION_STATUS` (from `-Status` or `godot-status.txt`) through environment variables. The Truely version comes from `version.txt`. `version.py` stays unchanged so a sync causes no conflicts.
- **Conflicts when syncing:** `git rerere` is active. A conflict you resolved once is resolved the same way automatically on the next merge.
