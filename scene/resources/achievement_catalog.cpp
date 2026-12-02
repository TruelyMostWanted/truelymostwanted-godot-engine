/**************************************************************************/
/*  achievement_catalog.cpp                                               */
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

#include "achievement_catalog.h"

#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"

void AchievementCatalog::set_id(const StringName &p_id) {
	id = p_id;
	emit_changed();
}

void AchievementCatalog::set_priority(int p_priority) {
	priority = p_priority;
	emit_changed();
}

void AchievementCatalog::set_statistics(const TypedArray<Statistic> &p_statistics) {
	statistics = p_statistics;
	emit_changed();
}

void AchievementCatalog::set_achievements(const TypedArray<Achievement> &p_achievements) {
	achievements = p_achievements;
	emit_changed();
}

StringName AchievementCatalog::get_prefixed_id(const StringName &p_local_id) const {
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
	ERR_FAIL_COND_V_MSG(icon.is_null(), Ref<Texture2D>(), vformat("AchievementCatalog.parse_json(): could not load the icon \"%s\".", full_path));
	return icon;
}

Error AchievementCatalog::parse_json(const String &p_text, const String &p_base_dir) {
	Ref<JSON> json;
	json.instantiate();
	const Error error = json->parse(p_text);
	ERR_FAIL_COND_V_MSG(error != OK, error, "AchievementCatalog.parse_json(): the text is not valid JSON.");
	ERR_FAIL_COND_V_MSG(json->get_data().get_type() != Variant::DICTIONARY, ERR_PARSE_ERROR, "AchievementCatalog.parse_json(): the root must be an object.");
	const Dictionary root = json->get_data();

	TypedArray<Statistic> new_statistics;
	const Array statistic_list = root.get("statistics", Array());
	for (const Variant &item : statistic_list) {
		ERR_CONTINUE_MSG(item.get_type() != Variant::DICTIONARY, "AchievementCatalog.parse_json(): a statistic must be an object.");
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
		new_statistics.push_back(statistic);
	}

	TypedArray<Achievement> new_achievements;
	const Array achievement_list = root.get("achievements", Array());
	for (const Variant &item : achievement_list) {
		ERR_CONTINUE_MSG(item.get_type() != Variant::DICTIONARY, "AchievementCatalog.parse_json(): an achievement must be an object.");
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
				ERR_PRINT(vformat("AchievementCatalog.parse_json(): a condition of \"%s\" must be an object; the achievement is skipped.", String(data.get("id", String()))));
				valid = false;
				break;
			}
			const Dictionary condition_data = condition_item;
			const String compare_name = condition_data.get("compare", "greater_equal");
			const int compare = AchievementCondition::find_compare(compare_name);
			if (compare < 0) {
				ERR_PRINT(vformat("AchievementCatalog.parse_json(): unknown compare \"%s\" in \"%s\"; the achievement is skipped.", compare_name, String(data.get("id", String()))));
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
		new_achievements.push_back(achievement);
	}

	id = String(root.get("id", String()));
	priority = root.get("priority", 0);
	statistics = new_statistics;
	achievements = new_achievements;
	emit_changed();
	return OK;
}

String AchievementCatalog::to_json() const {
	Dictionary root;
	root["id"] = String(id);
	root["priority"] = priority;
	Array statistic_list;
	for (const Variant &item : statistics) {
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
		statistic_list.push_back(data);
	}
	Array achievement_list;
	for (const Variant &item : achievements) {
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
		achievement_list.push_back(data);
	}
	root["statistics"] = statistic_list;
	root["achievements"] = achievement_list;
	return JSON::stringify(root, "\t", false);
}

void AchievementCatalog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_id", "id"), &AchievementCatalog::set_id);
	ClassDB::bind_method(D_METHOD("get_id"), &AchievementCatalog::get_id);
	ClassDB::bind_method(D_METHOD("set_priority", "priority"), &AchievementCatalog::set_priority);
	ClassDB::bind_method(D_METHOD("get_priority"), &AchievementCatalog::get_priority);
	ClassDB::bind_method(D_METHOD("set_statistics", "statistics"), &AchievementCatalog::set_statistics);
	ClassDB::bind_method(D_METHOD("get_statistics"), &AchievementCatalog::get_statistics);
	ClassDB::bind_method(D_METHOD("set_achievements", "achievements"), &AchievementCatalog::set_achievements);
	ClassDB::bind_method(D_METHOD("get_achievements"), &AchievementCatalog::get_achievements);
	ClassDB::bind_method(D_METHOD("get_prefixed_id", "local_id"), &AchievementCatalog::get_prefixed_id);
	ClassDB::bind_method(D_METHOD("parse_json", "text", "base_dir"), &AchievementCatalog::parse_json, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("to_json"), &AchievementCatalog::to_json);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "id"), "set_id", "get_id");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "priority"), "set_priority", "get_priority");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "statistics", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("Statistic")), "set_statistics", "get_statistics");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "achievements", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("Achievement")), "set_achievements", "get_achievements");
}
