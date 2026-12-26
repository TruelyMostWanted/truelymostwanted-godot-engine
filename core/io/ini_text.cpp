/**************************************************************************/
/*  ini_text.cpp                                                          */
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

#include "core/io/ini_text.h"

#include "core/io/data_mapper.h"
#include "core/math/math_funcs.h"
#include "core/templates/hash_set.h"
#include "core/variant/array.h"

namespace INIText {

bool LineSource::_fill() {
	if (from_text || file.is_null()) {
		return false;
	}
	if (chunk.size() != CHUNK_SIZE) {
		chunk.resize(CHUNK_SIZE);
	}
	const int64_t read = file->get_buffer(chunk.ptr(), CHUNK_SIZE);
	data = chunk.ptr();
	length = read;
	position = 0;
	return read > 0;
}

Error LineSource::open_file(const String &p_path) {
	close();
	Error err = OK;
	file = FileAccess::open(p_path, FileAccess::READ, &err);
	if (err != OK) {
		file.unref();
		return err;
	}
	open = true;
	return OK;
}

void LineSource::open_text(const String &p_text) {
	close();
	text = p_text.utf8();
	data = (const uint8_t *)text.get_data();
	length = text.length();
	from_text = true;
	open = true;
}

void LineSource::close() {
	file.unref();
	chunk.clear();
	chunk.reset();
	text = CharString();
	data = nullptr;
	length = 0;
	position = 0;
	line = 0;
	from_text = false;
	open = false;
}

bool LineSource::read_line(String &r_line, int64_t p_max, bool &r_too_long) {
	const uint8_t *data_view = nullptr;
	int64_t view_length = 0;
	if (!read_line_view(data_view, view_length, p_max, r_too_long)) {
		return false;
	}
	r_line = String::utf8((const char *)data_view, view_length);
	return true;
}

bool LineSource::read_line_view(const uint8_t *&r_data, int64_t &r_length, int64_t p_max, bool &r_too_long) {
	r_too_long = false;
	if (!open) {
		return false;
	}
	bytes.clear();
	bool any = false;
	bool terminated = false;
	// A line that lies in the chunk is given as it is; one over a chunk border is joined in `bytes`.
	const uint8_t *direct = nullptr;
	int64_t direct_length = 0;
	while (!terminated) {
		if (position >= length && !_fill()) {
			break;
		}
		const uint8_t *begin = data + position;
		const int64_t available = length - position;
		const uint8_t *newline = (const uint8_t *)memchr(begin, '\n', available);
		const int64_t take = newline ? newline - begin : available;
		if (int64_t(bytes.size()) + take > p_max) {
			r_too_long = true;
			return false;
		}
		position += take + (newline ? 1 : 0);
		any = true;
		terminated = newline != nullptr;
		if (terminated && bytes.is_empty()) {
			direct = begin;
			direct_length = take;
			break;
		}
		const uint32_t old_size = bytes.size();
		bytes.resize(old_size + take);
		if (take > 0) {
			memcpy(bytes.ptr() + old_size, begin, take);
		}
	}
	if (!any) {
		return false;
	}
	line++;
	const uint8_t *start_ptr = direct ? direct : bytes.ptr();
	int64_t start = 0;
	int64_t end = direct ? direct_length : int64_t(bytes.size());
	if (line == 1 && end >= 3 && start_ptr[0] == 0xEF && start_ptr[1] == 0xBB && start_ptr[2] == 0xBF) {
		start = 3;
	}
	if (end > start && start_ptr[end - 1] == '\r') {
		end--;
	}
	r_data = start_ptr + start;
	r_length = end - start;
	return true;
}

// The index of the `=` outside of a quoted name, or -1.
static int _find_equal(const String &p_line) {
	bool quoted = false;
	for (int i = 0; i < p_line.length(); i++) {
		const char32_t c = p_line[i];
		if (quoted) {
			if (c == '\\') {
				i++;
			} else if (c == '"') {
				quoted = false;
			}
		} else if (c == '"') {
			quoted = true;
		} else if (c == '=') {
			return i;
		}
	}
	return -1;
}

LineKind classify(const String &p_line, String &r_head, String &r_value, String &r_error) {
	const String line = p_line.strip_edges();
	if (line.is_empty() || line[0] == ';' || line[0] == '#') {
		return LINE_SKIP;
	}
	if (line[0] == '[') {
		if (!line.ends_with("]")) {
			r_error = "']' expected.";
			return LINE_ERROR;
		}
		r_head = line.substr(1, line.length() - 2).strip_edges();
		return LINE_SECTION;
	}
	const int equal = _find_equal(line);
	if (equal <= 0) {
		r_error = "'key=value' expected.";
		return LINE_ERROR;
	}
	r_head = line.substr(0, equal).strip_edges();
	r_value = line.substr(equal + 1).strip_edges();
	return LINE_ENTRY;
}

// Reads a quoted string that starts at `r_index` (on the `"`); r_index ends after the closing quote. False if it does not close.
static bool _read_quoted(const String &p_text, int &r_index, String &r_decoded) {
	r_decoded = String();
	int i = r_index + 1;
	while (i < p_text.length()) {
		const char32_t c = p_text[i];
		if (c == '\\' && i + 1 < p_text.length()) {
			const char32_t next = p_text[i + 1];
			switch (next) {
				case 'n':
					r_decoded += '\n';
					break;
				case 'r':
					r_decoded += '\r';
					break;
				case 't':
					r_decoded += '\t';
					break;
				default:
					r_decoded += next; // `\"` and `\\`.
					break;
			}
			i += 2;
			continue;
		}
		if (c == '"') {
			r_index = i + 1;
			return true;
		}
		r_decoded += c;
		i++;
	}
	return false;
}

bool split_path(const String &p_text, char32_t p_separator, LocalVector<Segment> &r_segments, String &r_error) {
	r_segments.clear();
	const int length = p_text.length();
	int i = 0;
	while (true) {
		while (i < length && (p_text[i] == ' ' || p_text[i] == '\t')) {
			i++;
		}
		Segment segment;
		if (i < length && p_text[i] == '"') {
			if (!_read_quoted(p_text, i, segment.text)) {
				r_error = "A quoted name is not closed.";
				return false;
			}
			segment.quoted = true;
			while (i < length && (p_text[i] == ' ' || p_text[i] == '\t')) {
				i++;
			}
			if (i < length && p_text[i] != p_separator) {
				r_error = "Text after a quoted name.";
				return false;
			}
		} else {
			const int start = i;
			while (i < length && p_text[i] != p_separator) {
				i++;
			}
			segment.text = p_text.substr(start, i - start).strip_edges();
			if (segment.text.is_empty()) {
				r_error = "An empty name.";
				return false;
			}
		}
		r_segments.push_back(segment);
		if (i >= length) {
			return true;
		}
		i++; // The separator.
	}
}

String decode_value(const String &p_text) {
	if (p_text.length() >= 2 && p_text[0] == '"') {
		int i = 0;
		String decoded;
		if (_read_quoted(p_text, i, decoded) && i == p_text.length()) {
			return decoded;
		}
	}
	return p_text;
}

static String _escape(const String &p_text) {
	String out = "\"";
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		switch (c) {
			case '"':
				out += "\\\"";
				break;
			case '\\':
				out += "\\\\";
				break;
			case '\n':
				out += "\\n";
				break;
			case '\r':
				out += "\\r";
				break;
			default:
				out += c;
				break;
		}
	}
	return out + "\"";
}

