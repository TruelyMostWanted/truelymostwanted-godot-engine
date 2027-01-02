/**************************************************************************/
/*  editor_data_table_grid.cpp                                            */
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

#include "editor_data_table_grid.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/localization_catalog.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/gui/editor_spin_slider.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/inspector/editor_property_name_processor.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_container.h"
#include "scene/scene_string_names.h"

// The edited cell is set before its editor exists: the property editor reads the value while it is created.
bool EditorDataTableGrid::_get(const StringName &p_name, Variant &r_ret) const {
	if (p_name != StringName(CELL_PROPERTY) || get_edit_column() < 0) {
		return false;
	}
	r_ret = get_cell_edit_value();
	return true;
}

bool EditorDataTableGrid::_set(const StringName &p_name, const Variant &p_value) {
	if (p_name != StringName(CELL_PROPERTY) || get_edit_column() < 0) {
		return false;
	}
	set_cell_edit_value(p_value);
	return true;
}

void EditorDataTableGrid::_property_changed(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing) {
	if (!is_editing()) {
		return;
	}
	set_cell_edit_value(p_value);
	// Pickers, toggles and enum lists finish with one change; text and numbers wait for Enter, Tab or a focus change.
	const Variant::Type type = p_value.get_type();
	if (p_changing) {
		return;
	}
	const Ref<DataLayout> layout = get_table()->get_layout();
	const Ref<DataLayoutColumn> field = layout.is_valid() ? layout->get_column(get_table()->get_column_name(get_edit_column())) : Ref<DataLayoutColumn>();
	if (type == Variant::OBJECT || type == Variant::COLOR || type == Variant::BOOL || (field.is_valid() && field->to_property_info().hint == PROPERTY_HINT_ENUM)) {
		submit_cell_edit(p_value);
	}
}

static EditorSpinSlider *_find_slider(Node *p_node) {
	EditorSpinSlider *slider = Object::cast_to<EditorSpinSlider>(p_node);
	for (int i = 0; !slider && i < p_node->get_child_count(); i++) {
		slider = _find_slider(p_node->get_child(i));
	}
	return slider;
}

Control *EditorDataTableGrid::_create_cell_editor(int p_row, int p_column) {
	Control *editor = DataTableGrid::_create_cell_editor(p_row, p_column);
	if (editor) {
		return editor;
	}
	if (_has_source() && file->takes_cell_text(p_row, p_column)) {
		return nullptr; // The line of the grid takes the text that the format reads.
	}
	const Ref<DataTable> source = get_table();
	const Variant::Type type = source->get_column_type(p_column);
	if (type == Variant::NIL && get_cell_edit_value().get_type() == Variant::PACKED_STRING_ARRAY) {
		return nullptr; // Plural forms in a Variant column: the grid's lines editor, one form per line.
	}
	const Ref<DataLayout> layout = source->get_layout();
	const Ref<DataLayoutColumn> field = layout.is_valid() ? layout->get_column(source->get_column_name(p_column)) : Ref<DataLayoutColumn>();
	const PropertyInfo field_info = field.is_valid() ? field->to_property_info() : PropertyInfo();
	const PropertyHint hint = field_info.hint;
	if (hint == PROPERTY_HINT_ENUM) {
		return nullptr; // The grid's list shows an absent cell empty (the property editor shows <null>).
	}
	const String hint_string = field_info.hint_string;
	EditorProperty *property = EditorInspector::instantiate_property_editor(this, type, CELL_PROPERTY, hint, hint_string, PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_NIL_IS_VARIANT);
	if (!property) {
		return nullptr;
	}
	property->set_object_and_property(this, CELL_PROPERTY);
	property->set_draw_label(false);
	property->set_name_split_ratio(0);
	property->set_selectable(false);
	property->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	property->connect(SNAME("property_changed"), callable_mp(this, &EditorDataTableGrid::_property_changed));
	property->update_property();
	// A slider with the focus takes no typing: it opens its text field at once, like the other cell editors.
	EditorSpinSlider *slider = _find_slider(property);
	if (slider) {
		slider->connect(SceneStringName(focus_entered), callable_mp(slider, &EditorSpinSlider::setup_and_show), CONNECT_ONE_SHOT);
	}
	return property;
}

