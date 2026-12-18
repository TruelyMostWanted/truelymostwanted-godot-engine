/**************************************************************************/
/*  json_options.cpp                                                      */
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

#include "json_options.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

static const char *const INDENT_CHOICES = "Tab,2 Spaces,4 Spaces,None";

void JSONOptions::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_INDENT, PROPERTY_HINT_ENUM, INDENT_CHOICES), 0);
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && !settings->is_connected("settings_changed", callable_mp_static(&JSONOptions::_settings_changed))) {
		settings->connect("settings_changed", callable_mp_static(&JSONOptions::_settings_changed));
	}
}

void JSONOptions::unregister_settings() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->is_connected("settings_changed", callable_mp_static(&JSONOptions::_settings_changed))) {
		settings->disconnect("settings_changed", callable_mp_static(&JSONOptions::_settings_changed));
	}
	MutexLock lock(default_mutex);
	default_options.unref();
	default_valid = false;
}

void JSONOptions::_settings_changed() {
	MutexLock lock(default_mutex);
	default_valid = false;
}

Ref<JSONOptions> JSONOptions::create_from_project_settings() {
	Ref<JSONOptions> options;
	options.instantiate();
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr) {
		const int choice = settings->get_setting_with_override(SETTING_INDENT);
		switch (choice) {
			case 1:
				options->indent = "  ";
				break;
			case 2:
				options->indent = "    ";
				break;
			case 3:
				options->indent = "";
				break;
			default:
				options->indent = "\t";
				break;
		}
	}
	options->mapping = DataMapperOptions::create_from_project_settings();
	return options;
}

Ref<JSONOptions> JSONOptions::get_default() {
	MutexLock lock(default_mutex);
	if (default_options.is_null() || !default_valid) {
		default_options = create_from_project_settings();
		default_valid = true;
	}
	return default_options;
}

Ref<JSONOptions> JSONOptions::resolve(const Ref<JSONOptions> &p_options) {
	return p_options.is_valid() ? p_options : get_default();
}

Ref<JSONOptions> JSONOptions::copy_for_request(const Ref<JSONOptions> &p_options) {
	const Ref<JSONOptions> source = resolve(p_options);
	return Ref<JSONOptions>(source->duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL));
}

void JSONOptions::set_indent(const String &p_indent) {
	for (int i = 0; i < p_indent.length(); i++) {
		ERR_FAIL_COND_MSG(p_indent[i] != '\t' && p_indent[i] != ' ', "JSONOptions.indent takes tabs or spaces only.");
	}
	indent = p_indent;
	emit_changed();
}

void JSONOptions::set_entry_name(const String &p_name) {
	name = p_name;
	emit_changed();
}

void JSONOptions::set_layout(const Ref<DataLayout> &p_layout) {
	layout = p_layout;
	emit_changed();
}

void JSONOptions::set_build_on_worker(bool p_enabled) {
	build_on_worker = p_enabled;
	emit_changed();
}

void JSONOptions::set_mapping(const Ref<DataMapperOptions> &p_mapping) {
	if (p_mapping.is_valid()) {
		mapping = p_mapping;
	} else {
		mapping.instantiate();
	}
	emit_changed();
}

void JSONOptions::_bind_methods() {
	ClassDB::bind_static_method("JSONOptions", D_METHOD("create_from_project_settings"), &JSONOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_indent", "indent"), &JSONOptions::set_indent);
	ClassDB::bind_method(D_METHOD("get_indent"), &JSONOptions::get_indent);
	ClassDB::bind_method(D_METHOD("set_entry_name", "name"), &JSONOptions::set_entry_name);
	ClassDB::bind_method(D_METHOD("get_entry_name"), &JSONOptions::get_entry_name);
	ClassDB::bind_method(D_METHOD("set_layout", "layout"), &JSONOptions::set_layout);
	ClassDB::bind_method(D_METHOD("get_layout"), &JSONOptions::get_layout);
	ClassDB::bind_method(D_METHOD("set_build_on_worker", "enabled"), &JSONOptions::set_build_on_worker);
	ClassDB::bind_method(D_METHOD("is_build_on_worker"), &JSONOptions::is_build_on_worker);
	ClassDB::bind_method(D_METHOD("set_mapping", "mapping"), &JSONOptions::set_mapping);
	ClassDB::bind_method(D_METHOD("get_mapping"), &JSONOptions::get_mapping);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "indent", PROPERTY_HINT_PLACEHOLDER_TEXT, "One line, no spaces"), "set_indent", "get_indent");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_PLACEHOLDER_TEXT, "The top of the file is the list"), "set_entry_name", "get_entry_name");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "layout", PROPERTY_HINT_RESOURCE_TYPE, "DataLayout"), "set_layout", "get_layout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "build_on_worker"), "set_build_on_worker", "is_build_on_worker");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mapping", PROPERTY_HINT_RESOURCE_TYPE, "DataMapperOptions", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_mapping", "get_mapping");
	// Documented as null: an instantiated object default is not allowed (ClassDB warns); the getter never returns null.
	ClassDB::set_property_default_value(get_class_static(), "mapping", Variant());
}

JSONOptions::JSONOptions() {
	mapping.instantiate();
}
