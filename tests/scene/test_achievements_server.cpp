/**************************************************************************/
/*  test_achievements_server.cpp                                          */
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

TEST_FORCE_LINK(test_achievements_server)

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/pck_package_server.h"
#include "core/io/pck_packer.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "scene/gui/achievement_item.h"
#include "scene/gui/achievement_popup.h"
#include "scene/gui/achievement_progress_bar.h"
#include "scene/gui/achievement_view.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/main/achievements_server.h"
#include "scene/main/application_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/statistics_server.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestAchievementsServer {

static Array unlocked;

static void record_unlock(const StringName &p_id, bool p_from_sync) {
	Array entry;
	entry.push_back(p_id);
	entry.push_back(p_from_sync);
	unlocked.push_back(entry);
}

// What SIGNAL_CHECK expects for one emission: [[arguments]].
static Array emission(const Variant &p_argument) {
	Array arguments;
	arguments.push_back(p_argument);
	Array result;
	result.push_back(arguments);
	return result;
}

static Array emission_without_arguments() {
	Array result;
	result.push_back(Array());
	return result;
}

// The content of `unlocked` after one unlock.
static Array one_unlock(const StringName &p_id, bool p_from_sync) {
	Array entry;
	entry.push_back(p_id);
	entry.push_back(p_from_sync);
	Array result;
	result.push_back(entry);
	return result;
}

static Ref<Statistic> make_statistic(const StringName &p_id) {
	Ref<Statistic> statistic;
	statistic.instantiate();
	statistic->set_id(p_id);
	return statistic;
}

static Ref<AchievementCondition> make_condition(const StringName &p_statistic, AchievementCondition::Comparison p_compare, double p_value) {
	Ref<AchievementCondition> condition;
	condition.instantiate();
	condition->set_statistic(p_statistic);
	condition->set_compare(p_compare);
	condition->set_value(p_value);
	return condition;
}

static Ref<Achievement> make_achievement(const StringName &p_id, const TypedArray<AchievementCondition> &p_conditions = TypedArray<AchievementCondition>()) {
	Ref<Achievement> achievement;
	achievement.instantiate();
	achievement->set_id(p_id);
	achievement->set_conditions(p_conditions);
	return achievement;
}

// The game statistic resource (no id) holds the statistics of the tests.
static Ref<Statistics> game_statistics;

static void register_statistic(const StringName &p_id) {
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	if (game_statistics.is_null()) {
		game_statistics.instantiate();
	}
	TypedArray<Statistic> entries = game_statistics->get_entries();
	for (const Variant &item : entries) {
		if (Ref<Statistic>(item)->get_id() == p_id) {
			return;
		}
	}
	entries.push_back(make_statistic(p_id));
	game_statistics->set_entries(entries);
	if (statistics->has_statistics(StringName())) {
		statistics->unload_statistics(StringName());
	}
	statistics->add_statistics(game_statistics);
}

// An Achievements resource with the achievements "first_blood" (kills >= 1) and "killer" (kills >= 100). It registers the
// game statistic "kills" they read.
static Ref<Achievements> make_achievements(const StringName &p_id = StringName()) {
	register_statistic("kills");
	Ref<Achievements> resource;
	resource.instantiate();
	resource->set_id(p_id);
	TypedArray<Achievement> achievements;
	TypedArray<AchievementCondition> first;
	first.push_back(make_condition("kills", AchievementCondition::GREATER_EQUAL, 1));
	achievements.push_back(make_achievement("first_blood", first));
	TypedArray<AchievementCondition> killer;
	killer.push_back(make_condition("kills", AchievementCondition::GREATER_EQUAL, 100));
	achievements.push_back(make_achievement("killer", killer));
	resource->set_entries(achievements);
	return resource;
}

// Unloads every resource, clears the unlock state and the values.
static void clear_servers() {
	AchievementsServer *achievements = AchievementsServer::get_singleton();
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	const TypedArray<StringName> achievement_ids = achievements->get_loaded_ids();
	for (int i = 0; i < achievement_ids.size(); i++) {
		achievements->unload_achievements(achievement_ids[i]);
	}
	const TypedArray<StringName> statistic_ids = statistics->get_loaded_ids();
	for (int i = 0; i < statistic_ids.size(); i++) {
		statistics->unload_statistics(statistic_ids[i]);
	}
	game_statistics.unref();
	statistics->set_save_path(TestUtils::get_temp_path("statistics_missing.cfg"));
	achievements->set_save_path(TestUtils::get_temp_path("achievements_missing.cfg"));
	statistics->load();
	achievements->load();
	statistics->set_save_path(String());
	achievements->set_save_path(String());
	unlocked.clear();
}

