/**************************************************************************/
/*  chart.cpp                                                             */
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

#include "chart.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/chart_legend.h"
#include "scene/resources/style_box.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"

void Chart::_update_legends() {
	for (ChartLegend *legend : legends) {
		legend->_chart_changed();
	}
}

void Chart::_data_changed() {
	queue_redraw();
	queue_accessibility_update();
	update_configuration_warnings();
	_update_legends();
}

int Chart::_get_series_count() const {
	int count = 0;
	for (const Ref<ChartSeries> &entry : series) {
		count += entry.is_valid() ? 1 : 0;
	}
	return count;
}

int Chart::_get_series_number(int p_series) const {
	const int first = series.find(series[p_series]);
	int number = 0;
	for (int i = 0; i < first; i++) {
		number += series[i].is_valid() ? 1 : 0;
	}
	return number;
}

Color Chart::_get_color(int p_series) const {
	const Ref<ChartSeries> &entry = series[p_series];
	return entry->is_automatic_color() ? theme_cache.series_color[_get_series_number(p_series) % SERIES_COLOR_COUNT] : entry->get_color();
}

ChartSeries::Marker Chart::_get_marker(int p_series) const {
	const ChartSeries::Marker marker = series[p_series]->get_marker();
	if (marker != ChartSeries::MARKER_AUTOMATIC) {
		return marker;
	}
	if (_get_series_count() < 2) {
		return _get_single_marker();
	}
	return ChartSeries::Marker(ChartSeries::MARKER_CIRCLE + _get_series_number(p_series) % (ChartSeries::MARKER_MAX - ChartSeries::MARKER_CIRCLE));
}

String Chart::_format_number(double p_value) {
	const String text = String::num(p_value).trim_suffix(".0"); // 160, not 160.0.
	return text == "-0" ? "0" : text;
}

String Chart::_format_point(const Hit &p_hit, const String &p_place) const {
	const Ref<ChartSeries> &entry = series[p_hit.series];
	const String text = vformat("%s (%s)", _format_value(entry->get_values()[p_hit.point]), p_place);
	return entry->get_title().is_empty() ? text : atr(entry->get_title()) + ": " + text;
}

String Chart::_get_series_text(int p_series) const {
	const Ref<ChartSeries> &entry = series[p_series];
	const PackedFloat64Array values = entry->get_values();
	int first = -1;
	int last = -1;
	double lowest = Math::INF;
	double highest = -Math::INF;
	for (const int i : entry->get_sorted_points()) {
		if (Math::is_finite(values[i])) {
			first = first < 0 ? i : first;
			last = i;
			lowest = MIN(lowest, values[i]);
			highest = MAX(highest, values[i]);
		}
	}
	const String title = atr(entry->get_title());
	if (first < 0) {
		return vformat(atr(ETR("%s: no data")), title);
	}
	return vformat(atr(ETR("%s: first %s, last %s, lowest %s, highest %s")), title, _format_value(values[first]), _format_value(values[last]), _format_value(lowest), _format_value(highest));
}

String Chart::_get_accessibility_name() const {
	PackedStringArray texts;
	const String name = Control::_get_accessibility_name();
	if (!name.is_empty()) {
		texts.push_back(name);
	}
	for (int i = 0; i < series.size(); i++) {
		if (series[i].is_valid() && series.find(series[i]) == i) {
			texts.push_back(_get_series_text(i));
		}
	}
	return String(". ").join(texts);
}

