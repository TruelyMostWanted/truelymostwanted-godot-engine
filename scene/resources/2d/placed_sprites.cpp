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

#include "core/io/marshalls.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"

// The bytes of `sprite_data`, little-endian on every platform:
// - Head: format uint16, next number uint32, count of animation names uint16.
// - Per name: length uint16, then its UTF-8 bytes.
// - Count of sprites uint32, then SPRITE_BYTES per sprite: id int32, position 2 x float, entry int32, start time double,
//   modulate 4 x uint8 (red, green, blue, alpha), animation uint16, flags uint8, animation speed float.
static constexpr int64_t HEAD_BYTES = 8;
static constexpr int64_t SPRITE_BYTES = 35;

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
	ERR_FAIL_COND_V_MSG(String(p_animation).utf8().length() > UINT16_MAX, false, "The name of an animation is too long.");
	ERR_FAIL_COND_V_MSG(animation_names.size() >= ANIMATION_OF_ENTRY - 1, false, vformat("A PlacedSprites holds at most %d names of animations.", ANIMATION_OF_ENTRY - 1));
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
	version++;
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

void PlacedSprites::set_sprite_data(const PackedByteArray &p_value) {
	if (p_value.is_empty()) {
		clear();
		return;
	}

	// Everything is read and checked first: a broken file changes nothing.
	const uint8_t *ptr = p_value.ptr();
	const int64_t size = p_value.size();
	ERR_FAIL_COND_MSG(size < 2, "The data of the PlacedSprites is cut off.");
	const uint16_t format = decode_uint16(ptr);
	ERR_FAIL_COND_MSG(format != DATA_FORMAT, vformat("The data of the PlacedSprites has the unknown format %d.", format));
	ERR_FAIL_COND_MSG(size < HEAD_BYTES, "The data of the PlacedSprites is cut off.");
	const uint32_t new_next_id = decode_uint32(ptr + 2);
	ERR_FAIL_COND_MSG(new_next_id > (uint32_t)INT32_MAX, "The data of the PlacedSprites is damaged: its next number is too large.");
	const uint16_t name_count = decode_uint16(ptr + 6);
	ERR_FAIL_COND_MSG(name_count > ANIMATION_OF_ENTRY - 1, "The data of the PlacedSprites is damaged: it has too many names of animations.");
	int64_t at = HEAD_BYTES;

	LocalVector<StringName> new_names;
	for (uint16_t i = 0; i < name_count; i++) {
		ERR_FAIL_COND_MSG(size - at < 2, "The data of the PlacedSprites is cut off.");
		const uint16_t length = decode_uint16(ptr + at);
		at += 2;
		ERR_FAIL_COND_MSG(size - at < length, "The data of the PlacedSprites is cut off.");
		String animation_name;
		ERR_FAIL_COND_MSG(animation_name.append_utf8((const char *)ptr + at, length) != OK, "The data of the PlacedSprites is damaged: the name of an animation is not UTF-8.");
		new_names.push_back(animation_name);
		at += length;
	}

	ERR_FAIL_COND_MSG(size - at < 4, "The data of the PlacedSprites is cut off.");
	const int64_t count = decode_uint32(ptr + at);
	at += 4;
	ERR_FAIL_COND_MSG(size - at < count * SPRITE_BYTES, "The data of the PlacedSprites is cut off.");
	ERR_FAIL_COND_MSG(size - at > count * SPRITE_BYTES, "The data of the PlacedSprites is damaged: it is longer than its sprites.");

	LocalVector<Sprite> new_sprites;
	new_sprites.reserve(count);
	HashMap<int32_t, uint32_t> new_slots;
	new_slots.reserve(count);
	int32_t highest = -1;
	for (int64_t i = 0; i < count; i++) {
		const uint8_t *bytes = ptr + at + i * SPRITE_BYTES;
		Sprite sprite;
		sprite.id = (int32_t)decode_uint32(bytes);
		sprite.position = Vector2(decode_float(bytes + 4), decode_float(bytes + 8));
		sprite.entry = (int32_t)decode_uint32(bytes + 12);
		sprite.start_time = decode_double(bytes + 16);
		sprite.modulate = ((uint32_t)bytes[24] << 24) | ((uint32_t)bytes[25] << 16) | ((uint32_t)bytes[26] << 8) | (uint32_t)bytes[27];
		sprite.animation = decode_uint16(bytes + 28);
		sprite.flags = bytes[30] & (FLAG_FLIP_H | FLAG_FLIP_V);
		sprite.animation_speed = decode_float(bytes + 31);

		ERR_FAIL_COND_MSG(sprite.id < 0 || sprite.id == INT32_MAX || new_slots.has(sprite.id), vformat("The data of the PlacedSprites is damaged: the number %d is wrong or there twice.", sprite.id));
		ERR_FAIL_COND_MSG(sprite.entry < 0 || !sprite.position.is_finite() || !Math::is_finite(sprite.start_time) || !Math::is_finite(sprite.animation_speed) || sprite.animation_speed < 0,
				vformat("The data of the PlacedSprites is damaged: the sprite %d has a wrong value.", sprite.id));
		ERR_FAIL_COND_MSG(sprite.animation != ANIMATION_OF_ENTRY && sprite.animation >= name_count, vformat("The data of the PlacedSprites is damaged: the sprite %d has an unknown animation.", sprite.id));
		highest = MAX(highest, sprite.id);
		new_slots.insert(sprite.id, new_sprites.size());
		new_sprites.push_back(sprite);
	}

	sprites = std::move(new_sprites);
	slots = std::move(new_slots);
	animation_names = std::move(new_names);
	next_id = MAX(next_id, MAX((int32_t)new_next_id, highest + 1)); // Never lower: this list may have given higher numbers already.
	_record_all_changed();
	_queue_changed();
}

