/**************************************************************************/
/*  sprite_layer.h                                                        */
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

#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"
#include "scene/2d/node_2d.h"
#include "scene/resources/2d/placed_sprites.h"
#include "scene/resources/2d/sprite_set.h"

// Draws the sprites of a PlacedSprites. All sprites whose feet are in the same row of pixels share one canvas item, so
// the renderer sorts a few hundred rows instead of thousands of sprites. Only rows that a change touched are filled again.
class SpriteLayer : public Node2D {
	GDCLASS(SpriteLayer, Node2D);

public:
	// How one sprite is drawn, in pixels of the layer.
	struct Drawing {
		Ref<Texture2D> texture;
		Rect2 rect;
	};

private:
	struct Row {
		LocalVector<RID> canvas_items; // More than one where the material changes.
		LocalVector<int32_t> sprites; // May still hold sprites that left, filling the row removes them.
		int64_t first_draw_index = INT64_MAX;
		int32_t number = 0;
		uint32_t sprite_count = 0; // Only the sprites that are still here.
		bool dirty = false;
		bool undrawn = false; // Changed while the layer was hidden.
	};

	// What the layer knows of a sprite of the list.
	struct SpriteState {
		static constexpr uint32_t NOT_ANIMATED = UINT32_MAX;

		Row *row = nullptr; // Null while it is not drawn.
		uint32_t place = 0; // In PlacedSprites::get_sprites(), only a hint: the last sprite fills the gap of a removed one.
		uint32_t animated = NOT_ANIMATED; // The place in `animated_sprites`.
	};

	// The states by the number of the sprite, in pages of 4 KB. Numbers are never given twice, so a plain list would grow
	// with every sprite that ever existed. Here a page is freed with its last sprite, and 8 bytes per 256 numbers stay.
	class SpriteStates {
		static constexpr uint32_t STATES_SHIFT = 8;
		static constexpr uint32_t STATES_PER_PAGE = 1 << STATES_SHIFT;

		struct Page {
			SpriteState states[STATES_PER_PAGE];
			uint32_t uses = 0; // A row and an animation are one each.
		};
		LocalVector<Page *> pages;

	public:
		// Null if nothing near this number is in use.
		_FORCE_INLINE_ SpriteState *find(int32_t p_sprite) const {
			const uint32_t page = (uint32_t)p_sprite >> STATES_SHIFT;
			return page < pages.size() && pages[page] ? &pages[page]->states[(uint32_t)p_sprite & (STATES_PER_PAGE - 1)] : nullptr;
		}
		// Before a state gets a row or an animation, and after it lost one. The last release frees the page.
		SpriteState &hold(int32_t p_sprite);
		void release(int32_t p_sprite);
		void clear();

		~SpriteStates() { clear(); }
	};

	// An animation of an entry, so a sprite does not search its pictures by name in every frame.
	struct Clip {
		struct Picture {
			Ref<Texture2D> texture;
			float duration = 1.0f;
		};
		LocalVector<Picture> pictures; // Empty if there is no such animation.
		double length = 0.0; // One time forward, as a sum of the durations.
		double speed = 0.0;
		SpriteFrames::LoopMode loop_mode = SpriteFrames::LOOP_NONE;
		bool known = false;
	};

	// An entry of the set, kept until the set changes, so filling a row does not search it for every sprite.
	struct Look {
		Ref<SpriteSetEntry> entry;
		Ref<Material> material;
		Ref<Texture2D> texture; // Empty if the entry has animations.
		Rect2 texture_rect;
		int32_t y_sort_origin = 0;
		bool animated = false;
		mutable LocalVector<Clip> clips; // First the one of the entry, then by Sprite::animation. Filled when needed.
	};

	// What an animated sprite shows, and when that changes. So a tick looks only at the sprites that are due.
	struct AnimatedSprite {
		double next_time = Math::INF; // On the clock of the layer.
		int32_t id = 0;
		int32_t frame = 0;
	};

