# AGENTS.md

**truelymostwanted-godot-engine** is a fork of [godotengine/godot](https://github.com/godotengine/godot). It builds `truely-godot-engine`: extra native features for resources, paths, packs, servers and settings, usable from GDScript, C# and GDExtension.

**Every task runs through a GitHub issue** in this repository. Plan in the chat, document in the issue and the wiki.

## Read first

| File | Content |
|---|---|
| [`truely/FEATURE-WORKFLOW.md`](truely/FEATURE-WORKFLOW.md) | Steps per issue: branch, commits, Mono build, test project, wiki, CI, merge |
| [`truely/CONVENTIONS.md`](truely/CONVENTIONS.md) | Rules for code (class kinds, names, bindings, docs) and issues (templates, labels, five acceptance checks) |
| [`truely/ARCHITECTURE.md`](truely/ARCHITECTURE.md) | How a feature sits on Godot's architecture; checklist for new features |
| [`truely/PIPELINE-CONVENTIONS.md`](truely/PIPELINE-CONVENTIONS.md) | CI rules MSVC does not check locally; lint `truely/pipeline_lint.py` |
| [`truely/README.md`](truely/README.md) | Branches, remotes, sync with Godot, `build.ps1`, releases |
| [`GLOSSARY.md`](GLOSSARY.md) | Terms of this fork and a file index by feature area |
| [`BUILDING.md`](BUILDING.md) | Requirements, editor, export templates, troubleshooting |
| [`.agents/project.md`](.agents/project.md) | Working with agents: parameters, board IDs, state; continue with `Mode=Resume` |
| [Wiki](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki) | Feature docs and [How to develop a feature](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/How-To-Develop-A-Feature) |
| [Test project](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine-testing) | One folder per feature, checks in GDScript and C# |
| Tracker issue | Order of the running issues: `gh issue list --label "flag: tracker"` |

## Repository

- `master`: pure copy of `upstream/master`, **no own commits**.
- `truely-godot-engine`: default branch, our engine. Feature branches start here, named `<issue number, two digits or more>-<type>-<name>`. A feature with tasks: every task (`CODE`, `ART`, `UI/UX`, `FILES`) has a branch from the feature branch and is squashed into it, the finished feature goes in with a merge commit.
- Remotes: `origin` = this fork (push), `upstream` = godotengine/godot (fetch only).
- Godot 4.8 stable, C++17, no exceptions. C#: .NET 11, `Godot.NET.Sdk/4.8.0` from the local NuGet folder.
- Build: `./truely/build.ps1 module_mono_enabled=yes`, then glue and C# packages (`FEATURE-WORKFLOW.md`, section 3).

## Rules for agents

- **Public:** repository, wiki and test project are public. Never mention private repositories (names, links, paths, class names).
- **Language:** German in the chat. English in the repository, issues, commits, code comments and the wiki.
- **Check first, then build:** record feasibility in the issue's "Implementation plan" before implementing.
- **Cross-platform and web:** design for Windows, Linux, macOS, Android, iOS and the web export (single-threaded, files only in `user://` and the PCK, little memory). What cannot work goes into the issue under "Platforms".
- **Never:** commit on `master`, change `version.py`, push to `upstream`, delete a feature branch or a task branch (`gh pr merge` without `--delete-branch`). PRs to Godot only on explicit request.
- **CI:** the full CI runs only on pushes to `truely-godot-engine-releases`. Feature branches: build and test locally (Windows, Mono, GDScript and C#), green, then merge.
- **Commits** by an agent end with its `Co-Authored-By:` line. The pre-commit hook (with `truely-pipeline-lint`) must pass.
- **Comments** in issues and PRs: first person, no prefixes like "(Owner, date)".
