/**************************************************************************/
/*  xml_text.cpp                                                          */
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

#include "xml_text.h"

#include "core/io/data_mapper.h"

namespace XMLText {

// ---- ByteSource ----

bool ByteSource::_fill() {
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
	if (read > 0 && first) {
		first = false;
		if (read >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) {
			position = 3;
		}
	}
	return read > 0;
}

Error ByteSource::open_file(const String &p_path) {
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

void ByteSource::open_text(const String &p_text) {
	close();
	text = p_text.utf8();
	data = (const uint8_t *)text.get_data();
	length = text.length();
	from_text = true;
	open = true;
	if (length >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) {
		position = 3;
	}
}

void ByteSource::close() {
	file.unref();
	chunk.clear();
	chunk.reset();
	text = CharString();
	data = nullptr;
	length = 0;
	position = 0;
	line = 1;
	consumed = 0;
	from_text = false;
	open = false;
	first = true;
}

int ByteSource::_peek_slow() {
	if (!open) {
		return -1;
	}
	if (position >= length && !_fill()) {
		return -1;
	}
	return data[position];
}

int ByteSource::_next_slow() {
	const int c = _peek_slow();
	if (c < 0) {
		return -1;
	}
	position++;
	consumed++;
	if (c == '\n') {
		line++;
	}
	return c;
}

void ByteSource::take_text(LocalVector<uint8_t> &r_bytes, int64_t p_max) {
	while (p_max > 0) {
		if (position >= length && _peek_slow() < 0) {
			return;
		}
		const int64_t limit = MIN(length - position, p_max);
		const uint8_t *start = data + position;
		int64_t i = 0;
		int lines = 0;
		while (i < limit) {
			const uint8_t c = start[i];
			if (c == '<' || c == '&' || c == '\r') {
				break;
			}
			lines += c == '\n';
			i++;
		}
		if (i > 0) {
			const uint32_t old_size = r_bytes.size();
			r_bytes.resize(old_size + i);
			memcpy(r_bytes.ptr() + old_size, start, i);
			skip(i, lines);
			p_max -= i;
		}
		if (i < limit) {
			return;
		}
	}
}

// ---- Names and text ----

bool is_name_start(char32_t p_char) {
	return (p_char >= 'a' && p_char <= 'z') || (p_char >= 'A' && p_char <= 'Z') || p_char == '_' || p_char == ':' || p_char >= 0x80;
}

bool is_name_char(char32_t p_char) {
	return is_name_start(p_char) || (p_char >= '0' && p_char <= '9') || p_char == '-' || p_char == '.';
}

bool is_valid_name(const String &p_name) {
	if (p_name.is_empty() || !is_name_start(p_name[0])) {
		return false;
	}
	for (int i = 1; i < p_name.length(); i++) {
		if (!is_name_char(p_name[i])) {
			return false;
		}
	}
	return true;
}

bool is_valid_text(const String &p_text) {
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if ((c < 0x20 && c != '\t' && c != '\n' && c != '\r') || c == 0xFFFE || c == 0xFFFF) {
			return false;
		}
	}
	return true;
}

String escape_attribute(const String &p_text) {
	String out;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		switch (c) {
			case '&':
				out += "&amp;";
				break;
			case '<':
				out += "&lt;";
				break;
			case '"':
				out += "&quot;";
				break;
			case '\t':
				out += "&#9;";
				break;
			case '\n':
				out += "&#10;";
				break;
			case '\r':
				out += "&#13;";
				break;
			default:
				out += c;
				break;
		}
	}
	return out;
}

void append_utf8(LocalVector<uint8_t> &r_bytes, char32_t p_char) {
	if (p_char < 0x80) {
		r_bytes.push_back(uint8_t(p_char));
	} else if (p_char < 0x800) {
		r_bytes.push_back(uint8_t(0xC0 | (p_char >> 6)));
		r_bytes.push_back(uint8_t(0x80 | (p_char & 0x3F)));
	} else if (p_char < 0x10000) {
		r_bytes.push_back(uint8_t(0xE0 | (p_char >> 12)));
		r_bytes.push_back(uint8_t(0x80 | ((p_char >> 6) & 0x3F)));
		r_bytes.push_back(uint8_t(0x80 | (p_char & 0x3F)));
	} else {
		r_bytes.push_back(uint8_t(0xF0 | (p_char >> 18)));
		r_bytes.push_back(uint8_t(0x80 | ((p_char >> 12) & 0x3F)));
		r_bytes.push_back(uint8_t(0x80 | ((p_char >> 6) & 0x3F)));
		r_bytes.push_back(uint8_t(0x80 | (p_char & 0x3F)));
	}
}

