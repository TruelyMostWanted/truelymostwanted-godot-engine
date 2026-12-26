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

#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"

class CollisionChunk2D;
class LineEdit;
class PanelContainer;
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

// The read-only group "Merged" in the inspector: the numbers, the groups, and why walls stay single.
class CollisionChunk2DInfo : public VBoxContainer {
	GDCLASS(CollisionChunk2DInfo, VBoxContainer);

	ObjectID chunk_id;
	bool is_showing_all = false;
	bool is_update_queued = false;

	LineEdit *shapes_edit = nullptr;
	LineEdit *walls_edit = nullptr;
	LineEdit *single_edit = nullptr;
	PanelContainer *groups_panel = nullptr;
	VBoxContainer *groups_list = nullptr;
	PanelContainer *single_panel = nullptr;
	VBoxContainer *single_list = nullptr;

	static String _get_reason(const CollisionChunk2D *p_chunk, const StaticBody2D *p_body);

	LineEdit *_add_number(VBoxContainer *p_parent, const String &p_name);
	PanelContainer *_add_list(VBoxContainer *p_parent, VBoxContainer *&r_list);
	void _add_row(VBoxContainer *p_list, Control *p_icon, Control *p_name, const String &p_text, const Color &p_color);
	void _add_group(const CollisionChunk2D *p_chunk, int p_index, const StringName &p_group);
	void _add_wall_row(const String &p_name, const String &p_text, const Callable &p_on_pressed);

	void _queue_update();
	void _update();
	void _select_wall(ObjectID p_body);
	void _show_all();

protected:
	void _notification(int p_what);

public:
	CollisionChunk2DInfo(CollisionChunk2D *p_chunk);
};

class EditorInspectorPluginCollisionChunk2D : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginCollisionChunk2D, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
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
