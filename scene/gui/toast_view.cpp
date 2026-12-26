/**************************************************************************/
/*  toast_view.cpp                                                        */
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

#include "toast_view.h"

#include "core/config/engine.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/viewport.h"
#include "scene/resources/style_box.h"
#include "scene/resources/style_box_flat.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"
#include "servers/display/display_server.h"
#include "servers/settings/accessibility_settings_server.h"

static bool _is_motion_reduced() {
	const AccessibilitySettingsServer *server = AccessibilitySettingsServer::get_singleton();
	return server && server->is_reducing_motion();
}

// Only these systems report a notch. Elsewhere the safe area is the screen without the task bar.
static bool _has_safe_area() {
#if defined(ANDROID_ENABLED) || defined(IOS_ENABLED) || defined(MACOS_ENABLED)
	return DisplayServer::get_singleton() != nullptr;
#else
	return false;
#endif
}

////////////////// ToastViewItem

void ToastViewItem::_draw_stripe() {
	const Ref<StyleBox> &style = view->theme_cache.panel;
	if (view->theme_cache.stripe_width <= 0 || style.is_null()) {
		return;
	}
	const bool rtl = is_layout_rtl();
	const Size2 panel_size = panel->get_size();
	const Ref<StyleBoxFlat> flat = style;
	// The stripe covers the border on its side and follows the round corners.
	const int width = view->theme_cache.stripe_width + (flat.is_valid() ? flat->get_border_width(rtl ? SIDE_RIGHT : SIDE_LEFT) : 0);
	const Rect2 rect(rtl ? panel_size.x - width : 0, 0, width, panel_size.y);
	if (flat.is_null()) {
		panel->draw_rect(rect, stripe_color);
		return;
	}
	Ref<StyleBoxFlat> stripe;
	stripe.instantiate();
	stripe->set_bg_color(stripe_color);
	const Corner top = rtl ? CORNER_TOP_RIGHT : CORNER_TOP_LEFT;
	const Corner bottom = rtl ? CORNER_BOTTOM_RIGHT : CORNER_BOTTOM_LEFT;
	stripe->set_corner_radius(top, flat->get_corner_radius(top));
	stripe->set_corner_radius(bottom, flat->get_corner_radius(bottom));
	panel->draw_style_box(stripe, rect);
}

void ToastViewItem::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_MOUSE_ENTER: {
			view->_update_hover(this, true);
		} break;

		case NOTIFICATION_MOUSE_EXIT: {
			view->_update_hover(this, false);
		} break;

		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			// A plain container is skipped by screen readers.
			AccessibilityServer::get_singleton()->update_set_role(get_accessibility_element(), AccessibilityServerEnums::AccessibilityRole::ROLE_STATIC_TEXT);
		} break;
	}
}

void ToastViewItem::gui_input(const Ref<InputEvent> &p_event) {
	// Closes on the release, so that the game behind the toast gets no half of the click.
	bool press = false;
	bool canceled = false;
	Point2 position;
	const Ref<InputEventMouseButton> button = p_event;
	const Ref<InputEventScreenTouch> touch = p_event;
	if (button.is_valid() && button->get_button_index() == MouseButton::LEFT) {
		press = button->is_pressed();
		canceled = button->is_canceled();
		position = button->get_position();
	} else if (touch.is_valid()) {
		press = touch->is_pressed();
		canceled = touch->is_canceled();
		position = touch->get_position();
	} else {
		return;
	}

	accept_event();
	if (press) {
		pressed = true;
		return;
	}
	const bool clicked = pressed && !canceled && Rect2(Point2(), get_size()).has_point(position);
	pressed = false;
	if (clicked && ToastServer::get_singleton()) {
		ToastServer::get_singleton()->close_toast_by_player(toast);
	}
}

////////////////// ToastView: look

Color ToastView::_get_kind_color(ToastMessage::Kind p_kind) const {
	switch (p_kind) {
		case ToastMessage::KIND_SUCCESS:
			return theme_cache.success_color;
		case ToastMessage::KIND_WARNING:
			return theme_cache.warning_color;
		case ToastMessage::KIND_ERROR:
			return theme_cache.error_color;
		default:
			return theme_cache.info_color;
	}
}

