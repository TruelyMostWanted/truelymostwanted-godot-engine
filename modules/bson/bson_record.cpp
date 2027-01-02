/**************************************************************************/
/*  bson_record.cpp                                                       */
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

#include "bson_record.h"

#include "bson_decimal.h"

#include "core/crypto/crypto_core.h"
#include "core/io/marshalls.h"
#include "core/math/date_time.h"
#include "core/variant/array.h"

enum BSONType : uint8_t {
	BSON_TYPE_DOUBLE = 0x01,
	BSON_TYPE_TEXT = 0x02,
	BSON_TYPE_DOCUMENT = 0x03,
	BSON_TYPE_ARRAY = 0x04,
	BSON_TYPE_BINARY = 0x05,
	BSON_TYPE_UNDEFINED = 0x06,
	BSON_TYPE_ID = 0x07,
	BSON_TYPE_BOOL = 0x08,
	BSON_TYPE_DATE = 0x09,
	BSON_TYPE_NULL = 0x0A,
	BSON_TYPE_EXPRESSION = 0x0B,
	BSON_TYPE_POINTER = 0x0C,
	BSON_TYPE_CODE = 0x0D,
	BSON_TYPE_SYMBOL = 0x0E,
	BSON_TYPE_CODE_WITH_SCOPE = 0x0F,
	BSON_TYPE_INT32 = 0x10,
	BSON_TYPE_TIMESTAMP = 0x11,
	BSON_TYPE_INT64 = 0x12,
	BSON_TYPE_DECIMAL = 0x13,
	BSON_TYPE_MAX_KEY = 0x7F,
	BSON_TYPE_MIN_KEY = 0xFF,
};

// Where a value stands, from the inside out. Its text is only made for an error or a warning.
struct BSONPlace {
	const BSONPlace *parent = nullptr;
	const String *name = nullptr; // Null: an element of an array.
	int64_t index = 0;

	static String get_text(const BSONPlace *p_place) {
		constexpr int MAX_NAME = 80;
		constexpr int MAX_TEXT = 200;
		String text;
		for (const BSONPlace *place = p_place; place != nullptr; place = place->parent) {
			String part;
			if (place->name == nullptr) {
				part = "[" + itos(place->index) + "]";
			} else {
				part = place->name->length() > MAX_NAME ? place->name->left(MAX_NAME) + "..." : *place->name;
				if (place->parent != nullptr) {
					part = "." + part;
				}
			}
			text = part + text;
			if (text.length() > MAX_TEXT && place->parent != nullptr) {
				return "..." + text; // The inner end is the one that helps.
			}
		}
		return text;
	}
};

// `p_byte` counts from the start of the record, -1 while writing.
static Error _bson_fail(BSONRecord::Report &r_report, Error p_error, const BSONPlace *p_place, int64_t p_byte, const String &p_message) {
	r_report.error = p_error;
	r_report.field = BSONPlace::get_text(p_place);
	r_report.message = "Record " + itos(r_report.record);
	if (p_byte >= 0) {
		r_report.message += ", byte " + itos(r_report.offset + p_byte);
	}
	if (p_place != nullptr) {
		r_report.message += ", field \"" + r_report.field + "\"";
	}
	r_report.message += ": " + p_message;
	return p_error;
}

PackedStringArray BSONRecord::Report::get_warnings() const {
	PackedStringArray warnings;
	for (const String &place : double_fields) {
		warnings.push_back(place + " stands twice, the last one counts");
	}
	if (double_field_count > double_fields.size()) {
		warnings.push_back(vformat("%d more", double_field_count - double_fields.size()));
	}
	return warnings;
}

// ---- Marks ----

// A type Godot does not have is a Dictionary with one of these keys, named as in MongoDB Extended JSON 2. `$document` is ours:
// it holds a plain record that has one of these keys as a field.
struct BSONMark {
	const char *name;
	uint8_t type;
	const char *needs;
};

static constexpr BSONMark BSON_MARKS[] = {
	{ "$oid", BSON_TYPE_ID, "a text with 24 hexadecimal digits" },
	{ "$numberDecimal", BSON_TYPE_DECIMAL, "a number as text, with at most 34 digits" },
	{ "$timestamp", BSON_TYPE_TIMESTAMP, "a Dictionary with \"t\" and \"i\", whole numbers from 0 to 4294967295" },
	{ "$regularExpression", BSON_TYPE_EXPRESSION, "a Dictionary with the texts \"pattern\" and \"options\"" },
	{ "$binary", BSON_TYPE_BINARY, "a Dictionary with \"base64\" and \"subType\", a text with two hexadecimal digits" },
	{ "$date", BSON_TYPE_DATE, "a Dictionary with \"$numberLong\", a whole number as text" },
	{ "$code", BSON_TYPE_CODE, "a text, and a \"$scope\" has to be a record" },
	{ "$symbol", BSON_TYPE_SYMBOL, "a text" },
	{ "$dbPointer", BSON_TYPE_POINTER, "a Dictionary with the text \"$ref\" and an ObjectId \"$id\"" },
	{ "$undefined", BSON_TYPE_UNDEFINED, "true" },
	{ "$minKey", BSON_TYPE_MIN_KEY, "the number 1" },
	{ "$maxKey", BSON_TYPE_MAX_KEY, "the number 1" },
	{ "$document", BSON_TYPE_DOCUMENT, "a record" },
};

