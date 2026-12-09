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

static bool _toml_space(char p_c) {
	return p_c == ' ' || (p_c >= 9 && p_c <= 13);
}

// `[[T]]`: two brackets, then one part up to the closing bracket (a '.' outside quotes would make it more parts).
static bool _toml_array_start(const char *p_begin, const char *p_end) {
	const char *p = p_begin;
	while (p < p_end && (*p == ' ' || *p == '\t')) {
		p++;
	}
	if (p + 1 >= p_end || p[0] != '[' || p[1] != '[') {
		return false;
	}
	char quote = 0;
	for (p += 2; p < p_end; p++) {
		const char c = *p;
		if (quote) {
			quote = c == quote ? 0 : quote;
		} else if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '.') {
			return false;
		} else if (c == ']') {
			return true;
		}
	}
	return false;
}

bool TOMLReader::_header(const char *p_begin, const char *p_end, bool &r_array, Vector<String> &r_parts) {
	r_parts.clear();
	const char *start = p_begin;
	while (start < p_end && (*start == ' ' || *start == '\t')) {
		start++;
	}
	if (multiline != 0 || start >= p_end || *start != '[') {
		return false;
	}
	r_array = start + 1 < p_end && start[1] == '[';
	const String text = String::utf8(start, int(p_end - start));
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

TOMLReader::HeaderKind TOMLReader::_scan_header(const char *p_begin, const char *p_end, HeaderParts &r_parts) const {
	const char *start = p_begin;
	while (start < p_end && (*start == ' ' || *start == '\t')) {
		start++;
	}
	if (multiline != 0 || start >= p_end || *start != '[') {
		return HEADER_NONE;
	}
	r_parts = HeaderParts();
	r_parts.array = start + 1 < p_end && start[1] == '[';
	const char *part = start + (r_parts.array ? 2 : 1);
	char quote = 0;
	for (const char *p = part; p < p_end; p++) {
		const char c = *p;
		if (uint8_t(c) >= 0x80) {
			return HEADER_SLOW;
		}
		if (quote) {
			quote = c == quote ? 0 : quote;
		} else if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '.' || c == ']') {
			const char *from = part;
			const char *to = p;
			while (from < to && _toml_space(*from)) {
				from++;
			}
			while (to > from && _toml_space(to[-1])) {
				to--;
			}
			if (r_parts.count < 2) {
				r_parts.begin[r_parts.count] = from;
				r_parts.end[r_parts.count] = to;
			}
			r_parts.count++;
			part = p + 1;
			if (c == ']') {
				return HEADER_YES;
			}
		}
	}
	return HEADER_NONE;
}

