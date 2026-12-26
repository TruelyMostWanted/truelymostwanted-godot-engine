/**************************************************************************/
/*  toast_view.h                                                          */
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

#pragma once

#include "scene/gui/control.h"
#include "scene/main/toast_server.h"

class BoxContainer;
class Label;
class PanelContainer;
class StyleBox;
class TextureRect;
class ToastView;

// One toast of a ToastView: the child that is moved, faded and clicked. Its only child is the look: the usual one or a
// control of _create_toast_control(). The mouse and the focus never reach the look, so the whole toast is one button.
class ToastViewItem : public Control {
	GDCLASS(ToastViewItem, Control);

	friend class ToastView;

	ToastView *view = nullptr;
	Ref<ToastMessage> toast;

	// The usual look, all null with an own control.
	PanelContainer *panel = nullptr;
	BoxContainer *row = nullptr;
	TextureRect *icon = nullptr;
	Label *title_label = nullptr;
	Label *text_label = nullptr;
	Label *counter_label = nullptr;

	Color stripe_color;
	Point2 from; // Where the last move started.
	Point2 target;
	double fade = 0.0; // 0 to 1, how much of it is visible.
	double move = 1.0; // 0 to 1, the way between `from` and `target`.
	bool pressed = false;

	Control *_get_look() const { return get_child_count() > 0 ? Object::cast_to<Control>(get_child(0)) : nullptr; }
	void _draw_stripe();

protected:
	void _notification(int p_what);

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
};

// Shows the toasts of ToastServer as a stack inside its rectangle (#2570). It holds no queue: the server asks how many
// fit and tells which ones to show. The toasts are internal children, so they are never saved.
class ToastView : public Control, public ToastServer::View {
	GDCLASS(ToastView, Control);

	friend class ToastViewItem;

	static constexpr double ANIMATION_TIME = 0.2;
	static constexpr double MAX_ANIMATION_STEP = 0.1; // A loading hitch does not swallow the fade.
	static constexpr int SLIDE_DISTANCE = 20;
	static constexpr int MIN_TOAST_WIDTH = 160;
	static constexpr int CONTENT_SEPARATION = 10; // Between icon, text and counter.
	static constexpr int MAX_SAMPLE_COUNT = 20;

	HorizontalAlignment horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT;
	VerticalAlignment vertical_alignment = VERTICAL_ALIGNMENT_TOP;
	int max_visible_count = 3;
	bool closable = true;

	LocalVector<ToastViewItem *> items; // On the screen, in the order of their places.
	LocalVector<ToastViewItem *> measured_items; // Hidden: the server asked whether they fit.
	LocalVector<ToastViewItem *> leaving_items; // They fade out.
	ToastViewItem *hovered_item = nullptr;
	bool pointer_is_touch = false; // A finger that left the screen does not rest on a toast.
	bool active = false; // Added to the server.
	bool laying_out = false;
	// The toasts of the queue that were on the screen, for all views together: each one is read aloud once.
	static inline LocalVector<ObjectID> known_toasts;

	struct ThemeCache {
		Color info_color;
		Color success_color;
		Color warning_color;
		Color error_color;
		Color title_color;
		Color font_color;
		int max_width = 0;
		int max_text_lines = 0;
		int separation = 0;
		int margin = 0;
		int icon_size = 0;
		int stripe_width = 0;
		Ref<Font> title_font;
		Ref<Font> font;
		int title_font_size = 0;
		int font_size = 0;
		Ref<Texture2D> info;
		Ref<Texture2D> success;
		Ref<Texture2D> warning;
		Ref<Texture2D> error;
		Ref<StyleBox> panel;
	} theme_cache;

	Color _get_kind_color(ToastMessage::Kind p_kind) const;
	Ref<Texture2D> _get_kind_icon(ToastMessage::Kind p_kind) const;
	int _get_content_separation() const;
	Size2 _get_min_toast_size() const;
	Rect2 _get_room() const;
	real_t _get_column_width(const Rect2 &p_room) const;

	bool _has_own_looks() const;
	ToastViewItem *_find_item(const Ref<ToastMessage> &p_toast) const;
	ToastViewItem *_get_or_create_item(const Ref<ToastMessage> &p_toast);
	void _build_look(ToastViewItem *p_item);
	void _update_look(ToastViewItem *p_item);
	Size2 _measure_item(ToastViewItem *p_item, real_t p_width) const;
	bool _do_toasts_fit(const LocalVector<Ref<ToastMessage>> &p_toasts);

	void _show_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts);
	void _layout(bool p_animate);
	void _apply_animation(ToastViewItem *p_item);
	void _remove_item(ToastViewItem *p_item, bool p_animate);
	void _clear();
	void _room_changed();
	void _own_look_resized();
	void _update_samples();
	void _update_active(bool p_in_tree);
	static void _toast_closed(const Ref<ToastMessage> &p_toast, int p_reason);
	void _update_hover(ToastViewItem *p_item, bool p_hovered);
	void _update_mouse(ToastViewItem *p_item) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

	GDVIRTUAL1R(Control *, _create_toast_control, Ref<ToastMessage>)

public:
	virtual void input(const Ref<InputEvent> &p_event) override;
	virtual PackedStringArray get_configuration_warnings() const override;

	virtual bool can_show_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts) const override;
	virtual void update_toasts(const LocalVector<Ref<ToastMessage>> &p_toasts) override;

	void set_horizontal_alignment(HorizontalAlignment p_alignment);
	HorizontalAlignment get_horizontal_alignment() const { return horizontal_alignment; }
	void set_vertical_alignment(VerticalAlignment p_alignment);
	VerticalAlignment get_vertical_alignment() const { return vertical_alignment; }
	void set_max_visible_count(int p_count);
	int get_max_visible_count() const { return max_visible_count; }
	void set_closable(bool p_closable);
	bool is_closable() const { return closable; }

	// C++ only. The part of a rectangle outside the notch; all of it if nothing would be left. `p_to_screen` maps the
	// rectangle to the screen.
	static Rect2 get_safe_part(const Rect2 &p_rect, const Transform2D &p_to_screen, const Rect2 &p_safe_area);
	// C++ only: moves and fades the toasts on. Called every frame while something moves, with the real time.
	void advance_animations(double p_seconds);

	ToastView();
	~ToastView();
};
