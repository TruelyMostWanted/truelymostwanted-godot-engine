/**************************************************************************/
/*  bitmask_edit.cpp                                                      */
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

#include "bitmask_edit.h"

#include "core/config/project_settings.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box.h"
#include "scene/resources/text_line.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"

// The bit inside its 64-bit number: bits 1 and 65 are both the lowest one.
static uint64_t _get_bit(int p_bit_number) {
	return uint64_t(1) << ((p_bit_number - 1) % 64);
}

// A name cell from left to right, in both directions of writing as in the mockup.
static constexpr int NAME_MARGIN_LEFT = 4;
static constexpr int NAME_ICON_SEPARATION = 6;
static constexpr int NAME_MARGIN_RIGHT = 8;

// Widens the columns until they fill the room: first the ones with a cut name, then the narrow ones.
static void _share_room(LocalVector<float> &r_widths, const LocalVector<float> &p_full_widths, float p_room) {
	float free_room = p_room;
	for (const float width : r_widths) {
		free_room -= width;
	}

	while (free_room >= 1) {
		int cut_count = 0;
		for (uint32_t i = 0; i < r_widths.size(); i++) {
			cut_count += r_widths[i] < p_full_widths[i];
		}
		if (cut_count == 0) {
			break;
		}
		const float share = MAX(Math::floor(free_room / cut_count), 1);
		for (uint32_t i = 0; i < r_widths.size(); i++) {
			const float added = MIN(MIN(share, free_room), p_full_widths[i] - r_widths[i]);
			r_widths[i] += added;
			free_room -= added;
		}
	}
	if (free_room < 1) {
		return;
	}

	// The same width for all, except for columns that need more.
	float common_width = p_room / r_widths.size();
	while (true) {
		float common_room = p_room;
		int common_count = 0;
		for (const float width : r_widths) {
			if (width > common_width) {
				common_room -= width;
			} else {
				common_count++;
			}
		}
		if (common_count == 0 || common_room / common_count >= common_width) {
			break;
		}
		common_width = common_room / common_count;
	}
	for (float &width : r_widths) {
		width = MAX(width, Math::floor(common_width));
	}
}

bool BitmaskEdit::_is_bit_number_valid(int p_bit_number) const {
	ERR_FAIL_COND_V_MSG(p_bit_number < 1 || p_bit_number > bit_count, false, vformat("Bit number must be between 1 and %d inclusive, but is %d.", bit_count, p_bit_number));
	return true;
}

String BitmaskEdit::_get_name_from_setting(int p_bit_number) const {
	if (names_setting.is_empty()) {
		return String();
	}
	const ProjectSettings *settings = ProjectSettings::get_singleton();

	// One setting with a list of texts.
	if (settings->has_setting(names_setting)) {
		const Variant names = settings->get_setting_with_override(names_setting);
		if (names.get_type() == Variant::PACKED_STRING_ARRAY) {
			const PackedStringArray list = names;
			return p_bit_number <= list.size() ? list[p_bit_number - 1] : String();
		}
		if (names.get_type() == Variant::ARRAY) {
			const Array list = names;
			return p_bit_number <= list.size() && list[p_bit_number - 1].is_string() ? String(list[p_bit_number - 1]) : String();
		}
	}

	// A group with one setting per bit.
	const String layer_setting = vformat("%s/layer_%d", names_setting, p_bit_number);
	if (settings->has_setting(layer_setting)) {
		const Variant layer_name = settings->get_setting_with_override(layer_setting);
		return layer_name.is_string() ? String(layer_name) : String();
	}
	return String();
}

String BitmaskEdit::_get_name(int p_bit_number) const {
	if (p_bit_number <= bit_names.size() && !bit_names[p_bit_number - 1].is_empty()) {
		return bit_names[p_bit_number - 1];
	}
	return _get_name_from_setting(p_bit_number);
}

LocalVector<int> BitmaskEdit::_get_shown_bits() const {
	LocalVector<int> shown_bits;
	for (int i = 1; i <= bit_count; i++) {
		if (unnamed_bits_visible || !_get_name(i).is_empty()) {
			shown_bits.push_back(i);
		}
	}
	return shown_bits;
}

