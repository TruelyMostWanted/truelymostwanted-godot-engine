# Feature workflow of the Truely engine

How a feature gets into this engine fork: from the approved plan through branch, build and test to the merge.
Read it before you start any feature or task. Branches and remotes are described in [`README.md`](README.md).

> The workflow is **Full Agentic**: the person approves the plan of a feature by setting its DOCS and, with a user interface, MOCKUP to `Done` (`Done` on DOCS approves the text of the FEATURE too), the AI does the rest and reports at the end.
> Long form: wiki page [Full-Agentic-Development](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/Full-Agentic-Development). There are no approval issues and no `PATHS` issues.

---

## 1. Basic rules

The rules for code and issues are in [`CONVENTIONS.md`](CONVENTIONS.md). In short:

- Each part of a feature has the right class kind (Resource, Playback, Node, Server, Registry, Editor), bound in `_bind_methods()`. See [`ARCHITECTURE.md`](ARCHITECTURE.md).
- C# gets the API through the generated glue: `TTSServer` (static) and `TTSServerInstance`.
- Each feature has a class reference, a wiki page and an example in GDScript and C# (Mono build). Tests: play first (`CONVENTIONS.md` 1.6).
- Issues are in English, from the form of their type (`CONVENTIONS.md` 3).

---

## 2. Steps per feature

```
FEATURE (problem, proposal, acceptance) with RESEARCH, DECISIONS, DOCS, MOCKUP
  └─► DOCS and MOCKUP on Done  (the person, the only approval of the plan)
        └─► Tasks (CODE, ART, UI/UX, FILES; a small feature has only one), the sub-issues of the FEATURE, in the order of its table "How do we plan it?"
              ├─► Feature branch from truely-godot-engine
              ├─► Per task: code, trial compile, one commit on the feature branch
              ├─► After the last task: build of the feature, its few unit tests, its example
              ├─► Common build of eight features (Windows, .NET): glue, only the tests and examples of these features, playtest
              ├─► green? ──► merge commit into truely-godot-engine, report  (the feature branch stays!)
              └─► Development pipeline on GitHub Actions: all platforms, the complete unit suite  (the next features go on)
```

The branches of a feature:

```
truely-godot-engine
  └─► 1616-feature-create-table-window          merge commit into truely-godot-engine, after the green common build
        ├─► CODE #1627                          one commit on the feature branch
        └─► UI/UX #1630                         one commit on the feature branch
```

Graph and reasons: [GitHub Rules](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/Workflow-GitHub-Rules).

### 2.1 Feature branch

```powershell
git switch truely-godot-engine
git pull
git switch -c 03-feature-path-prefix-server
```

- **One branch per feature,** branched off `truely-godot-engine`, never off another feature branch. **A task has no branch of its own:** it is one commit on the feature branch, and the feature has one pull request.
- **Name:** `<issue-number>-feature-<short-name>`, the number at least two digits: issue #3 → `03-feature-path-prefix-server`, issue #1 → `01-feature-resource-paths-retrieval`, issue #123 → `123-feature-…`. For a BUGFIX issue use `…-bugfix-…`.
- Contributions to Godot itself (upstream PRs) branch off `master` instead. See [`README.md`](README.md).

### 2.2 Committing

- Commit **as often as you like** into the feature branch.
- The pre-commit hook (clang-format, codespell, doc-status, `truely-pipeline-lint`, …) must pass. It checks each commit, only the files it changes, never the whole repository. If it fixes files, add them again and commit once more.
- Which CI rules you do not notice locally, and how to check them anyway: [`PIPELINE-CONVENTIONS.md`](PIPELINE-CONVENTIONS.md).

### 2.3 Check locally and push

