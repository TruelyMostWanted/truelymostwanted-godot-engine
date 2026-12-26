/**************************************************************************/
/*  pie_chart.cpp                                                         */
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

#include "pie_chart.h"

#include "core/object/class_db.h"
#include "scene/resources/style_box.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"

void PieChart::_layout_changed() {
	slices_dirty = true;
	queue_redraw();
}

void PieChart::_data_changed() {
	slices_dirty = true;
	Chart::_data_changed();
}

String PieChart::_format_value(double p_value) const {
	return atr(prefix) + _format_number(p_value) + atr(suffix);
}

String PieChart::_get_share_text(double p_share) const {
	return p_share < 0.01 ? String("<1%") : itos(Math::round(p_share * 100.0)) + "%";
}

String PieChart::_get_slice_text(int p_series) const {
	switch (slice_label) {
		case SLICE_LABEL_PERCENT:
			return _get_share_text(slices[p_series].share);
		case SLICE_LABEL_VALUE:
			return _format_value(slices[p_series].sum);
		case SLICE_LABEL_TITLE:
			return atr(_get_series_list()[p_series]->get_title());
		default:
			return String();
	}
}

// Returns the sum of all slices.
double PieChart::_update_sums() const {
	const double limit = 1e300; // The sums must stay finite numbers.
	const Vector<Ref<ChartSeries>> &list = _get_series_list();
	slices.clear();
	slices.resize(list.size());
	slice_count = 0;
	double total = 0.0;
	for (int i = 0; i < list.size(); i++) {
		if (list[i].is_null()) {
			continue;
		}
		double &sum = slices[i].sum;
		for (const double value : list[i]->get_values()) {
			if (Math::is_finite(value)) {
				sum = CLAMP(sum + value, -limit, limit);
			}
		}
		if (sum > 0.0) {
			slice_count++;
			total += sum;
		}
	}
	for (Slice &slice : slices) {
		slice.share = slice.sum > 0.0 ? slice.sum / total : 0.0;
	}
	return total;
}

// The circle gets what the widest text leaves on each side.
void PieChart::_update_radius() const {
	const Size2 size = get_size();
	const real_t scale = get_theme_default_base_scale();
	const Ref<StyleBox> panel = _get_panel();
	const auto get_margin = [&](Side p_side) { return panel.is_valid() ? panel->get_margin(p_side) : 0; };
	center = size * 0.5;
	Vector2 room = center - Vector2(MAX(get_margin(SIDE_LEFT), get_margin(SIDE_RIGHT)), MAX(get_margin(SIDE_TOP), get_margin(SIDE_BOTTOM))) - Vector2(4, 4) * scale;
	const Ref<Font> font = _get_font();
	if (slice_label != SLICE_LABEL_NONE && font.is_valid()) {
		real_t widest = 0;
		for (uint32_t i = 0; i < slices.size(); i++) {
			if (slices[i].share > 0.0) {
				slices[i].text = _get_slice_text(i);
				slices[i].text_rect.size = font->get_string_size(slices[i].text, HORIZONTAL_ALIGNMENT_LEFT, -1, _get_font_size());
				widest = MAX(widest, slices[i].text_rect.size.x);
			}
		}
		// A very long text does not press the circle together. It is left out instead.
		room = (room - Vector2(widest + 4 * scale, font->get_height(_get_font_size()))).max(room * 0.4);
	}
	radius = MAX(MIN(room.x, room.y), 1);
}

