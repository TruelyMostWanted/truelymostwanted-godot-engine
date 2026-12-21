# Feature workflow of the Truely engine

How a feature gets into this engine fork: from the issue through branch, build and test to the merge.
Read it before you start any feature or refactoring issue. Branches and remotes are described in [`README.md`](README.md).

> This document should later become a Claude skill. That is why it is written as fixed steps and checklists.

---

## 1. Basic rules

The rules for code and issues are in [`CONVENTIONS.md`](CONVENTIONS.md). In short:

- Each part of a feature has the right class kind (Resource, Playback, Node, Server, Registry, Editor), bound in `_bind_methods()`. See [`ARCHITECTURE.md`](ARCHITECTURE.md).
- C# gets the API through the generated glue: `TTSServer` (static) and `TTSServerInstance`.
- Each feature has a class reference, a wiki page and checks in GDScript and C# (Mono build).
- Issues are in English, from a template, in Godot proposal style (problem, proposal, implementation plan; `CONVENTIONS.md` 3), with the five acceptance checks.

---

## 2. Steps per issue

```
Issue (English, template)
  └─► Feature branch from truely-godot-engine
        ├─► Implement + commit as often as you like
        ├─► Mono build (editor + glue + assemblies)
        ├─► Test project: folder res://<feature>/ with GDScript and C# test
        ├─► Push (WIP or done)  ──►  wait for GitHub Actions
        └─► green? ──► merge into truely-godot-engine  (the feature branch stays!)
```

A feature with tasks has one more level:

```
truely-godot-engine
  └─► 1616-feature-create-table-window          merge commit into truely-godot-engine, after REVIEW FEATURE
        ├─► 1627-code-table-spec                squash into the feature branch = 1 commit
        └─► 1630-ui-table-editor                squash into the feature branch = 1 commit
```