void Chart::_draw_marker(CanvasItem *p_item, const Point2 &p_center, ChartSeries::Marker p_marker, real_t p_size, const Color &p_color) {
	if (p_size <= 0) {
		return;
	}
	const real_t half = p_size * 0.5;
	const real_t tip = p_size * 0.625; // A triangle and a diamond look as large as a square only when they are a bit wider.
	switch (p_marker) {
		case ChartSeries::MARKER_CIRCLE: {
			p_item->draw_circle(p_center, half, p_color, true, -1.0, true);
		} break;
		case ChartSeries::MARKER_SQUARE: {
			p_item->draw_rect(Rect2(p_center - Size2(half, half), Size2(p_size, p_size)), p_color);
		} break;
		case ChartSeries::MARKER_TRIANGLE: {
			p_item->draw_colored_polygon({ p_center + Vector2(0, -tip), p_center + Vector2(tip, half), p_center + Vector2(-tip, half) }, p_color);
		} break;
		case ChartSeries::MARKER_DIAMOND: {
			p_item->draw_colored_polygon({ p_center + Vector2(0, -tip), p_center + Vector2(tip, 0), p_center + Vector2(0, tip), p_center + Vector2(-tip, 0) }, p_color);
		} break;
		default:
			break;
	}
}

Size2 Chart::_get_legend_sign_size() const {
	const real_t scale = get_theme_default_base_scale();
	const real_t side = MAX(Math::round(16 * scale), _get_marker_size() * 1.25);
	return Size2(_get_legend_sign() == LEGEND_SIGN_LINE ? side + Math::round(8 * scale) : side, side);
}

void Chart::_draw_legend_sign(CanvasItem *p_item, const Rect2 &p_rect, int p_series) const {
	const Color color = _get_color(p_series);
	const ChartSeries::Marker marker = _get_marker(p_series);
	const Point2 center = p_rect.get_center();
	const real_t thickness = Math::round(2 * get_theme_default_base_scale());
	switch (_get_legend_sign()) {
		case LEGEND_SIGN_LINE: {
			p_item->draw_rect(Rect2(p_rect.position.x, center.y - thickness * 0.5, p_rect.size.x, thickness), color);
			_draw_marker(p_item, center, marker, _get_marker_size(), color);
		} break;
		case LEGEND_SIGN_MARKER: {
			if (marker == ChartSeries::MARKER_NONE) {
				_draw_marker(p_item, center, ChartSeries::MARKER_SQUARE, thickness, color);
			} else {
				_draw_marker(p_item, center, marker, _get_marker_size(), color);
			}
		} break;
		case LEGEND_SIGN_SQUARE: {
			p_item->draw_rect(p_rect, color);
			_draw_marker(p_item, center, marker, _get_marker_size(), _get_inner_marker_color());
		} break;
	}
}

void Chart::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			RID ae = get_accessibility_element();
			ERR_FAIL_COND(ae.is_null());
			AccessibilityServer::get_singleton()->update_set_role(ae, AccessibilityServerEnums::AccessibilityRole::ROLE_IMAGE);
		} break;

		case NOTIFICATION_DRAW: {
			draw_style_box(theme_cache.panel, Rect2(Point2(), get_size()));
			hovered = mouse_inside ? _find_point(mouse_position) : Hit(); // The data may have changed under the mouse.
			_draw_chart();
		} break;

		case NOTIFICATION_MOUSE_EXIT: {
			mouse_inside = false;
			if (hovered.is_valid()) {
				queue_redraw();
			}
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			queue_redraw();
			queue_accessibility_update();
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			queue_redraw();
			_update_legends();
		} break;
	}
}

void Chart::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());

	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid() && motion->get_device() != InputEvent::DEVICE_ID_EMULATION) { // A finger has no place to rest.
		mouse_inside = true;
		mouse_position = motion->get_position();
		if (_find_point(mouse_position) != hovered) {
			queue_redraw();
		}
	}
}

String Chart::get_tooltip(const Point2 &p_pos) const {
	const String text = Control::get_tooltip(p_pos);
	if (!text.is_empty()) {
		return text;
	}
	const Hit hit = _find_point(p_pos);
	return hit.is_valid() ? _get_point_text(hit) : String();
}

