/**************************************************************************/
/*  editor_data_format.h                                                  */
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

#include "core/io/data_result.h"
#include "core/io/resource.h"
#include "core/object/ref_counted.h"
#include "core/object/script_language.h"

// What a data file module registers in the editor (#830): its name and file endings, whether it nests, and how to write a file,
// read a file, list its tables, give its tree and change its text. Docks and menus use only this class (through
// EditorDataFormats), never a concrete format. Editor plugins in GDScript, C# and GDExtension override the virtual methods.
// `options` is the options object of the format (for example a JSONOptions), or null for the Project Settings.
// A text format reads its tree from the unsaved text (`get_tree_from_text()`) and applies one edit to a text
// (`edit_text()`): the text outside the edit (comments, indentation) stays as it is.
class EditorDataFormat : public RefCounted {
	GDCLASS(EditorDataFormat, RefCounted);

protected:
	static void _bind_methods();

	GDVIRTUAL0RC(String, _get_format_name)
	GDVIRTUAL0RC(PackedStringArray, _get_file_endings)
	GDVIRTUAL0RC(bool, _nests)
	GDVIRTUAL4RC(Ref<DataResult>, _write_file, String, Variant, Ref<Resource>, Ref<Resource>)
	GDVIRTUAL3RC(Ref<DataResult>, _read_file, String, Ref<Resource>, Ref<Resource>)
	GDVIRTUAL3RC(PackedStringArray, _list_tables, String, Ref<Resource>, Ref<Resource>)
	GDVIRTUAL3RC(Variant, _get_tree, String, Ref<Resource>, Ref<Resource>)
	GDVIRTUAL2RC(Variant, _get_tree_from_text, String, Ref<Resource>)
	GDVIRTUAL2RC(Ref<DataResult>, _check_text, String, Ref<Resource>)
	GDVIRTUAL0RC(StringName, _get_layout_class)
	GDVIRTUAL3RC(Ref<DataResult>, _edit_text, String, Dictionary, Ref<Resource>)
	GDVIRTUAL0RC(Ref<Resource>, _create_options)
	GDVIRTUAL1RC(String, _get_cell_text, Variant)
	GDVIRTUAL1RC(String, _get_cell_type, Variant)
	GDVIRTUAL1RC(Ref<DataResult>, _parse_cell_text, String)

	struct SharedTree {
		ObjectID format;
		String text;
		String options;
		Variant tree;
	};
	static inline SharedTree shared_trees[2]; // The newest first.

public:
	// The text after one edit and the span of the new text that the edit changed (-1: unknown, the whole text).
	struct TextPatch {
		String text;
		int from = -1;
		int to = -1;
	};

	// The names of the actions of an edit (`edit["action"]`).
	static const char *const ACTION_SET_VALUE; // "set_value": `value` replaces the value at `path`.
	static const char *const ACTION_ADD_VALUE; // "add_value": adds `value` under the container at `path` (`key` names it in a mapping).
	static const char *const ACTION_ADD_CONTAINER; // "add_container": adds an empty mapping (`value` = {}) or list (`value` = []).
	static const char *const ACTION_RENAME; // "rename": the key at `path` becomes `key`.
	static const char *const ACTION_REMOVE; // "remove": removes the node at `path`.
	static const char *const ACTION_MOVE; // "move": the node at `path` goes to `index` among its siblings.

	// One row of a container as it has to stand after patch_rows().
	struct RowPatch {
		int from = -1; // Its place in the text, -1 for a new one.
		bool renames = false; // `key` is the new key of an old row; a new row of a mapping has its key there too.
		String key;
		Variant value; // Of a new row.
		Vector<Dictionary> edits; // Of an old row, each as from make_edit(), the path counts from the row.
	};

	// The name shown in menus (`JSON`); unique in the registry.
	virtual String get_format_name() const;
	// The file endings without the dot, lower case (`json`, `yml`).
	virtual PackedStringArray get_file_endings() const;
	// Whether the format holds nested values (JSON, YAML, TOML, RON, XML) or only flat tables (CSV, INI, SQLite).
	virtual bool nests() const;
	// Whether the ending of `p_path` is one of the file endings.
	bool handles_file(const String &p_path) const;

