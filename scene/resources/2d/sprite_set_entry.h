/**************************************************************************/
/*  sprite_set_entry.h                                                    */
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
#include "scene/resources/material.h"
#include "scene/resources/sprite_frames.h"
#include "scene/resources/texture.h"

// One thing that a SpriteLayer can draw: an image or animations, with its size and the point where it stands.
class SpriteSetEntry : public Resource {
	GDCLASS(SpriteSetEntry, Resource);

	Ref<Texture2D> texture;
	Ref<SpriteFrames> sprite_frames;
	StringName animation = "default";
	Ref<Material> material;
	Vector2 size;
	Vector2 origin_ratio = Vector2(0.5, 1);
	int32_t y_sort_origin = 0;

	void _follow(const Ref<Resource> &p_old, const Ref<Resource> &p_new);

protected:
	static void _bind_methods();

public:
	void set_texture(const Ref<Texture2D> &p_value);
	Ref<Texture2D> get_texture() const { return texture; }

	void set_sprite_frames(const Ref<SpriteFrames> &p_value);
	Ref<SpriteFrames> get_sprite_frames() const { return sprite_frames; }

	void set_animation(const StringName &p_value);
	StringName get_animation() const { return animation; }

	void set_material(const Ref<Material> &p_value);
	Ref<Material> get_material() const { return material; }

	void set_size(const Vector2 &p_value);
	Vector2 get_size() const { return size; }

	void set_origin_ratio(const Vector2 &p_value);
	Vector2 get_origin_ratio() const { return origin_ratio; }

	void set_y_sort_origin(int p_value);
	int get_y_sort_origin() const { return y_sort_origin; }

	// The animation that a sprite plays that asks for `p_wanted`: that one, else the one of the entry, else the first one.
	// Empty if there are no animations.
	StringName resolve_animation(const StringName &p_wanted = StringName()) const;
	// The image, or the first frame of the animation.
	Ref<Texture2D> get_first_texture(const StringName &p_animation = StringName()) const;
	// Where an image of this entry is drawn, relative to the point where the figure stands.
	Rect2 get_texture_rect(const Ref<Texture2D> &p_texture) const;
};
