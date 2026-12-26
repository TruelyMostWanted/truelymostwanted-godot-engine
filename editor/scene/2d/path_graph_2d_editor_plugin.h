/**************************************************************************/
/*  path_graph_2d_editor_plugin.h                                         */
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

#include "core/object/undo_redo.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/2d/path_graph_2d.h"
#include "scene/gui/box_container.h"

class Button;
class CheckBox;
class ConfirmationDialog;
class Label;
class SpinBox;

// The toolbar of the 2D view for a PathGraph2D, and what a click in the view does.
class PathGraph2DEditor : public HBoxContainer {
	GDCLASS(PathGraph2DEditor, HBoxContainer);

	enum Mode {
		MODE_SELECT,
		MODE_ADD,
		MODE_DELETE,
		MODE_DIRECTION,
		MODE_PREVIEW,
		MODE_MAX,
	};

	// What is under the mouse: a point, else a connection, else an empty place.
	struct Place {
		int64_t point_id = 0;
		int64_t from_id = 0;
		int64_t to_id = 0;
		// In the space of the node.
		Vector2 position;
	};

	PathGraph2D *node = nullptr;
	Mode mode = MODE_SELECT;

	HBoxContainer *toolbar = nullptr;
	Button *mode_buttons[MODE_MAX] = {};
	Button *clear_button = nullptr;
	ConfirmationDialog *clear_dialog = nullptr;
	Button *create_graph_button = nullptr;

	// Only visible with a selected point.
	HBoxContainer *point_box = nullptr;
	Label *point_label = nullptr;
	SpinBox *weight_spin = nullptr;
	CheckBox *disabled_check = nullptr;

	// 0 if no point is selected.
	int64_t selected_id = 0;

	// A pressed point only moves after a short way, so that a tap does not move it.
	bool pressed = false;
	bool dragging = false;
	Vector2 pressed_at;
	Vector2 drag_from;
	Dictionary drag_data;

	// Shows what a click would add, while the mouse is over the view.
	bool add_preview = false;
	Vector2 mouse_position;

	// The way to try, as global positions: 0 no click yet, 1 the start, 2 also the end.
	int path_clicks = 0;
	Vector2 path_start;
	Vector2 path_end;

	Button *_add_mode_button(Mode p_mode, const String &p_tooltip);
	void _mode_selected(int p_mode);
	void _create_graph();
	void _ask_to_clear();
	void _clear_graph();
	void _weight_changed(double p_weight);
	void _disabled_toggled(bool p_disabled);
	void _update_toolbar();

	void _node_changed(Node *p_node);
	void _node_removed(Node *p_node);
	void _node_visibility_changed();
	void _mouse_exited();

	bool _is_editable() const;
	Transform2D _get_screen_xform() const;
	real_t _get_drawing_scale() const;
	Vector2 _get_snapped_position(const Vector2 &p_screen_position) const;
	int64_t _find_point_at(const Vector2 &p_screen_position) const;
	bool _find_connection_at(const Vector2 &p_screen_position, Place &r_place) const;
	Place _find_place_to_add(const Vector2 &p_screen_position) const;

	void _select_point(int64_t p_id);
	bool _drag_input(const Ref<InputEvent> &p_event);
	void _cancel_drag();
	void _add_at(const Vector2 &p_screen_position);
	void _preview_path_at(const Vector2 &p_screen_position);
	bool _delete_at(const Vector2 &p_screen_position);
	void _change_direction_at(const Vector2 &p_screen_position);
	void _commit_change(const String &p_name, const Dictionary &p_before, UndoRedo::MergeMode p_merge_mode = UndoRedo::MERGE_DISABLE);

	void _draw_ring(Control *p_overlay, int64_t p_id) const;
	void _draw_dashed_ring(Control *p_overlay, const Vector2 &p_position) const;
	void _draw_add_preview(Control *p_overlay) const;
	void _draw_path_end(Control *p_overlay, const Vector2 &p_center, const Color &p_color, const String &p_text) const;
	void _draw_path_preview(Control *p_overlay) const;

protected:
	void _notification(int p_what);

public:
	bool forward_gui_input(const Ref<InputEvent> &p_event);
	void forward_canvas_draw_over_viewport(Control *p_overlay);
	void edit(PathGraph2D *p_node);

	PathGraph2DEditor();
};

class PathGraph2DEditorPlugin : public EditorPlugin {
	GDCLASS(PathGraph2DEditorPlugin, EditorPlugin);

	PathGraph2DEditor *path_graph_editor = nullptr;

public:
	virtual bool forward_canvas_gui_input(const Ref<InputEvent> &p_event) override { return path_graph_editor->forward_gui_input(p_event); }
	virtual void forward_canvas_draw_over_viewport(Control *p_overlay) override { path_graph_editor->forward_canvas_draw_over_viewport(p_overlay); }

	virtual String get_plugin_name() const override { return "PathGraph2D"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual void make_visible(bool p_visible) override;

	PathGraph2DEditorPlugin();
};
