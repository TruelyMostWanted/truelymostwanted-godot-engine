/**************************************************************************/
/*  sprite_layer.cpp                                                      */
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

#include "sprite_layer.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"
#include "servers/rendering/rendering_server.h"

/////////////////////////////// Following the lists //////////////////////////////

void SpriteLayer::_connect_sprites() {
	if (placed_sprites.is_valid()) {
		placed_sprites->add_layer(callable_mp(this, &SpriteLayer::_sprites_changed));
	}
}

void SpriteLayer::_disconnect_sprites() {
	if (placed_sprites.is_valid()) {
		placed_sprites->remove_layer(callable_mp(this, &SpriteLayer::_sprites_changed));
	}
}

void SpriteLayer::_sprite_set_changed() {
	update_configuration_warnings();
	_queue_update();
}

void SpriteLayer::_sprites_changed() {
	update_configuration_warnings();
	_follow(); // The list forgets its changes after this call, so they are taken over now.
	_queue_update();
}

void SpriteLayer::_queue_rebuild() {
	rebuild = true;
	_queue_update();
}

void SpriteLayer::_queue_update() {
	if (update_queued || !is_inside_tree()) {
		return;
	}
	update_queued = true;
	callable_mp(this, &SpriteLayer::_update).call_deferred();
}

void SpriteLayer::_update() {
	update_queued = false;
	if (!is_inside_tree()) {
		return;
	}
	_follow();

	// The rows of a hidden layer are kept in order, but only filled when it is shown.
	const bool shown = is_visible_in_tree();
	for (const int32_t number : dirty_rows) {
		Row &row = rows[number];
		row.dirty = false;
		_sort_row(number, row);
		if (shown) {
			_fill_row(number, row);
		} else {
			row.undrawn = true;
			has_undrawn_rows = true;
		}
		if (row.sprites.is_empty()) {
			_free_row(row);
			rows.erase(number);
		}
	}
	dirty_rows.clear();
	if (shown && has_undrawn_rows) {
		has_undrawn_rows = false;
		for (KeyValue<int32_t, Row> &kv : rows) {
			if (kv.value.undrawn) {
				_fill_row(kv.key, kv.value);
			}
		}
	}
	if (draw_order_changed) {
		_update_draw_order();
	}
}

void SpriteLayer::_follow() {
	const uint64_t set_version = sprite_set.is_valid() ? sprite_set->get_version() : 0;
	const uint64_t sprites_version = placed_sprites.is_valid() ? placed_sprites->get_version() : 0;
	if (rebuild) {
		_place_all();
	} else if (!is_inside_tree() && (set_version != seen_set_version || sprites_version != seen_sprites_version)) {
		_place_all(); // The list tells its changes only to layers in the tree.
	} else {
		_follow_set();
		_follow_sprites();
	}
}

void SpriteLayer::_follow_set() {
	if (sprite_set.is_null() || sprite_set->get_version() == seen_set_version) {
		return;
	}
	HashSet<int32_t> changed;
	for (const int32_t id : sprite_set->get_entries_changed_since(seen_set_version)) {
		changed.insert(id);
	}
	seen_set_version = sprite_set->get_version();
	looks.clear();
	if (rebuild || placed_sprites.is_null()) {
		return;
	}
	for (const PlacedSprites::Sprite &sprite : placed_sprites->get_sprites()) {
		if (changed.has(sprite.entry)) {
			_track_animation(sprite, _find_look(sprite.entry));
			_place(sprite);
		}
	}
}

void SpriteLayer::_follow_sprites() {
	if (placed_sprites.is_null() || placed_sprites->get_version() == seen_sprites_version) {
		return;
	}
	if (placed_sprites->are_all_changed()) {
		_place_all();
		return;
	}
	seen_sprites_version = placed_sprites->get_version();
	for (const int32_t id : placed_sprites->get_changed_sprites()) {
		const PlacedSprites::Sprite *sprite = placed_sprites->find_sprite(id);
		if (!sprite) {
			_untrack_animation(id);
			_take_out(id);
			continue;
		}
		if (sprite->changes != PlacedSprites::CHANGE_MOVED) {
			_track_animation(*sprite, _find_look(sprite->entry));
		}
		_place(*sprite);
	}
}

/////////////////////////////// Rows /////////////////////////////////////////////

