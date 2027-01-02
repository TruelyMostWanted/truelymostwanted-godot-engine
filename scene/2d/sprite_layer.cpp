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
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"
#include "servers/rendering/rendering_server.h"

// Far outside of what a float can place exactly, all is one row or quadrant.
static int32_t floor_to_int(real_t p_value) {
	constexpr real_t LIMIT = 1 << 30;
	return (int32_t)CLAMP(Math::floor(p_value), -LIMIT, LIMIT);
}

// A larger block of quadrants is kept as a block. An array of that many is already 24 MB.
static constexpr int64_t MAX_SINGLE_QUADRANTS = 1024 * 1024;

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
	if (shown && has_undrawn_rows) {
		has_undrawn_rows = false;
		for (KeyValue<int32_t, Row> &kv : rows) {
			if (kv.value.undrawn) {
				_set_row_dirty(kv.value);
			}
		}
	}
	// A list of its own: a texture with a script may change sprites and ask this layer while it is drawn. The rows of these
	// changes go into `dirty_rows`, for the next call.
	SWAP(drawn_rows, dirty_rows);
	// First the rows without a sprite, so the rows that are filled after them can take over their canvas items. In a thin
	// crowd that walks, nearly every sprite leaves a row empty and begins a new one.
	for (Row *&row : drawn_rows) {
		row->dirty = false; // Before the first row is drawn, so a change meanwhile makes any of them dirty again.
		if (row->sprite_count > 0) {
			continue;
		}
		if (shown) {
			filled_rows++;
		}
		for (const RID &item : row->canvas_items) {
			spare_items.push_back(item);
		}
		const int32_t number = row->number;
		rows.erase(number);
		row = nullptr;
	}
	for (uint32_t i = 0; i < drawn_rows.size() && !rebuild; i++) { // Ends early if such a texture makes all rows old.
		Row *row = drawn_rows[i];
		if (!row) {
			continue;
		}
		_sort_row(*row);
		if (shown) {
			_fill_row(*row);
		} else {
			row->undrawn = true;
			has_undrawn_rows = true;
		}
	}
	drawn_rows.clear();
	_shrink_lists();
	for (const RID &item : spare_items) {
		RenderingServer::get_singleton()->free_rid(item);
	}
	spare_items.clear();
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
	image_reach = -1;
	if (rebuild || placed_sprites.is_null()) {
		return;
	}
	for (const PlacedSprites::Sprites::ConstItem item : placed_sprites->get_sprites()) {
		if (changed.has(item.value.entry)) {
			_track_animation(item.sprite, item.value, _find_look(item.value.entry));
			_place(item.sprite, item.value);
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
			_take_out(id); // First, or its row would go into `sprite_rows` for a moment.
			_untrack_animation(id);
			continue;
		}
		if (sprite->changes != PlacedSprites::CHANGE_MOVED) {
			_track_animation(id, *sprite, _find_look(sprite->entry));
		}
		_place(id, *sprite);
	}
}

/////////////////////////////// Rows /////////////////////////////////////////////

void SpriteLayer::_clear_rows() {
	for (KeyValue<int32_t, Row> &kv : rows) {
		_free_row(kv.value);
	}
	rows.clear();
	sprite_rows.clear();
	animations.clear();
	dirty_rows.clear();
	drawn_rows.clear();
	has_undrawn_rows = false;
}

void SpriteLayer::_place_all() {
	_clear_rows();
	looks.clear();
	image_reach = -1;
	rebuild = false;
	seen_set_version = sprite_set.is_valid() ? sprite_set->get_version() : 0;
	seen_sprites_version = placed_sprites.is_valid() ? placed_sprites->get_version() : 0;
	if (sprite_set.is_null() || placed_sprites.is_null()) {
		return;
	}
	for (const PlacedSprites::Sprites::ConstItem item : placed_sprites->get_sprites()) {
		_track_animation(item.sprite, item.value, _find_look(item.value.entry));
		_place(item.sprite, item.value);
	}
}

void SpriteLayer::_place(int32_t p_id, const PlacedSprites::Sprite &p_sprite) {
	const Look *look = _find_look(p_sprite.entry);
	if (!look || _is_quadrant_off(_get_quadrant_at(p_sprite.position))) {
		_take_out(p_id); // It stays in the list and comes back with its entry or its quadrant.
		return;
	}

	// Without sorting, all sprites are in one row.
	const int32_t number = is_y_sort_enabled() ? floor_to_int(_get_sort_y(p_sprite, *look)) : 0;
	const int32_t old_number = _get_row(p_id);
	if (old_number != NO_ROW) {
		Row &old_row = rows[old_number];
		_set_row_dirty(old_row);
		if (old_number == number) {
			return;
		}
		old_row.sprite_count--;
	}
	Row &row = rows[number];
	row.number = number;
	row.sprite_count++;
	row.sprites.push_back(p_id);
	_set_row_dirty(row);
	_set_row(p_id, number);
}

