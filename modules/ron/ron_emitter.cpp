/**************************************************************************/
/*  ron_emitter.cpp                                                       */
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

#include "ron_emitter.h"

#include "ron_marks.h"

#include "core/io/data_mapper.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_set.h"

static constexpr int RON_MAX_KEY_LEVELS = 32; // The reader refuses a deeper key too (RON_MAX_KEY_DEPTH).
static constexpr int RON_MAX_PLACE_LENGTH = 200; // Of an error in data that is nested extremely deep.

// Names that would be read as a value. Rust writes them as `r#true`.
static bool _ron_is_reserved_name(const String &p_name) {
	for (const char *name : { "true", "false", "Some", "None", "inf", "inff32", "inff64", "NaN", "NaNf32", "NaNf64" }) {
		if (p_name == name) {
			return true;
		}
	}
	return false;
}

static bool _ron_is_plain_name(const String &p_name) {
	if (p_name.is_empty() || (p_name[0] != '_' && !is_unicode_identifier_start(p_name[0]))) {
		return false;
	}
	for (int i = 1; i < p_name.length(); i++) {
		if (!is_unicode_identifier_continue(p_name[i])) {
			return false;
		}
	}
	return true;
}

static bool _ron_is_raw_name(const String &p_name) {
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		if (c != '.' && c != '+' && c != '-' && !is_unicode_identifier_continue(c)) {
			return false;
		}
	}
	return !p_name.is_empty();
}

static bool _ron_is_character(char32_t p_char) {
	return p_char < 0xD800 || (p_char > 0xDFFF && p_char <= 0x10FFFF);
}

// How a character is written between quotes; empty: as it is. Nobody sees the characters of the last lines in an editor.
static String _ron_escape(char32_t p_char, char32_t p_quote) {
	switch (p_char) {
		case '\n':
			return "\\n";
		case '\r':
			return "\\r";
		case '\t':
			return "\\t";
		case '\\':
			return "\\\\";
		default:
			break;
	}
	if (p_char == p_quote) {
		return String("\\") + p_quote;
	}
	if (is_control(p_char) || p_char == 0x200E || p_char == 0x200F || (p_char >= 0x2028 && p_char <= 0x202E) ||
			(p_char >= 0x2066 && p_char <= 0x2069) || p_char == 0xFEFF) {
		return "\\u{" + String::num_uint64(p_char, 16) + "}";
	}
	return String();
}

static bool _ron_is_key(const Variant &p_key, const char *p_name) {
	return p_key.is_string() && String(p_key) == p_name;
}

String RONEmitter::get_extension_lines(uint32_t p_extensions) {
	String lines;
	uint32_t bit = 1;
	for (const char *name : RONMarks::EXTENSION_NAMES) {
		if (p_extensions & bit) {
			lines += String("#![enable(") + name + ")]\n";
		}
		bit <<= 1;
	}
	return lines;
}

Error RONEmitter::write(const Variant &p_value, String &r_text) {
	_begin(r_text, 0);
	return _write_value(p_value) ? OK : ERR_INVALID_DATA;
}

Error RONEmitter::write_entry(const Array &p_list, int p_index, String &r_text) {
	_begin(r_text, 1);
	_new_line();
	if (!_write_value(p_list[p_index])) {
		_fail_at_index(String(), p_index);
		return ERR_INVALID_DATA;
	}
	*text += ',';
	return OK;
}

void RONEmitter::_begin(String &r_text, int p_level) {
	text = &r_text;
	depth = p_level;
	level = p_level;
	key_depth = -1;
	message = String();
	place = String();
}

String RONEmitter::get_error_place() const {
	return place.length() > RON_MAX_PLACE_LENGTH ? place.substr(0, RON_MAX_PLACE_LENGTH) + "..." : place;
}

bool RONEmitter::_fail(const String &p_message) {
	message = p_message;
	place = String();
	return false;
}

bool RONEmitter::_fail_at(const String &p_segment) {
	place = p_segment + (place.is_empty() || place[0] == '[' ? "" : ".") + place;
	return false;
}

bool RONEmitter::_fail_at_index(const String &p_name, int64_t p_index) {
	return _fail_at(vformat("%s[%d]", p_name, p_index));
}