String BitmaskEdit::_get_cell_text(int p_bit_number) const {
	const String bit_name = _get_name(p_bit_number);
	return bit_name.is_empty() ? itos(p_bit_number) : atr(bit_name);
}

float BitmaskEdit::_get_text_width(const String &p_text) const {
	return Math::ceil(theme_cache.font->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size).width);
}

Size2 BitmaskEdit::_get_icon_size() const {
	// The largest one, so that a cell does not move when its state changes.
	return theme_cache.checked_icon->get_size()
			.max(theme_cache.checked_disabled_icon->get_size())
			.max(theme_cache.unchecked_icon->get_size())
			.max(theme_cache.unchecked_disabled_icon->get_size())
			.max(theme_cache.indeterminate_icon->get_size())
			.max(theme_cache.indeterminate_disabled_icon->get_size());
}

float BitmaskEdit::_get_name_margin() const {
	const float scale = get_theme_default_base_scale();
	return Math::round(NAME_MARGIN_LEFT * scale) + _get_icon_size().width + Math::round(NAME_ICON_SEPARATION * scale) + Math::round(NAME_MARGIN_RIGHT * scale);
}

BitmaskEdit::Grid BitmaskEdit::_get_grid(bool p_share_room) const {
	Grid grid;
	grid.bits = _get_shown_bits();
	const int column_count = MIN(int(grid.bits.size()), columns);
	if (column_count == 0) {
		return grid;
	}
	const float cell_height = MAX(theme_cache.cell_height, 0);

	if (!names_visible) {
		// All number cells have the same size.
		Size2 cell_size(cell_height, cell_height);
		for (const int bit_number : grid.bits) {
			cell_size = cell_size.max(theme_cache.font->get_string_size(itos(bit_number), HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size));
		}
		cell_size = cell_size.ceil();
		grid.column_widths.resize_initialized(column_count);
		for (float &width : grid.column_widths) {
			width = cell_size.width;
		}
		grid.cell_height = cell_size.height;
		return grid;
	}

	// A column of names is as wide as its widest cell.
	const float margin = _get_name_margin();
	const float name_max_width = MAX(theme_cache.name_max_width, 0);
	LocalVector<float> full_widths; // With no name cut.
	grid.column_widths.resize_initialized(column_count);
	full_widths.resize_initialized(column_count);
	for (uint32_t i = 0; i < grid.bits.size(); i++) {
		const int column = i % columns;
		const float text_width = _get_text_width(_get_cell_text(grid.bits[i]));
		// A number is never cut.
		const float shown_width = _get_name(grid.bits[i]).is_empty() ? text_width : MIN(text_width, name_max_width);
		grid.column_widths[column] = MAX(grid.column_widths[column], margin + shown_width);
		full_widths[column] = MAX(full_widths[column], margin + text_width);
	}
	// Names may need a fallback font, so the height is the one of the whole font.
	const float font_height = theme_cache.font->get_height(theme_cache.font_size);
	grid.cell_height = Math::ceil(MAX(MAX(cell_height, font_height), _get_icon_size().height));

	if (p_share_room) {
		const float room = Math::floor(get_size().width) - (column_count - 1) * MAX(theme_cache.h_separation, 0);
		_share_room(grid.column_widths, full_widths, room);
	}
	return grid;
}

Rect2 BitmaskEdit::_get_cell_rect(int p_cell, const Grid &p_grid) const {
	const int column = p_cell % columns;
	Rect2 rect(0, (p_cell / columns) * (p_grid.cell_height + MAX(theme_cache.v_separation, 0)), p_grid.column_widths[column], p_grid.cell_height);
	for (int i = 0; i < column; i++) {
		rect.position.x += p_grid.column_widths[i] + MAX(theme_cache.h_separation, 0);
	}
	if (is_layout_rtl()) {
		rect.position.x = get_size().width - rect.position.x - rect.size.width;
	}
	return rect;
}

