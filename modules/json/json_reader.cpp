/**************************************************************************/
/*  json_reader.cpp                                                       */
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

#include "json_reader.h"

#include "core/io/file_access.h"
#include "core/io/file_access_memory.h"
#include "core/object/class_db.h"

bool JSONReader::_fail(Error p_error, const String &p_message) {
	if (error == OK) {
		error = p_error;
		error_message = p_message;
		error_line = window.line;
		error_column = column;
		error_variable = current_key ? *current_key : String();
	}
	eof = true;
	pending_value = false;
	window.close();
	return false;
}

void JSONReader::_warn(const String &p_message) {
	if (warned.has(p_message)) {
		return;
	}
	warned.insert(p_message);
	warnings.push_back(vformat("Line %d: %s", window.line, p_message));
}

bool JSONReader::_skip_space() {
	while (true) {
		const int c = _peek();
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
			_next();
		} else if (c == '/') {
			return _fail(ERR_PARSE_ERROR, "Comments are not part of JSON.");
		} else {
			return true;
		}
	}
}

bool JSONReader::_expect(char p_char) {
	if (!_skip_space()) {
		return false;
	}
	const int c = _peek();
	if (c != p_char) {
		return _fail(ERR_PARSE_ERROR, c < 0 ? vformat("Unexpected end of the file, expected '%c'.", p_char) : vformat("Expected '%c'.", p_char));
	}
	_next();
	return true;
}

bool JSONReader::_check_size() {
	if (window.get_position() - record_start > MAX_RECORD_SIZE) {
		return _fail(ERR_OUT_OF_MEMORY, "A record is larger than 16 MiB.");
	}
	return true;
}

bool JSONReader::_parse_literal(const char *p_word, const Variant &p_value, Variant &r_value) {
	for (const char *c = p_word; *c; c++) {
		if (_peek() != *c) {
			return _fail(ERR_PARSE_ERROR, vformat("Unexpected text, expected '%s'.", p_word));
		}
		_next();
	}
	r_value = p_value;
	return true;
}

// A string without escapes and control characters that lies in the chunk with both quotes: its bytes, taken from the window.
// Takes nothing otherwise, the general path reads it (and reports what is wrong with it).
bool JSONReader::_take_plain_string(const uint8_t *&r_bytes, int &r_length) {
	if (_peek() != '"') {
		return false;
	}
	const uint8_t *base = window.chunk.ptr() + window.chunk_position;
	const int available = window.chunk_length - window.chunk_position;
	int i = 1;
	int continuation = 0;
	while (i < available) {
		const uint8_t c = base[i];
		if (c == '"') {
			break;
		}
		if (c < 0x20 || c == '\\') {
			return false;
		}
		continuation += (c & 0xC0) == 0x80;
		i++;
	}
	if (i >= available) {
		return false;
	}
	r_bytes = base + 1;
	r_length = i - 1;
	window.chunk_position += i + 1;
	column += i + 1 - continuation;
	return true;
}

bool JSONReader::_parse_key(String &r_key) {
	const uint8_t *bytes = nullptr;
	int length = 0;
	if (!_take_plain_string(bytes, length)) {
		return _parse_string(r_key);
	}
	const uint32_t count = key_cache.size();
	for (uint32_t n = 0; n < count; n++) {
		uint32_t at = key_hint + n;
		if (at >= count) {
			at -= count;
		}
		const KeyEntry *entry = key_cache[at];
		if (entry->bytes.size() == uint32_t(length) && memcmp(entry->bytes.ptr(), bytes, length) == 0) {
			key_hint = at + 1;
			r_key = entry->key;
			return true;
		}
	}
	r_key = String::utf8((const char *)bytes, length);
	if (count < KEY_CACHE_SIZE && length <= 64) {
		KeyEntry *entry = memnew(KeyEntry);
		entry->key = r_key;
		entry->bytes.resize(length);
		memcpy(entry->bytes.ptr(), bytes, length);
		key_cache.push_back(entry);
	}
	return true;
}

