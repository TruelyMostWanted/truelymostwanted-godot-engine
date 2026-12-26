/**************************************************************************/
/*  paint_toolbar.cpp                                                     */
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

#include "paint_toolbar.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/texture_rect.h"
#include "scene/theme/theme_db.h"

void PaintSlider::_update_value_label() {
	value_label->set_text(percent ? vformat("%d %%", int(Math::round(slider->get_value() * 100))) : vformat("%d px", int(slider->get_value())));
}

void PaintSlider::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		slider->set_custom_minimum_size(Size2(90 * get_theme_default_base_scale(), 0));
		// As wide as its longest text, so nothing jumps while the slider moves. The label hears of a new theme only after this.
		const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
		if (font.is_valid()) {
			value_label->set_custom_minimum_size(Size2(font->get_string_size(percent ? "100 %" : "512 px", HORIZONTAL_ALIGNMENT_LEFT, -1, get_theme_font_size(SceneStringName(font_size), SNAME("Label"))).x, 0));
		}
	}
}

void PaintSlider::set_value_no_signal(double p_value) {
	slider->set_value_no_signal(p_value);
	_update_value_label();
}

void PaintSlider::set_editable(bool p_editable) {
	slider->set_editable(p_editable);
	slider->set_focus_mode(p_editable ? FOCUS_ALL : FOCUS_NONE);
	set_modulate(Color(1, 1, 1, p_editable ? 1.0 : 0.5));
}

PaintSlider::PaintSlider(const String &p_name, bool p_percent) {
	percent = p_percent;

	name_label = memnew(Label(p_name));
	name_label->set_self_modulate(Color(1, 1, 1, 0.7));
	add_child(name_label, false, INTERNAL_MODE_FRONT);

	slider = memnew(HSlider);
	slider->set_v_size_flags(SIZE_SHRINK_CENTER);
	slider->set_accessibility_name(p_name);
	if (percent) {
		slider->set_max(1.0);
		slider->set_step(0.01);
	} else {
		slider->set_min(PaintBrush::MIN_SIZE);
		slider->set_max(PaintBrush::MAX_SIZE);
		slider->set_exp_ratio(true); // Small brushes need the fine steps.
	}
	slider->connect(SceneStringName(value_changed), callable_mp(this, &PaintSlider::_update_value_label).unbind(1));
	add_child(slider, false, INTERNAL_MODE_FRONT);

	value_label = memnew(Label);
	value_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	add_child(value_label, false, INTERNAL_MODE_FRONT);
	_update_value_label();
}

void PaintToolbar::_update_theme() {
	const Ref<Texture2D> icons[PaintCanvas::TOOL_MAX] = { theme_cache.brush, theme_cache.eraser, theme_cache.line, theme_cache.rectangle, theme_cache.ellipse, theme_cache.fill, theme_cache.pick_color };
	const int side = MAX(0, theme_cache.button_size);
	for (int i = 0; i < PaintCanvas::TOOL_MAX; i++) {
		tool_buttons[i]->set_button_icon(icons[i]);
		tool_buttons[i]->set_custom_minimum_size(Size2(side, side));
	}
	const Size2 wide_size = Size2(Math::round(side * 1.3), side);
	color_button->set_custom_minimum_size(wide_size);
	tip_panel->set_custom_minimum_size(wide_size);
}

