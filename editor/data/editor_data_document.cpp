/**************************************************************************/
/*  editor_data_document.cpp                                              */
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

#include "editor_data_document.h"

#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/io/resource_saver.h"
#include "core/io/text_data_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_table_actions.h"
#include "editor/data/editor_data_file.h"
#include "editor/data/editor_data_formats.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "scene/gui/dialogs.h"
#include "scene/scene_string_names.h"

const StringName &EditorDataDocument::tables_dock() {
	static const StringName name = StringName("Tables");
	return name;
}

const StringName &EditorDataDocument::tree_dock() {
	static const StringName name = StringName("Tree");
	return name;
}

bool EditorDataDocument::is_supported(const Ref<Resource> &p_resource) {
	const TextFile *text_file = Object::cast_to<TextFile>(p_resource.ptr());
	if (!text_file) {
		return false;
	}
	const String path = p_resource->get_path();
	if (EditorDataFile::is_large(path)) {
		return false;
	}
	if (Object::cast_to<TextDataFile>(text_file)) {
		return true;
	}
	return EditorDataFormats::get_singleton() && EditorDataFormats::get_singleton()->get_format_for_file(path.is_empty() ? text_file->get_file_path() : path).is_valid();
}

Ref<EditorDataDocument> EditorDataDocument::get_for(const Ref<Resource> &p_resource) {
	if (!is_supported(p_resource)) {
		return Ref<EditorDataDocument>();
	}
	EditorDataDocument **existing = registry.getptr(p_resource->get_instance_id());
	if (existing) {
		return Ref<EditorDataDocument>(*existing);
	}
	Ref<EditorDataDocument> document;
	document.instantiate(Ref<TextFile>(p_resource));
	return document;
}

UndoRedo *EditorDataDocument::_get_history() const {
	if (DataTableActions::test_undo_redo) {
		return DataTableActions::test_undo_redo;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	return undo_redo && undo_redo->has_history(history_id) ? undo_redo->get_history_undo_redo(history_id) : nullptr;
}

String EditorDataDocument::get_text() const {
	return file->get_text();
}

bool EditorDataDocument::has_error() const {
	return !file->get_error_message().is_empty();
}

String EditorDataDocument::get_error_message() const {
	return file->get_error_message();
}

int EditorDataDocument::get_error_line() const {
	if (!has_error()) {
		return 0;
	}
	return file->get_error_line() + (file->is_class("JSON") ? 1 : 0); // JSON counts lines from 0.
}

int EditorDataDocument::count_comments(const String &p_text, const String &p_extension) {
	const String extension = p_extension.to_lower();
	if (extension == "xml") {
		int count = 0;
		for (int from = p_text.find("<!--"); from != -1; from = p_text.find("<!--", from + 4)) {
			count++;
		}
		return count;
	}
	if (extension != "yaml" && extension != "yml" && extension != "toml") {
		return 0;
	}
	int count = 0;
	char32_t quote = 0;
	char32_t previous = '\n';
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == '\n') {
			quote = 0; // A quoted value of these formats ends on its line; multi-line strings are rare in data files.
		} else if (quote) {
			if (c == quote && !(quote == '"' && previous == '\\')) {
				quote = 0;
			}
		} else if ((c == '"' || c == '\'') && String(" \t\n:=[{,-").contains_char(previous)) {
			quote = c; // Only at the start of a value: the apostrophe of `it's` opens no string (#871).
		} else if (c == '#' && (previous == '\n' || previous == ' ' || previous == '\t')) {
			count++;
			while (i + 1 < p_text.length() && p_text[i + 1] != '\n') {
				i++;
			}
		}
		previous = p_text[i];
	}
	return count;
}

int EditorDataDocument::get_comments_lost_by_dock_edit() const {
	if (comment_loss_accepted) {
		return 0;
	}
	const String path = file->get_path().is_empty() ? file->get_file_path() : file->get_path();
	return count_comments(file->get_text(), path.get_extension());
}

String EditorDataDocument::can_edit() const {
	if (has_error()) {
		const int line = get_error_line();
		return line > 0 ? vformat(TTR("The text has an error in line %d. Fix it first."), line) : TTR("The text has an error. Fix it first.");
	}
	return String();
}

void EditorDataDocument::set_mode(Mode p_mode) {
	if (p_mode == mode) {
		return;
	}
	if (p_mode == MODE_EDIT) {
		emit_signal(SNAME("flush_requested")); // The Script tab commits what is typed, so the error check sees it.
	}
	if (p_mode == MODE_EDIT && !can_edit().is_empty()) {
		return; // Unsaved text stays as it is.
	}
	mode = p_mode;
	if (mode == MODE_VIEW) {
		edited_in = StringName();
	}
	emit_signal(SNAME("mode_changed"), int(mode));
}

