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
#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/scroll_bar.h"
#include "scene/gui/scroll_container.h"
#include "scene/resources/font.h"
#include "scene/resources/style_box.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/text_line.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"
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

static bool _is_key_pressed(const Ref<InputEvent> &p_event, const StringName &p_action, bool p_allow_echo) {
	if (!p_event->is_action_pressed(p_action, p_allow_echo, true)) {
		return false;
	}
	// A stick sends many events while it is held.
	const Ref<InputEventJoypadMotion> stick = p_event;
	return stick.is_null() || Input::get_singleton()->is_action_just_pressed_by_event(p_action, p_event);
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
	for (int i = first_bit_number; i <= bit_count; i++) {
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

LocalVector<int> BitmaskEdit::_get_bits_between(const Point2 &p_from, const Point2 &p_to, const Grid &p_grid) const {
	LocalVector<Pair<real_t, int>> hits; // The distance from the start, and the bit.
	for (uint32_t i = 0; i < p_grid.bits.size(); i++) {
		Rect2 rect = _get_cell_rect(i, p_grid);
		rect.size -= Size2(0.01, 0.01); // The right and bottom edges are outside, as in has_point().
		Point2 entry;
		if (rect.intersects_segment(p_from, p_to, &entry)) {
			hits.push_back(Pair<real_t, int>(p_from.distance_squared_to(entry), p_grid.bits[i]));
		}
	}
	hits.sort_custom<PairSort<real_t, int>>();

	LocalVector<int> bits;
	for (const Pair<real_t, int> &hit : hits) {
		bits.push_back(hit.second);
	}
	return bits;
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

int BitmaskEdit::_get_current_cell(const Grid &p_grid) const {
	if (p_grid.bits.is_empty()) {
		return -1;
	}
	return MAX(int(p_grid.bits.find(current_bit)), 0);
}

void BitmaskEdit::_set_current_bit(int p_bit_number) {
	current_bit = p_bit_number;
	queue_redraw();
}

void BitmaskEdit::_scroll_pages_to(const Rect2 &p_cell_rect) {
	Rect2 rect = p_cell_rect;
	const CanvasItem *item = this;
	for (CanvasItem *parent = get_parent_item(); parent; parent = parent->get_parent_item()) {
		rect = item->get_transform().xform(rect);
		item = parent;
		ScrollContainer *page = Object::cast_to<ScrollContainer>(parent);
		if (!page || !page->is_following_focus()) {
			continue;
		}

		Rect2 view(Point2(), page->get_size());
		if (page->get_v_scroll_bar()->is_visible()) {
			const float bar_width = page->get_v_scroll_bar()->get_size().width;
			view.size.width -= bar_width;
			view.position.x = page->is_layout_rtl() ? bar_width : 0;
		}
		if (page->get_h_scroll_bar()->is_visible()) {
			view.size.height -= page->get_h_scroll_bar()->get_size().height;
		}
		// No farther than needed. A cell that is larger than the view shows its start.
		const Vector2 distance = (rect.get_end() - view.get_end()).maxf(0).min(rect.position - view.position);
		const Vector2 old_scroll(page->get_h_scroll(), page->get_v_scroll());
		page->set_h_scroll(old_scroll.x + distance.x);
		page->set_v_scroll(old_scroll.y + distance.y);
		// The page moves its content later, but the pages around it need the new place now.
		rect.position -= Vector2(page->get_h_scroll(), page->get_v_scroll()) - old_scroll;
	}
}

void BitmaskEdit::_scroll_pages_to_current() {
	const Grid grid = _get_grid(true);
	const int cell = _get_current_cell(grid);
	// A click or tap hides the focus, the player already sees that cell.
	if (cell >= 0 && has_focus(true)) {
		_scroll_pages_to(_get_cell_rect(cell, grid));
	}
}

void BitmaskEdit::_switch_bit(int p_bit_number, bool p_on) {
	// During a drag, the game may have changed the control in a signal.
	if (!editable || p_bit_number > bit_count) {
		return;
	}
	if (get_bit_value(p_bit_number) == p_on && !is_bit_mixed(p_bit_number)) {
		return;
	}
	set_bit_value(p_bit_number, p_on);
	emit_signal(SNAME("bit_toggled"), p_bit_number, p_on);
	emit_signal(SceneStringName(value_changed), get_value());
}

void BitmaskEdit::_toggle_bit(int p_bit_number) {
	_set_current_bit(p_bit_number);
	// A mixed bit is off in the value, so it turns on.
	_switch_bit(p_bit_number, !get_bit_value(p_bit_number));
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

void BitmaskEdit::_accessibility_action_click(const Variant &p_data, int p_bit_number) {
	if (editable && p_bit_number <= bit_count) {
		_toggle_bit(p_bit_number);
	}
}

void BitmaskEdit::_accessibility_action_focus(const Variant &p_data, int p_bit_number) {
	if (editable) {
		_set_current_bit(p_bit_number);
		grab_focus();
	}
}

void BitmaskEdit::_update_accessibility() {
	AccessibilityServer *server = AccessibilityServer::get_singleton();
	const RID element = get_accessibility_element();
	ERR_FAIL_COND(element.is_null());
	server->update_set_role(element, AccessibilityServerEnums::AccessibilityRole::ROLE_PANEL);

	const Grid grid = _get_grid(true);
	while (accessibility_cell_elements.size() < grid.bits.size()) {
		// A check box has no mixed state here, so the state is read as text.
		accessibility_cell_elements.push_back(server->create_sub_element(element, AccessibilityServerEnums::AccessibilityRole::ROLE_BUTTON));
	}
	for (uint32_t i = 0; i < accessibility_cell_elements.size(); i++) {
		const RID cell_element = accessibility_cell_elements[i];
		// Elements cannot be freed during an update.
		const bool shown = i < grid.bits.size();
		server->update_set_flag(cell_element, AccessibilityServerEnums::AccessibilityFlags::FLAG_HIDDEN, !shown);
		if (!shown) {
			continue;
		}
		const int bit_number = grid.bits[i];
		String state = get_bit_value(bit_number) ? RTR("on") : RTR("off");
		if (is_bit_mixed(bit_number)) {
			state = RTR("mixed");
		}
		server->update_set_name(cell_element, _get_cell_text(bit_number));
		server->update_set_extra_info(cell_element, state);
		server->update_set_bounds(cell_element, _get_cell_rect(i, grid));
		server->update_set_flag(cell_element, AccessibilityServerEnums::AccessibilityFlags::FLAG_DISABLED, !editable);
		if (editable) {
			server->update_add_action(cell_element, AccessibilityServerEnums::AccessibilityAction::ACTION_CLICK, callable_mp(this, &BitmaskEdit::_accessibility_action_click).bind(bit_number));
			server->update_add_action(cell_element, AccessibilityServerEnums::AccessibilityAction::ACTION_FOCUS, callable_mp(this, &BitmaskEdit::_accessibility_action_focus).bind(bit_number));
		}
	}
}

RID BitmaskEdit::get_focused_accessibility_element() const {
	const int cell = _get_current_cell(_get_grid(true));
	return cell >= 0 && cell < int(accessibility_cell_elements.size()) ? accessibility_cell_elements[cell] : get_accessibility_element();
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
			_cancel_input();
			accessibility_cell_elements.clear();
			ProjectSettings::get_singleton()->disconnect(SNAME("settings_changed"), callable_mp(this, &BitmaskEdit::_project_settings_changed));
		} break;

		case NOTIFICATION_ACCESSIBILITY_INVALIDATE: {
			accessibility_cell_elements.clear();
		} break;

		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			_update_accessibility();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!is_visible_in_tree()) {
				_cancel_input();
			}
		} break;

		case NOTIFICATION_FOCUS_ENTER: {
			// A page with follow_focus scrolls to the whole control now and moves its content later.
			callable_mp(this, &BitmaskEdit::_scroll_pages_to_current).call_deferred();
		} break;

		case NOTIFICATION_SCROLL_BEGIN: {
			touch_bit = 0; // The finger scrolls the page.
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
			// The frame reaches over the neighbors, so it comes last.
			const int current_cell = _get_current_cell(grid);
			if (current_cell >= 0 && has_focus(true)) {
				const Rect2 rect = _get_cell_rect(current_cell, grid);
				const Ref<StyleBoxFlat> line_style = get_focus_line_style(grid.bits[current_cell], rect.size.height);
				if (line_style.is_valid()) {
					line_style->draw(get_canvas_item(), rect);
				}
				theme_cache.focus_style->draw(get_canvas_item(), rect);
			}
			queue_accessibility_update(); // The screen reader reads what is drawn.
		} break;
	}
}