void SpriteLayer::_clear_rows() {
	for (KeyValue<int32_t, Row> &kv : rows) {
		_free_row(kv.value);
	}
	rows.clear();
	sprite_rows.clear();
	dirty_rows.clear();
	animated_sprites.clear();
	animated_slots.clear();
	has_undrawn_rows = false;
}

void SpriteLayer::_place_all() {
	_clear_rows();
	looks.clear();
	rebuild = false;
	seen_set_version = sprite_set.is_valid() ? sprite_set->get_version() : 0;
	seen_sprites_version = placed_sprites.is_valid() ? placed_sprites->get_version() : 0;
	if (sprite_set.is_null() || placed_sprites.is_null()) {
		return;
	}
	sprite_rows.reserve(placed_sprites->get_sprite_count());
	for (const PlacedSprites::Sprite &sprite : placed_sprites->get_sprites()) {
		_track_animation(sprite, _find_look(sprite.entry));
		_place(sprite);
	}
}

void SpriteLayer::_place(const PlacedSprites::Sprite &p_sprite) {
	const Look *look = _find_look(p_sprite.entry);
	if (!look) {
		_take_out(p_sprite.id); // It stays in the list and comes back with its entry.
		return;
	}

	int32_t row = 0; // Without sorting, all sprites are in one row.
	if (is_y_sort_enabled()) {
		constexpr real_t LIMIT = 1 << 30;
		row = (int32_t)CLAMP(Math::floor(_get_sort_y(p_sprite, *look)), -LIMIT, LIMIT);
	}
	int32_t *old_row = sprite_rows.getptr(p_sprite.id);
	if (!old_row) {
		sprite_rows.insert(p_sprite.id, row);
	} else if (*old_row != row) {
		_set_row_dirty(*old_row);
		*old_row = row;
	} else {
		_set_row_dirty(row);
		return;
	}
	_set_row_dirty(row);
	rows[row].sprites.push_back(p_sprite.id);
}

void SpriteLayer::_take_out(int32_t p_sprite) {
	const HashMap<int32_t, int32_t>::Iterator E = sprite_rows.find(p_sprite);
	if (E) {
		_set_row_dirty(E->value);
		sprite_rows.remove(E);
	}
}

void SpriteLayer::_set_row_dirty(int32_t p_row) {
	Row &row = rows[p_row];
	if (!row.dirty) {
		row.dirty = true;
		dirty_rows.push_back(p_row);
	}
}

void SpriteLayer::_sort_row(int32_t p_row, Row &r_row) {
	row_sprites.clear();
	for (const int32_t id : r_row.sprites) {
		const int32_t *current_row = sprite_rows.getptr(id);
		if (!current_row || *current_row != p_row) {
			continue; // It left.
		}
		RowSprite row_sprite;
		row_sprite.id = id;
		row_sprite.sprite = placed_sprites->find_sprite(id);
		ERR_CONTINUE(!row_sprite.sprite);
		if (is_y_sort_enabled()) {
			row_sprite.y = _get_sort_y(*row_sprite.sprite, *_find_look(row_sprite.sprite->entry));
		}
		row_sprites.push_back(row_sprite);
	}
	row_sprites.sort();

	r_row.sprites.clear();
	for (const RowSprite &row_sprite : row_sprites) {
		// Twice if it left the row and came back in the same frame.
		if (r_row.sprites.is_empty() || r_row.sprites[r_row.sprites.size() - 1] != row_sprite.id) {
			r_row.sprites.push_back(row_sprite.id);
		}
	}
}

