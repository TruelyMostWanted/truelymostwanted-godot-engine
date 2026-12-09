/**************************************************************************/
/*  achievements.cpp                                                      */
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

#include "achievements.h"

#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"

void Achievements::set_id(const StringName &p_id) {
	id = p_id;
	emit_changed();
}

void Achievements::set_priority(int p_priority) {
	priority = p_priority;
	emit_changed();
}

void Achievements::set_entries(const TypedArray<Achievement> &p_entries) {
	entries = p_entries;
	emit_changed();
}

StringName Achievements::get_prefixed_id(const StringName &p_local_id) const {
	if (id == StringName()) {
		return p_local_id;
	}
	return StringName(String(id) + "/" + String(p_local_id));
}

static Ref<Texture2D> _load_achievement_icon(const Dictionary &p_data, const char *p_key, const String &p_base_dir) {
	const String path = p_data.get(p_key, String());
	if (path.is_empty()) {
		return Ref<Texture2D>();
	}
	const String full_path = (path.is_relative_path() && !p_base_dir.is_empty()) ? p_base_dir.path_join(path) : path;
	Ref<Texture2D> icon = ResourceLoader::load(full_path, "Texture2D");
	ERR_FAIL_COND_V_MSG(icon.is_null(), Ref<Texture2D>(), vformat("Achievements.parse_json(): could not load the icon \"%s\".", full_path));
	return icon;
}

Error Achievements::parse_json(const String &p_text, const String &p_base_dir) {
	Ref<JSON> json;
	json.instantiate();
	const Error error = json->parse(p_text);
	ERR_FAIL_COND_V_MSG(error != OK, error, "Achievements.parse_json(): the text is not valid JSON.");
	ERR_FAIL_COND_V_MSG(json->get_data().get_type() != Variant::DICTIONARY, ERR_PARSE_ERROR, "Achievements.parse_json(): the root must be an object.");
	const Dictionary root = json->get_data();

	TypedArray<Achievement> new_entries;
	const Array list = root.get("entries", Array());
	for (const Variant &item : list) {
		ERR_CONTINUE_MSG(item.get_type() != Variant::DICTIONARY, "Achievements.parse_json(): an achievement must be an object.");
		const Dictionary data = item;
		Ref<Achievement> achievement;
		achievement.instantiate();
		achievement->set_id(String(data.get("id", String())));
		achievement->set_display_name(data.get("display_name", String()));
		achievement->set_description(data.get("description", String()));
		achievement->set_icon(_load_achievement_icon(data, "icon", p_base_dir));
		achievement->set_icon_locked(_load_achievement_icon(data, "icon_locked", p_base_dir));
		achievement->set_hidden(data.get("hidden", false));
		achievement->set_hidden_text(data.get("hidden_text", "???"));
		achievement->set_category(data.get("category", String()));
		achievement->set_order(data.get("order", 0));
		achievement->set_match_mode(String(data.get("match_mode", "all")).to_lower() == "any" ? Achievement::MATCH_ANY : Achievement::MATCH_ALL);
		TypedArray<AchievementCondition> conditions;
		const Array condition_list = data.get("conditions", Array());
		bool valid = true; // An achievement with a bad condition is skipped whole: it must never unlock on fewer conditions.
		for (const Variant &condition_item : condition_list) {
			if (condition_item.get_type() != Variant::DICTIONARY) {
				ERR_PRINT(vformat("Achievements.parse_json(): a condition of \"%s\" must be an object; the achievement is skipped.", String(data.get("id", String()))));
				valid = false;
				break;
			}
			const Dictionary condition_data = condition_item;
			const String compare_name = condition_data.get("compare", "greater_equal");
			const int compare = AchievementCondition::find_compare(compare_name);
			if (compare < 0) {
				ERR_PRINT(vformat("Achievements.parse_json(): unknown compare \"%s\" in \"%s\"; the achievement is skipped.", compare_name, String(data.get("id", String()))));
				valid = false;
				break;
			}
			Ref<AchievementCondition> condition;
			condition.instantiate();
			condition->set_statistic(String(condition_data.get("statistic", String())));
			condition->set_compare(AchievementCondition::Comparison(compare));
			condition->set_value(condition_data.get("value", 0.0));
			conditions.push_back(condition);
		}
		if (!valid) {
			continue;
		}
		achievement->set_conditions(conditions);
		new_entries.push_back(achievement);
	}

	id = String(root.get("id", String()));
	priority = root.get("priority", 0);
	entries = new_entries;
	emit_changed();
	return OK;
}