void BitmaskEdit::_handle_mouse_button(const Ref<InputEventMouseButton> &p_button) {
	if (!p_button->is_pressed()) {
		dragging = false;
		return;
	}
	const Grid grid = _get_grid(true);
	const int cell = _get_cell_at(p_button->get_position(), grid);
	if (cell < 0) {
		return;
	}
	const int bit_number = grid.bits[cell];
	dragging = true;
	drag_state = !get_bit_value(bit_number);
	drag_position = p_button->get_position();
	_toggle_bit(bit_number);
}

void BitmaskEdit::_handle_mouse_motion(const Ref<InputEventMouseMotion> &p_motion) {
	const Grid grid = _get_grid(true);
	_set_hovered_cell(_get_cell_at(p_motion->get_position(), grid));

	if (!p_motion->get_button_mask().has_flag(MouseButtonMask::LEFT)) {
		dragging = false; // The button was released somewhere else.
	}
	if (!dragging) {
		return;
	}
	// A fast mouse jumps over cells.
	const LocalVector<int> bits = _get_bits_between(drag_position, p_motion->get_position(), grid);
	drag_position = p_motion->get_position();
	for (const int bit_number : bits) {
		if (bit_number == current_bit) {
			continue; // Still on the same cell. The game may have changed its bit back.
		}
		_set_current_bit(bit_number);
		_switch_bit(bit_number, drag_state);
	}
}

