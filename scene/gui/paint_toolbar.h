/**************************************************************************/
/*  paint_toolbar.h                                                       */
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

#include "scene/gui/box_container.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/paint_canvas.h"

class Button;
class CheckBox;
class ColorPickerButton;
class HSlider;
class Label;
class PanelContainer;
class TextureRect;

// Internal, a part of PaintToolbar and PaintLayerPanel: a slider with its name in front and its value behind.
class PaintSlider : public HBoxContainer {
	GDCLASS(PaintSlider, HBoxContainer);

	Label *name_label = nullptr;
	HSlider *slider = nullptr;
	Label *value_label = nullptr;
	bool percent = false; // The slider goes from 0 to 1, otherwise it shows whole pixels.

	void _update_value_label();

protected:
	void _notification(int p_what);

public:
	HSlider *get_slider() const { return slider; }
	void set_value_no_signal(double p_value);
	void set_editable(bool p_editable);

	PaintSlider(const String &p_name = String(), bool p_percent = true);
};

// Shows and changes the settings of one canvas. It has no state of its own.
class PaintToolbar : public HFlowContainer {
	GDCLASS(PaintToolbar, HFlowContainer);

	ObjectID canvas_id;

	Button *tool_buttons[PaintCanvas::TOOL_MAX] = {};
	Control *separator = nullptr;
	ColorPickerButton *color_button = nullptr;
	PanelContainer *tip_panel = nullptr;
	TextureRect *tip_rect = nullptr;
	CheckBox *filled_check_box = nullptr;
	PaintSlider *size_slider = nullptr;
	PaintSlider *hardness_slider = nullptr;
	PaintSlider *opacity_slider = nullptr;
	PaintSlider *tolerance_slider = nullptr;

	struct ThemeCache {
		int button_size = 0;
		Ref<Texture2D> brush;
		Ref<Texture2D> eraser;
		Ref<Texture2D> line;
		Ref<Texture2D> rectangle;
		Ref<Texture2D> ellipse;
		Ref<Texture2D> fill;
		Ref<Texture2D> pick_color;
	} theme_cache;

	void _update_theme();
	void _update_state();
	void _tool_pressed(int p_tool);
	void _color_changed(const Color &p_color);
	void _filled_toggled(bool p_filled);
	void _size_changed(double p_size);
	void _hardness_changed(double p_hardness);
	void _opacity_changed(double p_opacity);
	void _tolerance_changed(double p_tolerance);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_canvas(PaintCanvas *p_canvas);
	PaintCanvas *get_paint_canvas() const;

	PaintToolbar();
};
