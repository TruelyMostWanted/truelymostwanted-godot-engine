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

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/templates/sort_array.h"
#include "scene/gui/control.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/theme/theme_db.h"

static constexpr const char *COLOR_OVERRIDES_PREFIX = "color_overrides/";
static constexpr int CREDIT_FONT_SIZE = 12;
static constexpr Vector2 CREDIT_MARGIN = Vector2(4, 2);

// The names of the properties, in the order of ColorCategory.
static const char *const color_category_names[OpenStreetMap2D::COLOR_CATEGORY_MAX] = {
	PNAME("background"),
	PNAME("main_roads"),
	PNAME("side_streets"),
	PNAME("paths"),
	PNAME("road_outlines"),
	PNAME("buildings"),
	PNAME("building_outlines"),
	PNAME("rails"),
	PNAME("water"),
	PNAME("rivers"),
	PNAME("grass"),
	PNAME("forest"),
	PNAME("farmland"),
	PNAME("sand"),
	PNAME("built_up_area"),
};

static int _find_color_category(const String &p_property) {
	if (p_property.begins_with(COLOR_OVERRIDES_PREFIX)) {
		const String name = p_property.trim_prefix(COLOR_OVERRIDES_PREFIX);
		for (int i = 0; i < OpenStreetMap2D::COLOR_CATEGORY_MAX; i++) {
			if (name == color_category_names[i]) {
				return i;
			}
		}
	}
	return -1;
}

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
	next_squares.clear();
	outdated = false;
	waiting_squares.clear();
	near_squares = Rect2i();
	drawn_squares = Rect2i();
	queue_redraw();
}

// Prepares all squares again. What is seen stays until the new ones are ready.
void OpenStreetMap2D::_replace_squares() {
	if (squares.is_empty() || !is_inside_tree() || !is_visible_in_tree()) {
		_clear_squares();
		return;
	}
	if (builder) {
		memdelete(builder);
		builder = nullptr;
	}
	next_squares.clear();
	waiting_squares.clear();
	outdated = true;
}

void OpenStreetMap2D::_map_changed() {
	if (map.is_null() || map->get_feature_count() == 0) {
		_clear_squares();
	} else {
		_replace_squares();
	}
	update_configuration_warnings();
}

void OpenStreetMap2D::_style_changed() {
	if (!builder || _get_style_shape() != style_shape) {
		_replace_squares();
		return;
	}
	builder->set_style(_get_used_style());
	for (KeyValue<Vector2i, OpenStreetMapSquare> &E : _get_new_squares()) {
		_update_square_colors(E.value);
	}
	queue_redraw(); // The background.
}