void BitmaskEdit::_handle_touch(const Ref<InputEventScreenTouch> &p_touch) {
	if (touch_index != -1 && p_touch->get_index() != touch_index) {
		return; // Only the first finger counts.
	}
	if (p_touch->is_pressed() && p_touch->is_long_press()) {
		return; // The finger is already down, maybe in the middle of a swipe.
	}
	const Grid grid = _get_grid(true);
	const int cell = _get_cell_at(p_touch->get_position(), grid);
	const int bit_number = cell < 0 ? 0 : grid.bits[cell];
	if (p_touch->is_pressed()) {
		touch_index = p_touch->get_index();
		touch_bit = bit_number;
		touch_position = p_touch->get_position();
		return;
	}

	const bool tapped = touch_bit > 0 && touch_bit == bit_number && !p_touch->is_canceled();
	touch_index = -1;
	touch_bit = 0;
	if (tapped) {
		_toggle_bit(bit_number);
	}
}

void BitmaskEdit::_handle_touch_drag(const Ref<InputEventScreenDrag> &p_drag) {
	if (p_drag->get_index() != touch_index || touch_bit == 0) {
		return;
	}
	// A finger always moves a little. Farther than half a cell is a swipe, also without a page that scrolls.
	const Grid grid = _get_grid(true);
	const int cell = _get_cell_at(p_drag->get_position(), grid);
	if (cell < 0 || grid.bits[cell] != touch_bit || p_drag->get_position().distance_to(touch_position) > grid.cell_height / 2) {
		touch_bit = 0;
	}
}

void BitmaskEdit::_handle_keys(const Ref<InputEvent> &p_event) {
	const Grid grid = _get_grid(true);
	const int cell = _get_current_cell(grid);
	if (cell < 0) {
		return;
	}
	// By default, ui_accept has no gamepad button.
	const Ref<InputEventJoypadButton> gamepad_button = p_event;
	const bool is_gamepad_a = gamepad_button.is_valid() && gamepad_button->is_pressed() && gamepad_button->get_button_index() == JoyButton::A;
	if (is_gamepad_a || _is_key_pressed(p_event, SNAME("ui_accept"), false)) {
		accept_event();
		grab_focus(); // Shows the frame, also after a click.
		_toggle_bit(grid.bits[cell]);
		return;
	}

	const int cell_count = grid.bits.size();
	const int column = cell % columns;
	const bool left = _is_key_pressed(p_event, SNAME("ui_left"), true);
	const bool right = _is_key_pressed(p_event, SNAME("ui_right"), true);
	int next_cell = cell;
	if (left || right) {
		const bool forward = right != is_layout_rtl();
		if (forward && column + 1 < columns) {
			next_cell = cell + 1;
		} else if (!forward && column > 0) {
			next_cell = cell - 1;
		}
	} else if (_is_key_pressed(p_event, SNAME("ui_up"), true)) {
		next_cell = cell - columns;
	} else if (_is_key_pressed(p_event, SNAME("ui_down"), true)) {
		next_cell = cell + columns;
	}
	if (next_cell == cell || next_cell < 0 || next_cell >= cell_count) {
		return; // At the edge, the viewport moves the focus to the next control.
	}
	accept_event();
	grab_focus();
	_set_current_bit(grid.bits[next_cell]);
	_scroll_pages_to(_get_cell_rect(next_cell, grid));
}

void BitmaskEdit::_cancel_input() {
	dragging = false;
	touch_index = -1;
	touch_bit = 0;
}

