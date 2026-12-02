/**************************************************************************/
/*  statistics.cpp                                                        */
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

#include "statistics.h"

#include "core/io/json.h"
#include "core/object/class_db.h"

void Statistics::set_id(const StringName &p_id) {
	id = p_id;
	emit_changed();
}

void Statistics::set_priority(int p_priority) {
	priority = p_priority;
	emit_changed();
}

void Statistics::set_entries(const TypedArray<Statistic> &p_entries) {
	entries = p_entries;
	emit_changed();
}

StringName Statistics::get_prefixed_id(const StringName &p_local_id) const {
	if (id == StringName()) {
		return p_local_id;
	}
	return StringName(String(id) + "/" + String(p_local_id));
}

Error Statistics::parse_json(const String &p_text) {
	Ref<JSON> json;
	json.instantiate();
	const Error error = json->parse(p_text);
	ERR_FAIL_COND_V_MSG(error != OK, error, "Statistics.parse_json(): the text is not valid JSON.");
	ERR_FAIL_COND_V_MSG(json->get_data().get_type() != Variant::DICTIONARY, ERR_PARSE_ERROR, "Statistics.parse_json(): the root must be an object.");
	const Dictionary root = json->get_data();

	TypedArray<Statistic> new_entries;
	const Array list = root.get("entries", Array());
	for (const Variant &item : list) {
		ERR_CONTINUE_MSG(item.get_type() != Variant::DICTIONARY, "Statistics.parse_json(): a statistic must be an object.");
		const Dictionary data = item;
		Ref<Statistic> statistic;
		statistic.instantiate();
		statistic->set_id(String(data.get("id", String())));
		statistic->set_display_name(data.get("display_name", String()));
		statistic->set_description(data.get("description", String()));
		const String type_name = String(data.get("value_type", "int")).to_lower();
		statistic->set_value_type(type_name == "float" ? Statistic::TYPE_FLOAT : Statistic::TYPE_INT);
		statistic->set_default_value(data.get("default_value", 0.0));
		statistic->set_min_value(data.get("min_value", -Math::INF));
		statistic->set_max_value(data.get("max_value", Math::INF));
		statistic->set_step(data.get("step", 0.0));
		statistic->set_increment_only(data.get("increment_only", false));
		new_entries.push_back(statistic);
	}

	id = String(root.get("id", String()));
	priority = root.get("priority", 0);
	entries = new_entries;
	emit_changed();
	return OK;
}

String Statistics::to_json() const {
	Dictionary root;
	root["id"] = String(id);
	root["priority"] = priority;
	Array list;
	for (const Variant &item : entries) {
		const Ref<Statistic> statistic = item;
		if (statistic.is_null()) {
			continue;
		}
		Dictionary data;
		data["id"] = String(statistic->get_id());
		data["display_name"] = statistic->get_display_name();
		data["description"] = statistic->get_description();
		data["value_type"] = statistic->get_value_type() == Statistic::TYPE_FLOAT ? "float" : "int";
		data["default_value"] = statistic->get_default_value();
		// JSON has no infinity: an open limit is left out.
		if (Math::is_finite(statistic->get_min_value())) {
			data["min_value"] = statistic->get_min_value();
		}
		if (Math::is_finite(statistic->get_max_value())) {
			data["max_value"] = statistic->get_max_value();
		}
		data["step"] = statistic->get_step();
		data["increment_only"] = statistic->is_increment_only();
		list.push_back(data);
	}
	root["entries"] = list;
	return JSON::stringify(root, "\t", false);
}

void Statistics::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_id", "id"), &Statistics::set_id);
	ClassDB::bind_method(D_METHOD("get_id"), &Statistics::get_id);
	ClassDB::bind_method(D_METHOD("set_priority", "priority"), &Statistics::set_priority);
	ClassDB::bind_method(D_METHOD("get_priority"), &Statistics::get_priority);
	ClassDB::bind_method(D_METHOD("set_entries", "entries"), &Statistics::set_entries);
	ClassDB::bind_method(D_METHOD("get_entries"), &Statistics::get_entries);
	ClassDB::bind_method(D_METHOD("get_prefixed_id", "local_id"), &Statistics::get_prefixed_id);
	ClassDB::bind_method(D_METHOD("parse_json", "text"), &Statistics::parse_json);
	ClassDB::bind_method(D_METHOD("to_json"), &Statistics::to_json);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id"), "set_id", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "priority"), "set_priority", "get_priority");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "entries", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("Statistic")), "set_entries", "get_entries");
}
