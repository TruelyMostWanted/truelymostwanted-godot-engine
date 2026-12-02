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

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id"), "set_id", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "priority"), "set_priority", "get_priority");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "entries", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("Achievement")), "set_entries", "get_entries");
}
