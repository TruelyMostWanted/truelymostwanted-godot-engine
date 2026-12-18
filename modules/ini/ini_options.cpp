/**************************************************************************/
/*  ini_options.cpp                                                       */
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

#include "ini_options.h"

#include "core/config/project_settings.h"
#include "core/io/data_mapper.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

Mutex INIOptions::default_mutex;
Ref<INIOptions> INIOptions::default_options;

void INIOptions::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::BOOL, SETTING_BLANK_LINE), true);
}

void INIOptions::register_default_watch() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && !settings->is_connected("settings_changed", callable_mp_static(&INIOptions::_settings_changed))) {
		settings->connect("settings_changed", callable_mp_static(&INIOptions::_settings_changed));
	}
}

void INIOptions::unregister_default_watch() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->is_connected("settings_changed", callable_mp_static(&INIOptions::_settings_changed))) {
		settings->disconnect("settings_changed", callable_mp_static(&INIOptions::_settings_changed));
	}
	MutexLock lock(default_mutex);
	default_options.unref();
}

void INIOptions::_settings_changed() {
	MutexLock lock(default_mutex);
	default_options.unref();
}

Ref<INIOptions> INIOptions::create_from_project_settings() {
	Ref<INIOptions> options;
	options.instantiate();
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr) {
		options->blank_line = settings->get_setting_with_override(SETTING_BLANK_LINE);
	}
	options->mapping = DataMapperOptions::create_from_project_settings();
	return options;
}

Ref<INIOptions> INIOptions::get_default() {
	MutexLock lock(default_mutex);
	if (default_options.is_null()) {
		default_options = create_from_project_settings();
	}
	return default_options;
}

Ref<INIOptions> INIOptions::resolve(const Ref<INIOptions> &p_options) {
	return p_options.is_valid() ? p_options : get_default();
}

void INIOptions::set_entry_name(const String &p_name) {
	entry_name = p_name;
	emit_changed();
}

String INIOptions::get_entry_name() const {
	return entry_name;
}

void INIOptions::set_blank_line(bool p_blank_line) {
	blank_line = p_blank_line;
	emit_changed();
}

bool INIOptions::is_blank_line() const {
	return blank_line;
}

void INIOptions::set_layout(const Ref<DataLayout> &p_layout) {
	layout = p_layout;
	emit_changed();
}

Ref<DataLayout> INIOptions::get_layout() const {
	return layout;
}

void INIOptions::set_build_on_worker(bool p_enabled) {
	build_on_worker = p_enabled;
	emit_changed();
}

bool INIOptions::is_build_on_worker() const {
	return build_on_worker;
}

void INIOptions::set_mapping(const Ref<DataMapperOptions> &p_mapping) {
	if (p_mapping.is_valid()) {
		mapping = p_mapping;
	} else {
		mapping.instantiate();
	}
	emit_changed();
}

Ref<DataMapperOptions> INIOptions::get_mapping() const {
	return mapping;
}

DataMapper::Settings INIOptions::get_mapper_settings() const {
	DataMapper::Settings settings;
	if (mapping.is_valid()) {
		settings.enum_form = mapping->get_enum_form();
		settings.color_form = mapping->get_color_form();
		settings.name_case = mapping->get_name_case();
		settings.selection = mapping->get_selection().ptr();
	}
	return settings;
}

void INIOptions::_bind_methods() {
	ClassDB::bind_static_method("INIOptions", D_METHOD("create_from_project_settings"), &INIOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_entry_name", "name"), &INIOptions::set_entry_name);
	ClassDB::bind_method(D_METHOD("get_entry_name"), &INIOptions::get_entry_name);
	ClassDB::bind_method(D_METHOD("set_blank_line", "blank_line"), &INIOptions::set_blank_line);
	ClassDB::bind_method(D_METHOD("is_blank_line"), &INIOptions::is_blank_line);
	ClassDB::bind_method(D_METHOD("set_layout", "layout"), &INIOptions::set_layout);
	ClassDB::bind_method(D_METHOD("get_layout"), &INIOptions::get_layout);
	ClassDB::bind_method(D_METHOD("set_build_on_worker", "enabled"), &INIOptions::set_build_on_worker);
	ClassDB::bind_method(D_METHOD("is_build_on_worker"), &INIOptions::is_build_on_worker);
	ClassDB::bind_method(D_METHOD("set_mapping", "mapping"), &INIOptions::set_mapping);
	ClassDB::bind_method(D_METHOD("get_mapping"), &INIOptions::get_mapping);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_PLACEHOLDER_TEXT, "Sections [0], [1], ..."), "set_entry_name", "get_entry_name");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "blank_line"), "set_blank_line", "is_blank_line");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "layout", PROPERTY_HINT_RESOURCE_TYPE, "DataLayout"), "set_layout", "get_layout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "build_on_worker"), "set_build_on_worker", "is_build_on_worker");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mapping", PROPERTY_HINT_RESOURCE_TYPE, "DataMapperOptions", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_mapping", "get_mapping");
	// Documented as null: an instantiated object default is not allowed (ClassDB warns); the getter never returns null.
	ClassDB::set_property_default_value(get_class_static(), "mapping", Variant());
}

INIOptions::INIOptions() {
	mapping.instantiate();
}
