/**************************************************************************/
/*  yaml_tree_adapter.cpp                                                 */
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

#include "yaml_tree_adapter.h"

#include "../yaml_records.h"
#include "../yaml_text.h"

#include "core/io/text_data_file.h"
#include "core/io/text_file.h"

Ref<DataTreeAdapter> YAMLTreeAdapter::create(const Ref<Resource> &p_resource) {
	if (!Object::cast_to<YAML>(p_resource.ptr())) {
		return Ref<DataTreeAdapter>();
	}
	return Ref<DataTreeAdapter>(memnew(YAMLTreeAdapter));
}

void YAMLTreeAdapter::_parse() const {
	const Ref<TextFile> file = resource;
	const String text = file.is_valid() ? file->get_text() : String();
	if (parsed && text == parsed_text) {
		return;
	}
	parsed = true;
	parsed_text = text;
	error_message = String();
	root = Dictionary();
	YAMLText::ParseResult result;
	YAMLText::parse(text, result);
	document_count = result.documents.size();
	if (result.error != OK) {
		error_message = result.line > 0 ? vformat(TTR("The text has an error in line %d: %s"), result.line, result.message) : result.message;
	} else if (result.documents.is_empty()) {
		return;
	} else if (result.documents[0].get_type() == Variant::DICTIONARY || result.documents[0].get_type() == Variant::ARRAY) {
		root = result.documents[0]; // The docks use the first document (#817).
	} else if (result.documents[0].get_type() != Variant::NIL) {
		error_message = TTR("The document is a single value, not a mapping or a list.");
	}
}

Variant YAMLTreeAdapter::_get_root() const {
	_parse();
	return root;
}

String YAMLTreeAdapter::get_error_message() const {
	_parse();
	return error_message;
}

void YAMLTreeAdapter::_commit() {
	if (!patching) {
		_write_root();
	}
}

void YAMLTreeAdapter::_write_root() {
	Ref<TextFile> file = resource;
	ERR_FAIL_COND(file.is_null() || !error_message.is_empty() || document_count > 1);
	String text;
	String error;
	if (YAMLText::emit_document(root, YAMLText::EmitOptions(), text, error) != OK) {
		ERR_PRINT(vformat("Cannot write the YAML tree: %s", error));
		return;
	}
	for (const String &line : parsed_text.split("\n")) {
		if (line.strip_edges().begins_with("#")) {
			_set_lost_notice(); // The writer does not keep comments.
			break;
		}
	}
	file->set_text(text);
	parsed_text = file->get_text(); // The tree in `root` is the text just written.
}

bool YAMLTreeAdapter::_reads_as_edited(const String &p_text) const {
	YAMLText::ParseResult result;
	YAMLText::parse(p_text, result);
	return result.error == OK && result.documents.size() == document_count && result.documents[0] == root;
}

// The column of the key of a line (after `- ` list marks) and its name; false for a blank or comment line.
static bool _yaml_tree_line_key(const String &p_line, int &r_indent, int &r_column, bool &r_item, String &r_key) {
	r_indent = 0;
	while (r_indent < p_line.length() && p_line[r_indent] == ' ') {
		r_indent++;
	}
	if (r_indent >= p_line.length() || p_line[r_indent] == '#' || p_line[r_indent] == '\r') {
		return false;
	}
	r_column = r_indent;
	r_item = false;
	while (r_column < p_line.length() && p_line[r_column] == '-' && (r_column + 1 == p_line.length() || p_line[r_column + 1] == ' ' || p_line[r_column + 1] == '\r')) {
		r_item = true;
		r_column++;
		while (r_column < p_line.length() && p_line[r_column] == ' ') {
			r_column++;
		}
	}
	r_key = String();
	const String rest = p_line.substr(r_column);
	if (!rest.is_empty() && (rest[0] == '"' || rest[0] == '\'')) {
		const int close = rest.find_char(rest[0], 1);
		if (close > 0 && rest.substr(close + 1).strip_edges().begins_with(":")) {
			r_key = rest.substr(1, close - 1);
		}
		return true;
	}
	for (int i = 0; i < rest.length(); i++) {
		if (rest[i] == ':' && (i + 1 == rest.length() || rest[i + 1] == ' ' || rest[i + 1] == '\r')) {
			r_key = rest.substr(0, i).strip_edges();
			break;
		}
	}
	return true;
}

