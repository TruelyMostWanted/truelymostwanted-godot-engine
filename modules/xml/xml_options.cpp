/**************************************************************************/
/*  xml_options.cpp                                                       */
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

#include "xml_options.h"

#include "xml_text.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

static const char *const INDENT_CHOICES = "Tab,2 Spaces,4 Spaces,None";

void XMLOptions::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_INDENT, PROPERTY_HINT_ENUM, INDENT_CHOICES), 0);
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && !settings->is_connected("settings_changed", callable_mp_static(&XMLOptions::_settings_changed))) {
		settings->connect("settings_changed", callable_mp_static(&XMLOptions::_settings_changed));
	}
}

void XMLOptions::unregister_settings() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->is_connected("settings_changed", callable_mp_static(&XMLOptions::_settings_changed))) {
		settings->disconnect("settings_changed", callable_mp_static(&XMLOptions::_settings_changed));
	}
	MutexLock lock(default_mutex);
	default_options.unref();
	default_valid = false;
}

void XMLOptions::_settings_changed() {
	MutexLock lock(default_mutex);
	default_valid = false;
}

Ref<XMLOptions> XMLOptions::create_from_project_settings() {
	Ref<XMLOptions> options;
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

Ref<XMLOptions> XMLOptions::get_default() {
	MutexLock lock(default_mutex);
	if (default_options.is_null() || !default_valid) {
		default_options = create_from_project_settings();
		default_valid = true;
	}
	return default_options;
}

Ref<XMLOptions> XMLOptions::resolve(const Ref<XMLOptions> &p_options) {
	return p_options.is_valid() ? p_options : get_default();
}

Ref<XMLOptions> XMLOptions::copy_for_request(const Ref<XMLOptions> &p_options) {
	const Ref<XMLOptions> source = resolve(p_options);
	return Ref<XMLOptions>(source->duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL));
}

void XMLOptions::set_indent(const String &p_indent) {
	for (int i = 0; i < p_indent.length(); i++) {
		ERR_FAIL_COND_MSG(p_indent[i] != '\t' && p_indent[i] != ' ', "XMLOptions.indent takes tabs or spaces only.");
	}
	indent = p_indent;
	emit_changed();
}

void XMLOptions::set_entry_name(const String &p_name) {
	ERR_FAIL_COND_MSG(!p_name.is_empty() && !XMLText::is_valid_name(p_name), vformat("XMLOptions.name \"%s\" is not an XML name.", p_name));
	name = p_name;
	emit_changed();
}

void XMLOptions::set_record_name(const String &p_name) {
	ERR_FAIL_COND_MSG(!XMLText::is_valid_name(p_name), vformat("XMLOptions.record_name \"%s\" is not an XML name.", p_name));
	record_name = p_name;
	emit_changed();
}

void XMLOptions::set_layout(const Ref<DataLayout> &p_layout) {
	layout = p_layout;
	emit_changed();
}

void XMLOptions::set_build_on_worker(bool p_enabled) {
	build_on_worker = p_enabled;
	emit_changed();
}

void XMLOptions::set_mapping(const Ref<DataMapperOptions> &p_mapping) {
	if (p_mapping.is_valid()) {
		mapping = p_mapping;
	} else {
		mapping.instantiate();
	}
	emit_changed();
}

void XMLOptions::_bind_methods() {
	ClassDB::bind_static_method("XMLOptions", D_METHOD("create_from_project_settings"), &XMLOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_indent", "indent"), &XMLOptions::set_indent);
	ClassDB::bind_method(D_METHOD("get_indent"), &XMLOptions::get_indent);
	ClassDB::bind_method(D_METHOD("set_entry_name", "name"), &XMLOptions::set_entry_name);
	ClassDB::bind_method(D_METHOD("get_entry_name"), &XMLOptions::get_entry_name);
	ClassDB::bind_method(D_METHOD("set_record_name", "name"), &XMLOptions::set_record_name);
	ClassDB::bind_method(D_METHOD("get_record_name"), &XMLOptions::get_record_name);
	ClassDB::bind_method(D_METHOD("set_layout", "layout"), &XMLOptions::set_layout);
	ClassDB::bind_method(D_METHOD("get_layout"), &XMLOptions::get_layout);
	ClassDB::bind_method(D_METHOD("set_build_on_worker", "enabled"), &XMLOptions::set_build_on_worker);
	ClassDB::bind_method(D_METHOD("is_build_on_worker"), &XMLOptions::is_build_on_worker);
	ClassDB::bind_method(D_METHOD("set_mapping", "mapping"), &XMLOptions::set_mapping);
	ClassDB::bind_method(D_METHOD("get_mapping"), &XMLOptions::get_mapping);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "indent", PROPERTY_HINT_PLACEHOLDER_TEXT, "One line, no spaces"), "set_indent", "get_indent");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "name", PROPERTY_HINT_PLACEHOLDER_TEXT, "The file name, else records"), "set_entry_name", "get_entry_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "record_name"), "set_record_name", "get_record_name");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "layout", PROPERTY_HINT_RESOURCE_TYPE, "DataLayout"), "set_layout", "get_layout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "build_on_worker"), "set_build_on_worker", "is_build_on_worker");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mapping", PROPERTY_HINT_RESOURCE_TYPE, "DataMapperOptions", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_mapping", "get_mapping");
	// Documented as null: an instantiated object default is not allowed (ClassDB warns); the getter never returns null.
	ClassDB::set_property_default_value(get_class_static(), "mapping", Variant());
}

XMLOptions::XMLOptions() {
	mapping.instantiate();
}
