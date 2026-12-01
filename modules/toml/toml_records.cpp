/**************************************************************************/
/*  toml_records.cpp                                                      */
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

#include "toml_records.h"

#include "toml.h"

#include "core/object/class_db.h"

// TOMLReader: lines straight from the window; one record is its header line and the lines up to the next record header.

static String _toml_unquote(const String &p_part) {
	if (p_part.length() >= 2 && (p_part[0] == '"' || p_part[0] == '\'') && p_part[p_part.length() - 1] == p_part[0]) {
		return p_part.substr(1, p_part.length() - 2);
	}
	return p_part;
}

bool TOMLReader::_header(const LocalVector<uint8_t> &p_line, bool &r_array, Vector<String> &r_parts) {
	r_parts.clear();
	int start = 0;
	while (start < (int)p_line.size() && (p_line[start] == ' ' || p_line[start] == '\t')) {
		start++;
	}
	if (multiline != 0 || start >= (int)p_line.size() || p_line[start] != '[') {
		return false;
	}
	r_array = start + 1 < (int)p_line.size() && p_line[start + 1] == '[';
	const String text = String::utf8((const char *)p_line.ptr() + start, p_line.size() - start);
	const int open = r_array ? 2 : 1;
	String part;
	char32_t quote = 0;
	for (int i = open; i < text.length(); i++) {
		const char32_t c = text[i];
		if (quote) {
			quote = c == quote ? 0 : quote;
			part += c;
		} else if (c == '"' || c == '\'') {
			quote = c;
			part += c;
		} else if (c == '.' || c == ']') {
			r_parts.push_back(part.strip_edges());
			part = String();
			if (c == ']') {
				return true;
			}
		} else {
			part += c;
		}
	}
	return false;
}

// Follows the strings of one line: a comment and a single-line string hide triple quotes, a backslash escapes in a basic
// string; `multiline` carries an open multi-line string to the next line.
void TOMLReader::_track_multiline(const LocalVector<uint8_t> &p_line) {
	const int size = int(p_line.size());
	if (multiline == 0) {
		// Outside a multi-line string only a triple quote on this line can start one.
		bool triple_quote = false;
		for (int k = 0; k + 2 < size && !triple_quote; k++) {
			const uint8_t quote = p_line[k];
			triple_quote = (quote == '"' || quote == '\'') && p_line[k + 1] == quote && p_line[k + 2] == quote;
		}
		if (!triple_quote) {
			return;
		}
	}
	int i = 0;
	while (i < size) {
		const uint8_t c = p_line[i];
		const bool triple = i + 2 < size && p_line[i + 1] == c && p_line[i + 2] == c;
		if (multiline == '"') {
			if (c == '\\') {
				i += 2;
			} else if (c == '"' && triple) {
				multiline = 0;
				i += 3;
				while (i < size && p_line[i] == '"') {
					i++; // Up to two quotes of the text may come before the closing ones.
				}
			} else {
				i++;
			}
		} else if (multiline == '\'') {
			if (c == '\'' && triple) {
				multiline = 0;
				i += 3;
				while (i < size && p_line[i] == '\'') {
					i++;
				}
			} else {
				i++;
			}
		} else if (c == '#') {
			return;
		} else if (c == '"' || c == '\'') {
			if (triple) {
				multiline = c;
				i += 3;
				continue;
			}
			i++;
			while (i < size && p_line[i] != c) {
				i += (c == '"' && p_line[i] == '\\') ? 2 : 1;
			}
			i++;
		} else {
			i++;
		}
	}
}

// A header that starts a record: `[[T]]`, or `[T.key]` / `[T.key.sub]` with another key than the record being read.
bool TOMLReader::_is_record_start(const LocalVector<uint8_t> &p_line, String *r_key) {
	bool array = false;
	Vector<String> parts;
	if (!_header(p_line, array, parts)) {
		return false;
	}
	if (!keyed) {
		return array && parts.size() == 1;
	}
	if (array || parts.size() < 2) {
		return false;
	}
	const String key = _toml_unquote(parts[1]);
	if (r_key) {
		*r_key = key;
	}
	return key != record_key;
}

Error TOMLReader::_read_whole(const String &p_reason) {
	Dictionary document;
	String message;
	int line = 0;
	int column = 0;
	const Error err = TOML::parse_text(_read_all_text(), document, message, line, column);
	if (err != OK) {
		_fail(err, vformat("Line %d: %s", line, message), line);
		return err;
	}
	return _fall_back(document, p_reason);
}