bool EditorDataDocument::commit_text(const String &p_text, const String &p_name) {
	const String before = file->get_text();
	if (before == p_text) {
		return false;
	}
	file->set_text(p_text);
	const String after = file->get_text();
	if (after == before) {
		return false;
	}
	_notify_text_set();
	const Array change = DataTableActions::_text_change(before, after);
	const String name = p_name.is_empty() ? TTR("Edit Text") : p_name;
	EditorUndoRedoManager *undo_redo = DataTableActions::test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = DataTableActions::test_undo_redo;
	if (undo_redo) {
		undo_redo->create_action_for_history(name, history_id);
		undo_redo->force_fixed_history();
		history = undo_redo->get_history_undo_redo(history_id);
	} else {
		ERR_FAIL_NULL_V(history, false);
		history->create_action(name);
	}
	// Each step knows the whole text it starts from, so a step on another text is refused instead of splicing at a wrong place.
	history->add_do_method(callable_mp(this, &EditorDataDocument::_apply_change).bind(change, true, before.hash()));
	history->add_undo_method(callable_mp(this, &EditorDataDocument::_apply_change).bind(change, false, after.hash()));
	if (undo_redo) {
		undo_redo->commit_action(false);
	} else {
		history->commit_action(false);
	}
	// The Script tab, the docks and the Inspector preview follow every committed text.
	emit_signal(SNAME("text_changed"));
	return true;
}

void EditorDataDocument::_apply_change(const Array &p_change, bool p_redo, uint32_t p_text_hash) {
	const String current = file->get_text();
	String text;
	if (current.hash() != p_text_hash || !DataTableActions::_splice_text(current, p_change, p_redo, text)) {
		ERR_PRINT_ED(TTR("The text changed outside the history of this file: the undo step is skipped."));
		return; // The text is not the one the step was made on.
	}
	file->set_text(text);
	_notify_text_set();
	emit_signal(SNAME("text_changed"));
}

void EditorDataDocument::_notify_text_set() {
	// A data format resource emits `changed` when it parses the text; a plain TextFile (YAML) does not, and the docks follow it.
	if (!Object::cast_to<TextDataFile>(file.ptr())) {
		file->emit_changed();
	}
}

void EditorDataDocument::_after_text_step() {
	if (mode == MODE_EDIT && has_error()) {
		set_mode(MODE_VIEW); // The undo landed on a text with an error (D4).
	}
}

String EditorDataDocument::undo() {
	emit_signal(SNAME("flush_requested"));
	const String name = DataTableActions::step_history(history_id, false);
	_after_text_step();
	return name;
}

String EditorDataDocument::redo() {
	emit_signal(SNAME("flush_requested"));
	const String name = DataTableActions::step_history(history_id, true);
	_after_text_step();
	return name;
}

bool EditorDataDocument::is_held_by_dock() const {
	return DataTableActions::get_history_users(history_id) > 0;
}

bool EditorDataDocument::has_undo() const {
	const UndoRedo *history = _get_history();
	return history && history->has_undo();
}

bool EditorDataDocument::has_redo() const {
	const UndoRedo *history = _get_history();
	return history && history->has_redo();
}

bool EditorDataDocument::is_unsaved() const {
	EditorUndoRedoManager *undo_redo = DataTableActions::test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo) {
		return undo_redo->has_history(history_id) && undo_redo->is_history_unsaved(history_id);
	}
	const UndoRedo *history = _get_history();
	return history && history->get_version() != saved_version;
}

void EditorDataDocument::mark_saved() {
	// Also called by the Script tab after it saved the file: `saved` reaches the docks on every save path.
	EditorUndoRedoManager *undo_redo = DataTableActions::test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo) {
		if (undo_redo->has_history(history_id)) {
			undo_redo->set_history_as_saved(history_id);
		}
	} else if (const UndoRedo *history = _get_history()) {
		saved_version = history->get_version();
	}
	emit_signal(SNAME("saved"));
}

bool EditorDataDocument::_has_own_path() const {
	const String path = file->get_path();
	return !path.is_empty() && !path.contains("::"); // Not a new file and not a built-in resource.
}