bool YAMLTreeAdapter::_find_block(const Vector<String> &p_lines, const PackedStringArray &p_path, int &r_from, int &r_to) const {
	// The first document: after a leading `---`, up to the next `---` or `...`.
	r_from = 0;
	r_to = p_lines.size() - 1;
	bool content = false;
	for (int i = 0; i < p_lines.size(); i++) {
		const String line = p_lines[i].strip_edges(false, true);
		if (line == "---" || line.begins_with("--- ") || line == "...") {
			if (content) {
				r_to = i - 1;
				break;
			}
			r_from = i + 1;
		} else if (!line.is_empty() && !line.begins_with("#") && !line.begins_with("%")) {
			content = true;
		}
	}
	int indent = 0;
	int column = 0;
	bool item = false;
	String key;
	for (const String &segment : p_path) {
		// The entries of the block: the first line with content gives their column.
		int first = r_from;
		while (first <= r_to && !_yaml_tree_line_key(p_lines[first], indent, column, item, key)) {
			first++;
		}
		if (first > r_to) {
			return false;
		}
		const bool index = segment.is_valid_int();
		const int entry_column = index ? indent : column;
		int found = -1;
		int count = 0;
		for (int i = first; i <= r_to && found < 0; i++) {
			int line_indent = 0;
			if (!_yaml_tree_line_key(p_lines[i], line_indent, column, item, key)) {
				continue;
			}
			if (index && item && line_indent == entry_column) {
				found = count++ == segment.to_int() ? i : -1;
			} else if (!index && column == entry_column && key == segment) {
				found = i;
			}
		}
		if (found < 0) {
			return false;
		}
		// The block: deeper lines, and list items at the column of a key.
		_yaml_tree_line_key(p_lines[found], indent, column, item, key);
		const int block_column = index ? indent : column;
		int last = found;
		for (int i = found + 1; i <= r_to; i++) {
			int line_indent = 0;
			int line_column = 0;
			bool line_item = false;
			String line_key;
			if (!_yaml_tree_line_key(p_lines[i], line_indent, line_column, line_item, line_key)) {
				continue;
			}
			if (line_indent > block_column || (!index && line_item && line_indent == block_column)) {
				last = i;
			} else {
				break;
			}
		}
		r_from = index ? found : found + 1;
		r_to = last;
	}
	return true;
}

Error YAMLTreeAdapter::_refuse_several_documents() {
	return _refuse(TTR("This file has several documents. Only a value written on one line can be edited here; edit the rest in the Script tab."));
}

Error YAMLTreeAdapter::set_value(const PackedStringArray &p_path, const Variant &p_value) {
	_parse();
	Ref<TextFile> file = resource;
	if (file.is_null() || !error_message.is_empty() || p_path.is_empty()) {
		return ERR_UNAVAILABLE;
	}
	const String old_text = parsed_text;
	patching = true;
	const Error err = DataTreeAdapter::set_value(p_path, p_value);
	patching = false;
	if (err != OK) {
		parsed = false; // The tree is read again from the text.
		return err;
	}
	// The value as YAML on one line: a scalar, a short list in flow style `[a, b]`.
	YAMLText::EmitOptions options;
	options.flow = p_value.get_type() == Variant::ARRAY || p_value.get_type() == Variant::DICTIONARY;
	String value_text;
	String error;
	Vector<Vector2i> spans;
	const Vector<String> lines = old_text.split("\n");
	int from = 0;
	int to = -1;
	if (YAMLText::emit_document(p_value, options, value_text, error) == OK && !p_path[p_path.size() - 1].is_valid_int()) {
		value_text = value_text.trim_suffix("\n");
		if (_find_block(lines, parent_of(p_path), from, to)) {
			_find_key_value_spans(old_text, p_path[p_path.size() - 1], false, from, to, spans);
		}
	}
	String text;
	if (_patch_value(old_text, spans, value_text, text)) {
		file->set_text(text);
		parsed_text = file->get_text(); // `root` is the edited tree.
		return OK;
	}
	if (document_count > 1) {
		parsed = false;
		return _refuse_several_documents();
	}
	if (!rewrite_allowed) {
		parsed = false;
		return ERR_SKIP;
	}
	_write_root();
	return OK;
}

#define YAML_TREE_ONE_DOCUMENT_ONLY \
	_parse(); \
	if (document_count > 1) { \
		return _refuse_several_documents(); \
	}

Error YAMLTreeAdapter::set_container(const PackedStringArray &p_path, const Variant &p_data, const PackedInt32Array &p_origin) {
	YAML_TREE_ONE_DOCUMENT_ONLY
	return DataTreeAdapter::set_container(p_path, p_data, p_origin);
}

Error YAMLTreeAdapter::add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) {
	YAML_TREE_ONE_DOCUMENT_ONLY
	return DataTreeAdapter::add_value(p_path, p_key, p_value);
}

Error YAMLTreeAdapter::add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) {
	YAML_TREE_ONE_DOCUMENT_ONLY
	return DataTreeAdapter::add_container(p_path, p_key, p_kind);
}

Error YAMLTreeAdapter::rename(const PackedStringArray &p_path, const String &p_key) {
	YAML_TREE_ONE_DOCUMENT_ONLY
	return DataTreeAdapter::rename(p_path, p_key);
}

Error YAMLTreeAdapter::remove(const PackedStringArray &p_path) {
	YAML_TREE_ONE_DOCUMENT_ONLY
	return DataTreeAdapter::remove(p_path);
}

Error YAMLTreeAdapter::move(const PackedStringArray &p_path, int p_index) {
	YAML_TREE_ONE_DOCUMENT_ONLY
	return DataTreeAdapter::move(p_path, p_index);
}

#undef YAML_TREE_ONE_DOCUMENT_ONLY
