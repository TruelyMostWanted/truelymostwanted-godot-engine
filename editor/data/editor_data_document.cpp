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

#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_load_task.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/text_file.h"
#include "core/io/text_values.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/undo_redo.h"
#include "editor/data/editor_data_formats.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_toaster.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/text_edit.h"
#include "scene/scene_string_names.h"

static String _lf(const String &p_text) {
	return p_text.replace("\r\n", "\n");
}

Array EditorDataDocument::text_change(const String &p_before, const String &p_after) {
	const int common = MIN(p_before.length(), p_after.length());
	int from = 0;
	while (from < common && p_before[from] == p_after[from]) {
		from++;
	}
	int tail = 0;
	while (tail < common - from && p_before[p_before.length() - 1 - tail] == p_after[p_after.length() - 1 - tail]) {
		tail++;
	}
	return Array{ from, p_before.substr(from, p_before.length() - from - tail), p_after.substr(from, p_after.length() - from - tail) };
}

bool EditorDataDocument::splice_text(const String &p_text, const Array &p_change, bool p_redo, String &r_text) {
	if (p_change.size() != 3 || p_text.is_empty()) {
		return false;
	}
	const int from = p_change[0];
	const String remove = p_change[p_redo ? 1 : 2];
	const String insert = p_change[p_redo ? 2 : 1];
	if (from + remove.length() > p_text.length() || p_text.substr(from, remove.length()) != remove) {
		return false; // The text is not the one the change was made on.
	}
	r_text = p_text.substr(0, from) + insert + p_text.substr(from + remove.length());
	return !r_text.is_empty();
}

int EditorDataDocument::acquire_history(const Ref<Resource> &p_resource) {
	ERR_FAIL_COND_V(p_resource.is_null(), create_history_id());
	const uint64_t key = p_resource->get_instance_id();
	SharedHistory *history = shared_histories.getptr(key);
	if (!history) {
		// A data text file has one history with its Script tab: the one of its document (#871).
		Ref<EditorDataDocument> document = get_for(p_resource);
		history = &shared_histories.insert(key, SharedHistory{ document.is_valid() ? document->get_history_id() : create_history_id(), 0, document })->value;
	}
	history->users++;
	return history->id;
}

bool EditorDataDocument::release_history(int p_history_id) {
	for (KeyValue<uint64_t, SharedHistory> &kv : shared_histories) {
		if (kv.value.id == p_history_id) {
			if (--kv.value.users > 0) {
				return false;
			}
			const Ref<EditorDataDocument> document = kv.value.document;
			shared_histories.erase(kv.key);
			// The Script tab may still have the document: it keeps the history (its last user discards it).
			return document.is_null() || document->get_reference_count() <= 1;
		}
	}
	return true;
}

int EditorDataDocument::get_history_users(int p_history_id) {
	for (const KeyValue<uint64_t, SharedHistory> &kv : shared_histories) {
		if (kv.value.id == p_history_id) {
			return kv.value.users;
		}
	}
	return 0;
}

UndoRedo *EditorDataDocument::get_history(int p_history_id) {
	if (test_undo_redo) {
		return test_undo_redo;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	return undo_redo && undo_redo->has_history(p_history_id) ? undo_redo->get_history_undo_redo(p_history_id) : nullptr;
}

String EditorDataDocument::step_history(int p_history_id, bool p_redo) {
	UndoRedo *history = get_history(p_history_id);
	if (!history || (p_redo ? !history->has_redo() : !history->has_undo())) {
		return String();
	}
	const String action = p_redo ? history->get_action_name(history->get_current_action() + 1) : history->get_current_action_name();
	bool done = false;
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo) {
		done = p_redo ? undo_redo->redo_history(p_history_id) : undo_redo->undo_history(p_history_id);
	} else {
		done = p_redo ? history->redo() : history->undo();
	}
	for (const KeyValue<ObjectID, EditorDataDocument *> &E : registry) {
		if (E.value->history_id == p_history_id) {
			E.value->_update_unsaved();
			break;
		}
	}
	return done ? action : String();
}

String EditorDataDocument::get_text_of(const Resource *p_resource) {
	// JSON is Godot's class, a Resource and no TextFile: its text is the kept one, or its data.
	if (const JSON *json = Object::cast_to<JSON>(p_resource)) {
		const String text = json->get_parsed_text();
		return text.is_empty() && json->get_data().get_type() != Variant::NIL ? JSON::stringify(json->get_data(), "\t", false, true) : text;
	}
	const TextFile *file = Object::cast_to<TextFile>(p_resource);
	return file ? file->get_text() : String();
}

bool EditorDataDocument::is_not_utf8(const String &p_path) {
	if (p_path.is_empty() || p_path.contains("::") || !FileAccess::exists(p_path)) {
		return false;
	}
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(p_path);
	return !TextFile::is_utf8(bytes.ptr(), bytes.size());
}

