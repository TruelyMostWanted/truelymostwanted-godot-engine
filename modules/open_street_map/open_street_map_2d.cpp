/**************************************************************************/
/*  open_street_map_2d.cpp                                                */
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

#include "open_street_map_2d.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/templates/sort_array.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"

const Ref<OpenStreetMapStyle> &OpenStreetMap2D::_get_used_style() const {
	if (style.is_valid()) {
		return style;
	}
	if (default_style.is_null()) {
		default_style = OpenStreetMapStyle::create_default();
	}
	return default_style;
}

// Everything of a style that the triangles depend on. As long as it stays, only colors have to be written.
uint32_t OpenStreetMap2D::_get_style_shape() const {
	uint32_t hash = HASH_MURMUR3_SEED;
	for (const Ref<OpenStreetMapStyleRule> &rule : _get_used_style()->get_rule_list()) {
		if (rule.is_null()) {
			hash = hash_murmur3_one_32(0, hash);
			continue;
		}
		hash = hash_murmur3_one_32(rule->get_tag_key().hash(), hash);
		const PackedStringArray values = rule->get_tag_values();
		hash = hash_murmur3_one_32(values.size() + 1, hash);
		for (const String &value : values) {
			hash = hash_murmur3_one_32(value.hash(), hash);
		}
		hash = hash_murmur3_one_float(rule->get_width(), hash);
		hash = hash_murmur3_one_float(rule->get_outline_width(), hash);
	}
	return hash_fmix32(hash);
}

void OpenStreetMap2D::_clear_squares() {
	if (builder) {
		memdelete(builder);
		builder = nullptr;
	}
	squares.clear();
	waiting_squares.clear();
	near_squares = Rect2i();
	queue_redraw();
}

void OpenStreetMap2D::_map_changed() {
	_clear_squares();
	update_configuration_warnings();
}

void OpenStreetMap2D::_style_changed() {
	if (!builder || _get_style_shape() != style_shape) {
		_clear_squares();
		return;
	}
	for (KeyValue<Vector2i, OpenStreetMapSquare> &E : squares) {
		_update_square_colors(E.value);
	}
	queue_redraw(); // The background.
}

Color OpenStreetMap2D::get_run_color(const OpenStreetMapColorRun &p_run) const {
	const Ref<OpenStreetMapStyleRule> &rule = _get_used_style()->get_rule_list()[p_run.rule];
	Color color = p_run.outline ? rule->get_outline_color() : rule->get_color();
	if (uint32_t(p_run.rule) < hidden_rules.size() && hidden_rules[p_run.rule]) {
		color.a = 0.0f;
	}
	return color;
}

void OpenStreetMap2D::_update_square_colors(OpenStreetMapSquare &r_square) const {
	LocalVector<Color> colors;
	colors.reserve(r_square.color_runs.size());
	for (const OpenStreetMapColorRun &run : r_square.color_runs) {
		colors.push_back(get_run_color(run));
	}
	r_square.set_colors(colors);
}

bool OpenStreetMap2D::_update_hidden_rules(float p_pixels_per_meter) {
	const LocalVector<Ref<OpenStreetMapStyleRule>> &rules = _get_used_style()->get_rule_list();
	bool changed = hidden_rules.size() != rules.size();
	hidden_rules.resize_initialized(rules.size());
	for (uint32_t i = 0; i < rules.size(); i++) {
		const bool hidden = rules[i].is_valid() && p_pixels_per_meter < rules[i]->get_min_pixels_per_meter() * (1.0f - CMP_EPSILON);
		changed = changed || hidden != hidden_rules[i];
		hidden_rules[i] = hidden;
	}
	return changed;
}

// From meters on the map to pixels of the viewport, with all scales and the zoom of the camera.
Transform2D OpenStreetMap2D::_get_map_to_screen() const {
	return get_viewport_transform() * get_global_transform() * Transform2D().scaled(Vector2(pixels_per_meter, pixels_per_meter));
}

// In pixels of the viewport: all of it, cut by every parent that clips its contents.
Rect2 OpenStreetMap2D::_get_visible_part() const {
	const Viewport *viewport = get_viewport();
	Rect2 part = (viewport->get_final_transform() * viewport->get_global_canvas_transform().affine_inverse()).xform(viewport->get_visible_rect());
	for (CanvasItem *item = get_parent_item(); item; item = item->get_parent_item()) {
		Control *control = Object::cast_to<Control>(item);
		if (control && control->is_clipping_contents()) {
			part = part.intersection((control->get_viewport_transform() * control->get_global_transform()).xform(Rect2(Vector2(), control->get_size())));
		}
	}
	return part;
}

