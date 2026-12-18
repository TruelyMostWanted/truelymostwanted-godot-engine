/**************************************************************************/
/*  data_mapper_options.cpp                                               */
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

#include "data_mapper_options.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

void DataMapperOptions::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_ENUM_FORM, PROPERTY_HINT_ENUM, "Name,Number"), int(ENUM_FORM_NAME));
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_COLOR_FORM, PROPERTY_HINT_ENUM, "Hex Code,Parts"), int(COLOR_FORM_HEX));
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_NAME_CASE, PROPERTY_HINT_ENUM, "snake_case,As Declared,camelCase,PascalCase"), int(NAME_CASE_SNAKE));
}

Ref<DataMapperOptions> DataMapperOptions::create_from_project_settings() {
	Ref<DataMapperOptions> options;
	options.instantiate();
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings == nullptr) {
		return options;
	}
	const int enum_value = settings->get_setting_with_override(SETTING_ENUM_FORM);
	const int color_value = settings->get_setting_with_override(SETTING_COLOR_FORM);
	const int case_value = settings->get_setting_with_override(SETTING_NAME_CASE);
	options->enum_form = EnumStyle(CLAMP(enum_value, 0, int(ENUM_FORM_NUMBER)));
	options->color_form = ColorStyle(CLAMP(color_value, 0, int(COLOR_FORM_PARTS)));
	options->name_case = NameStyle(CLAMP(case_value, 0, int(NAME_CASE_PASCAL)));
	return options;
}

void DataMapperOptions::set_enum_form(EnumStyle p_form) {
	enum_form = p_form;
	emit_changed();
}

DataMapperOptions::EnumStyle DataMapperOptions::get_enum_form() const {
	return enum_form;
}

void DataMapperOptions::set_color_form(ColorStyle p_form) {
	color_form = p_form;
	emit_changed();
}

DataMapperOptions::ColorStyle DataMapperOptions::get_color_form() const {
	return color_form;
}

void DataMapperOptions::set_name_case(NameStyle p_case) {
	name_case = p_case;
	emit_changed();
}

DataMapperOptions::NameStyle DataMapperOptions::get_name_case() const {
	return name_case;
}

void DataMapperOptions::set_selection(const Ref<PropertySelection> &p_selection) {
	selection = p_selection;
	emit_changed();
}

Ref<PropertySelection> DataMapperOptions::get_selection() const {
	return selection;
}

void DataMapperOptions::_bind_methods() {
	ClassDB::bind_static_method("DataMapperOptions", D_METHOD("create_from_project_settings"), &DataMapperOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_enum_form", "form"), &DataMapperOptions::set_enum_form);
	ClassDB::bind_method(D_METHOD("get_enum_form"), &DataMapperOptions::get_enum_form);
	ClassDB::bind_method(D_METHOD("set_color_form", "form"), &DataMapperOptions::set_color_form);
	ClassDB::bind_method(D_METHOD("get_color_form"), &DataMapperOptions::get_color_form);
	ClassDB::bind_method(D_METHOD("set_name_case", "name_case"), &DataMapperOptions::set_name_case);
	ClassDB::bind_method(D_METHOD("get_name_case"), &DataMapperOptions::get_name_case);
	ClassDB::bind_method(D_METHOD("set_selection", "selection"), &DataMapperOptions::set_selection);
	ClassDB::bind_method(D_METHOD("get_selection"), &DataMapperOptions::get_selection);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "enum_form", PROPERTY_HINT_ENUM, "Name,Number"), "set_enum_form", "get_enum_form");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "color_form", PROPERTY_HINT_ENUM, "Hex Code,Parts"), "set_color_form", "get_color_form");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "name_case", PROPERTY_HINT_ENUM, "snake_case,As Declared,camelCase,PascalCase"), "set_name_case", "get_name_case");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "selection", PROPERTY_HINT_RESOURCE_TYPE, "PropertySelection", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_selection", "get_selection");

	BIND_ENUM_CONSTANT(ENUM_FORM_NAME);
	BIND_ENUM_CONSTANT(ENUM_FORM_NUMBER);
	BIND_ENUM_CONSTANT(COLOR_FORM_HEX);
	BIND_ENUM_CONSTANT(COLOR_FORM_PARTS);
	BIND_ENUM_CONSTANT(NAME_CASE_SNAKE);
	BIND_ENUM_CONSTANT(NAME_CASE_AS_DECLARED);
	BIND_ENUM_CONSTANT(NAME_CASE_CAMEL);
	BIND_ENUM_CONSTANT(NAME_CASE_PASCAL);
}