// The entry of a key for a row: the cached one, a new cached one, or one that lives until the next row (the cache is full).
JSONReader::KeyEntry *JSONReader::_key_entry(const uint8_t *p_bytes, int p_length) {
	const uint32_t count = key_cache.size();
	for (uint32_t n = 0; n < count; n++) {
		uint32_t at = key_hint + n;
		if (at >= count) {
			at -= count;
		}
		KeyEntry *entry = key_cache[at];
		if (entry->bytes.size() == uint32_t(p_length) && memcmp(entry->bytes.ptr(), p_bytes, p_length) == 0) {
			key_hint = at + 1;
			if (entry->name.is_empty()) {
				entry->name = StringName(entry->key); // A key that _parse_key() cached.
			}
			return entry;
		}
	}
	for (KeyEntry *entry : row_keys) {
		if (entry->bytes.size() == uint32_t(p_length) && memcmp(entry->bytes.ptr(), p_bytes, p_length) == 0) {
			return entry;
		}
	}
	KeyEntry *entry = memnew(KeyEntry);
	entry->key = String::utf8((const char *)p_bytes, p_length);
	entry->name = StringName(entry->key);
	entry->bytes.resize(p_length);
	memcpy(entry->bytes.ptr(), p_bytes, p_length);
	if (count < KEY_CACHE_SIZE && p_length <= 64) {
		key_cache.push_back(entry);
	} else {
		row_keys.push_back(entry);
	}
	return entry;
}

void JSONReader::_clear_keys() {
	for (KeyEntry *entry : key_cache) {
		memdelete(entry);
	}
	for (KeyEntry *entry : row_keys) {
		memdelete(entry);
	}
	key_cache.clear();
	row_keys.clear();
	key_hint = 0;
}

bool JSONReader::_parse_string(String &r_string) {
	{
		const uint8_t *bytes = nullptr;
		int length = 0;
		if (_take_plain_string(bytes, length)) {
			r_string = String::utf8((const char *)bytes, length);
			return true;
		}
	}
	// The opening quote is at the window.
	_next();
	scratch.clear();
	while (true) {
		const int c = _next();
		if (c < 0) {
			return _fail(ERR_PARSE_ERROR, "Unexpected end of the file inside a string.");
		}
		if (c == '"') {
			break;
		}
		if (c < 0x20) {
			return _fail(ERR_PARSE_ERROR, "A control character inside a string must be escaped.");
		}
		if (c != '\\') {
			scratch.push_back(uint8_t(c));
			continue;
		}
		const int e = _next();
		switch (e) {
			case '"':
			case '\\':
			case '/':
				scratch.push_back(uint8_t(e));
				break;
			case 'b':
				scratch.push_back('\b');
				break;
			case 'f':
				scratch.push_back('\f');
				break;
			case 'n':
				scratch.push_back('\n');
				break;
			case 'r':
				scratch.push_back('\r');
				break;
			case 't':
				scratch.push_back('\t');
				break;
			case 'u': {
				uint32_t code = 0;
				for (int i = 0; i < 4; i++) {
					const int h = _next();
					int digit = -1;
					if (h >= '0' && h <= '9') {
						digit = h - '0';
					} else if (h >= 'a' && h <= 'f') {
						digit = h - 'a' + 10;
					} else if (h >= 'A' && h <= 'F') {
						digit = h - 'A' + 10;
					}
					if (digit < 0) {
						return _fail(ERR_PARSE_ERROR, "A \\u escape needs four hexadecimal digits.");
					}
					code = code * 16 + uint32_t(digit);
				}
				if (code >= 0xD800 && code <= 0xDBFF) {
					if (_next() != '\\' || _next() != 'u') {
						return _fail(ERR_PARSE_ERROR, "A high surrogate needs a low surrogate after it.");
					}
					uint32_t low = 0;
					for (int i = 0; i < 4; i++) {
						const int h = _next();
						int digit = -1;
						if (h >= '0' && h <= '9') {
							digit = h - '0';
						} else if (h >= 'a' && h <= 'f') {
							digit = h - 'a' + 10;
						} else if (h >= 'A' && h <= 'F') {
							digit = h - 'A' + 10;
						}
						if (digit < 0) {
							return _fail(ERR_PARSE_ERROR, "A \\u escape needs four hexadecimal digits.");
						}
						low = low * 16 + uint32_t(digit);
					}
					if (low < 0xDC00 || low > 0xDFFF) {
						return _fail(ERR_PARSE_ERROR, "A high surrogate needs a low surrogate after it.");
					}
					code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
				} else if (code >= 0xDC00 && code <= 0xDFFF) {
					return _fail(ERR_PARSE_ERROR, "A low surrogate has no high surrogate in front of it.");
				}
				if (code < 0x80) {
					scratch.push_back(uint8_t(code));
				} else if (code < 0x800) {
					scratch.push_back(uint8_t(0xC0 | (code >> 6)));
					scratch.push_back(uint8_t(0x80 | (code & 0x3F)));
				} else if (code < 0x10000) {
					scratch.push_back(uint8_t(0xE0 | (code >> 12)));
					scratch.push_back(uint8_t(0x80 | ((code >> 6) & 0x3F)));
					scratch.push_back(uint8_t(0x80 | (code & 0x3F)));
				} else {
					scratch.push_back(uint8_t(0xF0 | (code >> 18)));
					scratch.push_back(uint8_t(0x80 | ((code >> 12) & 0x3F)));
					scratch.push_back(uint8_t(0x80 | ((code >> 6) & 0x3F)));
					scratch.push_back(uint8_t(0x80 | (code & 0x3F)));
				}
			} break;
			default:
				return _fail(ERR_PARSE_ERROR, "Unknown escape sequence.");
		}
	}
	r_string = String::utf8((const char *)scratch.ptr(), scratch.size());
	return true;
}

