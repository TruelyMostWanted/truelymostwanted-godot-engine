/**************************************************************************/
/*  data_deserialize_from_dialog.h                                        */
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

#pragma once

#include "core/templates/hash_set.h"
#include "editor/data/data_serialize_backend.h"
#include "editor/data/data_transfer_request.h"
#include "editor/data/editor_data_format.h"
#include "scene/gui/dialogs.h"

class Button;
class CheckBox;
class EditorFileDialog;
class Label;
class LineEdit;
class OptionButton;
class Tree;

// Deserialize From... (#868): pick a file, see what arrives, then confirm (`deserialize-preview.png`,
// `node-deserialize-preview.png`, `resource-menu.png`). One preview for arrays, dictionaries, resources and nodes. A value that
// does not fit blocks the button and nothing changes; an unknown name is only a note; node trees never create nodes. Replace is
// the default (never remembered), Append the other choice; the change is one undo step.
class DataDeserializeFromDialog : public ConfirmationDialog {
	GDCLASS(DataDeserializeFromDialog, ConfirmationDialog);

	struct Pending {
		Variant new_value; // Collections: the value for the property (replace or append applied).
		Vector<NodeRecords::Change> changes; // Resources and nodes.
		Vector<NodeRecords::Change> metadata_changes; // Resources: not in the preview, no variables.
		bool valid = false;
	};

	DataTransferRequest request;
	DataSerializeBackend::Format format;
	bool has_format = false;
	Pending pending;
	// Of the file that _load() shows, see _get_file_columns().
	Vector<DataSerializeBackend::FileColumn> file_columns;
	bool has_file_columns = false;
	Ref<Resource> created; // The new resource for a property that holds none (`request.property` of a TARGET_RESOURCE).

	LineEdit *file_edit = nullptr;
	Button *file_button = nullptr;
	Label *mode_label = nullptr;
	CheckBox *replace_radio = nullptr;
	LineEdit *into_edit = nullptr; // Parquet: what the columns are read into (`serialize-as-parquet.png`).
	CheckBox *append_radio = nullptr;
	Label *preview_label = nullptr;
	Tree *preview_tree = nullptr;
	Tree *notes_tree = nullptr;
	Label *footer_label = nullptr;
	EditorFileDialog *file_dialog = nullptr;
	bool updating = false;

	// A file with several named lists (JSON, YAML, TOML, XML, INI): the List picker chooses one; it is the `name` option.
	Label *list_label = nullptr;
	OptionButton *list_choice = nullptr;
	String chosen_list;

public:
	// The class a resource property without a value takes: one known class that can be created, else empty (an abstract class, a
	// list of classes, a plain Resource, a property that has a value).
	static String get_empty_resource_class(const Object *p_owner, const StringName &p_property);

	// A value of a record that does not fit its variable, found by reading the records one by one.
	struct BadValue {
		int record = 0;
		String variable;
		String message;
	};

