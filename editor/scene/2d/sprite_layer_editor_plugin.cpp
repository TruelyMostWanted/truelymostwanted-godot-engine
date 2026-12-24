/**************************************************************************/
/*  sprite_layer_editor_plugin.cpp                                        */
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

#include "sprite_layer_editor_plugin.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/scene/2d/sprite_layer_dock.h"
#include "editor/scene/canvas_item_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"

// Colors of the MOCKUP.
static constexpr Color SNAP_GRID_COLOR = Color(1, 1, 1, 0.11);
static constexpr Color FEET_CROSS_COLOR = Color(1, 0.55, 0.353);
static constexpr Color SPRITE_FRAME_COLOR = Color(1, 0.76, 0.36, 0.65);
static constexpr Color SELECTION_COLOR = Color(0.427, 0.686, 0.843);
static constexpr Color SELECTION_FILL_COLOR = Color(0.47, 0.8, 1, 0.15);
static constexpr Color CHOSEN_ENTRY_MODULATE = Color(1, 1, 1, 0.6);

static constexpr Color BRUSH_COLOR = Color(0.949, 0.722, 0.294);
static constexpr Color BRUSH_FILL_COLOR = Color(0.949, 0.722, 0.294, 0.1);
static constexpr Color QUADRANT_LINE_COLOR = Color(1, 1, 1, 0.51);
static constexpr Color QUADRANT_OFF_LINE_COLOR = Color(1, 0.353, 0.353);
static constexpr Color QUADRANT_OFF_FILL_COLOR = Color(0.855, 0.302, 0.251, 0.5);

static constexpr int MAX_VISIBLE_QUADRANTS = 400; // With more, the grid would only be a gray area.
static constexpr int MAX_SCATTER_TRIES = 500; // Per circle, so a large brush with a small distance stays fast.

static constexpr real_t DRAG_THRESHOLD = 4; // In pixels of the screen, so a click does not move a sprite.
static constexpr real_t COPY_OFFSET = 16; // Without snap.

/////////////////////////////// Brush ////////////////////////////////////////////

void ScatterStroke::start(real_t p_distance) {
	cells.clear();
	distance = MAX(p_distance, (real_t)1);
}

bool ScatterStroke::_add(const Vector2 &p_position) {
	const Vector2i cell = (p_position / distance).floor();
	for (int y = -1; y <= 1; y++) {
		for (int x = -1; x <= 1; x++) {
			const LocalVector<Vector2> *neighbors = cells.getptr(cell + Vector2i(x, y));
			if (!neighbors) {
				continue;
			}
			for (const Vector2 &neighbor : *neighbors) {
				if (neighbor.distance_squared_to(p_position) < distance * distance) {
					return false;
				}
			}
		}
	}
	cells[cell].push_back(p_position);
	return true;
}

PackedVector2Array ScatterStroke::fill(const Vector2 &p_center, real_t p_radius, real_t p_snap, RandomPCG &r_random) {
	PackedVector2Array places;
	// About twice as many tries as there is room for.
	const real_t ratio = p_radius / distance;
	const int tries = CLAMP(4 * ratio * ratio, (real_t)1, (real_t)MAX_SCATTER_TRIES);
	for (int i = 0; i < tries; i++) {
		// The root spreads the places evenly over the area.
		const real_t reach = p_radius * Math::sqrt(r_random.randd());
		const Vector2 place = SpriteLayerEditorPlugin::snap_position(p_center + Vector2::from_angle(r_random.randd() * Math::TAU) * reach, p_snap);
		if (_add(place)) {
			places.push_back(place);
		}
	}
	return places;
}

PackedInt32Array SpriteLayerEditorPlugin::scatter_sprites(const Ref<PlacedSprites> &p_sprites, const Ref<SpriteSet> &p_sprite_set, const LocalVector<int32_t> &p_entries, const StringName &p_animation, const PackedVector2Array &p_positions, RandomPCG &r_random) {
	PackedInt32Array ids;
	if (p_entries.is_empty()) {
		return ids;
	}
	LocalVector<double> lengths;
	for (const int32_t id : p_entries) {
		const Ref<SpriteSetEntry> entry = p_sprite_set->get_entry(id);
		lengths.push_back(entry.is_valid() ? SpriteLayerDock::get_animation_length(entry->get_sprite_frames(), entry->resolve_animation(p_animation)) : 0.0);
	}
	for (const Vector2 &position : p_positions) {
		const uint32_t index = r_random.rand(p_entries.size());
		// Negative, so every sprite is already in its loop.
		const int id = p_sprites->add_sprite(position, p_entries[index], p_animation, -r_random.randd() * lengths[index]);
		if (id >= 0) {
			ids.push_back(id);
		}
	}
	return ids;
}