int BitmaskEdit::_get_cell_at(const Point2 &p_position, const Grid &p_grid) const {
	for (uint32_t i = 0; i < p_grid.bits.size(); i++) {
		if (_get_cell_rect(i, p_grid).has_point(p_position)) {
			return i;
		}
	}
	return -1;
}

String BitmaskEdit::_get_cell_tooltip(const Point2 &p_position) const {
	const Grid grid = _get_grid(true);
	const int cell = _get_cell_at(p_position, grid);
	if (cell < 0 || _get_name(grid.bits[cell]).is_empty()) {
		return String();
	}
	const String text = _get_cell_text(grid.bits[cell]);
	if (names_visible && _get_text_width(text) <= get_name_rect(_get_cell_rect(cell, grid)).size.width) {
		return String();
	}
	return text;
}

void BitmaskEdit::_set_hovered_cell(int p_cell) {
	if (hovered_cell == p_cell) {
		return;
	}
	hovered_cell = p_cell;
	queue_redraw();
}

void BitmaskEdit::_draw_number_cell(int p_bit_number, const Rect2 &p_rect, bool p_hovered) const {
	const bool on = get_bit_value(p_bit_number);
	const bool mixed = is_bit_mixed(p_bit_number);

	Ref<StyleBox> style = theme_cache.off_style;
	Color color = theme_cache.font_color;
	if (!editable) {
		style = on ? theme_cache.on_disabled_style : theme_cache.disabled_style;
		// Light digits would not be readable on the light cell.
		color = on ? Color(theme_cache.font_on_color, theme_cache.font_on_color.a * 0.8f) : theme_cache.font_disabled_color;
	} else if (on) {
		style = theme_cache.on_style;
		color = theme_cache.font_on_color;
	} else if (mixed) {
		style = theme_cache.mixed_style;
		color = theme_cache.font_hover_color;
	} else if (p_hovered) {
		style = theme_cache.hover_style;
		color = theme_cache.font_hover_color;
	}

	const RID ci = get_canvas_item();
	style->draw(ci, p_rect);

	const Point2 text_position = p_rect.position + Point2(0, get_text_baseline(p_rect.size.height));
	theme_cache.font->draw_string(ci, text_position, itos(p_bit_number), HORIZONTAL_ALIGNMENT_CENTER, p_rect.size.width, theme_cache.font_size, color);

	if (mixed) {
		const float scale = get_theme_default_base_scale();
		const Size2 dash_size = Size2(p_rect.size.width - 16 * scale, 2 * scale).maxf(1).round();
		const Point2 dash_position((p_rect.size.width - dash_size.width) / 2, p_rect.size.height - Math::round(4 * scale) - dash_size.height);
		RenderingServer::get_singleton()->canvas_item_add_rect(ci, Rect2(p_rect.position + dash_position, dash_size), color);
	}
}

void BitmaskEdit::_draw_name_cell(int p_bit_number, const Rect2 &p_rect, bool p_hovered) const {
	const bool on = get_bit_value(p_bit_number);
	const bool mixed = is_bit_mixed(p_bit_number);

	Ref<Texture2D> icon = editable ? theme_cache.unchecked_icon : theme_cache.unchecked_disabled_icon;
	if (on) {
		icon = editable ? theme_cache.checked_icon : theme_cache.checked_disabled_icon;
	} else if (mixed) {
		icon = editable ? theme_cache.indeterminate_icon : theme_cache.indeterminate_disabled_icon;
	}
	Color color = theme_cache.font_color;
	if (!editable) {
		color = theme_cache.font_disabled_color;
	} else if (on || mixed || p_hovered) {
		color = theme_cache.font_hover_color;
	}

	const RID ci = get_canvas_item();
	const Rect2 icon_rect = get_icon_rect(p_rect);
	icon->draw(ci, icon_rect.position + ((icon_rect.size - icon->get_size()) / 2).floor());

	const Rect2 name_rect = get_name_rect(p_rect);
	if (name_rect.size.width <= 0) {
		return; // A text line without a width is not cut.
	}
	Ref<TextLine> line;
	line.instantiate();
	line->add_string(_get_cell_text(p_bit_number), theme_cache.font, theme_cache.font_size);
	line->set_width(name_rect.size.width);
	line->set_horizontal_alignment(is_layout_rtl() ? HORIZONTAL_ALIGNMENT_RIGHT : HORIZONTAL_ALIGNMENT_LEFT);
	line->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS_FORCE); // Short names too.
	const float baseline = p_rect.position.y + get_text_baseline(p_rect.size.height);
	line->draw(ci, Point2(name_rect.position.x, baseline - line->get_line_ascent()), color);
}

