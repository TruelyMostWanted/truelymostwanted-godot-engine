/**************************************************************************/
/*  bitmask_edit.cpp                                                      */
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

#include "bitmask_edit.h"

#include "core/object/class_db.h"

// The bit inside its 64-bit number: bits 1 and 65 are both the lowest one.
static uint64_t _get_bit(int p_bit_number) {
	return uint64_t(1) << ((p_bit_number - 1) % 64);
}

bool BitmaskEdit::_is_bit_number_valid(int p_bit_number) const {
	ERR_FAIL_COND_V_MSG(p_bit_number < 1 || p_bit_number > bit_count, false, vformat("Bit number must be between 1 and %d inclusive, but is %d.", bit_count, p_bit_number));
	return true;
}

void BitmaskEdit::set_bit_count(int p_bit_count) {
	ERR_FAIL_COND_MSG(p_bit_count < 1 || p_bit_count > MAX_BIT_COUNT, vformat("Bit count must be between 1 and %d inclusive, but is %d.", MAX_BIT_COUNT, p_bit_count));
	if (bit_count == p_bit_count) {
		return;
	}
	bit_count = p_bit_count;
	notify_property_list_changed(); // The inspector shows high_value only above 64 bits.
}

int BitmaskEdit::get_bit_count() const {
	return bit_count;
}

void BitmaskEdit::set_value(int64_t p_value) {
	value = uint64_t(p_value);
	mixed_bits = 0;
}

int64_t BitmaskEdit::get_value() const {
	return int64_t(value);
}

void BitmaskEdit::set_high_value(int64_t p_high_value) {
	high_value = uint64_t(p_high_value);
	high_mixed_bits = 0;
}

int64_t BitmaskEdit::get_high_value() const {
	return int64_t(high_value);
}

void BitmaskEdit::set_bit_value(int p_bit_number, bool p_value) {
	if (!_is_bit_number_valid(p_bit_number)) {
		return;
	}
	uint64_t &bits = p_bit_number > 64 ? high_value : value;
	uint64_t &mixed = p_bit_number > 64 ? high_mixed_bits : mixed_bits;
	const uint64_t bit = _get_bit(p_bit_number);
	if (p_value) {
		bits |= bit;
	} else {
		bits &= ~bit;
	}
	mixed &= ~bit;
}

bool BitmaskEdit::get_bit_value(int p_bit_number) const {
	if (!_is_bit_number_valid(p_bit_number)) {
		return false;
	}
	return (p_bit_number > 64 ? high_value : value) & _get_bit(p_bit_number);
}

void BitmaskEdit::set_bit_mixed(int p_bit_number, bool p_mixed) {
	if (!_is_bit_number_valid(p_bit_number)) {
		return;
	}
	uint64_t &bits = p_bit_number > 64 ? high_value : value;
	uint64_t &mixed = p_bit_number > 64 ? high_mixed_bits : mixed_bits;
	const uint64_t bit = _get_bit(p_bit_number);
	if (p_mixed) {
		mixed |= bit;
		bits &= ~bit;
	} else {
		mixed &= ~bit; // A mixed bit is already off in the value.
	}
}

bool BitmaskEdit::is_bit_mixed(int p_bit_number) const {
	if (!_is_bit_number_valid(p_bit_number)) {
		return false;
	}
	return (p_bit_number > 64 ? high_mixed_bits : mixed_bits) & _get_bit(p_bit_number);
}

void BitmaskEdit::show_values(const PackedInt64Array &p_values) {
	uint64_t on_in_all = p_values.is_empty() ? 0 : UINT64_MAX;
	uint64_t on_in_any = 0;
	for (const int64_t unit_value : p_values) {
		on_in_all &= uint64_t(unit_value);
		on_in_any |= uint64_t(unit_value);
	}
	value = on_in_all;
	mixed_bits = on_in_any & ~on_in_all;
}

void BitmaskEdit::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "high_value" && bit_count <= 64) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR; // Hidden bits are still saved.
	}
}

void BitmaskEdit::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bit_count", "value"), &BitmaskEdit::set_bit_count);
	ClassDB::bind_method(D_METHOD("get_bit_count"), &BitmaskEdit::get_bit_count);
	ClassDB::bind_method(D_METHOD("set_value", "value"), &BitmaskEdit::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &BitmaskEdit::get_value);
	ClassDB::bind_method(D_METHOD("set_high_value", "value"), &BitmaskEdit::set_high_value);
	ClassDB::bind_method(D_METHOD("get_high_value"), &BitmaskEdit::get_high_value);

	ClassDB::bind_method(D_METHOD("set_bit_value", "bit_number", "value"), &BitmaskEdit::set_bit_value);
	ClassDB::bind_method(D_METHOD("get_bit_value", "bit_number"), &BitmaskEdit::get_bit_value);
	ClassDB::bind_method(D_METHOD("set_bit_mixed", "bit_number", "mixed"), &BitmaskEdit::set_bit_mixed);
	ClassDB::bind_method(D_METHOD("is_bit_mixed", "bit_number"), &BitmaskEdit::is_bit_mixed);
	ClassDB::bind_method(D_METHOD("show_values", "values"), &BitmaskEdit::show_values);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "bit_count", PROPERTY_HINT_RANGE, "1,128,1"), "set_bit_count", "get_bit_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "high_value"), "set_high_value", "get_high_value");

	ADD_SIGNAL(MethodInfo("bit_toggled", PropertyInfo(Variant::INT, "bit_number"), PropertyInfo(Variant::BOOL, "toggled_on")));
	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::INT, "value")));
}