static const BSONMark *_bson_find_mark(const Dictionary &p_fields) {
	for (const KeyValue<Variant, Variant> &entry : p_fields) {
		if (entry.key.get_type() != Variant::STRING && entry.key.get_type() != Variant::STRING_NAME) {
			continue;
		}
		const String name = entry.key;
		if (!name.begins_with("$")) {
			continue;
		}
		for (const BSONMark &mark : BSON_MARKS) {
			if (name == mark.name) {
				return &mark;
			}
		}
	}
	return nullptr;
}

static bool _bson_is_wrapped(const Dictionary &p_fields) {
	const Variant *record = p_fields.size() == 1 ? p_fields.getptr("$document") : nullptr;
	return record != nullptr && record->get_type() == Variant::DICTIONARY;
}

bool BSONRecord::is_mark(const Dictionary &p_fields) {
	return !_bson_is_wrapped(p_fields) && _bson_find_mark(p_fields) != nullptr;
}

String BSONRecord::open_record(Dictionary &r_fields) {
	if (_bson_is_wrapped(r_fields)) {
		r_fields = r_fields["$document"];
		return String();
	}
	const BSONMark *mark = _bson_find_mark(r_fields);
	return mark == nullptr ? String() : vformat("The mark \"%s\" stands for a type of MongoDB. It fits only into a Dictionary or a variable without a type.", mark->name);
}

static Dictionary _bson_make_mark(const char *p_name, const Variant &p_value) {
	Dictionary mark;
	mark[p_name] = p_value;
	return mark;
}

static Dictionary _bson_make_pair(const char *p_first, const Variant &p_first_value, const char *p_second, const Variant &p_second_value) {
	Dictionary pair;
	pair[p_first] = p_first_value;
	pair[p_second] = p_second_value;
	return pair;
}

static Dictionary _bson_make_id(const uint8_t *p_bytes) {
	return _bson_make_mark("$oid", String::hex_encode_buffer(p_bytes, 12));
}

static bool _bson_get_text(const Dictionary &p_parts, const char *p_name, String &r_text) {
	const Variant *value = p_parts.getptr(p_name);
	if (value == nullptr || (value->get_type() != Variant::STRING && value->get_type() != Variant::STRING_NAME)) {
		return false;
	}
	r_text = *value;
	return true;
}

// Exactly `p_count` bytes from hexadecimal digits.
static bool _bson_get_hex(const Dictionary &p_parts, const char *p_name, int p_count, uint8_t *r_bytes) {
	String text;
	if (!_bson_get_text(p_parts, p_name, text) || text.length() != p_count * 2) {
		return false;
	}
	for (int i = 0; i < text.length(); i++) {
		if (!is_hex_digit(text[i])) { // `String::hex_decode()` prints.
			return false;
		}
	}
	memcpy(r_bytes, text.hex_decode().ptr(), p_count);
	return true;
}

static bool _bson_get_uint32(const Dictionary &p_parts, const char *p_name, uint32_t &r_number) {
	const Variant *value = p_parts.getptr(p_name);
	if (value == nullptr || value->get_type() != Variant::INT || int64_t(*value) < 0 || int64_t(*value) > int64_t(UINT32_MAX)) {
		return false;
	}
	r_number = uint32_t(int64_t(*value));
	return true;
}

// `String::to_int()` prints when the number is too large.
static bool _bson_get_int64(const Dictionary &p_parts, const char *p_name, int64_t &r_number) {
	String text;
	if (!_bson_get_text(p_parts, p_name, text)) {
		return false;
	}
	const bool negative = text.begins_with("-");
	const int start = negative ? 1 : 0;
	const uint64_t limit = uint64_t(INT64_MAX) + start;
	uint64_t number = 0;
	for (int i = start; i < text.length(); i++) {
		const uint64_t digit = uint64_t(text[i]) - '0';
		if (digit > 9 || number > (limit - digit) / 10) {
			return false;
		}
		number = number * 10 + digit;
	}
	r_number = int64_t(negative ? uint64_t(0) - number : number);
	return text.length() > start;
}

// ---- Text ----

// The first byte that is no valid UTF-8, or -1. `String::append_utf8()` prints, stops at NUL and drops a byte order mark.
static int64_t _bson_check_utf8(const uint8_t *p_bytes, int64_t p_size, int64_t &r_characters) {
	r_characters = 0;
	int64_t i = 0;
	while (i < p_size) {
		const uint8_t lead = p_bytes[i];
		int extra = 0;
		uint32_t character = lead;
		if (lead >= 0xF0 && lead <= 0xF4) {
			extra = 3;
			character = lead & 0x07;
		} else if (lead >= 0xE0 && lead < 0xF0) {
			extra = 2;
			character = lead & 0x0F;
		} else if (lead >= 0xC2 && lead < 0xE0) {
			extra = 1;
			character = lead & 0x1F;
		} else if (lead >= 0x80) {
			return i;
		}
		if (extra >= p_size - i) {
			return i;
		}
		for (int k = 1; k <= extra; k++) {
			if ((p_bytes[i + k] & 0xC0) != 0x80) {
				return i;
			}
			character = (character << 6) | (p_bytes[i + k] & 0x3F);
		}
		if ((extra == 2 && character < 0x800) || (extra == 3 && character < 0x10000) || character > 0x10FFFF || (character >= 0xD800 && character <= 0xDFFF)) {
			return i;
		}
		i += extra + 1;
		r_characters++;
	}
	return -1;
}