// A number with a character after it, read from the bytes: an integer of up to 18 digits, or a decimal
// read by String::to_float() as before. False when the number is odd or the bytes end in it.
bool JSONReader::_scan_number(const uint8_t *p_bytes, int p_available, int &r_length, Variant &r_value) {
	const uint8_t *base = p_bytes;
	const int available = p_available;
	int i = 0;
	const bool negative = available > 0 && base[0] == '-';
	if (negative) {
		i++;
	}
	const int integer_start = i;
	while (i < available && base[i] >= '0' && base[i] <= '9') {
		i++;
	}
	const int integer_digits = i - integer_start;
	if (integer_digits == 0 || (base[integer_start] == '0' && integer_digits > 1)) {
		return false;
	}
	bool is_float = false;
	if (i < available && base[i] == '.') {
		is_float = true;
		i++;
		const int fraction_start = i;
		while (i < available && base[i] >= '0' && base[i] <= '9') {
			i++;
		}
		if (i == fraction_start) {
			return false;
		}
	}
	if (i < available && (base[i] == 'e' || base[i] == 'E')) {
		is_float = true;
		i++;
		if (i < available && (base[i] == '+' || base[i] == '-')) {
			i++;
		}
		const int exponent_start = i;
		while (i < available && base[i] >= '0' && base[i] <= '9') {
			i++;
		}
		if (i == exponent_start) {
			return false;
		}
	}
	if (i >= available) {
		return false;
	}
	if (is_float) {
		if (i >= 64) {
			return false;
		}
		char text[64];
		memcpy(text, base, i);
		text[i] = '\0';
		r_value = String::to_float(text);
	} else if (integer_digits <= 18) {
		int64_t value = 0;
		for (int d = integer_start; d < i; d++) {
			value = value * 10 + (base[d] - '0');
		}
		r_value = negative ? -value : value;
	} else {
		return false;
	}
	r_length = i;
	return true;
}

bool JSONReader::_parse_number_fast(Variant &r_value) {
	int length = 0;
	if (!_scan_number(window.chunk.ptr() + window.chunk_position, window.chunk_length - window.chunk_position, length, r_value)) {
		return false;
	}
	window.chunk_position += length;
	column += length;
	return true;
}