Error TOMLReader::_start() {
	// One pass over the lines: one table name, either `[[T]]` or `[T.key]` records, no keys outside the records.
	multiline = 0;
	record_key = String();
	String top;
	int arrays = 0;
	int keyed_records = 0;
	bool other = false;
	bool in_record = false;
	String last_key;
	HashSet<uint64_t> seen_keys;
	bool together = true;
	String root_key;
	int content_lines = 0;
	bool too_long = false;
	while (window.read_line(record_bytes, max_record_size, too_long)) {
		const bool was_multiline = multiline != 0;
		bool array = false;
		Vector<String> parts;
		if (!was_multiline && _header(record_bytes, array, parts)) {
			content_lines++;
			if (!top.is_empty() && parts[0] != top) {
				other = true;
			}
			top = parts[0];
			if (array && parts.size() == 1) {
				arrays++;
				in_record = true;
			} else if (!array && parts.size() == 1) {
				in_record = false; // `[T]` before the keyed records.
			} else if (!array && parts[1] != last_key) {
				last_key = parts[1];
				if (seen_keys.has(last_key.hash64())) {
					together = false; // `[T.a]`, `[T.b]`, `[T.a.sub]`: valid TOML, but not a record per block.
				}
				seen_keys.insert(last_key.hash64());
				keyed_records++;
				in_record = true;
			}
		} else if (!was_multiline) {
			// A blank line or a comment is no content: found from the bytes, the text is built only for a line outside a record.
			uint32_t first = 0;
			while (first < record_bytes.size() && ((record_bytes[first] >= 9 && record_bytes[first] <= 13) || record_bytes[first] == ' ')) {
				first++;
			}
			if (first < record_bytes.size() && record_bytes[first] != '#') {
				if (in_record && record_bytes[first] < 0x80) {
					content_lines++;
				} else {
					const String text = String::utf8((const char *)record_bytes.ptr(), record_bytes.size()).strip_edges();
					if (!text.is_empty() && text[0] != '#') {
						content_lines++;
						if (!in_record) {
							other = true;
							root_key = text;
						}
					}
				}
			}
		}
		_track_multiline(record_bytes);
	}
	if (too_long) {
		_check_size(max_record_size + 1);
		return error;
	}
	window.rewind_to_start();
	multiline = 0;
	if (content_lines == 1 && top.is_empty() && root_key.ends_with("[]")) {
		// `Items = []`: a table without records.
		table_name = _toml_unquote(root_key.get_slicec('=', 0).strip_edges());
		record_total = 0;
		window.jump(window.file->get_length(), 1);
		return OK;
	}
	if (!together) {
		return _read_whole("the sub-tables of a record are not together.");
	}
	if (other || (arrays > 0 && keyed_records > 0) || top.is_empty()) {
		return _read_whole("the records are not [[T]] or [T.key] tables of one name.");
	}
	keyed = keyed_records > 0;
	table_name = _toml_unquote(top);
	record_total = keyed ? keyed_records : arrays;
	return OK;
}

bool TOMLReader::_has_next() {
	bool too_long = false;
	while (true) {
		const int64_t mark = window.get_position();
		const int mark_line = window.line;
		if (!window.read_line(record_bytes, max_record_size, too_long)) {
			if (too_long) {
				_check_size(max_record_size + 1);
			}
			return false;
		}
		record_key = String();
		if (_is_record_start(record_bytes, nullptr)) {
			window.rewind(mark, mark_line);
			return true;
		}
	}
}

// The record in `p_slice` (`[[T]]` and its `key = value` lines) when every value is a plain scalar of
// RecordScan::classify(). False: TOML::parse_text() reads it.
bool TOMLReader::_read_flat(const LocalVector<uint8_t> &p_slice) {
	pending.clear();
	arena.clear();
	const char *p = (const char *)p_slice.ptr();
	const char *end = p + p_slice.size();
	bool header = false;
	bool ok = !keyed;
	while (p < end && ok) {
		const char *line_end = (const char *)memchr(p, '\n', end - p);
		if (line_end == nullptr) {
			line_end = end;
		}
		const char *b = p;
		const char *e = line_end;
		p = line_end + 1;
		while (e > b && uint8_t(e[-1]) <= ' ') {
			e--;
		}
		while (b < e && uint8_t(*b) <= ' ') {
			b++;
		}
		if (b >= e || *b == '#') {
			continue;
		}
		if (!header) {
			header = e - b >= 5 && b[0] == '[' && b[1] == '[' && e[-1] == ']' && e[-2] == ']';
			ok = header;
			continue;
		}
		const char *equal = (const char *)memchr(b, '=', e - b);
		if (equal == nullptr) {
			ok = false;
			break;
		}
		const char *key_end = equal;
		while (key_end > b && uint8_t(key_end[-1]) <= ' ') {
			key_end--;
		}
		for (const char *k = b; k < key_end; k++) {
			if (!RecordScan::is_word_char(*k) && *k != '-') {
				ok = false;
			}
		}
		const char *value = equal + 1;
		while (value < e && uint8_t(*value) <= ' ') {
			value++;
		}
		if (!ok || key_end == b || !_pending_value(b, uint32_t(key_end - b), RecordScan::classify(value, e, RecordScan::Value::TOML, arena))) {
			ok = false;
		}
	}
	if (!ok || !header) {
		pending.clear();
		arena.clear();
		return false;
	}
	_pending_flush();
	return true;
}