// Only for bytes that `_bson_check_utf8()` accepts.
static Error _bson_decode_utf8(const uint8_t *p_bytes, int64_t p_size, int64_t p_characters, String &r_text) {
	r_text = String();
	if (p_characters == 0) {
		return OK;
	}
	const Error err = r_text.resize_uninitialized(p_characters + 1);
	if (err != OK) {
		return err;
	}
	char32_t *to = r_text.ptrw();
	int64_t i = 0;
	while (i < p_size) {
		const uint8_t lead = p_bytes[i++];
		if (lead < 0x80) {
			*to++ = lead;
			continue;
		}
		const int extra = lead >= 0xF0 ? 3 : (lead >= 0xE0 ? 2 : 1);
		uint32_t character = lead & (0x3F >> extra);
		for (int k = 0; k < extra; k++) {
			character = (character << 6) | (p_bytes[i++] & 0x3F);
		}
		*to++ = character;
	}
	*to = 0;
	return OK;
}

// ---- Reading ----

struct BSONInput {
	const uint8_t *bytes = nullptr;
	BSONRecord::Report &report;

	// The texts are built here and never inlined: `read_value()` calls itself, up to `MAX_DEPTH` times.
	template <typename... VarArgs>
	_NO_INLINE_ Error fail_as(Error p_error, const BSONPlace *p_place, int64_t p_byte, const char *p_text, VarArgs... p_args) {
		return _bson_fail(report, p_error, p_place, p_byte, vformat(p_text, p_args...));
	}

	template <typename... VarArgs>
	Error fail(const BSONPlace *p_place, int64_t p_byte, const char *p_text, VarArgs... p_args) {
		return fail_as(ERR_FILE_CORRUPT, p_place, p_byte, p_text, p_args...);
	}

	_NO_INLINE_ void add_double_field(const BSONPlace *p_place, int64_t p_byte) {
		if (report.double_field_count < BSONRecord::Report::MAX_DOUBLE_FIELDS) {
			report.double_fields.push_back(vformat("record %d, byte %d, field \"%s\"", report.record, report.offset + p_byte, BSONPlace::get_text(p_place)));
		}
		report.double_field_count++;
	}

	// A number of bytes that the file claims.
	int64_t get_length(int64_t p_position) const {
		return int32_t(decode_uint32(bytes + p_position));
	}

	Error read_size(int64_t p_position, int64_t p_end, const BSONPlace *p_place, int64_t &r_size);
	Error read_document(int64_t p_position, int64_t p_end, int p_depth, const BSONPlace *p_place, bool p_is_array, Variant &r_value, int64_t &r_next);
	Error read_name(int64_t p_position, int64_t p_end, const BSONPlace *p_place, const char *p_what, String *r_name, int64_t &r_next);
	Error read_text(int64_t p_position, int64_t p_end, const BSONPlace *p_place, String &r_text, int64_t &r_next);
	Error read_value(uint8_t p_type, int64_t p_position, int64_t p_end, int p_depth, const BSONPlace *p_place, Variant &r_value, int64_t &r_next);
};

// The bytes of a record from `p_position`, with its length and its end. They are all there.
Error BSONInput::read_size(int64_t p_position, int64_t p_end, const BSONPlace *p_place, int64_t &r_size) {
	const int64_t left = p_end - p_position;
	if (left < 4) {
		return fail(p_place, p_position, "A record needs %d bytes, %d are left.", BSONRecord::MIN_SIZE, left);
	}
	const int64_t size = get_length(p_position);
	if (size < BSONRecord::MIN_SIZE) {
		return fail(p_place, p_position, "The record claims %d bytes, it needs %d.", size, BSONRecord::MIN_SIZE);
	}
	if (size > left) {
		return fail(p_place, p_position, "The record claims %d bytes, %d are left.", size, left);
	}
	r_size = size;
	return OK;
}

// A text without a length, up to its zero byte. `r_name` may be null, then it is only checked.
Error BSONInput::read_name(int64_t p_position, int64_t p_end, const BSONPlace *p_place, const char *p_what, String *r_name, int64_t &r_next) {
	const void *name_end = memchr(bytes + p_position, 0, p_end - p_position);
	if (name_end == nullptr) {
		return fail(p_place, p_position, "The %s has no end.", p_what);
	}
	const int64_t size = static_cast<const uint8_t *>(name_end) - (bytes + p_position);
	int64_t characters = 0;
	const int64_t bad = _bson_check_utf8(bytes + p_position, size, characters);
	if (bad >= 0) {
		return fail(p_place, p_position + bad, "The %s is not valid UTF-8.", p_what);
	}
	if (r_name != nullptr) {
		const Error err = _bson_decode_utf8(bytes + p_position, size, characters, *r_name);
		if (err != OK) {
			return fail_as(err, p_place, p_position, "Not enough memory for the %s.", p_what);
		}
	}
	r_next = p_position + size + 1;
	return OK;
}