String Achievements::to_json() const {
	Dictionary root;
	root["id"] = String(id);
	root["priority"] = priority;
	Array list;
	for (const Variant &item : entries) {
		const Ref<Achievement> achievement = item;
		if (achievement.is_null()) {
			continue;
		}
		Dictionary data;
		data["id"] = String(achievement->get_id());
		data["display_name"] = achievement->get_display_name();
		data["description"] = achievement->get_description();
		if (achievement->get_icon().is_valid()) {
			data["icon"] = achievement->get_icon()->get_path();
		}
		if (achievement->get_icon_locked().is_valid()) {
			data["icon_locked"] = achievement->get_icon_locked()->get_path();
		}
		data["hidden"] = achievement->is_hidden();
		data["hidden_text"] = achievement->get_hidden_text();
		data["category"] = achievement->get_category();
		data["order"] = achievement->get_order();
		data["match_mode"] = achievement->get_match_mode() == Achievement::MATCH_ANY ? "any" : "all";
		Array condition_list;
		for (const Variant &condition_item : achievement->get_conditions()) {
			const Ref<AchievementCondition> condition = condition_item;
			if (condition.is_null()) {
				continue;
			}
			Dictionary condition_data;
			condition_data["statistic"] = String(condition->get_statistic());
			condition_data["compare"] = AchievementCondition::get_compare_name(condition->get_compare());
			condition_data["value"] = condition->get_value();
			condition_list.push_back(condition_data);
		}
		data["conditions"] = condition_list;
		list.push_back(data);
	}
	root["entries"] = list;
	return JSON::stringify(root, "\t", false);
}

static const char *const COMPARE_SYMBOLS[] = { "==", "!=", "<", "<=", ">", ">=" };

// The text of a table cell; an absent cell (null) is empty, not "<null>".
static String _achievements_cell_text(const Variant &p_cell) {
	return p_cell.get_type() == Variant::NIL ? String() : String(p_cell);
}

// A condition value as text that parses back to the same number: whole numbers without ".0", others with all digits.
static String _achievements_value_text(double p_value) {
	if (Math::is_finite(p_value) && p_value == Math::round(p_value) && Math::abs(p_value) < 1e15) {
		return String::num_int64(int64_t(p_value));
	}
	return String::num_scientific(p_value);
}

String Achievements::conditions_to_text(const TypedArray<AchievementCondition> &p_conditions) {
	Vector<String> parts;
	for (const Variant &item : p_conditions) {
		const Ref<AchievementCondition> condition = item;
		if (condition.is_valid()) {
			parts.push_back(String(condition->get_statistic()) + " " + COMPARE_SYMBOLS[CLAMP(int(condition->get_compare()), 0, 5)] + " " + _achievements_value_text(condition->get_value()));
		}
	}
	return String("; ").join(parts);
}

Error Achievements::parse_conditions_text(const String &p_text, TypedArray<AchievementCondition> &r_conditions, String &r_error) {
	TypedArray<AchievementCondition> result;
	for (const String &raw : p_text.split(";")) {
		const String part = raw.strip_edges();
		if (part.is_empty()) {
			continue;
		}
		int op_start = -1;
		for (int i = 0; i < part.length(); i++) {
			const char32_t c = part[i];
			if (c == '<' || c == '>' || c == '=' || c == '!') {
				op_start = i;
				break;
			}
		}
		if (op_start < 0) {
			r_error = vformat("\"%s\" has no operator (== != < <= > >=).", part);
			return ERR_PARSE_ERROR;
		}
		int op_length = 1;
		if (op_start + 1 < part.length() && part[op_start + 1] == '=') {
			op_length = 2;
		}
		const String op = part.substr(op_start, op_length);
		int compare = -1;
		for (int i = 0; i < 6; i++) {
			if (op == COMPARE_SYMBOLS[i]) {
				compare = i;
			}
		}
		if (compare < 0) {
			r_error = vformat("\"%s\" is not an operator (== != < <= > >=) in \"%s\".", op, part);
			return ERR_PARSE_ERROR;
		}
		const String statistic = part.substr(0, op_start).strip_edges();
		const String value = part.substr(op_start + op_length).strip_edges();
		if (statistic.is_empty() || statistic.contains_char(' ')) {
			r_error = vformat("\"%s\" needs one statistic id before the operator.", part);
			return ERR_PARSE_ERROR;
		}
		if (!value.is_valid_float()) {
			r_error = vformat("\"%s\" needs a number after the operator.", part);
			return ERR_PARSE_ERROR;
		}
		Ref<AchievementCondition> condition;
		condition.instantiate();
		condition->set_statistic(statistic);
		condition->set_compare(AchievementCondition::Comparison(compare));
		condition->set_value(value.to_float());
		result.push_back(condition);
	}
	r_conditions = result;
	return OK;
}