Error EditorDataDocument::set_text_of(const Ref<Resource> &p_resource, const String &p_text) {
	ERR_FAIL_COND_V(!is_text_resource(p_resource.ptr()), ERR_INVALID_PARAMETER);
	// Some classes emit `changed` with a new text, JSON and a plain TextFile do not: the docks follow exactly one signal.
	const bool was_blocking = p_resource->is_blocking_signals();
	p_resource->set_block_signals(true);
	Error json_error = FAILED;
	if (JSON *json = Object::cast_to<JSON>(p_resource.ptr())) {
		if (p_text.find_char(0xFFFD) >= 0 && is_not_utf8(json->get_path())) {
			json->set_data(Variant()); // The text of a file that cannot be read stays empty, as in the other formats.
		} else {
			json_error = json->parse(p_text, true);
		}
	} else {
		Object::cast_to<TextFile>(p_resource.ptr())->set_text(p_text);
	}
	p_resource->set_block_signals(was_blocking);
	EditorDataFormat::release_shared_trees(p_text);
	p_resource->emit_changed();
	if (json_error == OK && p_text.find_char(0xFFFD) < 0) {
		return OK; // get_error_of() would parse it again.
	}
	int line = 0;
	return get_error_of(p_resource, line).is_empty() ? OK : ERR_PARSE_ERROR;
}

String EditorDataDocument::get_error_of(const Ref<Resource> &p_resource, int &r_line) {
	r_line = 0;
	if (const JSON *json = Object::cast_to<JSON>(p_resource.ptr())) {
		// Godot reads bytes that are no UTF-8 as U+FFFD and reports nothing.
		if ((json->get_parsed_text().is_empty() || json->get_parsed_text().find_char(0xFFFD) >= 0) && is_not_utf8(json->get_path())) {
			return vformat(TTR("\"%s\" is not valid UTF-8."), json->get_path());
		}
		// Godot keeps the message after a later good text, so the text is asked again.
		Ref<JSON> check;
		check.instantiate();
		if (json->get_error_message().is_empty() || check->parse(get_text_of(json)) == OK) {
			return String();
		}
		r_line = check->get_error_line() + 1; // JSON counts lines from 0.
		return check->get_error_message();
	}
	const TextFile *file = Object::cast_to<TextFile>(p_resource.ptr());
	if (!file) {
		return String();
	}
	if (!file->get_error_message().is_empty()) {
		r_line = file->get_error_line();
		return file->get_error_message();
	}
	// A plain TextFile (`.cfg`, a format of a plugin) does not parse its text: its format does.
	if (file->get_class_name() != TextFile::get_class_static() || !is_data_file(p_resource) || file->get_text().strip_edges().is_empty()) {
		return String();
	}
	const Ref<EditorDataFormat> format = get_format_of(p_resource);
	const Ref<DataResult> result = format->check_text(file->get_text(), format->create_file_options(get_path_of(p_resource.ptr())));
	if (result.is_null() || result->is_ok() || result->get_error() == ERR_UNAVAILABLE) {
		return String();
	}
	r_line = result->get_error_line();
	return result->get_error_message();
}

bool EditorDataDocument::is_text_resource(const Object *p_object) {
	return Object::cast_to<JSON>(p_object) || Object::cast_to<TextFile>(p_object);
}

bool EditorDataDocument::is_table_resource(const Object *p_object) {
	if (!Object::cast_to<Resource>(p_object) || is_text_resource(p_object)) {
		return false;
	}
	const ScriptInstance *script = p_object->get_script_instance();
	if (script && script->is_placeholder()) {
		// A script that is not @tool does not run in the editor: only the methods of the class itself can be called.
		return ClassDB::has_method(p_object->get_class_name(), SNAME("to_data_table")) && ClassDB::has_method(p_object->get_class_name(), SNAME("set_from_data_table"));
	}
	return p_object->has_method(SNAME("to_data_table")) && p_object->has_method(SNAME("set_from_data_table"));
}

String EditorDataDocument::get_path_of(const Resource *p_resource) {
	if (!p_resource) {
		return String();
	}
	const TextFile *file = Object::cast_to<TextFile>(p_resource);
	return file && p_resource->get_path().is_empty() ? file->get_file_path() : p_resource->get_path();
}

Ref<EditorDataFormat> EditorDataDocument::get_format_of(const Ref<Resource> &p_resource) {
	const EditorDataFormats *formats = EditorDataFormats::get_singleton();
	if (!formats || !is_text_resource(p_resource.ptr())) {
		return Ref<EditorDataFormat>();
	}
	// A file that is not saved yet, or whose ending no format takes: the format has the name of its class (`CSV`).
	const Ref<EditorDataFormat> by_ending = formats->get_format_for_file(get_path_of(p_resource.ptr()));
	const Ref<EditorDataFormat> format = by_ending.is_valid() ? by_ending : formats->get_format(p_resource->get_class());
	// Binary and Parquet files have no text.
	return format.is_valid() && format->has_text() ? format : Ref<EditorDataFormat>();
}

bool EditorDataDocument::is_data_file(const Ref<Resource> &p_resource) {
	const Ref<EditorDataFormat> format = get_format_of(p_resource);
	return format.is_valid() && format->get_format_name() != "Markdown";
}

TextEditorBase *EditorDataDocument::_get_text_editor(const Ref<Resource> &p_resource) {
	if (p_resource.is_null() || !ScriptEditor::get_singleton()) {
		return nullptr;
	}
	return Object::cast_to<TextEditorBase>(ScriptEditor::get_singleton()->get_script_container()->get_resource_editor(p_resource));
}

