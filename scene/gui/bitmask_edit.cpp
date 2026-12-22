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

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

// The bit inside its 64-bit number: bits 1 and 65 are both the lowest one.
static uint64_t _get_bit(int p_bit_number) {
	return uint64_t(1) << ((p_bit_number - 1) % 64);
}

bool BitmaskEdit::_is_bit_number_valid(int p_bit_number) const {
	ERR_FAIL_COND_V_MSG(p_bit_number < 1 || p_bit_number > bit_count, false, vformat("Bit number must be between 1 and %d inclusive, but is %d.", bit_count, p_bit_number));
	return true;
}

String BitmaskEdit::_get_name_from_setting(int p_bit_number) const {
	if (names_setting.is_empty()) {
		return String();
	}
	const ProjectSettings *settings = ProjectSettings::get_singleton();

	// One setting with a list of texts.
	if (settings->has_setting(names_setting)) {
		const Variant names = settings->get_setting_with_override(names_setting);
		if (names.get_type() == Variant::PACKED_STRING_ARRAY) {
			const PackedStringArray list = names;
			return p_bit_number <= list.size() ? list[p_bit_number - 1] : String();
		}
		if (names.get_type() == Variant::ARRAY) {
			const Array list = names;
			return p_bit_number <= list.size() && list[p_bit_number - 1].is_string() ? String(list[p_bit_number - 1]) : String();
		}
	}

	// A group with one setting per bit.
	const String layer_setting = vformat("%s/layer_%d", names_setting, p_bit_number);
	if (settings->has_setting(layer_setting)) {
		const Variant layer_name = settings->get_setting_with_override(layer_setting);
		return layer_name.is_string() ? String(layer_name) : String();
	}
	return String();
}

String BitmaskEdit::_get_name(int p_bit_number) const {
	if (p_bit_number <= bit_names.size() && !bit_names[p_bit_number - 1].is_empty()) {
		return bit_names[p_bit_number - 1];
	}
	return _get_name_from_setting(p_bit_number);
}

LocalVector<int> BitmaskEdit::_get_shown_bits() const {
	LocalVector<int> shown_bits;
	for (int i = 1; i <= bit_count; i++) {
		if (unnamed_bits_visible || !_get_name(i).is_empty()) {
			shown_bits.push_back(i);
		}
	}
	return shown_bits;
}

void BitmaskEdit::_project_settings_changed() {
	if (!names_setting.is_empty()) {
		update_configuration_warnings();
	}
}

void BitmaskEdit::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			ProjectSettings::get_singleton()->connect(SNAME("settings_changed"), callable_mp(this, &BitmaskEdit::_project_settings_changed));
		} break;

		case NOTIFICATION_EXIT_TREE: {
			ProjectSettings::get_singleton()->disconnect(SNAME("settings_changed"), callable_mp(this, &BitmaskEdit::_project_settings_changed));
		} break;
	}
}

void BitmaskEdit::set_bit_count(int p_bit_count) {
	ERR_FAIL_COND_MSG(p_bit_count < 1 || p_bit_count > MAX_BIT_COUNT, vformat("Bit count must be between 1 and %d inclusive, but is %d.", MAX_BIT_COUNT, p_bit_count));
	if (bit_count == p_bit_count) {
		return;
	}
	bit_count = p_bit_count;
	notify_property_list_changed(); // The inspector shows high_value only above 64 bits.
	update_configuration_warnings();
}

int BitmaskEdit::get_bit_count() const {
	return bit_count;
}

void BitmaskEdit::set_bit_names(const PackedStringArray &p_bit_names) {
	bit_names = p_bit_names;
	update_configuration_warnings();
}

PackedStringArray BitmaskEdit::get_bit_names() const {
	return bit_names;
}

void BitmaskEdit::set_names_setting(const String &p_names_setting) {
	names_setting = p_names_setting;
	update_configuration_warnings();
}

String BitmaskEdit::get_names_setting() const {
	return names_setting;
}

void BitmaskEdit::set_unnamed_bits_visible(bool p_visible) {
	unnamed_bits_visible = p_visible;
	update_configuration_warnings();
}