TEST_CASE("[AchievementCondition] Compares a value") {
	Ref<AchievementCondition> condition = make_condition("kills", AchievementCondition::GREATER_EQUAL, 10);
	CHECK(condition->is_met(10));
	CHECK_FALSE(condition->is_met(9.5));
	condition->set_compare(AchievementCondition::LESS_THAN);
	CHECK(condition->is_met(9.5));
	condition->set_compare(AchievementCondition::NOT_EQUAL);
	CHECK_FALSE(condition->is_met(10));
	CHECK(AchievementCondition::find_compare("Greater_Equal") == AchievementCondition::GREATER_EQUAL);
	CHECK(AchievementCondition::find_compare("bigger") == -1);
	CHECK(String(AchievementCondition::get_compare_name(AchievementCondition::LESS_EQUAL)) == "less_equal");
}

TEST_CASE("[Achievements] Prefixes ids and round-trips achievements.json") {
	Ref<Achievements> resource = make_achievements("meatpack");
	CHECK(resource->get_prefixed_id("meat_master") == StringName("meatpack/meat_master"));
	resource->set_priority(3);
	Ref<Achievement> hidden = resource->get_entries()[1];
	hidden->set_hidden(true);
	hidden->set_category("Combat");
	hidden->set_order(2);
	hidden->set_match_mode(Achievement::MATCH_ANY);

	Ref<Achievements> copy;
	copy.instantiate();
	REQUIRE(copy->parse_json(resource->to_json()) == OK);
	CHECK(copy->get_id() == StringName("meatpack"));
	CHECK(copy->get_priority() == 3);
	REQUIRE(copy->get_entries().size() == 2);
	Ref<Achievement> achievement = copy->get_entries()[1];
	CHECK(achievement->get_id() == StringName("killer"));
	CHECK(achievement->is_hidden());
	CHECK(achievement->get_category() == "Combat");
	CHECK(achievement->get_order() == 2);
	CHECK(achievement->get_match_mode() == Achievement::MATCH_ANY);
	REQUIRE(achievement->get_conditions().size() == 1);
	Ref<AchievementCondition> condition = achievement->get_conditions()[0];
	CHECK(condition->get_statistic() == StringName("kills"));
	CHECK(condition->get_compare() == AchievementCondition::GREATER_EQUAL);
	CHECK(condition->get_value() == doctest::Approx(100.0));

	ERR_PRINT_OFF;
	CHECK(copy->parse_json("[1, 2]") != OK);
	CHECK(copy->parse_json("{ broken") != OK);
	ERR_PRINT_ON;
	CHECK(copy->get_entries().size() == 2); // A failed parse changes nothing.
}

