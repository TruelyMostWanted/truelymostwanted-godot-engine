# AGENTS.md

Entry point for AI agents and people who work on this engine fork. Read it first, then follow the links below.

This repository is **truelymostwanted-godot-engine**, a fork of [godotengine/godot](https://github.com/godotengine/godot).
It builds our own engine, `truely-godot-engine`: extra native engine features for resources, paths, packs, servers and settings,
usable from GDScript, C# and GDExtension.

**Every task runs through a GitHub issue** in this repository. Plan in the chat, document in the issue and in the wiki.

## Read first

| File | Content |
|---|---|
| [Wiki: How to develop a feature](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/How-To-Develop-A-Feature) | Beginner entry: developer how-tos, step by step |
| [`truely/CONVENTIONS.md`](truely/CONVENTIONS.md) | Rules for code (class kinds, names, bindings, docs) and for issues (English, templates, labels, five acceptance checks) |
| [`truely/ARCHITECTURE.md`](truely/ARCHITECTURE.md) | How a feature is built on Godot's architecture: class kinds (Resource, Playback, Node, Server, Registry, Editor), layers, server API with RIDs, data-oriented design, code rules, checklist for new features |
| [`truely/PIPELINE-CONVENTIONS.md`](truely/PIPELINE-CONVENTIONS.md) | CI rules that MSVC does not check locally (GCC/Clang/SCU/sanitizer/minimal template, pre-commit hooks, doctool, C# glue, release); lint `truely/pipeline_lint.py` |
| [`truely/FEATURE-WORKFLOW.md`](truely/FEATURE-WORKFLOW.md) | Steps per issue: feature branch, commits, Mono build, test project, wiki, push, CI, squash merge |
| [`GLOSSARY.md`](GLOSSARY.md) | Terms of this fork (server, settings, path prefixes, packs, workflow) with paths, issues and wiki links, plus a file index by feature area |
| [`BUILDING.md`](BUILDING.md) | Building for everyone: requirements, editor, export templates (standard and .NET), running, troubleshooting (also in the wiki as "Building") |
| [`truely/README.md`](truely/README.md) | Branches (`master`, `truely-godot-engine`, PR and feature branches), remotes, sync with Godot, `build.ps1`, releases |
| [`.agents/project.md`](.agents/project.md) | Working with agents (Truely-Run-Agentic-Project): parameters, differences from the skill, board IDs, state and handover; continue with `Mode=Resume` |
| Tracker issue (`flag: tracker`) | Order and dependencies of the running issues: `gh issue list --label "flag: tracker"` |

## Repository

| Place | Content |
|---|---|
| `master` | pure copy of `upstream/master`, **no own commits** |
| `truely-godot-engine` | default branch: our own engine, this is what we build |
| `truely/` | own tools and docs: `build.ps1`, `sync-upstream.ps1`, `README.md`, `CONVENTIONS.md`, `ARCHITECTURE.md`, `PIPELINE-CONVENTIONS.md`, `FEATURE-WORKFLOW.md`, `pipeline_lint.py` |
| `.github/ISSUE_TEMPLATE/` | TRUELY templates (Feature, Bug, Refactoring, Concept, Task, ...) with engine areas |
| [Wiki](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki) | Feature docs: usage from GDScript, C# and GDExtension |
| [godot-custom-build-project](https://github.com/TruelyMostWanted/godot-custom-build-project) | Test project: one folder per feature, checks in GDScript and C# |

- **Remotes:** `origin` = this fork (push), `upstream` = godotengine/godot (fetch only, push disabled).
- **Engine version:** Godot 4.8 beta (`version.py`), C++17, no exceptions. C#: .NET 11, `Godot.NET.Sdk/4.8.0-beta` from the local NuGet folder.
- **Build:** `./truely/build.ps1 module_mono_enabled=yes`, then glue and C# packages (`FEATURE-WORKFLOW.md`, section 3).

## Workflow in short

1. **Issue:** find or create one (`gh issue list --state all --search "<keyword>"`), from a template, in English.
2. **Feature branch** from `truely-godot-engine`, named with the issue number as prefix (at least two digits): `03-feature-path-prefix-server`. Contributions to Godot itself: PR branch from `master`.
3. **Implement** following `CONVENTIONS.md`, `ARCHITECTURE.md` and `PIPELINE-CONVENTIONS.md`. **Commit as often as you like.** The pre-commit hook (including `truely-pipeline-lint`) must pass.
4. **Mono build.** Then create the guide folder in the test project (`new-feature.ps1 -Name <guide>`) or use the existing one. It holds `Example` (snippets of the guide) and `Test` (the whole API), each in GDScript and C#, one statement per line. Run them.
5. **Wiki:** write it in the structure of the Godot docs. One class reference page per class (`Class-<Class>`) and one guide page per feature (by topic, e.g. `Path-Prefixes`). Examples in GDScript, C# and C++ (GDExtension).
6. **Acceptance checks:** tick them in the issue and post the results as an issue comment.
7. **Green locally** (build, unit tests, checks), then **squash merge** into `truely-godot-engine`. The full CI runs only when `truely-godot-engine` goes to `truely-godot-engine-releases` (`FEATURE-WORKFLOW.md`, 2.4).
8. **Never delete the feature branch** (`gh pr merge --squash` without `--delete-branch`).

## Rules for agents

- **Public:** the repository, wiki and test project are public. Never mention private repositories (no names, links, paths, class names). Issues justify themselves with the problem and the proposal (Godot proposal style, `truely/CONVENTIONS.md` 3).
- **Language:** talk with the owner in German. Everything written into the repository, issues, commits, code comments and the wiki is English.
- **Check first, then build:** clarify feasibility in the "Implementation plan" of an issue and record it in the issue before implementation starts.
- **Cross-platform and web:** when you design, plan and build a feature, think about usability and performance on Windows, Linux, macOS, Android, iOS **and the web export**. A feature should work everywhere if possible, also on the web (single-threaded, files only in `user://` and the PCK, little memory). What does not work goes into the issue under "Platforms".
- **No commit on `master`.** No changes to `version.py` (conflicts when syncing).
- **No push to `upstream`.** PRs to Godot only on explicit request, and then check the *base repository*.
- Only pushes to `truely-godot-engine-releases` start the full CI on all platforms (not `truely-godot-engine` and not feature branches; by hand: `gh workflow run runner.yml --ref <branch>`). On feature branches build locally only: Windows, Mono, tests in GDScript and C#.
- Commits end with the agent's `Co-Authored-By:` line when an agent creates them.
- **Comments** in issues and PRs are written in the first person, without prefixes like "(Owner, date)" (`truely/CONVENTIONS.md` 3.2).
