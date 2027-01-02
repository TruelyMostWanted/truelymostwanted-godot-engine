/**************************************************************************/
/*  spot_light_2d.cpp                                                     */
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

#include "spot_light_2d.h"

#include "core/io/image.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/resources/image_texture.h"
#include "servers/rendering/rendering_server.h"

static constexpr int CONE_SIZE = 512; // Width and height of the picture.

// The lamp is in the middle of the left edge, and the cone is as high as the picture at the right edge.
Ref<ImageTexture> SpotLight2D::_paint_cone(const Vector2 &p_attenuation) {
	Vector<uint8_t> bytes;
	bytes.resize(CONE_SIZE * CONE_SIZE * 2);
	uint8_t *w = bytes.ptrw();
	for (int y = 0; y < CONE_SIZE / 2; y++) {
		uint8_t *row = w + y * CONE_SIZE * 2;
		for (int x = 0; x < CONE_SIZE; x++) {
			const float along = (x + 0.5f) / CONE_SIZE; // 0 at the lamp, 1 at the range.
			const float away = 0.5f - (y + 0.5f) / CONE_SIZE; // From the middle line.
			const float side = MIN(away / (along * 0.5f), 1.0f); // 0 in the middle, 1 at the side.
			const float edge = CLAMP((along * 0.5f - away) * CONE_SIZE + 0.5f, 0.0f, 1.0f); // Smooth, one pixel wide.
			// The shader of LightBeam2D has the same formula.
			const float strength = Math::pow(1.0f - along, (float)p_attenuation.x) * Math::pow(1.0f - side * side, (float)p_attenuation.y);
			// White with an alpha, so a lamp with the blend mode Mix leaves everything beside the cone as it is.
			row[x * 2] = 255;
			row[x * 2 + 1] = (uint8_t)Math::round(edge * strength * 255.0f);
		}
		memcpy(w + (CONE_SIZE - 1 - y) * CONE_SIZE * 2, row, CONE_SIZE * 2);
	}
	return ImageTexture::create_from_image(Image::create_from_data(CONE_SIZE, CONE_SIZE, false, Image::FORMAT_LA8, bytes));
}

void SpotLight2D::_release_cone(const Vector2 &p_key) {
	MutexLock lock(cones_mutex);
	Cone *cone = cones.getptr(p_key);
	ERR_FAIL_NULL(cone);
	cone->users--;
	if (cone->users == 0) {
		cones.erase(p_key);
	}
}

// Setting both values in one frame paints only one picture.
void SpotLight2D::_queue_picture() {
	if (is_inside_tree() && !picture_queued) {
		picture_queued = true;
		callable_mp(this, &SpotLight2D::_update_picture).call_deferred();
	}
	_beams_changed();
}

void SpotLight2D::_update_picture() {
	picture_queued = false;
	const Vector2 key = get_drawn_attenuation();
	if (cone_picture.is_valid() && key == cone_key) {
		return;
	}
	const bool had_cone = cone_picture.is_valid();
	const Vector2 old_key = cone_key;
	{
		MutexLock lock(cones_mutex);
		Cone &cone = cones[key];
		if (cone.picture.is_null()) {
			cone.picture = _paint_cone(key);
		}
		cone.users++;
		cone_key = key;
		cone_picture = cone.picture->get_rid();
	}
	_shape_changed();
	if (had_cone) {
		_release_cone(old_key); // Only now, when the light does not use it any more.
	}
}

void SpotLight2D::_shape_changed() {
	RS::get_singleton()->canvas_light_set_texture(_get_light(), get_drawn_range() > 0.0f ? cone_picture : RID());
	if (is_inside_tree()) {
		_update_light_transform();
	}
	_beams_changed();
	item_rect_changed();
}

// From the picture to the cone. The lamp stays where it is, and its shadows are right in the squeezed space too.
Transform2D SpotLight2D::_get_light_shape() const {
	const Size2 size = get_anchorable_rect().size.maxf(0.01); // Never 0: the renderer needs the inverse.
	return Transform2D(0.0, size / CONE_SIZE, 0.0, Vector2());
}

Rect2 SpotLight2D::get_anchorable_rect() const {
	const float drawn_range = get_drawn_range();
	const float half_height = drawn_range * Math::tan(Math::deg_to_rad(get_drawn_angle()));
	return Rect2(0, -half_height, drawn_range, 2.0f * half_height);
}