void BitmaskEdit::_cells_changed() {
	update_minimum_size();
	queue_redraw();
}

void BitmaskEdit::_project_settings_changed() {
	if (!names_setting.is_empty()) {
		_cells_changed();
		update_configuration_warnings();
	}
}

void BitmaskEdit::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			ProjectSettings::get_singleton()->connect(SNAME("settings_changed"), callable_mp(this, &BitmaskEdit::_project_settings_changed));
		} break;

		case NOTIFICATION_EXIT_TREE: {
			ProjectSettings::get_singleton()->disconnect(SNAME("settings_changed"), callable_mp(this, &BitmaskEdit::_project_settings_changed));
		} break;

		case NOTIFICATION_MOUSE_EXIT: {
			_set_hovered_cell(-1);
		} break;

		case NOTIFICATION_DRAW: {
			const Grid grid = _get_grid(true);
			for (uint32_t i = 0; i < grid.bits.size(); i++) {
				const Rect2 rect = _get_cell_rect(i, grid);
				const bool hovered = int(i) == hovered_cell;
				if (names_visible) {
					_draw_name_cell(grid.bits[i], rect, hovered);
				} else {
					_draw_number_cell(grid.bits[i], rect, hovered);
				}
			}
		} break;
	}
}

void BitmaskEdit::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());

	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		_set_hovered_cell(_get_cell_at(motion->get_position(), _get_grid(true)));
	}
}

Size2 BitmaskEdit::get_minimum_size() const {
	const Grid grid = _get_grid(false);
	if (grid.bits.is_empty()) {
		return Size2();
	}
	const int row_count = Math::division_round_up(int(grid.bits.size()), columns);
	Size2 minimum_size((grid.column_widths.size() - 1) * MAX(theme_cache.h_separation, 0), row_count * grid.cell_height + (row_count - 1) * MAX(theme_cache.v_separation, 0));
	for (const float width : grid.column_widths) {
		minimum_size.width += width;
	}
	return minimum_size;
}

String BitmaskEdit::get_tooltip(const Point2 &p_pos) const {
	const String tooltip = _get_cell_tooltip(p_pos);
	return tooltip.is_empty() ? Control::get_tooltip(p_pos) : tooltip;
}

Node::AutoTranslateMode BitmaskEdit::get_tooltip_auto_translate_mode_at(const Point2 &p_at) const {
	// The name of a cell is already translated.
	return _get_cell_tooltip(p_at).is_empty() ? Control::get_tooltip_auto_translate_mode_at(p_at) : AUTO_TRANSLATE_MODE_DISABLED;
}

Rect2 BitmaskEdit::get_cell_rect(int p_bit_number) const {
	const Grid grid = _get_grid(true);
	const int64_t cell = grid.bits.find(p_bit_number);
	return cell < 0 ? Rect2() : _get_cell_rect(cell, grid);
}

float BitmaskEdit::get_text_baseline(float p_cell_height) const {
	const float text_top = (p_cell_height - theme_cache.font->get_height(theme_cache.font_size)) / 2;
	return Math::floor(text_top + theme_cache.font->get_ascent(theme_cache.font_size));
}