void SpriteLayer::_fill_row(int32_t p_row, Row &r_row) {
	r_row.undrawn = false;
	filled_rows++;

	RenderingServer *rs = RenderingServer::get_singleton();
	const Vector2 row_position(0, p_row);
	uint32_t used_items = 0;
	RID item;
	Ref<Material> item_material;
	for (const int32_t id : r_row.sprites) {
		const PlacedSprites::Sprite &sprite = *placed_sprites->find_sprite(id);
		const Look &look = *_find_look(sprite.entry);
		Drawing drawn;
		if (!_get_drawing(sprite, look, drawn)) {
			continue;
		}
		if (used_items == 0 || item_material != look.material) {
			item_material = look.material;
			if (used_items < r_row.canvas_items.size()) {
				item = r_row.canvas_items[used_items];
				rs->canvas_item_clear(item);
			} else {
				item = rs->canvas_item_create();
				rs->canvas_item_set_parent(item, get_canvas_item());
				rs->canvas_item_set_transform(item, Transform2D(0, row_position));
				_apply_item_settings(item);
				rs->canvas_item_reset_physics_interpolation(item);
				r_row.canvas_items.push_back(item);
				r_row.first_draw_index = INT64_MAX;
				draw_order_changed = true;
			}
			rs->canvas_item_set_material(item, item_material.is_valid() ? item_material->get_rid() : RID());
			rs->canvas_item_set_use_parent_material(item, item_material.is_null());
			used_items++;
		}
		drawn.rect.position -= row_position;
		drawn.texture->draw_rect(item, drawn.rect, false, Color::hex(sprite.modulate));
	}

	for (uint32_t i = used_items; i < r_row.canvas_items.size(); i++) {
		rs->free_rid(r_row.canvas_items[i]);
	}
	r_row.canvas_items.resize(used_items);
}

void SpriteLayer::_free_row(Row &r_row) {
	for (const RID &item : r_row.canvas_items) {
		RenderingServer::get_singleton()->free_rid(item);
	}
	r_row.canvas_items.clear();
}

void SpriteLayer::_update_draw_order() {
	// The renderer sorts by Y, but falls back to this order inside a row and where two rows are too close for a float.
	draw_order_changed = false;
	int64_t index = INT32_MIN; // Always behind the child nodes.
	for (const int32_t number : get_row_numbers()) {
		Row &row = rows[number];
		if (row.first_draw_index != index) {
			row.first_draw_index = index;
			for (uint32_t i = 0; i < row.canvas_items.size(); i++) {
				RenderingServer::get_singleton()->canvas_item_set_draw_index(row.canvas_items[i], (int)(index + i));
			}
		}
		index += row.canvas_items.size();
	}
}

/////////////////////////////// Animations ///////////////////////////////////////

double SpriteLayer::_get_played_time(const PlacedSprites::Sprite &p_sprite) const {
	// A sprite that stands still has no beginning, so it stores how much it has already played.
	return p_sprite.animation_speed == 0 ? p_sprite.start_time : (animation_time - p_sprite.start_time) * p_sprite.animation_speed;
}

void SpriteLayer::_track_animation(const PlacedSprites::Sprite &p_sprite, const Look *p_look) {
	if (!p_look || !p_look->animated) {
		_untrack_animation(p_sprite.id);
		return;
	}
	uint32_t slot = animated_sprites.size();
	const uint32_t *old_slot = animated_slots.getptr(p_sprite.id);
	if (old_slot) {
		slot = *old_slot;
	} else {
		AnimatedSprite animated;
		animated.id = p_sprite.id;
		animated_sprites.push_back(animated);
		animated_slots.insert(p_sprite.id, slot);
	}
	_update_frame(animated_sprites[slot], p_sprite, *p_look);
}

void SpriteLayer::_untrack_animation(int32_t p_sprite) {
	const HashMap<int32_t, uint32_t>::Iterator E = animated_slots.find(p_sprite);
	if (!E) {
		return;
	}
	const uint32_t slot = E->value;
	animated_slots.remove(E);
	animated_sprites.remove_at_unordered(slot);
	if (slot < animated_sprites.size()) {
		animated_slots[animated_sprites[slot].id] = slot;
	}
}

