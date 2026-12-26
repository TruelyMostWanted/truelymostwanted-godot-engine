/**************************************************************************/
/*  collision_chunk_3d_editor_plugin.h                                    */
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

class CollisionChunk3D;
class LineEdit;
class PanelContainer;
class StaticBody3D;

// The read-only group "Merged" in the inspector: the numbers, the groups, and why walls stay single.
class CollisionChunk3DInfo : public VBoxContainer {
	GDCLASS(CollisionChunk3DInfo, VBoxContainer);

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

	static String _get_reason(const CollisionChunk3D *p_chunk, const StaticBody3D *p_body);

	LineEdit *_add_number(VBoxContainer *p_parent, const String &p_name);
	PanelContainer *_add_list(VBoxContainer *p_parent, VBoxContainer *&r_list);
	void _add_row(VBoxContainer *p_list, Control *p_icon, Control *p_name, const String &p_text, const Color &p_color);
	void _add_group(const CollisionChunk3D *p_chunk, int p_index, const StringName &p_group);
	void _add_wall_row(const String &p_name, const String &p_text, const Callable &p_on_pressed);

	void _queue_update();
	void _update();
	void _select_wall(ObjectID p_body);
	void _show_all();

protected:
	void _notification(int p_what);

public:
	CollisionChunk3DInfo(CollisionChunk3D *p_chunk);
};

class EditorInspectorPluginCollisionChunk3D : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginCollisionChunk3D, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

// Shows the numbers of the selected chunk in the 3D view and keeps all chunks up to date.
class CollisionChunk3DEditorPlugin : public EditorPlugin {
	GDCLASS(CollisionChunk3DEditorPlugin, EditorPlugin);

	ObjectID chunk_id;

	void _bake_all();
	void _update_overlays();
	static String _get_label(const CollisionChunk3D *p_chunk);

protected:
	void _notification(int p_what);

public:
	virtual void forward_3d_draw_over_viewport(Control *p_overlay) override;

	virtual String get_plugin_name() const override { return "CollisionChunk3D"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual void make_visible(bool p_visible) override;

	CollisionChunk3DEditorPlugin();
};