// The source is the one of the shown table (not between the table and the source being set).
bool EditorDataTableGrid::_has_source() const {
	return file.is_valid() && file->get_table() == get_table();
}

String EditorDataTableGrid::_get_own_text(int p_row, int p_column) const {
	return _has_source() ? file->get_cell_text(p_row, p_column) : String();
}

Error EditorDataTableGrid::_read_cell_text(int p_row, int p_column, const String &p_text, Variant &r_value, String &r_message) const {
	if (!_has_source() || !file->takes_cell_text(p_row, p_column)) {
		return ERR_SKIP;
	}
	const Ref<DataResult> result = file->parse_cell_text(p_text);
	if (result->is_ok()) {
		r_value = result->get_value();
		return OK;
	}
	r_message = result->get_error_message();
	if (r_message.is_empty()) {
		r_message = vformat(TTR("\"%s\" is not a valid value. The old value stays."), p_text);
	}
	return ERR_INVALID_DATA;
}

bool EditorDataTableGrid::_is_cell_editable(int p_row, int p_column) const {
	return !_has_source() || !file->is_cell_read_only(p_row, p_column);
}

String EditorDataTableGrid::_get_cell_text(int p_row, int p_column) const {
	const String own_text = _get_own_text(p_row, p_column);
	if (!own_text.is_empty()) {
		return own_text;
	}
	const Ref<DataTable> source = get_table();
	if (source.is_valid() && _has_source() && source->has_cell(p_row, p_column) && file->is_cell_read_only(p_row, p_column)) {
		const Variant value = source->get_cell(p_row, p_column);
		if (value.get_type() == Variant::DICTIONARY) {
			return vformat(TTRN("{%d key}", "{%d keys}", Dictionary(value).size()), Dictionary(value).size());
		}
		if (value.get_type() == Variant::ARRAY) {
			return vformat(TTRN("[%d item]", "[%d items]", Array(value).size()), Array(value).size());
		}
	}
	return DataTableGrid::_get_cell_text(p_row, p_column);
}

Ref<Texture2D> EditorDataTableGrid::_get_column_type_icon(int p_column) const {
	const Ref<DataTable> source = get_table();
	if (source.is_null()) {
		return Ref<Texture2D>();
	}
	const Variant::Type type = source->get_column_type(p_column);
	return get_editor_theme_icon(type == Variant::NIL ? StringName("Variant") : StringName(Variant::get_type_name(type)));
}

String EditorDataTableGrid::_get_column_title(int p_column) const {
	const String name = DataTableGrid::_get_column_title(p_column);
	const EditorPropertyNameProcessor *names = EditorPropertyNameProcessor::get_singleton();
	if (!names || file.is_null() || !file->is_resource_table() || Object::cast_to<LocalizationCatalog>(file->get_resource().ptr())) {
		return name;
	}
	return names->process_name(name, EditorPropertyNameProcessor::get_default_inspector_style());
}

Color EditorDataTableGrid::_get_state_color(int p_row, int p_column) const {
	const FileDataTable *source = file.ptr();
	if (!source) {
		return Color(0, 0, 0, 0);
	}
	switch (source->get_cell_state(p_row, p_column)) {
		case FileDataTable::CELL_STATE_INVALID:
			return get_theme_color(SNAME("error_color"), EditorStringName(Editor));
		case FileDataTable::CELL_STATE_MISSING:
			return get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
		default:
			return Color(0, 0, 0, 0);
	}
}

Color EditorDataTableGrid::_get_cell_background_color(int p_row, int p_column) const {
	const Color color = DataTableGrid::_get_cell_background_color(p_row, p_column);
	if (color.a > 0) {
		return color;
	}
	const Color state = _get_state_color(p_row, p_column);
	return state.a > 0 ? Color(state, 0.18) : state;
}