// Finds the frame for the current time, true if it is another one than before. The same rules as in AnimatedSprite2D: a
// frame lasts its duration divided by the speed, and in ping-pong the first and the last frame are shown once per turn.
bool SpriteLayer::_update_frame(AnimatedSprite &r_animated, const PlacedSprites::Sprite &p_sprite, const Look &p_look) const {
	const int32_t old_frame = r_animated.frame;
	r_animated.frame = 0;
	r_animated.next_time = Math::INF;
	r_animated.over = false;

	const SpriteFrames &frames = **p_look.entry->get_sprite_frames();
	const StringName animation = p_look.entry->resolve_animation(placed_sprites->get_animation_name(p_sprite.animation));
	if (!frames.has_animation(animation)) {
		return old_frame != 0;
	}
	const int count = frames.get_frame_count(animation);
	const double fps = frames.get_animation_speed(animation);
	if (count == 0 || fps <= 0) {
		return old_frame != 0;
	}

	double length = 0; // Of one turn, as a sum of frame durations.
	for (int i = 0; i < count; i++) {
		length += frames.get_frame_duration(animation, i);
	}
	const double forward_length = length;
	const double played = _get_played_time(p_sprite) * fps;
	const SpriteFrames::LoopMode loop_mode = frames.get_animation_loop_mode(animation);
	double turn_start = 0;
	if (loop_mode == SpriteFrames::LOOP_NONE) {
		// Two ways to calculate the same moment differ in the last digits, and the end must not come twice.
		constexpr double TOLERANCE = 1e-6;
		if (played >= length - TOLERANCE) {
			r_animated.frame = count - 1;
			r_animated.over = true;
			return old_frame != r_animated.frame;
		}
	} else {
		if (count == 1) {
			return old_frame != 0;
		}
		if (loop_mode == SpriteFrames::LOOP_PINGPONG) {
			length += length - frames.get_frame_duration(animation, 0) - frames.get_frame_duration(animation, count - 1);
		}
		// Before its start, a sprite waits on the first frame.
		turn_start = MAX(0.0, Math::floor(played / length)) * length;
	}

	const double in_turn = played - turn_start;
	double frame_end = 0;
	if (in_turn < forward_length) {
		for (int i = 0; i < count; i++) {
			frame_end += frames.get_frame_duration(animation, i);
			r_animated.frame = i;
			if (in_turn < frame_end) {
				break;
			}
		}
	} else {
		frame_end = forward_length;
		for (int i = count - 2; i > 0; i--) {
			frame_end += frames.get_frame_duration(animation, i);
			r_animated.frame = i;
			if (in_turn < frame_end) {
				break;
			}
		}
	}
	if (p_sprite.animation_speed > 0) {
		r_animated.next_time = p_sprite.start_time + (turn_start + frame_end) / fps / p_sprite.animation_speed;
	}
	return old_frame != r_animated.frame;
}

void SpriteLayer::_advance_animations(double p_delta) {
	_follow();
	animation_time += p_delta;
	if (animated_sprites.is_empty()) {
		return;
	}

	LocalVector<int32_t> finished;
	const bool shown = is_visible_in_tree();
	for (AnimatedSprite &animated : animated_sprites) {
		if (animation_time < animated.next_time) {
			continue;
		}
		const PlacedSprites::Sprite &sprite = *placed_sprites->find_sprite(animated.id);
		if (_update_frame(animated, sprite, *_find_look(sprite.entry))) {
			const int32_t *row = sprite_rows.getptr(animated.id);
			if (row && shown) {
				_set_row_dirty(*row);
			} else if (row) {
				rows[*row].undrawn = true;
				has_undrawn_rows = true;
			}
		}
		if (animated.over) {
			finished.push_back(animated.id);
		}
	}
	if (!dirty_rows.is_empty()) {
		_queue_update();
	}

	// Last, because the game may change everything in reply.
	for (const int32_t id : finished) {
		if (placed_sprites.is_valid() && placed_sprites->has_sprite(id)) {
			emit_signal(SceneStringName(animation_finished), id);
		}
	}
}

void SpriteLayer::set_animation_time(double p_value) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_value), vformat("The animation time of a SpriteLayer must be finite, but it is %f.", p_value));
	if (animation_time == p_value) {
		return;
	}
	_follow();
	animation_time = p_value;
	for (AnimatedSprite &animated : animated_sprites) {
		const PlacedSprites::Sprite &sprite = *placed_sprites->find_sprite(animated.id);
		if (_update_frame(animated, sprite, *_find_look(sprite.entry))) {
			const int32_t *row = sprite_rows.getptr(animated.id);
			if (row) {
				_set_row_dirty(*row);
			}
		}
	}
	_queue_update();
}

void SpriteLayer::play_sprite(int p_sprite, const StringName &p_animation) {
	const PlacedSprites::Sprite *sprite = placed_sprites.is_valid() ? placed_sprites->find_sprite(p_sprite) : nullptr;
	ERR_FAIL_NULL_MSG(sprite, vformat("There is no sprite %d.", p_sprite));
	const Ref<SpriteSetEntry> entry = sprite_set.is_valid() ? sprite_set->get_entry(sprite->entry) : Ref<SpriteSetEntry>();
	ERR_FAIL_COND_MSG(entry.is_null() || entry->get_sprite_frames().is_null() || !entry->get_sprite_frames()->has_animation(p_animation), vformat("The entry %d of sprite %d has no animation \"%s\".", sprite->entry, p_sprite, p_animation));
	placed_sprites->set_sprite_animation(p_sprite, p_animation, sprite->animation_speed == 0 ? 0.0 : animation_time);
}