Rect2i SpriteLayerEditorPlugin::get_quadrants_in_rect(const SpriteLayer *p_layer, const Rect2 &p_rect) {
	// Swapped or turned around, opposite corners stay the ends.
	const Vector2i from = p_layer->get_quadrant_at(p_rect.position);
	const Vector2i to = p_layer->get_quadrant_at(p_rect.get_end());
	const Vector2i first = from.min(to);
	return Rect2i(first, from.max(to) - first + Vector2i(1, 1));
}

/////////////////////////////// Helpers //////////////////////////////////////////

Vector2 SpriteLayerEditorPlugin::snap_position(const Vector2 &p_position, real_t p_step) {
	return p_step > 0 ? p_position.snapped(Vector2(p_step, p_step)) : p_position.round();
}

PackedInt32Array SpriteLayerEditorPlugin::duplicate_sprites(const Ref<PlacedSprites> &p_sprites, const PackedInt32Array &p_ids, const Vector2 &p_offset) {
	PackedInt32Array copies;
	for (const int32_t id : p_ids) {
		const double start_time = p_sprites->get_sprite_start_time(id);
		const int copy = p_sprites->add_sprite(p_sprites->get_sprite_position(id) + p_offset, p_sprites->get_sprite_entry(id), p_sprites->get_sprite_animation(id), start_time);
		if (copy < 0) {
			continue;
		}
		p_sprites->set_sprite_animation_speed(copy, p_sprites->get_sprite_animation_speed(id), start_time);
		p_sprites->set_sprite_flip_h(copy, p_sprites->is_sprite_flipped_h(id));
		p_sprites->set_sprite_flip_v(copy, p_sprites->is_sprite_flipped_v(id));
		p_sprites->set_sprite_modulate(copy, p_sprites->get_sprite_modulate(id));
		copies.push_back(copy);
	}
	return copies;
}

SpriteLayer *SpriteLayerEditorPlugin::_get_layer() const {
	return ObjectDB::get_instance<SpriteLayer>(layer_id);
}

Transform2D SpriteLayerEditorPlugin::_get_layer_transform(const SpriteLayer *p_layer) const {
	return CanvasItemEditor::get_singleton()->get_canvas_transform() * p_layer->get_global_transform_with_canvas();
}

void SpriteLayerEditorPlugin::_update_viewport() {
	CanvasItemEditor::get_singleton()->update_viewport();
}

void SpriteLayerEditorPlugin::_mouse_exited() {
	mouse_inside = false;
	if (_get_layer()) {
		_update_viewport();
	}
}

/////////////////////////////// State of the tools ///////////////////////////////

static String _get_state_key(const SpriteLayer *p_layer) {
	const Node *root = EditorNode::get_singleton()->get_edited_scene();
	// After a change of the scene, the layer belongs to another one.
	if (!p_layer || !root || (root != p_layer && !root->is_ancestor_of(p_layer))) {
		return String();
	}
	return String(root->get_path_to(p_layer));
}

void SpriteLayerEditorPlugin::_store_state() {
	const String key = _get_state_key(_get_layer());
	if (!key.is_empty()) {
		layer_states[key] = dock->get_tool_state();
	}
}

void SpriteLayerEditorPlugin::_apply_state() {
	const String key = _get_state_key(_get_layer());
	if (!key.is_empty()) {
		dock->set_tool_state(layer_states.get(key, Dictionary()));
	}
}

Dictionary SpriteLayerEditorPlugin::get_state() const {
	Dictionary states = layer_states.duplicate();
	const String key = _get_state_key(_get_layer());
	if (!key.is_empty()) {
		states[key] = dock->get_tool_state();
	}
	// Never empty: a scene without a state would keep the one of the scene before it.
	Dictionary state;
	state["layers"] = states;
	return state;
}

void SpriteLayerEditorPlugin::set_state(const Dictionary &p_state) {
	layer_states = Dictionary(p_state.get("layers", Dictionary())).duplicate();
	_apply_state();
}

void SpriteLayerEditorPlugin::clear() {
	layer_states = Dictionary();
}

/////////////////////////////// Changes of the sprites ///////////////////////////

