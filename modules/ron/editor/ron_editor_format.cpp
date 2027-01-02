/**************************************************************************/
/*  ron_editor_format.cpp                                                 */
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

#include "ron_editor_format.h"

#include "../ron_emitter.h"
#include "../ron_forms.h"
#include "../ron_marks.h"
#include "../ron_parser.h"
#include "ron_text_edit.h"

#include "core/io/file_access.h"

// `Enemy()` among groups with fields is one that has none yet, such as a new row of a table, and no choice without values. The
// text alone does not tell them apart.
static void _ron_shape_empty_groups(const Variant &p_value) {
	LocalVector<Variant> members;
	Array list;
	Dictionary map;
	if (p_value.get_type() == Variant::ARRAY) {
		list = p_value;
		for (const Variant &element : list) {
			members.push_back(element);
		}
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		map = p_value;
		for (const KeyValue<Variant, Variant> &entry : map) {
			members.push_back(entry.value);
		}
	}
	bool has_group = false;
	for (const Variant &member : members) {
		_ron_shape_empty_groups(member);
		has_group = has_group || (member.get_type() == Variant::DICTIONARY && Dictionary(member).has(RONMarks::STRUCT));
	}
	if (!has_group || map.has(RONMarks::STRUCT)) { // The fields of a group are not of one kind.
		return;
	}
	for (const Variant &member : members) {
		if (member.get_type() != Variant::DICTIONARY) {
			continue;
		}
		Dictionary group = member; // Shared with p_value.
		const bool is_named = group.has(RONMarks::TUPLE) && Array(group.get(RONMarks::VALUES, Array())).is_empty();
		if (is_named || (group.has(RONMarks::UNIT) && String(group[RONMarks::UNIT]).is_empty())) {
			const Variant name = is_named ? group[RONMarks::TUPLE] : Variant(String());
			group.clear();
			group[RONMarks::STRUCT] = name;
		}
	}
}

static Ref<DataResult> _ron_editor_error(const RONParser::ParseResult &p_result) {
	return DataResult::create(Variant(), p_result.error, p_result.message, p_result.line, p_result.column);
}

Variant RONEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return FileAccess::exists(p_path) ? get_tree_from_text(FileAccess::get_file_as_string(p_path), p_options) : Variant();
}

Variant RONEditorFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	RONParser::ParseResult result;
	RONParser::parse(p_text, result);
	_ron_shape_empty_groups(result.value);
	return result.value;
}

Ref<DataResult> RONEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::read_file(get_format_name(), p_path, p_options);
}

Ref<DataResult> RONEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::write_file(get_format_name(), p_path, p_values, p_options);
}

Ref<Resource> RONEditorFormat::create_options() const {
	return DataTextEdit::create_options(get_format_name());
}

Ref<DataResult> RONEditorFormat::check_text(const String &p_text, const Ref<Resource> &p_options) const {
	RONParser::ParseResult result;
	RONParser::parse(p_text, result);
	return DataResult::create(Variant(), result.error, result.message, result.line, result.column, String(), result.warnings);
}

Ref<DataResult> RONEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	DataTextEdit::Edit edit;
	if (!DataTextEdit::parse(p_edit, edit)) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The edit has no action.");
	}
	RONParser::ParseResult before;
	RONParser::parse(p_text, before);
	if (before.error != OK) {
		return _ron_editor_error(before);
	}
	RONTextEdit change(p_text, before.extensions);
	if (!change.apply(edit, before.value_from, before.value_to)) {
		return DataResult::create(Variant(), change.get_error(), change.get_error_message());
	}
	int from = 0;
	int to = 0;
	const String text = change.get_result(from, to);
	// For example too deep together with what is around it.
	RONParser::ParseResult after;
	RONParser::parse(text, after);
	if (after.error != OK) {
		return DataResult::create(Variant(), ERR_INVALID_DATA, after.message);
	}
	r_patch.text = text;
	r_patch.from = from;
	r_patch.to = to;
	return DataResult::create(text, OK);
}