void OpenStreetMap2D::update_view() {
	if (map.is_null() || map->get_feature_count() == 0 || !is_inside_tree() || !is_visible_in_tree()) {
		return;
	}
	const Transform2D map_to_screen = _get_map_to_screen();
	const Rect2 screen_part = _get_visible_part();
	const real_t zoom = Math::sqrt(Math::abs(map_to_screen.determinant()));
	if (!map_to_screen.is_finite() || Math::is_zero_approx(zoom) || !screen_part.has_area()) {
		return;
	}

	const bool is_first_view = !builder;
	if (is_first_view) {
		builder = memnew(OpenStreetMapSquareBuilder(map, _get_used_style()));
		style_shape = _get_style_shape();
	}
	if (_update_hidden_rules(zoom)) {
		for (KeyValue<Vector2i, OpenStreetMapSquare> &E : squares) {
			_update_square_colors(E.value);
		}
	}

	// Half a square more on each side, so a moving camera finds the next ones ready.
	const Rect2 seen = map_to_screen.affine_inverse().xform(screen_part).grow(OpenStreetMapSquareBuilder::SQUARE_SIZE * 0.5);
	const Rect2 part = seen.intersection(builder->get_bounds());
	Rect2i new_squares;
	if (part.has_area()) {
		new_squares.position = OpenStreetMapSquareBuilder::get_square_at(part.position);
		new_squares.size = OpenStreetMapSquareBuilder::get_square_at(part.get_end()) - new_squares.position + Vector2i(1, 1);
		// A map with one wrong place far away can be as large as the earth.
		const Vector2i too_many = (new_squares.size - Vector2i(MAX_SQUARES_PER_SIDE, MAX_SQUARES_PER_SIDE)).maxi(0);
		new_squares.position += too_many / 2;
		new_squares.size -= too_many;
	}
	if (new_squares != near_squares) {
		near_squares = new_squares;
		waiting_squares.clear();
		for (int y = near_squares.position.y; y < near_squares.get_end().y; y++) {
			for (int x = near_squares.position.x; x < near_squares.get_end().x; x++) {
				if (!squares.has(Vector2i(x, y))) {
					waiting_squares.push_back(Vector2i(x, y));
				}
			}
		}
		struct FartherFirst {
			Vector2 middle;
			bool operator()(const Vector2i &p_a, const Vector2i &p_b) const { return middle.distance_squared_to(p_a) > middle.distance_squared_to(p_b); }
		};
		SortArray<Vector2i, FartherFirst> sorter;
		sorter.compare.middle = Vector2(near_squares.position) + Vector2(near_squares.size - Vector2i(1, 1)) * 0.5;
		sorter.sort(waiting_squares.ptr(), waiting_squares.size());
		queue_redraw();
	}
	if (waiting_squares.is_empty()) {
		return;
	}

	// The first picture may take longer, it is part of loading. After that a moving camera must not jerk.
	const uint64_t end = OS::get_singleton()->get_ticks_usec() + (is_first_view ? 200000 : 4000);
	do {
		OpenStreetMapSquare square;
		const Vector2i place = waiting_squares[waiting_squares.size() - 1];
		waiting_squares.resize(waiting_squares.size() - 1);
		square.x = place.x;
		square.y = place.y;
		builder->build(square);
		_update_square_colors(square);
		squares.insert(place, square);
	} while (!waiting_squares.is_empty() && OS::get_singleton()->get_ticks_usec() < end);
	queue_redraw();
}

void OpenStreetMap2D::_draw_map() {
	if (map.is_null() || map->get_feature_count() == 0) {
		return;
	}
	const Rect2 bounds = map->get_bounds();
	draw_rect(Rect2(bounds.position * pixels_per_meter, bounds.size * pixels_per_meter), _get_used_style()->get_background_color());

	const Transform2D meters_to_pixels = Transform2D().scaled(Vector2(pixels_per_meter, pixels_per_meter));
	for (int y = near_squares.position.y; y < near_squares.get_end().y; y++) {
		for (int x = near_squares.position.x; x < near_squares.get_end().x; x++) {
			const OpenStreetMapSquare *square = squares.getptr(Vector2i(x, y));
			if (square && square->mesh.is_valid()) {
				draw_mesh(square->mesh, Ref<Texture2D>(), meters_to_pixels);
			}
		}
	}
}

void OpenStreetMap2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Not the processing of the node: that stops while the game is paused, and a map screen is often open then.
			get_tree()->connect(SNAME("process_frame"), callable_mp(this, &OpenStreetMap2D::update_view));
		} break;

		case NOTIFICATION_EXIT_TREE: {
			get_tree()->disconnect(SNAME("process_frame"), callable_mp(this, &OpenStreetMap2D::update_view));
		} break;

		case NOTIFICATION_DRAW: {
			_draw_map();
		} break;
	}
}

