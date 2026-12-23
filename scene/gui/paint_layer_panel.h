/**************************************************************************/
/*  paint_layer_panel.h                                                   */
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

#include "core/templates/hash_set.h"
#include "scene/gui/box_container.h"
#include "scene/gui/paint_canvas.h"

class Button;
class Label;
class PaintSlider;
class PaintStep;
class PopupMenu;
class Tree;
class TreeItem;

// The list of layers of the picture of one canvas, the highest layer at the top, and everything that changes it.
class PaintLayerPanel : public VBoxContainer {
	GDCLASS(PaintLayerPanel, VBoxContainer);

	enum Column {
		COLUMN_EYE,
		COLUMN_NAME,
		COLUMN_OPACITY,
		COLUMN_MAX,
	};

	enum LayerAction {
		ACTION_ADD,
		ACTION_DUPLICATE,
		ACTION_REMOVE,
		ACTION_MOVE_UP,
		ACTION_MOVE_DOWN,
		ACTION_BUTTON_MAX,
		ACTION_MERGE_DOWN = ACTION_BUTTON_MAX, // The rest stands in the menu.
		ACTION_MERGE_ALL,
	};

	ObjectID canvas_id;
	Ref<PaintPicture> picture; // As shown, to notice a new one.
	Vector<Ref<PaintLayer>> layers; // As shown, from bottom to top.

	Label *title_label = nullptr;
	Button *action_buttons[ACTION_BUTTON_MAX] = {};
	PaintSlider *opacity_slider = nullptr;
	Control *opacity_margin = nullptr; // Keeps the value of the slider away from the edge.
	PopupMenu *menu = nullptr;
	Tree *list = nullptr;
	Label *size_label = nullptr;
	Vector<TreeItem *> items; // The same order as `layers`.
	bool updating = false; // What the list reports now does not come from the player.

	HashSet<ObjectID> old_previews; // Layers with other pixels than their preview.
	bool previews_queued = false;

	bool dragging_opacity = false;
	Ref<PaintLayer> opacity_layer; // Whose opacity is being changed, as long as there is no step for it.
	Ref<PaintLayer> opacity_look_before;

	double press_time = -1.0; // Of a finger that rests on the list, negative without one.
	Point2 press_position;

	struct ThemeCache {
		int button_size = 0;
		int row_height = 0;
		Ref<Texture2D> add;
		Ref<Texture2D> duplicate;
		Ref<Texture2D> remove;
		Ref<Texture2D> move_up;
		Ref<Texture2D> move_down;
		Ref<Texture2D> visible;
		Ref<Texture2D> hidden;
	} theme_cache;

	void _update_state();
	void _update_layers();
	void _update_theme();
	void _layer_region_changed(const Rect2i &p_region, uint64_t p_layer_id);
	void _queue_previews();
	void _update_previews();
	Ref<Texture2D> _make_preview(const Ref<PaintLayer> &p_layer) const;
	String _get_layer_name(int p_layer) const;
	void _item_selected();

	bool _is_action_possible(LayerAction p_action) const;
	String _get_new_layer_name() const;
	void _action_pressed(int p_action);
	void _finish_step(const Ref<PaintStep> &p_step);
	void _eye_pressed(TreeItem *p_item, int p_column, int p_id, MouseButton p_button);
	void _toggle_visible(int p_layer);
	void _opacity_drag_started();
	void _opacity_changed(double p_opacity);
	void _opacity_drag_ended();
	void _finish_opacity();
	void _start_rename();
	void _item_edited();
	void _list_input(const Ref<InputEvent> &p_event);
	void _item_mouse_selected(const Vector2 &p_position, MouseButton p_button);
	void _open_menu(const Point2 &p_list_position);
	void _stop_press();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_canvas(PaintCanvas *p_canvas);
	PaintCanvas *get_paint_canvas() const;

	static String get_memory_text(const Vector2i &p_size, int p_layer_count); // Also for the editor, not bound.

	PaintLayerPanel();
};
