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
#include "core/templates/local_vector.h"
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
		bool dirty = false;
	};

	// An entry of the set, kept until the set changes, so filling a row does not search it for every sprite.
	struct Look {
		Ref<SpriteSetEntry> entry;
		Ref<Material> material;
		Ref<Texture2D> texture; // Empty if the entry has animations.
		Rect2 texture_rect;
		int32_t y_sort_origin = 0;
		bool animated = false;
	};

	struct RowSprite {
		real_t y = 0;
		int32_t id = 0;
		const PlacedSprites::Sprite *sprite = nullptr;

		_FORCE_INLINE_ bool operator<(const RowSprite &p_other) const {
			return y == p_other.y ? id < p_other.id : y < p_other.y;
		}
	};

	Ref<SpriteSet> sprite_set;
	Ref<PlacedSprites> placed_sprites;

	HashMap<int32_t, Row> rows;
	HashMap<int32_t, int32_t> sprite_rows; // The row of each sprite that is in one.
	HashMap<int32_t, Look> looks;
	LocalVector<int32_t> dirty_rows;
	LocalVector<RowSprite> row_sprites; // Only used while a row is filled.
	uint64_t filled_rows = 0;

	uint64_t seen_set_version = 0;
	uint64_t seen_sprites_version = 0;
	bool rebuild = true; // Put every sprite into its row again.
	bool draw_order_changed = false;
	bool update_queued = false;
	bool parent_sorts = true;

	void _connect_sprites();
	void _disconnect_sprites();
	void _sprite_set_changed();
	void _sprites_changed();

	void _queue_rebuild();
	void _queue_update();
	void _update();
	void _follow_set();
	void _follow_sprites();
	void _place_all();
	void _place(const PlacedSprites::Sprite &p_sprite);
	void _take_out(int32_t p_sprite);
	void _set_row_dirty(int32_t p_row);
	void _fill_row(int32_t p_row);
	void _free_row(Row &r_row);
	void _update_draw_order();

	const Look *_find_look(int32_t p_entry);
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

	SpriteLayer();
};