void PieChart::_update_angles(double p_total) const {
	if (slice_count == 0) {
		return;
	}
	const real_t scale = get_theme_default_base_scale();
	const real_t half_gap = MAX(theme_cache.slice_separation, 0) * 0.5;
	// A tiny slice keeps 2 pixels at the edge, and the others share the rest.
	const double smallest = MIN((2 * scale + MIN(half_gap, scale)) / radius, Math::TAU / slice_count);
	double free_sum = p_total;
	double free_angle = Math::TAU;
	const auto get_span = [&](const Slice &p_slice) {
		return free_sum > 0.0 ? p_slice.sum / free_sum * free_angle : smallest;
	};
	for (bool changed = slice_count > 1; changed;) {
		changed = false;
		for (Slice &slice : slices) {
			if (slice.share > 0.0 && !slice.tiny && get_span(slice) < smallest) {
				slice.tiny = true;
				free_sum -= slice.sum;
				free_angle -= smallest;
				changed = true;
			}
		}
	}

	double angle = Math::deg_to_rad(start_angle_degrees);
	for (Slice &slice : slices) {
		if (slice.share <= 0.0) {
			continue;
		}
		slice.span = slice.tiny ? smallest : get_span(slice);
		slice.from = counterclockwise ? angle - slice.span : angle;
		angle += counterclockwise ? -slice.span : slice.span;
		if (slice_count > 1) {
			slice.gap = CLAMP((slice.span * radius - 2 * scale) * 0.5, 0, half_gap);
		}
	}
	for (Slice &slice : slices) {
		slice.tiny = slice.tiny || slice.share < 0.01;
	}
}

// The largest slices first. A text that would overlap another one is left out.
void PieChart::_update_texts() const {
	struct LargestFirst {
		const LocalVector<Slice> *list = nullptr;
		bool operator()(int p_a, int p_b) const {
			const double a = (*list)[p_a].share;
			const double b = (*list)[p_b].share;
			return a == b ? p_a < p_b : a > b;
		}
	};
	LocalVector<int> order;
	for (uint32_t i = 0; i < slices.size(); i++) {
		if (!slices[i].text.is_empty()) {
			order.push_back(i);
		}
	}
	SortArray<int, LargestFirst> sorter;
	sorter.compare.list = &slices;
	sorter.sort(order.ptr(), order.size());

	const real_t scale = get_theme_default_base_scale();
	for (uint32_t i = 0; i < order.size(); i++) {
		Slice &slice = slices[order[i]];
		Rect2 &rect = slice.text_rect;
		const Vector2 direction = _get_direction(slice.get_middle());
		rect.position.x = center.x + direction.x * (radius + 8 * scale);
		if (Math::abs(direction.x) < 0.2) { // Above and below the circle, in the middle.
			rect.position.x -= rect.size.x * 0.5;
		} else if (direction.x < 0) {
			rect.position.x -= rect.size.x;
		}
		rect.position.y = center.y + direction.y * (radius + 4 * scale + rect.size.y * 0.5) - rect.size.y * 0.5;
		rect.position = rect.position.round();
		bool fits = Rect2(Point2(), get_size()).encloses(rect);
		for (uint32_t j = 0; j < i; j++) {
			const Slice &other = slices[order[j]];
			fits = fits && (other.text.is_empty() || !other.text_rect.intersects(rect));
		}
		if (!fits) {
			slice.text = String();
		}
	}
}

const LocalVector<PieChart::Slice> &PieChart::_get_slices() const {
	if (slices_dirty) {
		slices_dirty = false;
		const double total = _update_sums();
		_update_radius();
		_update_angles(total);
		_update_texts();
	}
	return slices;
}

Point2 PieChart::_get_center() const {
	_get_slices();
	return center;
}

real_t PieChart::_get_radius() const {
	_get_slices();
	return radius;
}

// Where both sides of a slice meet, with a gap to both neighbors.
double PieChart::_get_apex_distance(double p_gap, double p_span) {
	return p_gap / MAX(Math::sin(p_span * 0.5), p_span > Math::PI ? 0.5 : 0.001);
}