String format_value(const String &p_text) {
	if (p_text.is_empty()) {
		return p_text;
	}
	const char32_t first = p_text[0];
	const char32_t last = p_text[p_text.length() - 1];
	const bool outer_space = first == ' ' || first == '\t' || last == ' ' || last == '\t';
	if (outer_space || first == ';' || first == '#' || p_text.contains_char('"') || p_text.contains_char('\n') || p_text.contains_char('\r')) {
		return _escape(p_text);
	}
	return p_text;
}

String format_name(const String &p_name) {
	if (p_name.is_empty()) {
		return "\"\"";
	}
	const char32_t first = p_name[0];
	const char32_t last = p_name[p_name.length() - 1];
	const bool special = first == ' ' || first == '\t' || last == ' ' || last == '\t' || first == ';' || first == '#' ||
			p_name.contains_char('"') || p_name.contains_char('\n') || p_name.contains_char('\r') || p_name.contains_char('=') ||
			p_name.contains_char('[') || p_name.contains_char(']') || p_name.contains_char('/') || p_name.contains_char('.') ||
			p_name.contains_char('\\');
	return special ? _escape(p_name) : p_name;
}

void Emitter::append(const String &p_text) {
	if (p_text.is_empty()) {
		return;
	}
	last_blank = p_text == "\n" || p_text.ends_with("\n\n");
	text += p_text;
	has_content = true;
}

String scalar_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return String();
		case Variant::BOOL:
			return bool(p_value) ? "true" : "false";
		case Variant::INT:
			return itos(int64_t(p_value));
		case Variant::FLOAT: {
			const double number = p_value;
			if (number == 0.0) {
				return "0.0";
			}
			const String text = String::num_scientific(number);
			if (Math::is_nan(number) || Math::is_inf(number) || text.contains_char('.') || text.contains_char('e')) {
				return text;
			}
			return text + ".0";
		}
		default:
			return String(p_value);
	}
}