Ref<DataTable> Achievements::to_data_table() const {
	Ref<DataTable> table;
	table.instantiate();
	table->set_table_name(SNAME("achievements"));
	table->set_row_name(SNAME("achievement"));
	table->add_column(SNAME("id"), Variant::STRING);
	table->get_schema()->get_column(SNAME("id"))->set_unique(true); // validate() reports an id that is used twice.
	table->add_column(SNAME("display_name"), Variant::STRING);
	table->add_column(SNAME("description"), Variant::STRING);
	table->add_column(SNAME("icon"), Variant::STRING);
	table->add_column(SNAME("icon_locked"), Variant::STRING);
	table->add_column(SNAME("hidden"), Variant::BOOL);
	table->add_column(SNAME("hidden_text"), Variant::STRING);
	table->add_column(SNAME("category"), Variant::STRING);
	table->add_column(SNAME("order"), Variant::INT);
	table->add_column(SNAME("match_mode"), Variant::STRING);
	table->add_column(SNAME("conditions"), Variant::STRING);
	TypedArray<Dictionary> rows;
	for (const Variant &item : entries) {
		const Ref<Achievement> achievement = item;
		if (achievement.is_null()) {
			continue;
		}
		Dictionary row;
		row["id"] = String(achievement->get_id());
		row["display_name"] = achievement->get_display_name();
		row["description"] = achievement->get_description();
		if (achievement->get_icon().is_valid() && !achievement->get_icon()->get_path().is_empty()) {
			row["icon"] = achievement->get_icon()->get_path();
		}
		if (achievement->get_icon_locked().is_valid() && !achievement->get_icon_locked()->get_path().is_empty()) {
			row["icon_locked"] = achievement->get_icon_locked()->get_path();
		}
		row["hidden"] = achievement->is_hidden();
		row["hidden_text"] = achievement->get_hidden_text();
		row["category"] = achievement->get_category();
		row["order"] = achievement->get_order();
		row["match_mode"] = achievement->get_match_mode() == Achievement::MATCH_ANY ? "any" : "all";
		row["conditions"] = conditions_to_text(achievement->get_conditions());
		rows.push_back(row);
	}
	table->set_rows(rows);
	return table;
}