- **Windows with .NET is the only local build.** Linux, macOS, Web, Android, iOS, MinGW, the sanitizers and the minimal template are built on GitHub Actions only.
- A task makes no engine build: trial compile, hooks and lint only.
- **After its last task a feature is built once** and runs its own few unit tests and its example. Mistakes show up before the common build.
- Before a feature is merged, the common build must be green: Windows/.NET build without errors and warnings, the unit tests of the features in the batch, their examples in GDScript and C#, and the playtest of every edge case.
- **Locally only the tests that belong to a feature of the batch run,** those of its test tag: `<exe> --headless --test --test-case="*[EventServer]*"` and `run-checks.ps1 -Feature <folder>`. A feature without a unit test runs none. A filter that matches 0 test cases counts as red. The complete unit suite runs in the development pipeline (2.4).
- Pushing to the feature branch is allowed at any time (backup). **A push to a feature branch does not start CI** (`.github/workflows/runner.yml`).

### 2.4 CI in batches

| Run | When | What | Start |
|---|---|---|---|
| **Development pipeline** (#895) | when a build of the stage is due ([`AGENTS.md`](../AGENTS.md), Stages of a version), on `truely-godot-engine` | all compilers and platforms, the complete unit suite, the released godot-cpp, builds to download | `python truely/dev-pipeline.py --out <folder>` |
| **Full CI** | release, on `truely-godot-engine-releases` | all jobs, a green run starts the release | `release.ps1` |
| **Feature tests** (#895) | a platform is in doubt before the merge | Linux editor with .NET, minimal template, MinGW template, only the unit tests of the filter | `python truely/dev-pipeline.py --ref <branch> --features <N> --feature-tests "*[Tag]*"` |
| **Pre-release subset** (#805) | by hand | the five builds that failed the release CI most often | `gh workflow run runner.yml --ref <branch> -f pre-release=true` |

Pushes and merges into other branches start nothing.

**The loop of a batch**

1. `FEATURE_BATCH_SIZE` features are merged into `truely-godot-engine` (8 in this repository).
2. Is a build of the stage due ([`AGENTS.md`](../AGENTS.md), Stages of a version)? Then the development pipeline starts at once. `dev-pipeline.py` waits, prints one line per red job and downloads the builds.
3. Meanwhile the next features are built locally. Nobody waits for the pipeline.
4. **A red job is a mistake** of the feature that caused it: an observation on its pull request, no issue. A small pull request from `<nn>-bugfix-<name>` repairs it before the next batch. The repair keeps the Dev number: `python truely/dev-pipeline.py --repair --out <folder>`. A macOS or iOS job without a runner is `NOT TESTED`, not red.

- **Why eight:** a run without a cache takes about as long as the slowest job (99 min on 2026-12-18) plus the wait for macOS runners. Eight features take longer to build than that, so runs do not pile up, and a red job has at most eight suspects. More than 10 make the search long, fewer than 3 let the runs wait for each other.
- **One run shows all errors:** a red job or check stops no other. Fix all of them together.
- **Second run while one is active:** it waits. A third one replaces the waiting one.
- **Names:** every run is named `Truely<version>-<kind> (<what>)`, for example `Truely0.4.0-Dev1 (#123 #193)`. See [`PIPELINE-CONVENTIONS.md`](PIPELINE-CONVENTIONS.md), section 6. The version comes from `truely/version.txt`, so raise it after a release before the first development run (2.5).
- **Stages of a run:** static checks (hooks, `actionlint` for the workflows, `gitleaks`) -> syntax check (`truely/ci_syntax_check.py`: `-fsyntax-only` on the changed C++ files, GCC and Clang, editor and minimal template, 1-3 min, about 5 for all changes since a release) -> the builds. In the development pipeline the builds start even if the first two are red.
- **Red on `truely-godot-engine-releases`:** fix it on a `<nn>-bugfix-<name>` branch with a small pull request into `truely-godot-engine`, release again.
- **Pull requests start no CI.** The run "Feature tests" can be switched on for pull requests into `truely-godot-engine` (`pull_request` in `runner.yml`, commented out). It costs about 75 job minutes and 35 minutes of waiting per run without a cache.
- **Before a batch is merged,** run `--doctool --headless`. There must be no diff, otherwise "Check for class reference updates" fails (for example because of a `>` in code examples, which must be written as `&gt;`).
- **A mistake of a feature before its release** gets no issue, but an observation on its pull request ([`CONVENTIONS.md`](CONVENTIONS.md) 3.3):
  - while the feature is open, the fix is a commit on its branch,
  - after the merge, `<nn>-bugfix-<name>` from `truely-godot-engine` with a small pull request, one per cause,
  - prove it in the common build.
- **Fewer fixes:** to make this rare, the common build also checks **before** the merge of a feature what the CI checks and what works locally: `--doctool --headless` without diff, pre-commit hooks, the unit tests of the features.
- **A BUGFIX issue with its own branch** is only for a mistake in a released version. `truely-godot-engine` is never reset.

### 2.5 Merging

A task is **one commit** on its feature branch. When the common build is green, the feature branch goes into `truely-godot-engine` with a **merge commit**, so the task commits stay. The development pipeline runs when a build is due (2.4).

- **An issue without tasks,** for example a BUGFIX, is squashed directly into `truely-godot-engine`.
- **`Closes #N`** works only for merges into `truely-godot-engine`: task issues are closed by hand or by script.

**Direction:** feature branches contain only their own changes, like a PR. A feature branch merges `truely-godot-engine` in once, before the common build, a long one more often.

```powershell
gh pr create --base truely-godot-engine --head 03-feature-path-prefix-server --fill
gh pr merge --merge               # feature; an issue without tasks: --squash. WITHOUT --delete-branch
```

The description follows the template [`.github/PULL_REQUEST_TEMPLATE.md`](../.github/PULL_REQUEST_TEMPLATE.md) (layout from `CONVENTIONS.md` 3.3).

- **Never delete the feature branch,** neither on GitHub nor locally. It always stays.
- The repo setting "Automatically delete head branches" (`delete_branch_on_merge`) is **off** and stays off.
- When you open the PR, check the *base repository*: `TruelyMostWanted/truelymostwanted-godot-engine`, not `godotengine/godot`.

**Truely version** ([`version.txt`](version.txt), SemVer):

- It is raised **once per release,** not in every feature branch (that would cause conflicts between parallel branches).
- Whoever merges into `truely-godot-engine` compares `truely/version.txt` with the last release tag (`git describe --tags --match 'truely-[0-9]*' --match 'truely-v*' --abbrev=0`).
- If the version is still the same as in the tag, raise it right after the merge in a separate commit (`Raise the Truely version to 0.2.0 (#N)`): `python truely/pipeline_lint.py --set-version 0.2.0`. The names of the CI runs hold it too.
- **MINOR** for a feature, **PATCH** only for bug fixes. MINOR includes PATCH: if MINOR is already raised, do nothing. If only PATCH was raised and a feature arrives, change it to MINOR.
- **MAJOR** for a new Godot major/minor (4.8 → 4.9) or incompatible API changes.
- `release.ps1` and the release workflow stop if the tag of the version already exists.

> **Continuing on a merged feature branch:** first run `git merge truely-godot-engine` in the feature branch, then continue.

---

## 3. Mono build

This is the only local build. Always build **with Mono (C#)**, so the C# bindings are created and can be tested.

```powershell
# 1. Build the editor with Mono
./truely/build.ps1 module_mono_enabled=yes

# 2. Generate the C# glue from the built engine
./bin/godot.windows.editor.x86_64.mono.exe --headless --generate-mono-glue modules/mono/glue

# 3. Build the C# assemblies and put them into the local NuGet folder
python modules/mono/build_scripts/build_assemblies.py --godot-output-dir=./bin --godot-platform=windows --push-nupkgs-local P:/Projects/GitHub/nuget-local
```

- Generate the glue (step 2) again **after every change to bound classes.** Otherwise the new classes are missing in C#.
- The test project takes `Godot.NET.Sdk` from the local NuGet folder (see 4.3), so it knows the new classes.
- The file name in step 2 depends on platform and build. Look up the real name in `bin/`.

---

## 4. Test project

### 4.1 Repository

All feature tests of the custom engine are in the public repository
**[truelymostwanted-godot-engine-testing](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine-testing)**.

```powershell
# clone it locally (once)
gh repo clone TruelyMostWanted/truelymostwanted-godot-engine-testing P:/Projects/GitHub/truelymostwanted-godot-engine-testing
```

### 4.2 Layout

It looks like our usual Godot projects, but has **one folder per wiki guide** directly under `res://`. The folder is named like the guide in lowercase with hyphens (`Audio-Bus-Settings` → `audio-bus-settings/`), without issue number.

Each folder holds the **example** (hands-on, the snippets of the guide). Older features also have a **test** project, which stays. Model: `seeds/`.

```
truelymostwanted-godot-engine-testing/
├── AGENTS.md / README.md / MIGRATION.md
├── minimal-test-projects/               ONE Godot project: the examples of every wiki guide
│   └── path-prefixes/                   scripts/gd/Example.gd, scripts/cs/Example.cs, scenes/example_*.tscn
├── unit-test-projects/                  one Godot project per feature (project.godot + .csproj)
│   ├── path-prefixes/                   scripts/gd/Test.gd, scripts/cs/Test.cs, scenes/test_*.tscn
│   └── benchmarks/                      own small projects, not part of -All
└── tools/                               new-feature.ps1, run-checks.ps1, use-engine.ps1
    ├── shared/checks/                   FeatureTest base (GDScript and C#) and shared fixtures
    └── templates/                       template for new feature folders
```

Create a new feature folder:

```powershell
./tools/new-feature.ps1 -Name path-prefixes -Issues 3
```

If an issue changes an existing feature, example and test go into the existing guide folder.

### 4.3 C# link to the custom build

- `nuget.config` gets `Godot.NET.Sdk`, `GodotSharp`, `GodotSharpEditor` and `Godot.SourceGenerators` **only** from the local folder `P:/Projects/GitHub/nuget-local` (relative: `../../nuget-local`). Everything else comes from nuget.org.
- The `.csproj` uses `Godot.NET.Sdk/4.8.0`. The version follows `version.py` of the engine. With `-Status truely` in `build.ps1` it becomes `4.8.0-truely`; then adapt the `.csproj`. A `stable` base gives `4.8.0`.
- `build_assemblies.py --push-nupkgs-local` clears the NuGet cache for these packages itself (`ClearNuGetLocalCache=true`). A new engine build with the same version is therefore picked up.

### 4.4 Example first, merge to `main` only with a finished engine build

- **Write first:** for each feature, write the example **first** in the test project, on a feature branch with the same name as in the engine, even if the engine is not built yet. It calls the API as the contract in DOCS defines it (GDScript and C#). This way engine work and example run in parallel.
- **Push:** push the test project branch as soon as the example is done. It contains only the guide folder `res://<guide>/`.
- **Merge to `main`:** the example goes to `main` of the test project only when the feature is merged into `truely-godot-engine` and the engine is built (glue and NuGet packages). Otherwise the C# project on `main` does not build.
- **Then** run it on `main`. The result goes into the report of the feature.

### 4.5 Tests

The rule: play first (`CONVENTIONS.md` 1.6).

- **Every feature has one small example scene, in GDScript and in C#.** Both languages show the same, made to be played.
- **Example** (`Example.gd`/`Example.cs`):
  - the snippets of the wiki guide, in its order, with `print()`;
  - every edge case of the Acceptance of the FEATURE can be tried in it, in the editor and in the game;
  - runs headless without `ERROR` in the output.
- **No new collection of tests** in GDScript or C#. A unit test is written in C++, only for what nobody sees or hears, and for a crash that was found.
- **Tests that exist** (`Test.gd`/`Test.cs`, C++) stay and are never loosened.
- **Style:** less code is more, every line has a reason, KISS, **one statement per line**. Whoever reads follows line by line what happens.
- Every scene runs headless and ends with **exit code 0 (passed) or 1 (failed)**.

```powershell
./tools/run-checks.ps1 -Godot P:/Projects/GitHub/truelymostwanted-godot-engine/bin/godot.windows.editor.x86_64.mono.exe -Feature path-prefixes
```

- `run-checks.ps1` builds and imports only the projects of the feature (its unit-test project and the guides), runs tests and examples (`-Only test|example`, time limit per scene) and prints a table.
- The results (passed, failed, findings) go into the report of the feature.

---

## 5. Wiki

Features are documented in the **[wiki of the engine](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki)**, in English.
The pages follow the structure of the **official Godot docs**. There are two kinds of pages. The templates are in the wiki as `Template-Class-Reference` and `Template-Guide`.

### 5.1 Class reference: one page per class

Model: [ResourceLoader](https://docs.godotengine.org/en/stable/classes/class_resourceloader.html). Page name `Class-<Class>`, for example `Class-TTSServer`.
The content is like `doc/classes/<Class>.xml`, in this order:

| Section | Content |
|---|---|
| Head | `# TTSServer`, below it **Inherits:** `Object` (and **Inherited By:** if needed) and the short description in one sentence |
| Description | detailed description, with examples if needed |
| Tutorials | links to the guide pages of the feature |
| Properties | table: type, name, default |
| Methods | table: return type, signature |
| Signals | signal with parameters and description |
| Enumerations | `enum` with values and description |
| Constants | constants with value and description |
| Property Descriptions | per property: type, name, default, setter/getter, description |
| Method Descriptions | per method: signature, description |

Code examples always show **GDScript, C# and GDExtension (C++, godot-cpp)** one after the other. The Godot docs use tabs for this. In the wiki they are three code blocks with the headings **GDScript**, **C#** and **C++ (GDExtension)**.

### 5.2 Guide: one page per feature

Model: [Custom resource format loaders](https://docs.godotengine.org/en/4.4/contributing/development/core_and_modules/custom_resource_format_loaders.html). Page name = the topic, not the branch, for example `Path-Prefixes`.

| Section | Content |
|---|---|
| Title + Introduction | what the feature does and which problem it solves |
| References | links to the class reference pages, to the issue and to the feature folder in truelymostwanted-godot-engine-testing |
| What is not covered | what the feature deliberately cannot do (the 🔴 needs of the FEATURE) |
| Steps | one heading per step of use (e.g. "Registering a prefix", "Loading a resource"), each with GDScript, C# and C++ (GDExtension) |
| Limitations | what does not work, platform differences (from DOCS) |

- **DOCS is the contract,** written before the code: the code follows it. **Class pages and guide are written from the finished code,** before the merge, and the review compares them with the contract.
- **Wiki pages are always required,** also for a refactoring without a new API (guide page and class reference of each affected class).
- **Table of contents:** every page has a numbered table of contents (1, 1.1, 1.2, …) with anchors to the headings, below the title block. It is generated, not written by hand: run `python truely/wiki-toc.py <wiki-folder>` before every wiki push (it replaces an existing table between `<!-- toc -->` and `<!-- /toc -->`).
- The page `Home` lists all features with status. `_Sidebar` links guides and class references.
- The wiki is its own Git repository: `https://github.com/TruelyMostWanted/truelymostwanted-godot-engine.wiki.git`.

---

## 6. Acceptance (definition of done)

Every feature ends with these five checks:

- [ ] C++ data structures and API created
- [ ] C#/GDScript bindings created and registered
- [ ] Documentation written (class reference in `doc/classes/` and wiki page: GDScript, C#, GDExtension)
- [ ] Test build on the current platform done (no errors or warnings)
- [ ] Every edge case of the Acceptance of the FEATURE played, and the example (`res://<guide>/`) runs with a Mono build, in GDScript and in C#

After that: green common build → merge commit → report → feature branch stays. The development pipeline follows when a build is due (2.4).
