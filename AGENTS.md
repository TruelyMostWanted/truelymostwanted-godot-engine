# AGENTS.md

**truelymostwanted-godot-engine** is a fork of [godotengine/godot](https://github.com/godotengine/godot). It builds `truely-godot-engine`: extra native features for resources, paths, packs, servers and settings, usable from GDScript, C# and GDExtension.

**Every task runs through a GitHub issue** in this repository. Plan and decisions stand in the issue, the API and the guide in the wiki.

## Read first

| File | Content |
|---|---|
| [`truely/FEATURE-WORKFLOW.md`](truely/FEATURE-WORKFLOW.md) | Full Agentic: from the approved feature to the merge; branches, Mono build, test project, wiki, CI |
| [`truely/CONVENTIONS.md`](truely/CONVENTIONS.md) | Rules for code (class kinds, names, bindings, docs) and issues (types, forms, labels, titles) |
| [`truely/ARCHITECTURE.md`](truely/ARCHITECTURE.md) | How a feature sits on Godot's architecture; checklist for new features |
| [`truely/PIPELINE-CONVENTIONS.md`](truely/PIPELINE-CONVENTIONS.md) | CI rules MSVC does not check locally; lint `truely/pipeline_lint.py` |
| [`truely/README.md`](truely/README.md) | Branches, remotes, sync with Godot, `build.ps1`, releases |
| [`truely/GODOT-UPDATE.md`](truely/GODOT-UPDATE.md) | Taking a new Godot version: solve its conflicts; the lists per version in [`truely/godot-updates/`](truely/godot-updates/4.9.md) |
| [`GLOSSARY.md`](GLOSSARY.md) | Terms of this fork and a file index by feature area |
| [`BUILDING.md`](BUILDING.md) | Requirements, editor, export templates, troubleshooting |
| [`.agents/project.md`](.agents/project.md) | Working with agents: parameters, board IDs, state; continue with `Mode=Resume` |
| [Wiki](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki) | Feature docs and [How to develop a feature](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/How-To-Develop-A-Feature) |
| [Test project](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine-testing) | One folder per feature, examples in GDScript and C# |
| Milestone of the version | Its goal and its issues: `gh issue list --milestone <version>` |

## Repository

- `master`: pure copy of `upstream/master`, **no own commits**.
- `truely-godot-engine`: default branch, our engine. Feature branches start here, never from another feature branch, named `<issue number, two digits or more>-<type>-<name>`. A task (`CODE`, `ART`, `UI/UX`, `FILES`) is one commit on the feature branch.
- Remotes: `origin` = this fork (push), `upstream` = godotengine/godot (fetch only).
- Godot 4.8 stable, C++17, no exceptions. C#: .NET 11, `Godot.NET.Sdk/4.8.0` from the local NuGet folder.
- Build: `./truely/build.ps1 module_mono_enabled=yes`, then glue and C# packages (`FEATURE-WORKFLOW.md`, section 3). Windows with .NET is the only local build, everything else is built and tested on GitHub Actions.

## Rules for agents

- **Workflow:** Full Agentic for every feature ([wiki](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/Full-Agentic-Development)). The person approves the plan (DOCS and, with a user interface, MOCKUP on `Done`; `Done` on DOCS approves the text of the FEATURE too), the AI plans the tasks, builds, tests, merges and reports. No approval issues, no `PATHS` issues; the tasks are the sub-issues of the FEATURE, their order stands in its table "How do we plan it?".
- **Public:** repository, wiki and test project are public. Never mention private repositories (names, links, paths, class names).
- **Language:** German in the chat. English in the repository, issues, commits, code comments and the wiki.
- **Check first, then build:** what exists and what is missing stands in RESEARCH (comment of the FEATURE), the contract in DOCS, before the plan is approved.
- **Play first:** every edge case of the Acceptance is played. A unit test only for what nobody sees or hears, and for a crash that was found (`CONVENTIONS.md` 1.6).
- **Cross-platform and web:** design for Windows, Linux, macOS, Android, iOS and the web export (single-threaded, files only in `user://` and the PCK, little memory). What cannot work stands in DOCS, in the line "Platforms".
- **Never:** commit on `master`, change `version.py`, push to `upstream`, delete a feature branch. PRs to Godot only on explicit request.
- **Tasks:** the size of the feature decides their number. Up to 250 lines of code, one task does everything (`CONVENTIONS.md` 3.5).
- **Task:** no engine build. The commit on the feature branch needs the pre-commit hook and the trial compile only.
- **Feature:** after its last task it is built once and runs its own few unit tests and its example.
- **Batch:** eight features (`FEATURE_BATCH_SIZE`) share one local build (Windows, .NET). It runs **only the unit tests and examples of these features**, in C++, GDScript and C#, and plays their edge cases. Green: each feature branch goes into `truely-godot-engine` with a merge commit.
- **Development pipeline:** when a build of the stage is due (section Stages of a version) `python truely/dev-pipeline.py --out <folder>` builds and tests all platforms on GitHub Actions and downloads the builds. Only there runs the complete unit suite, always the whole one. Meanwhile the next features go on. A red job is repaired with a small pull request before the next batch, noted as an observation on the pull request of the feature.
- **Release:** the full CI runs on pushes to `truely-godot-engine-releases`.
- **Commits** by an agent end with its `Co-Authored-By:` line. The pre-commit hook (with `truely-pipeline-lint`) must pass. clang-format and lint check each commit, only what it changes, never the whole repository.
- **Comments** in issues and PRs: first person, no prefixes like "(Owner, date)".

## Stages of a version

**Dev** (development): features still come in, everything may go in. **Beta:** feature stop, only repairs and polish. **RC** (release candidate): "this could be the stable one", only fixes for faults that prevent the release. **Stable:** the last RC when nothing serious turns up.

From-to per build, counted in merged pull requests since the build before it:

| Stage | Features | Enhancements | Bugfixes | Not before | Builds per version |
|---|---|---|---|---|---|
| Dev | 0-15 | 0-30 | 0-100 | 8 features or 40 changes are merged | up to 9 |
| Beta 1 | 0-3, only leftovers | 0-15 | 0-100 | all features of the version are merged | 1 |
| Beta 2 and later | 0 | 0-5, only small ones | 0-50 | 10 bugfixes or one serious fault repaired | up to 5, so 6 betas at most |
| RC | 0 | 0 | 0-15 | no serious fault is open | up to 3 |
| Stable | 0 | 0 | 0-3 | the last RC has no serious fault | 1 |

- **Least:** below "Not before" there is no new build, only on the word of the person.
- **Most:** one limit is reached: the build is due, the rest goes into the next one.
- **Highest number:** Dev9, Beta6, RC3, then stable. Only the person can say otherwise.
- **Repair of a red run:** no new number, only the red jobs run again; where that is not possible for a new commit, the whole run.
- **Feature stop:** a feature that is not merged at Beta 1 goes into the next version, only the person can say otherwise.
