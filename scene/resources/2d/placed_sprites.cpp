/**************************************************************************/
/*  placed_sprites.cpp                                                    */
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

#include "placed_sprites.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"

PlacedSprites::Sprite *PlacedSprites::_find(int p_sprite) {
	const HashMap<int32_t, uint32_t>::ConstIterator E = slots.find(p_sprite);
	return E ? &sprites[E->value] : nullptr;
}

const PlacedSprites::Sprite *PlacedSprites::find_sprite(int p_sprite) const {
	const HashMap<int32_t, uint32_t>::ConstIterator E = slots.find(p_sprite);
	return E ? &sprites[E->value] : nullptr;
}

StringName PlacedSprites::get_animation_name(uint16_t p_index) const {
	return p_index < animation_names.size() ? animation_names[p_index] : StringName();
}

bool PlacedSprites::_find_or_add_animation(const StringName &p_animation, uint16_t &r_index) {
	if (p_animation == StringName()) {
		r_index = ANIMATION_OF_ENTRY;
		return true;
	}
	const int64_t found = animation_names.find(p_animation);
	if (found >= 0) {
		r_index = (uint16_t)found;
		return true;
	}
	ERR_FAIL_COND_V_MSG(animation_names.size() >= ANIMATION_OF_ENTRY, false, vformat("A PlacedSprites holds at most %d names of animations.", ANIMATION_OF_ENTRY));
	r_index = (uint16_t)animation_names.size();
	animation_names.push_back(p_animation);
	return true;
}

void PlacedSprites::_record_change(Sprite &r_sprite, uint8_t p_change) {
	if (layers.is_empty() || all_changed) {
		return;
	}
	if (r_sprite.changes == 0) {
		changed_sprites.push_back(r_sprite.id);
	}
	r_sprite.changes |= p_change;
}

void PlacedSprites::_record_all_changed() {
	changed_sprites.clear();
	all_changed = !layers.is_empty();
}

void PlacedSprites::_queue_changed() {
	if (OS::get_singleton()->get_main_loop() == nullptr) {
		_flush_changes(); // Nothing would call it later.
		return;
	}
	if (!change_queued.is_set()) {
		change_queued.set();
		callable_mp(this, &PlacedSprites::_flush_changes).call_deferred();
	}
}

void PlacedSprites::_flush_changes() {
	change_queued.clear();
	if (!layers.is_empty()) {
		const LocalVector<Callable> called(layers); // A layer may leave during the call.
		for (const Callable &on_changes : called) {
			on_changes.call();
		}
		// Before the signal: what its receivers change belongs to the next call.
		for (const int32_t id : changed_sprites) {
			Sprite *sprite = _find(id);
			if (sprite) {
				sprite->changes = 0;
			}
		}
		changed_sprites.clear();
		all_changed = false;
	}
	emit_changed();
}

void PlacedSprites::add_layer(const Callable &p_on_changes) {
	ERR_FAIL_COND(layers.has(p_on_changes));
	layers.push_back(p_on_changes);
}

void PlacedSprites::remove_layer(const Callable &p_on_changes) {
	layers.erase(p_on_changes);
	if (layers.is_empty()) {
		for (Sprite &sprite : sprites) {
			sprite.changes = 0;
		}
		changed_sprites.clear();
		all_changed = false;
	}
}

int32_t PlacedSprites::_append(const Vector2 &p_position, int p_entry) {
	Sprite sprite;
	sprite.id = next_id++;
	sprite.position = p_position;
	sprite.entry = p_entry;
	_record_change(sprite, CHANGE_ADDED);
	slots.insert(sprite.id, sprites.size());
	sprites.push_back(sprite);
	return sprite.id;
}

int PlacedSprites::add_sprite(const Vector2 &p_position, int p_entry, const StringName &p_animation, double p_start_time) {
	ERR_FAIL_COND_V_MSG(p_entry < 0, -1, vformat("The entry of a sprite must not be negative, but it is %d.", p_entry));
	ERR_FAIL_COND_V_MSG(!p_position.is_finite(), -1, vformat("The position of a sprite must be finite, but it is %s.", p_position));
	ERR_FAIL_COND_V_MSG(!Math::is_finite(p_start_time), -1, vformat("The start time of a sprite must be finite, but it is %f.", p_start_time));
	ERR_FAIL_COND_V_MSG(next_id == INT32_MAX, -1, "The PlacedSprites has no number left for another sprite.");
	uint16_t animation = ANIMATION_OF_ENTRY;
	if (!_find_or_add_animation(p_animation, animation)) {
		return -1;
	}

	const int32_t id = _append(p_position, p_entry);
	Sprite &sprite = sprites[sprites.size() - 1];
	sprite.animation = animation;
	sprite.start_time = p_start_time;
	_queue_changed();
	return id;
}

