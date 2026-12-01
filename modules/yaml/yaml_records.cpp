/**************************************************************************/
/*  yaml_records.cpp                                                      */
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

#include "yaml_records.h"

#include "yaml.h"

#include "core/object/class_db.h"

// YAMLReader: lines straight from the window; one record is the lines from its first line to the next line at its
// indentation.

static int _yaml_indent(const LocalVector<uint8_t> &p_line) {
	int indent = 0;
	while (indent < (int)p_line.size() && p_line[indent] == ' ') {
		indent++;
	}
	return indent;
}

static bool _yaml_is_content(const LocalVector<uint8_t> &p_line, int p_indent) {
	if (p_indent >= (int)p_line.size()) {
		return false;
	}
	const uint8_t c = p_line[p_indent];
	return c != '#' && c != '\t' && c != '\r';
}

static bool _yaml_is_item(const LocalVector<uint8_t> &p_line, int p_indent) {
	return p_indent < (int)p_line.size() && p_line[p_indent] == '-' && (p_indent + 1 == (int)p_line.size() || p_line[p_indent + 1] == ' ');
}

static bool _yaml_equals(const LocalVector<uint8_t> &p_line, const char *p_text) {
	const int length = int(strlen(p_text));
	return (int)p_line.size() >= length && memcmp(p_line.ptr(), p_text, length) == 0 && ((int)p_line.size() == length || p_line[length] == ' ');
}

bool YAMLReader::_read_line(String &r_line, int &r_indent, bool &r_content) {
	bool too_long = false;
	if (!window.read_line(record_bytes, max_record_size, too_long)) {
		if (too_long) {
			_check_size(max_record_size + 1);
		}
		return false;
	}
	r_indent = _yaml_indent(record_bytes);
	r_content = _yaml_is_content(record_bytes, r_indent);
	r_line = r_content ? String::utf8((const char *)record_bytes.ptr() + r_indent, record_bytes.size() - r_indent) : String();
	return true;
}

Error YAMLReader::_read_whole(const String &p_reason) {
	Variant document;
	String message;
	int line = 0;
	int column = 0;
	const Error err = YAML::parse_text(_read_all_text(), document, message, line, column);
	if (err != OK) {
		_fail(err, vformat("Line %d: %s", line, message), line);
		return err;
	}
	return _fall_back(document, p_reason);
}

Error YAMLReader::_start() {
	String text;
	int indent = 0;
	bool content = false;
	int64_t mark = 0;
	int mark_line = 1;
	// The first content line: "- " (a list at the root) or "Items:" (one root key).
	while (true) {
		mark = window.get_position();
		mark_line = window.line;
		if (!_read_line(text, indent, content)) {
			if (error != OK) {
				return error;
			}
			return _read_whole("the document is empty.");
		}
		if (!content || (indent == 0 && text.begins_with("%"))) {
			continue;
		}
		if (indent == 0 && _yaml_equals(record_bytes, "---")) {
			if (text.strip_edges() != "---") {
				return _read_whole("the document starts on the line of \"---\".");
			}
			continue;
		}
		break;
	}
	keyed = false;
	if (_yaml_is_item(record_bytes, indent)) {
		sequence = true;
		record_indent = indent;
	} else {
		const String key = text.strip_edges();
		if (indent > 0 || !key.ends_with(":") || key.contains_char('"') || key.contains_char('\'') || key.contains_char('#') || key.contains_char('{') || key.contains_char('[') || key.contains(": ")) {
			return _read_whole("the records are not a block list or mapping under one key.");
		}
		table_name = key.substr(0, key.length() - 1).strip_edges();
		do {
			mark = window.get_position();
			mark_line = window.line;
			if (!_read_line(text, indent, content)) {
				return error != OK ? error : _read_whole("the root key has no records.");
			}
		} while (!content);
		sequence = _yaml_is_item(record_bytes, indent);
		record_indent = indent;
		keyed = !sequence;
		if (!sequence && indent == 0) {
			return _read_whole("the records are not a block list or mapping under one key.");
		}
	}
	// Streams only if nothing else is at the root: no second root key, no second document.
	const int64_t first = mark;
	const int first_line = mark_line;
	bool too_long = false;
	while (window.read_line(record_bytes, max_record_size, too_long)) {
		const int line_indent = _yaml_indent(record_bytes);
		if (line_indent > 0 || !_yaml_is_content(record_bytes, 0)) {
			continue;
		}
		if (_yaml_equals(record_bytes, "...") || _yaml_equals(record_bytes, "---")) {
			return _read_whole("the file holds more than one document.");
		}
		if (!(sequence && record_indent == 0 && _yaml_is_item(record_bytes, 0))) {
			return _read_whole("the root holds more than the records.");
		}
	}
	if (too_long) {
		_check_size(max_record_size + 1);
		return error;
	}
	window.jump(first, first_line);
	return OK;
}