void SpriteLayer::set_sprite_animation_speed(int p_sprite, double p_speed) {
	const PlacedSprites::Sprite *sprite = placed_sprites.is_valid() ? placed_sprites->find_sprite(p_sprite) : nullptr;
	ERR_FAIL_NULL_MSG(sprite, vformat("There is no sprite %d.", p_sprite));
	const float speed = p_speed;
	ERR_FAIL_COND_MSG(!Math::is_finite(speed) || speed < 0, vformat("The animation speed of a sprite must be finite and not negative, but it is %f.", p_speed));
	if (sprite->animation_speed == speed) {
		return;
	}
	const double played = _get_played_time(*sprite);
	placed_sprites->set_sprite_animation_speed(p_sprite, speed, speed == 0 ? played : animation_time - played / speed);
}

/////////////////////////////// One sprite ///////////////////////////////////////

const SpriteLayer::Look *SpriteLayer::_find_look(int32_t p_entry) {
	const Look *found = looks.getptr(p_entry);
	if (found) {
		return found;
	}
	if (sprite_set.is_null()) {
		return nullptr;
	}
	Look look;
	look.entry = sprite_set->get_entry(p_entry);
	if (look.entry.is_null()) {
		return nullptr;
	}
	look.material = look.entry->get_material();
	look.y_sort_origin = look.entry->get_y_sort_origin();
	look.animated = look.entry->get_sprite_frames().is_valid();
	if (!look.animated) {
		look.texture = look.entry->get_texture();
		look.texture_rect = look.entry->get_texture_rect(look.texture);
	}
	return &looks.insert(p_entry, look)->value;
}

Vector2 SpriteLayer::_get_drawn_position(const PlacedSprites::Sprite &p_sprite) const {
	// The renderer snaps only whole canvas items, and here one item holds many sprites. Same rounding as there.
	if (is_inside_tree() && get_viewport()->is_snap_2d_transforms_to_pixel_enabled()) {
		return (p_sprite.position + Vector2(0.5, 0.5)).floor();
	}
	return p_sprite.position;
}

real_t SpriteLayer::_get_sort_y(const PlacedSprites::Sprite &p_sprite, const Look &p_look) const {
	return _get_drawn_position(p_sprite).y + p_look.y_sort_origin;
}

bool SpriteLayer::_get_drawing(const PlacedSprites::Sprite &p_sprite, const Look &p_look, Drawing &r_drawing) const {
	if (p_look.animated) {
		const uint32_t *slot = animated_slots.getptr(p_sprite.id);
		const Ref<SpriteFrames> frames = p_look.entry->get_sprite_frames();
		const StringName animation = p_look.entry->resolve_animation(placed_sprites->get_animation_name(p_sprite.animation));
		if (!slot || !frames->has_animation(animation)) {
			return false;
		}
		r_drawing.texture = frames->get_frame_texture(animation, animated_sprites[*slot].frame);
		r_drawing.rect = p_look.entry->get_texture_rect(r_drawing.texture);
	} else {
		r_drawing.texture = p_look.texture;
		r_drawing.rect = p_look.texture_rect;
	}
	if (r_drawing.texture.is_null()) {
		return false;
	}

	// A flip mirrors the image around the feet. The renderer turns the image for a negative size and leaves the position.
	Rect2 &rect = r_drawing.rect;
	if (p_sprite.flags & PlacedSprites::FLAG_FLIP_H) {
		rect.position.x = -rect.position.x - rect.size.x;
		rect.size.x = -rect.size.x;
	}
	if (p_sprite.flags & PlacedSprites::FLAG_FLIP_V) {
		rect.position.y = -rect.position.y - rect.size.y;
		rect.size.y = -rect.size.y;
	}
	rect.position += _get_drawn_position(p_sprite);
	return true;
}

/////////////////////////////// Settings of the canvas items /////////////////////