PackedInt32Array PlacedSprites::add_sprites(const PackedVector2Array &p_positions, int p_entry) {
	PackedInt32Array ids;
	ERR_FAIL_COND_V_MSG(p_entry < 0, ids, vformat("The entry of a sprite must not be negative, but it is %d.", p_entry));
	ERR_FAIL_COND_V_MSG(p_positions.size() > INT32_MAX - next_id, ids, "The PlacedSprites has not enough numbers left for these sprites.");
	for (const Vector2 &position : p_positions) {
		ERR_FAIL_COND_V_MSG(!position.is_finite(), ids, vformat("The position of a sprite must be finite, but it is %s.", position));
	}
	if (p_positions.is_empty()) {
		return ids;
	}

	ids.resize(p_positions.size());
	int32_t *ids_ptr = ids.ptrw();
	slots.reserve(sprites.size() + p_positions.size());
	for (const Vector2 &position : p_positions) {
		*ids_ptr++ = _append(position, p_entry);
	}
	_queue_changed();
	return ids;
}

void PlacedSprites::remove_sprite(int p_sprite) {
	const HashMap<int32_t, uint32_t>::ConstIterator E = slots.find(p_sprite);
	ERR_FAIL_COND_MSG(!E, vformat("There is no sprite %d.", p_sprite));
	const uint32_t slot = E->value;
	_record_change(sprites[slot], CHANGE_OTHER);
	slots.erase(p_sprite);
	sprites.remove_at_unordered(slot);
	if (slot < sprites.size()) {
		slots[sprites[slot].id] = slot;
	}
	_queue_changed();
}

void PlacedSprites::clear() {
	if (sprites.is_empty()) {
		return;
	}
	sprites.clear();
	slots.clear();
	animation_names.clear();
	_record_all_changed();
	_queue_changed();
}

bool PlacedSprites::has_sprite(int p_sprite) const {
	return slots.has(p_sprite);
}

int PlacedSprites::get_sprite_count() const {
	return sprites.size();
}

PackedInt32Array PlacedSprites::get_sprite_ids() const {
	PackedInt32Array ids;
	ids.resize(sprites.size());
	int32_t *ids_ptr = ids.ptrw();
	for (const Sprite &sprite : sprites) {
		*ids_ptr++ = sprite.id;
	}
	ids.sort(); // Numbers only grow, so this is the order in which they were placed.
	return ids;
}

void PlacedSprites::set_sprite_position(int p_sprite, const Vector2 &p_position) {
	Sprite *sprite = _find(p_sprite);
	ERR_FAIL_NULL_MSG(sprite, vformat("There is no sprite %d.", p_sprite));
	ERR_FAIL_COND_MSG(!p_position.is_finite(), vformat("The position of a sprite must be finite, but it is %s.", p_position));
	if (sprite->position == p_position) {
		return;
	}
	sprite->position = p_position;
	_record_change(*sprite, CHANGE_MOVED);
	_queue_changed();
}

void PlacedSprites::set_sprite_positions(const PackedInt32Array &p_sprites, const PackedVector2Array &p_positions) {
	ERR_FAIL_COND_MSG(p_sprites.size() != p_positions.size(), vformat("There are %d sprites, but %d positions.", p_sprites.size(), p_positions.size()));
	// Everything is checked first: one wrong sprite moves nothing.
	LocalVector<uint32_t> found;
	found.reserve(p_sprites.size());
	for (int64_t i = 0; i < p_sprites.size(); i++) {
		const HashMap<int32_t, uint32_t>::ConstIterator E = slots.find(p_sprites[i]);
		ERR_FAIL_COND_MSG(!E, vformat("There is no sprite %d.", p_sprites[i]));
		ERR_FAIL_COND_MSG(!p_positions[i].is_finite(), vformat("The position of a sprite must be finite, but it is %s.", p_positions[i]));
		found.push_back(E->value);
	}

	bool moved = false;
	const Vector2 *positions_ptr = p_positions.ptr();
	for (uint32_t i = 0; i < found.size(); i++) {
		Sprite &sprite = sprites[found[i]];
		if (sprite.position != positions_ptr[i]) {
			sprite.position = positions_ptr[i];
			_record_change(sprite, CHANGE_MOVED);
			moved = true;
		}
	}
	if (moved) {
		_queue_changed();
	}
}