bool BitmaskEdit::are_unnamed_bits_visible() const {
	return unnamed_bits_visible;
}

String BitmaskEdit::get_bit_name(int p_bit_number) const {
	if (!_is_bit_number_valid(p_bit_number)) {
		return String();
	}
	return _get_name(p_bit_number);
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

PackedStringArray BitmaskEdit::get_configuration_warnings() const {
	PackedStringArray warnings = Control::get_configuration_warnings();

	if (!names_setting.is_empty()) {
		bool has_names = false;
		for (int i = 1; i <= MAX_BIT_COUNT && !has_names; i++) {
			has_names = !_get_name_from_setting(i).is_empty();
		}
		if (!has_names) {
			warnings.push_back(vformat(RTR("The project setting \"%s\" has no names. The cells show numbers."), names_setting));
		}
	}
	if (_get_shown_bits().is_empty()) {
		warnings.push_back(RTR("No bit has a name, so nothing is shown."));
	}
	return warnings;
}

void BitmaskEdit::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "high_value" && bit_count <= 64) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR; // Hidden bits are still saved.
	}
}

void BitmaskEdit::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bit_count", "value"), &BitmaskEdit::set_bit_count);
	ClassDB::bind_method(D_METHOD("get_bit_count"), &BitmaskEdit::get_bit_count);
	ClassDB::bind_method(D_METHOD("set_bit_names", "value"), &BitmaskEdit::set_bit_names);
	ClassDB::bind_method(D_METHOD("get_bit_names"), &BitmaskEdit::get_bit_names);
	ClassDB::bind_method(D_METHOD("set_names_setting", "value"), &BitmaskEdit::set_names_setting);
	ClassDB::bind_method(D_METHOD("get_names_setting"), &BitmaskEdit::get_names_setting);
	ClassDB::bind_method(D_METHOD("set_unnamed_bits_visible", "value"), &BitmaskEdit::set_unnamed_bits_visible);
	ClassDB::bind_method(D_METHOD("are_unnamed_bits_visible"), &BitmaskEdit::are_unnamed_bits_visible);
	ClassDB::bind_method(D_METHOD("set_value", "value"), &BitmaskEdit::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &BitmaskEdit::get_value);
	ClassDB::bind_method(D_METHOD("set_high_value", "value"), &BitmaskEdit::set_high_value);
	ClassDB::bind_method(D_METHOD("get_high_value"), &BitmaskEdit::get_high_value);

	ClassDB::bind_method(D_METHOD("get_bit_name", "bit_number"), &BitmaskEdit::get_bit_name);
	ClassDB::bind_method(D_METHOD("set_bit_value", "bit_number", "value"), &BitmaskEdit::set_bit_value);
	ClassDB::bind_method(D_METHOD("get_bit_value", "bit_number"), &BitmaskEdit::get_bit_value);
	ClassDB::bind_method(D_METHOD("set_bit_mixed", "bit_number", "mixed"), &BitmaskEdit::set_bit_mixed);
	ClassDB::bind_method(D_METHOD("is_bit_mixed", "bit_number"), &BitmaskEdit::is_bit_mixed);
	ClassDB::bind_method(D_METHOD("show_values", "values"), &BitmaskEdit::show_values);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "bit_count", PROPERTY_HINT_RANGE, "1,128,1"), "set_bit_count", "get_bit_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "high_value"), "set_high_value", "get_high_value");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "bit_names"), "set_bit_names", "get_bit_names");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "names_setting", PROPERTY_HINT_ENUM_SUGGESTION, "layer_names/2d_render,layer_names/2d_physics,layer_names/2d_navigation,layer_names/3d_render,layer_names/3d_physics,layer_names/3d_navigation,layer_names/avoidance"), "set_names_setting", "get_names_setting");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "unnamed_bits_visible"), "set_unnamed_bits_visible", "are_unnamed_bits_visible");

	ADD_SIGNAL(MethodInfo("bit_toggled", PropertyInfo(Variant::INT, "bit_number"), PropertyInfo(Variant::BOOL, "toggled_on")));
	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::INT, "value")));
}
