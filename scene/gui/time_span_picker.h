/**************************************************************************/
/*  time_span_picker.h                                                    */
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

#include "scene/gui/box_container.h"

class PickerNumberField;

// Lets the player set a duration with one number field per unit, within limits (#2103).
// The fields show the size of the duration, its sign is kept apart. One function splits it into the numbers of the
// visible fields, one puts it together again.
class TimeSpanPicker : public VBoxContainer {
	GDCLASS(TimeSpanPicker, VBoxContainer);

	enum Unit {
		UNIT_DAYS,
		UNIT_HOURS,
		UNIT_MINUTES,
		UNIT_SECONDS,
		UNIT_MILLISECONDS,
		UNIT_MAX,
	};

	static constexpr int64_t UNIT_MICROSECONDS[UNIT_MAX] = { 86400000000, 3600000000, 60000000, 1000000, 1000 };

	struct ThemeCache {
		int buttons_height = 0;
	} theme_cache;

	HBoxContainer *fields_box = nullptr;
	PickerNumberField *fields[UNIT_MAX] = {};

	TimeSpan value;
	TimeSpan min_value;
	TimeSpan max_value = TimeSpan(999, 23, 59, 59, 999);
	bool editable = true;
	bool changing_visibility = false; // A field that is hidden while the player types reports its number.

	static uint64_t _get_magnitude(const TimeSpan &p_value);
	bool _is_negative() const;
	// Too large a magnitude gives the longest duration of this sign.
	TimeSpan _compose(uint64_t p_magnitude) const;
	// Returns the part that the visible fields show.
	uint64_t _split(uint64_t p_magnitude, int64_t (&r_numbers)[UNIT_MAX]) const;
	// Returns false if the step would go below 0 or leave the limits.
	bool _get_stepped_value(Unit p_unit, int p_direction, TimeSpan &r_value) const;

	void _update_fields();
	void _update_max_numbers();
	void _change_value(const TimeSpan &p_value);
	void _number_submitted(int64_t p_number, int p_unit);
	void _stepped(int p_direction, int p_unit);

	void _set_unit_visible(Unit p_unit, bool p_visible);
	bool _is_unit_visible(Unit p_unit) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_value(const TimeSpan &p_value);
	TimeSpan get_value() const;
	void set_min_value(const TimeSpan &p_min_value);
	TimeSpan get_min_value() const;
	void set_max_value(const TimeSpan &p_max_value);
	TimeSpan get_max_value() const;
	void set_editable(bool p_editable);
	bool is_editable() const;
	void set_days_visible(bool p_visible);
	bool are_days_visible() const;
	void set_hours_visible(bool p_visible);
	bool are_hours_visible() const;
	void set_minutes_visible(bool p_visible);
	bool are_minutes_visible() const;
	void set_seconds_visible(bool p_visible);
	bool are_seconds_visible() const;
	void set_milliseconds_visible(bool p_visible);
	bool are_milliseconds_visible() const;

	void focus_first_field();

	PackedStringArray get_configuration_warnings() const override;

	TimeSpanPicker();
};
