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

#include "core/io/marshalls.h"
#include "core/math/date_time.h"
#include "core/variant/array.h"

enum BSONType : uint8_t {
	BSON_TYPE_DOUBLE = 0x01,
	BSON_TYPE_TEXT = 0x02,
	BSON_TYPE_DOCUMENT = 0x03,
	BSON_TYPE_ARRAY = 0x04,
	BSON_TYPE_BINARY = 0x05,
	BSON_TYPE_BOOL = 0x08,
	BSON_TYPE_DATE = 0x09,
	BSON_TYPE_NULL = 0x0A,
	BSON_TYPE_INT32 = 0x10,
	BSON_TYPE_INT64 = 0x12,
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

	Error fail(const BSONPlace *p_place, int64_t p_byte, const String &p_message, Error p_error = ERR_FILE_CORRUPT) {
		return _bson_fail(report, p_error, p_place, p_byte, p_message);
	}

	// A number of bytes that the file claims.
	int64_t get_length(int64_t p_position) const {
		return int32_t(decode_uint32(bytes + p_position));
	}

	Error read_size(int64_t p_position, int64_t p_end, const BSONPlace *p_place, int64_t &r_size);
	Error read_document(int64_t p_position, int64_t p_end, int p_depth, const BSONPlace *p_place, bool p_is_array, Variant &r_value, int64_t &r_next);
	Error read_text(int64_t p_position, int64_t p_end, const BSONPlace *p_place, String &r_text, int64_t &r_next);
	Error read_value(uint8_t p_type, int64_t p_position, int64_t p_end, int p_depth, const BSONPlace *p_place, Variant &r_value, int64_t &r_next);
};

// The bytes of a record from `p_position`, with its length and its end. They are all there.
Error BSONInput::read_size(int64_t p_position, int64_t p_end, const BSONPlace *p_place, int64_t &r_size) {
	const int64_t left = p_end - p_position;
	if (left < 4) {
		return fail(p_place, p_position, vformat("A record needs %d bytes, %d are left.", BSONRecord::MIN_SIZE, left));
	}
	const int64_t size = get_length(p_position);
	if (size < BSONRecord::MIN_SIZE) {
		return fail(p_place, p_position, vformat("The record claims %d bytes, it needs %d.", size, BSONRecord::MIN_SIZE));
	}
	if (size > left) {
		return fail(p_place, p_position, vformat("The record claims %d bytes, %d are left.", size, left));
	}
	r_size = size;
	return OK;
}

Error BSONInput::read_document(int64_t p_position, int64_t p_end, int p_depth, const BSONPlace *p_place, bool p_is_array, Variant &r_value, int64_t &r_next) {
	if (p_depth > BSONRecord::MAX_DEPTH) {
		return fail(p_place, p_position, vformat("The values are nested deeper than %d levels.", BSONRecord::MAX_DEPTH));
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
		const void *name_end = memchr(bytes + position, 0, end - position);
		if (name_end == nullptr) {
			return fail(p_place, position, "The name of a field has no end.");
		}
		const int64_t name_size = static_cast<const uint8_t *>(name_end) - (bytes + position);
		int64_t characters = 0;
		const int64_t bad = _bson_check_utf8(bytes + position, name_size, characters);
		if (bad >= 0) {
			return fail(p_place, position + bad, "The name of a field is not valid UTF-8.");
		}
		String name;
		if (!p_is_array) { // The names in an array are numbers, its order counts.
			err = _bson_decode_utf8(bytes + position, name_size, characters, name);
			if (err != OK) {
				return fail(p_place, position, "Not enough memory for the name of a field.", err);
			}
		}
		position += name_size + 1;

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
			if (report.double_field_count < BSONRecord::Report::MAX_DOUBLE_FIELDS) {
				report.double_fields.push_back(vformat("record %d, byte %d, field \"%s\"", report.record, report.offset + type_position, BSONPlace::get_text(&place)));
			}
			report.double_field_count++;
		}
	}
	r_value = p_is_array ? Variant(elements) : Variant(fields);
	r_next = end + 1;
	return OK;
}