#ifdef DEBUG_ENABLED
Rect2 SpotLight2D::_edit_get_rect() const {
	return get_anchorable_rect();
}

bool SpotLight2D::_edit_use_rect() const {
	return get_drawn_range() > 0.0f;
}
#endif // DEBUG_ENABLED

float SpotLight2D::get_drawn_range() const {
	return limit_finite(spot_range, 0.0);
}

float SpotLight2D::get_drawn_angle() const {
	return limit_finite(spot_angle, 1.0, 75.0); // Beyond that, the squeezed picture gets too wide.
}

Vector2 SpotLight2D::get_drawn_attenuation() const {
	return Vector2(limit_finite(spot_attenuation, 0.0, 8.0), limit_finite(spot_angle_attenuation, 0.0, 8.0));
}

void SpotLight2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_CANVAS: {
			_update_picture();
		} break;
	}
}

void SpotLight2D::set_spot_range(float p_range) {
	spot_range = p_range;
	_shape_changed();
}

float SpotLight2D::get_spot_range() const {
	return spot_range;
}

void SpotLight2D::set_spot_angle(float p_angle) {
	spot_angle = p_angle;
	_shape_changed();
}

float SpotLight2D::get_spot_angle() const {
	return spot_angle;
}

void SpotLight2D::set_spot_attenuation(float p_attenuation) {
	spot_attenuation = p_attenuation;
	_queue_picture();
}

float SpotLight2D::get_spot_attenuation() const {
	return spot_attenuation;
}

void SpotLight2D::set_spot_angle_attenuation(float p_attenuation) {
	spot_angle_attenuation = p_attenuation;
	_queue_picture();
}

float SpotLight2D::get_spot_angle_attenuation() const {
	return spot_angle_attenuation;
}

void SpotLight2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_spot_range", "range"), &SpotLight2D::set_spot_range);
	ClassDB::bind_method(D_METHOD("get_spot_range"), &SpotLight2D::get_spot_range);
	ClassDB::bind_method(D_METHOD("set_spot_angle", "angle"), &SpotLight2D::set_spot_angle);
	ClassDB::bind_method(D_METHOD("get_spot_angle"), &SpotLight2D::get_spot_angle);
	ClassDB::bind_method(D_METHOD("set_spot_attenuation", "attenuation"), &SpotLight2D::set_spot_attenuation);
	ClassDB::bind_method(D_METHOD("get_spot_attenuation"), &SpotLight2D::get_spot_attenuation);
	ClassDB::bind_method(D_METHOD("set_spot_angle_attenuation", "attenuation"), &SpotLight2D::set_spot_angle_attenuation);
	ClassDB::bind_method(D_METHOD("get_spot_angle_attenuation"), &SpotLight2D::get_spot_angle_attenuation);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spot_range", PROPERTY_HINT_RANGE, "0,2000,1,or_greater,hide_control,suffix:px"), "set_spot_range", "get_spot_range");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spot_angle", PROPERTY_HINT_RANGE, "1,75,0.1,degrees"), "set_spot_angle", "get_spot_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spot_attenuation", PROPERTY_HINT_RANGE, "0,8,0.01"), "set_spot_attenuation", "get_spot_attenuation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spot_angle_attenuation", PROPERTY_HINT_RANGE, "0,8,0.01"), "set_spot_angle_attenuation", "get_spot_angle_attenuation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height", PROPERTY_HINT_RANGE, "0,1024,1,or_greater,suffix:px"), "set_height", "get_height");
}

SpotLight2D::SpotLight2D() {
	RS::get_singleton()->canvas_light_set_mode(_get_light(), RSE::CANVAS_LIGHT_MODE_POINT);
	RS::get_singleton()->canvas_light_set_texture_offset(_get_light(), Vector2(CONE_SIZE * 0.5f, 0));
	set_hide_clip_children(true);
}

SpotLight2D::~SpotLight2D() {
	ERR_FAIL_NULL(RenderingServer::get_singleton());
	if (cone_picture.is_valid()) {
		RS::get_singleton()->canvas_light_set_texture(_get_light(), RID());
		_release_cone(cone_key);
	}
}