// `p_count` places along the outer edge, then the same number back along the inner one.
Vector<Point2> PieChart::_get_outline(const Slice &p_slice, real_t p_inset, int p_count) const {
	const real_t inner_radius = _get_inner_radius();
	const real_t edge = MIN(MIN(p_slice.gap, get_theme_default_base_scale()), (radius - inner_radius) * 0.25) + p_inset; // A large gap does not make the circle smaller.
	const real_t gap = p_slice.gap + p_inset;
	const real_t inner = inner_radius > 0 ? inner_radius + edge : 0;
	const real_t outer = MAX(radius - edge, inner);
	const auto get_shift = [&](real_t p_radius) { return Math::asin(CLAMP(double(gap / p_radius), -1.0, 1.0)); };
	const double outer_shift = outer > 0 ? get_shift(outer) : 0.0;
	const double inner_shift = inner > 0 ? get_shift(inner) : 0.0;
	const bool pointed = inner <= 0 || inner_shift >= p_slice.span * 0.5;
	const Point2 apex = center + _get_direction(p_slice.get_middle()) * _get_apex_distance(gap, p_slice.span);

	Vector<Point2> outline;
	outline.resize(p_count * 2);
	Point2 *places = outline.ptrw();
	const double to = p_slice.from + p_slice.span;
	for (int i = 0; i < p_count; i++) {
		const double weight = double(i) / (p_count - 1);
		places[i] = center + _get_direction(Math::lerp(p_slice.from + outer_shift, to - outer_shift, weight)) * outer;
		places[p_count * 2 - 1 - i] = pointed ? apex : center + _get_direction(Math::lerp(p_slice.from + inner_shift, to - inner_shift, weight)) * inner;
	}
	return outline;
}

void PieChart::_draw_slice(const Slice &p_slice, const Color &p_color) {
	const int count = MAX(int(Math::ceil(p_slice.span * radius * 0.5)), 1) + 1;
	const int size = count * 2;
	Vector<Point2> places = _get_outline(p_slice, 0.5, count);
	places.append_array(_get_outline(p_slice, -0.5, count)); // One pixel in which the slice fades out.
	Vector<Color> colors;
	colors.resize(places.size());
	Color *colors_ptr = colors.ptrw();
	for (int i = 0; i < places.size(); i++) {
		colors_ptr[i] = i < size ? p_color : Color(p_color, 0);
	}
	Vector<int> indices;
	const auto add_square = [&](int p_a, int p_b, int p_c, int p_d) {
		for (const int index : { p_a, p_b, p_c, p_a, p_c, p_d }) {
			indices.push_back(index);
		}
	};
	for (int i = 0; i + 1 < count; i++) {
		add_square(i, i + 1, size - 2 - i, size - 1 - i);
	}
	for (int i = 0; i < size; i++) {
		const int next = (i + 1) % size;
		add_square(i, next, size + next, size + i);
	}
	RenderingServer::get_singleton()->canvas_item_add_triangle_array(get_canvas_item(), indices, places, colors);
}

// One slice alone, or none.
void PieChart::_draw_circle(const Color &p_color) {
	const real_t inner_radius = _get_inner_radius();
	if (inner_radius > 0) {
		draw_circle(center, (radius + inner_radius) * 0.5, p_color, false, radius - inner_radius, true);
	} else {
		draw_circle(center, radius, p_color, true, -1.0, true);
	}
}

Point2 PieChart::_get_marker_place(const Slice &p_slice) const {
	const real_t inner_radius = _get_inner_radius();
	if (p_slice.share <= 0.0 || (slice_count == 1 && inner_radius <= 0)) {
		return center;
	}
	return center + _get_direction(p_slice.get_middle()) * (inner_radius > 0 ? (radius + inner_radius) * 0.5 : radius * 0.66);
}

bool PieChart::_has_marker_room(const Slice &p_slice) const {
	const real_t scale = get_theme_default_base_scale();
	const real_t marker_size = _get_marker_size() * 1.25; // The widest one.
	const real_t distance = _get_marker_place(p_slice).distance_to(center);
	const bool is_wide = slice_count == 1 || p_slice.span * distance >= marker_size + 4 * scale;
	return p_slice.share > 0.0 && is_wide && radius - _get_inner_radius() >= marker_size + 2 * scale;
}

void PieChart::_draw_chart() {
	const LocalVector<Slice> &list = _get_slices();
	if (slice_count == 0) {
		_draw_circle(theme_cache.empty_color);
		return;
	}
	const Ref<Font> font = _get_font();
	for (uint32_t i = 0; i < list.size(); i++) {
		const Slice &slice = list[i];
		if (slice.share <= 0.0) {
			continue;
		}
		if (slice_count == 1) {
			_draw_circle(_get_color(i));
		} else {
			_draw_slice(slice, _get_color(i));
		}
		if (_has_marker_room(slice)) {
			_draw_marker(this, _get_marker_place(slice), _get_marker(i), _get_marker_size(), theme_cache.marker_color);
		}
		if (!slice.text.is_empty()) {
			const Point2 place = slice.text_rect.position + Vector2(0, Math::round(font->get_ascent(_get_font_size())));
			draw_string(font, place, slice.text, HORIZONTAL_ALIGNMENT_LEFT, -1, _get_font_size(), _get_font_color());
		}
	}
}