String EditorDataDocument::take_over_text(const Ref<Resource> &p_resource) {
	TextEditorBase *text_editor = _get_text_editor(p_resource);
	const TextEdit *text_edit = text_editor ? Object::cast_to<TextEdit>(text_editor->get_base_editor()) : nullptr;
	if (text_edit && text_edit->get_text() != _lf(get_text_of(p_resource.ptr()))) {
		set_text_of(p_resource, text_edit->get_text()); // The text typed since the last idle check.
	}
	int line = 0;
	return get_error_of(p_resource, line);
}

void EditorDataDocument::push_text(const Ref<Resource> &p_resource) {
	TextEditorBase *text_editor = _get_text_editor(p_resource);
	const TextEdit *text_edit = text_editor ? Object::cast_to<TextEdit>(text_editor->get_base_editor()) : nullptr;
	// Reloading the same text would parse it again and emit `changed`: only a different text is pushed.
	if (text_edit && text_edit->get_text() != _lf(get_text_of(p_resource.ptr()))) {
		text_editor->reload_text();
	}
}

String EditorDataDocument::get_limit_format_of_path(const String &p_path) {
	const EditorDataFormats *formats = EditorDataFormats::get_singleton();
	const Ref<EditorDataFormat> format = formats ? formats->get_format_for_file(p_path) : Ref<EditorDataFormat>();
	return format.is_valid() ? format->get_format_name() : p_path.get_extension();
}

String EditorDataDocument::get_limit_format_of(const Ref<Resource> &p_resource) {
	const Ref<EditorDataFormat> format = get_format_of(p_resource);
	return format.is_valid() ? format->get_format_name() : get_limit_format_of_path(get_path_of(p_resource.ptr()));
}

String EditorDataDocument::get_max_file_size_setting(const String &p_format) {
	const String format = p_format.to_lower();
	return vformat("data_files/%s/max_file_size_mb", format == "cfg" ? String("ini") : format);
}

int64_t EditorDataDocument::get_max_file_size(const String &p_format) {
	const EditorSettings *settings = EditorSettings::get_singleton();
	const String setting = get_max_file_size_setting(p_format);
	const int megabytes = settings && settings->has_setting(setting) ? int(settings->get_setting(setting)) : DEFAULT_MAX_FILE_SIZE_MB;
	return int64_t(MAX(megabytes, 1)) * 1024 * 1024;
}

String EditorDataDocument::get_too_large_hint(const String &p_format, int64_t p_file_size) {
	const String size = String::humanize_size(p_file_size);
	const String limit = String::humanize_size(get_max_file_size(p_format));
	const String setting = get_max_file_size_setting(p_format);
	const EditorSettings *settings = EditorSettings::get_singleton();
	if (settings && !settings->has_setting(setting)) { // A format of a plugin: no setting to name.
		return vformat(TTR("The file has %s, the docks show files up to %s. Edit the file in the script editor or split it into smaller files."), size, limit);
	}
	return vformat(TTR("The file has %s, the docks show files up to %s (Editor Setting \"%s\"). Edit the file in the script editor, split it into smaller files, or raise the setting."), size, limit, setting);
}

bool EditorDataDocument::is_too_large(const Ref<Resource> &p_resource) {
	if (!is_text_resource(p_resource.ptr())) {
		return false;
	}
	const int64_t limit = get_max_file_size(get_limit_format_of(p_resource));
	if (get_text_of(p_resource.ptr()).length() > limit) {
		return true;
	}
	const String path = p_resource->get_path();
	return path.is_resource_file() && FileAccess::exists(path) && FileAccess::get_size(path) > limit;
}

// At least one record and a key that every record has.
static bool _has_shared_key(const Array &p_records) {
	if (p_records.is_empty() || p_records[0].get_type() != Variant::DICTIONARY) {
		return false;
	}
	for (const KeyValue<Variant, Variant> &kv : Dictionary(p_records[0])) {
		bool shared = true;
		for (int idx = 1; idx < p_records.size() && shared; idx++) {
			shared = p_records[idx].get_type() == Variant::DICTIONARY && Dictionary(p_records[idx]).has(kv.key);
		}
		if (shared) {
			return true;
		}
	}
	return false;
}