Ref<Texture2D> ToastView::_get_kind_icon(ToastMessage::Kind p_kind) const {
	switch (p_kind) {
		case ToastMessage::KIND_SUCCESS:
			return theme_cache.success;
		case ToastMessage::KIND_WARNING:
			return theme_cache.warning;
		case ToastMessage::KIND_ERROR:
			return theme_cache.error;
		default:
			return theme_cache.info;
	}
}

int ToastView::_get_content_separation() const {
	return Math::round(CONTENT_SEPARATION * get_theme_default_base_scale());
}

Size2 ToastView::_get_min_toast_size() const {
	real_t height = MAX(theme_cache.icon_size, 0);
	if (theme_cache.font.is_valid()) {
		height = MAX(height, theme_cache.font->get_height(theme_cache.font_size));
	}
	if (theme_cache.panel.is_valid()) {
		height += theme_cache.panel->get_minimum_size().y;
	}
	return Size2(Math::round(MIN_TOAST_WIDTH * get_theme_default_base_scale()), Math::ceil(height));
}

bool ToastView::_has_own_looks() const {
	return !Engine::get_singleton()->is_editor_hint() && GDVIRTUAL_IS_OVERRIDDEN(_create_toast_control);
}

ToastViewItem *ToastView::_find_item(const Ref<ToastMessage> &p_toast) const {
	for (ToastViewItem *item : items) {
		if (item->toast == p_toast) {
			return item;
		}
	}
	for (ToastViewItem *item : measured_items) {
		if (item->toast == p_toast) {
			return item;
		}
	}
	return nullptr;
}

// Can be null: the script of an own look could hide this view.
ToastViewItem *ToastView::_get_or_create_item(const Ref<ToastMessage> &p_toast) {
	ToastViewItem *item = _find_item(p_toast);
	if (item) {
		return item;
	}

	Control *look = nullptr;
	if (!Engine::get_singleton()->is_editor_hint()) {
		GDVIRTUAL_CALL(_create_toast_control, p_toast, look);
		if (look && look->get_parent()) {
			ERR_PRINT("The control of _create_toast_control() already has a parent. The usual look is taken.");
			look = nullptr;
		}
		if (!active) {
			if (look) {
				look->queue_free();
			}
			return nullptr;
		}
	}

	item = memnew(ToastViewItem);
	item->view = this;
	item->toast = p_toast;
	item->hide();
	item->set_focus_behavior_recursive(FOCUS_BEHAVIOR_DISABLED);
	_update_mouse(item);
	if (Engine::get_singleton()->is_editor_hint()) {
		item->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // The samples are no texts of the project.
	}
	if (look) {
		item->add_child(look);
		look->set_anchors_preset(PRESET_TOP_LEFT);
		look->connect(SceneStringName(minimum_size_changed), callable_mp(this, &ToastView::_own_look_resized));
	} else {
		_build_look(item);
		look = item->panel;
	}
	look->set_mouse_behavior_recursive(MOUSE_BEHAVIOR_DISABLED);
	measured_items.push_back(item);
	add_child(item, false, INTERNAL_MODE_BACK); // Runs the scripts of an own look.
	return _find_item(p_toast);
}

void ToastView::_build_look(ToastViewItem *p_item) {
	p_item->panel = memnew(PanelContainer);
	p_item->add_child(p_item->panel);
	p_item->panel->connect(SceneStringName(draw), callable_mp(p_item, &ToastViewItem::_draw_stripe));

	p_item->row = memnew(HBoxContainer);
	p_item->panel->add_child(p_item->row);

	p_item->icon = memnew(TextureRect);
	p_item->icon->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	p_item->icon->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	p_item->icon->set_v_size_flags(SIZE_SHRINK_CENTER);
	p_item->row->add_child(p_item->icon);

	VBoxContainer *texts = memnew(VBoxContainer);
	texts->set_h_size_flags(SIZE_EXPAND_FILL);
	texts->set_v_size_flags(SIZE_SHRINK_CENTER);
	texts->add_theme_constant_override("separation", 0);
	p_item->row->add_child(texts);

	p_item->title_label = memnew(Label);
	texts->add_child(p_item->title_label);
	p_item->text_label = memnew(Label);
	p_item->text_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	texts->add_child(p_item->text_label);
	for (Label *label : { p_item->title_label, p_item->text_label }) {
		label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_WORD_ELLIPSIS);
	}

	p_item->counter_label = memnew(Label);
	p_item->counter_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	p_item->counter_label->set_v_size_flags(SIZE_SHRINK_CENTER);
	p_item->row->add_child(p_item->counter_label);

	// The theme of the project can give every Label a background and other gaps.
	Ref<StyleBoxEmpty> empty;
	empty.instantiate();
	for (Label *label : { p_item->title_label, p_item->text_label, p_item->counter_label }) {
		label->add_theme_style_override(CoreStringName(normal), empty);
		label->add_theme_constant_override("line_spacing", 0);
	}
}