Rect2 BitmaskEdit::get_icon_rect(const Rect2 &p_cell_rect) const {
	const float scale = get_theme_default_base_scale();
	const Size2 icon_size = _get_icon_size();
	Point2 icon_position(Math::round(NAME_MARGIN_LEFT * scale), Math::floor((p_cell_rect.size.height - icon_size.height) / 2));
	if (is_layout_rtl()) {
		icon_position.x = p_cell_rect.size.width - Math::round(NAME_MARGIN_RIGHT * scale) - icon_size.width;
	}
	return Rect2(p_cell_rect.position + icon_position, icon_size);
}

Rect2 BitmaskEdit::get_name_rect(const Rect2 &p_cell_rect) const {
	const float scale = get_theme_default_base_scale();
	Rect2 rect = p_cell_rect;
	rect.position.x += Math::round(NAME_MARGIN_LEFT * scale);
	if (!is_layout_rtl()) {
		rect.position.x += _get_icon_size().width + Math::round(NAME_ICON_SEPARATION * scale);
	}
	rect.size.width -= _get_name_margin();
	return rect;
}

void BitmaskEdit::set_bit_count(int p_bit_count) {
	ERR_FAIL_COND_MSG(p_bit_count < 1 || p_bit_count > MAX_BIT_COUNT, vformat("Bit count must be between 1 and %d inclusive, but is %d.", MAX_BIT_COUNT, p_bit_count));
	if (bit_count == p_bit_count) {
		return;
	}
	bit_count = p_bit_count;
	notify_property_list_changed(); // The inspector shows high_value only above 64 bits.
	update_configuration_warnings();
	_cells_changed();
}

int BitmaskEdit::get_bit_count() const {
	return bit_count;
}

void BitmaskEdit::set_columns(int p_columns) {
	ERR_FAIL_COND_MSG(p_columns < 1 || p_columns > MAX_BIT_COUNT, vformat("Columns must be between 1 and %d inclusive, but is %d.", MAX_BIT_COUNT, p_columns));
	if (columns == p_columns) {
		return;
	}
	columns = p_columns;
	_cells_changed();
}

int BitmaskEdit::get_columns() const {
	return columns;
}

void BitmaskEdit::set_bit_names(const PackedStringArray &p_bit_names) {
	bit_names = p_bit_names;
	update_configuration_warnings();
	_cells_changed();
}

PackedStringArray BitmaskEdit::get_bit_names() const {
	return bit_names;
}

void BitmaskEdit::set_names_setting(const String &p_names_setting) {
	names_setting = p_names_setting;
	update_configuration_warnings();
	_cells_changed();
}

String BitmaskEdit::get_names_setting() const {
	return names_setting;
}

void BitmaskEdit::set_names_visible(bool p_visible) {
	if (names_visible == p_visible) {
		return;
	}
	names_visible = p_visible;
	_cells_changed();
}

bool BitmaskEdit::are_names_visible() const {
	return names_visible;
}

void BitmaskEdit::set_unnamed_bits_visible(bool p_visible) {
	unnamed_bits_visible = p_visible;
	update_configuration_warnings();
	_cells_changed();
}

bool BitmaskEdit::are_unnamed_bits_visible() const {
	return unnamed_bits_visible;
}

void BitmaskEdit::set_editable(bool p_editable) {
	if (editable == p_editable) {
		return;
	}
	editable = p_editable;
	queue_redraw();
}

bool BitmaskEdit::is_editable() const {
	return editable;
}

String BitmaskEdit::get_bit_name(int p_bit_number) const {
	if (!_is_bit_number_valid(p_bit_number)) {
		return String();
	}
	return _get_name(p_bit_number);
}

void BitmaskEdit::set_value(int64_t p_value) {
	value = uint64_t(p_value);
	mixed_bits = 0;
	queue_redraw();
}

int64_t BitmaskEdit::get_value() const {
	return int64_t(value);
}

void BitmaskEdit::set_high_value(int64_t p_high_value) {
	high_value = uint64_t(p_high_value);
	high_mixed_bits = 0;
	queue_redraw();
}

int64_t BitmaskEdit::get_high_value() const {
	return int64_t(high_value);
}