// A list of records with a shared key anywhere in the data. The rows of a list are not searched; a dictionary of records is not
// a list, but a list inside its rows may be one. A value that the format shows as one cell is no record.
static bool _has_record_list(const Variant &p_value, int p_depth, const Ref<EditorDataFormat> &p_format) {
	if (p_depth > 8) {
		return false;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array list = p_value;
		bool records = !list.is_empty();
		bool filled = false;
		for (const Variant &element : list) {
			records = records && element.get_type() == Variant::DICTIONARY && p_format->get_cell_text(element).is_empty();
			filled = filled || (element.get_type() == Variant::DICTIONARY && !Dictionary(element).is_empty());
		}
		if (records && filled) {
			return _has_shared_key(list);
		}
		for (const Variant &element : list) {
			if (_has_record_list(element, p_depth + 1, p_format)) {
				return true;
			}
		}
		return false;
	}
	if (p_value.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary map = p_value;
	bool rows = !map.is_empty();
	bool filled = false;
	for (const KeyValue<Variant, Variant> &kv : map) {
		rows = rows && kv.value.get_type() == Variant::DICTIONARY;
		filled = filled || (kv.value.get_type() == Variant::DICTIONARY && !Dictionary(kv.value).is_empty());
	}
	rows = rows && filled;
	const bool is_tuple = p_format->get_format_name() == "RON" && map.has("$tuple");
	for (const KeyValue<Variant, Variant> &kv : map) {
		if (is_tuple && kv.value.get_type() == Variant::ARRAY) {
			for (const Variant &value : Array(kv.value)) { // The values of one choice are no list of the file.
				if (_has_record_list(value, p_depth + 2, p_format)) {
					return true;
				}
			}
			continue;
		}
		if (kv.value.get_type() == Variant::ARRAY || (!rows && kv.value.get_type() == Variant::DICTIONARY)) {
			if (_has_record_list(kv.value, p_depth + 1, p_format)) {
				return true;
			}
		}
	}
	return false;
}

// An XML element with at least two child elements of one tag that carry attributes and no text.
static bool _has_element_list(const Dictionary &p_element, int p_depth) {
	if (p_depth > 8) {
		return false;
	}
	const Array children = p_element.get(TextValues::XML_KEY_CHILDREN, Array());
	HashMap<String, int> by_tag;
	for (const Variant &child : children) {
		if (child.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary element = child;
		bool text = false;
		for (const Variant &grand : Array(element.get(TextValues::XML_KEY_CHILDREN, Array()))) {
			text = text || grand.get_type() == Variant::STRING;
		}
		if (!text && !Dictionary(element.get(TextValues::XML_KEY_ATTRIBUTES, Dictionary())).is_empty()) {
			by_tag[String(element.get(TextValues::XML_KEY_NAME, String()))]++;
		}
		if (_has_element_list(element, p_depth + 1)) {
			return true;
		}
	}
	for (const KeyValue<String, int> &kv : by_tag) {
		if (kv.value >= 2) {
			return true;
		}
	}
	return false;
}

// True for a numbered section: `[items/0]`, `[items.1]` or `[item_1]`. The name before the number is not empty.
static bool _is_numbered_section(const String &p_section) {
	for (int i = 0; i < p_section.length(); i++) {
		if (p_section[i] == '.' || p_section[i] == '/') {
			return i > 0 && p_section.substr(i + 1).get_slicec('.', 0).get_slicec('/', 0).is_valid_int();
		}
	}
	const int underscore = p_section.rfind_char('_');
	const String number = p_section.substr(underscore + 1);
	return underscore > 0 && number.is_valid_int() && is_digit(number[0]);
}

bool EditorDataDocument::can_open_automatically(const Ref<Resource> &p_resource) {
	const Ref<EditorDataFormat> format = get_format_of(p_resource);
	const String name = format.is_valid() ? format->get_format_name() : String();
	if (!is_data_file(p_resource) || name == "CFG" || is_too_large(p_resource)) {
		return false;
	}
	if (name == "CSV") {
		return true; // Every CSV is a table, also one with a path column (#810 decision of 2026-12-15): the Tree dock never opens CSV.
	}
	const Variant data = format->get_shared_tree(get_text_of(p_resource.ptr()), format->create_file_options(get_path_of(p_resource.ptr())));
	if (name == "INI") {
		// Numbered sections are a table (#810 decision of 2026-12-15); named sections are a tree.
		if (data.get_type() != Variant::DICTIONARY) {
			return false;
		}
		for (const KeyValue<Variant, Variant> &kv : Dictionary(data)) {
			if (kv.value.get_type() == Variant::ARRAY && !Array(kv.value).is_empty() && Array(kv.value)[0].get_type() == Variant::DICTIONARY) {
				return true; // `[items/0]`, `[items/1]`: the tree gives them as a list.
			}
			if (kv.value.get_type() != Variant::DICTIONARY) {
				continue;
			}
			if (_is_numbered_section(String(kv.key))) {
				return true; // `[item_1]`
			}
			for (const KeyValue<Variant, Variant> &sub : Dictionary(kv.value)) {
				if (sub.value.get_type() == Variant::DICTIONARY && String(sub.key).is_valid_int()) {
					return true; // `[items.0]`: the tree nests the sections by their names.
				}
			}
		}
		return false;
	}
	if (name == "XML") {
		return data.get_type() == Variant::DICTIONARY && _has_element_list(data, 0);
	}
	// A single record with plain values is a table of one row (#810 decision of 2026-12-15).
	return (data.get_type() == Variant::DICTIONARY && DataTableRecords::is_single_record(data) && format->get_cell_text(data).is_empty()) || _has_record_list(data, 0, format);
}

const StringName &EditorDataDocument::tables_dock() {
	static const StringName name = StringName("Tables");
	return name;
}

const StringName &EditorDataDocument::tree_dock() {
	static const StringName name = StringName("Tree");
	return name;
}

// A data file that loads as a streamed table (CSV, JSON) above the limit of its format is no document of the docks; it opens
// as plain text.
bool EditorDataDocument::is_above_document_limit(const String &p_path) {
	if (p_path.contains("::") || DataTableLoadTask::check_path(p_path) != OK) {
		return false;
	}
	const String type = ResourceLoader::get_resource_type(p_path);
	if (type != JSON::get_class_static() && !ClassDB::is_parent_class(type, TextFile::get_class_static())) {
		return false; // SQLite, translation CSVs and catalogs load as they are.
	}
	const Ref<EditorDataFormat> format = EditorDataFormats::get_singleton() ? EditorDataFormats::get_singleton()->get_format_for_file(p_path) : Ref<EditorDataFormat>();
	if (format.is_null() || format->get_format_name() == "Markdown") {
		return false;
	}
	return FileAccess::get_size(p_path) > get_max_file_size(format->get_format_name());
}

bool EditorDataDocument::is_supported(const Ref<Resource> &p_resource) {
	if (is_table_resource(p_resource.ptr())) {
		return true;
	}
	return is_text_resource(p_resource.ptr()) && !is_above_document_limit(p_resource->get_path()) && get_format_of(p_resource).is_valid();
}

Ref<EditorDataDocument> EditorDataDocument::get_for(const Ref<Resource> &p_resource) {
	if (!is_supported(p_resource)) {
		return Ref<EditorDataDocument>();
	}
	EditorDataDocument **existing = registry.getptr(p_resource->get_instance_id());
	if (existing) {
		return Ref<EditorDataDocument>(*existing);
	}
	if (const JSON *json = Object::cast_to<JSON>(p_resource.ptr())) {
		if (json->get_parsed_text().find_char(0xFFFD) >= 0 && is_not_utf8(json->get_path())) {
			set_text_of(p_resource, json->get_parsed_text()); // Empties it: the Script tab shows no broken letters.
		}
	}
	Ref<EditorDataDocument> document;
	document.instantiate(p_resource);
	return document;
}

UndoRedo *EditorDataDocument::_get_history() const {
	return get_history(history_id);
}

String EditorDataDocument::get_text() const {
	return get_text_of(file.ptr());
}

void EditorDataDocument::_check_error() const {
	// The check can read the whole text (a plain TextFile, JSON): once per text. The kept copy shares its memory with the text of the file.
	const String text = get_text();
	if (!error_checked || text != checked_text) {
		checked_error = get_error_of(file, checked_error_line);
		checked_text = text;
		error_checked = true;
	}
}

bool EditorDataDocument::has_error() const {
	return !get_error_message().is_empty();
}

String EditorDataDocument::get_error_message() const {
	_check_error();
	return checked_error;
}

int EditorDataDocument::get_error_line() const {
	_check_error();
	return checked_error_line;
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
	if (extension == "toon") {
		// Only whole lines are comments: a ` #` behind a value is text.
		int count = 0;
		for (int from = 0; from < p_text.length(); from++) {
			while (from < p_text.length() && p_text[from] == ' ') {
				from++;
			}
			count += from < p_text.length() && p_text[from] == '#' ? 1 : 0;
			from = p_text.find_char('\n', from);
			if (from < 0) {
				break;
			}
		}
		return count;
	}
	if (extension != "yaml" && extension != "yml" && extension != "toml" && extension != "ron") {
		return 0;
	}
	int count = 0;
	if (extension == "ron") {
		for (int i = 0; i < p_text.length(); i++) {
			const char32_t c = p_text[i];
			if (c == '/' && i + 1 < p_text.length() && (p_text[i + 1] == '/' || p_text[i + 1] == '*')) {
				count++;
				i = p_text[i + 1] == '/' ? p_text.find_char('\n', i) : p_text.find("*/", i + 2);
			} else if (c == '\'' && i + 2 < p_text.length() && p_text[i + 2] == '\'') {
				i += 2; // The character `'"'` opens no text.
			} else if (c == '"') {
				int hashes = 0;
				while (hashes < i && p_text[i - 1 - hashes] == '#') {
					hashes++;
				}
				if (hashes > 0 || (i > 0 && p_text[i - 1] == 'r')) {
					i = p_text.find("\"" + String("#").repeat(hashes), i + 1); // `r#"..."#`, without escapes.
				} else {
					for (i++; i < p_text.length() && p_text[i] != '"'; i++) {
						i += p_text[i] == '\\' ? 1 : 0;
					}
				}
			}
			if (i < 0) {
				break;
			}
		}
		return count;
	}
	if (extension == "toml") {
		// Outside a string a `#` always starts a comment, also right behind a value; a string can go over several lines.
		for (int i = 0; i < p_text.length(); i++) {
			const char32_t c = p_text[i];
			if (c == '#') {
				count++;
				i = p_text.find_char('\n', i);
				if (i < 0) {
					break;
				}
			} else if (c == '"' || c == '\'') {
				const String fence = String::chr(c).repeat(3);
				const bool lines = p_text.substr(i, 3) == fence;
				for (i += lines ? 3 : 1; i < p_text.length(); i++) {
					if (c == '"' && p_text[i] == '\\') {
						i++;
					} else if (lines ? p_text.substr(i, 3) == fence : (p_text[i] == c || p_text[i] == '\n')) {
						i += lines ? 2 : 0;
						while (lines && i + 1 < p_text.length() && p_text[i + 1] == c) {
							i++; // Quotes of the text right before its end.
						}
						break;
					}
				}
			}
		}
		return count;
	}
	char32_t quote = 0;
	char32_t previous = '\n';
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == '\n') {
			quote = 0; // A quoted value of this format ends on its line; multi-line strings are rare in data files.
		} else if (quote) {
			if (c == '\\' && quote == '"' && i + 1 < p_text.length() && p_text[i + 1] != '\n') {
				i++; // An escaped character; the quote behind `C:\\` is a real one.
			} else if (c == quote) {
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
	const String extension = get_path_of(file.ptr()).get_extension();
	return extension.to_lower() == "ron" ? 0 : count_comments(get_text(), extension);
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
	const String before = get_text();
	if (before == p_text) {
		return false;
	}
	set_text_of(file, p_text);
	const String after = get_text();
	if (after == before) {
		return false;
	}
	const Array change = text_change(before, after);
	const String name = p_name.is_empty() ? TTR("Edit Text") : p_name;
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = test_undo_redo;
	if (undo_redo) {
		undo_redo->create_action_for_history(name, history_id);
		undo_redo->force_fixed_history();
		history = undo_redo->get_history_undo_redo(history_id);
	} else {
		ERR_FAIL_NULL_V(history, false);
		history->create_action(name);
	}
	// Each step knows the whole text it starts from, so a step on another text is refused instead of splicing at a wrong place.
	// The steps name the document by its id: a method of the document would hold a reference, so the document and its history
	// would keep each other until the editor ends (and the document would delete the history a second time then).
	const uint64_t id = get_instance_id();
	history->add_do_method(callable_mp_static(&EditorDataDocument::_apply_change_step).bind(id, change, true, before.hash()));
	history->add_undo_method(callable_mp_static(&EditorDataDocument::_apply_change_step).bind(id, change, false, after.hash()));
	if (undo_redo) {
		undo_redo->commit_action(false);
	} else {
		history->commit_action(false);
	}
	// The Script tab, the docks and the Inspector preview follow every committed text.
	emit_signal(SNAME("text_changed"));
	_update_unsaved();
	return true;
}

void EditorDataDocument::_apply_change_step(uint64_t p_document_id, const Array &p_change, bool p_redo, uint32_t p_text_hash) {
	if (EditorDataDocument *document = ObjectDB::get_instance<EditorDataDocument>(ObjectID(p_document_id))) {
		document->_apply_change(p_change, p_redo, p_text_hash);
	}
}

void EditorDataDocument::_apply_change(const Array &p_change, bool p_redo, uint32_t p_text_hash) {
	const String current = get_text();
	String text;
	if (current.hash() != p_text_hash || !splice_text(current, p_change, p_redo, text)) {
		ERR_PRINT_ED(TTR("The text changed outside the history of this file: the undo step is skipped."));
		return; // The text is not the one the step was made on.
	}
	stepping = true;
	set_text_of(file, text);
	emit_signal(SNAME("text_changed"));
	stepping = false;
}

void EditorDataDocument::_after_text_step() {
	if (mode == MODE_EDIT && has_error()) {
		set_mode(MODE_VIEW); // The undo landed on a text with an error (D4).
	}
}

String EditorDataDocument::undo() {
	emit_signal(SNAME("flush_requested"));
	const String name = step_history(history_id, false);
	_after_text_step();
	return name;
}

String EditorDataDocument::redo() {
	emit_signal(SNAME("flush_requested"));
	const String name = step_history(history_id, true);
	_after_text_step();
	return name;
}

bool EditorDataDocument::is_held_by_dock() const {
	return get_history_users(history_id) > 0;
}

bool EditorDataDocument::has_undo() const {
	const UndoRedo *history = _get_history();
	return history && history->has_undo();
}

bool EditorDataDocument::has_redo() const {
	const UndoRedo *history = _get_history();
	return history && history->has_redo();
}

void EditorDataDocument::_update_unsaved() {
	// The undo history counts a step only after it ran, so `text_changed` comes too early for `(*)`.
	const bool unsaved = is_unsaved();
	if (unsaved != last_unsaved) {
		last_unsaved = unsaved;
		emit_signal(SNAME("unsaved_changed"));
	}
}

bool EditorDataDocument::check_missing() {
	const bool now_missing = _has_own_path() && !FileAccess::exists(file->get_path());
	if (now_missing == missing) {
		return missing;
	}
	missing = now_missing;
	_update_unsaved();
	if (missing && EditorToaster::get_singleton()) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("%s was deleted on disk. Its text stays open; saving writes the file again."), file->get_path().get_file()), EditorToaster::SEVERITY_WARNING);
	}
	return missing;
}