bool RONEmitter::_open(char32_t p_bracket) {
	if (depth >= RONMarks::MAX_DEPTH) {
		return _fail(vformat("The data is nested deeper than %d levels, or it holds itself.", RONMarks::MAX_DEPTH));
	}
	if (key_depth >= 0 && depth - key_depth >= RON_MAX_KEY_LEVELS) {
		return _fail(vformat("It is nested deeper than %d levels.", RON_MAX_KEY_LEVELS));
	}
	depth++;
	*text += p_bracket;
	return true;
}

void RONEmitter::_close(char32_t p_bracket) {
	depth--;
	*text += p_bracket;
}

void RONEmitter::_new_line() {
	*text += '\n';
	for (int i = 0; i < level; i++) {
		*text += "    ";
	}
}

bool RONEmitter::_write_value(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			*text += "None";
			return true;
		case Variant::BOOL:
			*text += bool(p_value) ? "true" : "false";
			return true;
		case Variant::INT:
			*text += String::num_int64(p_value);
			return true;
		case Variant::FLOAT: {
			const double number = p_value;
			*text += Math::is_nan(number) ? String("NaN") : DataMapper::number_to_text(number);
			return true;
		}
		case Variant::STRING:
		case Variant::STRING_NAME:
			return _write_string(p_value);
		case Variant::PACKED_BYTE_ARRAY:
			_write_bytes(p_value);
			return true;
		case Variant::ARRAY:
			return _write_list(p_value);
		case Variant::DICTIONARY:
			return _write_dictionary(p_value);
		default:
			return _fail(vformat("A value of type %s cannot be written as RON.", Variant::get_type_name(p_value.get_type())));
	}
}

bool RONEmitter::_write_list(const Array &p_list) {
	if (!_open('[')) {
		return false;
	}
	level++;
	for (int i = 0; i < p_list.size(); i++) {
		_new_line();
		if (!_write_value(p_list[i])) {
			return _fail_at_index(String(), i);
		}
		*text += ',';
	}
	level--;
	if (!p_list.is_empty()) {
		_new_line();
	}
	_close(']');
	return true;
}

bool RONEmitter::_write_map(const Dictionary &p_map) {
	if (!_open('{')) {
		return false;
	}
	level++;
	// Two different keys can have one text, such as 5 and {"$int": "5"}. One of them is a dictionary or a list then.
	bool has_long_key = false;
	for (const KeyValue<Variant, Variant> &entry : p_map) {
		has_long_key = has_long_key || entry.key.get_type() == Variant::DICTIONARY || entry.key.get_type() == Variant::ARRAY;
	}
	HashSet<String> written_keys;
	for (const KeyValue<Variant, Variant> &entry : p_map) {
		_new_line();
		const int64_t key_start = text->length();
		const int outer_key_depth = key_depth;
		if (key_depth < 0) {
			key_depth = depth - 1;
		}
		if (!_write_value(entry.key)) {
			message = "A key of this map is wrong: " + message;
			place = String();
			return false;
		}
		key_depth = outer_key_depth;
		const int64_t key_end = text->length();
		if (has_long_key) {
			const String key = text->substr(key_start, key_end - key_start);
			if (written_keys.has(key)) {
				return _fail(vformat("Two keys of this map are written as %s.", key.length() > 60 ? key.substr(0, 60) + "..." : key));
			}
			written_keys.insert(key);
		}
		*text += ": ";
		if (!_write_value(entry.value)) {
			if (entry.key.is_string() && _ron_is_plain_name(entry.key)) {
				return _fail_at(entry.key);
			}
			String key = text->substr(key_start, key_end - key_start).replace_char('\n', ' ');
			if (key.length() > 60) {
				key = key.substr(0, 60) + "...";
			}
			return _fail_at("[" + key + "]");
		}
		*text += ',';
	}
	level--;
	if (!p_map.is_empty()) {
		_new_line();
	}
	_close('}');
	return true;
}