void BitmaskEdit::set_bit_value(int p_bit_number, bool p_value) {
	if (!_is_bit_number_valid(p_bit_number)) {
		return;
	}
	uint64_t &bits = p_bit_number > 64 ? high_value : value;
	uint64_t &mixed = p_bit_number > 64 ? high_mixed_bits : mixed_bits;
	const uint64_t bit = _get_bit(p_bit_number);
	if (p_value) {
		bits |= bit;
	} else {
		bits &= ~bit;
	}
	mixed &= ~bit;
	queue_redraw();
}

bool BitmaskEdit::get_bit_value(int p_bit_number) const {
	if (!_is_bit_number_valid(p_bit_number)) {
		return false;
	}
	return (p_bit_number > 64 ? high_value : value) & _get_bit(p_bit_number);
}

void BitmaskEdit::set_bit_mixed(int p_bit_number, bool p_mixed) {
	if (!_is_bit_number_valid(p_bit_number)) {
		return;
	}
	uint64_t &bits = p_bit_number > 64 ? high_value : value;
	uint64_t &mixed = p_bit_number > 64 ? high_mixed_bits : mixed_bits;
	const uint64_t bit = _get_bit(p_bit_number);
	if (p_mixed) {
		mixed |= bit;
		bits &= ~bit;
	} else {
		mixed &= ~bit; // A mixed bit is already off in the value.
	}
	queue_redraw();
}

bool BitmaskEdit::is_bit_mixed(int p_bit_number) const {
	if (!_is_bit_number_valid(p_bit_number)) {
		return false;
	}
	return (p_bit_number > 64 ? high_mixed_bits : mixed_bits) & _get_bit(p_bit_number);
}

void BitmaskEdit::show_values(const PackedInt64Array &p_values) {
	uint64_t on_in_all = p_values.is_empty() ? 0 : UINT64_MAX;
	uint64_t on_in_any = 0;
	for (const int64_t unit_value : p_values) {
		on_in_all &= uint64_t(unit_value);
		on_in_any |= uint64_t(unit_value);
	}
	value = on_in_all;
	mixed_bits = on_in_any & ~on_in_all;
	queue_redraw();
}

PackedStringArray BitmaskEdit::get_configuration_warnings() const {
	PackedStringArray warnings = Control::get_configuration_warnings();

	if (!names_setting.is_empty()) {
		bool has_names = false;
		for (int i = 1; i <= MAX_BIT_COUNT && !has_names; i++) {
			has_names = !_get_name_from_setting(i).is_empty();
		}
		if (!has_names) {
			warnings.push_back(vformat(RTR("The project setting \"%s\" has no names. The cells show numbers."), names_setting));
		}
	}
	if (_get_shown_bits().is_empty()) {
		warnings.push_back(RTR("No bit has a name, so nothing is shown."));
	}
	return warnings;
}

void BitmaskEdit::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "high_value" && bit_count <= 64) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR; // Hidden bits are still saved.
	}
}

