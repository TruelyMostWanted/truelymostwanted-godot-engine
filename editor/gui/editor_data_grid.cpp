/**************************************************************************/
/*  editor_data_grid.cpp                                                  */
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

#include "editor_data_grid.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/themes/editor_scale.h"
#include "scene/scene_string_names.h"

bool EditorDataGrid::_get(const StringName &p_name, Variant &r_ret) const {
	if (p_name != StringName(CELL_PROPERTY) || !is_editing()) {
		return false;
	}
	r_ret = _get_cell_edit_value();
	return true;
}

bool EditorDataGrid::_set(const StringName &p_name, const Variant &p_value) {
	if (p_name != StringName(CELL_PROPERTY) || !is_editing()) {
		return false;
	}
	_set_cell_edit_value(p_value);
	return true;
}

void EditorDataGrid::_property_changed(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing) {
	if (!is_editing()) {
		return;
	}
	_set_cell_edit_value(p_value);
	// Pickers and toggles finish with one change; text and numbers wait for Enter, Tab or a focus change.
	const Variant::Type type = p_value.get_type();
	if (!p_changing && (type == Variant::OBJECT || type == Variant::COLOR || type == Variant::BOOL)) {
		submit_cell_edit(p_value);
	}
}

Control *EditorDataGrid::_create_cell_editor(int p_row, int p_column) {
	Control *editor = DataGrid::_create_cell_editor(p_row, p_column);
	if (editor) {
		return editor;
	}
	const Ref<DataTable> data = get_table();
	const Variant::Type type = data->get_column_type(p_column);
	const Ref<DataSchema> schema = data->get_schema();
	const Ref<DataField> field = schema.is_valid() ? schema->get_field(data->get_column_name(p_column)) : Ref<DataField>();
	const PropertyHint hint = field.is_valid() ? field->get_hint() : PROPERTY_HINT_NONE;
	const String hint_string = field.is_valid() ? field->get_hint_string() : String();
	EditorProperty *property = EditorInspector::instantiate_property_editor(this, type, CELL_PROPERTY, hint, hint_string, PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_NIL_IS_VARIANT);
	if (!property) {
		return nullptr;
	}
	property->set_object_and_property(this, CELL_PROPERTY);
	property->set_draw_label(false);
	property->set_name_split_ratio(0);
	property->set_selectable(false);
	property->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	property->connect(SNAME("property_changed"), callable_mp(this, &EditorDataGrid::_property_changed));
	property->update_property();
	return property;
}

Ref<Texture2D> EditorDataGrid::_get_column_type_icon(int p_column) const {
	const Ref<DataTable> data = get_table();
	if (data.is_null()) {
		return Ref<Texture2D>();
	}
	const Variant::Type type = data->get_column_type(p_column);
	return get_editor_theme_icon(type == Variant::NIL ? StringName("Variant") : StringName(Variant::get_type_name(type)));
}

void EditorDataGrid::_notification(int p_what) {
	if (p_what != NOTIFICATION_THEME_CHANGED || updating_theme) {
		return;
	}
	// The editor theme styles Tree; the grid takes the same items, so tables look alike in every dock.
	updating_theme = true;
	begin_bulk_theme_override();
	for (const char *style_name : { "panel", "focus", "title_button_normal", "hovered", "selected", "selected_focus", "cursor", "cursor_unfocused" }) {
		add_theme_style_override(style_name, get_theme_stylebox(style_name, SNAME("Tree")));
	}
	for (const char *color_name : { "font_color", "font_selected_color", "font_disabled_color", "title_button_color", "guide_color" }) {
		add_theme_color_override(color_name, get_theme_color(color_name, SNAME("Tree")));
	}
	add_theme_font_override(SceneStringName(font), get_theme_font(SceneStringName(font), SNAME("Tree")));
	add_theme_font_size_override(SceneStringName(font_size), get_theme_font_size(SceneStringName(font_size), SNAME("Tree")));
	add_theme_font_override("title_button_font", get_theme_font("title_button_font", SNAME("Tree")));
	add_theme_font_size_override("title_button_font_size", get_theme_font_size("title_button_font_size", SNAME("Tree")));
	add_theme_icon_override("checked", get_theme_icon("checked", SNAME("Tree")));
	add_theme_icon_override("unchecked", get_theme_icon("unchecked", SNAME("Tree")));
	add_theme_constant_override("h_separation", get_theme_constant("h_separation", SNAME("Tree")));
	add_theme_constant_override("v_separation", get_theme_constant("v_separation", SNAME("Tree")));
	end_bulk_theme_override();
	updating_theme = false;
}