	// The values are plain values (DataMapper.to_values()). Result without a virtual: ERR_UNAVAILABLE.
	virtual Ref<DataResult> write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const;
	// The value of the result is the plain values of the file.
	virtual Ref<DataResult> read_file(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const;
	virtual PackedStringArray list_tables(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const;
	// The tree of the file as nested Dictionary and Array; null if the format gives none.
	virtual Variant get_tree(const String &p_path, const Ref<Resource> &p_options = Ref<Resource>(), const Ref<Resource> &p_layout = Ref<Resource>()) const;
	// The same from a text (the unsaved text of a document). Null if the format has no text or the text does not parse.
	virtual Variant get_tree_from_text(const String &p_text, const Ref<Resource> &p_options = Ref<Resource>()) const;
	// C++ only: the same tree, shared by everyone who asks for the same text: the steps of one edit and the docks that show a file read
	// it once. Read-only, duplicate(true) gives one to change. Two texts are kept at most (before and after an edit).
	Variant get_shared_tree(const String &p_text, const Ref<Resource> &p_options = Ref<Resource>()) const;
	// Drops the shared trees but the one of `p_text` (empty: all): the text of a file changed, or the file is closed.
	static void release_shared_trees(const String &p_text = String());
	// Whether the format reads `p_text`: OK, or the error with its line (1-based, 0 = unknown); the result has no value. The
	// Script tab marks that line. Result without a virtual: ERR_UNAVAILABLE (the text is not checked).
	virtual Ref<DataResult> check_text(const String &p_text, const Ref<Resource> &p_options = Ref<Resource>()) const;
	// The class of the `layout` argument of the calls above (`BinaryLayout`); empty: the format takes none. Text formats keep their
	// DataLayout in `options.layout` and ignore the argument.
	virtual StringName get_layout_class() const;
	// C++ only: whether a file of the format is a text with a document. False for a format that takes a layout, and for Parquet.
	virtual bool has_text() const { return get_layout_class().is_empty(); }
	// A NEW options object per call, filled like the format's create_from_project_settings(). Null: the format has no options
	// (a dialog hides its settings and passes null).
	virtual Ref<Resource> create_options() const;
	// C++ only: the options that the ending of `p_path` needs for the calls that take a text (a tab for `.tsv`). Null: none.
	virtual Ref<Resource> create_file_options(const String &p_path) const { return Ref<Resource>(); }

	// A value that is one thing in the file but a small Dictionary in the game is one cell of the data docks: its text, the word for
	// its type, and the value of a typed text (or the error that the dock shows). An empty text: the value is shown as before.
	virtual String get_cell_text(const Variant &p_value) const;
	virtual String get_cell_type(const Variant &p_value) const;
	virtual Ref<DataResult> parse_cell_text(const String &p_text) const;
	// C++ only: get_cell_text() of a value in the container `p_parent`. A Dictionary under the only key of its parent has none when that
	// key begins with `$`: so a format wraps a plain map that looks like one of its own values.
	String get_child_cell_text(const Variant &p_parent, const Variant &p_value) const;

	// C++ only: objects of `p_type` from plain values of the file, by the rules that the Deserializer of the format adds to those of
	// DataMapper (a choice is an enum). Null: it adds none.
	virtual Ref<DataResult> read_values(const Variant &p_values, const Variant &p_type, const Ref<Resource> &p_options) const { return Ref<DataResult>(); }

	// C++ only: how many documents `p_text` holds (YAML separates them with `---`). With more than one the Tables dock shows no
	// table: its edit would write the first one only.
	virtual int get_document_count(const String &p_text) const { return 1; }

	// Applies one edit to `p_text` and gives the new text with the changed span (`TextPatch`); the C++ way of edit_text().
	// The result without a value is an error (ERR_UNAVAILABLE: the format has no text edits).
	virtual Ref<DataResult> patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const;
	// C++ only: many edits of the records of one container (a column added to each row, a pasted block) as one change. Every edit is
	// one of a record (the path is `p_container`, the record and, but for an added value, the key), in the order of the records.
	// The text is the one that the edits give one after the other. False: the format cannot, the caller makes them one by one.
	virtual bool patch_records(const String &p_text, const PackedStringArray &p_container, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, String &r_text, PackedStringArray &r_warnings) const { return false; }
	// C++ only: all rows of a container in their new order, with their edits, as one change; a row that `p_rows` does not name is
	// removed. Everything beside the changes stays as it is written. False: `r_message` says why it cannot be done.
	virtual bool patch_rows(const String &p_text, const PackedStringArray &p_container, const LocalVector<RowPatch> &p_rows, const Ref<Resource> &p_options, String &r_text, String &r_message) const { return false; }
	// C++ only: equal values give the same number, whatever the order of their keys.
	static uint32_t hash_value(const Variant &p_value);
	// Applies `p_edit` (see make_edit()) to `p_text`; the value of the result is the new text.
	Ref<DataResult> edit_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options = Ref<Resource>()) const;
	static Dictionary make_edit(const String &p_action, const PackedStringArray &p_path, const String &p_key = String(), const Variant &p_value = Variant(), int p_index = -1);
};