String scalar_text(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return String();
		case Variant::BOOL:
			return bool(p_value) ? "true" : "false";
		case Variant::INT:
			return itos(int64_t(p_value));
		case Variant::FLOAT:
			return DataMapper::number_to_text(p_value);
		default:
			return String(p_value);
	}
}

bool is_attribute_value(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		return false;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array list = p_value;
		for (int i = 0; i < list.size(); i++) {
			const Variant::Type type = list[i].get_type();
			if (type == Variant::DICTIONARY || type == Variant::ARRAY) {
				return false;
			}
		}
	}
	return true;
}

// ---- Emitter ----

void Emitter::fail(Error p_error, const String &p_message, const String &p_variable) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
		error_variable = p_variable;
	}
}

void Emitter::new_line() {
	if (!indent.is_empty()) {
		text += "\n";
	}
}

void Emitter::emit_declaration() {
	text += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
}

static String _pad(const String &p_indent, int p_depth) {
	String pad;
	for (int i = 0; i < p_depth; i++) {
		pad += p_indent;
	}
	return pad;
}

void Emitter::emit_open(const String &p_name, int p_depth) {
	text += _pad(indent, p_depth) + "<" + p_name + ">";
}

void Emitter::emit_close(const String &p_name, int p_depth) {
	text += _pad(indent, p_depth) + "</" + p_name + ">";
}

void Emitter::emit_empty(const String &p_name, int p_depth) {
	text += _pad(indent, p_depth) + "<" + p_name + "/>";
}

void Emitter::emit_element(const String &p_name, const Variant &p_value, int p_depth) {
	if (error != OK) {
		return;
	}
	if (!is_valid_name(p_name)) {
		fail(ERR_INVALID_DATA, vformat("\"%s\" is not an XML name.", p_name), p_name);
		return;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array list = p_value;
		if (list.is_empty()) {
			emit_empty(p_name, p_depth);
			return;
		}
		emit_open(p_name, p_depth);
		for (int i = 0; i < list.size() && error == OK; i++) {
			new_line();
			emit_element(record_name, list[i], p_depth + 1);
		}
		new_line();
		emit_close(p_name, p_depth);
		return;
	}
	Dictionary entries;
	if (p_value.get_type() == Variant::DICTIONARY) {
		entries = p_value;
	} else {
		entries["value"] = p_value;
	}
	String attributes;
	LocalVector<Variant> children;
	const Array keys = entries.keys();
	for (int i = 0; i < keys.size(); i++) {
		const String key = String(keys[i]);
		const Variant value = entries[keys[i]];
		if (value.get_type() == Variant::NIL) {
			continue;
		}
		if (!is_valid_name(key)) {
			fail(ERR_INVALID_DATA, vformat("\"%s\" is not an XML name.", key), key);
			return;
		}
		if (!is_attribute_value(value)) {
			children.push_back(keys[i]);
			continue;
		}
		const String attribute = value.get_type() == Variant::ARRAY ? DataMapper::list_to_text(value) : scalar_text(value);
		if (!is_valid_text(attribute)) {
			fail(ERR_INVALID_DATA, vformat("The value of \"%s\" holds a character that XML cannot hold.", key), key);
			return;
		}
		attributes += " " + key + "=\"" + escape_attribute(attribute) + "\"";
	}
	if (children.is_empty()) {
		text += _pad(indent, p_depth) + "<" + p_name + attributes + "/>";
		return;
	}
	text += _pad(indent, p_depth) + "<" + p_name + attributes + ">";
	for (const Variant &child : children) {
		if (error != OK) {
			return;
		}
		new_line();
		emit_element(String(child), entries[child], p_depth + 1);
	}
	new_line();
	emit_close(p_name, p_depth);
}

} // namespace XMLText
