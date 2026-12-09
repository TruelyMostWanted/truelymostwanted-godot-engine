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

// The text of a table cell; an absent cell (null) is empty, not "<null>".
static String _statistics_cell_text(const Variant &p_cell) {
	return p_cell.get_type() == Variant::NIL ? String() : String(p_cell);
}

// The value_type cell as text; an empty cell is "int", the default of Statistic.
static String _type_name(const Variant &p_cell) {
	const String name = _statistics_cell_text(p_cell).strip_edges().to_lower();
	return name.is_empty() ? String("int") : name;
}

Ref<DataTable> Statistics::to_data_table() const {
	Ref<DataTable> table;
	table.instantiate();
	table->set_table_name(SNAME("statistics"));
	table->set_row_name(SNAME("statistic"));
	table->add_column(SNAME("id"), Variant::STRING);
	table->get_schema()->get_column(SNAME("id"))->set_unique(true); // validate() reports an id that is used twice.
	table->add_column(SNAME("display_name"), Variant::STRING);
	table->add_column(SNAME("description"), Variant::STRING);
	table->add_column(SNAME("value_type"), Variant::STRING);
	table->add_column(SNAME("default_value"), Variant::FLOAT);
	table->add_column(SNAME("min_value"), Variant::FLOAT);
	table->add_column(SNAME("max_value"), Variant::FLOAT);
	table->add_column(SNAME("step"), Variant::FLOAT);
	table->add_column(SNAME("increment_only"), Variant::BOOL);
	TypedArray<Dictionary> rows;
	for (const Variant &item : entries) {
		const Ref<Statistic> statistic = item;
		if (statistic.is_null()) {
			continue;
		}
		Dictionary row;
		row["id"] = String(statistic->get_id());
		row["display_name"] = statistic->get_display_name();
		row["description"] = statistic->get_description();
		row["value_type"] = statistic->get_value_type() == Statistic::TYPE_FLOAT ? "float" : "int";
		row["default_value"] = statistic->get_default_value();
		if (Math::is_finite(statistic->get_min_value())) {
			row["min_value"] = statistic->get_min_value();
		}
		if (Math::is_finite(statistic->get_max_value())) {
			row["max_value"] = statistic->get_max_value();
		}
		row["step"] = statistic->get_step();
		row["increment_only"] = statistic->is_increment_only();
		rows.push_back(row);
	}
	table->set_rows(rows);
	return table;
}

Error Statistics::set_from_data_table(const Ref<DataTable> &p_table) {
	ERR_FAIL_COND_V(p_table.is_null(), ERR_INVALID_PARAMETER);
	const int id_column = p_table->find_column(SNAME("id"));
	ERR_FAIL_COND_V_MSG(id_column < 0, ERR_INVALID_DATA, "Statistics.set_from_data_table(): the table needs the column \"id\".");
	const int display_name_column = p_table->find_column(SNAME("display_name"));
	const int description_column = p_table->find_column(SNAME("description"));
	const int type_column = p_table->find_column(SNAME("value_type"));
	const int default_column = p_table->find_column(SNAME("default_value"));
	const int min_column = p_table->find_column(SNAME("min_value"));
	const int max_column = p_table->find_column(SNAME("max_value"));
	const int step_column = p_table->find_column(SNAME("step"));
	const int increment_column = p_table->find_column(SNAME("increment_only"));

	HashMap<StringName, Ref<Statistic>> old_entries;
	for (const Variant &item : entries) {
		const Ref<Statistic> statistic = item;
		if (statistic.is_valid()) {
			old_entries.insert(statistic->get_id(), statistic);
		}
	}

	const auto cell = [&](int p_row, int p_column) -> Variant {
		return p_column >= 0 && p_table->has_cell(p_row, p_column) ? p_table->get_cell(p_row, p_column) : Variant();
	};

	// Check all rows first: an error leaves the entries untouched.
	HashSet<StringName> seen;
	for (int row = 0; row < p_table->get_row_count(); row++) {
		const String row_id = _statistics_cell_text(cell(row, id_column)).strip_edges();
		if (row_id.is_empty()) {
			continue;
		}
		ERR_FAIL_COND_V_MSG(seen.has(row_id), ERR_INVALID_DATA, vformat("Statistics.set_from_data_table(): the id \"%s\" is in the table twice (row %d).", row_id, row));
		seen.insert(row_id);
		const String type_name = _type_name(cell(row, type_column));
		ERR_FAIL_COND_V_MSG(type_name != "int" && type_name != "float", ERR_INVALID_DATA, vformat("Statistics.set_from_data_table(): value_type \"%s\" of \"%s\" must be \"int\" or \"float\".", type_name, row_id));
	}

	TypedArray<Statistic> new_entries;
	for (int row = 0; row < p_table->get_row_count(); row++) {
		const String row_id = _statistics_cell_text(cell(row, id_column)).strip_edges();
		if (row_id.is_empty()) {
			continue;
		}
		const String type_name = _type_name(cell(row, type_column));

		Ref<Statistic> statistic;
		const Ref<Statistic> *old = old_entries.getptr(row_id);
		if (old) {
			statistic = *old;
		} else {
			statistic.instantiate();
		}
		statistic->set_id(row_id);
		statistic->set_display_name(_statistics_cell_text(cell(row, display_name_column)));
		statistic->set_description(_statistics_cell_text(cell(row, description_column)));
		statistic->set_value_type(type_name == "float" ? Statistic::TYPE_FLOAT : Statistic::TYPE_INT);
		statistic->set_default_value(double(cell(row, default_column)));
		const Variant min_cell = cell(row, min_column);
		const Variant max_cell = cell(row, max_column);
		statistic->set_min_value(min_cell.get_type() == Variant::NIL ? -Math::INF : double(min_cell));
		statistic->set_max_value(max_cell.get_type() == Variant::NIL ? Math::INF : double(max_cell));
		statistic->set_step(double(cell(row, step_column)));
		statistic->set_increment_only(bool(cell(row, increment_column)));
		new_entries.push_back(statistic);
	}
	entries = new_entries;
	emit_changed();
	return OK;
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
	ClassDB::bind_method(D_METHOD("to_data_table"), &Statistics::to_data_table);
	ClassDB::bind_method(D_METHOD("set_from_data_table", "table"), &Statistics::set_from_data_table);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id"), "set_id", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "priority"), "set_priority", "get_priority");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "entries", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("Statistic")), "set_entries", "get_entries");
}