Error Achievements::set_from_data_table(const Ref<DataTable> &p_table) {
	ERR_FAIL_COND_V(p_table.is_null(), ERR_INVALID_PARAMETER);
	const int id_column = p_table->find_column(SNAME("id"));
	ERR_FAIL_COND_V_MSG(id_column < 0, ERR_INVALID_DATA, "Achievements.set_from_data_table(): the table needs the column \"id\".");
	const int display_name_column = p_table->find_column(SNAME("display_name"));
	const int description_column = p_table->find_column(SNAME("description"));
	const int icon_column = p_table->find_column(SNAME("icon"));
	const int icon_locked_column = p_table->find_column(SNAME("icon_locked"));
	const int hidden_column = p_table->find_column(SNAME("hidden"));
	const int hidden_text_column = p_table->find_column(SNAME("hidden_text"));
	const int category_column = p_table->find_column(SNAME("category"));
	const int order_column = p_table->find_column(SNAME("order"));
	const int match_column = p_table->find_column(SNAME("match_mode"));
	const int conditions_column = p_table->find_column(SNAME("conditions"));

	HashMap<StringName, Ref<Achievement>> old_entries;
	for (const Variant &item : entries) {
		const Ref<Achievement> achievement = item;
		if (achievement.is_valid()) {
			old_entries.insert(achievement->get_id(), achievement);
		}
	}

	const auto cell = [&](int p_row, int p_column) -> Variant {
		return p_column >= 0 && p_table->has_cell(p_row, p_column) ? p_table->get_cell(p_row, p_column) : Variant();
	};
	const auto match_name = [&](int p_row) -> String {
		const Variant value = cell(p_row, match_column);
		const String mode = _achievements_cell_text(value).strip_edges().to_lower();
		return mode.is_empty() ? String("all") : mode;
	};

	// Check all rows first: an error leaves the entries untouched.
	HashSet<StringName> seen;
	for (int row = 0; row < p_table->get_row_count(); row++) {
		const String row_id = _achievements_cell_text(cell(row, id_column)).strip_edges();
		if (row_id.is_empty()) {
			continue;
		}
		ERR_FAIL_COND_V_MSG(seen.has(row_id), ERR_INVALID_DATA, vformat("Achievements.set_from_data_table(): the id \"%s\" is in the table twice (row %d).", row_id, row));
		seen.insert(row_id);
		const String mode = match_name(row);
		ERR_FAIL_COND_V_MSG(mode != "all" && mode != "any", ERR_INVALID_DATA, vformat("Achievements.set_from_data_table(): match_mode \"%s\" of \"%s\" must be \"all\" or \"any\".", mode, row_id));
	}

	// An icon cell keeps the texture when its path is unchanged (also a texture without path, cell empty).
	const auto resolve_icon = [&](const Variant &p_cell, const Ref<Texture2D> &p_old, const String &p_id, const char *p_name, Error &r_result) -> Ref<Texture2D> {
		const String path = _achievements_cell_text(p_cell).strip_edges();
		const String old_path = p_old.is_valid() ? p_old->get_path() : String();
		if (path == old_path) {
			return p_old;
		}
		if (path.is_empty()) {
			return Ref<Texture2D>();
		}
		Ref<Texture2D> loaded = ResourceLoader::load(path, "Texture2D");
		if (loaded.is_null()) {
			ERR_PRINT(vformat("Achievements.set_from_data_table(): could not load the %s \"%s\" of \"%s\"; the old one stays.", p_name, path, p_id));
			r_result = ERR_PARSE_ERROR;
			return p_old;
		}
		return loaded;
	};

	Error result = OK;
	TypedArray<Achievement> new_entries;
	for (int row = 0; row < p_table->get_row_count(); row++) {
		const String row_id = _achievements_cell_text(cell(row, id_column)).strip_edges();
		if (row_id.is_empty()) {
			continue;
		}
		// The conditions first: a new achievement whose condition text does not parse is not added.
		TypedArray<AchievementCondition> conditions;
		String parse_error;
		const bool conditions_parsed = parse_conditions_text(_achievements_cell_text(cell(row, conditions_column)), conditions, parse_error) == OK;
		const Ref<Achievement> *old = old_entries.getptr(row_id);
		if (!conditions_parsed) {
			result = ERR_PARSE_ERROR;
			if (!old) {
				ERR_PRINT(vformat("Achievements.set_from_data_table(): the conditions of the new achievement \"%s\" do not parse, it is not added: %s", row_id, parse_error));
				continue;
			}
			ERR_PRINT(vformat("Achievements.set_from_data_table(): the conditions of \"%s\" do not parse, the old ones stay: %s", row_id, parse_error));
		}
		Ref<Achievement> achievement;
		if (old) {
			achievement = *old;
		} else {
			achievement.instantiate();
		}
		achievement->set_id(row_id);
		achievement->set_display_name(_achievements_cell_text(cell(row, display_name_column)));
		achievement->set_description(_achievements_cell_text(cell(row, description_column)));
		achievement->set_icon(resolve_icon(cell(row, icon_column), achievement->get_icon(), row_id, "icon", result));
		achievement->set_icon_locked(resolve_icon(cell(row, icon_locked_column), achievement->get_icon_locked(), row_id, "icon_locked", result));
		achievement->set_hidden(bool(cell(row, hidden_column)));
		achievement->set_hidden_text(_achievements_cell_text(cell(row, hidden_text_column)));
		achievement->set_category(_achievements_cell_text(cell(row, category_column)));
		achievement->set_order(int(cell(row, order_column)));
		achievement->set_match_mode(match_name(row) == "any" ? Achievement::MATCH_ANY : Achievement::MATCH_ALL);
		if (conditions_parsed) {
			achievement->set_conditions(conditions);
		}
		new_entries.push_back(achievement);
	}
	entries = new_entries;
	emit_changed();
	return result;
}

void Achievements::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_id", "id"), &Achievements::set_id);
	ClassDB::bind_method(D_METHOD("get_id"), &Achievements::get_id);
	ClassDB::bind_method(D_METHOD("set_priority", "priority"), &Achievements::set_priority);
	ClassDB::bind_method(D_METHOD("get_priority"), &Achievements::get_priority);
	ClassDB::bind_method(D_METHOD("set_entries", "entries"), &Achievements::set_entries);
	ClassDB::bind_method(D_METHOD("get_entries"), &Achievements::get_entries);
	ClassDB::bind_method(D_METHOD("get_prefixed_id", "local_id"), &Achievements::get_prefixed_id);
	ClassDB::bind_method(D_METHOD("parse_json", "text", "base_dir"), &Achievements::parse_json, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("to_json"), &Achievements::to_json);
	ClassDB::bind_method(D_METHOD("to_data_table"), &Achievements::to_data_table);
	ClassDB::bind_method(D_METHOD("set_from_data_table", "table"), &Achievements::set_from_data_table);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id"), "set_id", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "priority"), "set_priority", "get_priority");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "entries", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("Achievement")), "set_entries", "get_entries");
}