PackedInt32Array SpriteLayerEditorPlugin::_get_selection(const Ref<PlacedSprites> &p_sprites) const {
	// An undo step can remove a selected sprite.
	PackedInt32Array ids;
	if (p_sprites.is_valid()) {
		for (const int32_t id : selected_sprites) {
			if (p_sprites->has_sprite(id)) {
				ids.push_back(id);
			}
		}
	}
	ids.sort(); // Copies get their numbers in the order of the sprites.
	return ids;
}

void SpriteLayerEditorPlugin::_commit(const String &p_name, const Ref<PlacedSprites> &p_sprites, const PackedByteArray &p_old_data, bool p_merge) {
	const PackedByteArray new_data = p_sprites->get_sprite_data();
	if (new_data == p_old_data) {
		return;
	}
	// The whole list, so removed sprites come back with their numbers.
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_name, p_merge ? UndoRedo::MERGE_ENDS : UndoRedo::MERGE_DISABLE, p_sprites.ptr());
	undo_redo->add_do_property(p_sprites.ptr(), "sprite_data", new_data);
	undo_redo->add_undo_property(p_sprites.ptr(), "sprite_data", p_old_data);
	undo_redo->commit_action(false);
}

void SpriteLayerEditorPlugin::_commit_new_list(const String &p_name, SpriteLayer *p_layer, const Ref<PlacedSprites> &p_sprites) {
	// The list was cleared in the Inspector: the first sprite brings a new one.
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_name, UndoRedo::MERGE_DISABLE, p_layer);
	undo_redo->add_do_property(p_layer, "placed_sprites", p_sprites);
	undo_redo->add_undo_property(p_layer, "placed_sprites", Ref<PlacedSprites>());
	undo_redo->commit_action();
}

void SpriteLayerEditorPlugin::_place_sprite(SpriteLayer *p_layer) {
	const int32_t entry = dock->get_chosen_entry();
	if (entry < 0) {
		return;
	}
	Ref<PlacedSprites> sprites = p_layer->get_placed_sprites();
	const bool is_new = sprites.is_null();
	if (is_new) {
		sprites.instantiate();
	}
	const PackedByteArray old_data = sprites->get_sprite_data();
	const int id = sprites->add_sprite(snap_position(mouse_position, dock->get_snap()), entry, dock->get_chosen_animation());
	if (id < 0) {
		return;
	}
	sprites->set_sprite_flip_h(id, dock->is_flip_x());
	sprites->set_sprite_flip_v(id, dock->is_flip_y());

	if (is_new) {
		_commit_new_list(TTR("Place Sprite"), p_layer, sprites);
	} else {
		_commit(TTR("Place Sprite"), sprites, old_data);
	}
}

void SpriteLayerEditorPlugin::_start_scatter(SpriteLayer *p_layer) {
	if (p_layer->get_sprite_set().is_null() || dock->get_chosen_entries().is_empty()) {
		return;
	}
	Ref<PlacedSprites> sprites = p_layer->get_placed_sprites();
	const bool is_new = sprites.is_null();
	if (is_new) {
		sprites.instantiate();
		p_layer->set_placed_sprites(sprites); // So the stroke is seen while it is drawn.
	}
	_start_drag(DRAG_SCATTER, MouseButton::LEFT, sprites);
	drag_new_list = is_new;
	scatter_stroke.start(dock->get_scatter_distance());
	scatter_from = mouse_position;
	_scatter_at(p_layer, mouse_position);
}

void SpriteLayerEditorPlugin::_scatter_at(const SpriteLayer *p_layer, const Vector2 &p_center) {
	const PackedVector2Array places = scatter_stroke.fill(p_center, dock->get_scatter_radius(), dock->get_snap(), random);
	for (const int32_t id : scatter_sprites(drag_sprites, p_layer->get_sprite_set(), dock->get_chosen_entries(), dock->get_chosen_animation(), places, random)) {
		drag_sprites->set_sprite_flip_h(id, dock->is_flip_x());
		drag_sprites->set_sprite_flip_v(id, dock->is_flip_y());
	}
}

void SpriteLayerEditorPlugin::_scatter_to_mouse(const SpriteLayer *p_layer) {
	if (p_layer->get_sprite_set().is_null() || mouse_position == scatter_from) {
		return;
	}
	// A fast mouse jumps: fill the way too, circle by circle.
	const Vector2 way = mouse_position - scatter_from;
	const int steps = CLAMP(Math::ceil(way.length() / (dock->get_scatter_radius() / 2)), (real_t)1, (real_t)1000);
	for (int i = 1; i <= steps; i++) {
		_scatter_at(p_layer, scatter_from + way * i / steps);
	}
	scatter_from = mouse_position;
}