bool JSONReader::_parse_number(Variant &r_value) {
	if (_peek() >= 0 && _parse_number_fast(r_value)) {
		return true;
	}
	LocalVector<char> text;
	bool is_float = false;
	const auto digits = [&]() {
		int count = 0;
		while (_peek() >= '0' && _peek() <= '9') {
			text.push_back(char(_next()));
			count++;
		}
		return count;
	};
	if (_peek() == '-') {
		text.push_back(char(_next()));
	}
	if (_peek() == '0') {
		text.push_back(char(_next()));
		if (_peek() >= '0' && _peek() <= '9') {
			return _fail(ERR_PARSE_ERROR, "A number cannot have a leading zero.");
		}
	} else if (digits() == 0) {
		return _fail(ERR_PARSE_ERROR, "Unexpected character, expected a value.");
	}
	if (_peek() == '.') {
		is_float = true;
		text.push_back(char(_next()));
		if (digits() == 0) {
			return _fail(ERR_PARSE_ERROR, "A number needs digits after the point.");
		}
	}
	if (_peek() == 'e' || _peek() == 'E') {
		is_float = true;
		text.push_back(char(_next()));
		if (_peek() == '+' || _peek() == '-') {
			text.push_back(char(_next()));
		}
		if (digits() == 0) {
			return _fail(ERR_PARSE_ERROR, "A number needs digits in the exponent.");
		}
	}
	text.push_back('\0');
	if (!is_float) {
		const bool negative = text[0] == '-';
		uint64_t magnitude = 0;
		bool overflow = false;
		for (uint32_t i = negative ? 1 : 0; i + 1 < text.size(); i++) {
			const uint64_t digit = uint64_t(text[i] - '0');
			if (magnitude > (UINT64_MAX - digit) / 10) {
				overflow = true;
				break;
			}
			magnitude = magnitude * 10 + digit;
		}
		const uint64_t limit = negative ? uint64_t(INT64_MAX) + 1 : uint64_t(INT64_MAX);
		if (!overflow && magnitude <= limit) {
			r_value = negative ? int64_t(0 - magnitude) : int64_t(magnitude);
			return true;
		}
		_warn(vformat("The integer at \"%s\" is outside int64 and is read as float.", current_key ? *current_key : String()));
	}
	r_value = String(text.ptr()).to_float();
	return true;
}

bool JSONReader::_parse_value(Variant &r_value, int p_depth) {
	if (!_skip_space()) {
		return false;
	}
	if (p_depth > MAX_DEPTH) {
		return _fail(ERR_PARSE_ERROR, "The nesting is deeper than 512 levels.");
	}
	const int c = _peek();
	switch (c) {
		case -1:
			return _fail(ERR_PARSE_ERROR, "Unexpected end of the file, expected a value.");
		case '{': {
			_next();
			Dictionary dictionary;
			bool first = true;
			while (true) {
				if (!_skip_space()) {
					return false;
				}
				if (_peek() == '}') {
					if (!first) {
						return _fail(ERR_PARSE_ERROR, "A trailing comma is not allowed.");
					}
					_next();
					break;
				}
				if (_peek() != '"') {
					return _fail(ERR_PARSE_ERROR, "Expected a key in double quotes.");
				}
				String key;
				if (!_parse_key(key) || !_expect(':')) {
					return false;
				}
				const String *saved_key = current_key;
				current_key = &key;
				Variant value;
				if (!_parse_value(value, p_depth + 1)) {
					return false;
				}
				current_key = saved_key;
				const int before = dictionary.size();
				Variant &slot = dictionary[key];
				if (dictionary.size() == before) {
					_warn(vformat("The key \"%s\" is twice in one object, the last one wins.", key));
				}
				slot = value;
				first = false;
				if (!_check_size() || !_skip_space()) {
					return false;
				}
				const int d = _next();
				if (d == '}') {
					break;
				}
				if (d != ',') {
					return _fail(ERR_PARSE_ERROR, "Expected ',' or '}'.");
				}
			}
			r_value = dictionary;
			return true;
		}
		case '[': {
			_next();
			Array array;
			bool first = true;
			while (true) {
				if (!_skip_space()) {
					return false;
				}
				if (_peek() == ']') {
					if (!first) {
						return _fail(ERR_PARSE_ERROR, "A trailing comma is not allowed.");
					}
					_next();
					break;
				}
				Variant value;
				if (!_parse_value(value, p_depth + 1)) {
					return false;
				}
				array.push_back(value);
				first = false;
				if (!_check_size() || !_skip_space()) {
					return false;
				}
				const int d = _next();
				if (d == ']') {
					break;
				}
				if (d != ',') {
					return _fail(ERR_PARSE_ERROR, "Expected ',' or ']'.");
				}
			}
			r_value = array;
			return true;
		}
		case '"': {
			String text;
			if (!_parse_string(text)) {
				return false;
			}
			r_value = text;
			return true;
		}
		case 't':
			return _parse_literal("true", true, r_value);
		case 'f':
			return _parse_literal("false", false, r_value);
		case 'n':
			return _parse_literal("null", Variant(), r_value);
		default:
			return _parse_number(r_value);
	}
}

