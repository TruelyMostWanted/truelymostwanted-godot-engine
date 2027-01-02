# Truely Engine Pipeline Conventions

Rules that come from CI (GitHub Actions). Read this before you push C++ code, tests or release changes.

- Locally we build only on Windows with MSVC and .NET. The development pipeline (`truely/dev-pipeline.py`, when a build of the stage is due) and the full CI also build with GCC, Clang, clang-cl, MinGW, Emscripten (web), the Android NDK and Apple Clang.
- CI uses `dev_mode=yes` (`warnings=extra werror=yes`), SCU, sanitizers and a minimal template. What MSVC accepts can fail there.
- Every rule below stands for a real CI failure of this fork (issue or commit in brackets).

Workflow and branches: [`FEATURE-WORKFLOW.md`](FEATURE-WORKFLOW.md). Code rules: [`CONVENTIONS.md`](CONVENTIONS.md).

---

## 1. Check locally before CI does

A task needs the pre-commit hooks, a batch the Windows .NET build. The rest of the table runs in the development pipeline or is for a single doubt.

| Step | Command | What it covers |
|---|---|---|
| **pre-commit hooks** | automatic, or `pre-commit run --files <files>` | `clang-format`, `codespell`, `file-format` (line endings, trailing spaces, newline at end of file), `header-guards`, `copyright-headers`, `validate-includes`, `actionlint` (workflows), `gitleaks` (secrets in the staged changes), `validate-xml`, `make-rst`/`doc-status` (doc XML), `dotnet-format` (C#), `ruff`/`mypy` (Python), `eslint` (web), `svgo` (icons), **`truely-pipeline-lint`**<br>The hooks run on every commit, only over the files it changes, never over the whole repository. CI runs the **same** configuration as "Static checks" over the changed files. | |
| **Pipeline lint** | `python truely/pipeline_lint.py <files>` | Patterns P1-P5, P12-P32, P35, P36 from section 2 (static, no compiler)<br>The last commit by hand: `python truely/pipeline_lint.py --base HEAD~1 $(git diff --name-only HEAD~1 -- '*.cpp' '*.h')` | |
| **MinGW compile check (quick)** | automatic as the pre-commit hook `truely-ci-local`, or `python truely/ci_local.py <files>` | Compiles each changed `.cpp` (and each fork `.cpp` that includes a changed header) with the CI flags (`dev_mode=yes`: `warnings=extra werror=yes`) in two configurations: MinGW GCC `template_release` (release-only unused symbols, GCC warnings) and MinGW Clang `editor dev_build=yes` (Clang warnings such as `-Wunused-const-variable`). Seconds per file, no link.<br>Needs Windows, SCons and MinGW with GCC and Clang (e.g. WinLibs POSIX UCRT with LLVM): set `TRUELY_MINGW_PREFIX` (or `MINGW_PREFIX`) to the folder that contains `bin/`, or put it on `PATH`. Without them the hook skips with a note.<br>A changed file under `modules/mono/glue/` or `modules/mono/editor/Godot.NET.Sdk/` also runs `build_assemblies.py --werror` when a Mono editor is in `bin/` (P27). |
| **MinGW full check** | `python truely/ci_local.py --full` (hours the first time, then incremental) | **Not part of the workflow any more (#895):** the development pipeline covers these builds, except the MinGW Clang editor, without loading the PC. Only to reproduce a red job by hand. Builds HEAD in one worktree per build under `.ci-local/full/`: MinGW GCC template with `--test` (link errors such as P25), the minimal template of `linux_builds.yml` with `--headless --test` (P24, P26, P29), a MinGW GCC editor with `precision=double scu_build=yes` and `--headless --test`, a MinGW Clang editor; then, in the checkout, the C# glue with the Mono editor of `bin/` and `build_assemblies.py --werror` (P27, skipped without a Mono editor). Summary on the console, logs in `.ci-local/logs/`. |
| **Syntax check (CI stage)** | automatic in `runner.yml` after the static checks; by hand on Linux: `python truely/ci_syntax_check.py --config editor\|minimal --compiler gcc\|clang --base <ref>` | Changed `.cpp` files (and fork `.cpp` files that include a changed header) with `-fsyntax-only -Werror` and the flags of `dev_mode=yes`, GCC and Clang, default modules and the Linux minimal template (#805). Needs the compile database of `scons ... compiledb=yes compiledb_gen_only=yes`. Clang runs `-fsyntax-only`; GCC runs `-c -O0 -o /dev/null` (no link), because GCC reports `-Wunused-function` only after the front end and `-fsyntax-only` never shows it. Before the compile it builds every generated `*.gen.h` (`scons ... -n` lists them, then `scons ... <targets>` builds only those: no objects, about 8 s locally); a compile without them fails with `gdvirtual.gen.h: not found`. | |
| **Workflow lint** | automatic as the pre-commit hook `actionlint`, or `python truely/run_actionlint.py [.github/workflows/<file>.yml]` | actionlint and shellcheck over every `run:` script of `.github/workflows/*.yml` (SC2086 unquoted `$VAR`, SC2166 `-a`/`-o` in `[ ]`, SC2069 `2>&1 > file`). The hook installs both (`actionlint-py`, `shellcheck-py`) and fails when one is missing: actionlint alone skips the scripts silently, which let 13 findings through to the CI "Static checks" (#805). Keep a flag string that must split in an array (`read -ra flags <<< "$SCONS_FLAGS"`, `"${flags[@]}"`). | |
| **Build with warnings as errors** | `./truely/build.ps1 module_mono_enabled=yes tests=yes dev_mode=yes` | MSVC with `/W4 /WX`: catches some of the GCC/Clang warnings |
| **Unit tests of the features** | `bin/<exe> --headless --test --test-case="*[Tag]*"` | Locally only the tests of the features in the batch, by their test tag. A feature without a unit test runs none. 0 matches of a filter count as red. The complete suite is the CI step "Unit tests". |
| **doctool** | `bin/<exe> --headless --doctool .` -> `git status` must be empty | same as the CI step "Check for class reference updates" |
| **C# glue + assemblies** | `--generate-mono-glue modules/mono/glue`, then `build_assemblies.py` | C# warnings (CS0108, CS1570, ...) |
| **Pre-release subset** | `gh workflow run runner.yml --ref <branch> -f pre-release=true` | static checks, syntax check and six builds: Linux minimal template, ThreadSanitizer (tests in two parts), clang ASAN+UBSAN, GCC doubles with sanitizers, Windows Template w/ GCC. It never starts a release. Jobs marked `pre-release: true` in `.github/matrix/*.yml`. | |
| **Development pipeline** | `python truely/dev-pipeline.py --out <folder>` | when a build of the stage is due ([`AGENTS.md`](../AGENTS.md), Stages of a version): all compilers and platforms, the complete unit suite, the released godot-cpp with a probe extension (`truely/godot-cpp-probe/`), builds to download. Jobs: every entry of `.github/matrix/*.yml` without `development: false`. | |
| **Feature tests** | `python truely/dev-pipeline.py --ref <branch> --features <N> --feature-tests "*[Tag]*"` | Linux editor with .NET, minimal template, Windows Template w/ GCC (`feature: true`), only the unit tests of the filter. 0 matching test cases are red in the editor (`truely/ci_feature_tests.py`), a warning in the templates. | |
| **Full CI on the branch** | `gh workflow run runner.yml --ref <branch>` | the jobs of a release, without the release | |

- Never bypass hooks with `--no-verify`.
- If a hook fails, fix the cause. clang-format reformats the file itself: stage it again.

---

## 2. C++: what MSVC accepts but CI does not

| No. | Rule | Reason (compiler, evidence) | Lint |
|---|---|---|---|
| P1 | Write `\n` in string literals as an escape, **never** as a real line break. | Tools sometimes write `\n` as a line break. No compiler accepts that (#279, 2026-11-27). | yes |
| P2 | Iterate over a list of string literals with `for (const char *name : { "a", "b" })`, not with `const String &`. | GCC/Clang: `-Werror=range-loop-construct`, every iteration makes a copy (#207, #228, #237). | yes |
| P3 | Do not use the identifiers `near`/`far`. | Macros in the Windows headers of MinGW ("Template w/ GCC") (#214). | yes |
| P4 | `static` helper functions in `.cpp` files get a file prefix (`_csv_format_cell_text`, not `_cell_text`). | SCU joins all `.cpp` files of a folder into one unit, so equal names collide (#214). Tests live in their own `namespace`s and are exempt. | yes (new names only) |
| P5 | A variable that is only filled by `std::move` (for example to free something outside a lock) must be used explicitly afterwards: `old.clear();`. | Clang: `-Werror,-Wunused-but-set-variable` (#386, release CI 2026-11-28). | yes |
| P6 | Match signedness in comparisons (`int` with `int`, `uint32_t` with `uint32_t`, casts visible). | GCC: `-Werror=sign-compare` (#278). | - |
| P7 | No arithmetic between an enum and a float: write `float(Variant::VARIANT_MAX)` instead of `Variant::VARIANT_MAX` in divisions. | GCC/Clang: `-Werror=deprecated-enum-float-conversion` (#257). | - |
| P8 | Put code that needs `RenderingDevice` in `#ifdef RD_ENABLED`. Put code that needs optional modules in `#ifdef MODULE_<NAME>_ENABLED`. | Platforms without RD and the minimal template (#207, #214). | - |
| P9 | Do not assume threads. The web has builds without threads. Switch libraries with their own thread configuration (libvpx) accordingly. | Web "Template w/o threads" (#214). | - |
| P10 | Free resources in `finish()`/destructors: clear lists, `memdelete` nodes, leave no global `Ref`s behind. | ASan/LSan in "Editor with ... sanitizers" (#214, #375). | - |
| P11 | Change upstream files only minimally and comment the spot. Prefer an own file. | Merge conflicts during sync. The upstream warning level also applies to our lines. | - |
| P12 | Do not use identifiers that are macros in system headers of a platform: `PAGE_SIZE`/`PAGESIZE` (`limits.h` of Emscripten/musl), `linux`/`unix` (GCC/Clang). Name constants with a file prefix (`SQLITE_TABLE_PAGE_ROWS`). | Web editor: `expected unqualified-id` at `static constexpr int PAGE_SIZE` (#419, release dry run 2026-11-28). | yes |
| P13 | A new test folder under `tests/` goes into the test list of `scu_builders.py`. | SCU builds compile only the listed folders: `undefined symbol: ForceLink::force_link_test_...` in the sanitizer editor (#436, #443; CI 2026-11-28). | yes |
| P14 | A variable that is only read in one `#ifdef` branch (for example `THREADS_ENABLED`) gets `[[maybe_unused]]` or moves into the branch. | Web without threads: `unused variable` with `-Werror` (`files_manifest.cpp`, CI 2026-11-28). | - |
| P15 | A range-for over values of a class type binds a reference: `for (const String &path : { a, b })`. A list of string literals stays `const char *` (P2). | Clang: `-Werror,-Wrange-loop-construct`, every iteration copies (`test_data_table.cpp`, release CI 2026-12-08). | yes |
| P16 | A `static inline SafeNumeric<T>` or `SafeFlag` member gets an initializer: `live_count{ 0 }`. | GCC finds no default constructor for the bare declaration (`data_table_codec.h`, release CI 2026-12-08). | yes |
| P17 | A nested struct used as a `static inline` array of its outer class has no default member initializers. Static storage is zero. | GCC needs the initializers before the outer class is complete (`data_tree_adapter.h`, #476, release CI 2026-12-08). | yes |
| P18 | Inside a braced list, write a string as one literal, never as two literals side by side. Octal escapes end a hex escape without a split. | Clang: `-Werror,-Wstring-concatenation` (`test_data_table_view.cpp`, #557, release CI 2026-12-08). | yes |
| P19 | A test that includes an editor header is inside `#ifdef TOOLS_ENABLED`. | Export templates build the tests without the editor (`test_resource_data_transfer.cpp`, #497, release CI 2026-12-08). | yes |
| P20 | No arithmetic between two enum types: `Control::FlexAlign(int(Control::FLEX_ALIGN_START) + int(align_items))`. | GCC: `-Werror=enum-conversion` (`flex_container.cpp`, release CI 2026-12-08). | yes |
| P21 | A header function that sorts a `LocalVector` or `Vector` given by the caller is `_NO_INLINE_` when a caller can pass a list of known size. | GCC `-O3` inlines the sort and reports `-Werror=aggressive-loop-optimizations` in `sort_array.h` (`data_table_row_ranges.h`, release CI 2026-12-08). | - |
| P22 | Check an enum parameter against a `_MAX` value of its enum, or cast it: `ERR_FAIL_INDEX(int(p_corner), 4)`. | Clang: an enum with 2, 4 or 8 values cannot hold the limit, `-Werror,-Wtautological-constant-out-of-range-compare` (`achievement_popup.cpp`, release CI 2026-12-08). | yes |
| P23 | A flag of an enum with a 32 or 64-bit type is cast in a conditional: `cond ? uint32_t(FLAG_COLUMN_MAJOR) : 0u`. | GCC: `enumerated and non-enumerated type in conditional expression`, `-Werror=enum-conversion` (`data_table_binary.cpp`, release CI 2026-12-08). | yes |
| P24 | A test that includes a `physics_2d/` or `physics_3d/` header wraps that part in `#ifndef PHYSICS_2D_DISABLED` / `#ifndef PHYSICS_3D_DISABLED`. | The Linux minimal template builds the tests with `disable_physics_2d=yes disable_physics_3d=yes`: `undefined reference to PhysicsDirectSpaceState2D` (`test_physics_intersect_rays.cpp`, release CI 2026-12-08). | yes |
| P25 | A `thread_local` member with a constructor (`String`, `Vector`, `Ref` ...) is declared `static thread_local` in the header and defined in the .cpp, never `inline`. Pointers, `bool`, `int` and enums may stay `inline`. | MinGW GCC: `multiple definition of TLS init function for DataTable::last_load_error` (`data_table.h`, release CI 2026-12-08). | yes |
| P26 | A test that uses YAML or TOML (`"yaml"`, `"yml"`, `"toml"`, `FORMAT_YAML`, `FORMAT_TOML`) wraps it in `#ifdef MODULE_YAML_ENABLED` / `MODULE_TOML_ENABLED` (include `modules/modules_enabled.gen.h`) or skips it at run time with `has_format_implementation()`. Allowed without a guard: pure name mappings (compared with `==`/`!=`, a `case` label, a call with `extension` in its name), expected `ERR_UNAVAILABLE`, and a block that registers its own implementation in the slot (`register_format()`). | The minimal template builds the tests with `modules_enabled_by_default=no`: `No DataTable format writes ...yaml` (`test_data_table_array.cpp`, release CI 2026-12-08). | yes |
| P27 | The C# glue (`modules/mono/glue/**`) and `Godot.NET.Sdk` build with warnings as errors in CI: no static members on generic types (CA1000), no type names as identifiers such as `Object`, `String`, `Int` (CA1720), unless a scoped `[SuppressMessage(..., Justification = "...")]` explains why. Check with `python truely/ci_local.py <changed .cs files>` (runs `build_assemblies.py --werror`) or `--full`. | The CI step "Build .NET solutions" runs `build_assemblies.py --werror` (MSBuild `TreatWarningsAsErrors=true`): CA1000 and CA1720 in GodotSharp (Linux "Editor w/ Mono", release CI 2026-12-08). | ci_local |
| P28 | Socket clients in tests: `STATUS_CONNECTING` is still alive. Only `STATUS_CONNECTED` reads; anything else (error, none) closes. A helper that compares `get_status() != StreamPeerTCP::STATUS_CONNECTED` (or `StreamPeerUDS`) must handle `STATUS_CONNECTING` in the same function (poll again). Exempt: a function that works on a `StreamPeerTLS`, whose stream was already connected. | macOS finishes a localhost connect only on a later poll: the HTTPServer test helper treated the client as closed, every request timed out (`test_http_server.cpp`, macOS editor unit tests, release CI 2026-12-08). | yes |
| P29 | A test that creates a control registered only inside `#ifndef ADVANCED_GUI_DISABLED` in `scene/register_scene_types.cpp` (`RichTextLabel`, `SplitContainer`, `CommandConsole`, `StatisticsView`, the achievement controls ...) wraps that part in `#ifndef ADVANCED_GUI_DISABLED`. Expected counts are computed from what the build contains (core formats plus `MODULE_<NAME>_ENABLED`), never a lowered constant. A check that measures text (column widths, string sizes) needs `MODULE_TEXT_SERVER_FB_ENABLED` or `MODULE_TEXT_SERVER_ADV_ENABLED`: the dummy text server measures every text as empty. | The minimal template builds the tests with `disable_advanced_gui=yes`: the class compiles but is not registered, so its signals and theme are missing (`Attempt to connect nonexistent signal 'text_submitted'` of `CommandLine`, `StatisticsView` column widths 56 = 56, `test_statistics_server.cpp`, `python truely/ci_local.py --full` 2026-12-08). | yes (controls) |
| P30 | A local variable, range-for variable or lambda parameter in a member function never has the name of a field of its class or of any base class, private fields included (`Node::data`, `CanvasItem::visible`, `Button::icon`, `OptionButton::current`). Static member functions and local structs are exempt. | GCC builds with `-Werror=shadow` and counts private base fields; MSVC does not warn. The 0.3.1 release CI failed on `data`, `visible`, `current` and `icon` in `SubtitlesDock` and the input option buttons (#780). | yes |
| P33 | A new class or method of ours must not have the name of a Godot 3 entry in `editor/project_upgrade/renames_map_3_to_4.cpp` (`class_renames`, `gdscript_function_renames` and the C# lists). If it has, remove that entry with a comment that names our class, never rename a Godot type. | CI step "Test project converter" (`--validate-conversion-3to4` in an empty project) fails: `Class "TextFile" exists in Godot 4, so it cannot be renamed to something else` (release CI round 8, 2026-12-08). `ci_local.py --full` runs the same check after the glue. | no (`--full`) |
| P31 | A test that names or creates a class which `register_core_types.cpp`, `register_server_types.cpp` or `register_scene_types.cpp` registers only inside `#ifdef MODULE_<X>_ENABLED` wraps that part in the same guard (and includes `modules/modules_enabled.gen.h`). | The minimal template builds without modules: `TextureStreamingSettings` is not registered, so `ClassDB::get_parent_class()` is empty (0.3.1 release CI, `test_settings_base.cpp`, #751). | yes |
| P32 | A `static` helper function that is only called inside an `#if`/`#ifdef`/`#ifndef` block stands inside the same block. | GCC/Clang: `-Werror=unused-function` when the guard is off, for example in the Linux minimal template (`test_clock_label.cpp`, #790, release CI 0.3.2) or in the web builds without threads (`csv_request.cpp`, #879, release CI 0.3.3). The same stage "Syntax check" of the CI finds it with the compiler. | yes |
| P35 | The size of a C array is `std_size(array)` of `core/typedefs.h`, never `std::size()`. Any other `std::` name that `core/typedefs.h` does not bring along gets its own `#include` in the file or in its own header, or the engine's own type (`LocalVector`, `SortArray`, `MIN`, `Callable` ...). | GCC/Clang on Linux: `'size' is not a member of 'std'`. On Windows MSVC and MinGW get `<iterator>` through other headers, so no local build shows it (`test_extension_api_dump.cpp`, all six red jobs of `Truely0.4.0-Dev1`, 2026-12-23). | yes (`std::size()` and its family in the whole file, other names in new lines) |
| P36 | In `tests/` and `modules/*/tests/`, `set_editor_hint(true)` stands inside `#ifdef TOOLS_ENABLED`, and checks of argument names (`get_builtin_method_argument_name()`, `arguments[0].name`) inside `#ifdef DEBUG_ENABLED`. Guard only these lines when the rest of the test works without them. | Linux minimal template (`target=template_release`): argument names are `arg1`, `arg2`, and `is_editor_hint()` stays `false` (`test_array.cpp`, `test_transition_screen_tweener.cpp`, #2718, `Truely0.4.0-Dev2`, 2026-12-23). The local test build is an editor and has both. | yes |

---

## 3. Tests

| Rule | Reason (evidence) |
|---|---|
| Tests that need nodes with servers (`TileMapLayer`, `Window`, viewports) have `[SceneTree]` in their name. | Without the SceneTree setup they crash in CI. |
| Tests for optional formats/modules (YAML, TOML, Ogg, JPG, WebP, 3D) go in `#ifdef MODULE_<NAME>_ENABLED` or matching guards. | "Minimal template (everything disabled)" builds without them (#237, #375). |
| Add new test folders to the SCU folder list in `scu_builders.py`. | SCU build "Editor with doubles and GCC sanitizers" (#223, #278). |
| Write test data to `user://` and create the folder first (`DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir())`). | Fresh CI machines do not have it (#207). |
| Keep memory clean in tests: free nodes only after the arguments that reference them are built. No `has()` on a `TypedArray<T>` with a foreign type. | Sanitizer: use-after-free and error messages as test failures (#251). |
| Make no assumptions about operating system measurements (for example that peak memory is at least current memory). | Differences between Linux, macOS, BSD (#214). |

---

## 4. Docs and C#

| Rule | Reason (evidence) |
|---|---|
| After every API or doc change run `--doctool` and commit the result. `git status` must be empty afterwards. | CI fails on a doctool diff. |
| In class reference XML write `>` as `&gt;` (also in code examples). | doctool writes it that way, otherwise there is a diff (#48). |
| No methods or properties whose C# name hides a member of `System.Object` or `GodotObject` (`get_type` -> `GetType`, `to_string`, `equals`, `get_hash_code`). Example: `get_port_type` instead of `get_type`. | C# `CS0108` with `--werror` when building the assemblies (#255). |
| BBCode in doc XML that is copied into C# comments must give valid XML (no bare `<` or `&`). | C# `CS1570` (#276). |
| Words that codespell "corrects" but are right (format keywords): add them to the codespell ignore list, do not rename them. | codespell rewrote the ASS keyword `Dialogue` (#233). |

---

## 5. Release

| Rule | Reason (evidence) |
|---|---|
| Before `truely/release.ps1`: the development pipeline is green on the commit of `truely-godot-engine` to be released. | On 2026-11-28 the release CI on `truely-godot-engine-releases` found a Clang error (P5) that nobody saw locally. |
| The version commit (`truely/version.txt`) has no `[skip ci]`. Otherwise CI does not start after `release.ps1`, and you must start it with `gh workflow run runner.yml --ref truely-godot-engine-releases`. | 0.2.2 (2026-11-28): push to `truely-godot-engine-releases` without a CI run. |
| Very large debug builds (ASan + UBSan, double, dev) can push `.text` over 2 GB (mold: "relocation ... out of range"). Use `optimize=debug` (-Og) in the sanitizer job. | 0.2.2 (2026-11-28): release CI, job "Editor with doubles and GCC sanitizers", twice. |
| `cxxflags=-fno-sanitize=...` does not work. | `detect.py` appends the sanitizer flags after the user flags, and the last flag wins. |
| TSan reports races in upstream code that only appear through new tests (for example load progress in `load_threaded_get_status()`). Suppress them by function name in `misc/error_suppressions/tsan.txt` with the comment `# Truely:`. Fix races in own code. | 0.2.2 (2026-11-28): `TransitionScreen` test, job "Editor with ThreadSanitizer". |
| Raise `truely/version.txt` before the release (PATCH for fixes, MINOR for features). `truely/godot-status.txt` matches the Godot base. | The script stops if the tag already exists. |
| Release builds run without the SCons cache. | The cache delivered old objects with an old version header. |
| The `workflow_run` of "Truely Release" reports the default branch as `headSha`, not the release commit. | Match runs by time, not by SHA (0.2.0). |
| Set up cross toolchains (arm32: `gcc` -> `arm-linux-gnueabihf-gcc` via `PATH`) only **after** `godot-deps`. | pip builds `zstandard` for new Python versions from source with the `gcc` from `PATH`. The cross gcc does not know `-mno-omit-leaf-frame-pointer` (#419, dry run 2026-11-28). |
| Every job that calls `gradlew` in `platform/android/java` needs `godot-deps` (SCons in `PATH`), even if it only packs finished libraries. | `lib/build.gradle` looks for `scons` at configure time: "Unable to find executable path for the 'scons' command" (#419). The log line `digest-mismatch: error` is only a parameter of `download-artifact`, not the error. |

---

## 6. Runs and caches

| No. | Rule | Reason |
|---|---|---|
| P34 | **Every run is named `Truely<version>-<kind> (<what>)`,** also after a push or another run. No emoji, no commit hash of 40 characters. `pipeline_lint.py` checks the `run-name` of every workflow that is not only called by another one. | The list of runs showed "🔗 GHA" or the last commit message. |
| P34 | The version in the workflows is the one of `truely/version.txt`. Raise both with `python truely/pipeline_lint.py --set-version <x.y.z>`. | A `run-name` can read no file. The lint stops an old number, also when only `version.txt` changes. |
| - | Development pipeline: `Truely<version>-Dev<N> (#<issue> #<issue>)`, for example `Truely0.4.0-Dev1 (#123 #193 #207 #238)`. `dev-pipeline.py` makes it: version of `truely/version.txt`, highest Dev number of that version + 1 (`--repair` after a red run: the same number), issues merged since the last development run. | One look shows the build and its features. |
| - | The engine of a development run shows the name of the run plus the commit: `Truely0.4.0-Dev4 (Godot 4.8.0-stable-dotnet) [837078339]`. The action `truely-stage` sets `TRUELY_STAGE` for it: `godot-build` runs it, and so must a job that calls SCons without `godot-build`. The name of the run has no commit. | A build says which run it comes from (#2719). |
| - | Other runs by hand: `-f name="#944"` fills the brackets. Without it they show the branch. | GitHub expressions cannot cut a text, so a commit hash would have 40 characters. |
| - | Only the full CI is named `-FullCI (`. A typed name cannot make another kind of run look like it. | `truely_release.yml` starts on the workflow **name** (`🔗 GHA`, never rename it) and then reads the **run name**: only `-FullCI (` releases. |
| - | A macOS or iOS job of a development run that got no runner is "not tested", not red. The full CI and the release stay strict. | GitHub cancels a job that waits 15 minutes for a runner (2026-12-18, 2026-12-23). The next run tries it again. |
| - | A run reads caches of its own branch and of the default branch, never of another one. | [GitHub docs](https://docs.github.com/en/actions/reference/workflows-and-actions/dependency-caching). The development pipeline runs on `truely-godot-engine`, so its caches help every branch. |
| - | All caches together stay below 10 GB. Runs of one feature save none, delete the caches of finished branches. | GitHub removes the oldest ones, then a build starts from zero (Windows editor: 5 min with a cache, 99 min without). |

**Names by start**

| Start | Name |
|---|---|
| `dev-pipeline.py` | `Truely0.4.0-Dev1 (#123 #193)` |
| `dev-pipeline.py --feature-tests` | `Truely0.4.0-Tests (#944 *[Tag]*)` |
| Push to `truely-godot-engine-releases` | `Truely0.4.0-FullCI (truely-godot-engine-releases)` |
| `runner.yml` by hand, without input or with `pre-release` | `Truely0.4.0-FullCI (<branch>)`, `Truely0.4.0-PreRelease (<branch>)` |
| Release after a full CI | `Truely0.4.0-Release (Truely0.4.0-FullCI (truely-godot-engine-releases))` |
| The same after any other or a red run, builds nothing | `Truely0.4.0-ReleaseSkipped (<name of that run>)` |
| The same when `truely-godot-engine` has the next version already | `Truely0.4.0-FullCI (truely-godot-engine-releases), Release` |
| Release by hand | `Truely0.4.0-Release (<ref>)`, `-ReleaseDraft`, `-ReleaseDryRun`; input `version` for a `ref` of another version, `name` instead of a commit hash |
| Release update | `Truely0.4.0-ReleaseUpdate (run 123)`; input `version` for an older release |
| One platform by hand | `Truely0.4.0-Web (<branch>)`, also `-Android`, `-iOS`, `-macOS`, `-visionOS`, `-StaticChecks` |
