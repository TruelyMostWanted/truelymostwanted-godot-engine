/**************************************************************************/
/*  test_analytics_tables.cpp                                             */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_analytics_tables)

#include "core/config/project_settings.h"
#include "scene/resources/achievements.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/statistics.h"

namespace TestAnalyticsTables {

static Ref<Statistic> make_statistic(const String &p_id, Statistic::Type p_type, double p_min, double p_max) {
	Ref<Statistic> statistic;
	statistic.instantiate();
	statistic->set_id(p_id);
	statistic->set_display_name("Name " + p_id);
	statistic->set_description("Text of " + p_id);
	statistic->set_value_type(p_type);
	statistic->set_default_value(2.5);
	statistic->set_min_value(p_min);
	statistic->set_max_value(p_max);
	statistic->set_step(0.5);
	statistic->set_increment_only(true);
	return statistic;
}

static Ref<AchievementCondition> make_condition(const String &p_statistic, AchievementCondition::Comparison p_compare, double p_value) {
	Ref<AchievementCondition> condition;
	condition.instantiate();
	condition->set_statistic(p_statistic);
	condition->set_compare(p_compare);
	condition->set_value(p_value);
	return condition;
}

TEST_CASE("[Statistics] to_data_table() and set_from_data_table() round trip") {
	Ref<Statistics> source;
	source.instantiate();
	TypedArray<Statistic> list;
	list.push_back(make_statistic("kills", Statistic::TYPE_INT, 0, Math::INF));
	list.push_back(make_statistic("distance", Statistic::TYPE_FLOAT, -Math::INF, 100.25));
	source->set_entries(list);

	const Ref<DataTable> table = source->to_data_table();
	CHECK(table->get_row_count() == 2);
	CHECK(table->has_cell(0, table->find_column("min_value")));
	CHECK_FALSE(table->has_cell(0, table->find_column("max_value")));
	CHECK(String(table->get_cell(1, table->find_column("value_type"))) == "float");

	Ref<Statistics> target;
	target.instantiate();
	CHECK(target->set_from_data_table(table) == OK);
	const TypedArray<Statistic> result = target->get_entries();
	REQUIRE(result.size() == 2);
	for (int i = 0; i < 2; i++) {
		const Ref<Statistic> expected = list[i];
		const Ref<Statistic> got = result[i];
		CHECK(got->get_id() == expected->get_id());
		CHECK(got->get_display_name() == expected->get_display_name());
		CHECK(got->get_description() == expected->get_description());
		CHECK(got->get_value_type() == expected->get_value_type());
		CHECK(got->get_default_value() == expected->get_default_value());
		CHECK(got->get_min_value() == expected->get_min_value());
		CHECK(got->get_max_value() == expected->get_max_value());
		CHECK(got->get_step() == expected->get_step());
		CHECK(got->is_increment_only() == expected->is_increment_only());
	}
	CHECK(target->to_json() == source->to_json()); // Nothing lost.
}

TEST_CASE("[Statistics] set_from_data_table() keeps the entry of an id, skips empty ids and rejects bad rows") {
	Ref<Statistics> statistics;
	statistics.instantiate();
	Ref<Statistic> kills = make_statistic("kills", Statistic::TYPE_INT, 0, 10);
	TypedArray<Statistic> list;
	list.push_back(kills);
	statistics->set_entries(list);

	Ref<DataTable> table = statistics->to_data_table();
	table->set_cell(0, table->find_column("display_name"), "Changed");
	table->add_row();
	CHECK(statistics->set_from_data_table(table) == OK);
	REQUIRE(statistics->get_entries().size() == 1);
	CHECK(Ref<Statistic>(statistics->get_entries()[0]) == kills);
	CHECK(kills->get_display_name() == "Changed");

	// A double id and an unknown value_type change nothing.
	Ref<DataTable> twice = statistics->to_data_table();
	twice->add_row();
	twice->set_cell(1, twice->find_column("id"), "kills");
	ERR_PRINT_OFF;
	CHECK(statistics->set_from_data_table(twice) == ERR_INVALID_DATA);
	Ref<DataTable> bad_type = statistics->to_data_table();
	bad_type->set_cell(0, bad_type->find_column("value_type"), "string");
	bad_type->set_cell(0, bad_type->find_column("display_name"), "Not applied");
	CHECK(statistics->set_from_data_table(bad_type) == ERR_INVALID_DATA);
	Ref<DataTable> no_id;
	no_id.instantiate();
	CHECK(statistics->set_from_data_table(no_id) == ERR_INVALID_DATA);
	ERR_PRINT_ON;
	CHECK(kills->get_display_name() == "Changed");
	CHECK(statistics->get_entries().size() == 1);
}

TEST_CASE("[Achievements] condition text grammar") {
	TypedArray<AchievementCondition> conditions;
	String error;
	CHECK(Achievements::parse_conditions_text("games_played >= 1; meatpack/kills > 10.5;x!=3;y<2 ; z == -4;w <= 0", conditions, error) == OK);
	REQUIRE(conditions.size() == 6);
	const Ref<AchievementCondition> second = conditions[1];
	CHECK(second->get_statistic() == "meatpack/kills");
	CHECK(second->get_compare() == AchievementCondition::GREATER_THAN);
	CHECK(second->get_value() == 10.5);
	CHECK(Ref<AchievementCondition>(conditions[2])->get_compare() == AchievementCondition::NOT_EQUAL);
	CHECK(Ref<AchievementCondition>(conditions[3])->get_compare() == AchievementCondition::LESS_THAN);
	CHECK(Ref<AchievementCondition>(conditions[4])->get_value() == -4.0);
	CHECK(Ref<AchievementCondition>(conditions[5])->get_compare() == AchievementCondition::LESS_EQUAL);
	CHECK(Achievements::conditions_to_text(conditions) == "games_played >= 1; meatpack/kills > 10.5; x != 3; y < 2; z == -4; w <= 0");

	// Empty text is no conditions; the bad texts fail with a message.
	CHECK(Achievements::parse_conditions_text("  ; ", conditions, error) == OK);
	CHECK(conditions.is_empty());
	for (const String bad : { "kills", "kills >", "> 3", "kills >> 3", "kills ! 3", "two words > 3", "kills = 3", "kills >= abc", "kills <> 3" }) {
		TypedArray<AchievementCondition> kept;
		kept.push_back(make_condition("a", AchievementCondition::EQUAL, 1));
		error = String();
		CHECK_MESSAGE(Achievements::parse_conditions_text(bad, kept, error) == ERR_PARSE_ERROR, bad);
		CHECK_FALSE(error.is_empty());
		CHECK(kept.size() == 1); // Not touched on an error.
	}
}

TEST_CASE("[Achievements] to_data_table() and set_from_data_table() round trip") {
	Ref<Achievements> source;
	source.instantiate();
	Ref<Achievement> first;
	first.instantiate();
	first->set_id("first_blood");
	first->set_display_name("First Blood");
	first->set_description("Kill once");
	first->set_hidden(true);
	first->set_hidden_text("Secret");
	first->set_category("combat");
	first->set_order(7);
	first->set_match_mode(Achievement::MATCH_ANY);
	TypedArray<AchievementCondition> first_conditions;
	first_conditions.push_back(make_condition("kills", AchievementCondition::GREATER_EQUAL, 1));
	first_conditions.push_back(make_condition("meatpack/kills", AchievementCondition::NOT_EQUAL, 0.25));
	first->set_conditions(first_conditions);
	Ref<ImageTexture> icon; // Without a path: not written, and kept when the cell stays empty.
	icon.instantiate();
	first->set_icon(icon);
	Ref<Achievement> second;
	second.instantiate();
	second->set_id("empty");
	TypedArray<Achievement> list;
	list.push_back(first);
	list.push_back(second);
	source->set_entries(list);

	const Ref<DataTable> table = source->to_data_table();
	REQUIRE(table->get_row_count() == 2);
	CHECK(String(table->get_cell(0, table->find_column("conditions"))) == "kills >= 1; meatpack/kills != 0.25");
	CHECK(String(table->get_cell(0, table->find_column("match_mode"))) == "any");
	CHECK_FALSE(table->has_cell(0, table->find_column("icon")));

	CHECK(source->set_from_data_table(table) == OK);
	const TypedArray<Achievement> result = source->get_entries();
	REQUIRE(result.size() == 2);
	Ref<Achievement> got = result[0];
	CHECK(got == first);
	CHECK(got->get_icon() == icon);
	CHECK(got->get_display_name() == "First Blood");
	CHECK(got->get_description() == "Kill once");
	CHECK(got->is_hidden());
	CHECK(got->get_hidden_text() == "Secret");
	CHECK(got->get_category() == "combat");
	CHECK(got->get_order() == 7);
	CHECK(got->get_match_mode() == Achievement::MATCH_ANY);
	REQUIRE(got->get_conditions().size() == 2);
	CHECK(Achievements::conditions_to_text(got->get_conditions()) == "kills >= 1; meatpack/kills != 0.25");

	// Into an empty resource: new objects with the same content.
	Ref<Achievements> target;
	target.instantiate();
	CHECK(target->set_from_data_table(table) == OK);
	CHECK(target->to_json() == source->to_json());
}

TEST_CASE("[Achievements] a bad condition text keeps the old conditions, a bad table changes nothing") {
	Ref<Achievements> achievements;
	achievements.instantiate();
	Ref<Achievement> achievement;
	achievement.instantiate();
	achievement->set_id("a");
	TypedArray<AchievementCondition> conditions;
	conditions.push_back(make_condition("kills", AchievementCondition::GREATER_THAN, 10));
	achievement->set_conditions(conditions);
	TypedArray<Achievement> list;
	list.push_back(achievement);
	achievements->set_entries(list);

	Ref<DataTable> table = achievements->to_data_table();
	table->set_cell(0, table->find_column("display_name"), "Renamed");
	table->set_cell(0, table->find_column("conditions"), "kills >>> 10");
	ERR_PRINT_OFF;
	CHECK(achievements->set_from_data_table(table) == ERR_PARSE_ERROR);
	CHECK(achievement->get_display_name() == "Renamed"); // The other cells are applied.
	CHECK(Achievements::conditions_to_text(achievement->get_conditions()) == "kills > 10");

	table->set_cell(0, table->find_column("conditions"), "kills > 11");
	table->set_cell(0, table->find_column("match_mode"), "some");
	table->set_cell(0, table->find_column("display_name"), "Not applied");
	CHECK(achievements->set_from_data_table(table) == ERR_INVALID_DATA);
	ERR_PRINT_ON;
	CHECK(achievement->get_display_name() == "Renamed");
	CHECK(Achievements::conditions_to_text(achievement->get_conditions()) == "kills > 10");
}

TEST_CASE("[ProjectSettings] migrate_analytics_settings() moves the old statistics and achievements keys") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const char *const old_keys[] = { "statistics/enabled", "statistics/definitions", "statistics/values", "statistics/auto_save", "statistics/auto_save_interval", "statistics/auto_load_packs", "achievements/enabled", "achievements/definitions", "achievements/states", "achievements/auto_save", "achievements/auto_save_interval", "achievements/auto_load_packs" };
	for (const char *key : old_keys) {
		settings->set_setting(key, String("old ") + key);
	}
	// A key that exists in both places keeps the new value.
	settings->set_setting("analytics/statistics/enabled", "new");

	settings->migrate_analytics_settings();
	for (const char *key : old_keys) {
		CHECK_FALSE(settings->has_setting(key));
		if (String(key) != "statistics/enabled") {
			CHECK(String(settings->get_setting("analytics/" + String(key))) == String("old ") + key);
		}
	}
	CHECK(String(settings->get_setting("analytics/statistics/enabled")) == "new");

	// A second run changes nothing.
	settings->migrate_analytics_settings();
	CHECK(String(settings->get_setting("analytics/achievements/states")) == "old achievements/states");

	for (const char *key : old_keys) {
		settings->set_setting("analytics/" + String(key), Variant());
	}
}

} // namespace TestAnalyticsTables
