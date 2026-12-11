/**************************************************************************/
/*  sqlite_options.cpp                                                    */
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

#include "sqlite_options.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

Mutex SQLiteOptions::default_mutex;
Ref<SQLiteOptions> SQLiteOptions::default_options;

void SQLiteOptions::register_default_watch() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && !settings->is_connected("settings_changed", callable_mp_static(&SQLiteOptions::_settings_changed))) {
		settings->connect("settings_changed", callable_mp_static(&SQLiteOptions::_settings_changed));
	}
}

void SQLiteOptions::unregister_default_watch() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->is_connected("settings_changed", callable_mp_static(&SQLiteOptions::_settings_changed))) {
		settings->disconnect("settings_changed", callable_mp_static(&SQLiteOptions::_settings_changed));
	}
	MutexLock lock(default_mutex);
	default_options.unref();
}

void SQLiteOptions::_settings_changed() {
	MutexLock lock(default_mutex);
	default_options.unref();
}

Ref<SQLiteOptions> SQLiteOptions::create_from_project_settings() {
	Ref<SQLiteOptions> options;
	options.instantiate();
	options->mapping = DataMapperOptions::create_from_project_settings();
	return options;
}

Ref<SQLiteOptions> SQLiteOptions::get_default() {
	MutexLock lock(default_mutex);
	if (default_options.is_null()) {
		default_options = create_from_project_settings();
	}
	return default_options;
}

Ref<SQLiteOptions> SQLiteOptions::resolve(const Ref<SQLiteOptions> &p_options) {
	return p_options.is_valid() ? p_options : get_default();
}

void SQLiteOptions::set_key(const String &p_key) {
	key = p_key;
	emit_changed();
}

String SQLiteOptions::get_key() const {
	return key;
}

void SQLiteOptions::set_build_on_worker(bool p_enabled) {
	build_on_worker = p_enabled;
	emit_changed();
}

bool SQLiteOptions::is_build_on_worker() const {
	return build_on_worker;
}

void SQLiteOptions::set_mapping(const Ref<DataMapperOptions> &p_mapping) {
	if (p_mapping.is_valid()) {
		mapping = p_mapping;
	} else {
		mapping.instantiate();
	}
	emit_changed();
}

Ref<DataMapperOptions> SQLiteOptions::get_mapping() const {
	return mapping;
}

DataMapper::Settings SQLiteOptions::get_mapper_settings() const {
	DataMapper::Settings settings;
	if (mapping.is_valid()) {
		settings.enum_form = mapping->get_enum_form();
		settings.color_form = mapping->get_color_form();
		settings.name_case = mapping->get_name_case();
		settings.selection = mapping->get_selection().ptr();
	}
	settings.text = true;
	return settings;
}

void SQLiteOptions::_bind_methods() {
	ClassDB::bind_static_method("SQLiteOptions", D_METHOD("create_from_project_settings"), &SQLiteOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_key", "key"), &SQLiteOptions::set_key);
	ClassDB::bind_method(D_METHOD("get_key"), &SQLiteOptions::get_key);
	ClassDB::bind_method(D_METHOD("set_build_on_worker", "enabled"), &SQLiteOptions::set_build_on_worker);
	ClassDB::bind_method(D_METHOD("is_build_on_worker"), &SQLiteOptions::is_build_on_worker);
	ClassDB::bind_method(D_METHOD("set_mapping", "mapping"), &SQLiteOptions::set_mapping);
	ClassDB::bind_method(D_METHOD("get_mapping"), &SQLiteOptions::get_mapping);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "key", PROPERTY_HINT_PLACEHOLDER_TEXT, "Variable of the primary key, e.g. id"), "set_key", "get_key");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "build_on_worker"), "set_build_on_worker", "is_build_on_worker");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mapping", PROPERTY_HINT_RESOURCE_TYPE, "DataMapperOptions", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_mapping", "get_mapping");
	// Documented as null: an instantiated object default is not allowed (ClassDB warns); the getter never returns null.
	ClassDB::set_property_default_value(get_class_static(), "mapping", Variant());
}

SQLiteOptions::SQLiteOptions() {
	mapping.instantiate();
}