TEST_CASE("[AchievementsServer] Unlocks from statistics and reports progress") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	clear_servers();
	server->connect("achievement_unlocked", callable_mp_static(&record_unlock));
	SIGNAL_WATCH(server, "achievement_progress_changed");
	SIGNAL_WATCH(server, "achievements_loaded");

	REQUIRE(server->add_achievements(make_achievements()) == OK);
	SIGNAL_CHECK("achievements_loaded", emission(StringName()));
	CHECK(statistics->has_statistic("kills"));
	CHECK(server->has_achievement("first_blood"));
	CHECK(server->get_achievement_ids().size() == 2);
	CHECK_FALSE(server->is_unlocked("first_blood"));
	CHECK(server->get_progress("killer") == doctest::Approx(0.0));

	statistics->add_value("kills", 1);
	CHECK(server->is_unlocked("first_blood"));
	CHECK(server->get_unlock_time("first_blood") > 0);
	CHECK(unlocked == one_unlock(StringName("first_blood"), false));
	SIGNAL_CHECK("achievement_progress_changed", emission(StringName("killer")));

	statistics->add_value("kills", 40);
	PackedFloat64Array progress = server->get_condition_progress("killer", 0);
	REQUIRE(progress.size() == 2);
	CHECK(progress[0] == doctest::Approx(41.0));
	CHECK(progress[1] == doctest::Approx(100.0));
	CHECK(server->get_progress("first_blood") == doctest::Approx(1.0));

	Ref<AchievementState> state = server->get_state("killer");
	REQUIRE(state.is_valid());
	CHECK(state->get_id() == StringName("killer"));
	CHECK_FALSE(state->is_unlocked());
	CHECK(state->get_condition_count() == 1);
	CHECK(state->get_condition_progress(0)[0] == doctest::Approx(41.0));
	CHECK(server->get_states().size() == 2);

	// Unlocking twice sends no second signal.
	unlocked.clear();
	CHECK(server->unlock("first_blood") == OK);
	CHECK(unlocked.is_empty());

	// A store sync carries from_sync.
	CHECK(server->sync_unlock("killer", 1700000000) == OK);
	CHECK(unlocked == one_unlock(StringName("killer"), true));
	CHECK(server->get_unlock_time("killer") == 1700000000);
	CHECK(server->get_state("killer")->is_from_sync());
	CHECK(server->get_condition_progress("killer", 0)[0] == doctest::Approx(100.0)); // Unlocked: full.

	SIGNAL_WATCH(server, "achievement_reset");
	CHECK(server->reset("killer") == OK);
	SIGNAL_CHECK("achievement_reset", emission(StringName("killer")));
	CHECK_FALSE(server->is_unlocked("killer"));
	CHECK(server->reset("killer") == OK);
	SIGNAL_CHECK_FALSE("achievement_reset");

	ERR_PRINT_OFF;
	CHECK(server->unlock("missing") == ERR_DOES_NOT_EXIST);
	CHECK(server->sync_unlock("missing") == ERR_DOES_NOT_EXIST);
	CHECK(server->reset("missing") == ERR_DOES_NOT_EXIST);
	CHECK(server->get_state("missing").is_null());
	CHECK(server->get_condition_progress("killer", 5).is_empty());
	ERR_PRINT_ON;

	SIGNAL_UNWATCH(server, "achievement_reset");
	SIGNAL_UNWATCH(server, "achievements_loaded");
	SIGNAL_UNWATCH(server, "achievement_progress_changed");
	server->disconnect("achievement_unlocked", callable_mp_static(&record_unlock));
	clear_servers();
}

TEST_CASE("[AchievementsServer] Match modes and achievements without conditions") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	clear_servers();
	register_statistic("deaths");
	register_statistic("time");

	Ref<Achievements> resource;
	resource.instantiate();
	TypedArray<AchievementCondition> both;
	both.push_back(make_condition("deaths", AchievementCondition::EQUAL, 0));
	both.push_back(make_condition("time", AchievementCondition::GREATER_EQUAL, 60));
	Ref<Achievement> careful = make_achievement("careful", both);
	Ref<Achievement> either = make_achievement("either", both.duplicate());
	either->set_match_mode(Achievement::MATCH_ANY);
	TypedArray<Achievement> list;
	list.push_back(careful);
	list.push_back(either);
	list.push_back(make_achievement("by_code"));
	resource->set_entries(list);

	// "deaths == 0" holds right away: ANY unlocks when the catalog is added, ALL waits for the time.
	REQUIRE(server->add_achievements(resource) == OK);
	CHECK(server->is_unlocked("either"));
	CHECK_FALSE(server->is_unlocked("careful"));
	CHECK(server->get_progress("careful") == doctest::Approx(0.5));
	statistics->set_value("time", 61);
	CHECK(server->is_unlocked("careful"));

	CHECK_FALSE(server->is_unlocked("by_code"));
	CHECK(server->get_progress("by_code") == doctest::Approx(0.0));
	CHECK(server->unlock("by_code") == OK);
	CHECK(server->get_progress("by_code") == doctest::Approx(1.0));
	clear_servers();
}