void EditorDataDocument::_filesystem_changed() {
	check_missing();
}

bool EditorDataDocument::is_unsaved() const {
	return missing || has_unsaved_edits(); // Missing: the text is nowhere on disk.
}

bool EditorDataDocument::has_unsaved_edits() const {
	if (stepping) {
		return last_unsaved; // The EditorUndoRedoManager counts a step only after it ran; `_update_unsaved()` follows then.
	}
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo) {
		return undo_redo->has_history(history_id) && undo_redo->is_history_unsaved(history_id);
	}
	const UndoRedo *history = _get_history();
	return history && history->get_version() != saved_version;
}

void EditorDataDocument::mark_saved() {
	missing = false;
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo) {
		if (undo_redo->has_history(history_id)) {
			undo_redo->set_history_as_saved(history_id);
		}
	} else if (const UndoRedo *history = _get_history()) {
		saved_version = history->get_version();
	}
	_update_unsaved();
	emit_signal(SNAME("saved"));
}

void EditorDataDocument::mark_unsaved() {
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo) {
		undo_redo->set_history_as_unsaved(history_id);
	} else {
		saved_version = UINT64_MAX; // No step of the history has it.
	}
	_update_unsaved();
}

String EditorDataDocument::get_scene_path_of(const Ref<Resource> &p_resource) {
	return p_resource.is_valid() && p_resource->get_path().contains("::") ? p_resource->get_path().get_slice("::", 0) : String();
}

