/**************************************************************************/
/*  sprite_set_entry.cpp                                                  */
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

#include "sprite_set_entry.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

void SpriteSetEntry::_follow(const Ref<Resource> &p_old, const Ref<Resource> &p_new) {
	const Callable callable = callable_mp((Resource *)this, &Resource::emit_changed);
	if (p_old.is_valid()) {
		p_old->disconnect_changed(callable);
	}
	if (p_new.is_valid()) {
		p_new->connect_changed(callable);
	}
}

void SpriteSetEntry::set_texture(const Ref<Texture2D> &p_value) {
	if (texture == p_value) {
		return;
	}
	_follow(texture, p_value);
	texture = p_value;
	emit_changed();
}

void SpriteSetEntry::set_sprite_frames(const Ref<SpriteFrames> &p_value) {
	if (sprite_frames == p_value) {
		return;
	}
	_follow(sprite_frames, p_value);
	sprite_frames = p_value;
	emit_changed();
}

void SpriteSetEntry::set_animation(const StringName &p_value) {
	if (animation == p_value) {
		return;
	}
	animation = p_value;
	emit_changed();
}

void SpriteSetEntry::set_material(const Ref<Material> &p_value) {
	if (material == p_value) {
		return;
	}
	material = p_value;
	emit_changed();
}

void SpriteSetEntry::set_size(const Vector2 &p_value) {
	ERR_FAIL_COND_MSG(!p_value.is_finite() || p_value.x < 0 || p_value.y < 0, vformat("The size of a SpriteSetEntry must be finite and not negative, but it is %s.", p_value));
	if (size == p_value) {
		return;
	}
	size = p_value;
	emit_changed();
}

void SpriteSetEntry::set_origin_ratio(const Vector2 &p_value) {
	ERR_FAIL_COND_MSG(!p_value.is_finite(), vformat("The origin ratio of a SpriteSetEntry must be finite, but it is %s.", p_value));
	if (origin_ratio == p_value) {
		return;
	}
	origin_ratio = p_value;
	emit_changed();
}

void SpriteSetEntry::set_y_sort_origin(int p_value) {
	if (y_sort_origin == p_value) {
		return;
	}
	y_sort_origin = p_value;
	emit_changed();
}

StringName SpriteSetEntry::resolve_animation(const StringName &p_wanted) const {
	if (sprite_frames.is_null()) {
		return StringName();
	}
	if (p_wanted != StringName() && sprite_frames->has_animation(p_wanted)) {
		return p_wanted;
	}
	if (sprite_frames->has_animation(animation)) {
		return animation;
	}
	const Vector<String> names = sprite_frames->get_animation_names();
	return names.is_empty() ? StringName() : StringName(names[0]);
}

Ref<Texture2D> SpriteSetEntry::get_first_texture(const StringName &p_animation) const {
	if (sprite_frames.is_null()) {
		return texture;
	}
	const StringName resolved = resolve_animation(p_animation);
	if (!sprite_frames->has_animation(resolved)) {
		return Ref<Texture2D>();
	}
	return sprite_frames->get_frame_texture(resolved, 0);
}

Rect2 SpriteSetEntry::get_texture_rect(const Ref<Texture2D> &p_texture) const {
	Vector2 drawn = size;
	if (p_texture.is_valid()) {
		if (drawn.x == 0) {
			drawn.x = p_texture->get_width();
		}
		if (drawn.y == 0) {
			drawn.y = p_texture->get_height();
		}
	}
	return Rect2(-(drawn * origin_ratio).round(), drawn);
}

void SpriteSetEntry::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_texture", "value"), &SpriteSetEntry::set_texture);
	ClassDB::bind_method(D_METHOD("get_texture"), &SpriteSetEntry::get_texture);
	ClassDB::bind_method(D_METHOD("set_sprite_frames", "value"), &SpriteSetEntry::set_sprite_frames);
	ClassDB::bind_method(D_METHOD("get_sprite_frames"), &SpriteSetEntry::get_sprite_frames);
	ClassDB::bind_method(D_METHOD("set_animation", "value"), &SpriteSetEntry::set_animation);
	ClassDB::bind_method(D_METHOD("get_animation"), &SpriteSetEntry::get_animation);
	ClassDB::bind_method(D_METHOD("set_material", "value"), &SpriteSetEntry::set_material);
	ClassDB::bind_method(D_METHOD("get_material"), &SpriteSetEntry::get_material);
	ClassDB::bind_method(D_METHOD("set_size", "value"), &SpriteSetEntry::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &SpriteSetEntry::get_size);
	ClassDB::bind_method(D_METHOD("set_origin_ratio", "value"), &SpriteSetEntry::set_origin_ratio);
	ClassDB::bind_method(D_METHOD("get_origin_ratio"), &SpriteSetEntry::get_origin_ratio);
	ClassDB::bind_method(D_METHOD("set_y_sort_origin", "value"), &SpriteSetEntry::set_y_sort_origin);
	ClassDB::bind_method(D_METHOD("get_y_sort_origin"), &SpriteSetEntry::get_y_sort_origin);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "sprite_frames", PROPERTY_HINT_RESOURCE_TYPE, SpriteFrames::get_class_static()), "set_sprite_frames", "get_sprite_frames");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "animation"), "set_animation", "get_animation");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "material", PROPERTY_HINT_RESOURCE_TYPE, "CanvasItemMaterial,ShaderMaterial"), "set_material", "get_material");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "size", PROPERTY_HINT_NONE, "suffix:px"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "origin_ratio", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater,or_less"), "set_origin_ratio", "get_origin_ratio");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "y_sort_origin", PROPERTY_HINT_NONE, "suffix:px"), "set_y_sort_origin", "get_y_sort_origin");
}