void ToastView::_update_look(ToastViewItem *p_item) {
	if (!p_item->panel) {
		return; // An own control updates itself.
	}
	const Ref<ToastMessage> &toast = p_item->toast;
	const AccessibilitySettingsServer *accessibility = AccessibilitySettingsServer::get_singleton();
	// The colors that the player chose win. They are in the theme.
	const bool own_color = toast->get_color().a > 0 && !(accessibility && accessibility->get_active_color_scheme().is_valid());
	const Color color = own_color ? toast->get_color() : _get_kind_color(toast->get_kind());

	Ref<StyleBox> style = theme_cache.panel;
	if (style.is_valid()) {
		// The margins of the theme are for left to right, the content starts after the stripe.
		const float start = style->get_margin(SIDE_LEFT) + MAX(theme_cache.stripe_width, 0);
		const float end = style->get_margin(SIDE_RIGHT);
		const bool rtl = is_layout_rtl();
		style = style->duplicate();
		style->set_content_margin(SIDE_LEFT, rtl ? end : start);
		style->set_content_margin(SIDE_RIGHT, rtl ? start : end);
		p_item->panel->add_theme_style_override(SceneStringName(panel), style);
	}
	p_item->row->add_theme_constant_override("separation", _get_content_separation());

	p_item->icon->set_texture(toast->get_icon().is_valid() ? toast->get_icon() : _get_kind_icon(toast->get_kind()));
	p_item->icon->set_self_modulate(toast->get_icon().is_valid() ? Color(1, 1, 1) : color);
	p_item->icon->set_custom_minimum_size(Size2(1, 1) * MAX(theme_cache.icon_size, 0));
	p_item->icon->set_visible(theme_cache.icon_size > 0);

	for (Label *label : { p_item->title_label, p_item->counter_label }) {
		label->add_theme_font_override(SceneStringName(font), theme_cache.title_font);
		label->add_theme_font_size_override(SceneStringName(font_size), theme_cache.title_font_size);
		label->add_theme_color_override(SceneStringName(font_color), theme_cache.title_color);
	}
	p_item->text_label->add_theme_font_override(SceneStringName(font), theme_cache.font);
	p_item->text_label->add_theme_font_size_override(SceneStringName(font_size), theme_cache.font_size);
	p_item->text_label->add_theme_color_override(SceneStringName(font_color), theme_cache.font_color);
	p_item->text_label->set_max_lines_visible(MAX(theme_cache.max_text_lines, 1));

	p_item->title_label->set_text(toast->get_title());
	p_item->title_label->set_visible(!toast->get_title().is_empty());
	p_item->text_label->set_text(toast->get_text());
	p_item->text_label->set_visible(!toast->get_text().is_empty());
	const int count = ToastServer::get_singleton() ? ToastServer::get_singleton()->get_repeat_count(toast) : 1;
	p_item->counter_label->set_text("x" + itos(count));
	p_item->counter_label->set_visible(count > 1);

	p_item->stripe_color = color;
	p_item->panel->queue_redraw();
}

////////////////// ToastView: room and places