void SpriteLayer::_apply_item_settings(RID p_canvas_item) const {
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->canvas_item_set_light_mask(p_canvas_item, get_light_mask());
	rs->canvas_item_set_self_modulate(p_canvas_item, get_self_modulate());
	rs->canvas_item_set_default_texture_filter(p_canvas_item, RSE::CanvasItemTextureFilter(get_texture_filter_in_tree()));
	rs->canvas_item_set_default_texture_repeat(p_canvas_item, RSE::CanvasItemTextureRepeat(get_texture_repeat_in_tree()));
	rs->canvas_item_set_interpolated(p_canvas_item, is_physics_interpolated());
}

void SpriteLayer::_apply_item_settings_to_all() const {
	for (const KeyValue<int32_t, Row> &kv : rows) {
		for (const RID &item : kv.value.canvas_items) {
			_apply_item_settings(item);
		}
	}
}

void SpriteLayer::_physics_interpolated_changed() {
	Node2D::_physics_interpolated_changed();
	_apply_item_settings_to_all();
}

void SpriteLayer::_update_self_texture_filter(RSE::CanvasItemTextureFilter p_texture_filter) {
	Node2D::_update_self_texture_filter(p_texture_filter);
	_apply_item_settings_to_all();
}

void SpriteLayer::_update_self_texture_repeat(RSE::CanvasItemTextureRepeat p_texture_repeat) {
	Node2D::_update_self_texture_repeat(p_texture_repeat);
	_apply_item_settings_to_all();
}

void SpriteLayer::set_self_modulate(const Color &p_self_modulate) {
	Node2D::set_self_modulate(p_self_modulate);
	_apply_item_settings_to_all();
}

void SpriteLayer::set_light_mask(int p_light_mask) {
	Node2D::set_light_mask(p_light_mask);
	_apply_item_settings_to_all();
}

/////////////////////////////// Node /////////////////////////////////////////////

void SpriteLayer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			_connect_sprites();
			_queue_rebuild();
			animation_time = 0.0;
			set_process_internal(true);
			parent_sorts = _is_sorted_with_parent();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			_disconnect_sprites();
			_clear_rows();
			rebuild = true;
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			_queue_update();
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
#ifdef TOOLS_ENABLED
			// The parent tells nobody that its Y-sorting was switched, so the warning looks for itself.
			if (is_part_of_edited_scene() && parent_sorts != _is_sorted_with_parent()) {
				parent_sorts = !parent_sorts;
				update_configuration_warnings();
			}
#endif // TOOLS_ENABLED
			_advance_animations(get_process_delta_time());
		} break;
	}
}

void SpriteLayer::set_sprite_set(const Ref<SpriteSet> &p_value) {
	if (sprite_set == p_value) {
		return;
	}
	const Callable callable = callable_mp(this, &SpriteLayer::_sprite_set_changed);
	if (sprite_set.is_valid()) {
		sprite_set->disconnect_changed(callable);
	}
	sprite_set = p_value;
	looks.clear();
	if (sprite_set.is_valid()) {
		sprite_set->connect_changed(callable);
	}
	_queue_rebuild();
	update_configuration_warnings();
}

void SpriteLayer::set_placed_sprites(const Ref<PlacedSprites> &p_value) {
	if (placed_sprites == p_value) {
		return;
	}
	if (is_inside_tree()) {
		_disconnect_sprites();
	}
	placed_sprites = p_value;
	if (is_inside_tree()) {
		_connect_sprites();
	}
	_queue_rebuild();
	update_configuration_warnings();
}

void SpriteLayer::set_y_sort_enabled(bool p_value) {
	if (is_y_sort_enabled() == p_value) {
		return;
	}
	Node2D::set_y_sort_enabled(p_value);
	_queue_rebuild();
	update_configuration_warnings();
}

bool SpriteLayer::_is_sorted_with_parent() const {
	const CanvasItem *parent = get_parent_item();
	return !parent || !is_y_sort_enabled() || parent->is_y_sort_enabled();
}