	// What _update_frame() found.
	static constexpr uint32_t FRAME_CHANGED = 1 << 0;
	static constexpr uint32_t FRAME_ENDED = 1 << 1; // It plays once and showed its last frame to the end.

	// Many quadrants that were turned on or off in one call. They are not kept one by one, because there can be billions.
	struct QuadrantBlock {
		Rect2i rect;
		bool enabled = false;

		// Not Rect2i::has_point(), because the end of the block can be past the largest int32_t.
		_FORCE_INLINE_ bool has_quadrant(const Vector2i &p_quadrant) const {
			const int64_t x = (int64_t)p_quadrant.x - rect.position.x;
			const int64_t y = (int64_t)p_quadrant.y - rect.position.y;
			return x >= 0 && x < rect.size.x && y >= 0 && y < rect.size.y;
		}
		bool encloses(const QuadrantBlock &p_other) const;
	};

	struct RowSprite {
		real_t y = 0;
		int32_t id = 0;
		const PlacedSprites::Sprite *sprite = nullptr;
		const Look *look = nullptr;

		_FORCE_INLINE_ bool operator<(const RowSprite &p_other) const {
			return y == p_other.y ? id < p_other.id : y < p_other.y;
		}
	};

	Ref<SpriteSet> sprite_set;
	Ref<PlacedSprites> placed_sprites;

	HashMap<int32_t, Row> rows;
	SpriteStates sprite_states;
	HashMap<int32_t, Look> looks;
	LocalVector<Row *> dirty_rows;
	LocalVector<RID> spare_items; // Canvas items that rows no longer need. Only filled during _update().
	LocalVector<RowSprite> row_sprites; // Only used from sorting a row to filling it.
	LocalVector<RowSprite> found_sprites; // Of _find_drawn_sprites().
	uint64_t filled_rows = 0;

	double animation_time = 0.0;
	LocalVector<AnimatedSprite> animated_sprites; // In any order.

	Rect2 first_quadrant = Rect2(0, 0, 1024, 1024);
	LocalVector<QuadrantBlock> quadrant_blocks; // The last one that has a quadrant counts.
	HashSet<Vector2i> switched_quadrants; // They are not as the blocks say. Without blocks: all that are off.
	bool quadrant_swap_x_and_y_axis = false;
	bool quadrant_flip_x = false;
	bool quadrant_flip_y = false;

	real_t image_reach = -1; // How far an image can be away from its row, -1 = not known since the set changed.

	uint64_t seen_set_version = 0;
	uint64_t seen_sprites_version = 0;
	bool rebuild = true; // Put every sprite into its row again.
	bool draw_order_changed = false;
	bool has_undrawn_rows = false;
	bool update_queued = false;
	bool parent_sorts = true;

	void _connect_sprites();
	void _disconnect_sprites();
	void _sprite_set_changed();
	void _sprites_changed();

	void _queue_rebuild();
	void _queue_update();
	void _update();
	void _follow();
	void _follow_set();
	void _follow_sprites();
	void _place_all();
	void _clear_rows();
	void _place(const PlacedSprites::Sprite &p_sprite);
	void _take_out(int32_t p_sprite);
	void _set_row_dirty(Row &r_row);
	// Leaves the sprites of the row in `row_sprites`, from back to front. _fill_row() draws them from there.
	void _sort_row(Row &r_row);
	void _fill_row(Row &r_row);
	void _free_row(Row &r_row);
	void _update_draw_order();

	void _track_animation(const PlacedSprites::Sprite &p_sprite, const Look *p_look);
	void _untrack_animation(int32_t p_sprite);
	uint32_t _update_frame(AnimatedSprite &r_animated, const PlacedSprites::Sprite &p_sprite, const Look &p_look) const;
	void _advance_animations(double p_delta);
	double _get_played_time(const PlacedSprites::Sprite &p_sprite) const;

	bool _is_quadrant_off(const Vector2i &p_quadrant) const;
	void _update_quadrants();
	void _forget_disabled_quadrants();
	Vector2i _get_quadrant_at(const Vector2 &p_position) const;

