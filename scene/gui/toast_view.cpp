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
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/resources/style_box.h"
#include "scene/resources/style_box_flat.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"
#include "servers/settings/accessibility_settings_server.h"

static bool _is_motion_reduced() {
	const AccessibilitySettingsServer *server = AccessibilitySettingsServer::get_singleton();
	return server && server->is_reducing_motion();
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
		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			// A plain container is skipped by screen readers.
			AccessibilityServer::get_singleton()->update_set_role(get_accessibility_element(), AccessibilityServerEnums::AccessibilityRole::ROLE_STATIC_TEXT);
		} break;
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

ToastViewItem *ToastView::_get_or_create_item(const Ref<ToastMessage> &p_toast) {
	ToastViewItem *item = _find_item(p_toast);
	if (item) {
		return item;
	}

	item = memnew(ToastViewItem);
	item->view = this;
	item->toast = p_toast;
	item->hide();
	item->set_focus_behavior_recursive(FOCUS_BEHAVIOR_DISABLED);
	item->set_mouse_behavior_recursive(MOUSE_BEHAVIOR_DISABLED);
	_build_look(item);
	measured_items.push_back(item);
	add_child(item, false, INTERNAL_MODE_BACK);
	return item;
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
	const Ref<ToastMessage> &toast = p_item->toast;
	const Color color = toast->get_color().a > 0 ? toast->get_color() : _get_kind_color(toast->get_kind());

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

Rect2 ToastView::_get_room() const {
	return Rect2(Point2(), get_size());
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
	for (const Ref<ToastMessage> &toast : p_toasts) {
		ToastViewItem *item = _get_or_create_item(toast);
		_update_look(item);
		height += _measure_item(item, width).y + separation;
	}
	return p_toasts.size() <= 1 || height <= room.size.y;
}

bool ToastView::can_show_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts) const {
	// Measuring builds the look of a new toast, nothing the player sees changes.
	return const_cast<ToastView *>(this)->_do_toasts_fit(p_toasts);
}

void ToastView::_layout(bool p_animate) {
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
		item->panel->set_size(toast_size);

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
	// The last one that did not fit is probably the next one to show.
	while (measured_items.size() > 1) {
		ToastViewItem *item = measured_items[0];
		measured_items.remove_at(0);
		_remove_item(item, false);
	}

	for (ToastViewItem *item : items) {
		_update_look(item);
		if (!item->is_visible()) {
			// Set once: a screen reader says a new toast, not every step of a percentage.
			const Ref<ToastMessage> &toast = item->toast;
			const String title = atr(toast->get_title());
			const String text = atr(toast->get_text());
			item->set_accessibility_name(title.is_empty() || text.is_empty() ? title + text : title + "\n" + text);
			item->set_accessibility_live(toast->get_kind() == ToastMessage::KIND_ERROR ? AccessibilityServerEnums::LIVE_ASSERTIVE : AccessibilityServerEnums::LIVE_POLITE);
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
	if (active) {
		server->add_view(this);
	} else {
		if (server) {
			server->remove_view(this);
		}
		_clear();
	}
}

void ToastView::_room_changed() {
	if (!active) {
		return;
	}
	for (ToastViewItem *item : items) {
		_update_look(item);
	}
	_layout(false);
	ToastServer::get_singleton()->update_view(this);
}

////////////////// ToastView: node

void ToastView::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_update_active(true);
		} break;

		case NOTIFICATION_EXIT_TREE: {
			_update_active(false);
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			_update_active(is_inside_tree());
		} break;

		case NOTIFICATION_RESIZED:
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

void ToastView::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_horizontal_alignment", "value"), &ToastView::set_horizontal_alignment);
	ClassDB::bind_method(D_METHOD("get_horizontal_alignment"), &ToastView::get_horizontal_alignment);
	ClassDB::bind_method(D_METHOD("set_vertical_alignment", "value"), &ToastView::set_vertical_alignment);
	ClassDB::bind_method(D_METHOD("get_vertical_alignment"), &ToastView::get_vertical_alignment);
	ClassDB::bind_method(D_METHOD("set_max_visible_count", "value"), &ToastView::set_max_visible_count);
	ClassDB::bind_method(D_METHOD("get_max_visible_count"), &ToastView::get_max_visible_count);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "horizontal_alignment", PROPERTY_HINT_ENUM, "Left,Center,Right,Fill"), "set_horizontal_alignment", "get_horizontal_alignment");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "vertical_alignment", PROPERTY_HINT_ENUM, "Top,Center,Bottom,Fill"), "set_vertical_alignment", "get_vertical_alignment");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_visible_count", PROPERTY_HINT_RANGE, "1,10,1,or_greater"), "set_max_visible_count", "get_max_visible_count");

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