Error BSONInput::read_document(int64_t p_position, int64_t p_end, int p_depth, const BSONPlace *p_place, bool p_is_array, Variant &r_value, int64_t &r_next) {
	if (p_depth > BSONRecord::MAX_DEPTH) {
		return fail(p_place, p_position, "The values are nested deeper than %d levels.", BSONRecord::MAX_DEPTH);
	}
	int64_t size = 0;
	Error err = read_size(p_position, p_end, p_place, size);
	if (err != OK) {
		return err;
	}
	const int64_t end = p_position + size - 1;
	if (bytes[end] != 0) {
		return fail(p_place, end, "The record does not end with a zero byte.");
	}
	Dictionary fields;
	Array elements;
	int64_t position = p_position + 4;
	while (position < end) {
		const int64_t type_position = position;
		const uint8_t type = bytes[position++];
		if (type == 0) {
			return fail(p_place, type_position, "The record ends before its length says.");
		}
		String name; // The names in an array are numbers, its order counts.
		err = read_name(position, end, p_place, "name of a field", p_is_array ? nullptr : &name, position);
		if (err != OK) {
			return err;
		}

		const BSONPlace place = { p_place, p_is_array ? nullptr : &name, elements.size() };
		Variant value;
		err = read_value(type, position, end, p_depth, &place, value, position);
		if (err != OK) {
			return err;
		}
		if (p_is_array) {
			elements.push_back(value);
			continue;
		}
		const int count = fields.size();
		fields[name] = value;
		if (fields.size() == count) {
			add_double_field(&place, type_position);
		}
	}
	if (p_is_array) {
		r_value = elements;
	} else if (_bson_find_mark(fields) != nullptr) {
		r_value = _bson_make_mark("$document", fields); // A plain record that would be taken for a mark.
	} else {
		r_value = fields;
	}
	r_next = end + 1;
	return OK;
}

Error BSONInput::read_text(int64_t p_position, int64_t p_end, const BSONPlace *p_place, String &r_text, int64_t &r_next) {
	const int64_t left = p_end - p_position - 4;
	if (left < 1) {
		return fail(p_place, p_position, "A text needs 5 bytes, %d are left.", left + 4);
	}
	const int64_t size = get_length(p_position); // With the zero byte at its end.
	if (size < 1) {
		return fail(p_place, p_position, "The text claims %d bytes, it needs 1.", size);
	}
	if (size > left) {
		return fail(p_place, p_position, "The text claims %d bytes, %d are left.", size, left);
	}
	const int64_t start = p_position + 4;
	const int64_t length = size - 1;
	if (bytes[start + length] != 0) {
		return fail(p_place, start + length, "The text does not end with a zero byte.");
	}
	const void *zero = memchr(bytes + start, 0, length);
	if (zero != nullptr) {
		return fail(p_place, static_cast<const uint8_t *>(zero) - bytes, "The text holds the character NUL.");
	}
	int64_t characters = 0;
	const int64_t bad = _bson_check_utf8(bytes + start, length, characters);
	if (bad >= 0) {
		return fail(p_place, start + bad, "The text is not valid UTF-8.");
	}
	const Error err = _bson_decode_utf8(bytes + start, length, characters, r_text);
	if (err != OK) {
		return fail_as(err, p_place, p_position, "Not enough memory for the text.");
	}
	r_next = start + size;
	return OK;
}