	real_t _get_image_reach();
	// Fills `found_sprites` with what is drawn in the rectangle, or under its position, from back to front.
	void _find_drawn_sprites(const Rect2 &p_rect, bool p_only_position);

	const PlacedSprites::Sprite *_find_sprite(int32_t p_sprite) const;
	const Look *_find_look(int32_t p_entry);
	const Clip &_get_clip(const Look &p_look, uint16_t p_animation) const;
	Vector2 _get_drawn_position(const PlacedSprites::Sprite &p_sprite) const;
	real_t _get_sort_y(const PlacedSprites::Sprite &p_sprite, const Look &p_look) const;
	bool _get_drawing(const PlacedSprites::Sprite &p_sprite, const Look &p_look, Drawing &r_drawing) const;

	void _apply_item_settings(RID p_canvas_item) const;
	void _apply_item_settings_to_all() const;
	bool _is_sorted_with_parent() const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

	virtual void _physics_interpolated_changed() override;
	virtual void _update_self_texture_filter(RSE::CanvasItemTextureFilter p_texture_filter) override;
	virtual void _update_self_texture_repeat(RSE::CanvasItemTextureRepeat p_texture_repeat) override;

public:
	void set_sprite_set(const Ref<SpriteSet> &p_value);
	Ref<SpriteSet> get_sprite_set() const { return sprite_set; }

	void set_placed_sprites(const Ref<PlacedSprites> &p_value);
	Ref<PlacedSprites> get_placed_sprites() const { return placed_sprites; }

	void set_animation_time(double p_value);
	double get_animation_time() const { return animation_time; }

	void play_sprite(int p_sprite, const StringName &p_animation);
	void set_sprite_animation_speed(int p_sprite, double p_speed);

	void set_first_quadrant(const Rect2 &p_value);
	Rect2 get_first_quadrant() const { return first_quadrant; }

	void set_quadrant_swap_x_and_y_axis(bool p_value);
	bool is_quadrant_swap_x_and_y_axis() const { return quadrant_swap_x_and_y_axis; }

	void set_quadrant_flip_x(bool p_value);
	bool is_quadrant_flip_x() const { return quadrant_flip_x; }

	void set_quadrant_flip_y(bool p_value);
	bool is_quadrant_flip_y() const { return quadrant_flip_y; }

	void set_disabled_quadrants(const TypedArray<Vector2i> &p_value);
	TypedArray<Vector2i> get_disabled_quadrants() const;

	Vector2i get_quadrant_at(const Vector2 &p_position) const;
	Rect2 get_quadrant_rect(const Vector2i &p_quadrant) const;
	void set_quadrant_enabled(const Vector2i &p_quadrant, bool p_enabled);
	void set_quadrants_enabled(const Rect2i &p_quadrants, bool p_enabled);
	bool is_quadrant_enabled(const Vector2i &p_quadrant) const;

	Rect2 get_sprite_rect(int p_sprite) const;
	int get_sprite_at(const Vector2 &p_position) const;
	PackedInt32Array get_sprites_in_rect(const Rect2 &p_rect) const;

	virtual void set_y_sort_enabled(bool p_value) override;
	virtual void set_self_modulate(const Color &p_self_modulate) override;
	virtual void set_light_mask(int p_light_mask) override;

	virtual PackedStringArray get_configuration_warnings() const override;

	// For the unit tests: how often a row was filled, the rows from back to front, and what stands in one.
	uint64_t get_filled_row_count() const { return filled_rows; }
	LocalVector<int32_t> get_row_numbers() const;
	LocalVector<int32_t> get_row_sprites(int32_t p_row) const;
	int get_row_canvas_item_count(int32_t p_row) const;
	// False if the sprite is not drawn. The size is negative on an axis that is flipped.
	bool get_drawing(int p_sprite, Drawing &r_drawing);
	int get_sprite_frame(int p_sprite); // -1 if the sprite is not animated.

	SpriteLayer();
};