Color EditorDataTableGrid::_get_cell_font_color(int p_row, int p_column) const {
	const Color color = DataTableGrid::_get_cell_font_color(p_row, p_column);
	if (color.a > 0) {
		return color;
	}
	const FileDataTable *source = file.ptr();
	// Invalid values stay readable in the error color; gaps and pending edits are marked by their background.
	return source && source->get_cell_state(p_row, p_column) == FileDataTable::CELL_STATE_INVALID ? _get_state_color(p_row, p_column) : Color(0, 0, 0, 0);
}

String EditorDataTableGrid::_get_cell_tooltip(int p_row, int p_column) const {
	const String tooltip = DataTableGrid::_get_cell_tooltip(p_row, p_column);
	if (!tooltip.is_empty()) {
		return tooltip;
	}
	const FileDataTable *source = file.ptr();
	if (source && !source->get_cell_path(p_row, p_column).is_empty()) {
		return TTR("Nested data, read-only. Double-click selects it in the Tree dock.");
	}
	return source ? source->get_cell_message(p_row, p_column) : String();
}

Node *EditorDataTableGrid::_get_scene_root() const {
	return EditorNode::get_singleton() ? EditorNode::get_singleton()->get_edited_scene() : nullptr;
}

// Drops from the editor: files of the FileSystem dock and resources of the Inspector write their path (never an
// embedded resource); nodes of the Scene dock write their path relative to the scene root into a NodePath
// column, and their text (the `text` property, if the node has one) or else their path into a text column.
Variant EditorDataTableGrid::_get_drop_value(int p_row, int p_column, const Variant &p_data) const {
	const FileDataTable *source = file.ptr();
	const bool own_value = !_get_own_text(p_row, p_column).is_empty() && get_table()->get_cell(p_row, p_column).get_type() != Variant::NIL;
	if (own_value || (source && source->is_cell_read_only(p_row, p_column))) {
		return Variant();
	}
	if (p_data.get_type() != Variant::DICTIONARY) {
		return DataTableGrid::_get_drop_value(p_row, p_column, p_data);
	}
	const Dictionary drop_data = p_data;
	const String type = drop_data.get("type", String());
	if (type == "nodes") {
		const Array nodes = drop_data.get("nodes", Array());
		Node *root = _get_scene_root();
		Node *node = root && !nodes.is_empty() && is_inside_tree() ? get_node_or_null(NodePath(nodes[0])) : nullptr;
		if (!node || (node != root && !root->is_ancestor_of(node))) {
			return Variant();
		}
		const NodePath node_path = root->get_path_to(node);
		const Variant::Type column_type = get_table()->get_column_type(p_column);
		if (column_type == Variant::NODE_PATH) {
			return node_path;
		}
		if (column_type != Variant::STRING && column_type != Variant::STRING_NAME && column_type != Variant::NIL) {
			return Variant();
		}
		bool has_text = false;
		const Variant text = node->get("text", &has_text);
		const String value = has_text && text.get_type() == Variant::STRING && !String(text).is_empty() ? String(text) : String(node_path);
		return column_type == Variant::STRING_NAME ? Variant(StringName(value)) : Variant(value);
	}
	String path;
	if (type == "files" || type == "files_and_dirs") {
		const PackedStringArray files = drop_data.get("files", PackedStringArray());
		path = files.is_empty() ? String() : files[0];
	} else if (type == "resource") {
		const Ref<Resource> resource = drop_data.get("resource", Variant());
		path = resource.is_valid() ? resource->get_path() : String();
	}
	return path.is_resource_file() && _drop_matches_column(p_column, path) ? Variant(path) : Variant();
}

void EditorDataTableGrid::set_table(const Ref<DataTable> &p_table) {
	if (get_table() != p_table) {
		// Another file or table: its rows are not filtered by the text typed for the last one.
		set_filter(String());
	}
	if (file.is_valid() && file->get_table() != p_table) {
		file.unref();
	}
	DataTableGrid::set_table(p_table);
}