Error BSONInput::read_value(uint8_t p_type, int64_t p_position, int64_t p_end, int p_depth, const BSONPlace *p_place, Variant &r_value, int64_t &r_next) {
	const int64_t left = p_end - p_position;
	// The bytes that a value has at least.
	int64_t needed = 0;
	switch (p_type) {
		case BSON_TYPE_DOUBLE:
		case BSON_TYPE_DATE:
		case BSON_TYPE_INT64:
		case BSON_TYPE_TIMESTAMP:
			needed = 8;
			break;
		case BSON_TYPE_ID:
			needed = 12;
			break;
		case BSON_TYPE_DECIMAL:
			needed = 16;
			break;
		case BSON_TYPE_CODE_WITH_SCOPE:
			needed = 4;
			break;
		case BSON_TYPE_BINARY:
			needed = 5;
			break;
		case BSON_TYPE_INT32:
			needed = 4;
			break;
		case BSON_TYPE_BOOL:
			needed = 1;
			break;
		default:
			break;
	}
	if (left < needed) {
		return fail(p_place, p_position, "The value needs %d bytes, %d are left.", needed, left);
	}
	const uint8_t *from = bytes + p_position;
	r_next = p_position + needed;
	switch (p_type) {
		case BSON_TYPE_DOUBLE:
			r_value = decode_double(from);
			return OK;
		case BSON_TYPE_TEXT: {
			String text;
			const Error err = read_text(p_position, p_end, p_place, text, r_next);
			r_value = text;
			return err;
		}
		case BSON_TYPE_DOCUMENT:
		case BSON_TYPE_ARRAY:
			return read_document(p_position, p_end, p_depth + 1, p_place, p_type == BSON_TYPE_ARRAY, r_value, r_next);
		case BSON_TYPE_BINARY: {
			const int64_t size = get_length(p_position);
			if (size < 0 || size > left - needed) {
				return fail(p_place, p_position, "The raw bytes claim %d bytes, %d are left.", size, left - needed);
			}
			r_next = p_position + needed + size;
			if (from[4] != 0) {
				// The old kind 2 holds its length a second time.
				const int inner = from[4] == 2 ? 4 : 0;
				if (size < inner || (inner > 0 && get_length(p_position + needed) != size - inner)) {
					return fail(p_place, p_position + needed, "The second length of the raw bytes is wrong.");
				}
				if (size > INT32_MAX / 2) {
					return fail_as(ERR_OUT_OF_MEMORY, p_place, p_position, "The raw bytes are too large to become a text.");
				}
				const String text = CryptoCore::b64_encode_str(from + needed + inner, size - inner);
				r_value = _bson_make_mark("$binary", _bson_make_pair("base64", text, "subType", String::hex_encode_buffer(from + 4, 1)));
				return OK;
			}
			PackedByteArray data;
			const Error err = data.resize_uninitialized(size);
			if (err != OK) {
				return fail_as(err, p_place, p_position, "Not enough memory for the raw bytes.");
			}
			if (size > 0) {
				memcpy(data.ptrw(), from + needed, size);
			}
			r_value = data;
			return OK;
		}
		case BSON_TYPE_BOOL:
			if (from[0] > 1) {
				return fail(p_place, p_position, "A boolean is 0 or 1, not %d.", from[0]);
			}
			r_value = from[0] == 1;
			return OK;
		case BSON_TYPE_DATE: {
			const int64_t milliseconds = int64_t(decode_uint64(from));
			if (milliseconds < DateTime::MIN_UNIX_MICROSECONDS / 1000 || milliseconds > DateTime::MAX_UNIX_MICROSECONDS / 1000) {
				r_value = _bson_make_mark("$date", _bson_make_mark("$numberLong", itos(milliseconds)));
				return OK;
			}
			r_value = DateTime::from_unix_microseconds(milliseconds * 1000);
			return OK;
		}
		case BSON_TYPE_NULL:
			r_value = Variant();
			return OK;
		case BSON_TYPE_INT32:
			r_value = int32_t(decode_uint32(from));
			return OK;
		case BSON_TYPE_INT64:
			r_value = int64_t(decode_uint64(from));
			return OK;
		case BSON_TYPE_ID:
			r_value = _bson_make_id(from);
			return OK;
		case BSON_TYPE_DECIMAL:
			r_value = _bson_make_mark("$numberDecimal", BSONDecimal::to_text(decode_uint64(from + 8), decode_uint64(from)));
			return OK;
		case BSON_TYPE_TIMESTAMP:
			r_value = _bson_make_mark("$timestamp", _bson_make_pair("t", int64_t(decode_uint32(from + 4)), "i", int64_t(decode_uint32(from))));
			return OK;
		case BSON_TYPE_UNDEFINED:
			r_value = _bson_make_mark("$undefined", true);
			return OK;
		case BSON_TYPE_MIN_KEY:
		case BSON_TYPE_MAX_KEY:
			r_value = _bson_make_mark(p_type == BSON_TYPE_MIN_KEY ? "$minKey" : "$maxKey", 1);
			return OK;
		case BSON_TYPE_CODE:
		case BSON_TYPE_SYMBOL: {
			String text;
			const Error err = read_text(p_position, p_end, p_place, text, r_next);
			r_value = _bson_make_mark(p_type == BSON_TYPE_CODE ? "$code" : "$symbol", text);
			return err;
		}
		case BSON_TYPE_EXPRESSION: {
			String pattern;
			String options;
			Error err = read_name(p_position, p_end, p_place, "regular expression", &pattern, r_next);
			if (err == OK) {
				err = read_name(r_next, p_end, p_place, "list of options", &options, r_next);
			}
			r_value = _bson_make_mark("$regularExpression", _bson_make_pair("pattern", pattern, "options", options));
			return err;
		}
		case BSON_TYPE_POINTER: {
			String text;
			const Error err = read_text(p_position, p_end, p_place, text, r_next);
			if (err != OK) {
				return err;
			}
			if (p_end - r_next < 12) {
				return fail(p_place, r_next, "An ObjectId needs 12 bytes, %d are left.", p_end - r_next);
			}
			r_value = _bson_make_mark("$dbPointer", _bson_make_pair("$ref", text, "$id", _bson_make_id(bytes + r_next)));
			r_next += 12;
			return OK;
		}
		case BSON_TYPE_CODE_WITH_SCOPE: {
			const int64_t size = get_length(p_position);
			if (size < needed || size > left) {
				return fail(p_place, p_position, "The code claims %d bytes, %d are left.", size, left);
			}
			String text;
			Error err = read_text(r_next, p_position + size, p_place, text, r_next);
			if (err != OK) {
				return err;
			}
			const String scope_name = "$scope";
			const BSONPlace scope_place = { p_place, &scope_name, 0 };
			Variant scope;
			err = read_document(r_next, p_position + size, p_depth + 1, &scope_place, false, scope, r_next);
			if (err == OK && r_next != p_position + size) {
				return fail(p_place, r_next, "The code ends before its length says.");
			}
			r_value = _bson_make_pair("$code", text, "$scope", scope);
			return err;
		}
		default:
			return fail(p_place, p_position, "The type 0x%02x is not known.", p_type);
	}
}

Error BSONRecord::get_size(const uint8_t *p_bytes, int64_t p_available, Report &r_report, int64_t &r_size) {
	BSONInput input = { p_bytes, r_report };
	return input.read_size(0, p_available, nullptr, r_size);
}

Error BSONRecord::read(const uint8_t *p_bytes, int64_t p_available, Report &r_report, Dictionary &r_record, int64_t &r_size) {
	BSONInput input = { p_bytes, r_report };
	Variant record;
	int64_t size = 0;
	const Error err = input.read_document(0, p_available, 1, nullptr, false, record, size);
	if (err == OK) {
		r_record = record;
		r_size = size;
	}
	return err;
}

// ---- Writing ----

struct BSONOutput {
	LocalVector<uint8_t> &bytes;
	BSONRecord::Report &report;