void BitmaskEdit::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bit_count", "value"), &BitmaskEdit::set_bit_count);
	ClassDB::bind_method(D_METHOD("get_bit_count"), &BitmaskEdit::get_bit_count);
	ClassDB::bind_method(D_METHOD("set_columns", "value"), &BitmaskEdit::set_columns);
	ClassDB::bind_method(D_METHOD("get_columns"), &BitmaskEdit::get_columns);
	ClassDB::bind_method(D_METHOD("set_bit_names", "value"), &BitmaskEdit::set_bit_names);
	ClassDB::bind_method(D_METHOD("get_bit_names"), &BitmaskEdit::get_bit_names);
	ClassDB::bind_method(D_METHOD("set_names_setting", "value"), &BitmaskEdit::set_names_setting);
	ClassDB::bind_method(D_METHOD("get_names_setting"), &BitmaskEdit::get_names_setting);
	ClassDB::bind_method(D_METHOD("set_names_visible", "value"), &BitmaskEdit::set_names_visible);
	ClassDB::bind_method(D_METHOD("are_names_visible"), &BitmaskEdit::are_names_visible);
	ClassDB::bind_method(D_METHOD("set_unnamed_bits_visible", "value"), &BitmaskEdit::set_unnamed_bits_visible);
	ClassDB::bind_method(D_METHOD("are_unnamed_bits_visible"), &BitmaskEdit::are_unnamed_bits_visible);
	ClassDB::bind_method(D_METHOD("set_editable", "value"), &BitmaskEdit::set_editable);
	ClassDB::bind_method(D_METHOD("is_editable"), &BitmaskEdit::is_editable);
	ClassDB::bind_method(D_METHOD("set_value", "value"), &BitmaskEdit::set_value);
	ClassDB::bind_method(D_METHOD("get_value"), &BitmaskEdit::get_value);
	ClassDB::bind_method(D_METHOD("set_high_value", "value"), &BitmaskEdit::set_high_value);
	ClassDB::bind_method(D_METHOD("get_high_value"), &BitmaskEdit::get_high_value);

	ClassDB::bind_method(D_METHOD("get_bit_name", "bit_number"), &BitmaskEdit::get_bit_name);
	ClassDB::bind_method(D_METHOD("set_bit_value", "bit_number", "value"), &BitmaskEdit::set_bit_value);
	ClassDB::bind_method(D_METHOD("get_bit_value", "bit_number"), &BitmaskEdit::get_bit_value);
	ClassDB::bind_method(D_METHOD("set_bit_mixed", "bit_number", "mixed"), &BitmaskEdit::set_bit_mixed);
	ClassDB::bind_method(D_METHOD("is_bit_mixed", "bit_number"), &BitmaskEdit::is_bit_mixed);
	ClassDB::bind_method(D_METHOD("show_values", "values"), &BitmaskEdit::show_values);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "bit_count", PROPERTY_HINT_RANGE, "1,128,1"), "set_bit_count", "get_bit_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "high_value"), "set_high_value", "get_high_value");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "columns", PROPERTY_HINT_RANGE, "1,128,1"), "set_columns", "get_columns");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "bit_names"), "set_bit_names", "get_bit_names");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "names_setting", PROPERTY_HINT_ENUM_SUGGESTION, "layer_names/2d_render,layer_names/2d_physics,layer_names/2d_navigation,layer_names/3d_render,layer_names/3d_physics,layer_names/3d_navigation,layer_names/avoidance"), "set_names_setting", "get_names_setting");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "names_visible"), "set_names_visible", "are_names_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "unnamed_bits_visible"), "set_unnamed_bits_visible", "are_unnamed_bits_visible");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editable"), "set_editable", "is_editable");

	ADD_SIGNAL(MethodInfo("bit_toggled", PropertyInfo(Variant::INT, "bit_number"), PropertyInfo(Variant::BOOL, "toggled_on")));
	ADD_SIGNAL(MethodInfo("value_changed", PropertyInfo(Variant::INT, "value")));

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, BitmaskEdit, cell_height);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, BitmaskEdit, h_separation);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, BitmaskEdit, v_separation);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, BitmaskEdit, name_max_width);

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, BitmaskEdit, font_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, BitmaskEdit, font_hover_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, BitmaskEdit, font_on_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, BitmaskEdit, font_disabled_color);

	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT, BitmaskEdit, font);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, BitmaskEdit, font_size);

	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_ICON, BitmaskEdit, checked_icon, "checked");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_ICON, BitmaskEdit, checked_disabled_icon, "checked_disabled");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_ICON, BitmaskEdit, unchecked_icon, "unchecked");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_ICON, BitmaskEdit, unchecked_disabled_icon, "unchecked_disabled");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_ICON, BitmaskEdit, indeterminate_icon, "indeterminate");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_ICON, BitmaskEdit, indeterminate_disabled_icon, "indeterminate_disabled");

	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, BitmaskEdit, off_style, "off");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, BitmaskEdit, hover_style, "hover");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, BitmaskEdit, on_style, "on");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, BitmaskEdit, mixed_style, "mixed");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, BitmaskEdit, disabled_style, "disabled");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, BitmaskEdit, on_disabled_style, "on_disabled");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, BitmaskEdit, focus_style, "focus");
}