bool JSONReader::_scan_raw_string(JSONByteSink *p_sink) {
	bool escaped = false;
	while (true) {
		const int c = _next();
		if (c < 0) {
			return _fail(ERR_PARSE_ERROR, "Unexpected end of the file inside a string.");
		}
		if (p_sink) {
			const uint8_t byte = uint8_t(c);
			p_sink->put(&byte, 1);
		}
		if (escaped) {
			escaped = false;
		} else if (c == '\\') {
			escaped = true;
		} else if (c == '"') {
			return true;
		}
	}
}

bool JSONReader::_scan_raw(JSONByteSink *p_sink) {
	if (!_skip_space()) {
		return false;
	}
	const int first = _peek();
	if (first < 0) {
		return _fail(ERR_PARSE_ERROR, "Unexpected end of the file, expected a value.");
	}
	const auto put = [&](int c) {
		if (p_sink) {
			const uint8_t byte = uint8_t(c);
			p_sink->put(&byte, 1);
		}
	};
	if (first == '"') {
		put(_next());
		return _scan_raw_string(p_sink);
	}
	if (first == '{' || first == '[') {
		int depth = 0;
		while (true) {
			const int c = _peek();
			if (c < 0) {
				return _fail(ERR_PARSE_ERROR, "Unexpected end of the file inside a value.");
			}
			if (c == '/') {
				return _fail(ERR_PARSE_ERROR, "Comments are not part of JSON.");
			}
			_next();
			put(c);
			if (c == '"') {
				if (!_scan_raw_string(p_sink)) {
					return false;
				}
			} else if (c == '{' || c == '[') {
				depth++;
			} else if (c == '}' || c == ']') {
				depth--;
				if (depth == 0) {
					return true;
				}
			}
		}
	}
	while (true) {
		const int c = _peek();
		if (c < 0 || c == ',' || c == '}' || c == ']' || c == ' ' || c == '\t' || c == '\r' || c == '\n') {
			return true;
		}
		put(_next());
	}
}

int JSONReader::_next_entry(String &r_key) {
	if (!_skip_space()) {
		return -1;
	}
	if (!entries_first) {
		const int c = _peek();
		if (c == '}') {
			_next();
			return 0;
		}
		if (c != ',') {
			_fail(ERR_PARSE_ERROR, "Expected ',' or '}'.");
			return -1;
		}
		_next();
		if (!_skip_space()) {
			return -1;
		}
		if (_peek() == '}') {
			_fail(ERR_PARSE_ERROR, "A trailing comma is not allowed.");
			return -1;
		}
	} else if (_peek() == '}') {
		_next();
		return 0;
	}
	entries_first = false;
	if (_peek() != '"') {
		_fail(ERR_PARSE_ERROR, "Expected a key in double quotes.");
		return -1;
	}
	if (!_parse_string(r_key) || !_expect(':')) {
		return -1;
	}
	return 1;
}

void JSONReader::_finish() {
	eof = true;
	pending_value = false;
	if (error == OK && !named && (mode == MODE_LIST || mode == MODE_VALUE) && _skip_space() && _peek() >= 0) {
		_fail(ERR_PARSE_ERROR, "Unexpected content after the end of the list.");
	}
	window.close();
}

bool JSONReader::_advance_list(bool p_first) {
	if (!_skip_space()) {
		return false;
	}
	int c = _peek();
	if (!p_first) {
		if (c == ']') {
			_next();
			_finish();
			return error == OK;
		}
		if (c != ',') {
			return _fail(ERR_PARSE_ERROR, c < 0 ? "Unexpected end of the file inside a list." : "Expected ',' or ']'.");
		}
		_next();
		if (!_skip_space()) {
			return false;
		}
		if (_peek() == ']') {
			return _fail(ERR_PARSE_ERROR, "A trailing comma is not allowed.");
		}
		c = _peek();
	} else if (c == ']') {
		_next();
		_finish();
		return error == OK;
	}
	if (c < 0) {
		return _fail(ERR_PARSE_ERROR, "Unexpected end of the file inside a list.");
	}
	return true;
}