bool RONEmitter::_write_dictionary(const Dictionary &p_dictionary) {
	String mark;
	const Variant *content = nullptr;
	for (const KeyValue<Variant, Variant> &entry : p_dictionary) {
		if (!RONMarks::is_mark(entry.key)) {
			continue;
		}
		if (content != nullptr) {
			return _fail(vformat("\"%s\" and \"%s\" cannot stand in one dictionary. A map that has them as keys goes into {\"$map\": {...}}.", mark, String(entry.key)));
		}
		mark = entry.key;
		content = &entry.value;
	}
	if (content == nullptr) {
		return _write_map(p_dictionary);
	}
	if (mark == RONMarks::STRUCT) {
		return _write_struct(*content, p_dictionary);
	}

	// Every other mark allows only the key that belongs to it.
	const char *partner_name = mark == RONMarks::TUPLE ? RONMarks::VALUES : (mark == RONMarks::RANGE ? RONMarks::INCLUSIVE : nullptr);
	const Variant *partner = nullptr;
	for (const KeyValue<Variant, Variant> &entry : p_dictionary) {
		if (RONMarks::is_mark(entry.key)) {
			continue;
		}
		if (partner_name != nullptr && _ron_is_key(entry.key, partner_name)) {
			partner = &entry.value;
			continue;
		}
		const String key = entry.key.stringify();
		return _fail(partner_name != nullptr ? vformat("\"%s\" takes only the key \"%s\" beside it, not \"%s\".", mark, partner_name, key) : vformat("\"%s\" takes no other key beside it, here is \"%s\".", mark, key));
	}
	if (mark == RONMarks::TUPLE) {
		return _write_tuple(*content, partner);
	}
	if (mark == RONMarks::UNIT) {
		return _write_unit(*content);
	}
	if (mark == RONMarks::SOME) {
		return _write_some(*content);
	}
	if (mark == RONMarks::CHARACTER) {
		return _write_character(*content);
	}
	if (mark == RONMarks::RANGE) {
		return _write_range(*content, partner);
	}
	if (mark == RONMarks::BIG_INT) {
		return _write_big_int(*content);
	}
	// A real map: its own keys are no marks.
	if (content->get_type() != Variant::DICTIONARY) {
		return _fail("\"$map\" needs a dictionary.");
	}
	return _write_map(*content) || _fail_at(RONMarks::MAP);
}

bool RONEmitter::_write_struct(const Variant &p_name, const Dictionary &p_fields) {
	if (!p_name.is_string()) {
		return _fail("\"$struct\" needs its name as a text, \"\" for none.");
	}
	const String name = p_name;
	if (!name.is_empty() && !_write_name(name, true)) {
		return false;
	}
	if (!_open('(')) {
		return false;
	}
	level++;
	for (const KeyValue<Variant, Variant> &entry : p_fields) {
		if (RONMarks::is_mark(entry.key)) {
			continue; // Only $struct, another one was refused before.
		}
		if (!entry.key.is_string()) {
			return _fail(vformat("A field needs a name, %s is none. Keys of other types need a map, a dictionary without \"$struct\".", entry.key.stringify()));
		}
		_new_line();
		const String field = entry.key;
		if (!_write_name(field)) {
			return false;
		}
		*text += ": ";
		if (!_write_value(entry.value)) {
			return _fail_at(field);
		}
		*text += ',';
	}
	level--;
	if (p_fields.size() > 1) {
		_new_line();
	}
	_close(')');
	return true;
}

bool RONEmitter::_write_tuple(const Variant &p_name, const Variant *p_values) {
	if (!p_name.is_string()) {
		return _fail("\"$tuple\" needs its name as a text, \"\" for none.");
	}
	if (p_values == nullptr || p_values->get_type() != Variant::ARRAY) {
		return _fail("\"$tuple\" needs \"values\" with a list.");
	}
	const String name = p_name;
	const Array values = *p_values;
	// With one value `Some` would be the optional value.
	if (!name.is_empty() && !_write_name(name, values.size() != 1)) {
		return false;
	}
	if (!_open('(')) {
		return false;
	}
	for (int i = 0; i < values.size(); i++) {
		if (i > 0) {
			*text += ", ";
		}
		if (!_write_value(values[i])) {
			return _fail_at_index(RONMarks::VALUES, i);
		}
	}
	_close(')');
	return true;
}

bool RONEmitter::_write_unit(const Variant &p_name) {
	if (!p_name.is_string()) {
		return _fail("\"$unit\" needs its name as a text, \"\" for ().");
	}
	const String name = p_name;
	if (name.is_empty()) {
		*text += "()";
		return true;
	}
	return _write_name(name);
}

bool RONEmitter::_write_some(const Variant &p_value) {
	*text += "Some";
	if (!_open('(')) {
		return false;
	}
	if (!_write_value(p_value)) {
		return _fail_at(RONMarks::SOME);
	}
	_close(')');
	return true;
}

bool RONEmitter::_write_character(const Variant &p_character) {
	const String character = p_character.is_string() ? String(p_character) : String();
	if (character.length() != 1 || !_ron_is_character(character[0])) {
		return _fail("\"$char\" needs a text with exactly one character.");
	}
	const String escaped = _ron_escape(character[0], '\'');
	*text += "'" + (escaped.is_empty() ? character : escaped) + "'";
	return true;
}