void SpriteLayerEditorPlugin::_erase_sprite(SpriteLayer *p_layer) {
	const int id = p_layer->get_sprite_at(mouse_position);
	if (id >= 0) {
		drag_sprites->remove_sprite(id);
	}
}

/////////////////////////////// Input ////////////////////////////////////////////

void SpriteLayerEditorPlugin::_start_drag(DragType p_type, MouseButton p_button, const Ref<PlacedSprites> &p_sprites) {
	drag_type = p_type;
	drag_button = p_button;
	drag_from = mouse_position;
	drag_sprites = p_sprites;
	drag_moved = false;
	drag_new_list = false;
	if (p_type != DRAG_SELECT) {
		drag_data = p_sprites->get_sprite_data();
	}
}

void SpriteLayerEditorPlugin::_start_select(SpriteLayer *p_layer, bool p_add) {
	const Ref<PlacedSprites> sprites = p_layer->get_placed_sprites();
	const int id = p_layer->get_sprite_at(mouse_position);
	if (!p_add && (id < 0 || !selected_sprites.has(id))) {
		selected_sprites.clear();
	}
	if (id < 0) {
		drag_selection = selected_sprites;
		_start_drag(DRAG_SELECT, MouseButton::LEFT, sprites);
		return;
	}

	selected_sprites.insert(id);
	drag_ids = _get_selection(sprites);
	drag_positions.clear();
	for (const int32_t selected : drag_ids) {
		drag_positions.push_back(sprites->get_sprite_position(selected));
	}
	drag_anchor = sprites->get_sprite_position(id);
	_start_drag(DRAG_MOVE, MouseButton::LEFT, sprites);
}

void SpriteLayerEditorPlugin::_update_drag(SpriteLayer *p_layer) {
	switch (drag_type) {
		case DRAG_SELECT: {
			selected_sprites = drag_selection;
			for (const int32_t id : p_layer->get_sprites_in_rect(Rect2(drag_from, mouse_position - drag_from).abs())) {
				selected_sprites.insert(id);
			}
		} break;

		case DRAG_MOVE: {
			const Vector2 way = mouse_position - drag_from;
			drag_moved = drag_moved || _get_layer_transform(p_layer).basis_xform(way).length() >= DRAG_THRESHOLD * EDSCALE;
			if (!drag_moved) {
				break;
			}
			// The feet of the grabbed sprite go to the grid, the others keep their distance to it.
			const real_t snap = dock->get_snap();
			const Vector2 offset = snap > 0 ? snap_position(drag_anchor + way, snap) - drag_anchor : way.round();
			PackedVector2Array positions = drag_positions;
			for (Vector2 &position : positions) {
				position += offset;
			}
			drag_sprites->set_sprite_positions(drag_ids, positions);
		} break;

		case DRAG_ERASE: {
			_erase_sprite(p_layer);
		} break;

		case DRAG_SCATTER: {
			_scatter_to_mouse(p_layer);
		} break;

		case DRAG_NONE: {
		} break;
	}
}

void SpriteLayerEditorPlugin::_finish_drag() {
	const DragType finished = drag_type;
	drag_type = DRAG_NONE; // First: a step in the history can call edit().
	if (finished == DRAG_MOVE) {
		_commit(TTR("Move Sprites"), drag_sprites, drag_data);
	} else if (finished == DRAG_ERASE) {
		_commit(TTR("Erase Sprites"), drag_sprites, drag_data);
	} else if (finished == DRAG_SCATTER) {
		SpriteLayer *layer = _get_layer();
		if (!drag_new_list) {
			_commit(TTR("Scatter Sprites"), drag_sprites, drag_data);
		} else if (layer) {
			_commit_new_list(TTR("Scatter Sprites"), layer, drag_sprites);
		}
	}
	drag_sprites.unref();
	drag_data.clear();
}

void SpriteLayerEditorPlugin::_cancel_drag() {
	if (drag_type == DRAG_SELECT) {
		selected_sprites = drag_selection;
	} else if (drag_type != DRAG_NONE) {
		drag_sprites->set_sprite_data(drag_data);
		SpriteLayer *layer = _get_layer();
		if (drag_new_list && layer) {
			layer->set_placed_sprites(Ref<PlacedSprites>());
		}
	}
	drag_type = DRAG_NONE;
	drag_sprites.unref();
	drag_data.clear();
}

