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
#include "core/config/project_settings_migration.h"
#include "scene/resources/achievements.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/statistics.h"

#ifdef TOOLS_ENABLED
#include "editor/data/data_file_table.h"
#endif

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

	// Two new empty rows are skipped (no "<null>" id, no double id); a row with only an id gets empty texts.
	Ref<DataTable> new_rows = statistics->to_data_table();
	new_rows->add_row();
	new_rows->add_row();
	new_rows->add_row();
	new_rows->set_cell(3, new_rows->find_column("id"), "deaths");
	CHECK(statistics->set_from_data_table(new_rows) == OK);
	REQUIRE(statistics->get_entries().size() == 2);
	const Ref<Statistic> deaths = statistics->get_entries()[1];
	CHECK(deaths->get_id() == "deaths");
	CHECK(deaths->get_display_name() == "");
	CHECK(deaths->get_description() == "");
	CHECK(deaths->get_value_type() == Statistic::TYPE_INT);
	CHECK(deaths->get_min_value() == -Math::INF);
	CHECK(deaths->get_max_value() == Math::INF);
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

	// Values keep all their digits.
	TypedArray<AchievementCondition> precise;
	precise.push_back(make_condition("a", AchievementCondition::EQUAL, 1234567.123456789));
	precise.push_back(make_condition("b", AchievementCondition::EQUAL, 123456789012345678.0));
	precise.push_back(make_condition("c", AchievementCondition::EQUAL, 1e-7));
	TypedArray<AchievementCondition> parsed;
	CHECK(Achievements::parse_conditions_text(Achievements::conditions_to_text(precise), parsed, error) == OK);
	REQUIRE(parsed.size() == 3);
	for (int i = 0; i < 3; i++) {
		// 14 significant digits (String::num) would be off by about 1e-8 for the first value.
		CHECK(Ref<AchievementCondition>(parsed[i])->get_value() == doctest::Approx(Ref<AchievementCondition>(precise[i])->get_value()).epsilon(1e-15));
	}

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

	// Into an empty resource: new objects with the same content. A texture without a path has no cell, so it is
	// not part of the copy.
	first->set_icon(Ref<Texture2D>());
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

TEST_CASE("[Achievements] set_from_data_table() skips empty rows and does not add a new achievement with a bad condition") {
	Ref<Achievements> achievements;
	achievements.instantiate();
	Ref<DataTable> table = achievements->to_data_table();
	table->add_row();
	table->add_row();
	table->add_row();
	table->set_cell(2, table->find_column("id"), "only_id");
	CHECK(achievements->set_from_data_table(table) == OK);
	REQUIRE(achievements->get_entries().size() == 1);
	const Ref<Achievement> only_id = achievements->get_entries()[0];
	CHECK(only_id->get_id() == "only_id");
	CHECK(only_id->get_display_name() == "");
	CHECK(only_id->get_description() == "");
	CHECK(only_id->get_hidden_text() == "");
	CHECK(only_id->get_category() == "");
	CHECK(only_id->get_icon().is_null());
	CHECK(only_id->get_match_mode() == Achievement::MATCH_ALL);
	CHECK(only_id->get_conditions().is_empty());

	table->add_row();
	table->set_cell(3, table->find_column("id"), "new_one");
	table->set_cell(3, table->find_column("conditions"), "kills >>> 1");
	ERR_PRINT_OFF;
	CHECK(achievements->set_from_data_table(table) == ERR_PARSE_ERROR);
	ERR_PRINT_ON;
	REQUIRE(achievements->get_entries().size() == 1);
	CHECK(Ref<Achievement>(achievements->get_entries()[0]) == only_id);
}

// The rows that validate() reports as a repeated id.
static PackedInt32Array duplicate_rows(const Ref<DataTable> &p_table) {
	PackedInt32Array rows;
	const Ref<DataTableValidation> issues = p_table->validate();
	for (int i = 0; i < issues->get_issue_count(); i++) {
		if (issues->get_issue_kind(i) == DataTableValidation::ISSUE_KIND_DUPLICATE_KEY && issues->get_issue_column_name(i) == "id") {
			rows.push_back(issues->get_issue_row(i));
		}
	}
	return rows;
}

TEST_CASE("[Statistics][Achievements] to_data_table() marks the id column unique, validate() reports an id used twice") {
	Ref<Statistics> statistics;
	statistics.instantiate();
	TypedArray<Statistic> stats;
	for (int i = 0; i < 2; i++) {
		Ref<Statistic> statistic;
		statistic.instantiate();
		statistic->set_id("kills");
		stats.push_back(statistic);
	}
	statistics->set_entries(stats);
	CHECK(duplicate_rows(statistics->to_data_table()) == PackedInt32Array({ 1 }));

	Ref<Achievements> achievements;
	achievements.instantiate();
	TypedArray<Achievement> list;
	for (const char *id : { "slayer", "first_blood", "slayer" }) {
		Ref<Achievement> achievement;
		achievement.instantiate();
		achievement->set_id(id);
		list.push_back(achievement);
	}
	achievements->set_entries(list);
	CHECK(duplicate_rows(achievements->to_data_table()) == PackedInt32Array({ 2 }));
}

