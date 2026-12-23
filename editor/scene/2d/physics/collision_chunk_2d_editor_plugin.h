/**************************************************************************/
/*  collision_chunk_2d_editor_plugin.h                                    */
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

#include "editor/plugins/editor_plugin.h"

class CollisionChunk2D;
class StaticBody2D;

// The area of the selected chunk with its handles, the walls that stay single, and a label with the numbers.
class CollisionChunk2DEditor : public Control {
	GDCLASS(CollisionChunk2DEditor, Control);

	EditorPlugin *plugin = nullptr;
	CollisionChunk2D *node = nullptr;

	real_t grab_threshold = 8;
	int hover_handle = -1;
	int edit_handle = -1; // Not -1 while a handle is dragged.
	Vector2 drag_point; // In the space of the chunk at the start.
	Transform2D original_transform;
	Vector2 original_position;
	Vector2 original_size;

	void _node_removed(Node *p_node);
	void _bake_all();

	bool _is_editable() const;
	Transform2D _get_overlay_transform() const;
	void _update_hover(const Vector2 &p_mouse_position);
	void _begin_drag();
	void _drag_to(const Vector2 &p_mouse_position);
	void _resize_area();
	void _end_drag();
	void _cancel_drag();

	void _draw_single_wall(Control *p_overlay, StaticBody2D *p_body) const;
	String _get_label() const;

protected:
	void _notification(int p_what);

public:
	void edit(CollisionChunk2D *p_node);

	bool forward_canvas_gui_input(const Ref<InputEvent> &p_event);
	void forward_canvas_draw_over_viewport(Control *p_overlay);

	CollisionChunk2DEditor(EditorPlugin *p_plugin);
};

class CollisionChunk2DEditorPlugin : public EditorPlugin {
	GDCLASS(CollisionChunk2DEditorPlugin, EditorPlugin);

	CollisionChunk2DEditor *collision_chunk_2d_editor = nullptr;

public:
	virtual bool forward_canvas_gui_input(const Ref<InputEvent> &p_event) override { return collision_chunk_2d_editor->forward_canvas_gui_input(p_event); }
	virtual void forward_canvas_draw_over_viewport(Control *p_overlay) override { collision_chunk_2d_editor->forward_canvas_draw_over_viewport(p_overlay); }

	virtual String get_plugin_name() const override { return "CollisionChunk2D"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual void make_visible(bool p_visible) override;

	CollisionChunk2DEditorPlugin();
};