void OpenStreetMap2D::set_map(const Ref<OpenStreetMap> &p_map) {
	if (map == p_map) {
		return;
	}
	const Callable changed = callable_mp(this, &OpenStreetMap2D::_map_changed);
	if (map.is_valid()) {
		map->disconnect_changed(changed);
	}
	map = p_map;
	if (map.is_valid()) {
		map->connect_changed(changed);
	}
	_map_changed();
}

void OpenStreetMap2D::set_style(const Ref<OpenStreetMapStyle> &p_style) {
	if (style == p_style) {
		return;
	}
	const Callable changed = callable_mp(this, &OpenStreetMap2D::_style_changed);
	if (style.is_valid()) {
		style->disconnect_changed(changed);
	}
	style = p_style;
	if (style.is_valid()) {
		style->connect_changed(changed);
	}
	_clear_squares();
}

void OpenStreetMap2D::set_pixels_per_meter(float p_pixels_per_meter) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_pixels_per_meter) || p_pixels_per_meter <= 0.0f, vformat("The pixels per meter must be a number above 0, not %s.", p_pixels_per_meter));
	if (pixels_per_meter == p_pixels_per_meter) {
		return;
	}
	pixels_per_meter = p_pixels_per_meter;
	queue_redraw(); // The meshes are in meters, so they stay.
}

Vector2 OpenStreetMap2D::map_to_global(const Vector2 &p_map_position) const {
	ERR_FAIL_COND_V_MSG(!p_map_position.is_finite(), Vector2(), "The position on the map is not a finite number.");
	return get_global_transform().xform(p_map_position * pixels_per_meter);
}

Vector2 OpenStreetMap2D::global_to_map(const Vector2 &p_global_position) const {
	ERR_FAIL_COND_V_MSG(!p_global_position.is_finite(), Vector2(), "The position in the scene is not a finite number.");
	const Transform2D to_global = get_global_transform();
	// Node2D keeps a scale of 0 as CMP_EPSILON.
	const real_t smallest = MIN(to_global.columns[0].length(), to_global.columns[1].length());
	ERR_FAIL_COND_V_MSG(to_global.determinant() == 0 || smallest <= 1.01 * CMP_EPSILON, Vector2(), "The node is scaled to 0, so no position on the map can be told.");
	return to_global.affine_inverse().xform(p_global_position) / pixels_per_meter;
}

PackedStringArray OpenStreetMap2D::get_configuration_warnings() const {
	PackedStringArray warnings = Node2D::get_configuration_warnings();
	if (map.is_null()) {
		warnings.push_back(RTR("This node has no map. Drag an .osm or .osm.pbf file onto \"Map\"."));
	} else if (map->get_feature_count() == 0) {
		warnings.push_back(RTR("The map is empty. Check \"Center\" and \"Size\" in the import dock of its file."));
	}
	return warnings;
}

void OpenStreetMap2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_map", "map"), &OpenStreetMap2D::set_map);
	ClassDB::bind_method(D_METHOD("get_map"), &OpenStreetMap2D::get_map);
	ClassDB::bind_method(D_METHOD("set_style", "style"), &OpenStreetMap2D::set_style);
	ClassDB::bind_method(D_METHOD("get_style"), &OpenStreetMap2D::get_style);
	ClassDB::bind_method(D_METHOD("set_pixels_per_meter", "pixels_per_meter"), &OpenStreetMap2D::set_pixels_per_meter);
	ClassDB::bind_method(D_METHOD("get_pixels_per_meter"), &OpenStreetMap2D::get_pixels_per_meter);
	ClassDB::bind_method(D_METHOD("map_to_global", "map_position"), &OpenStreetMap2D::map_to_global);
	ClassDB::bind_method(D_METHOD("global_to_map", "global_position"), &OpenStreetMap2D::global_to_map);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "map", PROPERTY_HINT_RESOURCE_TYPE, OpenStreetMap::get_class_static()), "set_map", "get_map");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "style", PROPERTY_HINT_RESOURCE_TYPE, OpenStreetMapStyle::get_class_static()), "set_style", "get_style");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pixels_per_meter", PROPERTY_HINT_RANGE, "0.01,100,0.01,or_greater,exp"), "set_pixels_per_meter", "get_pixels_per_meter");
}

OpenStreetMap2D::~OpenStreetMap2D() {
	if (builder) {
		memdelete(builder);
	}
}