Rect2 ToastView::get_safe_part(const Rect2 &p_rect, const Transform2D &p_to_screen, const Rect2 &p_safe_area) {
	if (!p_safe_area.has_area() || Math::is_zero_approx(p_to_screen.determinant())) {
		return p_rect;
	}
	const Rect2 safe = p_rect.intersection(p_to_screen.affine_inverse().xform(p_safe_area));
	return safe.has_area() ? safe : p_rect;
}

Rect2 ToastView::_get_room() const {
	const Rect2 rect(Point2(), get_size());
	if (!_has_safe_area() || !is_inside_tree() || Engine::get_singleton()->is_editor_hint()) {
		return rect;
	}
	const Transform2D to_screen = get_viewport()->get_screen_transform_internal(true) * get_global_transform_with_canvas();
	return get_safe_part(rect, to_screen, DisplayServer::get_singleton()->get_display_safe_area());
}

real_t ToastView::_get_column_width(const Rect2 &p_room) const {
	const real_t min_width = _get_min_toast_size().x;
	// In a narrow room the margin gives way first.
	const real_t margin = CLAMP((p_room.size.x - min_width) / 2, 0, MAX(theme_cache.margin, 0));
	real_t width = p_room.size.x - margin * 2;
	if (horizontal_alignment != HORIZONTAL_ALIGNMENT_FILL && theme_cache.max_width > 0) {
		width = MIN(width, theme_cache.max_width);
	}
	return Math::floor(MAX(width, min_width));
}

Size2 ToastView::_measure_item(ToastViewItem *p_item, real_t p_width) const {
	if (!p_item->panel) {
		Control *look = p_item->_get_look();
		if (!look) {
			return Size2(p_width, 0); // The script freed it.
		}
		look->set_size(Size2(p_width, look->get_size().y)); // A text in it wraps at this width.
		const Size2 min_size = look->get_combined_minimum_size();
		return Size2(MAX(p_width, min_size.x), min_size.y).ceil();
	}

	// The containers sort their children later, the server needs the height now.
	const Size2 style_size = p_item->panel->get_theme_stylebox(SceneStringName(panel))->get_minimum_size();
	const real_t gap = _get_content_separation();
	real_t text_width = p_width - style_size.x;
	real_t height = 0;
	if (p_item->icon->is_visible()) {
		text_width -= theme_cache.icon_size + gap;
		height = theme_cache.icon_size;
	}
	if (p_item->counter_label->is_visible()) {
		const Size2 counter_size = p_item->counter_label->get_minimum_size();
		text_width -= counter_size.x + gap;
		height = MAX(height, counter_size.y);
	}
	real_t text_height = 0;
	if (p_item->title_label->is_visible()) {
		text_height += p_item->title_label->get_minimum_size().y;
	}
	if (p_item->text_label->is_visible()) {
		p_item->text_label->set_size(Size2(MAX(text_width, 1), p_item->text_label->get_size().y));
		text_height += p_item->text_label->get_minimum_size().y;
	}
	return Size2(p_width, Math::ceil(MAX(height, text_height) + style_size.y));
}

bool ToastView::_do_toasts_fit(const LocalVector<Ref<ToastMessage>> &p_toasts) {
	if (p_toasts.size() > uint32_t(max_visible_count)) {
		return false;
	}
	const Rect2 room = _get_room();
	const real_t width = _get_column_width(room);
	const real_t separation = MAX(theme_cache.separation, 0);
	real_t height = MAX(theme_cache.margin, 0) * 2 - separation;
	real_t lowest = 0;
	for (const Ref<ToastMessage> &toast : p_toasts) {
		// An own look is made for a toast that appears, and only a made one can be measured. So it counts as high as the
		// lowest toast there can be, and is not made while not even that fits.
		const real_t least = MIN(lowest, _get_min_toast_size().y);
		if (lowest > 0 && _has_own_looks() && !_find_item(toast) && height + least + separation > room.size.y) {
			return false;
		}
		ToastViewItem *item = _get_or_create_item(toast);
		if (!item) {
			return false;
		}
		_update_look(item);
		const real_t toast_height = _measure_item(item, width).y;
		lowest = lowest > 0 ? MIN(lowest, toast_height) : toast_height;
		height += toast_height + separation;
	}
	return p_toasts.size() <= 1 || height <= room.size.y;
}

