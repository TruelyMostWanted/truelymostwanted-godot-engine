/**************************************************************************/
/*  bitmask_edit_editor_plugin.cpp                                        */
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

#include "bitmask_edit_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/editor_string_names.h"
#include "editor/inspector/editor_properties.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/bitmask_edit.h"
#include "scene/scene_string_names.h"

/* EditorBitmaskCells */

float EditorBitmaskCells::_get_margin() const {
	return Math::round(6 * EDSCALE);
}

float EditorBitmaskCells::_get_cells_width(int p_columns) const {
	const int first_bit_number = edit->get_first_bit_number();
	const int column_count = MIN(p_columns, edit->get_bit_count() - first_bit_number + 1);
	if (column_count <= 0) {
		return 0;
	}
	// All number cells have the same size.
	const float cell_width = edit->get_cell_rect(first_bit_number).size.width;
	return column_count * cell_width + (column_count - 1) * edit->get_theme_constant(SNAME("h_separation"));
}

void EditorBitmaskCells::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			// Three digits have to fit into a cell.
			const int font_size = get_theme_font_size(SNAME("main_size"), EditorStringName(EditorFonts));
			edit->add_theme_font_size_override(SceneStringName(font_size), Math::round(font_size * 0.85));
		} break;

		case NOTIFICATION_SORT_CHILDREN: {
			const float margin = _get_margin();
			const Rect2 rect = Rect2(Point2(), get_size()).grow(-margin);
			edit->set_columns(rect.size.width >= _get_cells_width(COLUMNS) ? COLUMNS : NARROW_COLUMNS);
			fit_child_in_rect(edit, rect);
		} break;
	}
}

Size2 EditorBitmaskCells::get_minimum_size() const {
	const float margin = _get_margin();
	return Size2(_get_cells_width(NARROW_COLUMNS), edit->get_combined_minimum_size().height) + Size2(margin, margin) * 2;
}

EditorBitmaskCells::EditorBitmaskCells() {
	edit = memnew(BitmaskEdit);
	edit->set_columns(COLUMNS);
	edit->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // The names belong to the game.
	add_child(edit);
}

/* EditorPropertyBitmaskEdit */

void EditorPropertyBitmaskEdit::_update_names() {
	const BitmaskEdit *edited = Object::cast_to<BitmaskEdit>(get_edited_object());
	if (edited) {
		edit->set_bit_names(edited->get_bit_names());
		edit->set_names_setting(edited->get_names_setting());
	}
}

void EditorPropertyBitmaskEdit::_value_changed(int64_t p_value) {
	emit_changed(get_edited_property(), is_high ? edit->get_high_value() : p_value);
}

void EditorPropertyBitmaskEdit::_set_read_only(bool p_read_only) {
	edit->set_editable(!p_read_only);
}

void EditorPropertyBitmaskEdit::update_property() {
	const BitmaskEdit *edited = Object::cast_to<BitmaskEdit>(get_edited_object());
	if (!edited) {
		return;
	}
	const int64_t value = get_edited_property_value();
	if (is_high) {
		edit->set_bit_count(MAX(edited->get_bit_count(), FIRST_HIGH_BIT_NUMBER));
		edit->set_high_value(value);
	} else {
		edit->set_bit_count(MIN(edited->get_bit_count(), FIRST_HIGH_BIT_NUMBER - 1));
		edit->set_value(value);
	}
	_update_names();
}

void EditorPropertyBitmaskEdit::update_cache() {
	EditorProperty::update_cache();
	const BitmaskEdit *edited = Object::cast_to<BitmaskEdit>(get_edited_object());
	cached_bit_count = edited ? edited->get_bit_count() : 0;
}

bool EditorPropertyBitmaskEdit::is_cache_valid() const {
	const BitmaskEdit *edited = Object::cast_to<BitmaskEdit>(const_cast<EditorPropertyBitmaskEdit *>(this)->get_edited_object());
	return EditorProperty::is_cache_valid() && (!edited || edited->get_bit_count() == cached_bit_count);
}

EditorPropertyBitmaskEdit::EditorPropertyBitmaskEdit(bool p_is_high) :
		is_high(p_is_high) {
	// Without a control beside the name, the round arrow would be at the right edge.
	Control *empty = memnew(Control);
	empty->set_mouse_filter(MOUSE_FILTER_IGNORE);
	add_child(empty);
	set_draw_top_bg(false);

	EditorBitmaskCells *cells = memnew(EditorBitmaskCells);
	add_child(cells);
	set_bottom_editor(cells);

	edit = cells->get_edit();
	if (is_high) {
		edit->set_bit_count(FIRST_HIGH_BIT_NUMBER);
		edit->set_first_bit_number(FIRST_HIGH_BIT_NUMBER);
	}
	edit->connect(SceneStringName(value_changed), callable_mp(this, &EditorPropertyBitmaskEdit::_value_changed));
	// The names are only in the tooltips. A change of them does not update this property.
	edit->connect(SceneStringName(mouse_entered), callable_mp(this, &EditorPropertyBitmaskEdit::_update_names));
	add_focusable(edit);
}

/* EditorInspectorPluginBitmaskEdit */

bool EditorInspectorPluginBitmaskEdit::can_handle(Object *p_object) {
	return Object::cast_to<BitmaskEdit>(p_object) != nullptr;
}

bool EditorInspectorPluginBitmaskEdit::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path == "bit_count") {
		// Every new count builds the inspector again, which would end a drag after its first step.
		EditorProperty *editor = EditorInspectorDefaultPlugin::get_editor_for_property(p_object, p_type, p_path, p_hint, p_hint_text, p_usage, p_wide);
		ERR_FAIL_NULL_V(editor, false);
		editor->set_deferred_drag_mode_enabled(true);
		add_property_editor(p_path, editor);
		return true;
	}
	if (p_path != "value" && p_path != "high_value") {
		return false;
	}
	add_property_editor(p_path, memnew(EditorPropertyBitmaskEdit(p_path == "high_value")));
	return true;
}

/* BitmaskEditEditorPlugin */

BitmaskEditEditorPlugin::BitmaskEditEditorPlugin() {
	Ref<EditorInspectorPluginBitmaskEdit> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