bool TOMLReader::_read_next() {
	const int start_line = window.line;
	LocalVector<uint8_t> &slice = slice_bytes;
	slice.clear();
	bool too_long = false;
	bool first = true;
	multiline = 0;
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
		String key;
		if (_is_record_start(record_bytes, &key)) {
			if (!first) {
				window.rewind(mark, mark_line);
				break;
			}
			record_key = key;
		}
		first = false;
		_track_multiline(record_bytes);
		const uint32_t old_size = slice.size();
		slice.resize(old_size + record_bytes.size() + 1);
		memcpy(slice.ptr() + old_size, record_bytes.ptr(), record_bytes.size());
		slice[slice.size() - 1] = '\n';
		if (!_check_size(slice.size())) {
			return false;
		}
	}
	multiline = 0;
	if (!sink) {
		return true;
	}
	if (fast_scan && _read_flat(slice)) {
		return true;
	}
	Dictionary data;
	String message;
	int line = 0;
	int column = 0;
	if (TOML::parse_text(String::utf8((const char *)slice.ptr(), slice.size()), data, message, line, column) != OK) {
		const int error_at = start_line + line - 1;
		_fail(ERR_PARSE_ERROR, vformat("Line %d: %s", error_at, message), error_at);
		return false;
	}
	const Variant records = data.values().is_empty() ? Variant() : data.values()[0];
	if (!keyed) {
		const Array items = records;
		if (records.get_type() != Variant::ARRAY || items.size() != 1 || items[0].get_type() != Variant::DICTIONARY) {
			_fail(ERR_INVALID_DATA, "Every element of the list must be a record (Dictionary).", start_line);
			return false;
		}
		_begin_record();
		_field_record(items[0]);
		return true;
	}
	const Dictionary map = records;
	if (records.get_type() != Variant::DICTIONARY || map.size() != 1 || map.values()[0].get_type() != Variant::DICTIONARY) {
		_fail(ERR_INVALID_DATA, vformat("Line %d: the entry is no record (Dictionary).", start_line), start_line);
		return false;
	}
	const Variant key = map.keys()[0];
	_begin_record();
	_field_record(map[key], &key);
	return true;
}

Ref<TOMLReader> TOMLReader::open(const String &p_path, const Ref<SerializerOptions> &p_options) {
	return _open_as<TOMLReader>(p_path, nullptr, p_options);
}

Ref<TOMLReader> TOMLReader::open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options) {
	return _open_as<TOMLReader>(String(), &p_bytes, p_options);
}

void TOMLReader::_bind_methods() {
	ClassDB::bind_static_method("TOMLReader", D_METHOD("open", "path", "options"), &TOMLReader::open, DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_static_method("TOMLReader", D_METHOD("open_buffer", "bytes", "options"), &TOMLReader::open_buffer, DEFVAL(Ref<SerializerOptions>()));
}

// TOMLWriter: each record is emitted as the document `{ Items: [record] }`; the whole document is the same text.

Error TOMLWriter::_emit(const Variant &p_records, String &r_text) {
	Dictionary root;
	root[_get_table_name_or_default()] = p_records;
	return TOML::write_text(root, r_text, error_message);
}

Error TOMLWriter::_write_record() {
	String text;
	if (key_index >= 0) {
		Dictionary map;
		map[_key_text()] = _record_tree(true);
		const Error err = _emit(map, text);
		if (err != OK) {
			return err;
		}
		// "[Items]\n" comes once, before the first record.
		_write(record_count == 0 ? text : text.substr(text.find_char('\n') + 1));
		return OK;
	}
	const Error err = _emit(Array{ _record_tree(true) }, text);
	if (err != OK) {
		return err;
	}
	_write(record_count == 0 ? text : "\n" + text);
	return OK;
}

Error TOMLWriter::_write_end() {
	if (record_count > 0) {
		return OK;
	}
	String text;
	const Error err = _emit(key_index >= 0 ? Variant(Dictionary()) : Variant(Array()), text);
	_write(text);
	return err;
}

Error TOMLWriter::_write_comment(const String &p_text) {
	ERR_FAIL_COND_V_MSG(p_text.contains_char('\n'), ERR_INVALID_PARAMETER, "A TOML comment is one line.");
	_write("# " + p_text + "\n");
	return OK;
}

Ref<TOMLWriter> TOMLWriter::open(const String &p_path, const Ref<SerializerOptions> &p_options) {
	return _open_as<TOMLWriter>(p_path, false, p_options);
}

Ref<TOMLWriter> TOMLWriter::open_buffer(const Ref<SerializerOptions> &p_options) {
	return _open_as<TOMLWriter>(String(), true, p_options);
}

void TOMLWriter::_bind_methods() {
	ClassDB::bind_static_method("TOMLWriter", D_METHOD("open", "path", "options"), &TOMLWriter::open, DEFVAL(Ref<SerializerOptions>()));
	ClassDB::bind_static_method("TOMLWriter", D_METHOD("open_buffer", "options"), &TOMLWriter::open_buffer, DEFVAL(Ref<SerializerOptions>()));
}