TEST_CASE("[AchievementsServer] Packs: prefix, collisions, priority and unload") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	clear_servers();
	register_statistic("enemies");

	// The pack reads the game statistics "kills" and "enemies".
	Ref<Achievements> pack = make_achievements("meatpack");
	Ref<Achievement> hunter = make_achievement("hunter");
	TypedArray<AchievementCondition> hunter_conditions;
	hunter_conditions.push_back(make_condition("enemies", AchievementCondition::GREATER_EQUAL, 2));
	hunter->set_conditions(hunter_conditions);
	TypedArray<Achievement> pack_achievements = pack->get_entries();
	pack_achievements.push_back(hunter);
	pack->set_entries(pack_achievements);

	REQUIRE(server->add_achievements(pack) == OK);
	CHECK(server->has_achievement("meatpack/first_blood"));
	statistics->add_value("kills", 1);
	CHECK(server->is_unlocked("meatpack/first_blood"));
	statistics->add_value("enemies", 2);
	CHECK(server->is_unlocked("meatpack/hunter"));

	ERR_PRINT_OFF;
	CHECK(server->add_achievements(make_achievements("meatpack")) == ERR_ALREADY_EXISTS);
	ERR_PRINT_ON;

	REQUIRE(server->unload_achievements("meatpack") == OK);
	CHECK(server->is_unlocked("meatpack/first_blood")); // The unlock state stays.

	// Equal full ids: the higher priority wins.
	Ref<Achievements> first = make_achievements("a");
	Ref<Achievements> second;
	second.instantiate();
	second->set_id("");
	Ref<Achievement> clash = make_achievement("a/killer");
	clash->set_display_name("From the game");
	TypedArray<Achievement> clash_list;
	clash_list.push_back(clash);
	second->set_entries(clash_list);
	second->set_priority(5);
	REQUIRE(server->add_achievements(first) == OK);
	REQUIRE(server->add_achievements(second) == OK);
	CHECK(server->get_achievement("a/killer")->get_display_name() == "From the game");
	second->set_priority(-5);
	REQUIRE(server->unload_achievements("") == OK);
	REQUIRE(server->add_achievements(second) == OK);
	CHECK(server->get_achievement("a/killer")->get_display_name() == "");
	clear_servers();
}

TEST_CASE("[AchievementsServer] Saves and loads the unlock state in its own file") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	clear_servers();
	const String path = TestUtils::get_temp_path("achievements_test.cfg");
	const String statistics_path = TestUtils::get_temp_path("achievements_test_statistics.cfg");
	DirAccess::remove_absolute(path);
	server->set_save_path(path);
	statistics->set_save_path(statistics_path);
	CHECK(server->get_save_path() == path);

	REQUIRE(server->add_achievements(make_achievements()) == OK);
	statistics->add_value("kills", 3);
	CHECK(server->is_unlocked("first_blood"));
	CHECK(server->is_dirty());
	CHECK(statistics->save() == OK);
	CHECK(server->save() == OK);
	CHECK_FALSE(server->is_dirty());

	Ref<ConfigFile> written;
	written.instantiate();
	REQUIRE(written->load(path) == OK);
	CHECK(int64_t(written->get_value("achievements", "first_blood")) == server->get_unlock_time("first_blood"));
	CHECK_FALSE(written->has_section("statistics")); // The statistics have their own file.

	// An unlock of resources that are not loaded is kept.
	written->set_value("achievements", "otherpack/old", 1600000000);
	REQUIRE(written->save(path) == OK);
	CHECK(server->reset("first_blood") == OK);
	SIGNAL_WATCH(server, "loaded");
	CHECK(server->load() == OK);
	SIGNAL_CHECK("loaded", emission_without_arguments());
	SIGNAL_UNWATCH(server, "loaded");
	CHECK(server->is_unlocked("first_blood"));
	CHECK(server->get_unlock_time("otherpack/old") == 1600000000);
	CHECK(server->save() == OK);
	REQUIRE(written->load(path) == OK);
	CHECK(written->has_section_key("achievements", "otherpack/old"));

	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(statistics_path);
	clear_servers();
}

TEST_CASE("[AchievementsServer] A failed save leaves the old file") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	clear_servers();
	const String path = TestUtils::get_temp_path("achievements_failed_save.cfg");
	REQUIRE(server->add_achievements(make_achievements()) == OK);
	server->set_save_path(path);
	server->unlock("first_blood");
	REQUIRE(server->save() == OK);
	const String old_text = FileAccess::get_file_as_string(path);
	server->unlock("killer");

	// A folder where the temporary file goes: it cannot be written.
	REQUIRE(DirAccess::make_dir_absolute(path + ".tmp") == OK);
	ERR_PRINT_OFF;
	CHECK(server->save() != OK);
	ERR_PRINT_ON;
	CHECK(server->is_dirty());
	CHECK(FileAccess::get_file_as_string(path) == old_text);
	DirAccess::remove_absolute(path + ".tmp");

	// A folder where the file goes: the temporary file is written but cannot be moved.
	const String folder = TestUtils::get_temp_path("achievements_failed_move.cfg");
	REQUIRE(DirAccess::make_dir_absolute(folder) == OK);
	server->set_save_path(folder);
	ERR_PRINT_OFF;
	CHECK(server->save() != OK);
	ERR_PRINT_ON;
	CHECK_FALSE(FileAccess::exists(folder + ".tmp"));

	DirAccess::remove_absolute(folder);
	DirAccess::remove_absolute(path);
	clear_servers();
}

