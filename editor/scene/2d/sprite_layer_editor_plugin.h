/**************************************************************************/
/*  sprite_layer_editor_plugin.h                                          */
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
#include "editor/plugins/editor_plugin.h"
#include "scene/2d/sprite_layer.h"

class SpriteLayerDock;

class SpriteLayerEditorPlugin : public EditorPlugin {
	GDCLASS(SpriteLayerEditorPlugin, EditorPlugin);

	enum DragType {
		DRAG_NONE,
		DRAG_SELECT, // The rectangle.
		DRAG_MOVE,
		DRAG_ERASE,
	};

	SpriteLayerDock *dock = nullptr;

	ObjectID layer_id;
	Dictionary layer_states; // The state of the tools, by the path of the layer in its scene.
	HashSet<int32_t> selected_sprites;

	bool mouse_inside = false;
	Vector2 mouse_position; // In the layer, like all positions here.

	DragType drag_type = DRAG_NONE;
	MouseButton drag_button = MouseButton::NONE;
	Vector2 drag_from;
	Ref<PlacedSprites> drag_sprites;
	PackedByteArray drag_data; // `sprite_data` before the drag.
	HashSet<int32_t> drag_selection; // What was selected before the rectangle.
	bool drag_moved = false;
	Vector2 drag_anchor; // Where the grabbed sprite stood.
	PackedInt32Array drag_ids;
	PackedVector2Array drag_positions;

	SpriteLayer *_get_layer() const;
	Transform2D _get_layer_transform(const SpriteLayer *p_layer) const;
	void _store_state();
	void _apply_state();
	void _update_viewport();
	void _mouse_exited();

	PackedInt32Array _get_selection(const Ref<PlacedSprites> &p_sprites) const;
	void _commit(const String &p_name, const Ref<PlacedSprites> &p_sprites, const PackedByteArray &p_old_data, bool p_merge = false);
	void _place_sprite(SpriteLayer *p_layer);
	void _erase_sprite(SpriteLayer *p_layer);

	void _start_drag(DragType p_type, MouseButton p_button, const Ref<PlacedSprites> &p_sprites);
	void _start_select(SpriteLayer *p_layer, bool p_add);
	void _update_drag(SpriteLayer *p_layer);
	void _finish_drag();
	void _cancel_drag();
	bool _key_input(SpriteLayer *p_layer, const Ref<InputEvent> &p_event);

	void _draw_snap_grid(Control *p_overlay, const Transform2D &p_xform) const;
	void _draw_chosen_entry(Control *p_overlay, const Transform2D &p_xform, const SpriteLayer *p_layer) const;
	void _draw_selection(Control *p_overlay, const Transform2D &p_xform, SpriteLayer *p_layer) const;

protected:
	void _notification(int p_what);

public:
	virtual bool forward_canvas_gui_input(const Ref<InputEvent> &p_event) override;
	virtual void forward_canvas_draw_over_viewport(Control *p_overlay) override;
	virtual Dictionary get_state() const override;
	virtual void set_state(const Dictionary &p_state) override;
	virtual void clear() override;

	// Without a step, sprites stand on whole pixels.
	static Vector2 snap_position(const Vector2 &p_position, real_t p_step);
	// Returns the numbers of the copies, in the order of `p_ids`.
	static PackedInt32Array duplicate_sprites(const Ref<PlacedSprites> &p_sprites, const PackedInt32Array &p_ids, const Vector2 &p_offset);

	virtual String get_plugin_name() const override { return "SpriteLayer"; }
	virtual void edit(Object *p_object) override;
	virtual bool handles(Object *p_object) const override;
	virtual void make_visible(bool p_visible) override;

	SpriteLayerEditorPlugin();
};