	// The Array or Dictionary that replaces the value (`p_append` false) or is added to it; `p_read` is the value of the file.
	static Variant apply_mode(const Variant &p_current, const Variant &p_read, bool p_append);
	// The variable of `p_record` that takes a column (`reward.gold`: of the object in `reward`); empty if there is none. A record
	// that is no object takes every column under its own name.
	static String find_variable(const Variant &p_record, const String &p_column);
	// What the preview says about a column: its variable and a note, or that it is skipped.
	static String get_column_note(const DataSerializeBackend::FileColumn &p_column, const String &p_variable, bool p_has_defaults);
	// The names of the lists of a plain document: the keys whose value is an Array, in the order of the file.
	static PackedStringArray get_list_names(const Variant &p_plain);
	// The index of the list to select: the chosen name, else the first list.
	static int get_list_index(const PackedStringArray &p_names, const String &p_chosen);
	// True when the file has variables, but not one that the class knows: nothing of it would be read.
	static bool has_no_known_variable(const Variant &p_plain, const PackedStringArray &p_warnings);
	// Reads one resource. When its variables are below a name (`[Resource]`), reads that one and sets the name in p_options;
	// r_names has every name of the file that can be picked.
	static Ref<DataResult> read_resource(const DataSerializeBackend::Format &p_format, const String &p_path, const Variant &p_type, const Ref<Resource> &p_options, const Ref<Resource> &p_binary_layout, const String &p_chosen, PackedStringArray &r_names);
	// The line of a note about a bad value (bug 39): the file line of its row (flat formats); in a nested file the line of the
	// key of `p_variable` in record `p_record` of `p_records`, searched in `p_text` after the list `p_list` (0: not found).
	static int get_bad_line(bool p_flat, const String &p_text, const Array &p_records, int p_record, const String &p_variable, const String &p_list = String());
	// The 1-based line of occurrence `p_occurrence` of `p_key` used as a key (`key:`, `"key":`, `key =`, `key="`, `<key>`),
	// counted from line `p_from_line`; 0 if there is none.
	static int find_key_line(const String &p_text, const String &p_key, int p_occurrence, int p_from_line = 1);
	// The records of a file that do not fit `p_type`; one entry per failing value (`r_unknown`: names not in the class).
	// `p_editor_format` reads them by the rules of its format, null: DataMapper does.
	static void collect_bad(const Array &p_records, const Variant &p_type, const Ref<Resource> &p_options, Vector<BadValue> &r_bad, HashSet<String> &r_unknown, const Ref<EditorDataFormat> &p_editor_format = Ref<EditorDataFormat>());
	// The changes of a resource: each mapped property whose value in the file differs from the holder.
	static Vector<NodeRecords::Change> get_resource_changes(Object *p_holder, Object *p_loaded);
	// The changes of its metadata: a format keeps there what the class has no variable for, and its next save needs it.
	// Metadata that only the holder has stays. What a new object has too (`p_new`, null: none) did not come from the file: it is left out.
	static Vector<NodeRecords::Change> get_metadata_changes(Object *p_holder, const Object *p_loaded, const Object *p_new = nullptr);
	// The format memory after a read: only `last_dir` is set (the directory of the file).
	static Dictionary make_format_memory(const Dictionary &p_memory, const String &p_dir);
	// The file memory after a read: `list_name` is the list that was read ("" for none); `used` is set by DataTransferMemory::store_file.
	static Dictionary make_file_memory(const Dictionary &p_memory, const String &p_list_name);

private:
	void _load();
	Object *_get_holder() const;
	String _get_member() const;
	void _show_failure(const String &p_message, int p_line, const String &p_variable);
	void _add_note(int p_line, const String &p_where, const String &p_note, bool p_bad);
	void _pick_list(const Ref<Resource> &p_options);
	void _show_list_choice(const PackedStringArray &p_names);
	void _list_selected(int p_index);
	void _load_collection(const Ref<Resource> &p_options);
	void _load_resource(const Ref<Resource> &p_options);
	void _load_nodes(const Ref<Resource> &p_options);
	// Read once per _load(): counting the missing values reads the whole file.
	const Vector<DataSerializeBackend::FileColumn> &_get_file_columns();
	void _show_columns(const Variant &p_record, const String &p_key_column = String());
	void _show_records(const Array &p_records, int p_count, const HashSet<String> &p_unknown, const HashSet<String> &p_bad_cells);
	void _show_changes(const Object *p_holder, const Object *p_loaded, const LocalVector<PropertyInfo> &p_properties);
	void _add_warnings(const PackedStringArray &p_warnings);
	// The format in the registry of the docks; null for one they do not know.
	Ref<EditorDataFormat> _get_editor_format() const;
	// The text of a preview cell: the one the docks show for a value of the format (`Up`), else the value itself.
	String _get_cell_text(const Variant &p_value) const;
	void _set_blocked(const String &p_message);
	Ref<Resource> _get_binary_layout(const String &p_path) const;
	void _file_selected(const String &p_path);
	void _file_text_submitted(const String &p_path);
	void _mode_toggled(bool p_on, int p_which);
	void _popup_file_dialog();
	void _browse();
	void _confirmed();

public:
	// Opens the file dialog first; the dialog shows after a file is picked.
	void popup_for(const DataTransferRequest &p_request);

	DataDeserializeFromDialog();
};