TEST_CASE("[AchievementsServer] A save replaces the old file and leaves no temporary file") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	clear_servers();
	const String path = TestUtils::get_temp_path("achievements_replaced.cfg");
	REQUIRE(server->add_achievements(make_achievements()) == OK);
	server->set_save_path(path);
	server->unlock("first_blood");
	REQUIRE(server->save() == OK);
	server->unlock("killer");
	CHECK(server->save() == OK);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	CHECK(server->load() == OK);
	CHECK(server->is_unlocked("killer"));

	DirAccess::remove_absolute(path);
	clear_servers();
}

TEST_CASE("[AchievementsServer] Loads the temporary file when the file is missing") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	clear_servers();
	const String path = TestUtils::get_temp_path("achievements_restored.cfg");
	REQUIRE(server->add_achievements(make_achievements()) == OK);
	server->set_save_path(path);
	server->unlock("killer");
	REQUIRE(server->save() == OK);
	// What a failed move on Windows can leave: only the temporary file.
	REQUIRE(DirAccess::rename_absolute(path, path + ".tmp") == OK);
	CHECK(server->load() == OK);
	CHECK(server->is_unlocked("killer"));
	CHECK(FileAccess::exists(path));
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);

	// Cut off inside a line: the number would be wrong.
	{
		Ref<FileAccess> file = FileAccess::open(path + ".tmp", FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[achievements]\n\nkiller=1");
	}
	CHECK(server->load() == ERR_FILE_NOT_FOUND);
	DirAccess::remove_absolute(path + ".tmp");
	clear_servers();
}

TEST_CASE("[AchievementsServer] start() and the auto saves need analytics/achievements/enabled") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	clear_servers();
	const String path = TestUtils::get_temp_path("achievements_enabled.cfg");
	Ref<ConfigFile> file;
	file.instantiate();
	file->set_value("achievements", "killer", 1600000000);
	REQUIRE(file->save(path) == OK);
	server->set_save_path(path);
	REQUIRE(server->add_achievements(make_achievements()) == OK);

	server->start(); // Not enabled: loads nothing.
	CHECK_FALSE(server->is_unlocked("killer"));
	statistics->add_value("kills", 1);
	CHECK(server->is_dirty());
	server->save_on_suspend();
	CHECK(server->is_dirty()); // Not saved either.

	// Enabled: the file is loaded; the unlock of the current statistic value saves with the default mode On Unlock.
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_ENABLED, true);
	server->start();
	CHECK(server->is_unlocked("killer"));
	CHECK(server->is_unlocked("first_blood"));
	CHECK_FALSE(server->is_dirty());
	file.instantiate();
	REQUIRE(file->load(path) == OK);
	CHECK(file->has_section_key("achievements", "first_blood"));

	// Its own auto_save: Never saves nothing on quit-time hooks.
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_AUTO_SAVE, AchievementsServer::AUTO_SAVE_NEVER);
	CHECK(server->reset("first_blood") == OK);
	server->save_on_suspend();
	CHECK(server->is_dirty());
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_AUTO_SAVE, AchievementsServer::AUTO_SAVE_ON_UNLOCK);

	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_ENABLED, false);
	server->set_save_path(String());
	DirAccess::remove_absolute(path);
	clear_servers();
}

static void add_kills(int p_amount) {
	StatisticsServer::get_singleton()->add_value("kills", p_amount);
}

// Unlocks "first_blood" inside the signal and "killer" in a deferred call of it.
static void unlock_on_leaving() {
	add_kills(1);
	callable_mp_static(&add_kills).call_deferred(100);
}

// The ids in the file, "no file" without one.
static String get_saved_unlocks(const String &p_path) {
	Ref<ConfigFile> file;
	file.instantiate();
	if (!FileAccess::exists(p_path) || file->load(p_path) != OK) {
		return "no file";
	}
	Vector<String> ids = file->get_section_keys("achievements");
	ids.sort();
	return String(", ").join(ids);
}