bool SpriteLayerEditorPlugin::_key_input(SpriteLayer *p_layer, const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (!key->is_pressed()) {
		return false;
	}
	if (drag_type != DRAG_NONE) {
		// Nothing else may change the sprites now, also not an undo.
		if (key->get_keycode() == Key::ESCAPE) {
			_cancel_drag();
			_update_viewport();
		}
		return true;
	}
	if (!key->is_echo() && dock->press_shortcut(p_event)) {
		return true;
	}

	const bool selecting = dock->get_tool() == SpriteLayerDock::TOOL_SELECT;
	const Ref<PlacedSprites> sprites = p_layer->get_placed_sprites();
	// These keys are taken with every tool, else they would delete or copy the layer itself.
	if (ED_IS_SHORTCUT("sprite_layer_editor/select_all_sprites", p_event)) {
		if (selecting && sprites.is_valid()) {
			for (const int32_t id : sprites->get_sprite_ids()) {
				selected_sprites.insert(id);
			}
			_update_viewport();
		}
		return true;
	}
	const bool erase = ED_IS_SHORTCUT("sprite_layer_editor/delete_sprites", p_event);
	const bool copy = !erase && ED_IS_SHORTCUT("sprite_layer_editor/duplicate_sprites", p_event);
	const PackedInt32Array ids = selecting ? _get_selection(sprites) : PackedInt32Array();
	if (erase || copy) {
		if (ids.is_empty() || key->is_echo()) {
			return true;
		}
		const PackedByteArray old_data = sprites->get_sprite_data();
		selected_sprites.clear();
		if (erase) {
			for (const int32_t id : ids) {
				sprites->remove_sprite(id);
			}
			_commit(TTR("Delete Sprites"), sprites, old_data);
		} else {
			const real_t step = dock->get_snap() > 0 ? dock->get_snap() : COPY_OFFSET;
			for (const int32_t id : duplicate_sprites(sprites, ids, Vector2(step, step))) {
				selected_sprites.insert(id);
			}
			_commit(TTR("Duplicate Sprites"), sprites, old_data);
		}
		_update_viewport();
		return true;
	}

	if (ids.is_empty() || !key->get_modifiers_mask().is_empty()) {
		return false;
	}
	Vector2 direction;
	switch (key->get_keycode()) {
		case Key::LEFT: {
			direction = Vector2(-1, 0);
		} break;
		case Key::RIGHT: {
			direction = Vector2(1, 0);
		} break;
		case Key::UP: {
			direction = Vector2(0, -1);
		} break;
		case Key::DOWN: {
			direction = Vector2(0, 1);
		} break;
		default: {
			return false;
		}
	}
	if (dock->get_snap() > 0) {
		direction *= dock->get_snap();
	}
	const PackedByteArray old_data = sprites->get_sprite_data();
	PackedVector2Array positions;
	for (const int32_t id : ids) {
		positions.push_back(sprites->get_sprite_position(id) + direction);
	}
	sprites->set_sprite_positions(ids, positions);
	_commit(TTR("Move Sprites with Keys"), sprites, old_data, key->is_echo()); // A key that is held down is one step.
	_update_viewport();
	return true;
}

bool SpriteLayerEditorPlugin::forward_canvas_gui_input(const Ref<InputEvent> &p_event) {
	SpriteLayer *layer = _get_layer();
	const bool usable = layer && layer->is_visible_in_tree() && dock->is_editable() && CanvasItemEditor::get_singleton()->get_current_tool() == CanvasItemManipulator::TOOL_SELECT;
	const Transform2D xform = usable ? _get_layer_transform(layer) : Transform2D();
	if (!usable || Math::is_zero_approx(xform.determinant())) {
		_finish_drag();
		mouse_inside = false;
		return false;
	}

	const Ref<InputEventKey> key = p_event;
	if (key.is_valid()) {
		return _key_input(layer, p_event);
	}

	const Ref<InputEventMouse> mouse = p_event;
	if (mouse.is_null()) {
		return false;
	}
	mouse_inside = true;
	mouse_position = xform.affine_inverse().xform(mouse->get_position());

	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		if (drag_type != DRAG_NONE) {
			if (motion->get_button_mask().has_flag(mouse_button_to_mask(drag_button))) {
				_update_drag(layer);
			} else {
				_finish_drag(); // The button was released in another window.
			}
		}
		_update_viewport();
		return true;
	}

	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_null() || (button->get_button_index() != MouseButton::LEFT && button->get_button_index() != MouseButton::RIGHT)) {
		return false;
	}
	if (drag_type != DRAG_NONE) {
		if (!button->is_pressed() && button->get_button_index() == drag_button) {
			_update_drag(layer);
			_finish_drag();
			_update_viewport();
		}
		return true;
	}

	const bool left = button->get_button_index() == MouseButton::LEFT;
	const SpriteLayerDock::Tool tool = dock->get_tool();
	if (tool == SpriteLayerDock::TOOL_SELECT && !left) {
		return false;
	}
	if (!button->is_pressed()) {
		return true;
	}
	if (tool == SpriteLayerDock::TOOL_ERASE || (tool == SpriteLayerDock::TOOL_PLACE && !left)) {
		if (layer->get_placed_sprites().is_valid()) {
			_start_drag(DRAG_ERASE, button->get_button_index(), layer->get_placed_sprites());
			_erase_sprite(layer);
		}
	} else if (tool == SpriteLayerDock::TOOL_PLACE) {
		_place_sprite(layer);
	} else if (tool == SpriteLayerDock::TOOL_SCATTER && left) {
		_start_scatter(layer);
	} else if (tool == SpriteLayerDock::TOOL_SELECT) {
		_start_select(layer, button->is_shift_pressed());
	}
	_update_viewport();
	return true;
}