bool JSONReader::_start() {
	if (!_skip_space()) {
		return false;
	}
	const int c = _peek();
	if (c < 0) {
		return _fail(ERR_PARSE_ERROR, "The file is empty.");
	}
	const String entry_name = options->get_entry_name();
	named = !entry_name.is_empty();
	if (!named) {
		if (c == '[') {
			_next();
			mode = MODE_LIST;
			return _advance_list(true);
		}
		mode = MODE_VALUE;
		pending_value = true;
		return true;
	}
	if (c != '{') {
		return _fail(ERR_DOES_NOT_EXIST, vformat("The top of the file is no object, it has no entry \"%s\".", entry_name));
	}
	_next();
	String key;
	while (true) {
		const int state = _next_entry(key);
		if (state < 0) {
			return false;
		}
		if (state == 0) {
			return _fail(ERR_DOES_NOT_EXIST, vformat("The file has no entry \"%s\".", entry_name));
		}
		if (key != entry_name) {
			if (!_scan_raw(nullptr)) {
				return false;
			}
			continue;
		}
		if (!_skip_space()) {
			return false;
		}
		if (_peek() == '[') {
			_next();
			mode = MODE_LIST;
			return _advance_list(true);
		}
		mode = MODE_VALUE;
		pending_value = true;
		return true;
	}
}

Error JSONReader::_open(const String &p_path, const String *p_text, const Ref<JSONOptions> &p_options) {
	options = JSONOptions::resolve(p_options);
	path = p_path;
	Ref<FileAccess> file;
	if (p_text) {
		text_buffer = p_text->utf8();
		Ref<FileAccessMemory> memory;
		memory.instantiate();
		memory->open_custom((const uint8_t *)text_buffer.get_data(), text_buffer.length());
		file = memory;
	} else {
		Error open_error = OK;
		file = FileAccess::open(p_path, FileAccess::READ, &open_error);
		if (file.is_null()) {
			error = open_error == OK ? ERR_CANT_OPEN : open_error;
			error_message = vformat("Cannot open \"%s\".", p_path);
			eof = true;
			return error;
		}
	}
	byte_size = int64_t(file->get_length());
	window.open(file);
	opened = true;
	_start();
	return error;
}

Ref<JSONReader> JSONReader::open(const String &p_path, const Ref<JSONOptions> &p_options) {
	Ref<JSONReader> reader;
	reader.instantiate();
	reader->_open(p_path, nullptr, p_options);
	return reader;
}

Ref<JSONReader> JSONReader::open_text(const String &p_text, const Ref<JSONOptions> &p_options) {
	Ref<JSONReader> reader;
	reader.instantiate();
	reader->_open(String(), &p_text, p_options);
	return reader;
}

Ref<JSONReader> JSONReader::open_entries(const String &p_path) {
	Ref<JSONReader> reader;
	reader.instantiate();
	reader->options = JSONOptions::get_default();
	reader->path = p_path;
	Error open_error = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ, &open_error);
	if (file.is_null()) {
		reader->error = open_error == OK ? ERR_CANT_OPEN : open_error;
		reader->error_message = vformat("Cannot open \"%s\".", p_path);
		reader->eof = true;
		return reader;
	}
	reader->window.open(file);
	reader->opened = true;
	reader->mode = MODE_ENTRIES;
	reader->_expect('{');
	return reader;
}

Variant JSONReader::read_record() {
	if (!opened || eof || error != OK) {
		return Variant();
	}
	record_start = window.get_position();
	Variant value;
	if (mode == MODE_VALUE) {
		if (!pending_value) {
			return Variant();
		}
		pending_value = false;
		if (!_parse_value(value, 0)) {
			return Variant();
		}
		_finish();
		return error == OK ? value : Variant();
	}
	if (mode != MODE_LIST) {
		return Variant();
	}
	if (!_parse_value(value, 0)) {
		return Variant();
	}
	// The end or an error behind the record shows in is_eof() and get_result(); the record itself was read.
	_advance_list(false);
	return value;
}