#ifdef TOOLS_ENABLED
TEST_CASE("[Achievements][Editor] a refused edit in the Data Table dock reverts the cell and keeps the reason") {
	Ref<Achievements> achievements;
	achievements.instantiate();
	Ref<Achievement> achievement;
	achievement.instantiate();
	achievement->set_id("a");
	achievement->set_display_name("A");
	TypedArray<Achievement> list;
	list.push_back(achievement);
	achievements->set_entries(list);

	Ref<DataFileTable> file;
	for (const DataFileTable::Location &location : DataFileTable::find_tables(achievements)) {
		if (location.kind == SNAME("resource")) {
			file = DataFileTable::create_for(achievements, location);
		}
	}
	REQUIRE(file.is_valid());
	const int conditions_column = file->find_column("conditions");
	const int name_column = file->find_column("display_name");
	REQUIRE(conditions_column >= 0);

	// A condition text that does not parse: the achievement keeps its old (empty) conditions, the cell shows them again.
	file->get_table()->set_cell(0, conditions_column, "kills >>> 1");
	ERR_PRINT_OFF;
	file->flush();
	ERR_PRINT_ON;
	CHECK(String(file->get_table()->get_cell(0, conditions_column)).is_empty());
	CHECK(file->get_last_error_message().contains("do not parse"));
	CHECK(file->take_last_error() == ERR_PARSE_ERROR);
	CHECK(file->get_last_error_message().is_empty());

	// A new row whose id is taken: nothing changes, the row stays and is empty again.
	file->get_table()->add_row();
	file->get_table()->set_cell(1, file->find_column("id"), "a");
	ERR_PRINT_OFF;
	file->flush();
	ERR_PRINT_ON;
	CHECK(file->get_row_count() == 2);
	CHECK_FALSE(file->get_table()->has_cell(1, file->find_column("id")));
	CHECK(file->get_last_error_message().contains("twice"));
	CHECK(file->take_last_error() == ERR_INVALID_DATA);
	REQUIRE(achievements->get_entries().size() == 1);
	CHECK(String(file->get_table()->get_cell(0, name_column)) == "A");
}
#endif

TEST_CASE("[ProjectSettings] ProjectSettingsMigration moves the old statistics and achievements keys") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const char *const old_keys[] = { "statistics/enabled", "statistics/definitions", "statistics/values", "statistics/auto_save", "statistics/auto_save_interval", "statistics/auto_load_packs", "achievements/enabled", "achievements/definitions", "achievements/states", "achievements/auto_save", "achievements/auto_save_interval", "achievements/auto_load_packs" };
	// The analytics/* keys are registered by the servers (GLOBAL_DEF): their values are restored at the end, never erased.
	HashMap<String, Variant> saved;
	for (const char *key : old_keys) {
		for (const String &name : { String(key), "analytics/" + String(key) }) {
			if (settings->has_setting(name)) {
				saved[name] = settings->get_setting(name);
			}
		}
	}
	for (const char *key : old_keys) {
		settings->set_setting(key, String("old ") + key);
		// Another test may have changed a registered key: start from its default.
		const String new_name = "analytics/" + String(key);
		const Variant default_value = settings->has_setting(new_name) ? settings->property_get_revert(new_name) : Variant();
		if (default_value.get_type() != Variant::NIL) {
			settings->set_setting(new_name, default_value);
		}
	}
	// A key that exists in both places keeps the new value.
	settings->set_setting("analytics/statistics/enabled", "new");

	ProjectSettingsMigration::migrate(settings);
	for (const char *key : old_keys) {
		CHECK_FALSE(settings->has_setting(key));
		if (String(key) != "statistics/enabled") {
			CHECK(String(settings->get_setting("analytics/" + String(key))) == String("old ") + key);
		}
	}
	CHECK(String(settings->get_setting("analytics/statistics/enabled")) == "new");

	// A second run changes nothing.
	ProjectSettingsMigration::migrate(settings);
	CHECK(String(settings->get_setting("analytics/achievements/states")) == "old achievements/states");

	for (const char *key : old_keys) {
		for (const String &name : { String(key), "analytics/" + String(key) }) {
			const Variant *value = saved.getptr(name);
			if (value) {
				settings->set_setting(name, *value);
			} else if (settings->has_setting(name)) {
				settings->set_setting(name, Variant()); // Only keys this test added.
			}
		}
	}
}

} // namespace TestAnalyticsTables