bool RONEditorFormat::patch_rows(const String &p_text, const PackedStringArray &p_container, const LocalVector<RowPatch> &p_rows, const Ref<Resource> &p_options, String &r_text, String &r_message) const {
	RONParser::ParseResult result;
	RONParser::parse(p_text, result);
	if (result.error != OK) {
		r_message = result.message;
		return false;
	}
	RONTextEdit change(p_text, result.extensions);
	if (!change.set_rows(p_container, p_rows, result.value_from, result.value_to)) {
		r_message = change.get_error_message();
		return false;
	}
	int from = 0;
	int to = 0;
	r_text = change.get_result(from, to);
	RONParser::ParseResult after; // For example too deep together with what is around it.
	RONParser::parse(r_text, after);
	r_message = after.message;
	return after.error == OK;
}

// As RONDeserializer does it with the value of a text.
Ref<DataResult> RONEditorFormat::read_values(const Variant &p_values, const Variant &p_type, const Ref<Resource> &p_options) const {
	const Ref<RONOptions> own_options = p_options;
	const Ref<RONOptions> options = RONOptions::resolve(own_options);
	RONForms forms(options, uint32_t(int64_t(options->get_extensions())));
	forms.expect_whole_value();
	return DataMapper::get_singleton()->try_from_forms(p_values, p_type, options->get_mapping(), forms);
}

/////////////////////////////////////////////////////////////////////////////
// Cells.

// The mark of a value that is one cell; empty for a group of fields, a map and every value without a mark.
static String _ron_cell_mark(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_value;
		for (const char *mark : { RONMarks::TUPLE, RONMarks::UNIT, RONMarks::SOME, RONMarks::CHARACTER, RONMarks::RANGE, RONMarks::BIG_INT }) {
			if (dictionary.has(mark)) {
				return mark;
			}
		}
	}
	return String();
}

// Whether a group of fields or a real map stands in the value: too much for one cell, the docks show it as rows.
static bool _ron_holds_group(const Variant &p_value) {
	if (p_value.get_type() == Variant::ARRAY) {
		for (const Variant &element : Array(p_value)) {
			if (_ron_holds_group(element)) {
				return true;
			}
		}
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		if (_ron_cell_mark(p_value).is_empty()) {
			return true;
		}
		for (const KeyValue<Variant, Variant> &entry : Dictionary(p_value)) {
			if (_ron_holds_group(entry.value)) {
				return true;
			}
		}
	}
	return false;
}

String RONEditorFormat::get_cell_text(const Variant &p_value) const {
	const Variant::Type type = p_value.get_type();
	if (type != Variant::NIL && type != Variant::PACKED_BYTE_ARRAY && (_ron_cell_mark(p_value).is_empty() || _ron_holds_group(p_value))) {
		return String();
	}
	RONEmitter emitter;
	String written;
	if (emitter.write(p_value, written) != OK) {
		return String(); // Built wrong: its rows show what is there.
	}
	return RONTextEdit::join_lines(written);
}

String RONEditorFormat::get_cell_type(const Variant &p_value) const {
	if (p_value.get_type() == Variant::PACKED_BYTE_ARRAY) {
		return "bytes";
	}
	const String mark = _ron_cell_mark(p_value);
	if (mark.is_empty() || get_cell_text(p_value).is_empty()) {
		return String();
	}
	if (mark == RONMarks::TUPLE || mark == RONMarks::UNIT) {
		return String(Dictionary(p_value)[mark]).is_empty() ? "tuple" : "choice";
	}
	if (mark == RONMarks::SOME) {
		return "optional";
	}
	if (mark == RONMarks::CHARACTER) {
		return "character";
	}
	return mark == RONMarks::RANGE ? "range" : "big int";
}

Ref<DataResult> RONEditorFormat::parse_cell_text(const String &p_text) const {
	RONParser::ParseResult result;
	RONParser::parse(p_text, result);
	if (result.error == OK && (result.extensions != 0 || !result.attribute_lines.is_empty())) {
		result.error = ERR_PARSE_ERROR;
		result.message = "\"#![\" stands only at the top of a file.";
	}
	if (result.error != OK) {
		return DataResult::create(Variant(), result.error, vformat("\"%s\" is no RON: %s The old value stays.", p_text, result.message), result.line, result.column);
	}
	return DataResult::create(result.value, OK);
}