// An entry with a plain value (a text without escapes, a number, true, false, null) that lies in the chunk with the `,` or
// `}` after it: returns that character. Takes nothing and returns 0 otherwise, the general path reads the entry then (and
// reports what is wrong with it).
int JSONReader::_take_plain_entry(LocalVector<RowEntry> &r_entries, LocalVector<char> &r_texts) {
	const uint8_t *start = window.chunk.ptr() + window.chunk_position;
	const uint8_t *end = window.chunk.ptr() + window.chunk_length;
	const uint8_t *at = start;
	const uint8_t *line_start = start;
	int lines = 0;
	int continuation = 0; // Bytes of the last line that are no character of their own.
	const auto skip_space = [&]() {
		while (at < end && (*at == ' ' || *at == '\t' || *at == '\r' || *at == '\n')) {
			if (*at++ == '\n') {
				lines++;
				line_start = at;
				continuation = 0;
			}
		}
		return at < end;
	};
	// From the opening quote to behind the closing one.
	const auto take_text = [&](const uint8_t *&r_bytes, int &r_length) {
		r_bytes = ++at;
		while (at < end && *at != '"') {
			if (*at < 0x20 || *at == '\\') {
				return false;
			}
			continuation += (*at & 0xC0) == 0x80;
			at++;
		}
		r_length = int(at - r_bytes);
		return at++ < end;
	};
	const auto take_word = [&](const char *p_word, int p_length) {
		if (end - at < p_length || memcmp(at, p_word, p_length) != 0) {
			return false;
		}
		at += p_length;
		return true;
	};

	const uint8_t *key = nullptr;
	int key_length = 0;
	if (!skip_space() || *at != '"' || !take_text(key, key_length) || !skip_space() || *at != ':') {
		return 0;
	}
	at++;
	if (!skip_space()) {
		return 0;
	}
	RowEntry row_entry;
	const uint8_t *text = nullptr;
	int length = 0;
	switch (*at) {
		case '"':
			if (!take_text(text, length)) {
				return 0;
			}
			row_entry.is_text = true;
			break;
		case 't':
			if (!take_word("true", 4)) {
				return 0;
			}
			row_entry.value = true;
			break;
		case 'f':
			if (!take_word("false", 5)) {
				return 0;
			}
			row_entry.value = false;
			break;
		case 'n':
			if (!take_word("null", 4)) {
				return 0;
			}
			break;
		default:
			if (!_scan_number(at, int(end - at), length, row_entry.value)) {
				return 0;
			}
			at += length;
			break;
	}
	if (window.get_position() + (at - start) - record_start > MAX_RECORD_SIZE || !skip_space() || (*at != ',' && *at != '}')) {
		return 0;
	}
	const int delimiter = *at++;
	KeyEntry *entry = _key_entry(key, key_length);
	if (entry->stamp == row_stamp) {
		return 0; // Twice in the object: with a warning.
	}
	entry->stamp = row_stamp;
	entry->index = r_entries.size();
	row_entry.name = &entry->name;
	row_entry.column = &entry->column;
	if (row_entry.is_text) {
		row_entry.text_start = r_texts.size();
		row_entry.text_length = length;
		if (length > 0) {
			r_texts.resize(row_entry.text_start + length);
			memcpy(r_texts.ptr() + row_entry.text_start, text, length);
		}
	}
	r_entries.push_back(std::move(row_entry));
	window.chunk_position += int(at - start);
	window.line += lines;
	column = (lines > 0 ? 1 : column) + int(at - line_start) - continuation;
	return delimiter;
}