TEST_CASE("[SceneTree][AchievementsServer] Saves after the signals of ApplicationServer") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	ApplicationServer *application = ApplicationServer::get_singleton();
	SceneTree *tree = SceneTree::get_singleton();
	ProjectSettings *settings = ProjectSettings::get_singleton();
	clear_servers();
	const String path = TestUtils::get_temp_path("achievements_background.cfg");
	DirAccess::remove_absolute(path);
	server->set_save_path(path);
	REQUIRE(server->add_achievements(make_achievements()) == OK);
	settings->set_setting(AchievementsServer::SETTING_ENABLED, true);
	// Not On Unlock: that mode would save before the signal is over.
	settings->set_setting(AchievementsServer::SETTING_AUTO_SAVE, AchievementsServer::AUTO_SAVE_INTERVAL);
	server->start();
	tree->get_root()->set_mode(Window::MODE_WINDOWED);
	application->start();
	const Callable on_leaving = callable_mp_static(&unlock_on_leaving);

	SUBCASE("An unlock in the signal and in its deferred call") {
		application->connect("background_entered", on_leaving);
		tree->notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(get_saved_unlocks(path) == "first_blood, killer");
		application->disconnect("background_entered", on_leaving);
	}

	SUBCASE("A report without a signal") {
		add_kills(1);
		tree->notification(MainLoop::NOTIFICATION_APPLICATION_PIP_MODE_ENTERED);
		tree->notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK_FALSE(application->is_application_in_background());
		CHECK(get_saved_unlocks(path) == "first_blood");
	}

	SUBCASE("Without an unlock there is no file") {
		tree->notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(get_saved_unlocks(path) == "no file");
	}

	SUBCASE("Never stays never") {
		settings->set_setting(AchievementsServer::SETTING_AUTO_SAVE, AchievementsServer::AUTO_SAVE_NEVER);
		application->connect("background_entered", on_leaving);
		tree->notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(server->is_dirty());
		CHECK(get_saved_unlocks(path) == "no file");
		application->disconnect("background_entered", on_leaving);
	}

	tree->notification(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
	tree->notification(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
	application->start();
	server->finish();
	settings->set_setting(AchievementsServer::SETTING_AUTO_SAVE, AchievementsServer::AUTO_SAVE_ON_UNLOCK);
	settings->set_setting(AchievementsServer::SETTING_ENABLED, false);
	server->set_save_path(String());
	DirAccess::remove_absolute(path);
	clear_servers();
}

TEST_CASE("[SceneTree][AchievementsServer] Paused and focus lost after quit() still save") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	SceneTree *tree = SceneTree::get_singleton();
	ProjectSettings *settings = ProjectSettings::get_singleton();
	clear_servers();
	const String path = TestUtils::get_temp_path("achievements_after_quit.cfg");
	DirAccess::remove_absolute(path);
	server->set_save_path(path);
	REQUIRE(server->add_achievements(make_achievements()) == OK);
	settings->set_setting(AchievementsServer::SETTING_ENABLED, true);
	// Not On Unlock: that mode would save before the notification.
	settings->set_setting(AchievementsServer::SETTING_AUTO_SAVE, AchievementsServer::AUTO_SAVE_INTERVAL);
	server->start();
	tree->quit();

	add_kills(1); // Unlocks "first_blood".
	tree->notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
	CHECK(get_saved_unlocks(path) == "first_blood");
	add_kills(100); // Unlocks "killer".
	tree->notification(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
	CHECK(get_saved_unlocks(path) == "first_blood, killer");

	tree->notification(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
	tree->notification(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
	server->finish();
	settings->set_setting(AchievementsServer::SETTING_AUTO_SAVE, AchievementsServer::AUTO_SAVE_ON_UNLOCK);
	settings->set_setting(AchievementsServer::SETTING_ENABLED, false);
	server->set_save_path(String());
	DirAccess::remove_absolute(path);
	clear_servers();
}

TEST_CASE("[AchievementsServer] Loads resources from .tres and achievements.json") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	clear_servers();
	const String tres_path = TestUtils::get_temp_path("achievements_resource.tres");
	const String json_path = TestUtils::get_temp_path("achievements.json");
	REQUIRE(ResourceSaver::save(make_achievements("tres"), tres_path) == OK);
	{
		Ref<FileAccess> file = FileAccess::open(json_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(make_achievements("json")->to_json());
	}
	SIGNAL_WATCH(server, "achievements_unloaded");
	CHECK(server->load_achievements(tres_path) == OK);
	CHECK(server->load_achievements(json_path) == OK);
	CHECK(server->has_achievements("tres"));
	CHECK(server->has_achievements("json"));
	CHECK(server->has_achievement("json/killer"));
	CHECK(server->unload_achievements("json") == OK);
	SIGNAL_CHECK("achievements_unloaded", emission(StringName("json")));
	SIGNAL_UNWATCH(server, "achievements_unloaded");

	ERR_PRINT_OFF;
	CHECK(server->load_achievements(TestUtils::get_temp_path("missing.json")) != OK);
	CHECK(server->unload_achievements("json") == ERR_DOES_NOT_EXIST);
	CHECK(server->add_achievements(Ref<Achievements>()) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	DirAccess::remove_absolute(tres_path);
	DirAccess::remove_absolute(json_path);
	clear_servers();
}

TEST_CASE("[AchievementsServer] auto_load_packs loads achievements.json of a mounted pack") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	clear_servers();
	const String pack_path = TestUtils::get_temp_path("achievements_pack.pck");
	{
		PCKPacker packer;
		REQUIRE(packer.pck_start(pack_path, 32, "0000000000000000000000000000000000000000000000000000000000000000") == OK);
		const CharString json = make_achievements("autopack")->to_json().utf8();
		PackedByteArray bytes;
		bytes.resize(json.length());
		memcpy(bytes.ptrw(), json.get_data(), json.length());
		REQUIRE(packer.add_file_from_buffer("achievements_pack_test/achievements.json", bytes) == OK);
		REQUIRE(packer.flush() == OK);
	}
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_ENABLED, true);
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_AUTO_LOAD_PACKS, true);
	TestPackMountGuard pack_mount_guard; // mount() must not switch `res://` directory access for later tests.
	REQUIRE(PCKPackageServer::get_singleton()->mount(pack_path) == OK);
	CHECK(server->has_achievements("autopack"));
	CHECK(server->has_achievement("autopack/first_blood"));
	REQUIRE(PCKPackageServer::get_singleton()->unmount(pack_path) == OK);
	CHECK_FALSE(server->has_achievements("autopack"));
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_AUTO_LOAD_PACKS, false);
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_ENABLED, false);
	DirAccess::remove_absolute(pack_path);
	clear_servers();
}

