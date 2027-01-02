# Architecture of the Truely engine

How features are built in this fork. Read it before you design a new feature, and use the checklist in section 8 for the issue.
The rules come from the architecture of the Godot engine.

Each rule has two short examples: **Godot** (the model in the engine code) and **Truely** (the same rule in our code).

Code style, names and issues: [`CONVENTIONS.md`](CONVENTIONS.md). CI rules: [`PIPELINE-CONVENTIONS.md`](PIPELINE-CONVENTIONS.md).
Checklist for new features: [section 8](#8-checklist-for-new-features).

| Section | Content |
|---|---|
| [1. Layers](#1-layers-and-dependencies) | Dependencies, editor code, optional modules |
| [2. Class kinds](#2-which-class-kind-for-what) | Resource, Playback, Node, Server, Registry, Editor plugin |
| [3. Server API](#3-servers-as-api-endpoints) | RIDs, memory in the server, threads |
| [4. Data-oriented](#4-data-oriented-under-the-hood) | Arrays instead of objects, containers, dirty flags, measuring, layout |
| [5. Code level](#5-code-level) | one statement per line, single responsibility, separation of concerns, contracts, virtuals, notifications |
| [6. Editor](#6-editor) | Undo/redo, inspector plugins |
| [7. Editor docks](#7-editor-docks) | Dock class, plugin pattern, lifetime, file system, large lists, sizes |
| [8. Checklist](#8-checklist-for-new-features) | Questions before implementation |

---

## 1. Layers and dependencies

### 1.1 Dependencies point only downwards

- Order: `core` → `servers` → `scene` → `editor`.
- A layer knows only the layers below it.
- Servers know no nodes. Runtime code knows no editor.
- The pre-commit hook `validate-includes` checks part of this.

**Godot** · `servers/physics_2d/physics_server_2d.h`: only `core` and its own server.

```cpp
#include "core/object/ref_counted.h"
#include "servers/physics_2d/direct_states/physics_direct_body_state_2d.h"
#include "servers/physics_2d/direct_states/physics_direct_space_state_2d.h"
#include "servers/physics_2d/physics_server_2d_enums.h"
#include "servers/physics_2d/physics_server_2d_types.h"
```

**Truely** · `servers/audio/audio_server.h` (with fork extensions): the same.

```cpp
#include "core/templates/safe_list.h"
#include "core/variant/variant.h"
#include "servers/audio/audio_bus_layout.h"
#include "servers/audio/audio_effect.h"
```

### 1.2 Editor code only with `TOOLS_ENABLED`

- Editor parts live in `editor/` or `modules/<module>/editor/`.
- They are compiled only in the editor build. Export templates do not contain them.

**Godot** · `modules/gridmap/register_types.cpp`

```cpp
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_VIRTUAL_CLASS(GridMapEditorPlugin);
		EditorPlugins::add_by_type<GridMapEditorPlugin>();
	}
#endif
```

**Truely** · `modules/flow_graph/register_types.cpp`

```cpp
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorPlugins::add_by_type<FlowGraphEditorPlugin>();
		EditorPlugins::add_by_type<FlowGraphFormatsEditorPlugin>();
	}
#endif
```

### 1.3 Modules are optional

- Code that uses a module checks `MODULE_<NAME>_ENABLED`.
- A missing module gives an error code. It gives no crash and no build error.
- The minimal template builds without modules.

**Godot** · `tests/core/io/test_image.cpp`

```cpp
#ifdef MODULE_TINYEXR_ENABLED
```

**Truely** · `tests/core/io/test_resource_text_serializer_xml.cpp`

```cpp
#include "modules/modules_enabled.gen.h"

#ifdef MODULE_YAML_ENABLED
#include "modules/yaml/yaml.h"
#endif
```

---

## 2. Which class kind for what

Each feature picks the right kind for each part. Something that is played or run follows the pattern
**Resource + Playback + Node**, like `AudioStream` + `AudioStreamPlayback` + `AudioStreamPlayer` in Godot.

| Kind | Used for | Godot | Truely |
|---|---|---|---|
| `Resource` | Data and assets: edit in the inspector, save as a file, share | `Animation`, `AudioStream`, `TileSet` | `FlowGraph`, `Subtitle`, `SpriteSheet` |
| `RefCounted` (Playback) | Runtime state of one use | `AudioStreamPlayback`, `Tween` | `FlowGraphPlayback` |
| `Node` | Thin link to the scene | `AudioStreamPlayer`, `AnimationPlayer` | `FlowGraphPlayer`, `SubtitlePlayer` |
| Server (singleton) | Shared state across scenes | `AudioServer`, `DisplayServer` | `PathPrefixServer`, settings server |
| Registry | Exchangeable implementations | `TextServerManager`, `ResourceLoader` | `EditorDataFormats::register_format`, `TextValues::register_format` |
| Editor plugin, dock | Operation in the editor | `EditorInspectorPlugin`, `AnimationPlayerEditor` | Catalog, CSV, flow and sprite sheet editors |

### 2.1 Resource: data, no runtime

- A resource describes data. It is edited in the inspector, saved and shared.
- It holds no state of a running use (no current position, no timer).
- It does not know its file format.

**Godot** · `scene/resources/animation.h`: stores tracks, not the playback position.

```cpp
class Animation : public Resource {
	GDCLASS(Animation, Resource);
	RES_BASE_EXTENSION("anim");
```

**Truely** · `modules/flow_graph/flow_graph.h`

```cpp
class FlowGraph : public Resource {
	GDCLASS(FlowGraph, Resource);

public:
	static constexpr int NODE_ID_NONE = -1;
```

### 2.2 Playback: state of one use as `RefCounted`

- The state of one use (current step, variables, time) lives in its own `RefCounted`.
- So several players can use the same resource at the same time.
- The logic also runs without a scene (tests, servers, tools).

**Godot** · `scene/resources/audio/audio_stream.h`

```cpp
class AudioStreamPlayback : public RefCounted {
	GDCLASS(AudioStreamPlayback, RefCounted);
```

**Truely** · `modules/flow_graph/flow_graph_playback.h`

```cpp
class FlowGraphPlayback : public RefCounted {
	GDCLASS(FlowGraphPlayback, RefCounted);
```

### 2.3 Node: thin link to the scene

- Add a node only if the feature lives in the scene: lifetime in the tree, `_process`, transform, placement in the editor.
- The node holds the resource and the playback and forwards calls.
- The logic is not in the node.

**Godot** · `scene/audio/audio_stream_player_internal.cpp`

```cpp
case Node::NOTIFICATION_INTERNAL_PROCESS: {
	process();
} break;
```

**Truely** · `modules/flow_graph/flow_graph_player.cpp`

```cpp
case NOTIFICATION_INTERNAL_PROCESS: {
	playback->process(get_process_delta_time());
} break;
case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
	playback->process(get_physics_process_delta_time());
} break;
```

### 2.4 Server: shared state as a singleton

- A server is a C++ singleton (`Object`), registered in `Engine`.
- It owns state that many parts share (registrations, devices, settings).
- It is the only way to reach that state.
- Named exception: `DataMapper` (`core/io/data_mapper.*`) is a core singleton like `ClassDB`, not a server. It runs nothing; its converter registry is read from worker threads under a read lock.

**Godot** · `servers/audio/audio_server.h`

```cpp
class AudioServer : public Object {
	GDCLASS(AudioServer, Object);
	...
	static AudioServer *get_singleton();
```

**Truely** · `core/io/path_prefix_server.h`

```cpp
class PathPrefixServer : public Object {
	GDCLASS(PathPrefixServer, Object);
	...
	static PathPrefixServer *get_singleton();
	Error register_prefix(const String &p_prefix, const Ref<PathPrefix> &p_path_prefix, const PackedStringArray &p_platforms = PackedStringArray());
```

### 2.5 Registry: register implementations, do not hard-code them

- If there are several implementations (formats, drivers, backends), each one registers itself in a registry.
- The caller knows only the interface.

**Godot** · `drivers/register_driver_types.cpp`

```cpp
image_loader_png.instantiate();
ImageLoader::add_image_format_loader(image_loader_png);

resource_saver_png.instantiate();
ResourceSaver::add_resource_format_saver(resource_saver_png);
```

**Truely** · `modules/toml/register_types.cpp`

```cpp
TextValues::register_format(TextValues::FORMAT_TOML, &_write_toml_values, &_read_toml_values);
EditorDataFormats::get_singleton()->register_format(Ref<TOMLEditorFormat>(memnew(TOMLEditorFormat)));
```

**Truely** · `core/io/data_table_codec.h` (#526, #879): `DataTable` is the hub of table data and knows no text format. The readers and writers of the modules pass rows through `DataTableRowSink` and `DataTableRowSource`; the core has no table file format of its own (#915). A format that streams rows registers a cursor with `DataTable::register_row_cursor()` for `DataTableReader` (`modules/csv`, `modules/json`, `modules/sqlite`, `modules/parquet`). Other text files go through the serializers of their module into an array or a table. A table keeps its own cells (no storage virtuals).

### 2.6 Editor plugin: operation only

- Inspector plugins, docks and importers operate on resources and servers.
- They contain no logic that is needed at runtime.
- Details: sections 6 and 7.

**Godot** · `editor/audio/audio_stream_editor_plugin.cpp`

```cpp
bool EditorInspectorPluginAudioStreamWAV::can_handle(Object *p_object) {
	return Object::cast_to<AudioStreamWAV>(p_object) != nullptr;
}
```

**Truely** · `editor/scene/texture/sprite_sheet_editor_plugin.cpp`

```cpp
bool EditorInspectorPluginSpriteSheet::can_handle(Object *p_object) {
	return Object::cast_to<SpriteSheet>(p_object) != nullptr;
}
```

### 2.7 Base class of a family: only the shared lifecycle

- If loaders, savers, serializers or editors treat several classes the same way, they get an abstract base class.
- The base holds only what all classes do the same (the lifecycle). It never holds a shared data model.
- The form of the data, the API to edit it and the inspector belong to the single class.
- A dock that edits several classes the same way (tables) stays shared. A class that needs its own editor dock gets one.
- New virtuals of the base are only for the lifecycle. Everything format-specific goes into the subclass.

**Godot** · `core/object/script_language.h`: `Script` shares loading, source code and instances. Each language has its own API. The `ScriptEditor` serves the whole family.

```cpp
class Script : public Resource {
	GDCLASS(Script, Resource);
```

**Truely** · `core/io/text_file.h` (#612, #879): `TextFile` is the file as a text resource. `INI`, `CSV`, `XML`, `YAML`, `TOML` (each in its module) and `Markdown` extend it directly; there is no class between them.

- What the base provides: the text, the file path, `load()`/`save()` with the byte order mark, the error with line and column, `changed`. A file that could not be read is never overwritten.
- The base has one hook: `_text_changed()` runs after every new text. A data file parses there, sets the error and fills `data`.
- The text is the truth; `data` is a read-only view with the shape that fits the format (the frozen model of #879). Writing and typed objects are in the serializers of the module.
- One inspector plugin shows every data file (section 6.2).
- Docks by use: the Tree dock for nested files and the Tables dock for files with a table. Both work on the text through the `EditorDataFormat` of the file ending and share one undo history per file (`EditorDataDocument`).

```cpp
class TOML : public TextFile {
	GDCLASS(TOML, TextFile);

	Dictionary data;
	...
	virtual Error _text_changed() override;
```

---

## 3. Servers as API endpoints

### 3.1 Many instances: handles (`RID`) instead of objects

- If a server manages many entries of the same kind that change every frame, it holds the data itself and hands out `RID`s.
- The API consists of endpoints: `<x>_create()`, `<x>_set_*()`, `<x>_get_*()`, `free_rid()`.
- Nodes and resources hold only the RID.
- Servers with a few global settings (settings server, `PathPrefixServer`) stay object APIs.
- Existing servers are not rebuilt. **New** servers with many instances are designed this way.

**Godot** · `scene/main/canvas_item.cpp`

```cpp
	canvas_item = RenderingServer::get_singleton()->canvas_item_create();
}

CanvasItem::~CanvasItem() {
	ERR_FAIL_NULL(RenderingServer::get_singleton());
	RenderingServer::get_singleton()->free_rid(canvas_item);
}
```

**Truely** · no RID server yet. Candidates: pathfinding on TileMaps, subtitle cues, performance monitors.

### 3.2 The server owns the memory

- The entries live in an `RID_Owner` (or `RID_PtrOwner`) of the server.
- The server creates entries, checks handles and frees entries.
- Nobody outside holds pointers to them.

**Godot** · `servers/rendering/renderer_canvas_cull.h`

```cpp
RID_Owner<LightOccluderPolygon, true> canvas_light_occluder_polygon_owner;
RID_Owner<RendererCanvasRender::LightOccluderInstance, true> canvas_light_occluder_owner;
```

**Truely** · without RIDs: the server keeps its entries private and hands out only copies or names (`PathPrefixServer::get_prefixes()`).

### 3.3 Signals and calls from other threads

- A server emits signals only on the main thread.
- It accepts work from other threads through `call_deferred` or a command queue.
- Web builds can run without threads. The code must not assume its own threads.

**Godot** · `scene/main/canvas_item.cpp` (`queue_redraw()`): redraw from any thread, executed on the main thread.

```cpp
	if (pending_update) {
		return;
	}

	pending_update = true;
	callable_mp(this, &CanvasItem::_redraw_callback).call_deferred();
}
```

**Truely** · `core/io/path_prefix_server.cpp`

```cpp
void PathPrefixServer::_emit_deferred(const StringName &p_signal, const String &p_prefix) {
	if (Thread::is_main_thread()) {
		emit_signal(p_signal, p_prefix);
	} else {
		call_deferred(SNAME("emit_signal"), p_signal, p_prefix);
	}
}
```

---

## 4. Data-oriented under the hood

### 4.1 Object-oriented API, data-oriented memory

- Outside, there are objects, properties and methods.
- Inside, data that is processed together lies side by side in arrays (Structure of Arrays), not scattered in objects.

**Godot** · `servers/rendering/renderer_scene_cull.h`: culling over parallel arrays instead of instance objects.

```cpp
		PagedArray<InstanceBounds> instance_aabbs;
		PagedArray<InstanceData> instance_data;
		VisibilityArray instance_visibility;
```

**Truely** · `modules/flow_graph/flow_graph.h`

```cpp
	PackedInt32Array node_ids;
	LocalVector<Ref<FlowNode>> nodes;
	LocalVector<Connection> connections;
```

### 4.2 Engine containers in the hot path

- Code that runs every frame uses `LocalVector` and packed arrays. A search by key is done once and its result kept, which table then: 4.5.
- It uses no `Dictionary`, no `Variant`, no `String` comparison and no allocation per frame.
- `Variant` and `Dictionary` belong at the API boundary.

**Godot** · `servers/rendering/renderer_scene_cull.h`

```cpp
		LocalVector<RID> dynamic_lights;
```

**Truely** · `modules/flow_graph/flow_graph_playback.h`

```cpp
	LocalVector<Frame> stack;
	LocalVector<Evaluation> evaluations;
```

### 4.3 Collect changes, process once

- Many changes in a row trigger one recalculation, not many.
- A dirty flag remembers the work. A deferred call does it once.
- Godot's `queue_redraw()` (example in 3.3) is exactly this.

**Godot** · `scene/main/canvas_item.cpp`

```cpp
	pending_update = true;
	callable_mp(this, &CanvasItem::_redraw_callback).call_deferred();
```

**Truely** · `editor/data/file_data_tables_dock.cpp`

```cpp
void FileDataTablesDock::_queue_update() {
	if (!update_queued) {
		update_queued = true;
		callable_mp(this, &FileDataTablesDock::_update).call_deferred();
	}
}
```

### 4.4 Measure, do not guess

- For hot paths, the issue contains a measurement (time, memory, platforms including web).
- The wiki page gets a "Measurements" section as well.
- This rule applies to the issue, not to the code.

**Godot** · Benchmarks and performance monitors (`Performance.get_monitor()`), measured values in the PRs.

**Truely** · final playtest of 0.2.1 (#389): the table of a catalog with 1200 keys opens in 229 ms. A new key takes 53 ms.

### 4.5 Layout of data

Only for data with 10,000 elements or more, or with 1,000 that are touched every frame. Below that, readable code wins.

- **Flags:** yes/no values of an element share one `uint8_t`. A choice is stored as `uint8_t`, not as an `int` or a plain enum.
- **Order of fields:** the largest first, so that no gaps stay between them. A field that few elements use goes into a list of its own.
- **Fields in Godot's types:** a field of ours in `Node`, `CanvasItem`, `CollisionObject2D`, ... exists in every node of every game, so also below these numbers it goes into a gap or behind one pointer that is made only when used.
- **Walked in order:** `LocalVector`, never `List`. `FixedVector` when the largest number is small and known.
- **Found by a number that we give:** `LocalVector`, the number is the place. Handed out to a game: `RID_Owner` (3.1).
- **Found by a key:** `AHashMap` when key and value have up to 24 bytes together. Larger elements stay in a `LocalVector`, and the table holds only their place.
- **`HashMap`** when something keeps a pointer to an element, when the order must survive an erase, or when there are few elements. Each element is an allocation of its own.
- **Elements move:** keep no pointer or reference into a `LocalVector` or an `AHashMap` over an insert or erase. Erasing in an `AHashMap` changes the order, so sort before you save.
- **Every frame:** a list that is filled again stays a member and is cleared. It is not created anew.
- **Proof:** the bytes per element are calculated for 64 and 32 bit, and time and memory are measured before and after (4.4); sizes are read from the compiler without a build (the clang command in [`README.md`](README.md)).

---

## 5. Code level

### 5.1 One statement per line

- Each line does one thing.
- No assignment inside conditions. No chains with side effects.
- Intermediate results get a name.
- clang-format does not enforce this.

**Godot** · `scene/2d/node_2d.cpp`

```cpp
void Node2D::set_rotation(real_t p_radians) {
	ERR_THREAD_GUARD;
	if (_is_xform_dirty()) {
		_update_xform_values();
	}
	rotation = p_radians;
	_update_transform();
}
```

**Truely** · `modules/flow_graph/flow_graph_player.cpp`

```cpp
void FlowGraphPlayer::set_callback_mode_process(CallbackModeProcess p_mode) {
	ERR_FAIL_INDEX(p_mode, CALLBACK_MODE_PROCESS_MAX);
	callback_mode_process = p_mode;
	_update_processing();
}
```

### 5.2 Single responsibility

- A class has one job. If it grows too large, split it.
- Split by: data (`Resource`), state (`Playback`), scene (`Node`), format (`ResourceFormatLoader`/`Saver`), validation (own class), operation (editor).

**Godot** · `servers/text/text_server.h`: choosing the implementation is separate from the text work (`TextServer`).

```cpp
class TextServerManager : public Object {
	GDCLASS(TextServerManager, Object);
```

**Truely** · `modules/flow_graph/flow_graph.h`: the validation result is its own class next to the graph.

```cpp
class FlowGraphValidation : public RefCounted {
	GDCLASS(FlowGraphValidation, RefCounted);
```

### 5.3 Separation of concerns

- Data knows nothing about its file format, its display or its editor.
- Formats live in loader/saver or format classes. The display lives in the editor.

**Godot** · `drivers/register_driver_types.cpp`: `Image` does not know PNG. The loader and the saver do.

```cpp
ImageLoader::add_image_format_loader(image_loader_png);
ResourceSaver::add_resource_format_saver(resource_saver_png);
```

**Truely** · `modules/toml/register_types.cpp`: TOML registers itself. The resources stay unchanged.

```cpp
TextValues::register_format(TextValues::FORMAT_TOML, &_write_toml_values, &_read_toml_values);
```

### 5.4 Check contracts at the start

- Invalid input is rejected at the start with `ERR_FAIL_*`: early return, message with the reason.
- No exceptions. No silent continuing.

**Godot** · `scene/main/node.cpp` (`add_child()`)

```cpp
	ERR_FAIL_COND_MSG(child == this, vformat("Can't add child '%s' to itself.", child->get_name()));
```

**Truely** · `modules/flow_graph/flow_graph_player.cpp`

```cpp
	ERR_FAIL_INDEX(p_mode, CALLBACK_MODE_PROCESS_MAX);
```

### 5.5 Extensible through virtuals and callables

- Scripts and GDExtensions extend a feature through `GDVIRTUAL` methods or registered `Callable`s, not through C++ inheritance.
- Bound methods take no raw pointers.

**Godot** · `scene/gui/control.cpp`

```cpp
Size2 Control::get_minimum_size() const {
	ERR_READ_THREAD_GUARD_V(Size2());
	Vector2 ms;
	GDVIRTUAL_CALL(_get_minimum_size, ms);
	return ms;
}
```

**Truely** · `core/io/path_prefix_server.cpp`

```cpp
bool PathPrefix::is_read_only() const {
	bool ret = false;
	GDVIRTUAL_CALL(_is_read_only, ret);
	return ret;
}
```

### 5.6 Lifecycle through notifications, changes through `changed`

- Nodes react to lifecycle and processing in `_notification()`, not through their own timers or polling.
- Code that shows or uses a resource connects to its `changed` signal.
- It disconnects when the resource is replaced.

**Godot** · `scene/2d/sprite_2d.cpp` (`set_texture()`)

```cpp
	if (texture.is_valid()) {
		texture->disconnect_changed(callable_mp(this, &Sprite2D::_texture_changed));
	}
	texture = p_texture;
	if (texture.is_valid()) {
		texture->connect_changed(callable_mp(this, &Sprite2D::_texture_changed));
	}
```

**Truely** · `editor/scene/texture/sprite_sheet_editor_plugin.cpp`

```cpp
		atlas->disconnect_changed(callable_mp(this, &SpriteSheetRegionList::_atlas_changed));
	...
		atlas->connect_changed(callable_mp(this, &SpriteSheetRegionList::_atlas_changed));
```

---

## 6. Editor

### 6.1 Every change goes through undo/redo

- Everything the user changes in the editor goes through `EditorUndoRedoManager`, with a descriptive name.
- One step per user action.
- The action names the changed object, so it lands in that object's history (scene or resource).
- If steps are merged (`MERGE_ENDS`), the name contains the subject, so nothing unrelated merges.

**Godot** · `editor/scene/2d/path_2d_editor_plugin.cpp`

```cpp
undo_redo->create_action(TTR("Remove Point from Curve"));
undo_redo->add_do_method(curve.ptr(), "remove_point", i);
undo_redo->add_undo_method(curve.ptr(), "add_point", curve->get_point_position(i), curve->get_point_in(i), curve->get_point_out(i), i);
```

**Truely** · `modules/flow_graph/editor/flow_graph_editor_plugin.cpp`

```cpp
undo_redo->create_action(vformat(TTR("Set %s on Node %d"), p_property, p_id), UndoRedo::MERGE_ENDS, graph.ptr());
undo_redo->force_fixed_history();
undo_redo->add_do_property(node.ptr(), p_property, p_value);
undo_redo->add_undo_property(node.ptr(), p_property, node->get(p_property));
```

### 6.2 Inspector plugin for the display of a resource

- Extra displays and buttons in the inspector (preview, table, "Edit Regions") come from an `EditorInspectorPlugin` that selects the class with `can_handle()`.
- Properties stay normal properties with hints.
- Examples: [2.6](#26-editor-plugin-operation-only).

**No dock buttons in the inspector** ("Open in … Dock"):

- The matching dock opens by itself when the object is edited. It uses `handles()` and `make_visible()` of its `EditorPlugin` (sections 7.2 and 7.3), like the Animation dock for an `AnimationPlayer`.
- The inspector of a file is a preview. Editing happens in the dock or in the script editor.
- Actions on the file itself (Validate, Save POT…) stay buttons.
- The context menu of the FileSystem dock keeps "Open in …".

**One inspector plugin for the data files**:

- `FileDataInspectorPlugin` shows every data file: format, size, content, the first records, read-only. The format comes from the ending of the file (`EditorDataDocument::get_format_of()`), so a new format needs no plugin and no class here.
- Browsing and editing belong to the Data Tree, Data Table and Database docks (#464).
- A class with a table inside (`DataTable`) hides the table properties (`row_name`, `columns`) with `parse_property()` and shows the row count (`EditorInspectorPluginDataTable`).

---

## 7. Editor docks

### 7.1 A dock is an `EditorDock`

- Docks and bottom panels inherit from `EditorDock`.
- In the constructor they set name, icon, shortcut, default slot and allowed layouts, like Godot's own docks.

**Godot** · `editor/animation/animation_player_editor_plugin.cpp`

```cpp
set_name(TTRC("Animation"));
set_icon_name("Animation");
set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_animation_bottom_panel", TTRC("Toggle Animation Dock"), KeyModifierMask::ALT | Key::N));
set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
```

**Truely** · `editor/data/file_data_tables_dock.cpp`

```cpp
set_name(TTRC("Data Tables"));
set_icon_name("Grid");
set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_data_tables_bottom_panel", TTRC("Toggle Data Tables Dock")));
set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
```

### 7.2 The plugin decides, the dock edits

- An `EditorPlugin` reports with `handles()` which objects it edits.
- It passes them to the dock in `edit()` and shows the dock in `make_visible()`.
- The dock itself does not check the selection. It gets an object or `null`.

**Godot** · `modules/gridmap/editor/grid_map_editor_plugin.cpp`

```cpp
void GridMapEditorPlugin::edit(Object *p_object) {
	ERR_FAIL_NULL(grid_map_editor);
	grid_map_editor->edit(Object::cast_to<GridMap>(p_object));
}

bool GridMapEditorPlugin::handles(Object *p_object) const {
	return p_object->is_class("GridMap");
}
```

**Truely** · `editor/scene/texture/sprite_sheet_editor_plugin.cpp`

```cpp
bool SpriteSheetEditorPlugin::handles(Object *p_object) const {
	return Object::cast_to<SpriteSheet>(p_object) != nullptr;
}

void SpriteSheetEditorPlugin::make_visible(bool p_visible) {
	if (p_visible) {
		atlas_editor->make_visible();
	}
```

### 7.3 Lifetime: the dock stays with the last edited object

- If the user selects something else, the dock stays with the last matching object.
- It changes only when a new matching object arrives.
- It closes only when the user closes it.
- This makes actions like "Assign to Selected Nodes" work, because they need a different selection.
- Model: the Animation dock keeps its `AnimationPlayer` when another node is selected.

**Godot** · `editor/animation/animation_player_editor_plugin.cpp`: `make_visible()` only opens, never closes.

```cpp
void AnimationPlayerEditorPlugin::make_visible(bool p_visible) {
	if (p_visible) {
		anim_editor->make_visible();
		anim_editor->set_process(true);
		anim_editor->ensure_visibility();
	}
}
```

**Truely** · `editor/scene/texture/sprite_sheet_editor_plugin.cpp`

```cpp
void SpriteSheetEditorPlugin::edit(Object *p_object) {
	Ref<SpriteSheet> atlas(Object::cast_to<SpriteSheet>(p_object));
	if (atlas.is_valid()) {
		atlas_editor->edit(atlas);
```

### 7.4 Watch the file system

- A dock that edits a file reacts to move, rename and delete.
- Use the `FileSystemDock` signals `files_moved` and `file_removed`, and `EditorFileSystem::filesystem_changed` for changes from outside.
- A deleted file closes the dock. "Save" never creates it again.

**Godot** · `editor/docks/inspector_dock.cpp`

```cpp
FileSystemDock::get_singleton()->connect("files_moved", callable_mp(this, &InspectorDock::_files_moved));
```

**Truely** · `editor/data/file_data_tables_dock.cpp`

```cpp
void FileDataTablesDock::_file_removed(const String &p_file) {
	for (int idx = (int)open_files.size() - 1; idx >= 0; idx--) {
		if (open_files[idx].resource->get_path() == p_file) {
			_close_file(idx);
		}
	}
}
```

### 7.5 Large lists in pages

- Lists that can grow large (rows, keys, regions) are shown page by page, not as one huge `Tree`.
- Editing and saving still affect all entries.

**Exception: virtualized tables.**

- `DataTableGrid` (`scene/gui/data_table_grid.*`, #479) draws only the visible rows (fixed row height, scrolling by pixels). It has no `TreeItem` per cell.
- There, scrolling replaces the pages. The goal of the rule (no huge `Tree`) is still met.
- New table views use `DataTableGrid` instead of a `Tree` with pages.

**Ausnahme: virtualisierte Tabellen.** `DataTableGrid` (`scene/gui/data_table_grid.*`, #479) zeichnet nur die sichtbaren Zeilen
(feste Zeilenhöhe, Scrollen nach Pixeln) und hat keinen `TreeItem` pro Zelle; dort ersetzt Scrollen die Seiten. Das Ziel
der Regel (kein riesiger `Tree`) bleibt erfüllt. Neue Tabellen-Ansichten nehmen `DataTableGrid` statt eines `Tree` mit Seiten.

**Godot** · `editor/inspector/editor_properties_array_dict.cpp`

```cpp
page_length = int(EDITOR_GET("interface/inspector/max_array_dictionary_items_per_page"));
```

**Truely** · `editor/data/file_data_tables_dock.cpp`, `editor/data/file_data_tree_dock.cpp` (#873, #875): the two data docks, **Tables** and **Tree**, show every table without pages. Both put an `EditorDataTableGrid` into a `DataTableContainer` (toolbar, search, status line, empty text), set no `undo_redo` of their own and answer the grid's signals; every edit is one step of the history of the file's `EditorDataDocument`.

- **One data holder:** `DataTable` (core) holds the rows. `FileDataTable` (editor, internal, one class, no kinds) links a file to its table: it reads the text of the file through its `EditorDataFormat` (CSV, INI, JSON, YAML, TOML, CFG, XML; the tree container at a path, or the whole CSV), types the columns with the `DataLayout` of the file (no layout: CSV and INI cells stay text as written), and writes every changed cell back as one `edit_text()`, so the rest of the file stays. A `.bin` file is read by the binary mode (the Binary format is the next step).
- **Shape rule:** an Array is one row per element, a Dictionary one row per entry with its key in the column `Key`; plain elements are the column `value`. Data Tree and Data Table use the same rule.
- **Docks:** Data Table lists the files with their tables on the left; Data Tree shows only containers as tree nodes (`Items (5 rows)`). A nested container in a row is a read-only cell (`{3 keys}`); double-click selects it in the tree. "Open as Table" opens the same path in Data Table.
- **Extension hook:** a module registers an `EditorDataFormat` (#830); the editor never includes a module.
- **Layout:** each dock saves its split offsets in the editor layout (`save_layout_to_config()`), and the docks have no buttons that open them; they open with their files.

```cpp
	grid = memnew(EditorDataTableGrid);
	container = memnew(DataTableContainer(grid));
	grid->set_commit_edits(false); // Every edit becomes an undo action of the file (EditorDataDocument history).
```

### 7.6 Sizes with `EDSCALE`, set minimum sizes

- Multiply all pixel sizes by `EDSCALE` (HiDPI).
- Docks and bottom panels set a minimum height at which they are usable.
- Labels with word wrap (`AUTOWRAP_*`) get a minimum width. Otherwise a dialog computes with width 0 when it first opens and becomes too tall (#85).

**Godot** · `editor/audio/editor_audio_buses.cpp`

```cpp
spacer_top->set_custom_minimum_size(Size2(0, 6 * EDSCALE));
```

**Truely** · `editor/scene/texture/sprite_sheet_editor_plugin.cpp`

```cpp
atlas_editor->set_custom_minimum_size(Size2(0, 300) * EDSCALE);
EditorDockManager::get_singleton()->add_dock(atlas_editor);
```

### 7.7 Fit the content when the dock becomes visible

- A dock often opens hidden and grows afterwards.
- Views that adapt to the size (zoom to content) fit again on every size change, until the user zooms or moves the view (#412).

**Godot** · Editor views like `GraphEdit` react to `NOTIFICATION_RESIZED`.

**Truely** · `editor/scene/texture/sprite_sheet_editor_plugin.cpp`

```cpp
		case NOTIFICATION_RESIZED: {
			if (fit_pending) {
				fit();
			}
		} break;
```

---

## 8. Checklist for new features

Answer this before the code: feasibility and gaps in RESEARCH of the FEATURE, what the user sees and platform limits in DOCS.

1. **Class kinds** (section 2): Which parts are Resource, Playback, Node, Server, Registry, Editor? Why is a node needed? Use a base class only for the shared lifecycle (2.7).
2. **Layers** (section 1): Dependencies only downwards. Editor parts behind `TOOLS_ENABLED`. Optional modules checked.
3. **Server API** (section 3): Many instances → RID endpoints. Threads, and web without threads, considered.
4. **Hot path** (section 4): What runs every frame? Data in arrays, no `Variant`/`Dictionary`/allocation. Measurement planned. Many elements: layout after 4.5.
5. **Extension** (section 5.5): Virtuals or callables for scripts and GDExtension.
6. **Editor** (sections 6 and 7): Undo/redo per action. Dock as `EditorDock`, plugin pattern, lifetime, file system, pages, sizes.
7. **CI** ([`PIPELINE-CONVENTIONS.md`](PIPELINE-CONVENTIONS.md)): Minimal template, SCU, Clang/GCC.
