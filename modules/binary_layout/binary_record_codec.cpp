/**************************************************************************/
/*  binary_record_codec.cpp                                               */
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

#include "binary_record_codec.h"

#include "core/io/marshalls.h"
#include "core/math/math_funcs.h"

Error BinaryRecordPlan::make(const Ref<BinaryLayout> &p_layout, String &r_message) {
	if (p_layout.is_null() || p_layout->get_field_count() == 0) {
		r_message = "The layout has no fields.";
		return ERR_UNCONFIGURED;
	}
	if (p_layout->get_record_size() > BinaryLayout::MAX_RECORD_SIZE) {
		r_message = vformat("A record of %d bytes is larger than 16 MiB.", p_layout->get_record_size());
		return ERR_OUT_OF_MEMORY;
	}
	const bool by_fields = p_layout->get_order() == BinaryLayout::ORDER_FIELDS;
	const int64_t block_size = p_layout->get_records_per_block() * p_layout->get_record_size();
	if (by_fields && block_size > BinaryLayout::MAX_BLOCK_SIZE) {
		const int64_t mib = 1024 * 1024;
		r_message = vformat("a block of %d records takes %d MiB, at most %d MiB are allowed. Lower records_per_block of the BinaryLayout.", p_layout->get_records_per_block(), (block_size + mib - 1) / mib, BinaryLayout::MAX_BLOCK_SIZE / mib);
		return ERR_OUT_OF_MEMORY;
	}
	fields = p_layout->get_fields();
	block_records = by_fields ? p_layout->get_records_per_block() : 1;
	record_size = uint64_t(p_layout->get_record_size());
	truncate = p_layout->is_truncate();
	exact.clear();
	normal.clear();
	owner.resize(fields.size());
	names.resize(fields.size());
	for (uint32_t i = 0; i < fields.size(); i++) {
		const String name = String(fields[i].name);
		if (name.is_empty()) {
			r_message = vformat("The field %d of the layout has no name.", int(i));
			return ERR_INVALID_DATA;
		}
		names[i] = name;
		exact[name] = int(i);
		normal[BinaryLayout::normalize_name(name)] = int(i);
		owner[i] = -1;
		for (int j = int(i) - 1; j >= 0; j--) {
			if (fields[j].kind == BinaryLayout::FIELD_OBJECT && name.begins_with(String(fields[j].name) + ".")) {
				owner[i] = j;
				break;
			}
		}
	}
	return OK;
}

int BinaryRecordPlan::find(const String &p_key) const {
	const HashMap<String, int>::ConstIterator found = exact.find(p_key);
	if (found != exact.end()) {
		return found->value;
	}
	const HashMap<String, int>::ConstIterator other = normal.find(BinaryLayout::normalize_name(p_key));
	return other == normal.end() ? -1 : other->value;
}

BinaryRecordPlan::Block BinaryRecordPlan::get_block(int64_t p_record, int64_t p_total) const {
	Block block;
	block.first = p_record / block_records * block_records;
	block.count = MIN(block_records, p_total - block.first);
	return block;
}

uint64_t BinaryRecordPlan::get_place(const BinaryLayout::Field &p_field, int64_t p_record, const Block &p_block) const {
	return uint64_t(p_block.first) * record_size + uint64_t(p_field.offset) * uint64_t(p_block.count) + uint64_t(p_record - p_block.first) * p_field.size;
}

// A value as a whole number: an int, or a float that is one.
static bool _whole_number(const Variant &p_value, int64_t &r_number) {
	if (p_value.get_type() == Variant::INT) {
		r_number = p_value;
		return true;
	}
	if (p_value.get_type() == Variant::FLOAT) {
		const double number = p_value;
		if (Math::is_finite(number) && number == Math::floor(number) && number >= -9.2e18 && number <= 9.2e18) {
			r_number = int64_t(number);
			return true;
		}
	}
	return false;
}

static String _field_label(const BinaryLayout::Field &p_field) {
	return vformat("\"%s\" (%s)", String(p_field.name), BinaryLayout::get_kind_name(BinaryLayout::FieldKind(p_field.kind)));
}

static bool _real_number(const Variant &p_value, double &r_number) {
	if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
		r_number = p_value;
		return true;
	}
	return false;
}