Chart::Hit PieChart::_find_point(const Point2 &p_position) const {
	Hit hit;
	const LocalVector<Slice> &list = _get_slices();
	const Vector2 offset = p_position - center;
	const double distance = offset.length();
	if (slice_count == 0 || distance > radius || distance < _get_inner_radius()) {
		return hit;
	}
	const double angle = Math::atan2(double(offset.x), double(-offset.y));
	double nearest = 4 * get_theme_default_base_scale(); // As far beside a tiny slice.
	bool tiny = false;
	for (uint32_t i = 0; i < list.size(); i++) {
		const Slice &slice = list[i];
		if (slice.share <= 0.0) {
			continue;
		}
		const double beyond = Math::abs(Math::angle_difference(slice.get_middle(), angle)) - slice.span * 0.5;
		const double beside = MAX(beyond, 0.0) * distance;
		if (slice.tiny && slice_count > 1) {
			if (beside <= nearest && distance >= _get_apex_distance(slice.gap, slice.span) - nearest) {
				nearest = beside;
				tiny = true;
				hit.series = i;
				hit.point = 0;
			}
		} else if (!tiny && (beyond <= 0.0 || slice_count == 1)) {
			hit.series = i;
			hit.point = 0;
		}
	}
	return hit;
}

String PieChart::_get_point_text(const Hit &p_hit) const {
	return _get_series_text(p_hit.series);
}

String PieChart::_get_series_text(int p_series) const {
	const Slice &slice = _get_slices()[p_series];
	const String title = atr(_get_series_list()[p_series]->get_title());
	String text = _format_value(slice.sum);
	if (slice.share > 0.0) {
		text += " (" + _get_share_text(slice.share) + ")";
	}
	return title.is_empty() ? text : title + ": " + text;
}

void PieChart::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_RESIZED:
		case NOTIFICATION_THEME_CHANGED:
		case NOTIFICATION_TRANSLATION_CHANGED: {
			slices_dirty = true;
		} break;
	}
}

PackedStringArray PieChart::get_configuration_warnings() const {
	PackedStringArray warnings = Chart::get_configuration_warnings();
	const LocalVector<Slice> &list = _get_slices();
	for (uint32_t i = 0; i < list.size(); i++) {
		const Ref<ChartSeries> &entry = _get_series_list()[i];
		if (entry.is_null()) {
			continue;
		}
		if (entry->get_curve().is_valid()) {
			warnings.push_back(vformat(RTR("Series %d shows a Curve. A PieChart uses the sum of its points instead."), i));
		}
		if (list[i].sum < 0.0) {
			const String name = entry->get_title().is_empty() ? itos(i) : vformat("%d (%s)", i, entry->get_title());
			warnings.push_back(vformat(RTR("The sum of series %s is %s. A PieChart cannot show a share below 0."), name, _format_number(list[i].sum)));
		}
	}
	return warnings;
}

void PieChart::set_start_angle_degrees(double p_start_angle_degrees) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_COND_MSG(!Math::is_finite(p_start_angle_degrees), "The start_angle_degrees must be a finite number.");
	const double angle = p_start_angle_degrees < 0.0 || p_start_angle_degrees > 360.0 ? Math::fposmod(p_start_angle_degrees, 360.0) : p_start_angle_degrees;
	if (start_angle_degrees != angle) {
		start_angle_degrees = angle;
		_layout_changed();
	}
}

void PieChart::set_counterclockwise(bool p_counterclockwise) {
	ERR_MAIN_THREAD_GUARD;
	if (counterclockwise != p_counterclockwise) {
		counterclockwise = p_counterclockwise;
		_layout_changed();
	}
}