void Chart::set_series(const TypedArray<ChartSeries> &p_series) {
	ERR_MAIN_THREAD_GUARD;
	const Callable changed = callable_mp(this, &Chart::_data_changed);
	for (const Ref<ChartSeries> &entry : series) {
		if (entry.is_valid()) {
			entry->disconnect_changed(changed);
		}
	}
	series.clear();
	for (int i = 0; i < p_series.size(); i++) {
		const Ref<ChartSeries> entry = p_series[i];
		series.push_back(entry);
		if (entry.is_valid()) {
			entry->connect_changed(changed, CONNECT_REFERENCE_COUNTED); // The same series may be there twice.
		}
	}
	_data_changed();
}

TypedArray<ChartSeries> Chart::get_series() const {
	TypedArray<ChartSeries> list;
	for (const Ref<ChartSeries> &entry : series) {
		list.push_back(entry);
	}
	return list;
}

void Chart::add_series(const Ref<ChartSeries> &p_series) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_COND_MSG(p_series.is_null(), "Cannot add an empty series to a chart.");
	ERR_FAIL_COND_MSG(series.has(p_series), "The chart has this series already.");
	series.push_back(p_series);
	p_series->connect_changed(callable_mp(this, &Chart::_data_changed), CONNECT_REFERENCE_COUNTED);
	_data_changed();
}

void Chart::remove_series(const Ref<ChartSeries> &p_series) {
	ERR_MAIN_THREAD_GUARD;
	ERR_FAIL_COND_MSG(p_series.is_null(), "Cannot remove an empty series from a chart.");
	const int index = series.find(p_series);
	ERR_FAIL_COND_MSG(index < 0, "The chart does not have this series.");
	p_series->disconnect_changed(callable_mp(this, &Chart::_data_changed));
	series.remove_at(index);
	_data_changed();
}

Color Chart::get_series_color(const Ref<ChartSeries> &p_series) const {
	ERR_READ_THREAD_GUARD_V(Color(1, 1, 1));
	ERR_FAIL_COND_V_MSG(p_series.is_null(), Color(1, 1, 1), "An empty series has no color.");
	const int index = series.find(p_series);
	ERR_FAIL_COND_V_MSG(index < 0, Color(1, 1, 1), "The chart does not have this series.");
	return _get_color(index);
}

Ref<ChartSeries> Chart::get_series_at_position(const Point2 &p_position) const {
	ERR_READ_THREAD_GUARD_V(Ref<ChartSeries>());
	ERR_FAIL_COND_V_MSG(!p_position.is_finite(), Ref<ChartSeries>(), "The position must be finite.");
	const Hit hit = _find_point(p_position);
	return hit.is_valid() ? series[hit.series] : Ref<ChartSeries>();
}

void Chart::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_series", "series"), &Chart::set_series);
	ClassDB::bind_method(D_METHOD("get_series"), &Chart::get_series);
	ClassDB::bind_method(D_METHOD("add_series", "series"), &Chart::add_series);
	ClassDB::bind_method(D_METHOD("remove_series", "series"), &Chart::remove_series);
	ClassDB::bind_method(D_METHOD("get_series_color", "series"), &Chart::get_series_color);
	ClassDB::bind_method(D_METHOD("get_series_at_position", "position"), &Chart::get_series_at_position);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "series", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("ChartSeries")), "set_series", "get_series");

	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_COLOR, Chart, series_color[0], "series_1_color");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_COLOR, Chart, series_color[1], "series_2_color");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_COLOR, Chart, series_color[2], "series_3_color");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_COLOR, Chart, series_color[3], "series_4_color");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_COLOR, Chart, series_color[4], "series_5_color");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_COLOR, Chart, series_color[5], "series_6_color");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_COLOR, Chart, series_color[6], "series_7_color");
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_COLOR, Chart, series_color[7], "series_8_color");
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, Chart, font_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_STYLEBOX, Chart, panel);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT, Chart, font);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, Chart, font_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, Chart, marker_size);
}

Chart::~Chart() {
	for (ChartLegend *legend : legends) {
		legend->_chart_deleted();
	}
}