Vector2 PlacedSprites::get_sprite_position(int p_sprite) const {
	const Sprite *sprite = find_sprite(p_sprite);
	ERR_FAIL_NULL_V_MSG(sprite, Vector2(), vformat("There is no sprite %d.", p_sprite));
	return sprite->position;
}

void PlacedSprites::set_sprite_entry(int p_sprite, int p_entry) {
	Sprite *sprite = _find(p_sprite);
	ERR_FAIL_NULL_MSG(sprite, vformat("There is no sprite %d.", p_sprite));
	ERR_FAIL_COND_MSG(p_entry < 0, vformat("The entry of a sprite must not be negative, but it is %d.", p_entry));
	if (sprite->entry == p_entry) {
		return;
	}
	sprite->entry = p_entry;
	_record_change(*sprite, CHANGE_OTHER);
	_queue_changed();
}

int PlacedSprites::get_sprite_entry(int p_sprite) const {
	const Sprite *sprite = find_sprite(p_sprite);
	ERR_FAIL_NULL_V_MSG(sprite, -1, vformat("There is no sprite %d.", p_sprite));
	return sprite->entry;
}

void PlacedSprites::set_sprite_animation(int p_sprite, const StringName &p_animation, double p_start_time) {
	Sprite *sprite = _find(p_sprite);
	ERR_FAIL_NULL_MSG(sprite, vformat("There is no sprite %d.", p_sprite));
	ERR_FAIL_COND_MSG(!Math::is_finite(p_start_time), vformat("The start time of a sprite must be finite, but it is %f.", p_start_time));
	uint16_t animation = ANIMATION_OF_ENTRY;
	if (!_find_or_add_animation(p_animation, animation)) {
		return;
	}
	if (sprite->animation == animation && sprite->start_time == p_start_time) {
		return;
	}
	sprite->animation = animation;
	sprite->start_time = p_start_time;
	_record_change(*sprite, CHANGE_OTHER);
	_queue_changed();
}

StringName PlacedSprites::get_sprite_animation(int p_sprite) const {
	const Sprite *sprite = find_sprite(p_sprite);
	ERR_FAIL_NULL_V_MSG(sprite, StringName(), vformat("There is no sprite %d.", p_sprite));
	return get_animation_name(sprite->animation);
}

double PlacedSprites::get_sprite_start_time(int p_sprite) const {
	const Sprite *sprite = find_sprite(p_sprite);
	ERR_FAIL_NULL_V_MSG(sprite, 0.0, vformat("There is no sprite %d.", p_sprite));
	return sprite->start_time;
}

void PlacedSprites::set_sprite_animation_speed(int p_sprite, float p_speed, double p_start_time) {
	Sprite *sprite = _find(p_sprite);
	ERR_FAIL_NULL_MSG(sprite, vformat("There is no sprite %d.", p_sprite));
	ERR_FAIL_COND_MSG(!Math::is_finite(p_speed) || p_speed < 0, vformat("The animation speed of a sprite must be finite and not negative, but it is %f.", p_speed));
	ERR_FAIL_COND_MSG(!Math::is_finite(p_start_time), vformat("The start time of a sprite must be finite, but it is %f.", p_start_time));
	if (sprite->animation_speed == p_speed && sprite->start_time == p_start_time) {
		return;
	}
	sprite->animation_speed = p_speed;
	sprite->start_time = p_start_time;
	_record_change(*sprite, CHANGE_OTHER);
	_queue_changed();
}

float PlacedSprites::get_sprite_animation_speed(int p_sprite) const {
	const Sprite *sprite = find_sprite(p_sprite);
	ERR_FAIL_NULL_V_MSG(sprite, 1.0f, vformat("There is no sprite %d.", p_sprite));
	return sprite->animation_speed;
}

void PlacedSprites::set_sprite_flip_h(int p_sprite, bool p_flip_h) {
	Sprite *sprite = _find(p_sprite);
	ERR_FAIL_NULL_MSG(sprite, vformat("There is no sprite %d.", p_sprite));
	if (bool(sprite->flags & FLAG_FLIP_H) == p_flip_h) {
		return;
	}
	sprite->flags ^= FLAG_FLIP_H;
	_record_change(*sprite, CHANGE_OTHER);
	_queue_changed();
}

bool PlacedSprites::is_sprite_flipped_h(int p_sprite) const {
	const Sprite *sprite = find_sprite(p_sprite);
	ERR_FAIL_NULL_V_MSG(sprite, false, vformat("There is no sprite %d.", p_sprite));
	return sprite->flags & FLAG_FLIP_H;
}