	// The texts are built here and never inlined: `write_value()` calls itself, up to `MAX_DEPTH` times.
	template <typename... VarArgs>
	_NO_INLINE_ Error fail(const BSONPlace *p_place, const char *p_text, VarArgs... p_args) {
		return _bson_fail(report, ERR_INVALID_DATA, p_place, -1, vformat(p_text, p_args...));
	}

	_NO_INLINE_ Error fail_type(const BSONPlace *p_place, const char *p_text, Variant::Type p_type) {
		return fail(p_place, p_text, Variant::get_type_name(p_type));
	}

	Error add(int64_t p_count, const BSONPlace *p_place, uint8_t *&r_to);
	Error write_characters(const String &p_text, bool p_with_length, const BSONPlace *p_place);
	Error write_head(uint8_t p_type, const String &p_name, const BSONPlace *p_place);
	Error write_bytes(uint8_t p_type, const String &p_name, const uint8_t *p_bytes, int p_count, const BSONPlace *p_place);
	Error write_binary(const PackedByteArray &p_data, uint8_t p_kind, const String &p_name, const BSONPlace *p_place);
	Error write_mark(const Dictionary &p_mark, const String &p_name, int p_depth, const BSONPlace *p_place);
	Error write_value(const Variant &p_value, const String &p_name, int p_depth, const BSONPlace *p_place);
	Error write_fields(const Dictionary &p_fields, int p_depth, const BSONPlace *p_place);
	Error write_elements(const Array &p_elements, int p_depth, const BSONPlace *p_place);
	Error write_document(const Variant &p_value, int p_depth, const BSONPlace *p_place);
};

// Room for `p_count` more bytes. A record holds its length as a signed number of 32 bits.
Error BSONOutput::add(int64_t p_count, const BSONPlace *p_place, uint8_t *&r_to) {
	const int64_t size = bytes.size();
	if (p_count > int64_t(INT32_MAX) - size) {
		return fail(p_place, "The record is larger than 2 GiB.");
	}
	bytes.resize_uninitialized(size + p_count);
	r_to = bytes.ptr() + size;
	return OK;
}

// The text in UTF-8 and a zero byte, for a value with its length in front.
Error BSONOutput::write_characters(const String &p_text, bool p_with_length, const BSONPlace *p_place) {
	const char32_t *from = p_text.ptr();
	const int length = p_text.length();
	int64_t size = 1;
	for (int i = 0; i < length; i++) {
		const char32_t character = from[i];
		if (character == 0) {
			return fail(p_place, "The character NUL at position %d cannot be saved.", i);
		}
		if (character > 0x10FFFF || (character >= 0xD800 && character <= 0xDFFF)) {
			return fail(p_place, "The character at position %d is not valid Unicode.", i);
		}
		size += character < 0x80 ? 1 : (character < 0x800 ? 2 : (character < 0x10000 ? 3 : 4));
	}
	uint8_t *to = nullptr;
	const Error err = add(size + (p_with_length ? 4 : 0), p_place, to);
	if (err != OK) {
		return err;
	}
	if (p_with_length) {
		to += encode_uint32(size, to);
	}
	for (int i = 0; i < length; i++) {
		const char32_t character = from[i];
		if (character < 0x80) {
			*to++ = character;
			continue;
		}
		const int extra = character < 0x800 ? 1 : (character < 0x10000 ? 2 : 3);
		*to++ = uint8_t(0xFF00 >> (extra + 1)) | uint8_t(character >> (6 * extra));
		for (int k = extra - 1; k >= 0; k--) {
			*to++ = 0x80 | ((character >> (6 * k)) & 0x3F);
		}
	}
	*to = 0;
	return OK;
}

Error BSONOutput::write_head(uint8_t p_type, const String &p_name, const BSONPlace *p_place) {
	uint8_t *to = nullptr;
	const Error err = add(1, p_place, to);
	if (err != OK) {
		return err;
	}
	*to = p_type;
	return write_characters(p_name, false, p_place);
}

// A value of a fixed size.
Error BSONOutput::write_bytes(uint8_t p_type, const String &p_name, const uint8_t *p_bytes, int p_count, const BSONPlace *p_place) {
	Error err = write_head(p_type, p_name, p_place);
	uint8_t *to = nullptr;
	if (err == OK) {
		err = add(p_count, p_place, to);
	}
	if (err == OK && p_count > 0) {
		memcpy(to, p_bytes, p_count);
	}
	return err;
}

Error BSONOutput::write_binary(const PackedByteArray &p_data, uint8_t p_kind, const String &p_name, const BSONPlace *p_place) {
	Error err = write_head(BSON_TYPE_BINARY, p_name, p_place);
	if (err != OK) {
		return err;
	}
	const int inner = p_kind == 2 ? 4 : 0; // The old kind 2 holds its length a second time.
	uint8_t *to = nullptr;
	err = add(5 + inner + int64_t(p_data.size()), p_place, to);
	if (err != OK) {
		return err;
	}
	to += encode_uint32(p_data.size() + inner, to);
	*to++ = p_kind;
	if (inner > 0) {
		to += encode_uint32(p_data.size(), to);
	}
	if (!p_data.is_empty()) {
		memcpy(to, p_data.ptr(), p_data.size());
	}
	return OK;
}