bool ToastView::can_show_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts) const {
	// Measuring can build the look of a new toast, nothing the player sees changes.
	return const_cast<ToastView *>(this)->_do_toasts_fit(p_toasts);
}

void ToastView::_layout(bool p_animate) {
	if (laying_out) {
		return;
	}
	laying_out = true;
	const bool animate = p_animate && !_is_motion_reduced();
	const Rect2 room = _get_room();
	const real_t width = _get_column_width(room);
	const real_t separation = MAX(theme_cache.separation, 0);

	real_t stack_height = -separation;
	LocalVector<Size2> sizes;
	for (ToastViewItem *item : items) {
		sizes.push_back(_measure_item(item, width));
		stack_height += sizes[sizes.size() - 1].y + separation;
	}

	const real_t margin = CLAMP((room.size.y - stack_height) / 2, 0, MAX(theme_cache.margin, 0));
	const bool from_bottom = vertical_alignment == VERTICAL_ALIGNMENT_BOTTOM;
	real_t y = room.position.y + margin;
	if (from_bottom) {
		y = room.get_end().y - margin;
	} else if (vertical_alignment == VERTICAL_ALIGNMENT_CENTER) {
		y = room.position.y + MAX((room.size.y - stack_height) / 2, 0);
	}

	HorizontalAlignment side = horizontal_alignment;
	if (is_layout_rtl()) {
		if (side == HORIZONTAL_ALIGNMENT_LEFT) {
			side = HORIZONTAL_ALIGNMENT_RIGHT;
		} else if (side == HORIZONTAL_ALIGNMENT_RIGHT) {
			side = HORIZONTAL_ALIGNMENT_LEFT;
		}
	}

	for (uint32_t i = 0; i < items.size(); i++) {
		ToastViewItem *item = items[i];
		const Size2 toast_size = sizes[i];
		const real_t side_margin = CLAMP((room.size.x - toast_size.x) / 2, 0, MAX(theme_cache.margin, 0));
		real_t x = room.position.x + side_margin;
		if (side == HORIZONTAL_ALIGNMENT_RIGHT) {
			x = room.get_end().x - side_margin - toast_size.x;
		} else if (side == HORIZONTAL_ALIGNMENT_CENTER) {
			x = room.position.x + MAX((room.size.x - toast_size.x) / 2, 0);
		}
		const Point2 target = Point2(x, from_bottom ? y - toast_size.y : y).round();
		y += from_bottom ? -(toast_size.y + separation) : toast_size.y + separation;

		item->set_size(toast_size);
		if (Control *look = item->_get_look()) {
			// In right to left a control grows to the left, so the place comes after the size.
			look->set_size(toast_size);
			look->set_position(Point2());
		}

		const bool is_new = !item->is_visible();
		if (is_new) {
			item->fade = animate ? 0.0 : 1.0;
			item->show();
		}
		if (!animate) {
			item->target = target;
			item->move = 1.0;
		} else if (is_new || item->target != target) {
			// A new toast slides to its place from the open end of the stack.
			item->from = is_new ? target + Point2(0, (from_bottom ? -SLIDE_DISTANCE : SLIDE_DISTANCE) * get_theme_default_base_scale()) : item->get_position();
			item->target = target;
			item->move = 0.0;
		}
		_apply_animation(item);
		if (item->fade < 1.0 || item->move < 1.0) {
			set_process_internal(true);
		}
	}
	laying_out = false;
}

////////////////// ToastView: motion

void ToastView::_apply_animation(ToastViewItem *p_item) {
	const double rest = 1.0 - p_item->move;
	p_item->set_position(p_item->from.lerp(p_item->target, 1.0 - rest * rest));
	p_item->set_modulate(Color(1, 1, 1, p_item->fade));
}

void ToastView::advance_animations(double p_seconds) {
	const double step = p_seconds / ANIMATION_TIME;
	bool moving = false;
	for (ToastViewItem *item : items) {
		item->fade = MIN(item->fade + step, 1.0);
		item->move = MIN(item->move + step, 1.0);
		_apply_animation(item);
		moving = moving || item->fade < 1.0 || item->move < 1.0;
	}
	for (uint32_t i = 0; i < leaving_items.size();) {
		ToastViewItem *item = leaving_items[i];
		item->fade -= step;
		if (item->fade > 0.0) {
			_apply_animation(item);
			i++;
		} else {
			leaving_items.remove_at(i);
			item->hide();
			item->queue_free();
		}
	}
	set_process_internal(moving || !leaving_items.is_empty());
}