static void _put_float(float p_value, uint8_t *p_destination) {
	encode_float(p_value, p_destination);
}

// A part of a vector or color as 32 bits; a finite value that does not fit is refused.
static bool _put_part(double p_value, uint8_t *p_destination) {
	const float single = float(p_value);
	if (Math::is_inf(single) && !Math::is_inf(p_value)) {
		return false;
	}
	_put_float(single, p_destination);
	return true;
}

Error BinaryRecordCodec::encode_field(const BinaryLayout::Field &p_field, const Variant &p_value, bool p_truncate, uint8_t *p_destination, String &r_message) {
	switch (BinaryLayout::FieldKind(p_field.kind)) {
		case BinaryLayout::FIELD_INT8:
		case BinaryLayout::FIELD_INT16:
		case BinaryLayout::FIELD_INT32:
		case BinaryLayout::FIELD_INT64:
		case BinaryLayout::FIELD_UINT8:
		case BinaryLayout::FIELD_UINT16:
		case BinaryLayout::FIELD_UINT32:
		case BinaryLayout::FIELD_UINT64: {
			int64_t number = 0;
			if (!_whole_number(p_value, number)) {
				r_message = vformat("The field %s needs a whole number, not %s.", _field_label(p_field), Variant::get_type_name(p_value.get_type()));
				return ERR_INVALID_DATA;
			}
			int64_t low = 0;
			int64_t high = 0;
			switch (BinaryLayout::FieldKind(p_field.kind)) {
				case BinaryLayout::FIELD_INT8:
					low = INT8_MIN;
					high = INT8_MAX;
					break;
				case BinaryLayout::FIELD_INT16:
					low = INT16_MIN;
					high = INT16_MAX;
					break;
				case BinaryLayout::FIELD_INT32:
					low = INT32_MIN;
					high = INT32_MAX;
					break;
				case BinaryLayout::FIELD_UINT8:
					high = UINT8_MAX;
					break;
				case BinaryLayout::FIELD_UINT16:
					high = UINT16_MAX;
					break;
				case BinaryLayout::FIELD_UINT32:
					high = UINT32_MAX;
					break;
				case BinaryLayout::FIELD_UINT64:
					high = INT64_MAX;
					break;
				default:
					low = INT64_MIN;
					high = INT64_MAX;
					break;
			}
			if (number < low || number > high) {
				r_message = vformat("The value %d does not fit the field %s.", number, _field_label(p_field));
				return ERR_INVALID_DATA;
			}
			switch (p_field.size) {
				case 1:
					p_destination[0] = uint8_t(number);
					break;
				case 2:
					encode_uint16(uint16_t(number), p_destination);
					break;
				case 4:
					encode_uint32(uint32_t(number), p_destination);
					break;
				default:
					encode_uint64(uint64_t(number), p_destination);
					break;
			}
			return OK;
		}
		case BinaryLayout::FIELD_FLOAT32:
		case BinaryLayout::FIELD_FLOAT64: {
			double number = 0;
			if (!_real_number(p_value, number)) {
				r_message = vformat("The field %s needs a number, not %s.", _field_label(p_field), Variant::get_type_name(p_value.get_type()));
				return ERR_INVALID_DATA;
			}
			if (p_field.kind == BinaryLayout::FIELD_FLOAT64) {
				encode_double(number, p_destination);
			} else if (!_put_part(number, p_destination)) {
				r_message = vformat("The value %s is too large for the field %s.", String::num(number), _field_label(p_field));
				return ERR_INVALID_DATA;
			}
			return OK;
		}
		case BinaryLayout::FIELD_BOOL: {
			if (p_value.get_type() != Variant::BOOL) {
				r_message = vformat("The field %s needs true or false, not %s.", _field_label(p_field), Variant::get_type_name(p_value.get_type()));
				return ERR_INVALID_DATA;
			}
			p_destination[0] = bool(p_value) ? 1 : 0;
			return OK;
		}
		case BinaryLayout::FIELD_OBJECT: {
			// The presence byte: null or false is no object.
			if (p_value.get_type() != Variant::NIL && p_value.get_type() != Variant::BOOL) {
				r_message = vformat("The field %s is the presence of an object: true, false or null, not %s.", _field_label(p_field), Variant::get_type_name(p_value.get_type()));
				return ERR_INVALID_DATA;
			}
			p_destination[0] = (p_value.get_type() == Variant::BOOL && bool(p_value)) ? 1 : 0;
			return OK;
		}
		case BinaryLayout::FIELD_TEXT: {
			String text;
			switch (p_value.get_type()) {
				case Variant::NIL:
					return OK;
				case Variant::STRING:
				case Variant::STRING_NAME:
				case Variant::NODE_PATH:
					text = p_value;
					break;
				default:
					r_message = vformat("The field %s needs a text, not %s.", _field_label(p_field), Variant::get_type_name(p_value.get_type()));
					return ERR_INVALID_DATA;
			}
			const CharString utf8 = text.utf8();
			int length = utf8.length();
			if (length > 0 && memchr(utf8.get_data(), 0, length) != nullptr) {
				r_message = vformat("The text of the field %s holds U+0000, which ends a text in the file.", _field_label(p_field));
				return ERR_INVALID_DATA;
			}
			if (length > int(p_field.size)) {
				if (!p_truncate) {
					r_message = vformat("The text needs %d bytes, the field %s has %d (set BinaryLayout.truncate to cut it).", length, _field_label(p_field), int(p_field.size));
					return ERR_INVALID_DATA;
				}
				length = p_field.size;
				// Cut at the border of a character: never inside a UTF-8 sequence.
				while (length > 0 && (uint8_t(utf8[length]) & 0xC0) == 0x80) {
					length--;
				}
			}
			memcpy(p_destination, utf8.get_data(), length);
			return OK;
		}
		case BinaryLayout::FIELD_VECTOR2:
		case BinaryLayout::FIELD_VECTOR3:
		case BinaryLayout::FIELD_COLOR: {
			double parts[4] = { 0, 0, 0, 0 };
			int count = 0;
			if (p_field.kind == BinaryLayout::FIELD_VECTOR2 && p_value.get_type() == Variant::VECTOR2) {
				const Vector2 v = p_value;
				parts[0] = v.x;
				parts[1] = v.y;
				count = 2;
			} else if (p_field.kind == BinaryLayout::FIELD_VECTOR3 && p_value.get_type() == Variant::VECTOR3) {
				const Vector3 v = p_value;
				parts[0] = v.x;
				parts[1] = v.y;
				parts[2] = v.z;
				count = 3;
			} else if (p_field.kind == BinaryLayout::FIELD_COLOR && p_value.get_type() == Variant::COLOR) {
				const Color c = p_value;
				parts[0] = c.r;
				parts[1] = c.g;
				parts[2] = c.b;
				parts[3] = c.a;
				count = 4;
			} else if (p_field.kind == BinaryLayout::FIELD_COLOR && p_value.get_type() == Variant::STRING && Color::html_is_valid(String(p_value))) {
				const Color c = Color::html(String(p_value));
				parts[0] = c.r;
				parts[1] = c.g;
				parts[2] = c.b;
				parts[3] = c.a;
				count = 4;
			} else if (p_value.get_type() == Variant::DICTIONARY) {
				// The parts as a plain value: { x, y }, { x, y, z } or { r, g, b, a }.
				static const char *names[3][4] = { { "x", "y", nullptr, nullptr }, { "x", "y", "z", nullptr }, { "r", "g", "b", "a" } };
				const int row = p_field.kind == BinaryLayout::FIELD_VECTOR2 ? 0 : (p_field.kind == BinaryLayout::FIELD_VECTOR3 ? 1 : 2);
				const Dictionary dictionary = p_value;
				const int wanted = row == 0 ? 2 : (row == 1 ? 3 : 4);
				for (int i = 0; i < wanted; i++) {
					if (!dictionary.has(names[row][i]) || !_real_number(dictionary[names[row][i]], parts[i])) {
						r_message = vformat("The field %s needs a %s, or a Dictionary with its parts as numbers.", _field_label(p_field), BinaryLayout::get_kind_name(BinaryLayout::FieldKind(p_field.kind)));
						return ERR_INVALID_DATA;
					}
				}
				count = wanted;
			}
			if (count == 0) {
				r_message = vformat("The field %s needs a %s, not %s.", _field_label(p_field), BinaryLayout::get_kind_name(BinaryLayout::FieldKind(p_field.kind)), Variant::get_type_name(p_value.get_type()));
				return ERR_INVALID_DATA;
			}
			for (int i = 0; i < count; i++) {
				if (!_put_part(parts[i], p_destination + i * 4)) {
					r_message = vformat("A part of the value is too large for the field %s.", _field_label(p_field));
					return ERR_INVALID_DATA;
				}
			}
			return OK;
		}
	}
	return ERR_BUG;
}