Error BSONOutput::write_mark(const Dictionary &p_mark, const String &p_name, int p_depth, const BSONPlace *p_place) {
	const BSONMark &mark = *_bson_find_mark(p_mark);
	const Variant &value = p_mark[mark.name];
	const Dictionary parts = value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
	const Variant *scope = mark.type == BSON_TYPE_CODE ? p_mark.getptr("$scope") : nullptr;
	String text;
	uint8_t data[16] = {};
	if (p_mark.size() == (scope != nullptr ? 2 : 1)) {
		switch (mark.type) {
			case BSON_TYPE_ID:
				if (_bson_get_hex(p_mark, mark.name, 12, data)) {
					return write_bytes(mark.type, p_name, data, 12, p_place);
				}
				break;
			case BSON_TYPE_DECIMAL: {
				uint64_t high = 0;
				uint64_t low = 0;
				if (_bson_get_text(p_mark, mark.name, text) && BSONDecimal::from_text(text, high, low)) {
					encode_uint64(low, data);
					encode_uint64(high, data + 8);
					return write_bytes(mark.type, p_name, data, 16, p_place);
				}
			} break;
			case BSON_TYPE_TIMESTAMP: {
				uint32_t seconds = 0;
				uint32_t increment = 0;
				if (parts.size() == 2 && _bson_get_uint32(parts, "t", seconds) && _bson_get_uint32(parts, "i", increment)) {
					encode_uint32(increment, data);
					encode_uint32(seconds, data + 4);
					return write_bytes(mark.type, p_name, data, 8, p_place);
				}
			} break;
			case BSON_TYPE_DATE: {
				int64_t milliseconds = 0;
				if (parts.size() == 1 && _bson_get_int64(parts, "$numberLong", milliseconds)) {
					encode_uint64(uint64_t(milliseconds), data);
					return write_bytes(mark.type, p_name, data, 8, p_place);
				}
			} break;
			case BSON_TYPE_UNDEFINED:
				if (value.get_type() == Variant::BOOL && bool(value)) {
					return write_bytes(mark.type, p_name, nullptr, 0, p_place);
				}
				break;
			case BSON_TYPE_MIN_KEY:
			case BSON_TYPE_MAX_KEY:
				if (value.get_type() == Variant::INT && int64_t(value) == 1) {
					return write_bytes(mark.type, p_name, nullptr, 0, p_place);
				}
				break;
			case BSON_TYPE_BINARY: {
				uint8_t kind = 0;
				if (parts.size() != 2 || !_bson_get_text(parts, "base64", text) || !_bson_get_hex(parts, "subType", 1, &kind)) {
					break;
				}
				PackedByteArray base64;
				base64.resize_uninitialized(text.length());
				for (int i = 0; i < text.length(); i++) {
					base64.write[i] = text[i] < 0x80 ? uint8_t(text[i]) : 0; // A 0 is refused below. `String::utf8()` may print.
				}
				PackedByteArray content;
				content.resize_uninitialized(text.length());
				size_t length = 0;
				if (CryptoCore::b64_decode(content.ptrw(), content.size(), &length, base64.ptr(), base64.size()) == OK) {
					content.resize_uninitialized(length);
					return write_binary(content, kind, p_name, p_place);
				}
			} break;
			case BSON_TYPE_EXPRESSION: {
				String options;
				if (parts.size() != 2 || !_bson_get_text(parts, "pattern", text) || !_bson_get_text(parts, "options", options)) {
					break;
				}
				Error err = write_head(mark.type, p_name, p_place);
				if (err == OK) {
					err = write_characters(text, false, p_place);
				}
				return err == OK ? write_characters(options, false, p_place) : err;
			}
			case BSON_TYPE_POINTER: {
				const Variant *id = parts.getptr("$id");
				if (parts.size() != 2 || !_bson_get_text(parts, "$ref", text) || id == nullptr || id->get_type() != Variant::DICTIONARY) {
					break;
				}
				const Dictionary id_mark = *id;
				if (id_mark.size() != 1 || !_bson_get_hex(id_mark, "$oid", 12, data)) {
					break;
				}
				Error err = write_head(mark.type, p_name, p_place);
				if (err == OK) {
					err = write_characters(text, true, p_place);
				}
				uint8_t *to = nullptr;
				if (err == OK) {
					err = add(12, p_place, to);
				}
				if (err == OK) {
					memcpy(to, data, 12);
				}
				return err;
			}
			case BSON_TYPE_CODE:
			case BSON_TYPE_SYMBOL: {
				if (!_bson_get_text(p_mark, mark.name, text) || (scope != nullptr && scope->get_type() != Variant::DICTIONARY)) {
					break;
				}
				Error err = write_head(scope != nullptr ? uint8_t(BSON_TYPE_CODE_WITH_SCOPE) : mark.type, p_name, p_place);
				if (err != OK || scope == nullptr) {
					return err == OK ? write_characters(text, true, p_place) : err;
				}
				const uint32_t start = bytes.size();
				uint8_t *to = nullptr;
				err = add(4, p_place, to);
				if (err == OK) {
					err = write_characters(text, true, p_place);
				}
				if (err == OK) {
					const String scope_name = "$scope";
					const BSONPlace scope_place = { p_place, &scope_name, 0 };
					err = write_document(*scope, p_depth + 1, &scope_place);
				}
				if (err == OK) {
					encode_uint32(bytes.size() - start, bytes.ptr() + start);
				}
				return err;
			}
			default:
				break;
		}
	}
	return fail(p_place, "The mark \"%s\" needs %s, and no other key. A plain record with this field stands in \"$document\".", mark.name, mark.needs);
}