bool RONEmitter::_write_range(const Variant &p_ends, const Variant *p_inclusive) {
	if (p_inclusive == nullptr || p_inclusive->get_type() != Variant::BOOL) {
		return _fail("\"$range\" needs \"inclusive\" with true or false.");
	}
	const Array ends = p_ends.get_type() == Variant::ARRAY ? Array(p_ends) : Array();
	if (ends.size() != 2) {
		return _fail("\"$range\" needs a list with two numbers, null for an open end.");
	}
	const bool inclusive = *p_inclusive;
	if (inclusive && ends[1].get_type() == Variant::NIL) {
		return _fail("\"$range\" with \"inclusive\" needs a number at its end.");
	}
	for (int i = 0; i < 2; i++) {
		const Variant &end = ends[i];
		const Variant::Type type = end.get_type();
		if (type == Variant::DICTIONARY && Dictionary(end).has(RONMarks::BIG_INT)) {
			if (!_write_value(end)) {
				return _fail_at_index(RONMarks::RANGE, i);
			}
		} else if (type == Variant::INT || type == Variant::FLOAT) {
			_write_value(end);
		} else if (type != Variant::NIL) {
			return _fail("\"$range\" takes only numbers and null.");
		}
		if (i == 0) {
			*text += inclusive ? "..=" : "..";
		}
	}
	return true;
}

bool RONEmitter::_write_big_int(const Variant &p_digits) {
	const String number = p_digits.is_string() ? String(p_digits) : String();
	const bool negative = number.begins_with("-");
	const String digits = negative ? number.substr(1) : number;
	bool valid = !digits.is_empty();
	for (int i = 0; i < digits.length() && valid; i++) {
		valid = is_digit(digits[i]);
	}
	if (!valid) {
		return _fail("\"$int\" needs a whole number as a text with its digits, such as \"18446744073709551615\".");
	}
	// Above 128 bits too: the reader keeps every digit of such a number, and Rust reads it as a float.
	*text += number;
	return true;
}

bool RONEmitter::_write_name(const String &p_name, bool p_is_unwrapped_some) {
	// With this extension `Some(hp: 12)` stands for `Some((hp: 12))`: here the word itself is meant, not a name.
	const bool is_word = p_is_unwrapped_some && (extensions & RONMarks::UNWRAP_VARIANT_NEWTYPES) != 0 && p_name == "Some";
	if (!_ron_is_raw_name(p_name)) {
		return _fail(vformat("\"%s\" is no name in RON: it takes letters, digits, _, ., + and -.", p_name));
	}
	if (!_ron_is_plain_name(p_name) || (_ron_is_reserved_name(p_name) && !is_word)) {
		*text += "r#";
	}
	*text += p_name;
	return true;
}

bool RONEmitter::_write_string(const String &p_string) {
	*text += '"';
	int start = 0; // Of the part that needs no change.
	for (int i = 0; i < p_string.length(); i++) {
		const char32_t c = p_string[i];
		if (c >= ' ' && c < 0x7F && c != '"' && c != '\\') {
			continue;
		}
		if (!_ron_is_character(c)) {
			return _fail(vformat("The text holds the code %x, which is no character.", int64_t(c)));
		}
		const String escaped = _ron_escape(c, '"');
		if (!escaped.is_empty()) {
			*text += p_string.substr(start, i - start);
			*text += escaped;
			start = i + 1;
		}
	}
	*text += start == 0 ? p_string : p_string.substr(start);
	*text += '"';
	return true;
}

void RONEmitter::_write_bytes(const PackedByteArray &p_bytes) {
	*text += "b\"";
	const uint8_t *bytes = p_bytes.ptr();
	for (int64_t i = 0; i < p_bytes.size(); i++) {
		const uint8_t byte = bytes[i];
		if (byte == '"' || byte == '\\') {
			*text += '\\';
			*text += char32_t(byte);
		} else if (byte >= ' ' && byte < 0x7F) {
			*text += char32_t(byte);
		} else if (byte == '\n') {
			*text += "\\n";
		} else if (byte == '\r') {
			*text += "\\r";
		} else if (byte == '\t') {
			*text += "\\t";
		} else {
			*text += "\\x";
			*text += char32_t(hex_char_table_lower[byte >> 4]);
			*text += char32_t(hex_char_table_lower[byte & 15]);
		}
	}
	*text += '"';
}
