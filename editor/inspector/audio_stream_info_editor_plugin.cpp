/**************************************************************************/
/*  audio_stream_info_editor_plugin.cpp                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "audio_stream_info_editor_plugin.h"

#include "core/io/config_file.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_toaster.h"
#include "editor/inspector/editor_property_name_processor.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/audio/audio_stream_tags.h"

// The importers whose options include the track information (`AudioStreamTags::get_import_options`).
static bool _is_audio_importer(const String &p_importer) {
	return p_importer == "mp3" || p_importer == "wav" || p_importer == "aiff" || p_importer == "oggvorbisstr" || p_importer == "oggopusstr";
}

Variant AudioStreamInfoOverrides::get_override(const StringName &p_field) const {
	const Variant *value = pending.getptr(p_field);
	if (!value) {
		value = saved.getptr(p_field);
	}
	return value && value->booleanize() ? *value : Variant();
}

Variant AudioStreamInfoOverrides::get_current(const StringName &p_field) const {
	const Variant *value = pending.getptr(p_field);
	if (!value) {
		value = saved.getptr(p_field);
	}
	if (!value && defaults) {
		value = defaults->getptr(p_field);
	}
	return value ? *value : Variant();
}

bool AudioStreamInfoOverrides::_get(const StringName &p_name, Variant &r_ret) const {
	if (!defaults || !defaults->has(p_name)) {
		return false;
	}
	const Variant value = get_override(p_name);
	if (value.get_type() == Variant::NIL) {
		r_ret = file_info.is_valid() ? file_info->get(p_name) : (*defaults)[p_name];
	} else if (p_name == SNAME("cover")) {
		r_ret = ResourceLoader::load(String(value), "Texture2D");
	} else {
		r_ret = value;
	}
	return true;
}

bool AudioStreamInfoOverrides::_property_can_revert(const StringName &p_name) const {
	return defaults && defaults->has(p_name) && get_override(p_name).get_type() != Variant::NIL;
}

bool AudioStreamInfoOverrides::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	if (!_property_can_revert(p_name)) {
		return false;
	}
	r_property = Variant(); // Reverting removes the override.
	return true;
}

void EditorInspectorPluginAudioStreamInfo::_property_changed(const String &p_property, const Variant &p_value, const String &p_field, bool p_changing, const String &p_path) {
	AudioStreamInfoOverrides **view = views.getptr(p_path);
	ERR_FAIL_COND(!view || !defaults.has(p_property));
	Variant value = p_value.booleanize() ? p_value : defaults[p_property];
	if (p_property == "cover") {
		const Ref<Resource> cover = p_value;
		if (cover.is_valid() && !cover->get_path().is_resource_file()) {
			EditorToaster::get_singleton()->popup_str(TTR("The cover of an imported audio file must be a saved texture or image file."), EditorToaster::SEVERITY_WARNING);
			_set_pending(p_path, p_property, (*view)->pending.get(p_property, Variant())); // Shows the previous cover again.
			return;
		}
		value = cover.is_valid() ? ResourceUID::path_to_uid(cover->get_path()) : String(); // A UID survives moving the cover.
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(vformat(TTR("Set %s of %s"), p_property, p_path.get_file()), UndoRedo::MERGE_ENDS);
	undo_redo->add_do_method(this, "_set_pending", p_path, p_property, value);
	// The value before the change, also after a Save (then the undo is a pending change again).
	undo_redo->add_undo_method(this, "_set_pending", p_path, p_property, (*view)->get_current(p_property));
	committing = true; // The editor that sent the change already shows it.
	undo_redo->commit_action();
	committing = false;
}

void EditorInspectorPluginAudioStreamInfo::_set_pending(const String &p_path, const String &p_field, const Variant &p_value) {
	AudioStreamInfoOverrides **view = views.getptr(p_path);
	if (!view) {
		return; // Undo of a file that was moved or deleted.
	}
	const Variant *saved_value = (*view)->saved.getptr(p_field);
	const Variant *default_value = defaults.getptr(p_field);
	const Variant unchanged = saved_value ? *saved_value : (default_value ? *default_value : Variant());
	if (p_value.get_type() == Variant::NIL || p_value == unchanged) {
		(*view)->pending.erase(p_field); // No pending change.
	} else {
		(*view)->pending[p_field] = p_value;
	}
	for (const ObjectID &id : (*view)->editors) {
		EditorProperty *editor = ObjectDB::get_instance<EditorProperty>(id);
		if (editor) {
			if (!committing) {
				editor->update_property();
			}
			editor->update_editor_property_status();
			_update_label(editor, *view);
		}
	}
}

void EditorInspectorPluginAudioStreamInfo::_update_label(EditorProperty *p_editor, const AudioStreamInfoOverrides *p_view) const {
	const StringName field = p_editor->get_edited_property();
	const String label = EditorPropertyNameProcessor::get_singleton()->process_name(field, EditorPropertyNameProcessor::get_default_inspector_style(), field, "AudioStream");
	p_editor->set_label(p_view->pending.has(field) ? label + " (*)" : label); // "(*)": changed, not saved yet.
}

void EditorInspectorPluginAudioStreamInfo::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_set_pending", "path", "field", "value"), &EditorInspectorPluginAudioStreamInfo::_set_pending);
}

bool EditorInspectorPluginAudioStreamInfo::can_handle(Object *p_object) {
	return Object::cast_to<AudioStream>(p_object) != nullptr;
}

void EditorInspectorPluginAudioStreamInfo::parse_begin(Object *p_object) {
	current = nullptr;
	const String path = Object::cast_to<AudioStream>(p_object)->get_path();
	if (!path.is_resource_file() || !FileAccess::exists(path + ".import")) {
		return; // Not imported: the fields are edited directly.
	}
	Ref<ConfigFile> config;
	config.instantiate();
	if (config->load(path + ".import") != OK || !_is_audio_importer(config->get_value("remap", "importer", String()))) {
		return; // An importer without the track information options.
	}
	// A file imported before the track information options existed has no `info/` keys yet: the defaults apply.
	AudioStreamInfoOverrides **found = views.getptr(path);
	AudioStreamInfoOverrides *view = found ? *found : memnew(AudioStreamInfoOverrides);
	if (!found) {
		view->defaults = &defaults;
		views.insert(path, view);
	}
	view->saved.clear();
	for (const KeyValue<StringName, Variant> &E : defaults) {
		Variant value = config->get_value("params", "info/" + String(E.key), E.value);
		if (E.value.get_type() == Variant::INT && value.get_type() == Variant::STRING) {
			value = String(value).strip_edges().to_int(); // The Import dock stores numbers as text.
		}
		if (value.booleanize()) {
			view->saved[E.key] = value;
		}
	}
	// Reading the tags can take a while (embedded covers), so only when the source file changed.
	if (!bool(config->get_value("params", "info/read_file_tags", true))) {
		view->file_info.unref();
	} else if (view->file_info.is_null() || view->file_info_time != FileAccess::get_modified_time(path)) {
		view->file_info_time = FileAccess::get_modified_time(path);
		view->file_info = AudioStreamTags::load_info(path);
	}
	// Keep the editors of other Inspectors that show the same file; drop the freed ones.
	for (uint32_t idx = view->editors.size(); idx > 0; idx--) {
		if (!ObjectDB::get_instance(view->editors[idx - 1])) {
			view->editors.remove_at(idx - 1);
		}
	}
	current = view;
	current_path = path;
	// The Inspector marks imported resources as read-only; say which fields are still editable.
	Label *note = memnew(Label(TTR("The track information can be edited. Changes are saved as import options of this file on Save and kept on reimport.")));
	note->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	note->set_custom_minimum_size(Size2(100 * EDSCALE, 0));
	add_custom_control(note);
}

bool EditorInspectorPluginAudioStreamInfo::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (!current || !defaults.has(p_path)) {
		return false;
	}
	EditorProperty *editor = EditorInspector::instantiate_property_editor(current, p_type, p_path, p_hint, p_hint_text, p_usage, p_wide);
	if (!editor) {
		return false;
	}
	editor->set_object_and_property(current, p_path);
	_update_label(editor, current);
	editor->set_tooltip_text(vformat(TTR("Saved as the import option \"info/%s\" of this file on Save and kept on reimport. Clear it to use the tag of the file again."), p_path));
	editor->connect("property_changed", callable_mp(this, &EditorInspectorPluginAudioStreamInfo::_property_changed).bind(current_path));
	// In a container, so the Inspector does not bind the editor to the imported stream.
	VBoxContainer *box = memnew(VBoxContainer);
	box->add_child(editor);
	add_custom_control(box);
	current->editors.push_back(editor->get_instance_id());
	callable_mp(editor, &EditorProperty::update_property).call_deferred();
	callable_mp(editor, &EditorProperty::update_editor_property_status).call_deferred();
	return true;
}

void EditorInspectorPluginAudioStreamInfo::parse_end(Object *p_object) {
	current = nullptr;
	current_path = String();
}

PackedStringArray EditorInspectorPluginAudioStreamInfo::get_unsaved_paths() const {
	PackedStringArray paths;
	for (const KeyValue<String, AudioStreamInfoOverrides *> &E : views) {
		if (!E.value->pending.is_empty() && FileAccess::exists(E.key + ".import")) {
			paths.push_back(E.key);
		}
	}
	return paths;
}

void EditorInspectorPluginAudioStreamInfo::_reimport() {
	const Vector<String> paths = reimport_paths;
	reimport_paths.clear();
	EditorFileSystem::get_singleton()->reimport_files(paths);
}

void EditorInspectorPluginAudioStreamInfo::save_pending() {
	Vector<String> gone;
	Vector<String> failed;
	for (KeyValue<String, AudioStreamInfoOverrides *> &E : views) {
		AudioStreamInfoOverrides *view = E.value;
		const String import_path = E.key + ".import";
		if (!FileAccess::exists(import_path)) {
			if (!view->pending.is_empty()) {
				WARN_PRINT(vformat("The unsaved track information of \"%s\" is dropped: the file was moved or deleted.", E.key));
			}
			gone.push_back(E.key);
			continue;
		}
		if (view->pending.is_empty()) {
			continue;
		}
		Ref<ConfigFile> config;
		config.instantiate();
		Error err = config->load(import_path);
		if (err == OK) {
			for (const KeyValue<Variant, Variant> &F : view->pending) {
				config->set_value("params", "info/" + String(F.key), F.value); // "" or 0 removes the override.
			}
			err = config->save(import_path);
		}
		if (err != OK) {
			failed.push_back(E.key); // The changes stay pending.
			continue;
		}
		for (const KeyValue<Variant, Variant> &F : view->pending) {
			view->saved[F.key] = F.value;
		}
		view->pending.clear();
		for (const ObjectID &id : view->editors) {
			EditorProperty *editor = ObjectDB::get_instance<EditorProperty>(id);
			if (editor) {
				_update_label(editor, view);
			}
		}
		if (!reimport_paths.has(E.key)) {
			reimport_paths.push_back(E.key);
		}
	}
	for (const String &path : gone) {
		memdelete(views[path]);
		views.erase(path);
	}
	if (!failed.is_empty()) {
		const String files = String("\n").join(failed);
		ERR_PRINT(vformat("Cannot write the track information to the .import file of:\n%s", files));
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Cannot save the track information of:\n%s\nThe changes stay unsaved."), files), EditorToaster::SEVERITY_ERROR);
	}
	// One reimport of all changed files on the next frame: the save may run from a deferred call, where the progress
	// dialog of the reimport can't be used.
	SceneTree *tree = SceneTree::get_singleton();
	const Callable reimport = callable_mp(this, &EditorInspectorPluginAudioStreamInfo::_reimport);
	if (!reimport_paths.is_empty() && tree && !tree->is_connected(SNAME("process_frame"), reimport)) {
		tree->connect(SNAME("process_frame"), reimport, Object::CONNECT_ONE_SHOT);
	}
}

EditorInspectorPluginAudioStreamInfo::EditorInspectorPluginAudioStreamInfo() {
	List<ResourceImporter::ImportOption> options;
	AudioStreamTags::get_import_options(String(), &options);
	for (const ResourceImporter::ImportOption &option : options) {
		if (option.option.name.begins_with("info/") && option.option.name != "info/read_file_tags") {
			const String field = option.option.name.trim_prefix("info/");
			// Numbers are text in the Import dock (for the placeholder) but integers in the Inspector.
			const bool is_number = ClassDB::get_property_type("AudioStream", field) == Variant::INT;
			defaults.insert(field, is_number ? Variant(0) : option.default_value);
		}
	}
}

EditorInspectorPluginAudioStreamInfo::~EditorInspectorPluginAudioStreamInfo() {
	for (const KeyValue<String, AudioStreamInfoOverrides *> &E : views) {
		memdelete(E.value);
	}
}

String AudioStreamInfoEditorPlugin::get_unsaved_status(const String &p_for_scene) const {
	const PackedStringArray paths = inspector_plugin->get_unsaved_paths();
	if (!p_for_scene.is_empty() || paths.is_empty()) {
		return String();
	}
	return TTR("Save changes to the track information of the following imported audio file(s)?") + "\n\n" + String("\n").join(paths);
}

void AudioStreamInfoEditorPlugin::save_external_data() {
	if (!EditorNode::get_singleton()->is_exiting()) { // Quitting without saving drops the pending changes.
		inspector_plugin->save_pending();
	}
}

AudioStreamInfoEditorPlugin::AudioStreamInfoEditorPlugin() {
	inspector_plugin.instantiate();
	add_inspector_plugin(inspector_plugin);
}
