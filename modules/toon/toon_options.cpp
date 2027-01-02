/**************************************************************************/
/*  toon_options.cpp                                                      */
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

#include "toon_options.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

void TOONOptions::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_SEPARATOR, PROPERTY_HINT_ENUM, "Comma,Tab,Pipe"), int(SEPARATOR_COMMA));
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_INDENT_WIDTH, PROPERTY_HINT_RANGE, "1,8,1"), 2);
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::BOOL, SETTING_CHECK_COUNTS), true);
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && !settings->is_connected("settings_changed", callable_mp_static(&TOONOptions::_settings_changed))) {
		settings->connect("settings_changed", callable_mp_static(&TOONOptions::_settings_changed));
	}
}

void TOONOptions::unregister_settings() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->is_connected("settings_changed", callable_mp_static(&TOONOptions::_settings_changed))) {
		settings->disconnect("settings_changed", callable_mp_static(&TOONOptions::_settings_changed));
	}
	MutexLock lock(default_mutex);
	default_options.unref();
	default_valid = false;
}

void TOONOptions::_settings_changed() {
	MutexLock lock(default_mutex);
	default_valid = false;
}

Ref<TOONOptions> TOONOptions::create_from_project_settings() {
	Ref<TOONOptions> options;
	options.instantiate();
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr) {
		options->separator = SeparatorStyle(CLAMP(int(settings->get_setting_with_override(SETTING_SEPARATOR)), 0, int(SEPARATOR_PIPE)));
		options->indent_width = CLAMP(int(settings->get_setting_with_override(SETTING_INDENT_WIDTH)), MIN_INDENT_WIDTH, MAX_INDENT_WIDTH);
		options->check_counts = bool(settings->get_setting_with_override(SETTING_CHECK_COUNTS));
	}
	options->mapping = DataMapperOptions::create_from_project_settings();
	return options;
}

Ref<TOONOptions> TOONOptions::get_default() {
	MutexLock lock(default_mutex);
	if (default_options.is_null() || !default_valid) {
		default_options = create_from_project_settings();
		default_valid = true;
	}
	return default_options;
}

Ref<TOONOptions> TOONOptions::resolve(const Ref<TOONOptions> &p_options) {
	return p_options.is_valid() ? p_options : get_default();
}

Ref<TOONOptions> TOONOptions::copy_for_request(const Ref<TOONOptions> &p_options) {
	const Ref<TOONOptions> source = resolve(p_options);
	return Ref<TOONOptions>(source->duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL));
}

void TOONOptions::set_entry_name(const String &p_name) {
	name = p_name;
	emit_changed();
}

void TOONOptions::set_separator(SeparatorStyle p_separator) {
	ERR_FAIL_COND_MSG(int(p_separator) < 0 || int(p_separator) > int(SEPARATOR_PIPE), "TOONOptions.separator takes SEPARATOR_COMMA, SEPARATOR_TAB or SEPARATOR_PIPE.");
	separator = p_separator;
	emit_changed();
}

char32_t TOONOptions::get_separator_char() const {
	return separator == SEPARATOR_TAB ? U'\t' : (separator == SEPARATOR_PIPE ? U'|' : U',');
}

void TOONOptions::set_indent_width(int p_width) {
	ERR_FAIL_COND_MSG(p_width < MIN_INDENT_WIDTH || p_width > MAX_INDENT_WIDTH, vformat("TOONOptions.indent_width takes %d to %d spaces, TOON allows no tabs.", MIN_INDENT_WIDTH, MAX_INDENT_WIDTH));
	indent_width = p_width;
	emit_changed();
}

void TOONOptions::set_check_counts(bool p_enabled) {
	check_counts = p_enabled;
	emit_changed();
}

void TOONOptions::set_layout(const Ref<DataLayout> &p_layout) {
	layout = p_layout;
	emit_changed();
}

void TOONOptions::set_build_on_worker(bool p_enabled) {
	build_on_worker = p_enabled;
	emit_changed();
}

void TOONOptions::set_mapping(const Ref<DataMapperOptions> &p_mapping) {
	if (p_mapping.is_valid()) {
		mapping = p_mapping;
	} else {
		mapping.instantiate();
	}
	emit_changed();
}

void TOONOptions::_bind_methods() {
	ClassDB::bind_static_method("TOONOptions", D_METHOD("create_from_project_settings"), &TOONOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_entry_name", "name"), &TOONOptions::set_entry_name);
	ClassDB::bind_method(D_METHOD("get_entry_name"), &TOONOptions::get_entry_name);
	ClassDB::bind_method(D_METHOD("set_separator", "separator"), &TOONOptions::set_separator);
	ClassDB::bind_method(D_METHOD("get_separator"), &TOONOptions::get_separator);
	ClassDB::bind_method(D_METHOD("set_indent_width", "width"), &TOONOptions::set_indent_width);
	ClassDB::bind_method(D_METHOD("get_indent_width"), &TOONOptions::get_indent_width);
	ClassDB::bind_method(D_METHOD("set_check_counts", "enabled"), &TOONOptions::set_check_counts);
	ClassDB::bind_method(D_METHOD("is_checking_counts"), &TOONOptions::is_checking_counts);
	ClassDB::bind_method(D_METHOD("set_layout", "layout"), &TOONOptions::set_layout);
	ClassDB::bind_method(D_METHOD("get_layout"), &TOONOptions::get_layout);
	ClassDB::bind_method(D_METHOD("set_build_on_worker", "enabled"), &TOONOptions::set_build_on_worker);
	ClassDB::bind_method(D_METHOD("is_build_on_worker"), &TOONOptions::is_build_on_worker);
	ClassDB::bind_method(D_METHOD("set_mapping", "mapping"), &TOONOptions::set_mapping);
	ClassDB::bind_method(D_METHOD("get_mapping"), &TOONOptions::get_mapping);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_PLACEHOLDER_TEXT, "The top of the file is the list"), "set_entry_name", "get_entry_name");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "separator", PROPERTY_HINT_ENUM, "Comma,Tab,Pipe"), "set_separator", "get_separator");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "indent_width", PROPERTY_HINT_RANGE, "1,8,1"), "set_indent_width", "get_indent_width");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "check_counts"), "set_check_counts", "is_checking_counts");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "layout", PROPERTY_HINT_RESOURCE_TYPE, "DataLayout"), "set_layout", "get_layout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "build_on_worker"), "set_build_on_worker", "is_build_on_worker");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mapping", PROPERTY_HINT_RESOURCE_TYPE, "DataMapperOptions", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_mapping", "get_mapping");
	// Documented as null: an instantiated object default is not allowed (ClassDB warns); the getter never returns null.
	ClassDB::set_property_default_value(get_class_static(), "mapping", Variant());

	BIND_ENUM_CONSTANT(SEPARATOR_COMMA);
	BIND_ENUM_CONSTANT(SEPARATOR_TAB);
	BIND_ENUM_CONSTANT(SEPARATOR_PIPE);
}

TOONOptions::TOONOptions() {
	mapping.instantiate();
}