void EditorDataDocument::mark_scene_unsaved(const Ref<Resource> &p_resource) {
	const String scene_path = get_scene_path_of(p_resource);
	if (scene_path.is_empty() || !EditorNode::get_singleton()) {
		return;
	}
	const int scene_history = EditorNode::get_editor_data().get_scene_history_id_from_path(scene_path);
	if (scene_history > 0) {
		EditorUndoRedoManager::get_singleton()->set_history_as_unsaved(scene_history);
	}
}

bool EditorDataDocument::_has_own_path() const {
	const String path = file->get_path();
	return !path.is_empty() && !path.contains("::"); // Not a new file and not a built-in resource.
}

Error EditorDataDocument::save() {
	const String path = file->get_path();
	ERR_FAIL_COND_V_MSG(!_has_own_path(), ERR_FILE_BAD_PATH, "EditorDataDocument: the file has no path to save to.");
	emit_signal(SNAME("flush_requested"));
	if (show_save_refusal(file, path)) {
		return ERR_FILE_CANT_WRITE;
	}
	if (is_table_resource(file.ptr())) {
		// Through the editor, as from the Inspector: it names a failed save and tells the others (`resource_saved`).
		if (EditorNode::get_singleton()) {
			EditorNode::get_singleton()->save_resource_in_path(file, path); // The Tables dock calls mark_saved() on `resource_saved`.
			return is_unsaved() ? ERR_FILE_CANT_WRITE : OK;
		}
		const Error save_err = ResourceSaver::save(file, path);
		if (save_err == OK) {
			mark_saved();
		}
		return save_err;
	}
	Error err = OK;
	const OwnSaveErrors own_errors;
	if (TextFile *text_file = Object::cast_to<TextFile>(file.ptr())) {
		err = text_file->save(path);
	} else {
		Ref<FileAccess> disk = FileAccess::open(path, FileAccess::WRITE, &err);
		if (err == OK) {
			disk->store_string(get_text());
			disk.unref(); // The safe save of the editor replaces the file only now.
		}
	}
	if (err == OK && !is_written(file, path)) {
		err = ERR_FILE_CANT_WRITE;
	}
	if (err != OK) {
		show_save_error(path);
		return err;
	}
	if (ResourceSaver::get_timestamp_on_save()) {
		file->set_last_modified_time(FileAccess::get_modified_time(path)); // Not read back as a change from outside.
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	mark_saved();
	return OK;
}

String EditorDataDocument::get_save_refusal(const Ref<Resource> &p_resource, const String &p_path) {
	if ((is_text_resource(p_resource.ptr()) || is_table_resource(p_resource.ptr())) && FileAccess::exists(p_path) && FileAccess::get_read_only_attribute(p_path)) {
		return vformat(TTR("\"%s\" is read-only, so it is not overwritten. Its edits stay open as unsaved."), p_path);
	}
	if (const TextFile *text_file = Object::cast_to<TextFile>(p_resource.ptr())) {
		return text_file->get_save_refusal(p_path);
	}
	// JSON is Godot's class and does not know that it lost bytes: the file on disk tells.
	if (Object::cast_to<JSON>(p_resource.ptr()) && p_path == p_resource->get_path() && is_not_utf8(p_path)) {
		return vformat(TTR("\"%s\" could not be read, so it is not overwritten. Convert the file to UTF-8 and reload it, or save to another path."), p_path);
	}
	return String();
}

bool EditorDataDocument::is_written(const Ref<Resource> &p_resource, const String &p_path) {
	if (!is_text_resource(p_resource.ptr()) || p_path.is_empty() || p_path.contains("::")) {
		return true; // Not a text file of its own.
	}
	Error err = OK;
	const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(p_path, &err);
	const CharString text = get_text_of(p_resource.ptr()).utf8();
	const bool has_bom = bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF;
	const int64_t start = has_bom && bytes.size() != text.length() ? 3 : 0;
	return err == OK && bytes.size() - start == text.length() && (text.length() == 0 || memcmp(bytes.ptr() + start, text.get_data(), text.length()) == 0);
}

void EditorDataDocument::show_save_error(const String &p_path) {
	// Short in the toast, which covers the status line; the output log keeps the detail and how to retry (#879).
	const String message = vformat(TTR("\"%s\" could not be written (in use or read-only). Changes kept."), p_path);
	if (EditorToaster::get_singleton() && !is_quitting()) {
		EditorToaster::get_singleton()->popup_str(message, EditorToaster::SEVERITY_ERROR);
		print_line(vformat(TTR("\"%s\" was not written: another program has it open or locked, or it is read-only. Its edits stay open as unsaved; close the other program or clear the read-only flag, then save again."), p_path));
	} else {
		ERR_PRINT(message);
	}
}

bool EditorDataDocument::is_quitting() {
	// SceneTree.quit() in a plugin skips the question for unsaved files; the editor then leaves the tree without is_exiting().
	EditorNode *editor = EditorNode::get_singleton();
	return editor && (editor->is_exiting() || !editor->get_gui_base()->is_inside_tree());
}

bool EditorDataDocument::show_save_refusal(const Ref<Resource> &p_resource, const String &p_path) {
	const String refusal = get_save_refusal(p_resource, p_path);
	if (refusal.is_empty()) {
		return false;
	}
	if (EditorNode::get_singleton() && EditorNode::get_singleton()->get_gui_base()->is_inside_tree()) { // Not while the editor is torn down.
		// Ctrl+S saves the script and then everything else, so the same file is refused more than once.
		const Window *open = EditorNode::get_singleton()->get_last_exclusive_window();
		const AcceptDialog *dialog = Object::cast_to<AcceptDialog>(open);
		if (!open || open == EditorNode::get_singleton()->get_window()) {
			EditorNode::get_singleton()->show_warning(refusal);
		} else if ((!dialog || dialog->get_text() != refusal) && EditorToaster::get_singleton()) {
			EditorToaster::get_singleton()->popup_str(refusal, EditorToaster::SEVERITY_ERROR);
		}
	}
	return true;
}

int EditorDataDocument::save_all() {
	if (is_quitting()) {
		return 0; // Quitting without saving drops the edits.
	}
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

bool EditorDataDocument::loses_edits_on_close() const {
	return has_unsaved_edits() && _has_own_path(); // A built-in resource keeps its edits in its scene.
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
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo && undo_redo->has_history(history_id)) {
		undo_redo->clear_history(history_id);
		undo_redo->set_history_as_saved(history_id);
	} else if (UndoRedo *history = _get_history()) {
		history->clear_history();
		saved_version = history->get_version();
	}
	missing = false;
	_update_unsaved();
	if (mode == MODE_EDIT && has_error()) {
		mode = MODE_VIEW;
		edited_in = StringName();
		emit_signal(SNAME("mode_changed"), int(mode));
	}
	emit_signal(SNAME("reloaded"));
	emit_signal(SNAME("text_changed"));
	file->emit_changed();
	file->notify_property_list_changed(); // The Inspector preview reads the file again.
}

void EditorDataDocument::reload_from_disk(const Ref<Resource> &p_resource) {
	ERR_FAIL_COND(p_resource.is_null());
	const String path = p_resource->get_path();
	if (Object::cast_to<JSON>(p_resource.ptr()) && FileAccess::exists(path)) {
		set_text_of(p_resource, FileAccess::get_file_as_string(path)); // Godot's reload copies the data only: the layout of the text would be lost.
	} else {
		p_resource->reload_from_file();
	}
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

void EditorDataDocument::file_changed_on_disk(const Ref<Resource> &p_resource) {
	ERR_FAIL_COND(p_resource.is_null());
	// A data file open in the Script tab is asked for there on focus in, like a script; reading it here first would lose its
	// edits before the question.
	if (find(p_resource).is_valid() && _get_text_editor(p_resource)) {
		return;
	}
	if (must_ask_before_reload(p_resource)) {
		ask_reload_from_disk(p_resource); // Open only in a dock: its unsaved edits are not lost silently.
		return;
	}
	reload_from_disk(p_resource);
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
	ADD_SIGNAL(MethodInfo("unsaved_changed"));
}

EditorDataDocument::EditorDataDocument(const Ref<Resource> &p_file) {
	file = p_file;
	history_id = create_history_id();
	registry.insert(file->get_instance_id(), this);
	if (EditorUndoRedoManager::get_singleton()) {
		// Both come after a step is done: a new one, an undo or a redo.
		EditorUndoRedoManager::get_singleton()->connect(SNAME("history_changed"), callable_mp(this, &EditorDataDocument::_update_unsaved));
		EditorUndoRedoManager::get_singleton()->connect(SNAME("version_changed"), callable_mp(this, &EditorDataDocument::_update_unsaved));
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->connect(SNAME("filesystem_changed"), callable_mp(this, &EditorDataDocument::_filesystem_changed));
	}
}

EditorDataDocument::~EditorDataDocument() {
	EditorDataFormat::release_shared_trees();
	if (file.is_valid()) {
		registry.erase(file->get_instance_id());
	}
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo && undo_redo->has_history(history_id)) {
		undo_redo->discard_history(history_id);
	}
}