/////////////////////////////// Drawing //////////////////////////////////////////

static Vector<Vector2> _get_corners(const Transform2D &p_xform, const Rect2 &p_rect) {
	const Vector2 end = p_rect.get_end();
	return {
		p_xform.xform(p_rect.position),
		p_xform.xform(Vector2(end.x, p_rect.position.y)),
		p_xform.xform(end),
		p_xform.xform(Vector2(p_rect.position.x, end.y)),
	};
}

static void _draw_cross(Control *p_overlay, const Vector2 &p_position) {
	const Vector2 center = p_position.round();
	const real_t reach = 5 * EDSCALE;
	p_overlay->draw_line(center - Vector2(reach, 0), center + Vector2(reach, 0), FEET_CROSS_COLOR, Math::round(2 * EDSCALE));
	p_overlay->draw_line(center - Vector2(0, reach), center + Vector2(0, reach), FEET_CROSS_COLOR, Math::round(2 * EDSCALE));
}

void SpriteLayerEditorPlugin::_draw_snap_grid(Control *p_overlay, const Transform2D &p_xform) const {
	const real_t step = dock->get_snap();
	// Closer lines would only be a gray area.
	if (step <= 0 || MIN(p_xform.get_scale().abs().x, p_xform.get_scale().abs().y) * step < 4) {
		return;
	}
	const Rect2 view = p_xform.affine_inverse().xform(Rect2(Vector2(), p_overlay->get_size()));
	const Vector2 end = view.get_end();
	const real_t width = Math::round(EDSCALE);
	for (real_t x = Math::ceil(view.position.x / step) * step; x <= end.x; x += step) {
		p_overlay->draw_line(p_xform.xform(Vector2(x, view.position.y)), p_xform.xform(Vector2(x, end.y)), SNAP_GRID_COLOR, width);
	}
	for (real_t y = Math::ceil(view.position.y / step) * step; y <= end.y; y += step) {
		p_overlay->draw_line(p_xform.xform(Vector2(view.position.x, y)), p_xform.xform(Vector2(end.x, y)), SNAP_GRID_COLOR, width);
	}
}

void SpriteLayerEditorPlugin::_draw_chosen_entry(Control *p_overlay, const Transform2D &p_xform, const SpriteLayer *p_layer) const {
	const Ref<SpriteSet> sprite_set = p_layer->get_sprite_set();
	const int32_t id = dock->get_chosen_entry();
	if (!mouse_inside || drag_type != DRAG_NONE || sprite_set.is_null() || !sprite_set->has_entry(id)) {
		return;
	}
	const Ref<SpriteSetEntry> entry = sprite_set->get_entry(id);
	const Vector2 position = snap_position(mouse_position, dock->get_snap());
	const Ref<Texture2D> texture = entry->get_first_texture(dock->get_chosen_animation());
	if (texture.is_valid()) {
		// The same flips as in SpriteLayer: around the feet, by a negative size.
		Rect2 rect = entry->get_texture_rect(texture);
		if (dock->is_flip_x()) {
			rect.position.x = -rect.position.x - rect.size.x;
			rect.size.x = -rect.size.x;
		}
		if (dock->is_flip_y()) {
			rect.position.y = -rect.position.y - rect.size.y;
			rect.size.y = -rect.size.y;
		}
		rect.position += position;
		p_overlay->draw_set_transform_matrix(p_xform);
		p_overlay->draw_texture_rect(texture, rect, false, CHOSEN_ENTRY_MODULATE);
		p_overlay->draw_set_transform_matrix(Transform2D());
	}
	_draw_cross(p_overlay, p_xform.xform(position));
}

