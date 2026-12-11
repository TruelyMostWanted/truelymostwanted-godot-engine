/**************************************************************************/
/*  toml_options.cpp                                                      */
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

#include "toml_options.h"

#include "core/config/project_settings.h"
#include "core/io/data_mapper.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

Mutex TOMLOptions::default_mutex;
Ref<TOMLOptions> TOMLOptions::default_options;

void TOMLOptions::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::BOOL, SETTING_BLANK_LINE), true);
}

void TOMLOptions::register_default_watch() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && !settings->is_connected("settings_changed", callable_mp_static(&TOMLOptions::_settings_changed))) {
		settings->connect("settings_changed", callable_mp_static(&TOMLOptions::_settings_changed));
	}
}

void TOMLOptions::unregister_default_watch() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->is_connected("settings_changed", callable_mp_static(&TOMLOptions::_settings_changed))) {
		settings->disconnect("settings_changed", callable_mp_static(&TOMLOptions::_settings_changed));
	}
	MutexLock lock(default_mutex);
	default_options.unref();
}

void TOMLOptions::_settings_changed() {
	MutexLock lock(default_mutex);
	default_options.unref();
}

Ref<TOMLOptions> TOMLOptions::create_from_project_settings() {
	Ref<TOMLOptions> options;
	options.instantiate();
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr) {
		options->blank_line = settings->get_setting_with_override(SETTING_BLANK_LINE);
	}
	options->mapping = DataMapperOptions::create_from_project_settings();
	return options;
}

Ref<TOMLOptions> TOMLOptions::get_default() {
	MutexLock lock(default_mutex);
	if (default_options.is_null()) {
		default_options = create_from_project_settings();
	}
	return default_options;
}

Ref<TOMLOptions> TOMLOptions::resolve(const Ref<TOMLOptions> &p_options) {
	return p_options.is_valid() ? p_options : get_default();
}

void TOMLOptions::set_entry_name(const String &p_name) {
	entry_name = p_name;
	emit_changed();
}

String TOMLOptions::get_entry_name() const {
	return entry_name;
}

void TOMLOptions::set_blank_line(bool p_blank_line) {
	blank_line = p_blank_line;
	emit_changed();
}

bool TOMLOptions::is_blank_line() const {
	return blank_line;
}

void TOMLOptions::set_layout(const Ref<DataLayout> &p_layout) {
	layout = p_layout;
	emit_changed();
}

Ref<DataLayout> TOMLOptions::get_layout() const {
	return layout;
}

void TOMLOptions::set_build_on_worker(bool p_enabled) {
	build_on_worker = p_enabled;
	emit_changed();
}

bool TOMLOptions::is_build_on_worker() const {
	return build_on_worker;
}

void TOMLOptions::set_mapping(const Ref<DataMapperOptions> &p_mapping) {
	if (p_mapping.is_valid()) {
		mapping = p_mapping;
	} else {
		mapping.instantiate();
	}
	emit_changed();
}

Ref<DataMapperOptions> TOMLOptions::get_mapping() const {
	return mapping;
}

DataMapper::Settings TOMLOptions::get_mapper_settings() const {
	DataMapper::Settings settings;
	if (mapping.is_valid()) {
		settings.enum_form = mapping->get_enum_form();
		settings.color_form = mapping->get_color_form();
		settings.name_case = mapping->get_name_case();
		settings.selection = mapping->get_selection().ptr();
	}
	return settings;
}

void TOMLOptions::_bind_methods() {
	ClassDB::bind_static_method("TOMLOptions", D_METHOD("create_from_project_settings"), &TOMLOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_entry_name", "name"), &TOMLOptions::set_entry_name);
	ClassDB::bind_method(D_METHOD("get_entry_name"), &TOMLOptions::get_entry_name);
	ClassDB::bind_method(D_METHOD("set_blank_line", "blank_line"), &TOMLOptions::set_blank_line);
	ClassDB::bind_method(D_METHOD("is_blank_line"), &TOMLOptions::is_blank_line);
	ClassDB::bind_method(D_METHOD("set_layout", "layout"), &TOMLOptions::set_layout);
	ClassDB::bind_method(D_METHOD("get_layout"), &TOMLOptions::get_layout);
	ClassDB::bind_method(D_METHOD("set_build_on_worker", "enabled"), &TOMLOptions::set_build_on_worker);
	ClassDB::bind_method(D_METHOD("is_build_on_worker"), &TOMLOptions::is_build_on_worker);
	ClassDB::bind_method(D_METHOD("set_mapping", "mapping"), &TOMLOptions::set_mapping);
	ClassDB::bind_method(D_METHOD("get_mapping"), &TOMLOptions::get_mapping);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_PLACEHOLDER_TEXT, "[[name]] tables; empty: the file name"), "set_entry_name", "get_entry_name");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "blank_line"), "set_blank_line", "is_blank_line");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "layout", PROPERTY_HINT_RESOURCE_TYPE, "DataLayout"), "set_layout", "get_layout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "build_on_worker"), "set_build_on_worker", "is_build_on_worker");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mapping", PROPERTY_HINT_RESOURCE_TYPE, "DataMapperOptions", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_mapping", "get_mapping");
	// Documented as null: an instantiated object default is not allowed (ClassDB warns); the getter never returns null.
	ClassDB::set_property_default_value(get_class_static(), "mapping", Variant());
}

TOMLOptions::TOMLOptions() {
	mapping.instantiate();
}