// The object of a record into entries, with the checks and messages of the object case of _parse_value().
bool JSONReader::_parse_row_object(LocalVector<RowEntry> &r_entries, LocalVector<char> *r_texts) {
	_next(); // The `{`.
	bool first = true;
	while (true) {
		if (r_texts) {
			const int delimiter = _take_plain_entry(r_entries, *r_texts);
			if (delimiter == '}') {
				return true;
			}
			if (delimiter == ',') {
				first = false;
				continue;
			}
		}
		if (!_skip_space()) {
			return false;
		}
		if (_peek() == '}') {
			if (!first) {
				return _fail(ERR_PARSE_ERROR, "A trailing comma is not allowed.");
			}
			_next();
			return true;
		}
		if (_peek() != '"') {
			return _fail(ERR_PARSE_ERROR, "Expected a key in double quotes.");
		}
		String general_key;
		const uint8_t *bytes = nullptr;
		int length = 0;
		CharString general_bytes;
		if (!_take_plain_string(bytes, length)) {
			if (!_parse_string(general_key)) {
				return false;
			}
			general_bytes = general_key.utf8();
			bytes = (const uint8_t *)general_bytes.get_data();
			length = general_bytes.length();
		}
		KeyEntry *entry = _key_entry(bytes, length);
		if (!_expect(':')) {
			return false;
		}
		const String *saved_key = current_key;
		current_key = &entry->key;
		Variant value;
		if (!_parse_value(value, 1)) {
			return false;
		}
		current_key = saved_key;
		if (entry->stamp == row_stamp) {
			_warn(vformat("The key \"%s\" is twice in one object, the last one wins.", entry->key));
			r_entries[entry->index].value = value;
			r_entries[entry->index].is_text = false;
		} else {
			entry->stamp = row_stamp;
			entry->index = r_entries.size();
			RowEntry row_entry;
			row_entry.name = &entry->name;
			row_entry.column = &entry->column;
			row_entry.value = value;
			r_entries.push_back(row_entry);
		}
		first = false;
		if (!_check_size() || !_skip_space()) {
			return false;
		}
		const int d = _next();
		if (d == '}') {
			return true;
		}
		if (d != ',') {
			return _fail(ERR_PARSE_ERROR, "Expected ',' or '}'.");
		}
	}
}

int JSONReader::read_row_entries(LocalVector<RowEntry> &r_entries, Variant &r_other, LocalVector<char> *r_texts) {
	r_entries.clear();
	if (r_texts) {
		r_texts->clear();
	}
	r_other = Variant();
	if (!opened || eof || error != OK || mode != MODE_LIST) {
		return 0;
	}
	for (KeyEntry *entry : row_keys) {
		memdelete(entry);
	}
	row_keys.clear();
	row_stamp++;
	record_start = window.get_position();
	if (!_skip_space()) {
		return 0;
	}
	if (_peek() == '{') {
		if (!_parse_row_object(r_entries, r_texts)) {
			return 0;
		}
		_advance_list(false);
		return 1;
	}
	Variant value;
	if (!_parse_value(value, 0)) {
		return 0;
	}
	_advance_list(false);
	r_other = value;
	return 2;
}

bool JSONReader::skip_record() {
	if (!opened || eof || error != OK || mode != MODE_LIST) {
		return false;
	}
	record_start = window.get_position();
	if (!_scan_raw(nullptr)) {
		return false;
	}
	_advance_list(false);
	return error == OK;
}

Array JSONReader::read_records(int p_count) {
	Array records;
	for (int i = 0; i < p_count && !eof; i++) {
		const Variant record = read_record();
		if (error != OK) {
			break;
		}
		records.push_back(record);
	}
	return records;
}

bool JSONReader::read_document(Variant &r_value) {
	if (error != OK) {
		return false;
	}
	if (mode == MODE_VALUE) {
		r_value = read_record();
		return error == OK;
	}
	Array records;
	while (!eof) {
		const Variant record = read_record();
		if (error != OK) {
			return false;
		}
		records.push_back(record);
	}
	r_value = records;
	return error == OK;
}

Ref<DataResult> JSONReader::get_result() const {
	return DataResult::create(Variant(), error, error_message, error_line, error_column, error_variable, warnings);
}

void JSONReader::close() {
	_clear_keys();
	window.close();
	opened = false;
	eof = true;
	pending_value = false;
}

void JSONReader::_bind_methods() {
	ClassDB::bind_static_method("JSONReader", D_METHOD("open", "path", "options"), &JSONReader::open, DEFVAL(Ref<JSONOptions>()));
	ClassDB::bind_method(D_METHOD("is_open"), &JSONReader::is_open);
	ClassDB::bind_method(D_METHOD("read_record"), &JSONReader::read_record);
	ClassDB::bind_method(D_METHOD("read_records", "count"), &JSONReader::read_records);
	ClassDB::bind_method(D_METHOD("is_eof"), &JSONReader::is_eof);
	ClassDB::bind_method(D_METHOD("get_line"), &JSONReader::get_line);
	ClassDB::bind_method(D_METHOD("get_result"), &JSONReader::get_result);
	ClassDB::bind_method(D_METHOD("close"), &JSONReader::close);
}
