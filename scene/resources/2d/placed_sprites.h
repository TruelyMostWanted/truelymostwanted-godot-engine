/**************************************************************************/
/*  placed_sprites.h                                                      */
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

#include "core/io/resource.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"

// The list of what stands where: every sprite has a number that is never given to a second one.
// Layers in the scene tree register themselves and get all changes of one frame in one call.
class PlacedSprites : public Resource {
	GDCLASS(PlacedSprites, Resource);

public:
	static constexpr uint16_t ANIMATION_OF_ENTRY = UINT16_MAX;
	static constexpr uint16_t DATA_FORMAT = 1; // The first number in `sprite_data`.

	enum Flag : uint8_t {
		FLAG_FLIP_H = 1 << 0,
		FLAG_FLIP_V = 1 << 1,
	};

	// How a sprite changed since the last frame.
	enum Change : uint8_t {
		CHANGE_ADDED = 1 << 0,
		CHANGE_MOVED = 1 << 1,
		CHANGE_OTHER = 1 << 2,
	};

	struct Sprite {
		double start_time = 0.0;
		Vector2 position;
		int32_t id = 0;
		int32_t entry = 0;
		uint32_t modulate = 0xffffffff; // Red in the highest byte, as in Color::to_rgba32().
		float animation_speed = 1.0f;
		uint16_t animation = ANIMATION_OF_ENTRY; // Place in `animation_names`.
		uint8_t flags = 0;
		uint8_t changes = 0; // Not saved, see Change. In the padding, so it costs no memory.
	};

private:
	LocalVector<Sprite> sprites; // In any order: the last one fills the gap of a removed one.
	HashMap<int32_t, uint32_t> slots; // The place of each number in `sprites`.
	LocalVector<StringName> animation_names;
	int32_t next_id = 0; // Only grows.

	LocalVector<Callable> layers;
	// Only filled while a layer is registered, so a list without one can be filled in a thread.
	LocalVector<int32_t> changed_sprites;
	bool all_changed = false;
	uint64_t version = 0;
	SafeFlag change_queued;

	Sprite *_find(int p_sprite);
	bool _find_or_add_animation(const StringName &p_animation, uint16_t &r_index);
	int32_t _append(const Vector2 &p_position, int p_entry);
	void _record_change(Sprite &r_sprite, uint8_t p_change);
	void _record_all_changed();
	void _queue_changed();
	void _flush_changes();

protected:
	static void _bind_methods();

public:
	void set_sprite_data(const PackedByteArray &p_value);
	PackedByteArray get_sprite_data() const;

	int add_sprite(const Vector2 &p_position, int p_entry, const StringName &p_animation = StringName(), double p_start_time = 0.0);
	PackedInt32Array add_sprites(const PackedVector2Array &p_positions, int p_entry);
	void remove_sprite(int p_sprite);
	void clear();

	bool has_sprite(int p_sprite) const;
	int get_sprite_count() const;
	PackedInt32Array get_sprite_ids() const;

	void set_sprite_position(int p_sprite, const Vector2 &p_position);
	void set_sprite_positions(const PackedInt32Array &p_sprites, const PackedVector2Array &p_positions);
	Vector2 get_sprite_position(int p_sprite) const;

	void set_sprite_entry(int p_sprite, int p_entry);
	int get_sprite_entry(int p_sprite) const;

	void set_sprite_animation(int p_sprite, const StringName &p_animation, double p_start_time = 0.0);
	StringName get_sprite_animation(int p_sprite) const;
	double get_sprite_start_time(int p_sprite) const;
	// For SpriteLayer only, which knows the time: a new speed needs a new start time, or the picture jumps.
	void set_sprite_animation_speed(int p_sprite, float p_speed, double p_start_time);
	float get_sprite_animation_speed(int p_sprite) const;

	void set_sprite_flip_h(int p_sprite, bool p_flip_h);
	bool is_sprite_flipped_h(int p_sprite) const;
	void set_sprite_flip_v(int p_sprite, bool p_flip_v);
	bool is_sprite_flipped_v(int p_sprite) const;

	void set_sprite_modulate(int p_sprite, const Color &p_modulate);
	Color get_sprite_modulate(int p_sprite) const;

	// For the layers. `p_on_changes` is called once per frame with changes, before `changed` is emitted. During the call
	// are_all_changed() says that the whole list is new, else get_changed_sprites() has the number of every sprite that was
	// added, changed (see Sprite::changes) or removed (find_sprite() returns null).
	void add_layer(const Callable &p_on_changes);
	void remove_layer(const Callable &p_on_changes);
	bool are_all_changed() const { return all_changed; }
	const LocalVector<int32_t> &get_changed_sprites() const { return changed_sprites; }
	const LocalVector<Sprite> &get_sprites() const { return sprites; }
	// Grows with every change, so a layer sees at once that it is up to date.
	uint64_t get_version() const { return version; }
	const Sprite *find_sprite(int p_sprite) const;
	StringName get_animation_name(uint16_t p_index) const;

	PlacedSprites();
};