Error BSONOutput::write_value(const Variant &p_value, const String &p_name, int p_depth, const BSONPlace *p_place) {
	uint8_t type = BSON_TYPE_NULL;
	int64_t size = 0; // Of a value without a length of its own.
	switch (p_value.get_type()) {
		case Variant::NIL:
			break;
		case Variant::BOOL:
			type = BSON_TYPE_BOOL;
			size = 1;
			break;
		case Variant::INT: {
			const int64_t number = p_value;
			const bool is_small = number >= INT32_MIN && number <= INT32_MAX;
			type = is_small ? BSON_TYPE_INT32 : BSON_TYPE_INT64;
			size = is_small ? 4 : 8;
		} break;
		case Variant::FLOAT:
			type = BSON_TYPE_DOUBLE;
			size = 8;
			break;
		case Variant::DATE_TIME:
			if (!DateTime(p_value).is_empty()) {
				type = BSON_TYPE_DATE;
				size = 8;
			}
			break;
		case Variant::STRING:
		case Variant::STRING_NAME:
			type = BSON_TYPE_TEXT;
			break;
		case Variant::PACKED_BYTE_ARRAY:
			return write_binary(p_value, 0, p_name, p_place);
		case Variant::DICTIONARY:
			if (BSONRecord::is_mark(p_value)) {
				return write_mark(p_value, p_name, p_depth, p_place);
			}
			type = BSON_TYPE_DOCUMENT;
			break;
		case Variant::ARRAY:
			type = BSON_TYPE_ARRAY;
			break;
		default:
			return fail_type(p_place, "A value of the type %s cannot be saved.", p_value.get_type());
	}
	Error err = write_head(type, p_name, p_place);
	if (err != OK) {
		return err;
	}
	if (type == BSON_TYPE_TEXT) {
		return write_characters(p_value, true, p_place);
	}
	if (type == BSON_TYPE_DOCUMENT || type == BSON_TYPE_ARRAY) {
		return write_document(p_value, p_depth + 1, p_place);
	}
	uint8_t *to = nullptr;
	err = add(size, p_place, to);
	if (err != OK) {
		return err;
	}
	switch (type) {
		case BSON_TYPE_BOOL:
			*to = bool(p_value) ? 1 : 0;
			break;
		case BSON_TYPE_INT32:
			encode_uint32(uint32_t(int64_t(p_value)), to);
			break;
		case BSON_TYPE_INT64:
			encode_uint64(uint64_t(int64_t(p_value)), to);
			break;
		case BSON_TYPE_DOUBLE:
			encode_double(p_value, to);
			break;
		case BSON_TYPE_DATE: {
			const int64_t microseconds = DateTime(p_value).get_unix_microseconds();
			const int64_t milliseconds = microseconds / 1000 - (microseconds % 1000 < 0 ? 1 : 0); // Cut, also before 1970.
			encode_uint64(uint64_t(milliseconds), to);
		} break;
		default:
			break;
	}
	return OK;
}

Error BSONOutput::write_fields(const Dictionary &p_fields, int p_depth, const BSONPlace *p_place) {
	for (const KeyValue<Variant, Variant> &entry : p_fields) {
		const Variant::Type type = entry.key.get_type();
		if (type != Variant::STRING && type != Variant::STRING_NAME && type != Variant::INT) {
			return fail_type(p_place, "A key of the type %s cannot be the name of a field.", type);
		}
		const String name = entry.key;
		const BSONPlace place = { p_place, &name, 0 };
		if (type == Variant::INT && p_fields.has(name)) {
			return fail(&place, "The key is there as a number and as a text, a record can hold only one of them.");
		}
		const Error err = write_value(entry.value, name, p_depth, &place);
		if (err != OK) {
			return err;
		}
	}
	return OK;
}

Error BSONOutput::write_elements(const Array &p_elements, int p_depth, const BSONPlace *p_place) {
	for (int i = 0; i < p_elements.size(); i++) {
		const BSONPlace place = { p_place, nullptr, i };
		const Error err = write_value(p_elements[i], itos(i), p_depth, &place);
		if (err != OK) {
			return err;
		}
	}
	return OK;
}

Error BSONOutput::write_document(const Variant &p_value, int p_depth, const BSONPlace *p_place) {
	if (p_depth > BSONRecord::MAX_DEPTH) {
		return fail(p_place, "The values are nested deeper than %d levels.", BSONRecord::MAX_DEPTH);
	}
	const uint32_t start = bytes.size();
	uint8_t *to = nullptr;
	Error err = add(4, p_place, to);
	if (err != OK) {
		return err;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		err = write_elements(p_value, p_depth, p_place);
	} else if (_bson_is_wrapped(p_value)) {
		err = write_fields(Dictionary(p_value)["$document"], p_depth, p_place); // Its marks are ordinary fields.
	} else if (BSONRecord::is_mark(p_value)) {
		err = fail(p_place, "A record is needed here, not the mark \"%s\". A plain record with this field stands in \"$document\".", _bson_find_mark(p_value)->name);
	} else {
		err = write_fields(p_value, p_depth, p_place);
	}
	if (err != OK) {
		return err;
	}
	err = add(1, p_place, to);
	if (err != OK) {
		return err;
	}
	*to = 0;
	encode_uint32(bytes.size() - start, bytes.ptr() + start);
	return OK;
}

Error BSONRecord::write(const Dictionary &p_record, Report &r_report, LocalVector<uint8_t> &r_bytes) {
	r_bytes.clear();
	BSONOutput output = { r_bytes, r_report };
	return output.write_document(p_record, 1, nullptr);
}
