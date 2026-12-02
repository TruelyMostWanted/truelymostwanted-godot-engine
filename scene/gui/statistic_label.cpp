/**************************************************************************/
/*  statistic_label.cpp                                                   */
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

#include "statistic_label.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/statistics_server.h"

void StatisticLabel::_update_text() {
	StatisticsServer *server = StatisticsServer::get_singleton();
	String name_text = statistic;
	String value_text;
	if (server && server->has_statistic(statistic)) {
		const Ref<Statistic> definition = server->get_statistic(statistic);
		if (!definition->get_display_name().is_empty()) {
			name_text = atr(definition->get_display_name());
		}
		value_text = server->get_value(statistic);
	}
	Dictionary values;
	values["name"] = name_text;
	values["value"] = value_text;
	set_text(format.format(values));
}

void StatisticLabel::_statistic_changed(const StringName &p_id, const Variant &p_old_value, const Variant &p_new_value, bool p_from_sync) {
	if (p_id == statistic) {
		_update_text();
	}
}

void StatisticLabel::_validate_property(PropertyInfo &p_property) const {
	// The text comes from the statistic: neither edited nor stored in the scene.
	if (p_property.name == "text") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void StatisticLabel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			StatisticsServer *server = StatisticsServer::get_singleton();
			if (server) {
				server->connect(SNAME("statistic_changed"), callable_mp(this, &StatisticLabel::_statistic_changed));
				server->connect(SNAME("statistics_loaded"), callable_mp(this, &StatisticLabel::_update_text).unbind(1));
				server->connect(SNAME("statistics_unloaded"), callable_mp(this, &StatisticLabel::_update_text).unbind(1));
				server->connect(SNAME("loaded"), callable_mp(this, &StatisticLabel::_update_text));
			}
			_update_text();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			StatisticsServer *server = StatisticsServer::get_singleton();
			if (server) {
				server->disconnect(SNAME("statistic_changed"), callable_mp(this, &StatisticLabel::_statistic_changed));
				server->disconnect(SNAME("statistics_loaded"), callable_mp(this, &StatisticLabel::_update_text).unbind(1));
				server->disconnect(SNAME("statistics_unloaded"), callable_mp(this, &StatisticLabel::_update_text).unbind(1));
				server->disconnect(SNAME("loaded"), callable_mp(this, &StatisticLabel::_update_text));
			}
		} break;
		case NOTIFICATION_TRANSLATION_CHANGED: {
			if (is_inside_tree()) {
				_update_text();
			}
		} break;
	}
}

void StatisticLabel::set_statistic(const StringName &p_statistic) {
	statistic = p_statistic;
	if (is_inside_tree()) {
		_update_text();
	}
}

void StatisticLabel::set_format(const String &p_format) {
	format = p_format;
	if (is_inside_tree()) {
		_update_text();
	}
}

void StatisticLabel::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_statistic", "statistic"), &StatisticLabel::set_statistic);
	ClassDB::bind_method(D_METHOD("get_statistic"), &StatisticLabel::get_statistic);
	ClassDB::bind_method(D_METHOD("set_format", "format"), &StatisticLabel::set_format);
	ClassDB::bind_method(D_METHOD("get_format"), &StatisticLabel::get_format);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "statistic"), "set_statistic", "get_statistic");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "format"), "set_format", "get_format");
}