void PlacedSprites::set_sprite_flip_v(int p_sprite, bool p_flip_v) {
	Sprite *sprite = _find(p_sprite);
	ERR_FAIL_NULL_MSG(sprite, vformat("There is no sprite %d.", p_sprite));
	if (bool(sprite->flags & FLAG_FLIP_V) == p_flip_v) {
		return;
	}
	sprite->flags ^= FLAG_FLIP_V;
	_record_change(*sprite, CHANGE_OTHER);
	_queue_changed();
}

bool PlacedSprites::is_sprite_flipped_v(int p_sprite) const {
	const Sprite *sprite = find_sprite(p_sprite);
	ERR_FAIL_NULL_V_MSG(sprite, false, vformat("There is no sprite %d.", p_sprite));
	return sprite->flags & FLAG_FLIP_V;
}

void PlacedSprites::set_sprite_modulate(int p_sprite, const Color &p_modulate) {
	Sprite *sprite = _find(p_sprite);
	ERR_FAIL_NULL_MSG(sprite, vformat("There is no sprite %d.", p_sprite));
	Color color;
	for (int i = 0; i < 4; i++) {
		color[i] = p_modulate[i] > 0 ? MIN(p_modulate[i], 1.0f) : 0.0f; // `NAN` is 0 too.
	}
	const uint32_t modulate = color.to_rgba32();
	if (sprite->modulate == modulate) {
		return;
	}
	sprite->modulate = modulate;
	_record_change(*sprite, CHANGE_OTHER);
	_queue_changed();
}

Color PlacedSprites::get_sprite_modulate(int p_sprite) const {
	const Sprite *sprite = find_sprite(p_sprite);
	ERR_FAIL_NULL_V_MSG(sprite, Color(1, 1, 1, 1), vformat("There is no sprite %d.", p_sprite));
	return Color::hex(sprite->modulate);
}

void PlacedSprites::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_sprite", "position", "entry", "animation", "start_time"), &PlacedSprites::add_sprite, DEFVAL(StringName()), DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("add_sprites", "positions", "entry"), &PlacedSprites::add_sprites);
	ClassDB::bind_method(D_METHOD("remove_sprite", "sprite"), &PlacedSprites::remove_sprite);
	ClassDB::bind_method(D_METHOD("clear"), &PlacedSprites::clear);
	ClassDB::bind_method(D_METHOD("has_sprite", "sprite"), &PlacedSprites::has_sprite);
	ClassDB::bind_method(D_METHOD("get_sprite_count"), &PlacedSprites::get_sprite_count);
	ClassDB::bind_method(D_METHOD("get_sprite_ids"), &PlacedSprites::get_sprite_ids);
	ClassDB::bind_method(D_METHOD("set_sprite_position", "sprite", "position"), &PlacedSprites::set_sprite_position);
	ClassDB::bind_method(D_METHOD("set_sprite_positions", "sprites", "positions"), &PlacedSprites::set_sprite_positions);
	ClassDB::bind_method(D_METHOD("get_sprite_position", "sprite"), &PlacedSprites::get_sprite_position);
	ClassDB::bind_method(D_METHOD("set_sprite_entry", "sprite", "entry"), &PlacedSprites::set_sprite_entry);
	ClassDB::bind_method(D_METHOD("get_sprite_entry", "sprite"), &PlacedSprites::get_sprite_entry);
	ClassDB::bind_method(D_METHOD("set_sprite_animation", "sprite", "animation", "start_time"), &PlacedSprites::set_sprite_animation, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("get_sprite_animation", "sprite"), &PlacedSprites::get_sprite_animation);
	ClassDB::bind_method(D_METHOD("get_sprite_start_time", "sprite"), &PlacedSprites::get_sprite_start_time);
	ClassDB::bind_method(D_METHOD("get_sprite_animation_speed", "sprite"), &PlacedSprites::get_sprite_animation_speed);
	ClassDB::bind_method(D_METHOD("set_sprite_flip_h", "sprite", "flip_h"), &PlacedSprites::set_sprite_flip_h);
	ClassDB::bind_method(D_METHOD("is_sprite_flipped_h", "sprite"), &PlacedSprites::is_sprite_flipped_h);
	ClassDB::bind_method(D_METHOD("set_sprite_flip_v", "sprite", "flip_v"), &PlacedSprites::set_sprite_flip_v);
	ClassDB::bind_method(D_METHOD("is_sprite_flipped_v", "sprite"), &PlacedSprites::is_sprite_flipped_v);
	ClassDB::bind_method(D_METHOD("set_sprite_modulate", "sprite", "modulate"), &PlacedSprites::set_sprite_modulate);
	ClassDB::bind_method(D_METHOD("get_sprite_modulate", "sprite"), &PlacedSprites::get_sprite_modulate);
}