// Whether a record is the parts of a value (`x`, `y`, `position.x`): only part names, only numbers below.
static bool _is_parts(const Dictionary &p_record) {
	if (p_record.is_empty()) {
		return false;
	}
	static const char *names[] = { "x", "y", "z", "w", "d", "position", "size", "origin", "basis", nullptr };
	const Array keys = p_record.keys();
	for (int k = 0; k < keys.size(); k++) {
		const Variant key = keys[k];
		if (key.get_type() != Variant::STRING) {
			return false;
		}
		bool known = false;
		for (const char **name = names; *name; name++) {
			known = known || String(key) == String(*name);
		}
		if (!known) {
			return false;
		}
		const Variant value = p_record[key];
		if (value.get_type() == Variant::DICTIONARY) {
			if (!_is_parts(value)) {
				return false;
			}
		} else if (value.get_type() != Variant::INT && value.get_type() != Variant::FLOAT) {
			return false;
		}
	}
	return true;
}

static bool _is_simple_list(const Array &p_list) {
	for (int i = 0; i < p_list.size(); i++) {
		const Variant::Type type = p_list[i].get_type();
		if (type == Variant::DICTIONARY || type == Variant::ARRAY) {
			return false;
		}
	}
	return true;
}

struct Child {
	String name;
	Variant value;
};

static void _emit_entries(String &r_text, const String &p_prefix, const Dictionary &p_dict, LocalVector<Child> &r_children) {
	const Array keys = p_dict.keys();
	for (int k = 0; k < keys.size(); k++) {
		const Variant key = keys[k];
		const String name = format_name(String(key));
		const String full = p_prefix.is_empty() ? name : p_prefix + "." + name;
		const Variant value = p_dict[key];
		switch (value.get_type()) {
			case Variant::DICTIONARY: {
				const Dictionary nested = value;
				if (_is_parts(nested)) {
					_emit_entries(r_text, full, nested, r_children);
				} else {
					r_children.push_back({ name, value });
				}
			} break;
			case Variant::ARRAY: {
				const Array list = value;
				if (_is_simple_list(list)) {
					r_text += full + "=" + format_value(DataMapper::list_to_text(list)) + "\n";
				} else {
					r_children.push_back({ name, value });
				}
			} break;
			default:
				r_text += full + "=" + format_value(scalar_text(value)) + "\n";
				break;
		}
	}
}

void emit_record(Emitter &r_emitter, const String &p_path, const Dictionary &p_record, bool p_header) {
	String block;
	if (p_header) {
		if (r_emitter.blank_line && r_emitter.has_content && !r_emitter.last_blank) {
			block += "\n";
		}
		block += "[" + p_path + "]\n";
	}
	LocalVector<Child> children;
	_emit_entries(block, String(), p_record, children);
	r_emitter.append(block);
	for (const Child &child : children) {
		const String path = p_path.is_empty() ? child.name : p_path + "/" + child.name;
		if (child.value.get_type() == Variant::DICTIONARY) {
			emit_record(r_emitter, path, child.value, true);
			continue;
		}
		const Array list = child.value;
		for (int i = 0; i < list.size(); i++) {
			Dictionary element;
			if (list[i].get_type() == Variant::DICTIONARY) {
				element = list[i];
			} else {
				element["value"] = list[i];
			}
			emit_record(r_emitter, path + "/" + itos(i), element, true);
		}
	}
}

static bool _is_index(const Segment &p_segment) {
	return !p_segment.quoted && p_segment.text.is_valid_int() && !p_segment.text.begins_with("-") && !p_segment.text.begins_with("+") &&
			(p_segment.text == "0" || !p_segment.text.begins_with("0"));
}