void SpriteLayerEditorPlugin::_draw_brush(Control *p_overlay, const Transform2D &p_xform) const {
	if (!mouse_inside) {
		return;
	}
	const real_t radius = dock->get_scatter_radius();
	p_overlay->draw_set_transform_matrix(p_xform);
	p_overlay->draw_circle(mouse_position, radius, BRUSH_FILL_COLOR);
	p_overlay->draw_set_transform_matrix(Transform2D());

	// In pixels of the screen, so the line has the same width at every zoom.
	constexpr int POINTS = 128;
	Vector<Vector2> points;
	for (int i = 0; i <= POINTS; i++) {
		points.push_back(p_xform.xform(mouse_position + Vector2::from_angle(Math::TAU * (i % POINTS) / POINTS) * radius));
	}
	p_overlay->draw_polyline(points, BRUSH_COLOR, Math::round(2 * EDSCALE), true);
}

void SpriteLayerEditorPlugin::_draw_quadrant_grid(Control *p_overlay, const Transform2D &p_xform, const SpriteLayer *p_layer) const {
	const Rect2 view = p_xform.affine_inverse().xform(Rect2(Vector2(), p_overlay->get_size()));
	const Rect2i quadrants = get_quadrants_in_rect(p_layer, view);
	const bool readable = int64_t(quadrants.size.x) * quadrants.size.y <= MAX_VISIBLE_QUADRANTS;
	const real_t width = Math::round(2 * EDSCALE);

	if (readable) {
		const Vector2 step = p_layer->get_first_quadrant().size;
		const Rect2 area = p_layer->get_quadrant_rect(quadrants.position).merge(p_layer->get_quadrant_rect(quadrants.get_end() - Vector2i(1, 1)));
		const Vector2 end = area.get_end();
		const Vector2i count = (area.size / step).round();
		for (int i = 0; i <= count.x; i++) {
			const real_t x = area.position.x + i * step.x;
			p_overlay->draw_line(p_xform.xform(Vector2(x, area.position.y)), p_xform.xform(Vector2(x, end.y)), QUADRANT_LINE_COLOR, width);
		}
		for (int i = 0; i <= count.y; i++) {
			const real_t y = area.position.y + i * step.y;
			p_overlay->draw_line(p_xform.xform(Vector2(area.position.x, y)), p_xform.xform(Vector2(end.x, y)), QUADRANT_LINE_COLOR, width);
		}
	}

	// Quadrants that are off are red at every zoom.
	const TypedArray<Vector2i> disabled = p_layer->get_disabled_quadrants();
	for (const Variant &quadrant : disabled) {
		if (!quadrants.has_point(quadrant)) {
			continue;
		}
		const Rect2 rect = p_layer->get_quadrant_rect(quadrant);
		p_overlay->draw_set_transform_matrix(p_xform);
		p_overlay->draw_rect(rect, QUADRANT_OFF_FILL_COLOR);
		p_overlay->draw_set_transform_matrix(Transform2D());
		if (readable) {
			Vector<Vector2> corners = _get_corners(p_xform, rect);
			corners.push_back(corners[0]);
			p_overlay->draw_polyline(corners, QUADRANT_OFF_LINE_COLOR, width);
		}
	}
	if (!readable) {
		return;
	}

	const Ref<Font> font = p_overlay->get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = p_overlay->get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const Vector2 margin = Vector2(8, 5) * EDSCALE;
	for (int y = quadrants.position.y; y < quadrants.get_end().y; y++) {
		for (int x = quadrants.position.x; x < quadrants.get_end().x; x++) {
			const Vector2i quadrant = Vector2i(x, y);
			const Rect2 rect = p_layer->get_quadrant_rect(quadrant);
			String text = vformat("(%d, %d)", x, y);
			if (!p_layer->is_quadrant_enabled(quadrant)) {
				text += " " + TTR("off", "Quadrant");
			}
			// Without room for the text, the lines have to do.
			const Vector2 room = p_xform.get_scale().abs() * rect.size - margin * 2;
			const Vector2 size = font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size);
			if (size.x <= room.x && size.y <= room.y) {
				p_overlay->draw_string(font, p_xform.xform(rect.position) + margin + Vector2(0, font->get_ascent(font_size)), text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1));
			}
		}
	}
}

