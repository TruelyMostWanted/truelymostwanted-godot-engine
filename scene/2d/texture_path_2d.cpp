/**************************************************************************/
/*  texture_path_2d.cpp                                                   */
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

#include "texture_path_2d.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/line_builder.h"
#include "scene/2d/path_2d.h"
#include "scene/resources/atlas_texture.h"

void TexturePath2D::_update_points() {
	Vector<Vector2> band_points;
	bool band_closed = false;

	const Ref<Curve2D> path_curve = path ? path->get_curve() : Ref<Curve2D>();
	if (path_curve.is_valid()) {
		const PackedVector2Array baked = path_curve->get_baked_points();
		band_points.resize(baked.size());
		Vector2 *points_ptrw = band_points.ptrw();
		int count = 0;
		for (const Vector2 &point : baked) {
			// Two points of the path can lie on each other. A segment without a length has no direction.
			if (count == 0 || point.distance_squared_to(points_ptrw[count - 1]) > CMP_EPSILON2) {
				points_ptrw[count] = point;
				count++;
			}
		}
		// The line closes itself, so the last point must not be there twice.
		band_closed = count > 3 && points_ptrw[0].is_equal_approx(points_ptrw[count - 1]);
		band_points.resize(band_closed ? count - 1 : count);
	}

	set_points(band_points);
	set_closed(band_closed);
}

void TexturePath2D::_draw() {
	const bool only_scrolled = !_shape_changed && scroll_offset != _texture_offset;
	_texture_offset = scroll_offset;
	if (_shape_changed || _has_new_tiles()) {
		_free_kept();
	}
	if (kept) {
		_draw_line(*kept, get_scrolled_uvs());
		return;
	}

	_update_points();
	_shape_changed = false; // Not before: setting the points has marked it again.
	built_aspect = _get_tile_aspect();
	LineBuilder builder;
	if (!build_line(builder)) {
		return;
	}
	_draw_line(builder, builder.uvs);
	if (only_scrolled) {
		kept = memnew(LineBuilder(builder));
	}
}

Vector<Vector2> TexturePath2D::get_scrolled_uvs() const {
	if (!kept) {
		return Vector<Vector2>();
	}
	Vector<Vector2> uvs = kept->uvs;
	if (kept->tile_length > 0.0) {
		// Always from the kept ones, so nothing adds up. The same part of a tile as in LineBuilder: the texture may not repeat.
		const real_t shift = Math::fposmod(_texture_offset / kept->tile_length, 1.0) - Math::fposmod(kept->texture_offset / kept->tile_length, 1.0);
		for (Vector2 &uv : uvs) {
			uv.x -= shift;
		}
	}
	return uvs;
}

// The picture inside the texture can change its size.
bool TexturePath2D::_has_new_tiles() const {
	return get_texture_mode() == LINE_TEXTURE_TILE && _get_tile_aspect() != built_aspect;
}

void TexturePath2D::_texture_changed() {
	// Most changes are only new pixels, in every frame for a film.
	if (_has_new_tiles()) {
		queue_redraw();
	}
}

void TexturePath2D::_free_kept() {
	if (kept) {
		memdelete(kept);
		kept = nullptr;
	}
}

void TexturePath2D::_update_processing() {
	set_process_internal(autoscroll != 0.0 && !Engine::get_singleton()->is_editor_hint());
}

void TexturePath2D::path_changed() {
	queue_redraw();
	// Not while drawing: a hidden band is not drawn, but its warning must be right.
	update_configuration_warnings();
}

void TexturePath2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			path = Object::cast_to<Path2D>(get_parent());
			_update_processing();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			path = nullptr;
			_shape_changed = true;
			_free_kept();
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			scroll_offset += autoscroll * get_process_delta_time();
			CanvasItem::queue_redraw();
		} break;
	}
}

void TexturePath2D::_validate_property(PropertyInfo &p_property) const {
	// The points come from the path and are never saved.
	if (p_property.name == "points" || p_property.name == "closed") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void TexturePath2D::set_width(float p_width) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_width), vformat("The width must be a finite number. \"%s\" keeps the old one.", is_inside_tree() ? String(get_path()) : String(get_name())));
	Line2D::set_width(p_width);
}

void TexturePath2D::set_texture(const Ref<Texture2D> &p_texture) {
	if (get_texture().is_valid()) {
		get_texture()->disconnect_changed(callable_mp(this, &TexturePath2D::_texture_changed));
	}
	Line2D::set_texture(p_texture);
	if (p_texture.is_valid()) {
		p_texture->connect_changed(callable_mp(this, &TexturePath2D::_texture_changed));
	}
	update_configuration_warnings();
}

void TexturePath2D::set_scroll_offset(double p_offset) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_offset), vformat("The scroll offset must be a finite number. \"%s\" keeps the old one.", is_inside_tree() ? String(get_path()) : String(get_name())));
	if (scroll_offset == p_offset) {
		return;
	}
	scroll_offset = p_offset;
	CanvasItem::queue_redraw();
}

double TexturePath2D::get_scroll_offset() const {
	return scroll_offset;
}

void TexturePath2D::set_autoscroll(double p_speed) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_speed), vformat("The autoscroll must be a finite number. \"%s\" keeps the old one.", is_inside_tree() ? String(get_path()) : String(get_name())));
	autoscroll = p_speed;
	_update_processing();
}

double TexturePath2D::get_autoscroll() const {
	return autoscroll;
}

PackedStringArray TexturePath2D::get_configuration_warnings() const {
	PackedStringArray warnings = Line2D::get_configuration_warnings();

	const Path2D *parent = Object::cast_to<Path2D>(get_parent());
	if (!parent) {
		warnings.push_back(RTR("TexturePath2D only works when set as a child of a Path2D node."));
	} else if (parent->get_curve().is_null() || parent->get_curve()->get_point_count() < 2 || parent->get_curve()->get_baked_length() <= 0.0) {
		warnings.push_back(RTR("The path has no line yet. Select the Path2D and draw at least two points."));
	}

	if (Object::cast_to<AtlasTexture>(get_texture().ptr())) {
		warnings.push_back(RTR("This texture is a part of an atlas, and the band would show the whole atlas. Use a texture of its own."));
	}

	return warnings;
}

void TexturePath2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_scroll_offset", "value"), &TexturePath2D::set_scroll_offset);
	ClassDB::bind_method(D_METHOD("get_scroll_offset"), &TexturePath2D::get_scroll_offset);

	ClassDB::bind_method(D_METHOD("set_autoscroll", "value"), &TexturePath2D::set_autoscroll);
	ClassDB::bind_method(D_METHOD("get_autoscroll"), &TexturePath2D::get_autoscroll);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "scroll_offset", PROPERTY_HINT_NONE, "suffix:px"), "set_scroll_offset", "get_scroll_offset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "autoscroll", PROPERTY_HINT_NONE, "suffix:px/s"), "set_autoscroll", "get_autoscroll");
}

TexturePath2D::TexturePath2D() {
	_fit_tiles = true;
	set_texture_mode(LINE_TEXTURE_STRETCH);
	set_texture_repeat(TEXTURE_REPEAT_ENABLED);
}

TexturePath2D::~TexturePath2D() {
	_free_kept();
}