PackedStringArray SpriteLayer::get_configuration_warnings() const {
	PackedStringArray warnings = Node2D::get_configuration_warnings();

	if (sprite_set.is_null()) {
		warnings.push_back(RTR("This layer has no SpriteSet. Create or load one in the Inspector, field Sprite Set."));
	} else if (placed_sprites.is_valid()) {
		HashMap<int32_t, int> counts;
		for (const PlacedSprites::Sprite &sprite : placed_sprites->get_sprites()) {
			if (!sprite_set->has_entry(sprite.entry)) {
				counts[sprite.entry]++;
			}
		}
		LocalVector<int32_t> missing;
		for (const KeyValue<int32_t, int> &kv : counts) {
			missing.push_back(kv.key);
		}
		missing.sort();
		for (const int32_t entry : missing) {
			if (counts[entry] == 1) {
				warnings.push_back(vformat(RTR("1 sprite uses entry %d, which the SpriteSet does not have. It is not drawn."), entry));
			} else {
				warnings.push_back(vformat(RTR("%d sprites use entry %d, which the SpriteSet does not have. They are not drawn."), counts[entry], entry));
			}
		}
	}

	if (is_inside_tree() && !_is_sorted_with_parent()) {
		const String parent_name = get_parent()->get_name();
		warnings.push_back(vformat(RTR("The parent %s does not sort by Y, so these sprites are not sorted with other nodes. Turn on Y Sort Enabled in %s."), parent_name, parent_name));
	}
	return warnings;
}

LocalVector<int32_t> SpriteLayer::get_row_numbers() const {
	LocalVector<int32_t> numbers;
	numbers.reserve(rows.size());
	for (const KeyValue<int32_t, Row> &kv : rows) {
		numbers.push_back(kv.key);
	}
	numbers.sort();
	return numbers;
}

LocalVector<int32_t> SpriteLayer::get_row_sprites(int32_t p_row) const {
	const Row *row = rows.getptr(p_row);
	return row ? LocalVector<int32_t>(row->sprites) : LocalVector<int32_t>();
}

int SpriteLayer::get_row_canvas_item_count(int32_t p_row) const {
	const Row *row = rows.getptr(p_row);
	return row ? row->canvas_items.size() : 0;
}

bool SpriteLayer::get_drawing(int p_sprite, Drawing &r_drawing) {
	const PlacedSprites::Sprite *sprite = placed_sprites.is_valid() ? placed_sprites->find_sprite(p_sprite) : nullptr;
	if (!sprite) {
		return false;
	}
	_follow();
	const Look *look = _find_look(sprite->entry);
	return look && _get_drawing(*sprite, *look, r_drawing);
}

int SpriteLayer::get_sprite_frame(int p_sprite) {
	_follow();
	const uint32_t *slot = animated_slots.getptr(p_sprite);
	return slot ? animated_sprites[*slot].frame : -1;
}

void SpriteLayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_sprite_set", "value"), &SpriteLayer::set_sprite_set);
	ClassDB::bind_method(D_METHOD("get_sprite_set"), &SpriteLayer::get_sprite_set);
	ClassDB::bind_method(D_METHOD("set_placed_sprites", "value"), &SpriteLayer::set_placed_sprites);
	ClassDB::bind_method(D_METHOD("get_placed_sprites"), &SpriteLayer::get_placed_sprites);
	ClassDB::bind_method(D_METHOD("set_animation_time", "value"), &SpriteLayer::set_animation_time);
	ClassDB::bind_method(D_METHOD("get_animation_time"), &SpriteLayer::get_animation_time);
	ClassDB::bind_method(D_METHOD("play_sprite", "sprite", "animation"), &SpriteLayer::play_sprite);
	ClassDB::bind_method(D_METHOD("set_sprite_animation_speed", "sprite", "speed"), &SpriteLayer::set_sprite_animation_speed);

	ADD_SIGNAL(MethodInfo("animation_finished", PropertyInfo(Variant::INT, "sprite")));

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sprite_set", PROPERTY_HINT_RESOURCE_TYPE, SpriteSet::get_class_static()), "set_sprite_set", "get_sprite_set");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "placed_sprites", PROPERTY_HINT_RESOURCE_TYPE, PlacedSprites::get_class_static()), "set_placed_sprites", "get_placed_sprites");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "animation_time", PROPERTY_HINT_NONE, "suffix:s", PROPERTY_USAGE_NONE), "set_animation_time", "get_animation_time");
	ADD_PROPERTY_DEFAULT("y_sort_enabled", true);
}

SpriteLayer::SpriteLayer() {
	placed_sprites.instantiate(); // A list of its own.
	Node2D::set_y_sort_enabled(true);
}