void SpriteLayer::_take_out(int32_t p_sprite) {
	const int32_t number = _get_row(p_sprite);
	if (number != NO_ROW) {
		Row &row = rows[number]; // A row with a sprite is never erased.
		_set_row_dirty(row);
		row.sprite_count--;
		_set_row(p_sprite, NO_ROW);
	}
}

int32_t SpriteLayer::_get_row(int32_t p_sprite) const {
	const int32_t *row = sprite_rows.find(p_sprite);
	if (row) {
		return *row;
	}
	const Animation *animation = animations.find(p_sprite);
	return animation ? animation->row : NO_ROW;
}

void SpriteLayer::_set_row(int32_t p_sprite, int32_t p_row) {
	Animation *animation = animations.find(p_sprite);
	if (animation) {
		animation->row = p_row;
	} else if (p_row == NO_ROW) {
		sprite_rows.remove(p_sprite);
	} else {
		sprite_rows.add(p_sprite) = p_row;
	}
}

void SpriteLayer::_set_row_dirty(Row &r_row) {
	if (!r_row.dirty) {
		r_row.dirty = true;
		dirty_rows.push_back(&r_row);
	}
}

void SpriteLayer::_sort_row(Row &r_row) {
	row_sprites.clear();
	bool sorted = true; // Often still, for example when only frames of animations changed.
	for (const int32_t id : r_row.sprites) {
		if (_get_row(id) != r_row.number) {
			continue; // It left.
		}
		RowSprite row_sprite;
		row_sprite.id = id;
		row_sprite.sprite = placed_sprites->find_sprite(id);
		ERR_CONTINUE(!row_sprite.sprite);
		row_sprite.look = _find_look(row_sprite.sprite->entry);
		if (is_y_sort_enabled()) {
			row_sprite.y = _get_sort_y(*row_sprite.sprite, *row_sprite.look);
		}
		sorted = sorted && (row_sprites.is_empty() || !(row_sprite < row_sprites[row_sprites.size() - 1]));
		row_sprites.push_back(row_sprite);
	}
	if (!sorted) {
		row_sprites.sort();
	}

	r_row.sprites.clear();
	uint32_t count = 0;
	for (const RowSprite &row_sprite : row_sprites) {
		// Twice if it left the row and came back in the same frame.
		if (count == 0 || row_sprites[count - 1].id != row_sprite.id) {
			r_row.sprites.push_back(row_sprite.id);
			row_sprites[count] = row_sprite;
			count++;
		}
	}
	row_sprites.resize(count);
}