void SpriteLayerEditorPlugin::_draw_selection(Control *p_overlay, const Transform2D &p_xform, SpriteLayer *p_layer) const {
	if (drag_type == DRAG_SELECT) {
		p_overlay->draw_colored_polygon(_get_corners(Transform2D(), p_xform.xform(Rect2(drag_from, mouse_position - drag_from).abs())), SELECTION_FILL_COLOR);
	}

	const Ref<PlacedSprites> sprites = p_layer->get_placed_sprites();
	const Rect2 view = Rect2(Vector2(), p_overlay->get_size());
	for (const int32_t id : _get_selection(sprites)) {
		SpriteLayer::Drawing drawn;
		if (!p_layer->get_drawing(id, drawn)) {
			continue;
		}
		const Rect2 rect = Rect2(drawn.rect.position, drawn.rect.size.abs());
		if (!view.intersects(p_xform.xform(rect))) {
			continue;
		}
		Vector<Vector2> corners = _get_corners(p_xform, rect);
		corners.push_back(corners[0]);
		p_overlay->draw_polyline(corners, SPRITE_FRAME_COLOR, Math::round(2 * EDSCALE));
		_draw_cross(p_overlay, p_xform.xform(sprites->get_sprite_position(id)));
	}

	if (drag_type == DRAG_SELECT) {
		const Vector<Vector2> corners = _get_corners(p_xform, Rect2(drag_from, mouse_position - drag_from).abs());
		for (int i = 0; i < 4; i++) {
			p_overlay->draw_dashed_line(corners[i], corners[(i + 1) % 4], SELECTION_COLOR, Math::round(2 * EDSCALE), 5 * EDSCALE);
		}
	}
}

void SpriteLayerEditorPlugin::forward_canvas_draw_over_viewport(Control *p_overlay) {
	SpriteLayer *layer = _get_layer();
	if (!layer || !layer->is_visible_in_tree() || !dock->is_editable()) {
		return;
	}
	const Transform2D xform = _get_layer_transform(layer);
	if (Math::is_zero_approx(xform.determinant())) {
		return;
	}
	if (dock->is_quadrant_grid_shown()) {
		_draw_quadrant_grid(p_overlay, xform, layer);
	}
	if (dock->get_tool() == SpriteLayerDock::TOOL_PLACE) {
		_draw_snap_grid(p_overlay, xform);
		_draw_chosen_entry(p_overlay, xform, layer);
	} else if (dock->get_tool() == SpriteLayerDock::TOOL_SCATTER) {
		_draw_brush(p_overlay, xform);
	} else if (dock->get_tool() == SpriteLayerDock::TOOL_SELECT) {
		_draw_selection(p_overlay, xform, layer);
	}
}

/////////////////////////////// Plugin ///////////////////////////////////////////

void SpriteLayerEditorPlugin::_notification(int p_what) {
	if (p_what == NOTIFICATION_READY) {
		CanvasItemEditor::get_singleton()->get_viewport_control()->connect(SceneStringName(mouse_exited), callable_mp(this, &SpriteLayerEditorPlugin::_mouse_exited));
	}
}

void SpriteLayerEditorPlugin::edit(Object *p_object) {
	SpriteLayer *layer = Object::cast_to<SpriteLayer>(p_object);
	if (!layer || layer != _get_layer()) {
		_finish_drag();
		_store_state();
		layer_id = layer ? layer->get_instance_id() : ObjectID();
		selected_sprites.clear();
		mouse_inside = false;
		_apply_state();
	}
	dock->edit(layer);
}

bool SpriteLayerEditorPlugin::handles(Object *p_object) const {
	return Object::cast_to<SpriteLayer>(p_object) != nullptr;
}

void SpriteLayerEditorPlugin::make_visible(bool p_visible) {
	if (p_visible) {
		dock->make_visible();
	} else {
		dock->close();
	}
}

SpriteLayerEditorPlugin::SpriteLayerEditorPlugin() {
	ED_SHORTCUT("sprite_layer_editor/select_all_sprites", TTRC("Select All Sprites"), KeyModifierMask::CMD_OR_CTRL | Key::A);
	ED_SHORTCUT("sprite_layer_editor/delete_sprites", TTRC("Delete Sprites"), Key::KEY_DELETE);
	ED_SHORTCUT("sprite_layer_editor/duplicate_sprites", TTRC("Duplicate Sprites"), KeyModifierMask::CMD_OR_CTRL | Key::D);

	random.randomize();

	dock = memnew(SpriteLayerDock);
	dock->set_custom_minimum_size(Size2(0, 200) * EDSCALE);
	dock->hide();

	EditorDockManager::get_singleton()->add_dock(dock);
	dock->close();
}