// Follows the strings of one line: a comment and a single-line string hide triple quotes, a backslash escapes in a basic
// string; `multiline` carries an open multi-line string to the next line.
void TOMLReader::_track_multiline(const char *p_begin, const char *p_end) {
	const int size = int(p_end - p_begin);
	if (multiline == 0) {
		// Outside a multi-line string only a triple quote on this line can start one.
		bool triple_quote = false;
		for (const char quote : { '"', '\'' }) {
			const char *q = p_begin;
			while (!triple_quote && p_end - q >= 3) {
				q = (const char *)memchr(q, quote, p_end - q - 2);
				if (q == nullptr) {
					break;
				}
				triple_quote = q[1] == quote && q[2] == quote;
				q++;
			}
		}
		if (!triple_quote) {
			return;
		}
	}
	int i = 0;
	while (i < size) {
		const uint8_t c = p_begin[i];
		const bool triple = i + 2 < size && p_begin[i + 1] == c && p_begin[i + 2] == c;
		if (multiline == '"') {
			if (c == '\\') {
				i += 2;
			} else if (c == '"' && triple) {
				multiline = 0;
				i += 3;
				while (i < size && p_begin[i] == '"') {
					i++; // Up to two quotes of the text may come before the closing ones.
				}
			} else {
				i++;
			}
		} else if (multiline == '\'') {
			if (c == '\'' && triple) {
				multiline = 0;
				i += 3;
				while (i < size && p_begin[i] == '\'') {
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
			while (i < size && p_begin[i] != c) {
				i += (c == '"' && p_begin[i] == '\\') ? 2 : 1;
			}
			i++;
		} else {
			i++;
		}
	}
}

// A header that starts a record: `[[T]]`, or `[T.key]` / `[T.key.sub]` with another key than the record being read.
bool TOMLReader::_is_record_start(const char *p_begin, const char *p_end, String *r_key) {
	if (!keyed) {
		return multiline == 0 && _toml_array_start(p_begin, p_end);
	}
	bool array = false;
	Vector<String> parts;
	if (!_header(p_begin, p_end, array, parts)) {
		return false;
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

Ref<TextDataFile> TOMLReader::_new_format() const {
	return memnew(TOML);
}

Error TOMLReader::_read_whole(const String &p_reason) {
	Variant document;
	const Error err = _parse_document_text(_read_all_text(), document);
	if (err != OK) {
		return err;
	}
	return _fall_back(document, p_reason);
}

Error TOMLReader::_start() {
	// One pass over the lines (in the window's memory, no String for a plain line): one table name, either `[[T]]` or
	// `[T.key]` records, no keys outside the records.
	multiline = 0;
	record_key = String();
	LocalVector<char> top;
	int arrays = 0;
	int keyed_records = 0;
	bool other = false;
	bool in_record = false;
	LocalVector<char> last_key;
	HashSet<uint64_t> seen_keys;
	bool together = true;
	String root_key;
	int content_lines = 0;
	_for_each_line([&](const char *p_begin, const char *p_end, int) {
		const bool was_multiline = multiline != 0;
		HeaderParts parts;
		HeaderKind kind = was_multiline ? HEADER_NONE : _scan_header(p_begin, p_end, parts);
		CharString slow[2];
		if (kind == HEADER_SLOW) {
			bool array = false;
			Vector<String> names;
			if (_header(p_begin, p_end, array, names)) {
				kind = HEADER_YES;
				parts = HeaderParts();
				parts.array = array;
				parts.count = names.size();
				for (int i = 0; i < 2 && i < names.size(); i++) {
					slow[i] = names[i].utf8();
					parts.begin[i] = slow[i].get_data();
					parts.end[i] = parts.begin[i] + slow[i].length();
				}
			} else {
				kind = HEADER_NONE;
			}
		}
		if (kind == HEADER_YES) {
			content_lines++;
			const size_t length = size_t(parts.end[0] - parts.begin[0]);
			if (top.size() != length || (length > 0 && memcmp(top.ptr(), parts.begin[0], length) != 0)) {
				if (!top.is_empty()) {
					other = true;
				}
				top.resize(length);
				if (length > 0) {
					memcpy(top.ptr(), parts.begin[0], length);
				}
			}
			if (parts.array && parts.count == 1) {
				arrays++;
				in_record = true;
			} else if (!parts.array && parts.count == 1) {
				in_record = false; // `[T]` before the keyed records.
			} else if (!parts.array && parts.count >= 2 && arrays > 0) {
				// `[T.field]` after `[[T]]`: a sub-table of the last record (a built-in resource), read with that record.
			} else if (!parts.array && parts.count >= 2) {
				const size_t key_length = size_t(parts.end[1] - parts.begin[1]);
				if (last_key.size() != key_length || (key_length > 0 && memcmp(last_key.ptr(), parts.begin[1], key_length) != 0)) {
					last_key.resize(key_length);
					if (key_length > 0) {
						memcpy(last_key.ptr(), parts.begin[1], key_length);
					}
					const uint64_t hash = RecordScan::hash64(parts.begin[1], key_length);
					if (seen_keys.has(hash)) {
						together = false; // `[T.a]`, `[T.b]`, `[T.a.sub]`: valid TOML, but not a record per block.
					}
					seen_keys.insert(hash);
					keyed_records++;
					in_record = true;
				}
			}
		} else if (!was_multiline) {
			// A blank line or a comment is no content: found from the bytes, the text is built only for a line outside a record.
			const char *first = p_begin;
			while (first < p_end && _toml_space(*first)) {
				first++;
			}
			if (first < p_end && *first != '#') {
				if (in_record && uint8_t(*first) < 0x80) {
					content_lines++;
				} else {
					const String text = String::utf8(p_begin, int(p_end - p_begin)).strip_edges();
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
		_track_multiline(p_begin, p_end);
		return true;
	});
	if (error != OK) {
		return error;
	}
	window.rewind_to_start();
	multiline = 0;
	const String top_text = String::utf8(top.ptr(), int(top.size()));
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
	table_name = _toml_unquote(top_text);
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
		if (_is_record_start((const char *)record_bytes.ptr(), (const char *)record_bytes.ptr() + record_bytes.size(), nullptr)) {
			window.rewind(mark, mark_line);
			return true;
		}
	}
}

// One trimmed line of a record that has only plain scalars (RecordScan::classify()): its `[[T]]` header first, then
// `key = value`. False: TOML::parse_text() reads the record.
bool TOMLReader::_flat_line(const char *p_begin, const char *p_end, bool &r_header) {
	if (!r_header) {
		r_header = p_end - p_begin >= 5 && p_begin[0] == '[' && p_begin[1] == '[' && p_end[-1] == ']' && p_end[-2] == ']';
		return r_header;
	}
	const char *equal = (const char *)memchr(p_begin, '=', p_end - p_begin);
	if (equal == nullptr) {
		return false;
	}
	const char *key_end = equal;
	while (key_end > p_begin && uint8_t(key_end[-1]) <= ' ') {
		key_end--;
	}
	if (key_end == p_begin) {
		return false;
	}
	for (const char *k = p_begin; k < key_end; k++) {
		if ((RecordScan::byte_classes.flags[uint8_t(*k)] & (RecordScan::ByteClasses::WORD | RecordScan::ByteClasses::DASH)) == 0) {
			return false;
		}
	}
	const char *value = equal + 1;
	while (value < p_end && uint8_t(*value) <= ' ') {
		value++;
	}
	return _pending_value(p_begin, uint32_t(key_end - p_begin), RecordScan::classify(value, p_end, RecordScan::Value::TOML, arena));
}

// The record in `p_slice` (`[[T]]` and its `key = value` lines) when every value is a plain scalar of
// RecordScan::classify(). False: TOML::parse_text() reads it.
bool TOMLReader::_read_flat(const LocalVector<uint8_t> &p_slice) {
	pending.clear();
	arena.clear();
	if (keyed) {
		return false;
	}
	const char *p = (const char *)p_slice.ptr();
	const char *end = p + p_slice.size();
	bool header = false;
	bool ok = true;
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
		ok = _flat_line(b, e, header);
	}
	if (!ok || !header) {
		pending.clear();
		arena.clear();
		return false;
	}
	_pending_flush();
	return true;
}

// The record at the window in the window's memory: its `[[T]]` line and the plain `key = value` lines up to the next
// `[[T]]` line. A line of any other shape (so no open multi-line string either) makes the generic code read the record.
bool TOMLReader::_read_record_view() {
	constexpr int LOOKAHEAD = 4096;
	enum Result {
		DONE,
		MORE,
		GENERIC
	};
	int want = LOOKAHEAD;
	while (true) {
		int available = 0;
		const char *data = window.view(want, available);
		if (available <= 0) {
			return false;
		}
		const bool at_end = available < want;
		const char *end = data + available;
		const char *p = data;
		bool header = false;
		Result result = at_end ? DONE : MORE;
		int used = available;
		pending.clear();
		arena.clear();
		while (p < end) {
			const char *newline = (const char *)memchr(p, '\n', end - p);
			if (newline == nullptr && !at_end) {
				result = MORE;
				break;
			}
			const char *b = p;
			const char *e = newline ? newline : end;
			while (e > b && uint8_t(e[-1]) <= ' ') {
				e--;
			}
			while (b < e && uint8_t(*b) <= ' ') {
				b++;
			}
			if (b < e && *b != '#') {
				if (header && *b == '[' && _toml_array_start(b, e)) {
					result = DONE; // The next record starts here.
					used = int(p - data);
					break;
				}
				if ((!header && (memchr(b, '"', e - b) != nullptr || memchr(b, '\'', e - b) != nullptr)) || !_flat_line(b, e, header)) {
					result = GENERIC;
					break;
				}
			}
			p = newline ? newline + 1 : end;
		}
		if (result == MORE) {
			if (at_end || !RecordWindow::grow_want(available, max_record_size, want)) {
				result = GENERIC;
			} else {
				continue;
			}
		}
		if (result == GENERIC || !header || used > max_record_size) {
			pending.clear();
			arena.clear();
			return false;
		}
		window.advance(used);
		if (sink) {
			_pending_flush();
		} else {
			pending.clear();
			arena.clear();
		}
		return true;
	}
}

bool TOMLReader::_read_next() {
	if (fast_scan && !keyed && window.is_open() && _read_record_view()) {
		return true;
	}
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
		if (_is_record_start((const char *)record_bytes.ptr(), (const char *)record_bytes.ptr() + record_bytes.size(), &key)) {
			if (!first) {
				window.rewind(mark, mark_line);
				break;
			}
			record_key = key;
		}
		first = false;
		_track_multiline((const char *)record_bytes.ptr(), (const char *)record_bytes.ptr() + record_bytes.size());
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