TEST_CASE("[AchievementsServer] A condition added after the load does not crash or unlock early") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	clear_servers();
	Ref<Achievements> resource = make_achievements();
	REQUIRE(server->add_achievements(resource) == OK);
	Ref<Achievement> killer = resource->get_entries()[1];
	TypedArray<AchievementCondition> conditions = killer->get_conditions();
	conditions.push_back(make_condition("kills", AchievementCondition::GREATER_EQUAL, 1));
	killer->set_conditions(conditions);
	statistics->add_value("kills", 100);
	CHECK(server->get_progress("killer") == doctest::Approx(0.5)); // The new condition is not in the snapshot: not met.
	PackedFloat64Array progress = server->get_condition_progress("killer", 1);
	REQUIRE(progress.size() == 2);
	CHECK(progress[0] == doctest::Approx(0.0));
	CHECK_FALSE(server->is_unlocked("killer"));
	CHECK(server->get_state("killer").is_valid());
	clear_servers();
}

TEST_CASE("[Achievements] Skips an achievement with an unknown compare") {
	Ref<Achievements> resource;
	resource.instantiate();
	ERR_PRINT_OFF;
	REQUIRE(resource->parse_json(R"({"id": "c", "entries": [
		{"id": "bad", "conditions": [{"statistic": "a", "compare": "greater_equal", "value": 1}, {"statistic": "b", "compare": "bigger", "value": 1}]},
		{"id": "good", "conditions": [{"statistic": "a", "compare": "greater_equal", "value": 1}]}]})") == OK);
	ERR_PRINT_ON;
	REQUIRE(resource->get_entries().size() == 1);
	Ref<Achievement> achievement = resource->get_entries()[0];
	CHECK(achievement->get_id() == StringName("good"));
}

TEST_CASE("[AchievementsServer] A pack with achievements that are loaded already is skipped") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	clear_servers();
	const String pack_path = TestUtils::get_temp_path("achievements_pack_twice.pck");
	{
		PCKPacker packer;
		REQUIRE(packer.pck_start(pack_path, 32, "0000000000000000000000000000000000000000000000000000000000000000") == OK);
		const CharString json = make_achievements("twice")->to_json().utf8();
		PackedByteArray bytes;
		bytes.resize(json.length());
		memcpy(bytes.ptrw(), json.get_data(), json.length());
		REQUIRE(packer.add_file_from_buffer("achievements_pack_twice_test/achievements.json", bytes) == OK);
		REQUIRE(packer.flush() == OK);
	}
	REQUIRE(server->add_achievements(make_achievements("twice")) == OK);
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_ENABLED, true);
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_AUTO_LOAD_PACKS, true);
	TestPackMountGuard pack_mount_guard; // mount() must not switch `res://` directory access for later tests.
	REQUIRE(PCKPackageServer::get_singleton()->mount(pack_path) == OK);
	CHECK(server->has_achievements("twice"));
	REQUIRE(PCKPackageServer::get_singleton()->unmount(pack_path) == OK);
	CHECK(server->has_achievements("twice")); // Not loaded by the pack: stays.
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_AUTO_LOAD_PACKS, false);
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_ENABLED, false);
	DirAccess::remove_absolute(pack_path);
	clear_servers();
}