Error EditorDataDocument::save() {
	const String path = file->get_path();
	ERR_FAIL_COND_V_MSG(!_has_own_path(), ERR_FILE_BAD_PATH, "EditorDataDocument: the file has no path to save to.");
	emit_signal(SNAME("flush_requested"));
	Error err = OK;
	{
		const Ref<FileAccess> disk = FileAccess::open(path, FileAccess::WRITE, &err);
		ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot save the data file '%s'.", path));
		disk->store_string(file->get_text());
		if (disk->get_error() != OK && disk->get_error() != ERR_FILE_EOF) {
			return ERR_CANT_CREATE;
		}
	}
	if (ResourceSaver::get_timestamp_on_save()) {
		file->set_last_modified_time(FileAccess::get_modified_time(path)); // Not read back as a change from outside.
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	mark_saved(); // Emits `saved`.
	return OK;
}

int EditorDataDocument::save_all() {
	Vector<Ref<EditorDataDocument>> documents; // Copied first: a flush may change the registry.
	for (const KeyValue<ObjectID, EditorDataDocument *> &E : registry) {
		if (E.value->_has_own_path()) {
			documents.push_back(Ref<EditorDataDocument>(E.value));
		}
	}
	int saved = 0;
	for (const Ref<EditorDataDocument> &document : documents) {
		document->emit_signal(SNAME("flush_requested")); // An open cell edit may be the only change (U7).
		if (document->is_unsaved()) {
			saved += document->save() == OK ? 1 : 0;
		}
	}
	return saved;
}

PackedStringArray EditorDataDocument::get_unsaved_paths() {
	PackedStringArray paths;
	for (const KeyValue<ObjectID, EditorDataDocument *> &E : registry) {
		if (E.value->is_unsaved() && E.value->_has_own_path()) {
			paths.push_back(E.value->file->get_path());
		}
	}
	paths.sort();
	return paths;
}

void EditorDataDocument::reloaded() {
	EditorUndoRedoManager *undo_redo = DataTableActions::test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo && undo_redo->has_history(history_id)) {
		undo_redo->clear_history(history_id);
		undo_redo->set_history_as_saved(history_id);
	} else if (UndoRedo *history = _get_history()) {
		history->clear_history();
		saved_version = history->get_version();
	}
	if (mode == MODE_EDIT && has_error()) {
		mode = MODE_VIEW;
		edited_in = StringName();
		emit_signal(SNAME("mode_changed"), int(mode));
	}
	emit_signal(SNAME("reloaded"));
	emit_signal(SNAME("text_changed"));
	file->emit_changed(); // The Inspector preview reads the file again.
}

void EditorDataDocument::reload_from_disk(const Ref<Resource> &p_resource) {
	ERR_FAIL_COND(p_resource.is_null());
	p_resource->reload_from_file();
	const Ref<EditorDataDocument> document = find(p_resource);
	if (document.is_valid()) {
		document->reloaded(); // The data docks and the Inspector preview show the disk state.
	}
}

void EditorDataDocument::_reload_confirmed() {
	for (const String &path : reload_pending) {
		const Ref<Resource> resource = ResourceCache::get_ref(path);
		if (resource.is_valid()) {
			reload_from_disk(resource);
		}
	}
	reload_pending.clear();
}

void EditorDataDocument::_reload_canceled() {
	reload_pending.clear(); // The edits stay; the next save writes them over the disk text.
}

void EditorDataDocument::ask_reload_from_disk(const Ref<Resource> &p_resource) {
	ERR_FAIL_COND(p_resource.is_null());
	if (!EditorNode::get_singleton()) {
		return;
	}
	if (!reload_pending.has(p_resource->get_path())) {
		reload_pending.push_back(p_resource->get_path());
	}
	ConfirmationDialog *dialog = Object::cast_to<ConfirmationDialog>(ObjectDB::get_instance(reload_dialog));
	if (!dialog) {
		dialog = memnew(ConfirmationDialog);
		dialog->set_title(TTR("Reload Data File"));
		dialog->set_ok_button_text(TTR("Reload"));
		dialog->set_cancel_button_text(TTR("Keep Edits"));
		dialog->connect(SceneStringName(confirmed), callable_mp_static(&EditorDataDocument::_reload_confirmed));
		dialog->connect(SNAME("canceled"), callable_mp_static(&EditorDataDocument::_reload_canceled));
		EditorNode::get_singleton()->get_gui_base()->add_child(dialog);
		reload_dialog = dialog->get_instance_id();
	}
	PackedStringArray files;
	for (const String &path : reload_pending) {
		files.push_back(path.get_file());
	}
	dialog->set_text(vformat(TTR("%s changed on disk and has unsaved edits in a data dock.\nReload from disk and lose the edits?"), String(", ").join(files)));
	dialog->popup_centered();
}

bool EditorDataDocument::must_ask_before_reload(const Ref<Resource> &p_resource) {
	const Ref<EditorDataDocument> document = find(p_resource);
	return document.is_valid() && document->is_unsaved();
}

Ref<EditorDataDocument> EditorDataDocument::find(const Ref<Resource> &p_resource) {
	if (p_resource.is_null()) {
		return Ref<EditorDataDocument>();
	}
	EditorDataDocument **existing = registry.getptr(p_resource->get_instance_id());
	return existing ? Ref<EditorDataDocument>(*existing) : Ref<EditorDataDocument>();
}

void EditorDataDocument::_bind_methods() {
	ADD_SIGNAL(MethodInfo("mode_changed", PropertyInfo(Variant::INT, "mode")));
	ADD_SIGNAL(MethodInfo("text_changed"));
	ADD_SIGNAL(MethodInfo("flush_requested"));
	ADD_SIGNAL(MethodInfo("reloaded"));
	ADD_SIGNAL(MethodInfo("saved"));
}

EditorDataDocument::EditorDataDocument(const Ref<TextFile> &p_file) {
	file = p_file;
	history_id = DataTableActions::create_history_id();
	registry.insert(file->get_instance_id(), this);
}

EditorDataDocument::~EditorDataDocument() {
	if (file.is_valid()) {
		registry.erase(file->get_instance_id());
	}
	EditorUndoRedoManager *undo_redo = DataTableActions::test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo && undo_redo->has_history(history_id)) {
		undo_redo->discard_history(history_id);
	}
}