bool place_value(Dictionary &r_root, const LocalVector<Segment> &p_path, const Variant &p_value, bool p_container, bool &r_replaced, String &r_error) {
	r_replaced = false;
	if (p_path.is_empty()) {
		return true;
	}
	Variant current = r_root;
	for (uint32_t i = 0; i < p_path.size(); i++) {
		const Segment &segment = p_path[i];
		const bool last = i + 1 == p_path.size();
		// What a new container at this place holds: a list when the next name is an index.
		const bool next_is_list = !last && _is_index(p_path[i + 1]);
		if (current.get_type() == Variant::DICTIONARY) {
			Dictionary dict = current;
			const Variant key = segment.text;
			if (last) {
				if (p_container) {
					if (!dict.has(key)) {
						dict[key] = Dictionary();
					} else if (dict[key].get_type() != Variant::DICTIONARY) {
						r_error = vformat("'%s' is a value and a section.", segment.text);
						return false;
					}
				} else {
					r_replaced = dict.has(key);
					if (r_replaced && (dict[key].get_type() == Variant::DICTIONARY || dict[key].get_type() == Variant::ARRAY)) {
						r_error = vformat("'%s' is a value and a section.", segment.text);
						return false;
					}
					dict[key] = p_value;
				}
				return true;
			}
			if (!dict.has(key)) {
				if (next_is_list) {
					dict[key] = Array();
				} else {
					dict[key] = Dictionary();
				}
			}
			current = dict[key];
		} else if (current.get_type() == Variant::ARRAY) {
			Array list = current;
			if (!_is_index(segment)) {
				r_error = vformat("'%s' is not a list index.", segment.text);
				return false;
			}
			const int64_t index = segment.text.to_int();
			if (index > list.size()) {
				r_error = vformat("The list index %d skips an element.", index);
				return false;
			}
			if (last && !p_container) {
				r_replaced = index < list.size();
				if (index < list.size()) {
					list[index] = p_value;
				} else {
					list.push_back(p_value);
				}
				return true;
			}
			if (index == list.size()) {
				if (last || !next_is_list) {
					list.push_back(Dictionary());
				} else {
					list.push_back(Array());
				}
			}
			current = list[index];
			if (last && current.get_type() != Variant::DICTIONARY) {
				r_error = vformat("The list element %d is a value and a section.", index);
				return false;
			}
		} else {
			r_error = vformat("'%s' is a value and a section.", p_path[i - 1].text);
			return false;
		}
	}
	return true;
}

bool is_document(const String &p_text) {
	HashSet<String> records;
	const Vector<String> lines = p_text.split("\n");
	for (const String &line : lines) {
		String head;
		String value;
		String message;
		if (classify(line.trim_suffix("\r"), head, value, message) != LINE_SECTION) {
			continue;
		}
		LocalVector<Segment> path;
		if (!split_path(head, '/', path, message) || path.is_empty()) {
			continue;
		}
		if (path.size() == 1) {
			records.insert(path[0].text);
		} else if (!_is_index(path[0]) && !records.has(path[0].text)) {
			return true; // A list or a Dictionary below a name that is no record.
		}
	}
	return false;
}

bool parse_document(const String &p_text, Dictionary &r_root, String &r_error, int &r_line, PackedInt32Array *r_root_lines) {
	LocalVector<Segment> section;
	Dictionary repeated; // The line of a key of the root that is there again: the last one counts.
	const Vector<String> lines = p_text.trim_prefix(String::chr(0xFEFF)).split("\n");
	for (int i = 0; i < lines.size(); i++) {
		r_line = i + 1;
		String head;
		String value;
		const LineKind kind = classify(lines[i].trim_suffix("\r"), head, value, r_error);
		if (kind == LINE_SKIP) {
			continue;
		}
		if (kind == LINE_ERROR) {
			return false;
		}
		bool replaced = false;
		if (kind == LINE_SECTION) {
			section.clear();
			if (!split_path(head, '/', section, r_error) || !place_value(r_root, section, Variant(), true, replaced, r_error)) {
				return false;
			}
			if (r_root_lines && r_root.size() > r_root_lines->size()) {
				r_root_lines->push_back(r_line);
			}
			continue;
		}
		LocalVector<Segment> key;
		if (!split_path(head, '.', key, r_error)) {
			return false;
		}
		if (value.begins_with("\"") && value.find_char('"', 1) < 0) {
			r_error = "A quoted value is not closed on its line.";
			return false;
		}
		LocalVector<Segment> full;
		for (const Segment &segment : section) {
			full.push_back(segment);
		}
		for (const Segment &segment : key) {
			full.push_back(segment);
		}
		if (!place_value(r_root, full, decode_value(value), false, replaced, r_error)) {
			return false;
		}
		if (r_root_lines && r_root.size() > r_root_lines->size()) {
			r_root_lines->push_back(r_line);
		} else if (r_root_lines && replaced && full.size() == 1) {
			repeated[full[0].text] = r_line;
		}
	}
	if (!repeated.is_empty()) {
		int idx = 0;
		for (const Variant &key : r_root.get_key_list()) {
			if (repeated.has(key)) {
				r_root_lines->set(idx, repeated[key]);
			}
			idx++;
		}
	}
	r_line = 0;
	return true;
}

} // namespace INIText