// The canvas is the only truth. Every control is set without a signal, so nothing goes back to it.
void PaintToolbar::_update_state() {
	const PaintCanvas *canvas = get_paint_canvas();
	const bool enabled = canvas != nullptr;
	const PaintCanvas::Tool tool = enabled ? canvas->get_tool() : PaintCanvas::TOOL_BRUSH;
	for (int i = 0; i < PaintCanvas::TOOL_MAX; i++) {
		tool_buttons[i]->set_disabled(!enabled);
		tool_buttons[i]->set_focus_mode(enabled ? FOCUS_ALL : FOCUS_NONE);
		tool_buttons[i]->set_pressed_no_signal(enabled && i == tool);
	}
	color_button->set_disabled(!enabled);
	color_button->set_focus_mode(enabled ? FOCUS_ALL : FOCUS_NONE);
	color_button->set_modulate(Color(1, 1, 1, enabled ? 1.0 : 0.5));
	filled_check_box->set_disabled(!enabled);
	size_slider->set_editable(enabled);
	hardness_slider->set_editable(enabled);
	opacity_slider->set_editable(enabled);
	tolerance_slider->set_editable(enabled);

	const bool is_stroke = tool == PaintCanvas::TOOL_BRUSH || tool == PaintCanvas::TOOL_ERASER || tool == PaintCanvas::TOOL_LINE;
	const bool is_shape = tool == PaintCanvas::TOOL_RECTANGLE || tool == PaintCanvas::TOOL_ELLIPSE;
	const bool uses_brush = is_stroke || (is_shape && !canvas->are_shapes_filled());
	const Ref<PaintBrush> brush = enabled ? canvas->get_brush() : Ref<PaintBrush>();
	const bool has_tip = brush.is_valid() && brush->get_tip().is_valid();
	tip_panel->set_visible(uses_brush && has_tip);
	filled_check_box->set_visible(is_shape);
	size_slider->set_visible(uses_brush);
	hardness_slider->set_visible(is_stroke && !has_tip && enabled);
	opacity_slider->set_visible(uses_brush && enabled);
	tolerance_slider->set_visible(tool == PaintCanvas::TOOL_FILL);
	if (!enabled) {
		return;
	}

	color_button->set_pick_color(canvas->get_color());
	filled_check_box->set_pressed_no_signal(canvas->are_shapes_filled());
	tip_rect->set_texture(brush->get_tip());
	size_slider->set_value_no_signal(brush->get_size());
	hardness_slider->set_value_no_signal(brush->get_hardness());
	opacity_slider->set_value_no_signal(brush->get_opacity());
	tolerance_slider->set_value_no_signal(canvas->get_fill_tolerance());
}

void PaintToolbar::_tool_pressed(int p_tool) {
	PaintCanvas *canvas = get_paint_canvas();
	if (canvas) {
		canvas->set_tool(PaintCanvas::Tool(p_tool));
	}
}

void PaintToolbar::_color_changed(const Color &p_color) {
	PaintCanvas *canvas = get_paint_canvas();
	if (canvas) {
		canvas->set_color(p_color);
	}
}

void PaintToolbar::_filled_toggled(bool p_filled) {
	PaintCanvas *canvas = get_paint_canvas();
	if (canvas) {
		canvas->set_shapes_filled(p_filled);
	}
}

void PaintToolbar::_size_changed(double p_size) {
	PaintCanvas *canvas = get_paint_canvas();
	if (canvas) {
		canvas->get_brush()->set_size(int(p_size));
	}
}

void PaintToolbar::_hardness_changed(double p_hardness) {
	PaintCanvas *canvas = get_paint_canvas();
	if (canvas) {
		canvas->get_brush()->set_hardness(p_hardness);
	}
}

void PaintToolbar::_opacity_changed(double p_opacity) {
	PaintCanvas *canvas = get_paint_canvas();
	if (canvas) {
		canvas->get_brush()->set_opacity(p_opacity);
	}
}

void PaintToolbar::_tolerance_changed(double p_tolerance) {
	PaintCanvas *canvas = get_paint_canvas();
	if (canvas) {
		canvas->set_fill_tolerance(p_tolerance);
	}
}

void PaintToolbar::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		_update_theme();
	}
}

void PaintToolbar::set_canvas(PaintCanvas *p_canvas) {
	PaintCanvas *old_canvas = get_paint_canvas();
	if (old_canvas == p_canvas && p_canvas) {
		return;
	}
	const Callable update = callable_mp(this, &PaintToolbar::_update_state);
	if (old_canvas) {
		old_canvas->disconnect(SNAME("settings_changed"), update);
		old_canvas->disconnect(SceneStringName(tree_exited), update);
	}
	canvas_id = p_canvas ? p_canvas->get_instance_id() : ObjectID();
	if (p_canvas) {
		p_canvas->connect(SNAME("settings_changed"), update);
		p_canvas->connect(SceneStringName(tree_exited), update, CONNECT_DEFERRED); // It may be freed right after.
	}
	_update_state();
}