Graph and reasons: [How the branches work](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/Agentic-AI-Workflow#how-the-branches-work).

### 2.1 Feature branch

```powershell
git switch truely-godot-engine
git pull
git switch -c 03-feature-path-prefix-server
```

- **One branch per issue,** branched off `truely-godot-engine`. The branch of a task starts from its feature branch: `<issue-number>-code-…`, `-art-…`, `-ui-…`, `-files-…`.
- **Name:** `<issue-number>-feature-<short-name>`, the number at least two digits: issue #3 → `03-feature-path-prefix-server`, issue #1 → `01-feature-resource-paths-retrieval`, issue #123 → `123-feature-…`. For refactorings and bugs use `…-refactoring-…` and `…-bug-…`.
- Contributions to Godot itself (upstream PRs) branch off `master` instead. See [`README.md`](README.md).

### 2.2 Committing

- Commit **as often as you like** into the feature branch.
- The pre-commit hook (clang-format, codespell, doc-status, `truely-pipeline-lint`, …) must pass. If it fixes files, add them again and commit once more.
- Which CI rules you do not notice locally, and how to check them anyway: [`PIPELINE-CONVENTIONS.md`](PIPELINE-CONVENTIONS.md).

### 2.3 Check locally and push

- Before the merge everything must be green locally: Windows/Mono build without errors and warnings, unit tests, checks in GDScript and C# in the test project.
- Pushing to the feature branch is allowed at any time (backup). **A push to a feature branch does not start CI** (`.github/workflows/runner.yml`).

### 2.4 CI in batches

- **When CI runs:** the full CI runs only **on `truely-godot-engine-releases`**, when `truely-godot-engine` gets there by `release.ps1` (fast-forward). Merges into `truely-godot-engine` and feature branches start no CI. There, the local Windows build with Mono and the checks in GDScript and C# count.
- **Red on `truely-godot-engine-releases`:** fix it on the feature branch (or a bug branch), merge into `truely-godot-engine`, release again.
- **By hand:** `gh workflow run runner.yml --ref <branch>` (also on a feature branch, when a platform is in doubt).
- **Pre-release run:** `gh workflow run runner.yml --ref <branch> -f pre-release=true` runs the static checks, the syntax check and only the five builds that failed the release CI most often (Linux minimal template, ThreadSanitizer, clang ASAN+UBSAN, GCC doubles with sanitizers, Windows Template w/ GCC). Use it on a batch branch before `release.ps1`. It never starts a release.
- **Stages of a run:** static checks (hooks, `actionlint` for the workflows, `gitleaks`) -> syntax check (`truely/ci_syntax_check.py`: `-fsyntax-only` on the changed C++ files, GCC and Clang, editor and minimal template, 1-3 min) -> the builds. Run the same check by hand on Linux: `python truely/ci_syntax_check.py --config minimal --compiler gcc --base truely-godot-engine`.
- **Before pushing `truely-godot-engine-releases`,** run `python truely/ci_local.py --full` on `truely-godot-engine` (MinGW GCC/Clang builds, minimal template, `precision=double`, each with its unit tests, and the C# assemblies with `--werror`; see [`PIPELINE-CONVENTIONS.md`](PIPELINE-CONVENTIONS.md), section 1). All builds and tests must be PASS. The quick variant runs as the pre-commit hook `truely-ci-local` on every commit.
- **Before a batch,** run `--doctool --headless` locally on `truely-godot-engine`. There must be no diff, otherwise "Check for class reference updates" fails (for example because of a `>` in code examples, which must be written as `&gt;`).
- **Bugs of a feature are fixed on its feature branch,** not in a separate bug branch:
  - one fix commit (`... (#N)`) on `<nn>-feature-…`,
  - check locally,
  - merge the same branch into `truely-godot-engine` again (Git takes only the new commit),
  - comment in the issue of the feature.
- **Fewer fixes:** to make this rare, the orchestrator also checks **before** the merge of a feature, on its branch, what the CI checks and what works locally: `--doctool --headless` without diff, pre-commit hooks, unit tests.
- **Own bug issue with own branch** only for bugs that belong to no feature (e.g. CI, tools). `truely-godot-engine` is never reset.

### 2.5 Merging

When everything is green locally:

| What | Merged into | How | Result |
|---|---|---|---|
| Task of a feature | its feature branch | squash | one commit per task |
| Feature with tasks | `truely-godot-engine` | merge commit, after REVIEW FEATURE | the task commits stay |
| Issue without tasks, for example a bug | `truely-godot-engine` | squash | one commit |

`Closes #N` works only for merges into `truely-godot-engine`: task issues are closed by hand or by script.
 The CI runs only at release on `truely-godot-engine-releases` (2.4).

**Direction:** feature branches contain only their own changes, like a PR. A feature with tasks merges `truely-godot-engine` in once, before the full build and the playtest, a long one more often.

```powershell
gh pr create --base truely-godot-engine --head 03-feature-path-prefix-server --fill
gh pr merge --merge               # feature with tasks; --squash without tasks. WITHOUT --delete-branch
```

The description follows the template [`.github/PULL_REQUEST_TEMPLATE.md`](../.github/PULL_REQUEST_TEMPLATE.md) (layout from `CONVENTIONS.md` 3.3).

- **Never delete the feature branch,** neither on GitHub nor locally. It always stays.
- The repo setting "Automatically delete head branches" (`delete_branch_on_merge`) is **off** and stays off.
- When you open the PR, check the *base repository*: `TruelyMostWanted/truelymostwanted-godot-engine`, not `godotengine/godot`.

**Truely version** ([`version.txt`](version.txt), SemVer):

- It is raised **once per release,** not in every feature branch (that would cause conflicts between parallel branches).
- Whoever merges into `truely-godot-engine` compares `truely/version.txt` with the last release tag (`git describe --tags --match 'truely-[0-9]*' --match 'truely-v*' --abbrev=0`).
- If the version is still the same as in the tag, raise it right after the merge in a separate commit (`Raise the Truely version to 0.2.0 (#N)`).
- **MINOR** for a feature, **PATCH** only for bug fixes. MINOR includes PATCH: if MINOR is already raised, do nothing. If only PATCH was raised and a feature arrives, change it to MINOR.
- **MAJOR** for a new Godot major/minor (4.8 → 4.9) or incompatible API changes.
- `release.ps1` and the release workflow stop if the tag of the version already exists.

> **Continuing on a merged feature branch:** after a squash merge, `truely-godot-engine` does not know the single commits.
> First run `git merge truely-godot-engine` in the feature branch, then continue. Otherwise old changes come twice or conflict.

---

## 3. Mono build

Always build a feature **with Mono (C#)**, so the C# bindings are created and can be tested.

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

Each folder separates the **example** (hands-on, the snippets of the guide) from the **test** (the whole API). Model: `seeds/`.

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

Create a new feature (guide sample and unit-test project):

```powershell
./tools/new-feature.ps1 -Name path-prefixes -Issues 3
```

If an issue changes an existing feature, example and test go into the existing guide folder.

### 4.3 C# link to the custom build

- `nuget.config` gets `Godot.NET.Sdk`, `GodotSharp`, `GodotSharpEditor` and `Godot.SourceGenerators` **only** from the local folder `P:/Projects/GitHub/nuget-local` (relative: `../../nuget-local`). Everything else comes from nuget.org.
- The `.csproj` uses `Godot.NET.Sdk/4.8.0`. The version follows `version.py` of the engine. With `-Status truely` in `build.ps1` it becomes `4.8.0-truely`; then adapt the `.csproj`. A `stable` base gives `4.8.0`.
- `build_assemblies.py --push-nupkgs-local` clears the NuGet cache for these packages itself (`ClearNuGetLocalCache=true`). A new engine build with the same version is therefore picked up.

### 4.4 Test code first, merge to `main` only with a finished engine build

- **Write first:** for each feature, write the test code **first** in the test project, on a feature branch with the same name as in the engine, even if the engine is not built yet. The checks call the API as the issue defines it (GDScript and C#). This way engine work and test code run in parallel.
- **Push:** push the test project branch as soon as the test code is done. It contains only the guide folder `res://<guide>/`.
- **Merge to `main`:** the test code goes to `main` of the test project only when the feature is merged into `truely-godot-engine` and the engine is built (glue and NuGet packages). Otherwise the C# project on `main` does not build.
- **Then** run the checks on `main`. Post the result as a comment in the issue.

### 4.5 Tests

- **Every feature has an example and a test, each in GDScript and in C#.** Both languages show or check the same.
- **Example** (`Example.gd`/`Example.cs`):
  - exactly the snippets of the wiki guide, in its order, with `print()`;
  - no asserts;
  - runs headless without `ERROR` in the output.
- **Test** (`Test.gd`/`Test.cs`):
  - the whole API of the feature (every method, property, signal and enum), plus edge cases;
  - inherits from `FeatureTest`, overrides `_run_tests()`/`RunTests()`, one function per area, calls `expect()`.
- **Style:** less code is more, every line has a reason, KISS, **one statement per line**. Whoever reads follows line by line what happens.
- Every scene runs headless and ends with **exit code 0 (passed) or 1 (failed)**.

```powershell
./tools/run-checks.ps1 -Godot P:/Projects/GitHub/truelymostwanted-godot-engine/bin/godot.windows.editor.x86_64.mono.exe -Feature path-prefixes
```

- `run-checks.ps1` builds and imports only the projects of the feature (its unit-test project and the guides), runs tests and examples (`-Only test|example`, time limit per scene) and prints a table.
- Post the results (passed, failed, findings) as a comment in the engine issue.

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

Model: [Custom resource format loaders](https://docs.godotengine.org/en/4.4/contributing/development/core_and_modules/custom_resource_format_loaders.html). Page name like the feature branch, for example `03-feature-path-prefix-server`.

| Section | Content |
|---|---|
| Title + Introduction | what the feature does and which problem it solves |
| References | links to the class reference pages, to the issue and to the feature folder in truelymostwanted-godot-engine-testing |
| What is not covered | what the feature deliberately cannot do (from "Out of scope") |
| Steps | one heading per step of use (e.g. "Registering a prefix", "Loading a resource"), each with GDScript, C# and C++ (GDExtension) |
| Limitations | what does not work, platform differences (from the "Implementation plan") |

- **Wiki pages are always required,** for every implemented issue, also for refactorings without a new API (guide page and class reference of each affected class). Decisions from concept issues go on the page `Design-Decisions`.
- **Table of contents:** every page has a numbered table of contents (1, 1.1, 1.2, …) with anchors to the headings, below the title block. It is generated, not written by hand: run `python truely/wiki-toc.py <wiki-folder>` before every wiki push (it replaces an existing table between `<!-- toc -->` and `<!-- /toc -->`).
- The page `Home` lists all features with status. `_Sidebar` links guides and class references.
- The wiki is its own Git repository: `https://github.com/TruelyMostWanted/truelymostwanted-godot-engine.wiki.git`.

---

## 6. Acceptance (definition of done)

Every feature and refactoring issue ends with these five checks:

- [ ] C++ data structures and API created
- [ ] C#/GDScript bindings created and registered
- [ ] Documentation written (class reference in `doc/classes/` and wiki page: GDScript, C#, GDExtension)
- [ ] Test build on the current platform done (no errors or warnings)
- [ ] Tested in the test project (`res://<guide>/`: Example and Test) with a Mono build, in GDScript and in C#

After that: green locally → merge (2.5) → CI on `truely-godot-engine` (in a batch) → feature branch stays.

---

## 7. Later: Claude skill

Planned skill, for example `truely-engine-feature`, with these steps:

1. Read the issue, create the feature branch.
2. Implement following section 1, commit as often as you like.
3. Mono build following section 3.
4. Create the feature folder in the test project following section 4, write and run the GDScript and C# checks.
5. Write the wiki page following section 5.
6. Tick the acceptance checks from section 6.
7. Push, merge (2.5), keep the branch.