bool YAMLReader::_has_next() {
	String text;
	int indent = 0;
	bool content = false;
	while (true) {
		const int64_t mark = window.get_position();
		const int mark_line = window.line;
		if (!_read_line(text, indent, content)) {
			return false;
		}
		if (!content) {
			continue;
		}
		if (indent < record_indent || (indent == 0 && !_yaml_is_item(record_bytes, 0) && sequence && record_indent == 0)) {
			return false;
		}
		if (indent == record_indent && (!sequence || _yaml_is_item(record_bytes, indent))) {
			window.rewind(mark, mark_line);
			return true;
		}
		_fail(ERR_PARSE_ERROR, vformat("Line %d: the indentation does not fit the records.", mark_line), mark_line);
		return false;
	}
}

// The record in `p_slice` ("- key: value" and the lines of its fields below) when every field is a plain scalar of
// RecordScan::classify(). False: YAML::parse_text() reads it.
bool YAMLReader::_read_flat(const LocalVector<uint8_t> &p_slice) {
	pending.clear();
	arena.clear();
	const char *p = (const char *)p_slice.ptr();
	const char *end = p + p_slice.size();
	int field_indent = -1;
	bool ok = true;
	while (p < end && ok) {
		const char *line_end = (const char *)memchr(p, '\n', end - p);
		if (line_end == nullptr) {
			line_end = end;
		}
		const char *b = p;
		const char *e = line_end;
		p = line_end + 1;
		while (e > b && (e[-1] == ' ' || e[-1] == '\r' || e[-1] == '\t')) {
			e--;
		}
		int indent = 0;
		while (b < e && *b == ' ') {
			b++;
			indent++;
		}
		if (b >= e || *b == '#') {
			continue;
		}
		if (field_indent < 0) {
			if (indent != 0 || e - b < 3 || b[0] != '-' || b[1] != ' ') {
				ok = false;
				break;
			}
			b += 2;
			indent += 2;
			while (b < e && *b == ' ') {
				b++;
				indent++;
			}
			field_indent = indent;
		} else if (indent != field_indent) {
			ok = false;
			break;
		}
		if (b >= e || !(RecordScan::is_letter(*b) || *b == '_')) {
			ok = false;
			break;
		}
		const char *colon = (const char *)memchr(b, ':', e - b);
		if (colon == nullptr || colon + 1 >= e || colon[1] != ' ') {
			ok = false;
			break;
		}
		for (const char *k = b; k < colon; k++) {
			if (!RecordScan::is_word_char(*k) && *k != '-' && *k != ' ') {
				ok = false;
			}
		}
		const char *key_end = colon;
		while (key_end > b && key_end[-1] == ' ') {
			key_end--;
		}
		const char *value = colon + 1;
		while (value < e && *value == ' ') {
			value++;
		}
		if (!ok || RecordScan::is_reserved_word(b, key_end) || !_pending_value(b, uint32_t(key_end - b), RecordScan::classify(value, e, RecordScan::Value::YAML, arena))) {
			ok = false;
		}
	}
	if (!ok || field_indent < 0) {
		pending.clear();
		arena.clear();
		return false;
	}
	_pending_flush();
	return true;
}

bool YAMLReader::_read_next() {
	const int start_line = window.line;
	LocalVector<uint8_t> &slice = slice_bytes;
	slice.clear();
	bool too_long = false;
	bool first = true;
	while (true) {
		const int64_t mark = window.get_position();
		const int mark_line = window.line;
		if (!window.read_line(record_bytes, max_record_size, too_long)) {
			if (too_long) {
				_check_size(max_record_size + 1);
				return false;
			}
			break;
		}
		const int indent = _yaml_indent(record_bytes);
		const bool content = _yaml_is_content(record_bytes, indent);
		if (!first && content && indent <= record_indent) {
			window.rewind(mark, mark_line);
			break;
		}
		first = false;
		const int skip = MIN(indent, record_indent);
		const uint32_t old_size = slice.size();
		slice.resize(old_size + record_bytes.size() - skip + 1);
		memcpy(slice.ptr() + old_size, record_bytes.ptr() + skip, record_bytes.size() - skip);
		slice[slice.size() - 1] = '\n';
		if (!_check_size(slice.size())) {
			return false;
		}
	}
	if (!sink) {
		return true;
	}
	if (fast_scan && sequence && _read_flat(slice)) {
		return true;
	}
	Variant data;
	String message;
	int line = 0;
	int column = 0;
	if (YAML::parse_text(String::utf8((const char *)slice.ptr(), slice.size()), data, message, line, column) != OK) {
		const int error_at = start_line + line - 1;
		_fail(ERR_PARSE_ERROR, vformat("Line %d: %s", error_at, message), error_at);
		return false;
	}
	if (sequence) {
		const Array items = data;
		if (data.get_type() != Variant::ARRAY || items.size() != 1 || items[0].get_type() != Variant::DICTIONARY) {
			_fail(ERR_INVALID_DATA, "Every element of the list must be a record (Dictionary).", start_line);
			return false;
		}
		_begin_record();
		_field_record(items[0]);
		return true;
	}
	const Dictionary entry = data;
	if (data.get_type() != Variant::DICTIONARY || entry.size() != 1 || entry.values()[0].get_type() != Variant::DICTIONARY) {
		_fail(ERR_INVALID_DATA, vformat("Line %d: the entry is no record (Dictionary).", start_line), start_line);
		return false;
	}
	const Variant key = entry.keys()[0];
	_begin_record();
	_field_record(entry[key], &key);
	return true;
}

