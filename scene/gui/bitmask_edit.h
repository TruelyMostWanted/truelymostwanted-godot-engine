/**************************************************************************/
/*  bitmask_edit.h                                                        */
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

#pragma once

#include "scene/gui/control.h"

// Holds up to 128 bit flags for the player to switch (#946).
// Bits are numbered from 1, as in set_collision_layer_value().
class BitmaskEdit : public Control {
	GDCLASS(BitmaskEdit, Control);

	static constexpr int MAX_BIT_COUNT = 128;

	// Bits 1 to 64, the lowest first. The high ones are bits 65 to 128.
	uint64_t value = 0;
	uint64_t high_value = 0;
	// 1 means mixed, the same bit in the value is then 0. Not saved.
	uint64_t mixed_bits = 0;
	uint64_t high_mixed_bits = 0;

	String names_setting;
	PackedStringArray bit_names;

	int32_t bit_count = 32;
	bool unnamed_bits_visible = true;

	bool _is_bit_number_valid(int p_bit_number) const;

	String _get_name_from_setting(int p_bit_number) const;
	// Without the check of the number.
	String _get_name(int p_bit_number) const;
	// The numbers of the bits that have a cell, in the order of the cells.
	LocalVector<int> _get_shown_bits() const;

	void _project_settings_changed();

protected:
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();

public:
	void set_bit_count(int p_bit_count);
	int get_bit_count() const;

	void set_bit_names(const PackedStringArray &p_bit_names);
	PackedStringArray get_bit_names() const;

	void set_names_setting(const String &p_names_setting);
	String get_names_setting() const;

	void set_unnamed_bits_visible(bool p_visible);
	bool are_unnamed_bits_visible() const;

	String get_bit_name(int p_bit_number) const;

	void set_value(int64_t p_value);
	int64_t get_value() const;

	void set_high_value(int64_t p_high_value);
	int64_t get_high_value() const;

	void set_bit_value(int p_bit_number, bool p_value);
	bool get_bit_value(int p_bit_number) const;

	void set_bit_mixed(int p_bit_number, bool p_mixed);
	bool is_bit_mixed(int p_bit_number) const;

	void show_values(const PackedInt64Array &p_values);

	PackedStringArray get_configuration_warnings() const override;
};