void ToastView::_remove_item(ToastViewItem *p_item, bool p_animate) {
	_update_hover(p_item, false);
	p_item->set_mouse_behavior_recursive(MOUSE_BEHAVIOR_DISABLED);
	if (p_animate && p_item->is_visible() && !_is_motion_reduced()) {
		p_item->from = p_item->get_position();
		p_item->target = p_item->from;
		leaving_items.push_back(p_item);
		set_process_internal(true);
	} else {
		p_item->hide();
		p_item->queue_free();
	}
}

void ToastView::_clear() {
	for (LocalVector<ToastViewItem *> *list : { &items, &measured_items, &leaving_items }) {
		LocalVector<ToastViewItem *> removed;
		SWAP(removed, *list);
		for (ToastViewItem *item : removed) {
			_remove_item(item, false);
		}
	}
	set_process_internal(false);
}

////////////////// ToastView: the side of the server

void ToastView::_show_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts) {
	LocalVector<ToastViewItem *> next;
	for (const Ref<ToastMessage> &toast : p_toasts) {
		ToastViewItem *item = _get_or_create_item(toast);
		if (!item) {
			return; // Hidden in the meantime, everything is cleared.
		}
	}
	for (const Ref<ToastMessage> &toast : p_toasts) {
		ToastViewItem *item = _find_item(toast);
		if (!item) {
			return;
		}
		measured_items.erase(item);
		next.push_back(item);
	}

	LocalVector<ToastViewItem *> removed;
	for (ToastViewItem *item : items) {
		if (!next.has(item)) {
			removed.push_back(item);
		}
	}
	items = next;
	for (ToastViewItem *item : removed) {
		_remove_item(item, true);
	}
	// The last one that did not fit is probably the next one to show. An own look is made once for each time that its toast
	// appears, so it is kept as long as the toast waits.
	const bool keep_waiting = active && _has_own_looks();
	for (uint32_t i = 0; i < measured_items.size();) {
		ToastViewItem *item = measured_items[i];
		if (keep_waiting ? ToastServer::get_singleton()->get_repeat_count(item->toast) > 0 : i + 1 == measured_items.size()) {
			i++;
		} else {
			measured_items.remove_at(i);
			_remove_item(item, false);
		}
	}

	for (ToastViewItem *item : items) {
		_update_look(item);
		if (!item->is_visible()) {
			// Set once: a screen reader says a new toast, not every step of a percentage.
			const Ref<ToastMessage> &toast = item->toast;
			const String title = atr(toast->get_title());
			const String text = atr(toast->get_text());
			const String speech = title.is_empty() || text.is_empty() ? title + text : title + "\n" + text;
			item->set_accessibility_name(speech);
			item->set_accessibility_live(toast->get_kind() == ToastMessage::KIND_ERROR ? AccessibilityServerEnums::LIVE_ASSERTIVE : AccessibilityServerEnums::LIVE_POLITE);
			// Not again if it comes back from the queue or from another view, and never the samples of the editor.
			if (active && !known_toasts.has(toast->get_instance_id())) {
				known_toasts.push_back(toast->get_instance_id());
				if (AccessibilitySettingsServer *accessibility = AccessibilitySettingsServer::get_singleton()) {
					accessibility->speak_toast(speech);
				}
			}
		}
	}
}

void ToastView::update_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts) {
	_show_toasts(p_toasts);
	_layout(true);
}

void ToastView::_update_active(bool p_in_tree) {
	ToastServer *server = ToastServer::get_singleton();
	const bool now_active = p_in_tree && server && is_visible_in_tree() && !Engine::get_singleton()->is_editor_hint();
	if (now_active == active) {
		return;
	}
	active = now_active;
	set_process_input(active);
	if (active) {
		server->add_view(this);
		// Stays connected without a view, a toast can be closed and sent again in the meantime.
		const Callable closed = callable_mp_static(&ToastView::_toast_closed);
		if (!server->is_connected(SNAME("toast_closed"), closed)) {
			server->connect(SNAME("toast_closed"), closed);
		}
	} else {
		if (server) {
			server->remove_view(this);
		}
		_clear();
	}
}