void SpriteLayer::_fill_row(Row &r_row) {
	r_row.undrawn = false;
	filled_rows++;

	RenderingServer *rs = RenderingServer::get_singleton();
	const Vector2 row_position(0, r_row.number);
	uint32_t used_items = 0;
	RID item;
	Ref<Material> item_material;
	const uint64_t sprites_version = placed_sprites->get_version();
	const uint64_t set_version = sprite_set->get_version();
	for (RowSprite &row_sprite : row_sprites) {
		// A texture with a script of its own may change the lists while it draws.
		if (unlikely(placed_sprites->get_version() != sprites_version || sprite_set->get_version() != set_version)) {
			row_sprite.sprite = placed_sprites->find_sprite(row_sprite.id);
			row_sprite.look = row_sprite.sprite ? _find_look(row_sprite.sprite->entry) : nullptr;
			if (!row_sprite.look) {
				continue;
			}
		}
		const PlacedSprites::Sprite &sprite = *row_sprite.sprite;
		const Look &look = *row_sprite.look;
		Drawing drawn;
		if (!_get_drawing(row_sprite.id, sprite, look, drawn)) {
			continue;
		}
		if (used_items == 0 || item_material != look.material) {
			item_material = look.material;
			if (used_items < r_row.canvas_items.size()) {
				item = r_row.canvas_items[used_items];
				rs->canvas_item_clear(item);
			} else {
				if (spare_items.is_empty()) {
					item = rs->canvas_item_create();
					rs->canvas_item_set_parent(item, get_canvas_item());
					_apply_item_settings(item);
				} else {
					item = spare_items[spare_items.size() - 1]; // Parent and settings are the same for all rows.
					spare_items.resize(spare_items.size() - 1);
					rs->canvas_item_clear(item);
				}
				rs->canvas_item_set_transform(item, Transform2D(0, row_position));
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
		if (unlikely(rebuild || drawn_rows.is_empty())) {
			return; // Such a texture changed everything, so this row is old or already freed.
		}
	}

	for (uint32_t i = used_items; i < r_row.canvas_items.size(); i++) {
		spare_items.push_back(r_row.canvas_items[i]);
	}
	r_row.canvas_items.resize(used_items);
}

void SpriteLayer::_free_row(Row &r_row) {
	for (const RID &item : r_row.canvas_items) {
		if (drawn_rows.is_empty()) {
			RenderingServer::get_singleton()->free_rid(item);
		} else {
			spare_items.push_back(item); // A texture with a script may still draw on it. _update() frees it.
		}
	}
	r_row.canvas_items.clear();
}

// Lists keep their largest size, because the rows of a crowd fill and empty all the time. Only when three quarters of many
// sprites are gone, their memory is given back.
void SpriteLayer::_shrink_lists() {
	const uint32_t count = sprite_rows.size() + animations.size();
	if (count >= most_sprites) {
		most_sprites = count;
		return;
	}
	if (most_sprites < 1024 || count > most_sprites / 4) {
		return;
	}
	most_sprites = count;
	for (KeyValue<int32_t, Row> &kv : rows) {
		kv.value.sprites = LocalVector<int32_t>(kv.value.sprites);
	}
	drawn_rows.reset();
	row_sprites.reset();
	found_sprites.reset();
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

void SpriteLayer::_track_animation(int32_t p_id, const PlacedSprites::Sprite &p_sprite, const Look *p_look) {
	if (!p_look || !p_look->animated) {
		_untrack_animation(p_id);
		return;
	}
	Animation *animation = animations.find(p_id);
	if (!animation) {
		const int32_t row = _get_row(p_id);
		sprite_rows.remove(p_id);
		animation = &animations.add(p_id);
		animation->row = row;
	}
	_update_frame(*animation, p_sprite, *p_look);
}

void SpriteLayer::_untrack_animation(int32_t p_sprite) {
	const Animation *animation = animations.find(p_sprite);
	if (!animation) {
		return;
	}
	const int32_t row = animation->row;
	animations.remove(p_sprite);
	_set_row(p_sprite, row);
}

// Finds the frame for the current time, returns FRAME_ flags. The same rules as in AnimatedSprite2D: a frame lasts
// its duration divided by the speed, and in ping-pong the first and the last frame are shown once per turn.
uint32_t SpriteLayer::_update_frame(Animation &r_animation, const PlacedSprites::Sprite &p_sprite, const Look &p_look) const {
	const int32_t old_frame = r_animation.frame;
	r_animation.frame = 0;
	r_animation.next_time = Math::INF;

	const Clip &clip = _get_clip(p_look, p_sprite.animation);
	const int count = clip.pictures.size();
	const double fps = clip.speed;
	if (count == 0 || fps <= 0) {
		return old_frame != 0 ? FRAME_CHANGED : 0;
	}

	double length = clip.length; // Of one turn.
	const double forward_length = length;
	const double played = _get_played_time(p_sprite) * fps;
	double turn_start = 0;
	if (clip.loop_mode == SpriteFrames::LOOP_NONE) {
		// Two ways to calculate the same moment differ in the last digits, and the end must not come twice.
		constexpr double TOLERANCE = 1e-6;
		if (played >= length - TOLERANCE) {
			r_animation.frame = count - 1;
			return FRAME_ENDED | (old_frame != r_animation.frame ? FRAME_CHANGED : 0);
		}
	} else {
		if (count == 1) {
			return old_frame != 0 ? FRAME_CHANGED : 0;
		}
		if (clip.loop_mode == SpriteFrames::LOOP_PINGPONG) {
			length += length - clip.pictures[0].duration - clip.pictures[count - 1].duration;
		}
		// Before its start, a sprite waits on the first frame.
		turn_start = MAX(0.0, Math::floor(played / length)) * length;
	}

	const double in_turn = played - turn_start;
	double frame_end = 0;
	if (in_turn < forward_length) {
		for (int i = 0; i < count; i++) {
			frame_end += clip.pictures[i].duration;
			r_animation.frame = i;
			if (in_turn < frame_end) {
				break;
			}
		}
	} else {
		frame_end = forward_length;
		for (int i = count - 2; i > 0; i--) {
			frame_end += clip.pictures[i].duration;
			r_animation.frame = i;
			if (in_turn < frame_end) {
				break;
			}
		}
	}
	if (p_sprite.animation_speed > 0) {
		r_animation.next_time = p_sprite.start_time + (turn_start + frame_end) / fps / p_sprite.animation_speed;
	}
	return old_frame != r_animation.frame ? FRAME_CHANGED : 0;
}

void SpriteLayer::_advance_animations(double p_delta) {
	_follow();
	animation_time += p_delta;
	if (animations.is_empty()) {
		return;
	}

	LocalVector<int32_t> finished;
	const bool shown = is_visible_in_tree();
	for (const SpritePages<Animation>::Item item : animations) {
		if (animation_time < item.value.next_time) {
			continue;
		}
		const PlacedSprites::Sprite &sprite = *placed_sprites->find_sprite(item.sprite);
		const uint32_t update = _update_frame(item.value, sprite, *_find_look(sprite.entry));
		if (update & FRAME_CHANGED) {
			Row *row = rows.getptr(item.value.row);
			if (row && shown) {
				_set_row_dirty(*row);
			} else if (row) {
				row->undrawn = true;
				has_undrawn_rows = true;
			}
		}
		if (update & FRAME_ENDED) {
			finished.push_back(item.sprite);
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
	for (const SpritePages<Animation>::Item item : animations) {
		const PlacedSprites::Sprite &sprite = *placed_sprites->find_sprite(item.sprite);
		if (_update_frame(item.value, sprite, *_find_look(sprite.entry)) & FRAME_CHANGED) {
			Row *row = rows.getptr(item.value.row);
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

const SpriteLayer::Clip &SpriteLayer::_get_clip(const Look &p_look, uint16_t p_animation) const {
	const uint32_t place = p_animation == PlacedSprites::ANIMATION_OF_ENTRY ? 0 : p_animation + 1;
	if (place >= p_look.clips.size()) {
		p_look.clips.resize(place + 1);
	}
	Clip &clip = p_look.clips[place];
	if (clip.known) {
		return clip;
	}
	clip.known = true;
	const SpriteFrames &frames = **p_look.entry->get_sprite_frames();
	const StringName animation = p_look.entry->resolve_animation(placed_sprites->get_animation_name(p_animation));
	if (!frames.has_animation(animation)) {
		return clip;
	}
	clip.speed = frames.get_animation_speed(animation);
	clip.loop_mode = frames.get_animation_loop_mode(animation);
	const int count = frames.get_frame_count(animation);
	clip.pictures.resize(count);
	for (int i = 0; i < count; i++) {
		clip.pictures[i].texture = frames.get_frame_texture(animation, i);
		clip.pictures[i].duration = frames.get_frame_duration(animation, i);
		clip.length += clip.pictures[i].duration;
	}
	return clip;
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

bool SpriteLayer::_get_drawing(int32_t p_id, const PlacedSprites::Sprite &p_sprite, const Look &p_look, Drawing &r_drawing) const {
	if (p_look.animated) {
		const Animation *animation = animations.find(p_id);
		const Clip &clip = _get_clip(p_look, p_sprite.animation);
		const uint32_t frame = animation ? animation->frame : 0;
		r_drawing.texture = animation && frame < clip.pictures.size() ? clip.pictures[frame].texture : Ref<Texture2D>();
		r_drawing.rect = p_look.entry->get_texture_rect(r_drawing.texture);
	} else {
		r_drawing.texture = p_look.texture;
		r_drawing.rect = p_look.texture_rect;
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
	return r_drawing.texture.is_valid();
}

/////////////////////////////// Quadrants ////////////////////////////////////////

Vector2i SpriteLayer::_get_quadrant_at(const Vector2 &p_position) const {
	const Vector2 place = (p_position - first_quadrant.position) / first_quadrant.size;
	Vector2i quadrant(floor_to_int(place.x), floor_to_int(place.y));
	// The same rules as for the coordinates of a TileSet.
	if (quadrant_swap_x_and_y_axis) {
		SWAP(quadrant.x, quadrant.y);
	}
	if (quadrant_flip_x) {
		quadrant.x = -quadrant.x;
	}
	if (quadrant_flip_y) {
		quadrant.y = -quadrant.y;
	}
	return quadrant;
}

Vector2i SpriteLayer::get_quadrant_at(const Vector2 &p_position) const {
	ERR_FAIL_COND_V_MSG(!p_position.is_finite(), Vector2i(), vformat("The position must be finite, but it is %s.", p_position));
	return _get_quadrant_at(p_position);
}

Rect2 SpriteLayer::get_quadrant_rect(const Vector2i &p_quadrant) const {
	Vector2 place = p_quadrant; // As floats, because the smallest integer cannot be turned around.
	if (quadrant_flip_x) {
		place.x = -place.x;
	}
	if (quadrant_flip_y) {
		place.y = -place.y;
	}
	if (quadrant_swap_x_and_y_axis) {
		SWAP(place.x, place.y);
	}
	return Rect2(first_quadrant.position + place * first_quadrant.size, first_quadrant.size);
}

bool SpriteLayer::QuadrantBlock::encloses(const QuadrantBlock &p_other) const {
	return has_quadrant(p_other.rect.position) &&
			(int64_t)p_other.rect.position.x + p_other.rect.size.x <= (int64_t)rect.position.x + rect.size.x &&
			(int64_t)p_other.rect.position.y + p_other.rect.size.y <= (int64_t)rect.position.y + rect.size.y;
}

bool SpriteLayer::_is_quadrant_off(const Vector2i &p_quadrant) const {
	bool off = false;
	for (uint32_t i = quadrant_blocks.size(); i > 0; i--) {
		if (quadrant_blocks[i - 1].has_quadrant(p_quadrant)) {
			off = !quadrant_blocks[i - 1].enabled;
			break;
		}
	}
	return off != switched_quadrants.has(p_quadrant);
}

void SpriteLayer::_update_quadrants() {
	if (rebuild || placed_sprites.is_null()) {
		return;
	}
	_follow();
	for (const PlacedSprites::Sprites::ConstItem item : placed_sprites->get_sprites()) {
		// Only what is shown and must go, or the other way round.
		if (_is_quadrant_off(_get_quadrant_at(item.value.position)) == (_get_row(item.sprite) != NO_ROW)) {
			_place(item.sprite, item.value);
		}
	}
	_queue_update();
}

void SpriteLayer::_forget_disabled_quadrants() {
	if (quadrant_blocks.is_empty() && switched_quadrants.is_empty()) {
		return;
	}
	WARN_PRINT("The quadrants of the SpriteLayer have other numbers now, so all of them are on again.");
	quadrant_blocks.clear();
	switched_quadrants.clear();
	_update_quadrants();
	notify_property_list_changed();
}

void SpriteLayer::set_first_quadrant(const Rect2 &p_value) {
	ERR_FAIL_COND_MSG(!p_value.is_finite() || p_value.size.x <= 0 || p_value.size.y <= 0, vformat("The first quadrant must be finite and have a size, but it is %s.", p_value));
	if (first_quadrant == p_value) {
		return;
	}
	_forget_disabled_quadrants();
	first_quadrant = p_value;
}

void SpriteLayer::set_quadrant_swap_x_and_y_axis(bool p_value) {
	if (quadrant_swap_x_and_y_axis == p_value) {
		return;
	}
	_forget_disabled_quadrants();
	quadrant_swap_x_and_y_axis = p_value;
}

void SpriteLayer::set_quadrant_flip_x(bool p_value) {
	if (quadrant_flip_x == p_value) {
		return;
	}
	_forget_disabled_quadrants();
	quadrant_flip_x = p_value;
}

void SpriteLayer::set_quadrant_flip_y(bool p_value) {
	if (quadrant_flip_y == p_value) {
		return;
	}
	_forget_disabled_quadrants();
	quadrant_flip_y = p_value;
}

void SpriteLayer::set_disabled_quadrants(const TypedArray<Vector2i> &p_value) {
	HashSet<Vector2i> disabled;
	bool changed = !quadrant_blocks.is_empty();
	for (const Variant &value : p_value) {
		const Vector2i quadrant = value;
		disabled.insert(quadrant);
		changed = changed || !switched_quadrants.has(quadrant);
	}
	if (!changed && disabled.size() == switched_quadrants.size()) {
		return;
	}
	quadrant_blocks.clear();
	switched_quadrants = disabled;
	_update_quadrants();
	notify_property_list_changed();
}

TypedArray<Vector2i> SpriteLayer::get_disabled_quadrants() const {
	HashSet<Vector2i> disabled;
	for (const Vector2i &quadrant : switched_quadrants) {
		if (_is_quadrant_off(quadrant)) {
			disabled.insert(quadrant);
		}
	}
	if (!quadrant_blocks.is_empty() && placed_sprites.is_valid()) {
		// No array can hold a whole block, so only its quadrants with sprites are listed.
		for (const PlacedSprites::Sprites::ConstItem item : placed_sprites->get_sprites()) {
			const Vector2i quadrant = _get_quadrant_at(item.value.position);
			if (_is_quadrant_off(quadrant)) {
				disabled.insert(quadrant);
			}
		}
	}
	LocalVector<Vector2i> sorted; // So a saved scene does not change by itself.
	sorted.reserve(disabled.size());
	for (const Vector2i &quadrant : disabled) {
		sorted.push_back(quadrant);
	}
	sorted.sort();
	TypedArray<Vector2i> ret;
	for (const Vector2i &quadrant : sorted) {
		ret.push_back(quadrant);
	}
	return ret;
}

void SpriteLayer::set_quadrant_enabled(const Vector2i &p_quadrant, bool p_enabled) {
	set_quadrants_enabled(Rect2i(p_quadrant, Vector2i(1, 1)), p_enabled);
}

void SpriteLayer::set_quadrants_enabled(const Rect2i &p_quadrants, bool p_enabled) {
	ERR_FAIL_COND_MSG(p_quadrants.size.x < 0 || p_quadrants.size.y < 0, vformat("A block of quadrants must not have a negative size, but it is %s.", p_quadrants));
	if (!p_quadrants.has_area()) {
		return;
	}
	// There are no quadrants past the largest int32_t.
	const int64_t end_x = MIN((int64_t)p_quadrants.position.x + p_quadrants.size.x, (int64_t)INT32_MAX + 1);
	const int64_t end_y = MIN((int64_t)p_quadrants.position.y + p_quadrants.size.y, (int64_t)INT32_MAX + 1);
	QuadrantBlock block;
	block.rect = Rect2i(p_quadrants.position, Vector2i((int32_t)(end_x - p_quadrants.position.x), (int32_t)(end_y - p_quadrants.position.y)));
	block.enabled = p_enabled;

	LocalVector<Vector2i> changed;
	if ((int64_t)block.rect.size.x * block.rect.size.y <= MAX_SINGLE_QUADRANTS) {
		for (int64_t y = p_quadrants.position.y; y < end_y; y++) {
			for (int64_t x = p_quadrants.position.x; x < end_x; x++) {
				const Vector2i quadrant((int32_t)x, (int32_t)y);
				if (_is_quadrant_off(quadrant) == p_enabled) {
					changed.push_back(quadrant);
				}
			}
		}
		if (changed.is_empty()) {
			return;
		}
		for (const Vector2i &quadrant : changed) {
			if (!switched_quadrants.erase(quadrant)) {
				switched_quadrants.insert(quadrant);
			}
		}
	} else {
		for (const Vector2i &quadrant : switched_quadrants) {
			if (block.has_quadrant(quadrant)) {
				changed.push_back(quadrant);
			}
		}
		bool known = p_enabled; // All quadrants are on at first.
		if (!quadrant_blocks.is_empty()) {
			const QuadrantBlock &last = quadrant_blocks[quadrant_blocks.size() - 1];
			known = last.enabled == p_enabled && last.encloses(block);
		}
		if (known && changed.is_empty()) {
			return;
		}
		for (const Vector2i &quadrant : changed) {
			switched_quadrants.erase(quadrant);
		}
		if (!known) {
			for (uint32_t i = quadrant_blocks.size(); i > 0; i--) {
				if (block.encloses(quadrant_blocks[i - 1])) {
					quadrant_blocks.remove_at(i - 1);
				}
			}
			if (!p_enabled || !quadrant_blocks.is_empty()) {
				quadrant_blocks.push_back(block);
			}
		}
	}
	_update_quadrants();
	notify_property_list_changed();
}

bool SpriteLayer::is_quadrant_enabled(const Vector2i &p_quadrant) const {
	return !_is_quadrant_off(p_quadrant);
}

/////////////////////////////// Finding //////////////////////////////////////////

real_t SpriteLayer::_get_image_reach() {
	if (image_reach >= 0 || sprite_set.is_null()) {
		return image_reach;
	}
	image_reach = 0;
	for (const int32_t id : sprite_set->get_entry_ids()) {
		const Ref<SpriteSetEntry> entry = sprite_set->get_entry(id);
		LocalVector<Ref<Texture2D>> textures;
		const Ref<SpriteFrames> frames = entry->get_sprite_frames();
		if (frames.is_null()) {
			textures.push_back(entry->get_texture());
		} else {
			for (const String &animation : frames->get_animation_names()) {
				for (int i = 0; i < frames->get_frame_count(animation); i++) {
					textures.push_back(frames->get_frame_texture(animation, i));
				}
			}
		}
		for (const Ref<Texture2D> &texture : textures) {
			// Both edges count for both directions, because a sprite can be flipped.
			const Rect2 rect = entry->get_texture_rect(texture);
			const real_t reach = MAX(Math::abs(rect.position.y), Math::abs(rect.position.y + rect.size.y));
			image_reach = MAX(image_reach, reach + Math::abs((real_t)entry->get_y_sort_origin()));
		}
	}
	return image_reach;
}

void SpriteLayer::_find_drawn_sprites(const Rect2 &p_rect, bool p_only_position) {
	found_sprites.clear();
	if (!is_visible_in_tree()) {
		return;
	}
	_follow();

	int32_t first_row = 0;
	int32_t last_row = 0;
	if (is_y_sort_enabled()) {
		const real_t reach = _get_image_reach();
		first_row = floor_to_int(p_rect.position.y - reach);
		last_row = floor_to_int(p_rect.position.y + p_rect.size.y + reach);
	}
	LocalVector<int32_t> numbers;
	if ((int64_t)last_row - first_row < (int64_t)rows.size()) {
		for (int32_t number = first_row; number <= last_row; number++) {
			if (rows.has(number)) {
				numbers.push_back(number);
			}
		}
	} else {
		for (const KeyValue<int32_t, Row> &kv : rows) {
			if (kv.key >= first_row && kv.key <= last_row) {
				numbers.push_back(kv.key);
			}
		}
	}

	for (const int32_t number : numbers) {
		const Row &row = rows[number];
		for (const int32_t id : row.sprites) {
			// A changed row still holds what left it, until it is sorted at the end of the frame.
			if (_get_row(id) != number) {
				continue;
			}
			RowSprite found;
			found.id = id;
			found.sprite = placed_sprites->find_sprite(id);
			const Look &look = *_find_look(found.sprite->entry);
			Drawing drawn;
			if (!_get_drawing(id, *found.sprite, look, drawn)) {
				continue;
			}
			const Rect2 rect(drawn.rect.position, drawn.rect.size.abs());
			if (p_only_position ? rect.has_point(p_rect.position) : rect.intersects(p_rect)) {
				found.y = is_y_sort_enabled() ? _get_sort_y(*found.sprite, look) : 0;
				found_sprites.push_back(found);
			}
		}
	}
	found_sprites.sort();
}

Rect2 SpriteLayer::get_sprite_rect(int p_sprite) const {
	const PlacedSprites::Sprite *sprite = placed_sprites.is_valid() ? placed_sprites->find_sprite(p_sprite) : nullptr;
	ERR_FAIL_NULL_V_MSG(sprite, Rect2(), vformat("There is no sprite %d.", p_sprite));
	SpriteLayer *self = const_cast<SpriteLayer *>(this); // Only takes over what changed since the last frame.
	self->_follow();
	const Look *look = self->_find_look(sprite->entry);
	ERR_FAIL_NULL_V_MSG(look, Rect2(), vformat("The SpriteSet has no entry %d for sprite %d.", sprite->entry, p_sprite));
	Drawing drawn;
	_get_drawing(p_sprite, *sprite, *look, drawn);
	return Rect2(drawn.rect.position, drawn.rect.size.abs());
}

int SpriteLayer::get_sprite_at(const Vector2 &p_position) const {
	ERR_FAIL_COND_V_MSG(!p_position.is_finite(), -1, vformat("The position must be finite, but it is %s.", p_position));
	const_cast<SpriteLayer *>(this)->_find_drawn_sprites(Rect2(p_position, Size2()), true);
	return found_sprites.is_empty() ? -1 : found_sprites[found_sprites.size() - 1].id;
}

PackedInt32Array SpriteLayer::get_sprites_in_rect(const Rect2 &p_rect) const {
	PackedInt32Array ids;
	ERR_FAIL_COND_V_MSG(!p_rect.is_finite(), ids, vformat("The rectangle must be finite, but it is %s.", p_rect));
	const_cast<SpriteLayer *>(this)->_find_drawn_sprites(p_rect.abs(), false);
	for (const RowSprite &found : found_sprites) {
		// Twice if it left its row and came back in this frame.
		if (ids.is_empty() || ids[ids.size() - 1] != found.id) {
			ids.push_back(found.id);
		}
	}
	return ids;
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
	image_reach = -1;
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
		for (const PlacedSprites::Sprites::ConstItem item : placed_sprites->get_sprites()) {
			if (!sprite_set->has_entry(item.value.entry)) {
				counts[item.value.entry]++;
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
	return look && _get_drawing(p_sprite, *sprite, *look, r_drawing);
}

int SpriteLayer::get_sprite_frame(int p_sprite) {
	_follow();
	const Animation *animation = animations.find(p_sprite);
	return animation ? animation->frame : -1;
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

	ClassDB::bind_method(D_METHOD("set_first_quadrant", "value"), &SpriteLayer::set_first_quadrant);
	ClassDB::bind_method(D_METHOD("get_first_quadrant"), &SpriteLayer::get_first_quadrant);
	ClassDB::bind_method(D_METHOD("set_quadrant_swap_x_and_y_axis", "value"), &SpriteLayer::set_quadrant_swap_x_and_y_axis);
	ClassDB::bind_method(D_METHOD("is_quadrant_swap_x_and_y_axis"), &SpriteLayer::is_quadrant_swap_x_and_y_axis);
	ClassDB::bind_method(D_METHOD("set_quadrant_flip_x", "value"), &SpriteLayer::set_quadrant_flip_x);
	ClassDB::bind_method(D_METHOD("is_quadrant_flip_x"), &SpriteLayer::is_quadrant_flip_x);
	ClassDB::bind_method(D_METHOD("set_quadrant_flip_y", "value"), &SpriteLayer::set_quadrant_flip_y);
	ClassDB::bind_method(D_METHOD("is_quadrant_flip_y"), &SpriteLayer::is_quadrant_flip_y);
	ClassDB::bind_method(D_METHOD("set_disabled_quadrants", "value"), &SpriteLayer::set_disabled_quadrants);
	ClassDB::bind_method(D_METHOD("get_disabled_quadrants"), &SpriteLayer::get_disabled_quadrants);
	ClassDB::bind_method(D_METHOD("get_quadrant_at", "position"), &SpriteLayer::get_quadrant_at);
	ClassDB::bind_method(D_METHOD("get_quadrant_rect", "quadrant"), &SpriteLayer::get_quadrant_rect);
	ClassDB::bind_method(D_METHOD("set_quadrant_enabled", "quadrant", "enabled"), &SpriteLayer::set_quadrant_enabled);
	ClassDB::bind_method(D_METHOD("set_quadrants_enabled", "quadrants", "enabled"), &SpriteLayer::set_quadrants_enabled);
	ClassDB::bind_method(D_METHOD("is_quadrant_enabled", "quadrant"), &SpriteLayer::is_quadrant_enabled);

	ClassDB::bind_method(D_METHOD("get_sprite_rect", "sprite"), &SpriteLayer::get_sprite_rect);
	ClassDB::bind_method(D_METHOD("get_sprite_at", "position"), &SpriteLayer::get_sprite_at);
	ClassDB::bind_method(D_METHOD("get_sprites_in_rect", "rect"), &SpriteLayer::get_sprites_in_rect);

	ADD_SIGNAL(MethodInfo("animation_finished", PropertyInfo(Variant::INT, "sprite")));

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sprite_set", PROPERTY_HINT_RESOURCE_TYPE, SpriteSet::get_class_static()), "set_sprite_set", "get_sprite_set");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "placed_sprites", PROPERTY_HINT_RESOURCE_TYPE, PlacedSprites::get_class_static()), "set_placed_sprites", "get_placed_sprites");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "animation_time", PROPERTY_HINT_NONE, "suffix:s", PROPERTY_USAGE_NONE), "set_animation_time", "get_animation_time");
	ADD_GROUP("Quadrants", "");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "first_quadrant", PROPERTY_HINT_NONE, "suffix:px"), "set_first_quadrant", "get_first_quadrant");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "quadrant_swap_x_and_y_axis"), "set_quadrant_swap_x_and_y_axis", "is_quadrant_swap_x_and_y_axis");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "quadrant_flip_x"), "set_quadrant_flip_x", "is_quadrant_flip_x");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "quadrant_flip_y"), "set_quadrant_flip_y", "is_quadrant_flip_y");
	// After the others, because each of them clears it.
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "disabled_quadrants", PROPERTY_HINT_ARRAY_TYPE, "Vector2i"), "set_disabled_quadrants", "get_disabled_quadrants");
	// Undo in the Inspector sets the linked property last, after the setter that clears it.
	ADD_LINKED_PROPERTY("first_quadrant", "disabled_quadrants");
	ADD_LINKED_PROPERTY("quadrant_swap_x_and_y_axis", "disabled_quadrants");
	ADD_LINKED_PROPERTY("quadrant_flip_x", "disabled_quadrants");
	ADD_LINKED_PROPERTY("quadrant_flip_y", "disabled_quadrants");
	ADD_PROPERTY_DEFAULT("y_sort_enabled", true);
	ADD_PROPERTY_DEFAULT("placed_sprites", Ref<PlacedSprites>()); // Not the list of one node, which all would share after a revert.
}

SpriteLayer::SpriteLayer() {
	placed_sprites.instantiate(); // A list of its own.
	Node2D::set_y_sort_enabled(true);
}