Ref<YAMLReader> YAMLReader::open(const String &p_path, const Ref<SerializerOptions> &p_options) {
	return _open_as<YAMLReader>(p_path, nullptr, p_options);
}

Ref<YAMLReader> YAMLReader::open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options) {
	return _open_as<YAMLReader>(String(), &p_bytes, p_options);
}

void YAMLReader::_bind_methods() {
	ClassDB::bind_static_method("YAMLReader", D_METHOD("open", "path", "options"), &YAMLReader::open, DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_static_method("YAMLReader", D_METHOD("open_buffer", "bytes", "options"), &YAMLReader::open_buffer, DEFVAL(Ref<SerializerOptions>()));
}

// YAMLWriter: each record is emitted as the document `{ Items: [record] }` and cut out of it, so the text is the same as
// that of the whole document.

Error YAMLWriter::_emit(const Variant &p_records, String &r_text) {
	Dictionary root;
	root[_get_table_name_or_default()] = p_records;
	return YAML::write_text(root, text_options, r_text, error_message);
}

Error YAMLWriter::_write_record() {
	const bool keyed = key_index >= 0;
	Variant records;
	if (keyed) {
		Dictionary map;
		map[_key_text()] = _record_tree(false);
		records = map;
	} else {
		records = Array{ _record_tree(false) };
	}
	String text;
	const Error err = _emit(records, text);
	if (err != OK) {
		return err;
	}
	if (text_options.indent.is_empty()) {
		// Flow style: "{Items: [" + record + "]}\n".
		if (flow_prefix.is_empty()) {
			String empty;
			_emit(keyed ? Variant(Dictionary()) : Variant(Array()), empty);
			flow_prefix = empty.substr(0, empty.length() - 3);
		}
		const String record = text.substr(flow_prefix.length(), text.length() - flow_prefix.length() - 3);
		_write((record_count == 0 ? flow_prefix : String(", ")) + record);
		return OK;
	}
	// Block style: "Items:\n" + the record lines.
	_write(record_count == 0 ? text : text.substr(text.find_char('\n') + 1));
	return OK;
}

Error YAMLWriter::_write_end() {
	const bool keyed = key_index >= 0;
	if (record_count == 0) {
		String text;
		const Error err = _emit(keyed ? Variant(Dictionary()) : Variant(Array()), text);
		_write(text);
		return err;
	}
	if (text_options.indent.is_empty()) {
		_write(keyed ? "}}\n" : "]}\n");
	}
	return OK;
}

Error YAMLWriter::_write_comment(const String &p_text) {
	ERR_FAIL_COND_V_MSG(p_text.contains_char('\n'), ERR_INVALID_PARAMETER, "A YAML comment is one line.");
	ERR_FAIL_COND_V_MSG(text_options.indent.is_empty(), ERR_UNAVAILABLE, "Flow style YAML is one line: it has no comments.");
	_write("# " + p_text + "\n");
	return OK;
}

Ref<YAMLWriter> YAMLWriter::open(const String &p_path, const Ref<SerializerOptions> &p_options) {
	return _open_as<YAMLWriter>(p_path, false, p_options);
}

Ref<YAMLWriter> YAMLWriter::open_buffer(const Ref<SerializerOptions> &p_options) {
	return _open_as<YAMLWriter>(String(), true, p_options);
}

void YAMLWriter::_bind_methods() {
	ClassDB::bind_static_method("YAMLWriter", D_METHOD("open", "path", "options"), &YAMLWriter::open, DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_static_method("YAMLWriter", D_METHOD("open_buffer", "options"), &YAMLWriter::open_buffer, DEFVAL(Ref<SerializerOptions>()));
}
