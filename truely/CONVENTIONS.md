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
| **Two languages** | Every feature is tested in **GDScript and C#**, with a **Mono build** (test project [truelymostwanted-godot-engine-testing](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine-testing)). |
| **Cross-platform and web** | Design every feature for Windows, Linux, macOS, Android, iOS **and the web export**. Think about usability and performance per platform.<br>The web export is single-threaded by default. It has files only in `user://` (IndexedDB, saved asynchronously) and in the PCK. It has no executable folder, no processes and little memory.<br>What works differently, runs slower or is missing on a platform goes in the issue under "Platforms". |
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
| **No data type in the name** | One element is singular, a collection is plural, whether it is a list, array or dictionary. Never append the container type (`List`, `Array`, `Dict`, `Set`). | `TtsPersona` / `TtsPersonas` instead of `TtsPersonaList`<br>Existing names with such a suffix are renamed with a deprecated alias, not silently (owner, 2026-11-28). | |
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
| **Unreleased API** | Rename without compatibility aliases as long as the feature is not released. Every rename updates: doc XML, wiki (class and guide page), checks in GDScript and C#. | — |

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

- New terms (classes, servers, workflow terms) get an entry in [`GLOSSARY.md`](../GLOSSARY.md) in the same issue.
- If the term is a feature area, also add a line to the file index.

---

## 2. Branches

- **Feature branches are prefixed with their issue number, at least two digits:** `<nn>-<kind>-<short-name>`, all lowercase with hyphens.
  - Issue #1 -> `01-feature-resource-paths-retrieval`
  - Issue #3 -> `03-feature-path-prefix-server`
  - Issue #123 -> `123-feature-...`
  - `<kind>` follows the issue type: `feature`, `refactoring`, `bug`, `concept`; for tasks `code`, `art`, `ui`, `files`.
- The test project folder and the wiki guide are named after the topic, not the branch. Example: guide `Path-Prefixes`, folder `res://path-prefixes/` (Example + Test, see `FEATURE-WORKFLOW.md` 4.5).
- Feature branches start from `truely-godot-engine`, task branches from their feature branch. None is ever deleted (`FEATURE-WORKFLOW.md` 2.5).
- PR branches for contributions to Godot start from `master` (see `README.md`).

---

## 3. Issues

