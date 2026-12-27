# Truely Engine Conventions

Rules for code and issues in this engine fork. Read this before writing code or opening an issue.

- How features are built (class kinds, layers, server API, data-oriented design): [`ARCHITECTURE.md`](ARCHITECTURE.md).
- What CI additionally requires (GCC/Clang, SCU, sanitizers, minimal template, doctool, C#): [`PIPELINE-CONVENTIONS.md`](PIPELINE-CONVENTIONS.md).
- The workflow (branch, build, test, merge): [`FEATURE-WORKFLOW.md`](FEATURE-WORKFLOW.md).
- Branches and remotes: [`README.md`](README.md).

---

## 1. Code

### 1.1 Basic rules

| Rule | Meaning |
|---|---|
| **Right class kind** | Every part of a feature uses the fitting kind. Data is a `Resource`. Runtime state is a `RefCounted` playback. Shared state is a server (C++ singleton like `AudioServer`). A `Node` is only a thin link to the scene. The pattern is Resource + Playback + Node, like `AudioStream` + `AudioStreamPlayback` + `AudioStreamPlayer`. Rules with examples: [`ARCHITECTURE.md`](ARCHITECTURE.md). |
| **The C++ object is the API** | Methods, properties, signals and enums are bound in `_bind_methods()`. GDScript sees them directly. C# gets them through the generated glue. |
| **Documentation is part of the work** | Every class has a class reference in `doc/classes/<Class>.xml` or `modules/<module>/doc_classes/`. The pre-commit hooks `doc-status` and `make-rst` must pass. Usage is described in the [wiki](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki). |
| **Two languages** | Every feature is played in **GDScript and C#**, with a **Mono build** (test project [truelymostwanted-godot-engine-testing](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine-testing)). |
| **Cross-platform and web** | Design every feature for Windows, Linux, macOS, Android, iOS **and the web export**. Think about usability and performance per platform.<br>The web export is single-threaded by default. It has files only in `user://` (IndexedDB, saved asynchronously) and in the PCK. It has no executable folder, no processes and little memory.<br>What works differently, runs slower or is missing on a platform stands in DOCS of the feature, in the line "Platforms". |
| **Engine code style** | Tabs, clang-format, `p_` for parameters, `r_` for return parameters, no exceptions (`disable_exceptions=yes`), C++17. |
| **Text formats** | One module per format (`modules/ini`, `csv`, `xml`, `yaml`, `toml`, `json`) with the same class names: `<Format>Serializer`, `<Format>Deserializer`, `<Format>Reader`, `<Format>Writer`, `<Format>Options`.<br>Value -> text: `TOMLSerializer.serialize(value, options = null) -> String`, `serialize_to_file(path, value, options = null)`. Text -> value: `TOMLDeserializer.deserialize(text, type, options = null)`, `deserialize_from_file(path, type, options = null)`, `deserialize_into(text, target)`. `try_...` gives a `DataResult` with the error and its line, `request_...` works on a thread.<br>The file as a resource is the class `INI`, `CSV`, `XML`, `YAML` or `TOML`: a `TextFile` with `text` and the read-only `data` (#879). `JSON` is Godot's class.<br>No names like `resource_to_x` or `x_to_resource` (#68, #73). |
| **Thread safety** | Where loader threads or OS callbacks are involved, use locks (`Mutex`, `RWLock`). Emit signals on the main thread (`call_deferred`).<br>**Never** call `ERR_*`, `WARN_*` or `print_*` while holding a lock: printing takes the global lock (TSAN error #60). Collect errors under the lock and print them after releasing it.<br>No `ResourceLoader::load()` in a `WorkerThreadPool` task that waits for itself (#9: use its own `Thread`). |
| **Upstream-friendly** | Prefer new files over big changes in existing files. This keeps the sync with Godot (`sync-upstream.ps1`) free of conflicts. |
| **Add, don't replace** | In the long term this becomes an own, improved engine. Until its real release: **minimal destruction, additive features**.<br>New APIs are built independently of Godot's design (own names, own data model) and connected through adapters.<br>Godot APIs that they replace are only marked **deprecated** in the class reference (with a pointer to the new API). They are not removed or rebuilt. Example: `TranslationServer` -> `TextLocalizationServer` (#339).<br>Active migration and overrides in the Godot core come only with the release of the own engine version.<br>**Exception:** Godot's data structure under the hood may be rebuilt if the existing API stays and is only extended (same methods and signals, new ones added, data models partly as `Resource`) and the rebuild gives a clear gain (performance, editing in the inspector). Example: `InputMap` with `InputAction` resources and layers (#172, #191). |

### 1.2 Names

| Where | Style | Example |
|---|---|---|
| C++ classes | `PascalCase` | `TTSServer`, `TTSPersona` |
| Methods, properties, signals | `snake_case` | `speak()`, `default_persona`, `utterance_started` |
| Booleans | property without `is_`, getter `is_*` | `mute`, `borderless` -> `is_mute()` |
| Enums | type `PascalCase`, values `UPPER_SNAKE_CASE` | `UtteranceEvent::UTTERANCE_STARTED` |
| Files | `snake_case` | `servers/tts/tts_server.h` |
| Project settings | `area/group/name` in `snake_case` | `filesystem/resources/preloads` |
| C# (automatic) | `PascalCase` | `TtsServer.Speak()`, `DefaultPersona`, `UtteranceStarted` |

### 1.2a Naming and types of the API

Check this table before the first commit of a new API.

| Rule | Content | Example |
|---|---|---|
| **Descriptive names** | The name says what the method does and with what. No short forms, no foreign words ("logic", "select", "insert"). | `create_folder_prefix()` instead of `create_folder_logic()`, `find_resources()` instead of `select()` |
| **Godot verbs** | `add_*`/`remove_*`, `register_*`/`unregister_*`, `has_*`, `get_*`/`set_*`, `is_*`, `find_*`, `get_*_count()`. Pairs are symmetric. | `register_noise`/`unregister_noise`, `get_entry_count()` |
| **Return value in the name** | If a method returns names, IDs or paths, the name says so. | `get_dirty_setting_names()`, `resolve_voice_id()`, `get_file_paths()` |
| **"save"/"load" only with a file** | `save_*`/`load_*` read or write files. Text into a string: `to_text()`. From a string: `load_from_text()`. | `to_text(FORMAT_JSON)` instead of `save_as_json()` |
| **Acronyms** | Uppercase in class names, like in Godot (`JSON`, `XMLParser`, `PCKPacker`, `HTTPRequest`). C# turns them into `Tts...`, `Pck...` automatically. | `TTSServer`, `PCKPackage` |
| **Reuse engine names** | If Godot already has the concept, use the same name. | `max_polyphony`, `switch_to_clip`, `filter_clip`, `is_bus_mute` |
| **No name conflicts** | No class name that equals or is easily confused with an engine class. Run `grep -rn "class <Name>\b" core scene servers modules editor` first. | not `TextureAtlas` next to `AtlasTexture` |
| **No data type in the name** | One element is singular, a collection is plural, whether it is a list, array or dictionary. Never append the container type (`List`, `Array`, `Dict`, `Set`). | `TtsPersona` / `TtsPersonas` instead of `TtsPersonaList`<br>Existing names with such a suffix are renamed with a deprecated alias, not silently. | |
| **Enums instead of strings/bools** | A fixed choice is an enum: type `PascalCase`, values with prefix `UPPER_SNAKE_CASE`, `*_MAX` at the end, never renumber values. | `SettingsServer.TextFormat.TEXT_FORMAT_JSON`, `resolve_safe(path, ACCESS_WRITE)`<br>A bool parameter whose meaning is not readable at the call site becomes an enum. |<br>Bind enum values also in signal arguments and virtual methods. | |
| **No magic numbers** | Special values like `-1` get an enum value. | `APPLY_PHASE_NONE = -1` |
| **Constants vs. enum prefix** | A constant must not look like a value of an enum in the same class. | `TEXT_LAYOUT_VERSION` instead of `FORMAT_VERSION` next to `Format` |
| **Typed options** | No `options: Dictionary`. Options are a `Resource` with typed properties (`TOMLOptions`, `DataMapperOptions`). A parameter with default `null` means the values of the Project Settings, `new()` the defaults of the class. | `TOMLSerializer.serialize(item, options)`<br>Options that every format shares are an object inside (`TOMLOptions.mapping` is a `DataMapperOptions`), no base class. | |
| **Typed results** | Several result values: use an own `RefCounted` class instead of a `Dictionary`. | `FilesManifestValidation`, `PCKPackageEntry`<br>Exception: the same shape as an existing engine method (`OS.get_memory_info()`, `DisplayServer.tts_get_voices()`). | |
| **Typed parameters** | Use engine types instead of `Resource`/`Variant` where possible (`Noise`, `AudioStream`). | `register_noise(name, noise: Noise)`, `type_hint: StringName`<br>`Variant` only with a documented reason (for example an `AudioStream` or a path for late loading). |<br>Identifiers and class names are `StringName`. | |
| **Inspector or server** | What is edited in the inspector and saved as `.tres` is a `Resource` (properties with hints: `PROPERTY_HINT_FILE`, `DIR`, `ENUM`, ranges). | `AudioMixerChannel` (Resource) + `AudioMixerServer`<br>Runtime state, registrations and flow belong in the server (C++ singleton). Return or helper objects without storage are `RefCounted`. | |
| **Named exception: `DataMapper`** | `DataMapper` (`core/io/data_mapper.*`) is a core singleton like `ClassDB`, **not a server**: it runs nothing, owns no devices and no flow. Its converter list is a registry read by many parts, so "registrations belong in a server" does not apply. | `DataMapper.register_converter(type, to_values, from_values)` | |
| **Parameters are not global functions** | Parameter names must not shadow GDScript builtins (`load`, `save`, `print`, `range`). | `loader: Callable` instead of `load: Callable` |
| **Text formats** | A format is a module; the core knows no list of formats. | `modules/toml/register_types.cpp` registers the classes, one `ResourceFormatLoaderTextData` and `ResourceFormatSaverTextData` for its class and file endings, `TextValues::register_format()` for the text of settings and catalogs, and `EditorDataFormats::register_format()` for the docks. |<br>Module off: the classes do not exist, `load()` fails with an error, the format is missing in the dialogs. Nothing outside the module names its classes without `#ifdef MODULE_X_ENABLED` or a lookup in `ClassDB`. |<br>The data level works on plain values and typed objects through `DataMapper`; no format has a mapping of its own. | |
| **Unreleased API** | Rename without compatibility aliases as long as the feature is not released. Every rename updates: doc XML, wiki (class and guide page), examples and tests in GDScript and C#. | — |

Checklist for new APIs (before the first commit):

- Names follow the table.
- The conflict `grep` is done.
- No `Dictionary` options.
- No strings for fixed choices.
- Inspector hints are set.
- Signal and virtual types are bound.

### 1.3 Structure of a server

```cpp
// servers/tts/tts_server.h
class TTSServer : public Object {
	GDCLASS(TTSServer, Object);
	static TTSServer *singleton;

protected:
	static void _bind_methods();

public:
	static TTSServer *get_singleton();
	int speak(const String &p_text, const Ref<TTSPersona> &p_persona);
	// ...
};
```

Register it in one of these places:

- `register_core_types()` (`core/register_core_types.cpp`)
- `register_server_types()` (`servers/register_server_types.cpp`)
- the `register_types.cpp` of a module

```cpp
GDREGISTER_CLASS(TTSServer);
Engine::get_singleton()->add_singleton(Engine::Singleton("TTSServer", TTSServer::get_singleton(), "TTSServer"));
```

For every singleton the C# generator creates two types (`modules/mono/editor/bindings_generator.cpp`, `CS_SINGLETON_INSTANCE_SUFFIX`):

- `TTSServer`: a static class with the API, for example `TTSServer.Speak(...)`.
- `TTSServerInstance`: the type of the object, for signals and references.

### 1.4 Resources

- Data types inherit from `Resource` and are registered with `GDREGISTER_CLASS`. This lets you create and save them in the inspector.
- Saved properties have `PROPERTY_USAGE_STORAGE`. Their names become the keys in JSON, INI and CSV.

### 1.5 Glossary

- New terms (classes, servers, workflow terms) get an entry in [`GLOSSARY.md`](../GLOSSARY.md) in the same pull request.
- If the term is a feature area, also add a line to the file index.

### 1.6 Tests: play first

- **The normal way is to play.** Every edge case in the Acceptance of the FEATURE is tried in the example scene, in the editor and in the game. An error is fixed at once.
- **What only a person can judge** (does it sound clean, does it feel right) is listed for them, never called proven.
- **A C++ unit test** only for what nobody sees or hears: calculation, saving and loading, file formats, threads. 0 to 5 per feature.
- **A crash that was found** gets one test, so it does not come back.
- **One small example scene per feature,** in GDScript and in C#, made to be played. No collection of tests.
- **An existing test stays** and is never loosened.
- **A ticked box of the Acceptance** says what proved it: `(played)`, or the name of the test.

---

## 2. Branches

- **Feature branches are prefixed with their issue number, at least two digits:** `<nn>-<kind>-<short-name>`, all lowercase with hyphens.
  - Issue #1 -> `01-feature-resource-paths-retrieval`
  - Issue #3 -> `03-feature-path-prefix-server`
  - Issue #123 -> `123-feature-...`
  - `<kind>` follows the issue type, for example `feature`, `bugfix`, `files`. A task of a feature has no branch of its own.
- The test project folder and the wiki guide are named after the topic, not the branch. Example: guide `Path-Prefixes`, folder `res://path-prefixes/` (Example + Test, see `FEATURE-WORKFLOW.md` 4.5).
- Feature branches start from `truely-godot-engine`. A feature branch is never deleted (`FEATURE-WORKFLOW.md` 2.5).
- PR branches for contributions to Godot start from `master` (see `README.md`).

---

## 3. Issues

Every piece of work has an issue. The plan of a feature stands in its FEATURE issue, the API and the guide stand in the wiki.

- **Language:** issues, titles, commits and code comments are in **English**. Chat with the person is in German.
- **Forms:** [`.github/ISSUE_TEMPLATE/`](../.github/ISSUE_TEMPLATE), one per issue type. On the CLI, write the body as Markdown with exactly the headings of the form (`## <label>`). Example: FEATURE [#3161](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/issues/3161) with DOCS [#3162](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/issues/3162).

| Type | Title starts with | Form | Label | Child of |
|---|---|---|---|---|
| EPIC | `🧩` | `epic.yml` | `type: epic` | - |
| FEATURE | `✨` | `feature.yml` | `type: feature` | epic or none |
| ENHANCEMENT | `📈` | `enhancement.yml` | `type: enhancement` | - |
| BUGFIX | `❌` | `bugfix.yml` | `type: bugfix` | none: only a mistake in a released version |
| REFACTOR | `♻️` | `refactor.yml` | `type: refactor` | - |
| PERFORMANCE | `⚡` | `optimize.yml`, `performance.yml` | `type: performance` | feature |
| MOCKUP | `🖼️` | `mockup.yml` | `plan: mockup` | feature |
| DOCS | `📄` | `docs.yml` | `plan: docs` | feature |
| CODE | `💻` | `code.yml` | `task: code` | feature |
| UI/UX | `🧱` | `ui.yml` | `task: ui` | feature |
| ART | `🎨` | `asset.yml` | `task: art` | feature |
| AUDIO | `🔊` | `audio.yml` | `task: audio` | feature |
| FILES | `📦` | `files.yml` | `task: files` | feature |

- **PLAYTEST 🎮, REVIEW 🔍 and OBSERVATIONS 👀** are comments of a pull request, not issues (3.3).
- **RESEARCH ✒️ and DECISIONS ❓** are comments of the FEATURE, not issues. They are filled in place. RESEARCH says what exists and what is missing. DECISIONS has one row per question to the person, rows are only added.
- **The FEATURE** holds the whole picture in one text: problem, proposal and acceptance. No code, no class name.
- **DOCS** is the contract: classes, enums, properties, methods, signals and the titles of the guides. **MOCKUP** is the look, only with a user interface.
- **Approval:** the person sets DOCS and MOCKUP to `Done`. `Done` on DOCS approves the text of the FEATURE too.
- **The data and the names** stand in DOCS, then on the class pages of the wiki. **The files** stand in a task once it is done (3.5). There are no issues for them.
- **A refactoring** is a REFACTOR when nobody outside notices it, an ENHANCEMENT when a promise changes. Inside a feature it is a CODE task.
- Older issues may carry other words. What they mean: wiki [Issue-Symbols](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/Issue-Symbols).

### 3.0 Issue titles

- **Title:** the start from the table above, an imperative verb, the user-visible thing, no period.
  - **The symbol alone**, for every type, never the word: `✨ Support large data tables in the editor`, `❌ Fix duplicate keys not shown in the row header`, `📄 Document data tables in the wiki`, `💻 Load tables in the background in the Data Table dock`.
  - The type is the label, the parent is the sub-issue relation.
- **Children are real sub-issues** of their parent, in working order.
- **No header line:** the body starts with the first heading of the form. It names neither its type nor its parent. The tasks of a FEATURE are its sub-issues, their order stands in its table "How do we plan it?", a wait is Blocked by.
- **Release posts** group by label, not by title: ✨ `type: feature` · 📈 `type: enhancement` · 🛠️ `area: editor` · ⚡ `topic: performance` · ⚠️ `flag: breaks-compat`.

### 3.1 Writing

- **Short, simple, direct.** Use bullets, no filler words, one clear line from top to bottom. Every sentence says something.
- **Concrete:** put classes, methods and settings in `code`.
  - Link files and lines: `https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/blob/<commit>/<path>#L10-L20`.
  - Use the commit, not the branch, so the link stays correct.
- **One source:** signatures and behavior stand on the class page in the wiki. Issues and pull requests link them and copy nothing.
- **Pictures:** every feature with a screen has a MOCKUP: a finished picture (PNG, never ASCII) of every screen in every state, in the style of the Godot editor, with English labels. The images lie in the wiki repository under `images/<Guide>/`.
- **Decisions** are rows in the comment DECISIONS ❓ of the FEATURE. The body is always the current state.
- **Measurements** as `Expected | Measured`, with machine and build type.

### 3.2 Comments

- **Write in the first person**, like review comments and additions under Godot issues and PRs.
- **No prefixes** like "(Owner, 2026-11-28)", "Decision (orchestrator, ...)" or "Agent:". GitHub shows the date.
- Comments are for talking. Results and decisions go into the body, DECISIONS ❓ and `## Report` of the FEATURE; findings into the three comments of the pull request (3.3).

### 3.3 Pull requests

The template for every description is [`.github/PULL_REQUEST_TEMPLATE.md`](../.github/PULL_REQUEST_TEMPLATE.md): Changes, API, Tests, Measurements, Not in this PR. A PR shows the **result**. The issue stays the place for the plan.

- **Task:** one commit on the feature branch, no pull request of its own.
- **Feature:** one pull request into `truely-godot-engine`, `Closes #<nr>`, a draft from the first task on. It says what was not compiled or not run, and lists what the common build must prove.
- **Screenshots** come from the playtests and the wiki (`images/<page>/...` in the wiki repository).
  - Embed them with the full URL `https://raw.githubusercontent.com/wiki/TruelyMostWanted/truelymostwanted-godot-engine/images/<page>/<file>.png`.
  - Every UI change has at least one image.
- **Title:** the symbol of its issue (3.0), what the PR does, issue number at the end: `✨ Add timing tools to the Subtitles dock (#443)`. A release or a sync with Godot has no symbol.

**Three comments** are the first ones of a pull request, in this order. PLAYTEST and REVIEW stand on the pull request of an issue with more than one task, OBSERVATIONS on every one where a mistake was found.

| Comment | Content | At most |
|---|---|---|
| `# PLAYTEST 🎮` | `## Goals`: a box per point to play · `## Feedback`: 🟢 works well, 🟡 okay, 🔴 badly | 4,000 characters |
| `# REVIEW 🔍` | `## Code`, `## UI/UX`, `## Tests`: what was compared and what ran, same colours | 4,000 characters |
| `# OBSERVATIONS 👀` | every mistake found before the release, by playing, reading, a test, the build or the pipeline | 6,000 characters |

- Each starts with one line in italics, stands once and is brought up to date in place. A box is ticked when it is proven.
- **One mistake, one observation:** a line `---`, the heading `## Observation <n>`, then exactly ❌ problem, ⚠️ cause, ✅ solution, one or two short sentences each. No observation is dropped.
- ✅ ends with the commit of the fix or the pull request that brought it; without a fix: `Open.` No issue is created for it.
- What is still open before a release becomes a BUGFIX issue.

### 3.4 Rules for all issues and PRs

- **Public and self-contained:** this repository, the wiki and the test project are public.
  - **No references to private repositories:** no names, links, paths or class names from them.
  - An issue justifies itself only through the state of the engine and the goal.
- **Labels:** exactly one `type:`, `plan:` or `task:`, at least one `area:`, 0-3 `topic:`. A task also has its planned size (`size: xxs` to `xxxl`).
  - Engine areas for `area:`: `core`, `scene`, `servers`, `editor`, `modules`, `dotnet`, `platform`, `thirdparty`, `build`, `tests`, `docs`.
- **Feasibility and platforms:** RESEARCH says what exists and what is missing, DOCS what cannot work and what differs per platform (web: one thread, files only in `user://` and in the PCK). It stands there before the plan is approved.
- **Acceptance:** every feature passes the five checks of `FEATURE-WORKFLOW.md`, section 6.
- **Wiki:** class pages (`Class-<Class>`) and guide pages (by topic, for example `Path-Prefixes`), built after the official Godot docs and written from the finished code, before the merge. The contract before the code is DOCS. Details: `FEATURE-WORKFLOW.md`, section 5.
- **Milestone:** every version has one; its description holds the goal.

### 3.5 Tasks

A task (`CODE`, `UI/UX`, `ART`, `FILES`) is written for a person: which problem, which part, what it builds on. It has exactly five sections:

| Section | Content |
|---|---|
| Problem | what is missing today, 1 to 3 bullets |
| Proposal | what this task adds, 1 to 3 bullets |
| Goal | what somebody can do afterwards, 1 to 3 bullets |
| Docs | DOCS of the FEATURE and the classes of its contract this task builds |
| Acceptance | one box per sentence of the Acceptance of the FEATURE this task does, in its words, only its part |

- **Length:** 300 to 1,000 characters, best about 500. Acceptance and link addresses do not count.
- **No files and no lines before it is done.** Then `## How it was done` is added: the steps with links to files and lines.
- **Older tasks** keep their form (Goal, Steps, Files, Needs).

How many tasks a feature gets, by its estimated lines of code:

| Lines of code | Tasks |
|---|---|
| up to 250 | 1 task that does everything: code, UI, example, files |
| up to 500 | 1, or 2 when code and UI are clearly separate |
| up to 800 | about 2 to 3 |
| more | split by area, each task at most 500 lines |

- **Always a task of its own:** ART (new icons, models, sounds) and risky parts such as changes to the core of Godot.
- **Several kinds in one task:** title and label are the kind with the most lines.