void BitmaskEdit::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());

	// The mouse filter lets a swipe through to the page, but a click stays here.
	const Ref<InputEventMouseButton> button = p_event;
	const bool is_left_button = button.is_valid() && button->get_button_index() == MouseButton::LEFT;
	if (is_left_button) {
		accept_event();
	}
	if (p_event->get_device() == InputEvent::DEVICE_ID_EMULATION) {
		return; // The real event comes too.
	}

	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		_handle_mouse_motion(motion);
		return;
	}
	if (!editable) {
		return;
	}
	const Ref<InputEventScreenTouch> touch = p_event;
	const Ref<InputEventScreenDrag> drag = p_event;
	if (is_left_button) {
		_handle_mouse_button(button);
	} else if (touch.is_valid()) {
		_handle_touch(touch);
	} else if (drag.is_valid()) {
		_handle_touch_drag(drag);
	} else {
		_handle_keys(p_event);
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

int BitmaskEdit::get_current_bit() const {
	const Grid grid = _get_grid(true);
	const int cell = _get_current_cell(grid);
	return cell < 0 ? 0 : grid.bits[cell];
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

Ref<StyleBoxFlat> BitmaskEdit::get_focus_line_style(int p_bit_number, float p_cell_height) const {
	const Ref<StyleBoxEmpty> no_frame = theme_cache.focus_style;
	if (names_visible || no_frame.is_valid() || !get_bit_value(p_bit_number)) {
		return Ref<StyleBoxFlat>();
	}

	// The frame can have the color of a cell that is on. The digits never have it, so the line takes their color.
	Ref<StyleBoxFlat> line_style;
	line_style.instantiate();
	line_style->set_draw_center(false);
	line_style->set_border_color(theme_cache.font_on_color);
	// 2 px in a game, 1 px in the small cells of the inspector, where three digits need the room.
	line_style->set_border_width_all(MAX(1, int(Math::round(p_cell_height / 20))));

	// The part of the frame that covers the cell moves the line further inside.
	const Ref<StyleBoxFlat> frame = theme_cache.focus_style;
	float covered = 0;
	if (frame.is_valid()) {
		for (int i = 0; i < 4; i++) {
			const Side side = Side(i);
			const float side_covered = MAX(0.0f, frame->get_border_width(side) - frame->get_expand_margin(side));
			line_style->set_expand_margin(side, -side_covered);
			covered = MAX(covered, side_covered);
		}
	}
	const Ref<StyleBoxFlat> cell_style = theme_cache.on_style;
	if (cell_style.is_valid()) {
		for (int i = 0; i < 4; i++) {
			const Corner corner = Corner(i);
			line_style->set_corner_radius(corner, MAX(0, cell_style->get_corner_radius(corner) - int(covered)));
		}
	}
	return line_style;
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

void BitmaskEdit::set_first_bit_number(int p_bit_number) {
	ERR_FAIL_COND_MSG(p_bit_number < 1 || p_bit_number > MAX_BIT_COUNT, vformat("The first bit number must be between 1 and %d inclusive, but is %d.", MAX_BIT_COUNT, p_bit_number));
	if (first_bit_number == p_bit_number) {
		return;
	}
	first_bit_number = p_bit_number;
	_cells_changed();
}

int BitmaskEdit::get_first_bit_number() const {
	return first_bit_number;
}

void BitmaskEdit::set_bit_count(int p_bit_count) {
	ERR_FAIL_COND_MSG(p_bit_count < 1 || p_bit_count > MAX_BIT_COUNT, vformat("Bit count must be between 1 and %d inclusive, but is %d.", MAX_BIT_COUNT, p_bit_count));
	if (bit_count == p_bit_count) {
		return;
	}
	// The inspector shows high_value only above 64 bits. Not for each count: a new list builds the inspector again.
	const bool list_changes = (bit_count > 64) != (p_bit_count > 64);
	bit_count = p_bit_count;
	if (list_changes) {
		notify_property_list_changed();
	}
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
	_cancel_input();
	set_focus_mode(editable ? FOCUS_ALL : FOCUS_NONE);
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

	ADD_PROPERTY(PropertyInfo(Variant::INT, "value"), "set_value", "get_value");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "high_value"), "set_high_value", "get_high_value");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "bit_count", PROPERTY_HINT_RANGE, "1,128,1"), "set_bit_count", "get_bit_count");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "columns", PROPERTY_HINT_RANGE, "1,128,1"), "set_columns", "get_columns");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "bit_names"), "set_bit_names", "get_bit_names");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "names_setting", PROPERTY_HINT_ENUM_SUGGESTION, "layer_names/2d_render,layer_names/2d_physics,layer_names/2d_navigation,layer_names/3d_render,layer_names/3d_physics,layer_names/3d_navigation,layer_names/avoidance,layer_names/node_tags"), "set_names_setting", "get_names_setting");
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

BitmaskEdit::BitmaskEdit() {
	set_focus_mode(FOCUS_ALL);
	set_mouse_filter(MOUSE_FILTER_PASS); // A page gets the swipes that start on a cell.
}