void PieChart::set_inner_radius_ratio(double p_inner_radius_ratio) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_COND_MSG(Math::is_nan(p_inner_radius_ratio), "The inner_radius_ratio must be a number.");
	const double ratio = CLAMP(p_inner_radius_ratio, 0.0, 0.95);
	if (inner_radius_ratio != ratio) {
		inner_radius_ratio = ratio;
		_layout_changed();
	}
}

void PieChart::set_slice_label(SliceLabel p_slice_label) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_INDEX_MSG(p_slice_label, SLICE_LABEL_MAX, "The slice_label must be one of the values of SliceLabel.");
	if (slice_label != p_slice_label) {
		slice_label = p_slice_label;
		_layout_changed();
	}
}

void PieChart::set_prefix(const String &p_prefix) {
	ERR_MAIN_THREAD_GUARD;
	if (prefix != p_prefix) {
		prefix = p_prefix;
		_data_changed();
	}
}

void PieChart::set_suffix(const String &p_suffix) {
	ERR_MAIN_THREAD_GUARD;
	if (suffix != p_suffix) {
		suffix = p_suffix;
		_data_changed();
	}
}

Vector2 PieChart::get_slice_center(const Ref<ChartSeries> &p_series) const {
	ERR_READ_THREAD_GUARD_V(Vector2());
	ERR_FAIL_COND_V_MSG(p_series.is_null(), Vector2(), "An empty series has no slice.");
	const int index = _get_series_list().find(p_series);
	ERR_FAIL_COND_V_MSG(index < 0, Vector2(), "The chart does not have this series.");
	return _get_marker_place(_get_slices()[index]);
}

void PieChart::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_start_angle_degrees", "start_angle_degrees"), &PieChart::set_start_angle_degrees);
	ClassDB::bind_method(D_METHOD("get_start_angle_degrees"), &PieChart::get_start_angle_degrees);
	ClassDB::bind_method(D_METHOD("set_counterclockwise", "counterclockwise"), &PieChart::set_counterclockwise);
	ClassDB::bind_method(D_METHOD("is_counterclockwise"), &PieChart::is_counterclockwise);
	ClassDB::bind_method(D_METHOD("set_inner_radius_ratio", "inner_radius_ratio"), &PieChart::set_inner_radius_ratio);
	ClassDB::bind_method(D_METHOD("get_inner_radius_ratio"), &PieChart::get_inner_radius_ratio);
	ClassDB::bind_method(D_METHOD("set_slice_label", "slice_label"), &PieChart::set_slice_label);
	ClassDB::bind_method(D_METHOD("get_slice_label"), &PieChart::get_slice_label);
	ClassDB::bind_method(D_METHOD("set_prefix", "prefix"), &PieChart::set_prefix);
	ClassDB::bind_method(D_METHOD("get_prefix"), &PieChart::get_prefix);
	ClassDB::bind_method(D_METHOD("set_suffix", "suffix"), &PieChart::set_suffix);
	ClassDB::bind_method(D_METHOD("get_suffix"), &PieChart::get_suffix);
	ClassDB::bind_method(D_METHOD("get_slice_center", "series"), &PieChart::get_slice_center);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "slice_label", PROPERTY_HINT_ENUM, "None,Percent,Value,Title"), "set_slice_label", "get_slice_label");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "prefix"), "set_prefix", "get_prefix");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "suffix"), "set_suffix", "get_suffix");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "start_angle_degrees", PROPERTY_HINT_RANGE, "0,360,0.1,degrees"), "set_start_angle_degrees", "get_start_angle_degrees");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "counterclockwise"), "set_counterclockwise", "is_counterclockwise");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "inner_radius_ratio", PROPERTY_HINT_RANGE, "0,0.95,0.01"), "set_inner_radius_ratio", "get_inner_radius_ratio");

	BIND_ENUM_CONSTANT(SLICE_LABEL_NONE);
	BIND_ENUM_CONSTANT(SLICE_LABEL_PERCENT);
	BIND_ENUM_CONSTANT(SLICE_LABEL_VALUE);
	BIND_ENUM_CONSTANT(SLICE_LABEL_TITLE);
	BIND_ENUM_CONSTANT(SLICE_LABEL_MAX);

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, PieChart, marker_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, PieChart, empty_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, PieChart, slice_separation);
}
