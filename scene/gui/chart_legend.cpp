/**************************************************************************/
/*  chart_legend.cpp                                                      */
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

#include "chart_legend.h"

#include "core/object/class_db.h"
#include "scene/gui/chart.h"
#include "scene/resources/font.h"
#include "scene/theme/theme_db.h"
#include "servers/display/accessibility_server.h"

void ChartLegend::_chart_changed() {
	update_minimum_size();
	queue_redraw();
	update_configuration_warnings();
}

void ChartLegend::_chart_deleted() {
	chart_id = ObjectID();
	_chart_changed();
}

real_t ChartLegend::_get_title_offset() const {
	return get_chart()->_get_legend_sign_size().x + Math::round(8 * get_theme_default_base_scale());
}

LocalVector<ChartLegend::Entry> ChartLegend::_get_entries() const {
	LocalVector<Entry> entries;
	const Chart *chart = get_chart();
	if (!chart || theme_cache.font.is_null()) {
		return entries;
	}
	const real_t title_offset = _get_title_offset();
	const real_t height = MAX(theme_cache.font->get_height(theme_cache.font_size), chart->_get_legend_sign_size().y);
	const Vector<Ref<ChartSeries>> &series = chart->_get_series_list();
	Point2 position;
	for (int i = 0; i < series.size(); i++) {
		if (series[i].is_null() || series[i]->get_title().is_empty() || series.find(series[i]) != i) {
			continue;
		}
		Entry entry;
		entry.series = i;
		entry.title = atr(series[i]->get_title());
		const real_t title_width = theme_cache.font->get_string_size(entry.title, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size).x;
		entry.rect = Rect2(position, Size2(Math::ceil(title_offset + title_width), height));
		if (vertical) {
			position.y += height + MAX(theme_cache.v_separation, 0);
		} else {
			position.x += entry.rect.size.x + MAX(theme_cache.h_separation, 0);
		}
		entries.push_back(entry);
	}
	return entries;
}

void ChartLegend::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			RID ae = get_accessibility_element();
			ERR_FAIL_COND(ae.is_null());
			// The chart reads the titles already.
			AccessibilityServer::get_singleton()->update_set_flag(ae, AccessibilityServerEnums::AccessibilityFlags::FLAG_HIDDEN, true);
		} break;

		case NOTIFICATION_DRAW: {
			const Chart *chart = get_chart();
			if (!chart) {
				return;
			}
			const Size2 sign_size = chart->_get_legend_sign_size();
			const real_t title_offset = _get_title_offset();
			const bool rtl = is_layout_rtl();
			for (const Entry &entry : _get_entries()) {
				Rect2 rect = entry.rect;
				if (rtl) {
					rect.position.x = get_size().x - rect.get_end().x;
				}
				const real_t sign_x = rtl ? rect.get_end().x - sign_size.x : rect.position.x;
				const real_t title_x = rtl ? rect.position.x : rect.position.x + title_offset;
				chart->_draw_legend_sign(this, Rect2(Point2(sign_x, rect.position.y + Math::floor((rect.size.y - sign_size.y) * 0.5)), sign_size), entry.series);

				const real_t text_height = theme_cache.font->get_height(theme_cache.font_size);
				const real_t baseline = rect.position.y + (rect.size.y - text_height) * 0.5 + theme_cache.font->get_ascent(theme_cache.font_size);
				draw_string(theme_cache.font, Point2(title_x, baseline), entry.title, HORIZONTAL_ALIGNMENT_LEFT, -1, theme_cache.font_size, theme_cache.font_color);
			}
		} break;

		case NOTIFICATION_LAYOUT_DIRECTION_CHANGED:
		case NOTIFICATION_TRANSLATION_CHANGED:
		case NOTIFICATION_THEME_CHANGED: {
			update_minimum_size();
			queue_redraw();
		} break;
	}
}

Size2 ChartLegend::get_minimum_size() const {
	Size2 size;
	for (const Entry &entry : _get_entries()) {
		size = size.max(entry.rect.get_end());
	}
	return size;
}

PackedStringArray ChartLegend::get_configuration_warnings() const {
	PackedStringArray warnings = Control::get_configuration_warnings();
	if (!get_chart()) {
		warnings.push_back(RTR("No chart is set, so the legend is empty."));
	}
	return warnings;
}

void ChartLegend::set_chart(Chart *p_chart) {
	ERR_MAIN_THREAD_GUARD;
	Chart *old_chart = get_chart();
	if (old_chart == p_chart) {
		return;
	}
	if (old_chart) {
		old_chart->legends.erase(this);
	}
	chart_id = p_chart ? p_chart->get_instance_id() : ObjectID();
	if (p_chart) {
		p_chart->legends.insert(this);
	}
	_chart_changed();
}

Chart *ChartLegend::get_chart() const {
	return ObjectDB::get_instance<Chart>(chart_id);
}

void ChartLegend::set_vertical(bool p_vertical) {
	ERR_MAIN_THREAD_GUARD;
	if (vertical == p_vertical) {
		return;
	}
	vertical = p_vertical;
	update_minimum_size();
	queue_redraw();
}

void ChartLegend::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_chart", "chart"), &ChartLegend::set_chart);
	ClassDB::bind_method(D_METHOD("get_chart"), &ChartLegend::get_chart);
	ClassDB::bind_method(D_METHOD("set_vertical", "vertical"), &ChartLegend::set_vertical);
	ClassDB::bind_method(D_METHOD("is_vertical"), &ChartLegend::is_vertical);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "chart", PROPERTY_HINT_NODE_TYPE, "Chart"), "set_chart", "get_chart");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "vertical"), "set_vertical", "is_vertical");

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, ChartLegend, font_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT, ChartLegend, font);
	BIND_THEME_ITEM(Theme::DATA_TYPE_FONT_SIZE, ChartLegend, font_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, ChartLegend, h_separation);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, ChartLegend, v_separation);
}

ChartLegend::ChartLegend() {
	set_mouse_filter(MOUSE_FILTER_IGNORE);
}

ChartLegend::~ChartLegend() {
	Chart *chart = get_chart();
	if (chart) {
		chart->legends.erase(this);
	}
}
