/**************************************************************************/
/*  ron_options.cpp                                                       */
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

#include "ron_options.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

static constexpr const char *RON_EXTENSIONS_HINT = "Unwrap Newtypes:1,Implicit Some:2,Unwrap Variant Newtypes:4,Explicit Struct Names:8";
static constexpr const char *RON_VECTOR_FORM_HINT = "Tuple,Fields";
static constexpr const char *RON_ENUM_CASE_HINT = "snake_case,As Declared,camelCase,PascalCase";

void RONOptions::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_EXTENSIONS, PROPERTY_HINT_FLAGS, RON_EXTENSIONS_HINT), 0);
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_VECTOR_FORM, PROPERTY_HINT_ENUM, RON_VECTOR_FORM_HINT), int(VECTOR_FORM_TUPLE));
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_ENUM_CASE, PROPERTY_HINT_ENUM, RON_ENUM_CASE_HINT), int(DataMapperOptions::NAME_CASE_PASCAL));
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && !settings->is_connected("settings_changed", callable_mp_static(&RONOptions::_settings_changed))) {
		settings->connect("settings_changed", callable_mp_static(&RONOptions::_settings_changed));
	}
}

void RONOptions::unregister_settings() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->is_connected("settings_changed", callable_mp_static(&RONOptions::_settings_changed))) {
		settings->disconnect("settings_changed", callable_mp_static(&RONOptions::_settings_changed));
	}
	_settings_changed();
}

void RONOptions::_settings_changed() {
	MutexLock lock(default_mutex);
	default_options.unref();
}

Ref<RONOptions> RONOptions::create_from_project_settings() {
	Ref<RONOptions> options;
	options.instantiate();
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr) {
		options->extensions = int64_t(settings->get_setting_with_override(SETTING_EXTENSIONS)) & ALL_EXTENSIONS;
		options->vector_form = VectorStyle(CLAMP(int(settings->get_setting_with_override(SETTING_VECTOR_FORM)), 0, int(VECTOR_FORM_FIELDS)));
		options->enum_case = DataMapperOptions::NameStyle(CLAMP(int(settings->get_setting_with_override(SETTING_ENUM_CASE)), 0, int(DataMapperOptions::NAME_CASE_PASCAL)));
	}
	options->mapping = DataMapperOptions::create_from_project_settings();
	return options;
}

Ref<RONOptions> RONOptions::get_default() {
	MutexLock lock(default_mutex);
	if (default_options.is_null()) {
		default_options = create_from_project_settings();
	}
	return default_options;
}

Ref<RONOptions> RONOptions::resolve(const Ref<RONOptions> &p_options) {
	return p_options.is_valid() ? p_options : get_default();
}

Ref<RONOptions> RONOptions::copy_for_request(const Ref<RONOptions> &p_options) {
	const Ref<RONOptions> source = resolve(p_options);
	return Ref<RONOptions>(source->duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL));
}

void RONOptions::set_extensions(BitField<Extension> p_extensions) {
	ERR_FAIL_COND_MSG((int64_t(p_extensions) & ~ALL_EXTENSIONS) != 0, "RONOptions.extensions takes only the values of RONOptions.Extension.");
	extensions = p_extensions;
	emit_changed();
}

void RONOptions::set_vector_form(VectorStyle p_form) {
	vector_form = p_form;
	emit_changed();
}

void RONOptions::set_enum_case(DataMapperOptions::NameStyle p_case) {
	enum_case = p_case;
	emit_changed();
}

void RONOptions::set_layout(const Ref<DataLayout> &p_layout) {
	layout = p_layout;
	emit_changed();
}

void RONOptions::set_mapping(const Ref<DataMapperOptions> &p_mapping) {
	if (p_mapping.is_valid()) {
		mapping = p_mapping;
	} else {
		mapping.instantiate();
	}
	emit_changed();
}

void RONOptions::set_build_on_worker(bool p_enabled) {
	build_on_worker = p_enabled;
	emit_changed();
}

void RONOptions::_bind_methods() {
	ClassDB::bind_static_method("RONOptions", D_METHOD("create_from_project_settings"), &RONOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_extensions", "extensions"), &RONOptions::set_extensions);
	ClassDB::bind_method(D_METHOD("get_extensions"), &RONOptions::get_extensions);
	ClassDB::bind_method(D_METHOD("set_vector_form", "form"), &RONOptions::set_vector_form);
	ClassDB::bind_method(D_METHOD("get_vector_form"), &RONOptions::get_vector_form);
	ClassDB::bind_method(D_METHOD("set_enum_case", "name_case"), &RONOptions::set_enum_case);
	ClassDB::bind_method(D_METHOD("get_enum_case"), &RONOptions::get_enum_case);
	ClassDB::bind_method(D_METHOD("set_layout", "layout"), &RONOptions::set_layout);
	ClassDB::bind_method(D_METHOD("get_layout"), &RONOptions::get_layout);
	ClassDB::bind_method(D_METHOD("set_mapping", "mapping"), &RONOptions::set_mapping);
	ClassDB::bind_method(D_METHOD("get_mapping"), &RONOptions::get_mapping);
	ClassDB::bind_method(D_METHOD("set_build_on_worker", "enabled"), &RONOptions::set_build_on_worker);
	ClassDB::bind_method(D_METHOD("is_build_on_worker"), &RONOptions::is_build_on_worker);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "extensions", PROPERTY_HINT_FLAGS, RON_EXTENSIONS_HINT), "set_extensions", "get_extensions");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "vector_form", PROPERTY_HINT_ENUM, RON_VECTOR_FORM_HINT), "set_vector_form", "get_vector_form");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "enum_case", PROPERTY_HINT_ENUM, RON_ENUM_CASE_HINT), "set_enum_case", "get_enum_case");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "layout", PROPERTY_HINT_RESOURCE_TYPE, "DataLayout"), "set_layout", "get_layout");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mapping", PROPERTY_HINT_RESOURCE_TYPE, "DataMapperOptions", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_mapping", "get_mapping");
	// Documented as null: an instantiated object default is not allowed (ClassDB warns); the getter never returns null.
	ClassDB::set_property_default_value(get_class_static(), "mapping", Variant());
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "build_on_worker"), "set_build_on_worker", "is_build_on_worker");

	BIND_BITFIELD_FLAG(EXTENSION_UNWRAP_NEWTYPES);
	BIND_BITFIELD_FLAG(EXTENSION_IMPLICIT_SOME);
	BIND_BITFIELD_FLAG(EXTENSION_UNWRAP_VARIANT_NEWTYPES);
	BIND_BITFIELD_FLAG(EXTENSION_EXPLICIT_STRUCT_NAMES);

	BIND_ENUM_CONSTANT(VECTOR_FORM_TUPLE);
	BIND_ENUM_CONSTANT(VECTOR_FORM_FIELDS);
}

RONOptions::RONOptions() {
	mapping.instantiate();
}