Error BinaryRecordCodec::decode_field(const BinaryLayout::Field &p_field, const uint8_t *p_source, Variant &r_value, String &r_message) {
	switch (BinaryLayout::FieldKind(p_field.kind)) {
		case BinaryLayout::FIELD_INT8:
			r_value = int64_t(int8_t(p_source[0]));
			return OK;
		case BinaryLayout::FIELD_INT16:
			r_value = int64_t(int16_t(decode_uint16(p_source)));
			return OK;
		case BinaryLayout::FIELD_INT32:
			r_value = int64_t(int32_t(decode_uint32(p_source)));
			return OK;
		case BinaryLayout::FIELD_INT64:
			r_value = int64_t(decode_uint64(p_source));
			return OK;
		case BinaryLayout::FIELD_UINT8:
			r_value = int64_t(p_source[0]);
			return OK;
		case BinaryLayout::FIELD_UINT16:
			r_value = int64_t(decode_uint16(p_source));
			return OK;
		case BinaryLayout::FIELD_UINT32:
			r_value = int64_t(decode_uint32(p_source));
			return OK;
		case BinaryLayout::FIELD_UINT64: {
			const uint64_t number = decode_uint64(p_source);
			if (number > uint64_t(INT64_MAX)) {
				r_message = vformat("The value of the field %s is above the largest int (9223372036854775807).", _field_label(p_field));
				return ERR_INVALID_DATA;
			}
			r_value = int64_t(number);
			return OK;
		}
		case BinaryLayout::FIELD_FLOAT32:
			r_value = double(decode_float(p_source));
			return OK;
		case BinaryLayout::FIELD_FLOAT64:
			r_value = decode_double(p_source);
			return OK;
		case BinaryLayout::FIELD_BOOL:
			if (p_source[0] > 1) {
				r_message = vformat("The byte of the bool field %s is %d, not 0 or 1.", _field_label(p_field), int(p_source[0]));
				return ERR_INVALID_DATA;
			}
			r_value = p_source[0] == 1;
			return OK;
		case BinaryLayout::FIELD_OBJECT:
			if (p_source[0] > 1) {
				r_message = vformat("The presence byte of the field %s is %d, not 0 or 1.", _field_label(p_field), int(p_source[0]));
				return ERR_INVALID_DATA;
			}
			// An object that is there is `true`; its fields follow with dotted names. No object is null.
			r_value = p_source[0] == 1 ? Variant(true) : Variant();
			return OK;
		case BinaryLayout::FIELD_TEXT: {
			// The text ends at the first zero byte; a text of exactly `size` bytes has none.
			int length = 0;
			while (length < int(p_field.size) && p_source[length] != 0) {
				length++;
			}
			String text;
			if (length > 0) {
				const Error err = text.append_utf8((const char *)p_source, length);
				if (err != OK) {
					r_message = vformat("The text of the field %s is no valid UTF-8.", _field_label(p_field));
					return ERR_INVALID_DATA;
				}
			}
			r_value = text;
			return OK;
		}
		case BinaryLayout::FIELD_VECTOR2:
			r_value = Vector2(decode_float(p_source), decode_float(p_source + 4));
			return OK;
		case BinaryLayout::FIELD_VECTOR3:
			r_value = Vector3(decode_float(p_source), decode_float(p_source + 4), decode_float(p_source + 8));
			return OK;
		case BinaryLayout::FIELD_COLOR:
			r_value = Color(decode_float(p_source), decode_float(p_source + 4), decode_float(p_source + 8), decode_float(p_source + 12));
			return OK;
	}
	return ERR_BUG;
}