Error BSONInput::read_text(int64_t p_position, int64_t p_end, const BSONPlace *p_place, String &r_text, int64_t &r_next) {
	const int64_t left = p_end - p_position - 4;
	if (left < 1) {
		return fail(p_place, p_position, vformat("A text needs 5 bytes, %d are left.", left + 4));
	}
	const int64_t size = get_length(p_position); // With the zero byte at its end.
	if (size < 1) {
		return fail(p_place, p_position, vformat("The text claims %d bytes, it needs 1.", size));
	}
	if (size > left) {
		return fail(p_place, p_position, vformat("The text claims %d bytes, %d are left.", size, left));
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
		return fail(p_place, p_position, "Not enough memory for the text.", err);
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
			needed = 8;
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
		return fail(p_place, p_position, vformat("The value needs %d bytes, %d are left.", needed, left));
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
				return fail(p_place, p_position, vformat("The raw bytes claim %d bytes, %d are left.", size, left - needed));
			}
			if (from[4] != 0) {
				return fail(p_place, p_position + 4, vformat("Raw bytes of the kind 0x%02x are not supported.", from[4]), ERR_UNAVAILABLE);
			}
			PackedByteArray data;
			const Error err = data.resize_uninitialized(size);
			if (err != OK) {
				return fail(p_place, p_position, "Not enough memory for the raw bytes.", err);
			}
			if (size > 0) {
				memcpy(data.ptrw(), from + needed, size);
			}
			r_value = data;
			r_next = p_position + needed + size;
			return OK;
		}
		case BSON_TYPE_BOOL:
			if (from[0] > 1) {
				return fail(p_place, p_position, vformat("A boolean is 0 or 1, not %d.", from[0]));
			}
			r_value = from[0] == 1;
			return OK;
		case BSON_TYPE_DATE: {
			const int64_t milliseconds = int64_t(decode_uint64(from));
			if (milliseconds < DateTime::MIN_UNIX_MICROSECONDS / 1000 || milliseconds > DateTime::MAX_UNIX_MICROSECONDS / 1000) {
				return fail(p_place, p_position, "A date outside of the years 1 to 9999 is not supported.", ERR_UNAVAILABLE);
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
		default:
			return fail(p_place, p_position, vformat("The type 0x%02x is not known.", p_type));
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

	Error fail(const BSONPlace *p_place, const String &p_message) {
		return _bson_fail(report, ERR_INVALID_DATA, p_place, -1, p_message);
	}

	Error add(int64_t p_count, const BSONPlace *p_place, uint8_t *&r_to);
	Error write_characters(const String &p_text, bool p_with_length, const BSONPlace *p_place);
	Error write_head(uint8_t p_type, const String &p_name, const BSONPlace *p_place);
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
			return fail(p_place, vformat("The character NUL at position %d cannot be saved.", i));
		}
		if (character > 0x10FFFF || (character >= 0xD800 && character <= 0xDFFF)) {
			return fail(p_place, vformat("The character at position %d is not valid Unicode.", i));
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
			type = BSON_TYPE_BINARY;
			break;
		case Variant::DICTIONARY:
			type = BSON_TYPE_DOCUMENT;
			break;
		case Variant::ARRAY:
			type = BSON_TYPE_ARRAY;
			break;
		default:
			return fail(p_place, vformat("A value of the type %s cannot be saved.", Variant::get_type_name(p_value.get_type())));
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
	PackedByteArray data;
	if (type == BSON_TYPE_BINARY) {
		data = p_value;
		size = 5 + int64_t(data.size());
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
		case BSON_TYPE_BINARY:
			to += encode_uint32(data.size(), to);
			*to++ = 0; // Ordinary bytes.
			if (!data.is_empty()) {
				memcpy(to, data.ptr(), data.size());
			}
			break;
		default:
			break;
	}
	return OK;
}

Error BSONOutput::write_fields(const Dictionary &p_fields, int p_depth, const BSONPlace *p_place) {
	for (const KeyValue<Variant, Variant> &entry : p_fields) {
		const Variant::Type type = entry.key.get_type();
		if (type != Variant::STRING && type != Variant::STRING_NAME && type != Variant::INT) {
			return fail(p_place, vformat("A key of the type %s cannot be the name of a field.", Variant::get_type_name(type)));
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
		return fail(p_place, vformat("The values are nested deeper than %d levels.", BSONRecord::MAX_DEPTH));
	}
	const uint32_t start = bytes.size();
	uint8_t *to = nullptr;
	Error err = add(4, p_place, to);
	if (err != OK) {
		return err;
	}
	err = p_value.get_type() == Variant::ARRAY ? write_elements(p_value, p_depth, p_place) : write_fields(p_value, p_depth, p_place);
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