PackedByteArray PlacedSprites::get_sprite_data() const {
	PackedByteArray data;
	if (next_id == 0) {
		return data; // Nothing was ever placed.
	}

	// Sorted by number, and only the names in use: the same sprites always give the same bytes.
	LocalVector<const Sprite *> sorted;
	sorted.reserve(sprites.size());
	for (const Sprite &sprite : sprites) {
		sorted.push_back(&sprite);
	}
	struct SortById {
		bool operator()(const Sprite *p_a, const Sprite *p_b) const { return p_a->id < p_b->id; }
	};
	sorted.sort_custom<SortById>();

	LocalVector<uint16_t> written_index;
	written_index.resize(animation_names.size());
	for (uint16_t &index : written_index) {
		index = ANIMATION_OF_ENTRY;
	}
	LocalVector<CharString> written_names;
	int64_t size = HEAD_BYTES + 4 + (int64_t)sprites.size() * SPRITE_BYTES;
	for (const Sprite *sprite : sorted) {
		if (sprite->animation != ANIMATION_OF_ENTRY && written_index[sprite->animation] == ANIMATION_OF_ENTRY) {
			written_index[sprite->animation] = (uint16_t)written_names.size();
			written_names.push_back(String(animation_names[sprite->animation]).utf8());
			size += 2 + written_names[written_names.size() - 1].length();
		}
	}

	data.resize(size);
	uint8_t *ptr = data.ptrw();
	ptr += encode_uint16(DATA_FORMAT, ptr);
	ptr += encode_uint32((uint32_t)next_id, ptr);
	ptr += encode_uint16((uint16_t)written_names.size(), ptr);
	for (const CharString &animation_name : written_names) {
		ptr += encode_uint16((uint16_t)animation_name.length(), ptr);
		memcpy(ptr, animation_name.get_data(), animation_name.length());
		ptr += animation_name.length();
	}
	ptr += encode_uint32(sprites.size(), ptr);
	for (const Sprite *sprite : sorted) {
		ptr += encode_uint32((uint32_t)sprite->id, ptr);
		ptr += encode_float((float)sprite->position.x, ptr);
		ptr += encode_float((float)sprite->position.y, ptr);
		ptr += encode_uint32((uint32_t)sprite->entry, ptr);
		ptr += encode_double(sprite->start_time, ptr);
		*ptr++ = (uint8_t)(sprite->modulate >> 24);
		*ptr++ = (uint8_t)(sprite->modulate >> 16);
		*ptr++ = (uint8_t)(sprite->modulate >> 8);
		*ptr++ = (uint8_t)sprite->modulate;
		ptr += encode_uint16(sprite->animation == ANIMATION_OF_ENTRY ? ANIMATION_OF_ENTRY : written_index[sprite->animation], ptr);
		*ptr++ = sprite->flags;
		ptr += encode_float(sprite->animation_speed, ptr);
	}
	return data;
}

void PlacedSprites::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_sprite_data", "value"), &PlacedSprites::set_sprite_data);
	ClassDB::bind_method(D_METHOD("get_sprite_data"), &PlacedSprites::get_sprite_data);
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

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "sprite_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), "set_sprite_data", "get_sprite_data");
}

PlacedSprites::PlacedSprites() {
	set_local_to_scene(true); // Every scene that starts gets its own copy.
}