The model is [godot-proposals](https://github.com/godotengine/godot-proposals/issues/7082): first the problem, then the proposal. An issue contains both the **proposal** and the **plan for the pull request**.

- **Language:** issues, titles, commits and code comments are in **English**. Chat with the user is in German.
- **Templates:** `.github/ISSUE_TEMPLATE/`. On the CLI, write the body as Markdown with exactly the headings of the template (`### <heading>`).

| Kind | Template | Title | Label | Headings |
|---|---|---|---|---|
| New feature | `feature_request.yml` | `FEATURE 📦 Add ...` | `type: feature` | Describe the problem or limitation you are having · Describe the feature / enhancement and how it helps to overcome the problem or limitation · Describe how your proposal will work, with code, pseudo-code, mock-ups, and/or diagrams · Describe the implementation plan · If this enhancement will not be used often, can it be worked around with a few lines of script? · Is there a reason why this should be core and not an add-on in the asset library? · Acceptance criteria · Area · Platforms |
| Refactoring | `refactoring.yml` | `CODE 💻 Rework ...` | `type: refactoring` | Describe the problem with the current code · Describe the target structure and how it solves the problem · Describe how it will look, with code, pseudo-code and/or diagrams · Describe the implementation plan · Does the behavior or the API change? · Acceptance criteria · Area |
| Concept | `concept.yml` | `CONCEPT 💡 Design ...` | `type: concept` | Describe the problem or limitation you are having · Which questions must the concept answer? · Describe the options, with code, pseudo-code, mock-ups, and/or diagrams · Recommendation and the features it leads to · Acceptance criteria · Area |
| Bug | `bug_report.yml` | `BUGFIX 🔨 Fix ...` / `ERROR ❌ Fix ...` | `type: bug` | Tested versions · System information · Issue description · Steps to reproduce · Cause and fix · Logs · Area |
| Organization, tracker | `task.yml` | `TRACKER ⏱️ Track ...` / `CODE 💻 ...` | `type: task` | Goal · Checklist · References |

### 3.0 Issue title prefixes

Legend: wiki [Issue-Symbols](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/Issue-Symbols).

- **Prefix:** every title starts with a role word and its symbol, then the title: `TRACKER ⏱️` · `MILESTONE 🎯` · `FEATURE 📦` (parent) · `CONCEPT 💡` · `CODE 💻` (implementation) · `PERF ⚡` (measurement, optimization) · `TESTS ✅` (unit tests, test-project checks) · `REVIEW 📝` · `PLAYTEST 🎮` · `BUGFIX 🔨` (wrong behaviour) · `ERROR ❌` (error message, exception, crash). All but tracker, milestone and feature are children of a feature and/or concept.
- **Children are real sub-issues** of their parent and are done in the parent's order.
- **Title:** prefix, a verb, the user-visible thing: `FEATURE 📦 Support large data tables in the editor`, `CODE 💻 Load tables in the background in the Data Table dock`, `BUGFIX 🔨 Fix duplicate keys not shown in the row header`, `ERROR ❌ Fix "UndoRedo history mismatch" when setting a row header`.
- **Tag line:** the first line of the body repeats the prefix and links the parent and the legend: `> CODE 💻 · child of #551 · [what the symbols mean](…/wiki/Issue-Symbols)`.
- **Release posts** group by label, not by title: ✨ `type: feature` · 🔧 `type: enhancement` · 🛠️ `area: editor` · ⚡ `topic: performance` · ⚠️ `flag: breaking`.
- **Headings** in issues and comments: `Open Questions`, `Follow-up Questions`, `Thinking`; measurements as `Expected | Measured`.

### 3.1 Writing

- **Short, simple, direct.** Use bullets, no filler words, one clear line from top to bottom. Every sentence says something.
- **Concrete:** put classes, methods and settings in `code`.
  - Link files and lines: `https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/blob/<commit>/<path>#L10-L20`.
  - Use the commit, not the branch, so the link stays correct.
- **"How it will work"** shows the API as users write it (GDScript, C# if needed). For editor parts add mock-ups or Mermaid diagrams.
- **Sketches:** every issue with editor parts (inspector, dock, dialog, menu, node in the viewport) gets a rough sketch like in [godot-proposals#7082](https://github.com/godotengine/godot-proposals/issues/7082).
  - Use an SVG or PNG image in the wiki repository at `images/concepts/<nr>-<name>.svg`.
  - Embed it in the issue as `![Dock sketch](https://raw.githubusercontent.com/wiki/TruelyMostWanted/truelymostwanted-godot-engine/images/concepts/<nr>-<name>.svg)`.
  - Use grays like the Godot editor, English labels, and only what is needed.
- **"Implementation plan"** lists:
  - **New** (files, classes).
  - **Changed** (files and methods, with a link to the lines).
  - **Steps** in order.
  - What was checked (feasibility) and what does not work per platform (web: one thread, files only in `user://` and in the PCK).
- **Decisions and scope changes** go in the body (the body is always the current state). A comment says briefly what changed.

### 3.2 Comments

- All comments come from the owner's account. **Write in the first person**, like review comments and additions under Godot issues and PRs.
- **No prefixes** like "(Owner, 2026-11-28)", "Decision (orchestrator, ...)" or "Agent:". GitHub shows the date.
- A comment has one purpose:
  - Result: "Implemented in #123: ..."
  - Decision: "I went with B, because ..."
  - Finding: "The table rebuilds every row on each change: 104 ms with 2000 segments."
  - Question.
- Write results with measurements and checks as bullets. Put long logs in `<details>`.

### 3.3 Pull requests

The template for every description is [`.github/PULL_REQUEST_TEMPLATE.md`](../.github/PULL_REQUEST_TEMPLATE.md).

The model is [godot#99404](https://github.com/godotengine/godot/pull/99404), with a somewhat stricter structure. A PR shows the **result**. The issue stays the place for problem and plan.

```markdown
<One or two sentences: what this PR adds or changes.>

Closes #<nr>

<Main screenshot of the result>

## Changes
- <user-visible change>, with a screenshot below the point if it is a UI change
  - <detail>

## API
<New and changed classes, methods, properties, signals, settings; GDScript snippet.>

## Tests
- Unit tests: <n>/<n>
- Test project: `res://<guide>/` Example and Test in GDScript and C#
- Editor playtest: `pt_<nr>` <n> checks, no ERROR lines

## Measurements
| Action | Before | After |

## Not in this PR
- <what is left out, and why> (empty for release mandates: everything goes in)
```

- **Screenshots** come from the playtests and the wiki (`images/<page>/...` in the wiki repository).
  - Embed them with the full URL `https://raw.githubusercontent.com/wiki/TruelyMostWanted/truelymostwanted-godot-engine/images/<page>/<file>.png`.
  - Every UI change has at least one image.
- **Title** like commits: what the PR does, issue number at the end (`Subtitles dock: timing tools (#443)`).

### 3.4 Rules for all issues and PRs

- **Public and self-contained:** this repository, the wiki and the test project are public.
  - **No references to private repositories:** no names, links, paths or class names from them.
  - An issue justifies itself only through the state of the engine (problem with code locations) and the proposal.
- **Labels:** exactly one `type:`, at least one `area:`, 0-3 `topic:`.
  - Engine areas for `area:`: `core`, `scene`, `servers`, `editor`, `modules`, `dotnet`, `platform`, `thirdparty`, `build`, `tests`, `docs`.
- **Feasibility:** the "Implementation plan" of every feature issue says what works in the engine and what does not. The result is in the issue before implementation starts.
- **Acceptance:** every feature and refactoring issue ends with these five acceptance checks:

```markdown
- [ ] C++ data structures and API created
- [ ] C#/GDScript bindings created and registered
- [ ] Documentation written (class reference in `doc/classes/` and wiki page: GDScript, C#, GDExtension)
- [ ] Test build on the current platform done (no errors or warnings)
- [ ] Tested in the test project (`res://<guide>/`: Example and Test) with a Mono build, in GDScript and in C#
```

- **Wiki:** class reference pages (`Class-<Class>`) and guide pages (by topic, for example `Path-Prefixes`), built after the official Godot docs.
  - Examples in GDScript, C# and C++ (GDExtension).
  - Details: `FEATURE-WORKFLOW.md`, section 5.
- **Tracker:** bigger efforts get a `[Task] Tracker: ...` with `flag: tracker`. It lists the issues in order and with dependencies.