PaintCanvas *PaintToolbar::get_paint_canvas() const {
	return ObjectDB::get_instance<PaintCanvas>(canvas_id);
}

void PaintToolbar::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_canvas", "value"), &PaintToolbar::set_canvas);
	ClassDB::bind_method(D_METHOD("get_paint_canvas"), &PaintToolbar::get_paint_canvas);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "canvas", PROPERTY_HINT_NODE_TYPE, PaintCanvas::get_class_static()), "set_canvas", "get_paint_canvas");

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, PaintToolbar, button_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintToolbar, brush);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintToolbar, eraser);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintToolbar, line);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintToolbar, rectangle);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintToolbar, ellipse);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintToolbar, fill);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintToolbar, pick_color);
}

PaintToolbar::PaintToolbar() {
	Ref<ButtonGroup> group;
	group.instantiate();
	for (int i = 0; i < PaintCanvas::TOOL_MAX; i++) {
		const String tool_name = PaintCanvas::get_tool_name(PaintCanvas::Tool(i));
		Button *button = memnew(Button);
		button->set_toggle_mode(true);
		button->set_button_group(group);
		button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		button->set_tooltip_text(tool_name);
		button->set_accessibility_name(tool_name);
		button->connect(SceneStringName(pressed), callable_mp(this, &PaintToolbar::_tool_pressed).bind(i));
		add_child(button, false, INTERNAL_MODE_FRONT);
		tool_buttons[i] = button;
	}

	separator = memnew(VSeparator);
	add_child(separator, false, INTERNAL_MODE_FRONT);

	color_button = memnew(ColorPickerButton);
	color_button->set_tooltip_text(ETR("Color"));
	color_button->set_accessibility_name(ETR("Color"));
	color_button->connect(SNAME("color_changed"), callable_mp(this, &PaintToolbar::_color_changed));
	add_child(color_button, false, INTERNAL_MODE_FRONT);

	tip_panel = memnew(PanelContainer);
	tip_panel->set_tooltip_text(ETR("Brush Shape"));
	add_child(tip_panel, false, INTERNAL_MODE_FRONT);
	tip_rect = memnew(TextureRect);
	tip_rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
	tip_rect->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
	tip_rect->set_mouse_filter(MOUSE_FILTER_IGNORE);
	tip_panel->add_child(tip_rect);

	filled_check_box = memnew(CheckBox(ETR("Filled")));
	filled_check_box->connect(SceneStringName(toggled), callable_mp(this, &PaintToolbar::_filled_toggled));
	add_child(filled_check_box, false, INTERNAL_MODE_FRONT);

	size_slider = memnew(PaintSlider(ETR("Size"), false));
	size_slider->get_slider()->connect(SceneStringName(value_changed), callable_mp(this, &PaintToolbar::_size_changed));
	add_child(size_slider, false, INTERNAL_MODE_FRONT);
	hardness_slider = memnew(PaintSlider(ETR("Hardness")));
	hardness_slider->get_slider()->connect(SceneStringName(value_changed), callable_mp(this, &PaintToolbar::_hardness_changed));
	add_child(hardness_slider, false, INTERNAL_MODE_FRONT);
	opacity_slider = memnew(PaintSlider(ETR("Opacity")));
	opacity_slider->get_slider()->connect(SceneStringName(value_changed), callable_mp(this, &PaintToolbar::_opacity_changed));
	add_child(opacity_slider, false, INTERNAL_MODE_FRONT);
	tolerance_slider = memnew(PaintSlider(ETR("Tolerance")));
	tolerance_slider->get_slider()->connect(SceneStringName(value_changed), callable_mp(this, &PaintToolbar::_tolerance_changed));
	add_child(tolerance_slider, false, INTERNAL_MODE_FRONT);

	_update_state();
}
