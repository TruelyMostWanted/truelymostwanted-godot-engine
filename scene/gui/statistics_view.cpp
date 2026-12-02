/**************************************************************************/
/*  statistics_view.cpp                                                   */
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

#include "statistics_view.h"

#include "core/object/callable_mp.h"
#include "scene/main/statistics_server.h"

void StatisticsView::_rebuild() {
	rows.clear();
	TypedArray<Dictionary> values;
	StatisticsServer *server = StatisticsServer::get_singleton();
	if (server) {
		const TypedArray<StringName> ids = server->get_statistic_ids();
		for (int i = 0; i < ids.size(); i++) {
			const StringName id = ids[i];
			const String display_name = server->get_statistic(id)->get_display_name();
			Dictionary row;
			row["name"] = display_name.is_empty() ? String(id) : atr(display_name);
			row["value"] = server->get_value(id);
			values.push_back(row);
			rows.insert(id, i);
		}
	}
	statistics->set_rows(values);
}

void StatisticsView::_statistic_changed(const StringName &p_id, const Variant &p_old_value, const Variant &p_new_value, bool p_from_sync) {
	const int *row = rows.getptr(p_id);
	if (row) {
		statistics->set_cell(*row, 1, p_new_value);
	}
}

void StatisticsView::_validate_property(PropertyInfo &p_property) const {
	// The view fills its own table: neither edited nor stored in the scene.
	if (p_property.name == "table" || p_property.name == "editable") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void StatisticsView::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			StatisticsServer *server = StatisticsServer::get_singleton();
			if (server) {
				server->connect(SNAME("statistic_changed"), callable_mp(this, &StatisticsView::_statistic_changed));
				server->connect(SNAME("statistics_loaded"), callable_mp(this, &StatisticsView::_rebuild).unbind(1));
				server->connect(SNAME("statistics_unloaded"), callable_mp(this, &StatisticsView::_rebuild).unbind(1));
				server->connect(SNAME("loaded"), callable_mp(this, &StatisticsView::_rebuild));
			}
			_rebuild();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			StatisticsServer *server = StatisticsServer::get_singleton();
			if (server) {
				server->disconnect(SNAME("statistic_changed"), callable_mp(this, &StatisticsView::_statistic_changed));
				server->disconnect(SNAME("statistics_loaded"), callable_mp(this, &StatisticsView::_rebuild).unbind(1));
				server->disconnect(SNAME("statistics_unloaded"), callable_mp(this, &StatisticsView::_rebuild).unbind(1));
				server->disconnect(SNAME("loaded"), callable_mp(this, &StatisticsView::_rebuild));
			}
		} break;
		case NOTIFICATION_TRANSLATION_CHANGED: {
			if (is_inside_tree()) {
				_rebuild();
			}
		} break;
	}
}

String StatisticsView::_get_column_title(int p_column) const {
	return p_column == 0 ? atr(TTRC("Name")) : atr(TTRC("Value"));
}

StatisticsView::StatisticsView() {
	statistics.instantiate();
	statistics->set_table_name(SNAME("statistics"));
	statistics->set_row_name(SNAME("statistic"));
	statistics->add_column(SNAME("name"), Variant::STRING);
	statistics->add_column(SNAME("value"));
	set_table(statistics);
	set_column_expand(0, true); // The name takes the free width, the value fits its content (numbers align right).
	set_editable(false);
	set_column_types_visible(false);
	set_row_header(ROW_HEADER_NONE);
}