void ToastView::_toast_closed(const Ref<ToastMessage> &p_toast, int p_reason) {
	known_toasts.erase(p_toast->get_instance_id());
}

void ToastView::_room_changed() {
	if (!is_inside_tree()) {
		return;
	}
	if (Engine::get_singleton()->is_editor_hint()) {
		_update_samples();
		update_configuration_warnings();
		return;
	}
	if (!active) {
		return;
	}
	for (ToastViewItem *item : items) {
		_update_look(item);
	}
	_layout(false);
	ToastServer::get_singleton()->update_view(this);
}

void ToastView::_own_look_resized() {
	if (active && !laying_out) {
		_layout(true);
		ToastServer::get_singleton()->update_view(this);
	}
}

void ToastView::_update_samples() {
	struct Sample {
		const char *title;
		const char *text;
		ToastMessage::Kind kind;
	};
	static const Sample samples[] = {
		{ "", "Sample information", ToastMessage::KIND_INFO },
		{ "", "Sample success", ToastMessage::KIND_SUCCESS },
		{ "Sample title", "A longer text goes over two lines in this room.", ToastMessage::KIND_WARNING },
	};

	LocalVector<Ref<ToastMessage>> toasts;
	const int count = MIN(max_visible_count, MAX_SAMPLE_COUNT);
	for (int i = 0; i < count; i++) {
		if (uint32_t(i) < items.size()) {
			toasts.push_back(items[i]->toast);
		} else {
			const Sample &sample = samples[i % std_size(samples)];
			Ref<ToastMessage> toast;
			toast.instantiate();
			toast->set_title(sample.title);
			toast->set_text(sample.text);
			toast->set_kind(sample.kind);
			toasts.push_back(toast);
		}
		if (toasts.size() > 1 && !_do_toasts_fit(toasts)) {
			toasts.resize(toasts.size() - 1);
			break;
		}
	}
	_show_toasts(toasts);
	_layout(false);
}

////////////////// ToastView: mouse and touch

void ToastView::_update_mouse(ToastViewItem *p_item) const {
	p_item->set_mouse_behavior_recursive(closable ? MOUSE_BEHAVIOR_INHERITED : MOUSE_BEHAVIOR_DISABLED);
}

void ToastView::_update_hover(ToastViewItem *p_item, bool p_hovered) {
	if (p_hovered) {
		hovered_item = p_item;
	} else if (hovered_item == p_item) {
		hovered_item = nullptr;
	}
	if (active) {
		ToastServer::get_singleton()->set_view_hovered(this, hovered_item && closable && !pointer_is_touch);
	}
}

void ToastView::input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_null()) {
		return;
	}
	const bool touch = mouse->get_device() == InputEvent::DEVICE_ID_EMULATION;
	if (touch != pointer_is_touch) {
		pointer_is_touch = touch;
		_update_hover(hovered_item, hovered_item != nullptr);
	}
}

////////////////// ToastView: node

void ToastView::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_notify_transform(_has_safe_area() && !Engine::get_singleton()->is_editor_hint());
			_update_active(true);
			if (Engine::get_singleton()->is_editor_hint()) {
				_room_changed();
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			_update_active(false);
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			_update_active(is_inside_tree());
		} break;

		case NOTIFICATION_RESIZED:
		case NOTIFICATION_TRANSFORM_CHANGED:
		case NOTIFICATION_THEME_CHANGED: {
			_room_changed();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED:
		case NOTIFICATION_LAYOUT_DIRECTION_CHANGED: {
			// The texts of the toasts hear it after this view.
			callable_mp(this, &ToastView::_room_changed).call_deferred();
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			// The real time: toasts do not follow the speed of the game.
			advance_animations(MIN(Engine::get_singleton()->get_process_step(), MAX_ANIMATION_STEP));
		} break;
	}
}