void EditorDataTableGrid::set_source(const Ref<FileDataTable> &p_file) {
	set_table(p_file.is_valid() ? p_file->get_table() : Ref<DataTable>());
	if (file != p_file) {
		file = p_file;
		reset_auto_column_widths(); // Measured without the file: the texts of its format can be longer.
	}
}

void EditorDataTableGrid::populate_editor_theme(const Ref<Theme> &p_theme) {
	const StringName tree = SNAME("Tree");
	const StringName grid = SNAME("DataTableGrid");
	for (const char *style_name : { "panel", "focus", "title_button_normal", "hovered", "selected", "selected_focus", "cursor", "cursor_unfocused" }) {
		p_theme->set_stylebox(style_name, grid, p_theme->get_stylebox(style_name, tree));
	}
	p_theme->set_stylebox("title_type_chip", grid, p_theme->get_stylebox("hovered", tree));
	for (const char *color_name : { "font_color", "font_selected_color", "font_disabled_color", "title_button_color", "guide_color" }) {
		p_theme->set_color(color_name, grid, p_theme->get_color(color_name, tree));
	}
	p_theme->set_color("title_type_color", grid, p_theme->get_color("font_disabled_color", tree));
	p_theme->set_color("title_invalid_color", grid, p_theme->get_color(SNAME("error_color"), EditorStringName(Editor)));
	// Every second row a little lighter (dark themes) or darker (light themes), as the mock-ups draw the grids.
	Color stripe = p_theme->get_color("font_color", tree);
	stripe.a = 0.04;
	p_theme->set_color("row_stripe_color", grid, stripe);
	for (const char *font_name : { "font", "title_button_font" }) {
		p_theme->set_font(font_name, grid, p_theme->get_font(font_name, tree));
	}
	for (const char *size_name : { "font_size", "title_button_font_size" }) {
		p_theme->set_font_size(size_name, grid, p_theme->get_font_size(size_name, tree));
	}
	for (const char *icon_name : { "checked", "unchecked" }) {
		p_theme->set_icon(icon_name, grid, p_theme->get_icon(icon_name, tree));
	}
	p_theme->set_icon("sort_ascending", grid, p_theme->get_icon(SNAME("ArrowUp"), EditorStringName(EditorIcons)));
	p_theme->set_icon("sort_descending", grid, p_theme->get_icon(SNAME("ArrowDown"), EditorStringName(EditorIcons)));
	for (const char *constant_name : { "h_separation", "v_separation" }) {
		p_theme->set_constant(constant_name, grid, p_theme->get_constant(constant_name, tree));
	}
}

EditorDataTableGrid::EditorDataTableGrid() {
}

void EditorDataTableGrid::style_toolbar(DataTableContainer *p_container, const Control *p_theme_owner) {
	struct ToolbarButton {
		Button *button;
		const char *icon;
		String tooltip;
	};
	const ToolbarButton buttons[] = {
		{ p_container->get_add_button(), "Add", TTR("Add a row after the selected one (Insert).") },
		{ p_container->get_remove_button(), "Remove", TTR("Remove the selected rows (Delete).") },
		{ p_container->get_undo_button(), "RotateLeft", vformat(TTR("Undo (%s)."), ED_GET_SHORTCUT("ui_undo")->get_as_text()) },
		{ p_container->get_redo_button(), "RotateRight", vformat(TTR("Redo (%s)."), ED_GET_SHORTCUT("ui_redo")->get_as_text()) },
	};
	for (const ToolbarButton &entry : buttons) {
		entry.button->set_theme_type_variation(SceneStringName(FlatButton));
		entry.button->set_button_icon(p_theme_owner->get_editor_theme_icon(entry.icon));
		entry.button->set_text(String());
		entry.button->set_tooltip_text(entry.tooltip);
	}
}