#ifndef ADVANCED_GUI_DISABLED
// The achievement controls are registered only with the advanced GUI.
TEST_CASE("[SceneTree][AchievementItem][AchievementProgressBar] Show an achievement and follow the signals") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	StatisticsServer *statistics = StatisticsServer::get_singleton();
	clear_servers();
	Ref<Achievements> resource = make_achievements();
	Ref<Achievement> killer = resource->get_entries()[1];
	killer->set_display_name("Killer");
	killer->set_description("Defeat 100 enemies.");
	killer->set_hidden(true);
	REQUIRE(server->add_achievements(resource) == OK);

	AchievementItem *item = memnew(AchievementItem);
	item->set_achievement("killer");
	AchievementProgressBar *bar = memnew(AchievementProgressBar);
	bar->set_achievement("killer");
	bar->set_condition_index(0);
	Window *root = SceneTree::get_singleton()->get_root();
	root->add_child(item);
	root->add_child(bar);

	// Internal children: row -> column -> name label.
	Label *name_label = Object::cast_to<Label>(item->get_child(0, true)->get_child(1)->get_child(0));
	REQUIRE(name_label);
	CHECK(name_label->get_text() == "???"); // Hidden while locked.
	CHECK(bar->get_max() == doctest::Approx(100.0));
	statistics->add_value("kills", 25);
	CHECK(bar->get_value() == doctest::Approx(25.0));
	bar->set_condition_index(-1);
	CHECK(bar->get_max() == doctest::Approx(1.0));
	CHECK(bar->get_value() == doctest::Approx(0.0));
	statistics->add_value("kills", 75);
	CHECK(server->is_unlocked("killer"));
	CHECK(bar->get_value() == doctest::Approx(1.0));
	CHECK(name_label->get_text() == "Killer");

	memdelete(bar);
	memdelete(item);
	clear_servers();
}

TEST_CASE("[SceneTree][AchievementView] Lists, groups and filters the achievements") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	clear_servers();
	REQUIRE(server->add_achievements(make_achievements()) == OK);
	Ref<Achievement> first = server->get_achievement("first_blood");
	first->set_category("Combat");

	AchievementView *view = memnew(AchievementView);
	SceneTree::get_singleton()->get_root()->add_child(view);
	Node *list = nullptr;
	for (int i = 0; i < view->get_child_count(true); i++) {
		if (Object::cast_to<VBoxContainer>(view->get_child(i, true))) {
			list = view->get_child(i, true);
		}
	}
	REQUIRE(list);
	// "killer" without category first, then the title "Combat" and "first_blood".
	CHECK(list->get_child_count() == 3);
	CHECK(Object::cast_to<AchievementItem>(list->get_child(0))->get_achievement() == StringName("killer"));
	CHECK(Object::cast_to<Label>(list->get_child(1))->get_text() == "Combat");

	view->set_filter(AchievementView::FILTER_UNLOCKED);
	CHECK(list->get_child_count() == 0);
	server->unlock("killer");
	MessageQueue::get_singleton()->flush(); // The rebuild is deferred.
	CHECK(list->get_child_count() == 1);

	memdelete(view);
	clear_servers();
}

TEST_CASE("[SceneTree][AchievementPopup] Shows unlocks one after another") {
	AchievementsServer *server = AchievementsServer::get_singleton();
	clear_servers();
	REQUIRE(server->add_achievements(make_achievements()) == OK);
	AchievementPopup *popup = memnew(AchievementPopup);
	popup->set_duration(1.0);
	SceneTree::get_singleton()->get_root()->add_child(popup);
	CHECK_FALSE(popup->is_visible());

	server->unlock("first_blood");
	server->unlock("killer");
	CHECK(popup->is_visible());
	CHECK(popup->get_current_achievement() == StringName("first_blood"));
	CHECK(popup->get_queued_count() == 1);

	// A synced unlock is not shown by default.
	server->reset("killer");
	server->sync_unlock("killer");
	CHECK(popup->get_queued_count() == 1);

	memdelete(popup);
	clear_servers();
}
#endif // ADVANCED_GUI_DISABLED

} // namespace TestAchievementsServer