PackedStringArray ToastView::get_configuration_warnings() const {
	PackedStringArray warnings = Control::get_configuration_warnings();
	const Size2 min_size = _get_min_toast_size();
	if (get_size().x < min_size.x || get_size().y < min_size.y) {
		warnings.push_back(vformat(RTR("The control is %d x %d. A toast needs at least %d x %d. Make it larger, or set its anchors to \"Full Rect\"."), int(get_size().x), int(get_size().y), int(min_size.x), int(min_size.y)));
	}
	return warnings;
}

void ToastView::set_horizontal_alignment(HorizontalAlignment p_alignment) {
	ERR_FAIL_INDEX(int(p_alignment), 4);
	if (horizontal_alignment != p_alignment) {
		horizontal_alignment = p_alignment;
		_room_changed();
	}
}

void ToastView::set_vertical_alignment(VerticalAlignment p_alignment) {
	ERR_FAIL_INDEX(int(p_alignment), 4);
	if (vertical_alignment != p_alignment) {
		vertical_alignment = p_alignment;
		_room_changed();
	}
}

void ToastView::set_max_visible_count(int p_count) {
	ERR_FAIL_COND_MSG(p_count < 1, "At least one toast has to be visible. To show nothing, set ToastServer.paused or hide the ToastView.");
	if (max_visible_count != p_count) {
		max_visible_count = p_count;
		_room_changed();
	}
}

void ToastView::set_closable(bool p_closable) {
	closable = p_closable;
	for (ToastViewItem *item : items) {
		_update_mouse(item);
	}
	for (ToastViewItem *item : measured_items) {
		_update_mouse(item);
	}
	_update_hover(hovered_item, closable && hovered_item);
}

void ToastView::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_horizontal_alignment", "value"), &ToastView::set_horizontal_alignment);
	ClassDB::bind_method(D_METHOD("get_horizontal_alignment"), &ToastView::get_horizontal_alignment);
	ClassDB::bind_method(D_METHOD("set_vertical_alignment", "value"), &ToastView::set_vertical_alignment);
	ClassDB::bind_method(D_METHOD("get_vertical_alignment"), &ToastView::get_vertical_alignment);
	ClassDB::bind_method(D_METHOD("set_max_visible_count", "value"), &ToastView::set_max_visible_count);
	ClassDB::bind_method(D_METHOD("get_max_visible_count"), &ToastView::get_max_visible_count);
	ClassDB::bind_method(D_METHOD("set_closable", "value"), &ToastView::set_closable);
	ClassDB::bind_method(D_METHOD("is_closable"), &ToastView::is_closable);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "horizontal_alignment", PROPERTY_HINT_ENUM, "Left,Center,Right,Fill"), "set_horizontal_alignment", "get_horizontal_alignment");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "vertical_alignment", PROPERTY_HINT_ENUM, "Top,Center,Bottom,Fill"), "set_vertical_alignment", "get_vertical_alignment");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_visible_count", PROPERTY_HINT_RANGE, "1,10,1,or_greater"), "set_max_visible_count", "get_max_visible_count");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "closable"), "set_closable", "is_closable");

	GDVIRTUAL_BIND(_create_toast_control, "toast");

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, ToastView, info_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, ToastView, success_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, ToastView, warning_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, ToastView, error_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, ToastView, title_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, ToastView, font_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, ToastView, max_width);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, ToastView, max_text_lines);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, ToastView, separation);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, ToastView, margin);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, ToastView, icon_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, ToastView, stripe_width);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT, ToastView, title_font);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT, ToastView, font);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, ToastView, title_font_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, ToastView, font_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, ToastView, info);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, ToastView, success);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, ToastView, warning);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, ToastView, error);
	BIND_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, ToastView, panel);
}

ToastView::ToastView() {
	set_anchors_preset(PRESET_FULL_RECT);
	set_process_mode(PROCESS_MODE_ALWAYS);
	set_mouse_filter(MOUSE_FILTER_IGNORE);
}

ToastView::~ToastView() {
	if (active && ToastServer::get_singleton()) {
		ToastServer::get_singleton()->remove_view(this);
	}
}