Color OpenStreetMap2D::get_run_color(const OpenStreetMapColorRun &p_run) const {
	const Ref<OpenStreetMapStyleRule> &rule = _get_used_style()->get_rule_list()[p_run.rule];
	Color color = p_run.outline ? rule->get_outline_color() : rule->get_color();
	const Color *color_override = _find_color_override(p_run.category);
	if (color_override) {
		color = *color_override;
	}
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

const Color *OpenStreetMap2D::_find_color_override(int p_category) const {
	for (const OpenStreetMapColorOverride &color_override : color_overrides) {
		if (color_override.category == p_category) {
			return &color_override.color;
		}
	}
	return nullptr;
}

void OpenStreetMap2D::_category_changed(int p_category) {
	if (p_category == COLOR_CATEGORY_BACKGROUND) {
		queue_redraw();
		return;
	}
	for (KeyValue<Vector2i, OpenStreetMapSquare> &E : _get_new_squares()) {
		for (const OpenStreetMapColorRun &run : E.value.color_runs) {
			if (run.category == p_category) {
				_update_square_colors(E.value);
				break;
			}
		}
	}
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

// Empty if this node has nothing to name.
String OpenStreetMap2D::_get_credit_text() const {
	if (!attribution_visible || map.is_null() || map->get_feature_count() == 0 || !is_visible_in_tree()) {
		return String();
	}
	return map->get_attribution();
}

// The same text is shown once per viewport: by the node with the largest visible part.
bool OpenStreetMap2D::_is_credit_shown_by_another(const Rect2 &p_part) const {
	const String text = _get_credit_text();
	for (const Node *other : get_tree()->get_nodes_in_group(SNAME("_open_street_map_2d"))) {
		const OpenStreetMap2D *node = Object::cast_to<OpenStreetMap2D>(other);
		if (!node || node == this || node->get_viewport() != get_viewport() || node->_get_credit_text() != text) {
			continue;
		}
		const real_t area = node->_get_visible_part().get_area();
		if (area > p_part.get_area() || (area == p_part.get_area() && node->get_instance_id() < get_instance_id())) {
			return true;
		}
	}
	return false;
}

void OpenStreetMap2D::_update_credit() {
	const Viewport *viewport = get_viewport();
	const Transform2D to_screen = viewport->get_final_transform();
	const Ref<Font> font = ThemeDB::get_singleton()->get_fallback_font();
	const String text = _get_credit_text();
	Rect2 part;
	// A minimized window has a scale of 0.
	if (!text.is_empty() && font.is_valid() && to_screen.is_finite() && !Math::is_zero_approx(to_screen.determinant())) {
		part = _get_visible_part();
	}
	if (!part.has_area() || _is_credit_shown_by_another(part)) {
		if (credit_layer) {
			credit_layer->hide();
		}
		credit_part = Rect2();
		credit_rect = Rect2();
		return;
	}

	if (!credit_layer) {
		credit_layer = memnew(CanvasLayer);
		credit_layer->set_layer(RSE::CANVAS_LAYER_MAX);
		credit_item = memnew(Node2D);
		credit_item->connect(SceneStringName(draw), callable_mp(this, &OpenStreetMap2D::_draw_credit));
		credit_layer->add_child(credit_item);
		add_child(credit_layer, false, INTERNAL_MODE_BACK);
	}
	// It grows with a stretched window as the rest of the game, but never shrinks with it: it has to be readable.
	// The zoom of the 2D editor does not count.
	const float stretch = MAX(1.0f, float((to_screen * viewport->get_global_canvas_transform().affine_inverse()).get_scale().x));
	const Transform2D layer_transform = to_screen.affine_inverse() * Transform2D().scaled(Vector2(stretch, stretch));
	if (credit_layer->get_transform() != layer_transform) {
		credit_layer->set_transform(layer_transform);
	}
	credit_layer->show();
	part = Rect2(part.position / stretch, part.size / stretch);
	if (text == credit_text && part == credit_part && stretch == credit_scale) {
		return;
	}
	credit_text = text;
	credit_part = part;
	credit_scale = stretch;

	// In a small part it needs several lines.
	credit_lines.instantiate();
	credit_lines->add_string(text, font, CREDIT_FONT_SIZE);
	credit_lines->set_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	credit_lines->set_break_flags(TextServer::BREAK_MANDATORY | TextServer::BREAK_WORD_BOUND | TextServer::BREAK_ADAPTIVE);
	credit_lines->set_width(MAX(1.0f, float(part.size.x - CREDIT_MARGIN.x * 2)));
	credit_rect.size = (credit_lines->get_size() + CREDIT_MARGIN * 2).ceil();
	credit_rect.position = part.get_end() - credit_rect.size;
	credit_item->queue_redraw();
}

void OpenStreetMap2D::_draw_credit() {
	if (!credit_rect.has_area()) {
		return;
	}
	credit_item->draw_rect(credit_rect, Color(0, 0, 0, 0.5));
	// The lines stand at the right of their full width, which can be wider than the text.
	const Vector2 lines_position(credit_part.get_end().x - CREDIT_MARGIN.x - credit_lines->get_width(), credit_rect.position.y + CREDIT_MARGIN.y);
	// Not the oversampling of the viewport: in the editor it follows the zoom.
	const Transform2D to_pixels = get_viewport()->get_stretch_transform() * get_viewport()->get_global_canvas_transform() * credit_layer->get_transform();
	credit_lines->draw(credit_item->get_canvas_item(), lines_position, Color(1, 1, 1), Color(1, 1, 1), to_pixels.get_scale().x);
}

void OpenStreetMap2D::update_view() {
	if (!is_inside_tree()) {
		return;
	}
	_update_credit();
	if (map.is_null() || map->get_feature_count() == 0 || !is_visible_in_tree()) {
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
	HashMap<Vector2i, OpenStreetMapSquare> &new_ones = _get_new_squares();
	if (_update_hidden_rules(zoom)) {
		for (KeyValue<Vector2i, OpenStreetMapSquare> &E : new_ones) {
			_update_square_colors(E.value);
		}
	}
	if (!outdated) {
		drawn_bounds = map->get_bounds();
		drawn_background = get_category_color(COLOR_CATEGORY_BACKGROUND);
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
	if (is_first_view || new_squares != near_squares) {
		near_squares = new_squares;
		waiting_squares.clear();
		for (int y = near_squares.position.y; y < near_squares.get_end().y; y++) {
			for (int x = near_squares.position.x; x < near_squares.get_end().x; x++) {
				if (!new_ones.has(Vector2i(x, y))) {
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
		if (!outdated) {
			drawn_squares = near_squares;
		}
		queue_redraw();
	}
	if (waiting_squares.is_empty() && !outdated) {
		return;
	}

	// The first picture may take longer, it is part of loading. After that a moving camera must not jerk.
	// In the editor a change of a width is seen at once.
	const bool may_wait = is_first_view && (!outdated || Engine::get_singleton()->is_editor_hint());
	const uint64_t end = OS::get_singleton()->get_ticks_usec() + (may_wait ? 200000 : 4000);
	while (!waiting_squares.is_empty()) {
		OpenStreetMapSquare square;
		const Vector2i place = waiting_squares[waiting_squares.size() - 1];
		waiting_squares.resize(waiting_squares.size() - 1);
		square.x = place.x;
		square.y = place.y;
		builder->build(square);
		_update_square_colors(square);
		new_ones.insert(place, square);
		if (OS::get_singleton()->get_ticks_usec() >= end) {
			break;
		}
	}
	if (outdated && waiting_squares.is_empty()) {
		SWAP(squares, next_squares);
		next_squares.clear();
		outdated = false;
		drawn_squares = near_squares;
	}
	queue_redraw();
}

void OpenStreetMap2D::_draw_map() {
	if (map.is_null() || map->get_feature_count() == 0) {
		return;
	}
	const Rect2 bounds = outdated ? drawn_bounds : map->get_bounds();
	draw_rect(Rect2(bounds.position * pixels_per_meter, bounds.size * pixels_per_meter), outdated ? drawn_background : get_category_color(COLOR_CATEGORY_BACKGROUND));

	const Transform2D meters_to_pixels = Transform2D().scaled(Vector2(pixels_per_meter, pixels_per_meter));
	for (int y = drawn_squares.position.y; y < drawn_squares.get_end().y; y++) {
		for (int x = drawn_squares.position.x; x < drawn_squares.get_end().x; x++) {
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
			add_to_group(SNAME("_open_street_map_2d"));
			get_tree()->connect(SNAME("process_frame"), callable_mp(this, &OpenStreetMap2D::update_view));
		} break;

		case NOTIFICATION_EXIT_TREE: {
			remove_from_group(SNAME("_open_street_map_2d"));
			get_tree()->disconnect(SNAME("process_frame"), callable_mp(this, &OpenStreetMap2D::update_view));
		} break;

		case NOTIFICATION_DRAW: {
			_draw_map();
		} break;
	}
}

bool OpenStreetMap2D::_set(const StringName &p_name, const Variant &p_value) {
	const int category = _find_color_category(p_name);
	if (category < 0) {
		return false;
	}
	if (p_value.get_type() == Variant::NIL) {
		clear_color_override(ColorCategory(category));
		return true;
	}
	if (p_value.get_type() != Variant::COLOR) {
		return false;
	}
	set_color_override(ColorCategory(category), p_value);
	return true;
}

bool OpenStreetMap2D::_get(const StringName &p_name, Variant &r_ret) const {
	const int category = _find_color_category(p_name);
	if (category < 0) {
		return false;
	}
	const Color *color_override = _find_color_override(category);
	r_ret = color_override ? Variant(*color_override) : Variant();
	return true;
}

void OpenStreetMap2D::_get_property_list(List<PropertyInfo> *p_list) const {
	for (int i = 0; i < COLOR_CATEGORY_MAX; i++) {
		uint32_t usage = PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_CHECKABLE;
		if (_find_color_override(i)) {
			usage |= PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_CHECKED;
		}
		p_list->push_back(PropertyInfo(Variant::COLOR, PNAME("color_overrides") + String("/") + color_category_names[i], PROPERTY_HINT_NONE, "", usage));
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
	_style_changed();
}

void OpenStreetMap2D::set_pixels_per_meter(float p_pixels_per_meter) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_pixels_per_meter) || p_pixels_per_meter <= 0.0f, vformat("The pixels per meter must be a number above 0, not %s.", p_pixels_per_meter));
	if (pixels_per_meter == p_pixels_per_meter) {
		return;
	}
	pixels_per_meter = p_pixels_per_meter;
	queue_redraw(); // The meshes are in meters, so they stay.
}

void OpenStreetMap2D::set_color_override(ColorCategory p_category, const Color &p_color) {
	ERR_FAIL_INDEX_MSG(p_category, COLOR_CATEGORY_MAX, vformat("There is no color category %d.", int(p_category)));
	ERR_FAIL_COND_MSG(!Math::is_finite(p_color.r) || !Math::is_finite(p_color.g) || !Math::is_finite(p_color.b) || !Math::is_finite(p_color.a), "The color is not a finite number.");
	for (OpenStreetMapColorOverride &color_override : color_overrides) {
		if (color_override.category == p_category) {
			if (color_override.color != p_color) {
				color_override.color = p_color;
				_category_changed(p_category);
			}
			return;
		}
	}
	OpenStreetMapColorOverride color_override;
	color_override.category = p_category;
	color_override.color = p_color;
	color_overrides.push_back(color_override);
	_category_changed(p_category);
	notify_property_list_changed(); // It is saved from now on.
}

void OpenStreetMap2D::clear_color_override(ColorCategory p_category) {
	ERR_FAIL_INDEX_MSG(p_category, COLOR_CATEGORY_MAX, vformat("There is no color category %d.", int(p_category)));
	for (uint32_t i = 0; i < color_overrides.size(); i++) {
		if (color_overrides[i].category == p_category) {
			color_overrides.remove_at(i);
			_category_changed(p_category);
			notify_property_list_changed();
			return;
		}
	}
}

bool OpenStreetMap2D::has_color_override(ColorCategory p_category) const {
	ERR_FAIL_INDEX_V_MSG(p_category, COLOR_CATEGORY_MAX, false, vformat("There is no color category %d.", int(p_category)));
	return _find_color_override(p_category) != nullptr;
}

Color OpenStreetMap2D::get_category_color(ColorCategory p_category) const {
	ERR_FAIL_INDEX_V_MSG(p_category, COLOR_CATEGORY_MAX, Color(1, 1, 1, 0), vformat("There is no color category %d.", int(p_category)));
	const Color *color_override = _find_color_override(p_category);
	if (color_override) {
		return *color_override;
	}
	if (p_category == COLOR_CATEGORY_BACKGROUND) {
		return _get_used_style()->get_background_color();
	}
	const bool outline = p_category == COLOR_CATEGORY_ROAD_OUTLINES || p_category == COLOR_CATEGORY_BUILDING_OUTLINES;
	for (const Ref<OpenStreetMapStyleRule> &rule : _get_used_style()->get_rule_list()) {
		if (rule.is_null() || (outline && rule->get_outline_width() <= 0.0f)) {
			continue;
		}
		if (OpenStreetMapSquareBuilder::get_category(rule, outline) == p_category) {
			return outline ? rule->get_outline_color() : rule->get_color();
		}
	}
	return Color(1, 1, 1, 0); // Color.TRANSPARENT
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
	ClassDB::bind_method(D_METHOD("set_attribution_visible", "attribution_visible"), &OpenStreetMap2D::set_attribution_visible);
	ClassDB::bind_method(D_METHOD("is_attribution_visible"), &OpenStreetMap2D::is_attribution_visible);
	ClassDB::bind_method(D_METHOD("set_color_override", "category", "color"), &OpenStreetMap2D::set_color_override);
	ClassDB::bind_method(D_METHOD("clear_color_override", "category"), &OpenStreetMap2D::clear_color_override);
	ClassDB::bind_method(D_METHOD("has_color_override", "category"), &OpenStreetMap2D::has_color_override);
	ClassDB::bind_method(D_METHOD("get_category_color", "category"), &OpenStreetMap2D::get_category_color);
	ClassDB::bind_method(D_METHOD("map_to_global", "map_position"), &OpenStreetMap2D::map_to_global);
	ClassDB::bind_method(D_METHOD("global_to_map", "global_position"), &OpenStreetMap2D::global_to_map);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "map", PROPERTY_HINT_RESOURCE_TYPE, OpenStreetMap::get_class_static()), "set_map", "get_map");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "style", PROPERTY_HINT_RESOURCE_TYPE, OpenStreetMapStyle::get_class_static()), "set_style", "get_style");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pixels_per_meter", PROPERTY_HINT_RANGE, "0.01,100,0.01,or_greater,exp"), "set_pixels_per_meter", "get_pixels_per_meter");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "attribution_visible"), "set_attribution_visible", "is_attribution_visible");

	BIND_ENUM_CONSTANT(COLOR_CATEGORY_BACKGROUND);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_MAIN_ROADS);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_SIDE_STREETS);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_PATHS);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_ROAD_OUTLINES);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_BUILDINGS);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_BUILDING_OUTLINES);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_RAILS);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_WATER);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_RIVERS);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_GRASS);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_FOREST);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_FARMLAND);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_SAND);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_BUILT_UP_AREA);
	BIND_ENUM_CONSTANT(COLOR_CATEGORY_MAX);
}

OpenStreetMap2D::~OpenStreetMap2D() {
	if (builder) {
		memdelete(builder);
	}
}
