/**************************************************************************/
/*  test_statistics_server.cpp                                            */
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

TEST_FORCE_LINK(test_statistics_server)

#include "core/config/project_settings.h"
#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/pck_package_server.h"
#include "core/io/pck_packer.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/time.h"
#include "scene/gui/statistic_label.h"
#include "scene/gui/statistics_view.h"
#include "scene/main/application_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/statistics_server.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For the text servers.

namespace TestStatisticsServer {

// statistic_changed has four arguments: SignalWatcher takes up to three.
static Array changes;

static Array change(const StringName &p_id, const Variant &p_old_value, const Variant &p_new_value, bool p_from_sync) {
	Array result;
	result.push_back(p_id);
	result.push_back(p_old_value);
	result.push_back(p_new_value);
	result.push_back(p_from_sync);
	return result;
}

static void record_change(const StringName &p_id, const Variant &p_old_value, const Variant &p_new_value, bool p_from_sync) {
	changes.push_back(change(p_id, p_old_value, p_new_value, p_from_sync));
}

// What SIGNAL_CHECK expects for one emission: [[arguments]].
static Array emission(const Variant &p_argument) {
	Array arguments;
	arguments.push_back(p_argument);
	Array result;
	result.push_back(arguments);
	return result;
}

static Ref<Statistic> make_statistic(const StringName &p_id, Statistic::Type p_type = Statistic::TYPE_INT, double p_min = -Math::INF, double p_max = Math::INF, bool p_increment_only = false) {
	Ref<Statistic> statistic;
	statistic.instantiate();
	statistic->set_id(p_id);
	statistic->set_value_type(p_type);
	statistic->set_min_value(p_min);
	statistic->set_max_value(p_max);
	statistic->set_increment_only(p_increment_only);
	return statistic;
}

// The game resource (no id) holds the statistics a test registers one by one.
static Ref<Statistics> game;

static Error register_statistic(StatisticsServer *p_server, const Ref<Statistic> &p_statistic) {
	if (p_statistic.is_null() || p_statistic->get_id() == StringName()) {
		return ERR_INVALID_PARAMETER;
	}
	if (game.is_null()) {
		game.instantiate();
	}
	TypedArray<Statistic> entries = game->get_entries();
	if (!entries.has(p_statistic)) {
		entries.push_back(p_statistic);
		game->set_entries(entries);
	}
	if (p_server->has_statistics(StringName())) {
		p_server->unload_statistics(StringName());
	}
	return p_server->add_statistics(game);
}

static Error unregister_statistic(StatisticsServer *p_server, const StringName &p_id) {
	if (!p_server->has_statistic(p_id)) {
		return ERR_DOES_NOT_EXIST;
	}
	TypedArray<Statistic> entries = game->get_entries();
	entries.erase(p_server->get_statistic(p_id));
	game->set_entries(entries);
	p_server->unload_statistics(StringName());
	return p_server->add_statistics(game);
}

// Leaves the singleton empty: unloads everything and loads a missing file, which drops the kept values.
static void clear_server() {
	StatisticsServer *server = StatisticsServer::get_singleton();
	const TypedArray<StringName> ids = server->get_loaded_ids();
	for (int i = 0; i < ids.size(); i++) {
		server->unload_statistics(ids[i]);
	}
	game.unref();
	server->set_save_path(TestUtils::get_temp_path("statistics_missing.cfg"));
	server->load();
	server->set_save_path(String());
	changes.clear();
}

TEST_CASE("[Statistic] Converts and clamps values") {
	Ref<Statistic> counter = make_statistic("counter", Statistic::TYPE_INT, 0, 10);
	Variant value;
	CHECK(counter->convert_value(5, value));
	CHECK(value.get_type() == Variant::INT);
	CHECK(int64_t(value) == 5);
	CHECK(counter->convert_value(7.9, value));
	CHECK(value.get_type() == Variant::INT);
	CHECK(int64_t(value) == 7);
	CHECK(counter->convert_value(-3, value));
	CHECK(int64_t(value) == 0);
	CHECK(counter->convert_value(99.0, value));
	CHECK(int64_t(value) == 10);
	CHECK_FALSE(counter->convert_value("5", value));
	CHECK_FALSE(counter->convert_value(Math::NaN, value));

	Ref<Statistic> distance = make_statistic("distance", Statistic::TYPE_FLOAT, 0.0, 100.5);
	CHECK(distance->convert_value(3, value));
	CHECK(value.get_type() == Variant::FLOAT);
	CHECK(double(value) == doctest::Approx(3.0));
	CHECK(distance->convert_value(200, value));
	CHECK(double(value) == doctest::Approx(100.5));

	Ref<Statistic> huge = make_statistic("huge");
	CHECK(huge->convert_value(Math::INF, value));
	CHECK(int64_t(value) == INT64_MAX);
	CHECK(huge->convert_value(INT64_MAX, value));
	CHECK(int64_t(value) == INT64_MAX);

	Ref<Statistic> with_minimum = make_statistic("with_minimum", Statistic::TYPE_INT, 5, 10);
	CHECK(int64_t(with_minimum->get_typed_default()) == 5);
}

TEST_CASE("[Statistic] Rounds values to a multiple of step") {
	Variant value;
	Ref<Statistic> price = make_statistic("price", Statistic::TYPE_FLOAT);
	price->set_step(0.25);
	CHECK(price->convert_value(1.1, value));
	CHECK(double(value) == doctest::Approx(1.0));
	CHECK(price->convert_value(1.13, value));
	CHECK(double(value) == doctest::Approx(1.25));
	CHECK(price->get_step() == doctest::Approx(0.25));

	Ref<Statistic> stack = make_statistic("stack", Statistic::TYPE_INT);
	stack->set_step(5);
	CHECK(stack->convert_value(12, value));
	CHECK(value.get_type() == Variant::INT);
	CHECK(int64_t(value) == 10);
	CHECK(stack->convert_value(13, value));
	CHECK(int64_t(value) == 15);
	CHECK(stack->convert_value(-13, value));
	CHECK(int64_t(value) == -15);
	CHECK(stack->convert_value(INT64_MAX, value));
	CHECK(int64_t(value) > INT64_MAX - 5);

	Ref<Statistic> plain = make_statistic("plain", Statistic::TYPE_FLOAT);
	CHECK(plain->convert_value(1.123456, value));
	CHECK(double(value) == doctest::Approx(1.123456));
	plain->set_step(-3);
	CHECK(plain->get_step() == 0.0);

	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	register_statistic(server, stack);
	CHECK(server->set_value("stack", 7) == OK);
	CHECK(int64_t(server->get_value("stack")) == 5);
	CHECK(server->add_value("stack", 3) == OK);
	CHECK(int64_t(server->get_value("stack")) == 10);
	clear_server();
}

TEST_CASE("[StatisticsServer] Returns read-only states") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	register_statistic(server, make_statistic("kills"));
	register_statistic(server, make_statistic("meters", Statistic::TYPE_FLOAT));

	Ref<StatisticState> state = server->get_state("kills");
	REQUIRE(state.is_valid());
	CHECK(state->get_id() == StringName("kills"));
	CHECK(int64_t(state->get_value()) == 0);
	CHECK(state->get_changed_time() == 0);
	CHECK_FALSE(state->is_from_sync());

	const int64_t before = int64_t(Time::get_singleton()->get_unix_time_from_system());
	server->add_value("kills", 3);
	Ref<StatisticState> changed = server->get_state("kills");
	CHECK(int64_t(changed->get_value()) == 3);
	CHECK(changed->get_changed_time() >= before);
	CHECK_FALSE(changed->is_from_sync());
	CHECK(int64_t(state->get_value()) == 0); // A state is a copy.

	server->sync_value("kills", 8);
	CHECK(server->get_state("kills")->is_from_sync());
	CHECK(server->get_states().size() == 2);

	ERR_PRINT_OFF;
	CHECK(server->get_state("unknown").is_null());
	ERR_PRINT_ON;
	clear_server();
}

TEST_CASE("[StatisticsServer] Registers, changes and refuses values") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	REQUIRE(server);
	clear_server();
	server->connect(SNAME("statistic_changed"), callable_mp_static(&record_change));

	Ref<Statistic> kills = make_statistic("kills", Statistic::TYPE_INT, 0, 100, true);
	CHECK(register_statistic(server, kills) == OK);
	CHECK(register_statistic(server, kills) == OK);
	CHECK(server->has_statistic("kills"));
	CHECK(server->get_statistic("kills") == kills);
	CHECK(int64_t(server->get_value("kills")) == 0);
	CHECK(server->get_statistic_ids().size() == 1);

	ERR_PRINT_OFF;
	CHECK(server->add_statistics(game) == ERR_ALREADY_EXISTS);
	CHECK(server->add_statistics(Ref<Statistics>()) == ERR_INVALID_PARAMETER);
	CHECK(server->unload_statistics("missing") == ERR_DOES_NOT_EXIST);
	CHECK(register_statistic(server, make_statistic(StringName())) == ERR_INVALID_PARAMETER);
	CHECK(server->add_value("unknown", 1) == ERR_DOES_NOT_EXIST);
	CHECK(server->get_value("unknown") == Variant());
	CHECK(server->set_value("kills", "ten") == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;

	CHECK(server->add_value("kills", 1) == OK);
	CHECK(server->add_value("kills", 2.7) == OK);
	CHECK(int64_t(server->get_value("kills")) == 3);
	CHECK(server->set_value("kills", 500) == OK);
	CHECK(int64_t(server->get_value("kills")) == 100);
	CHECK(server->set_value("kills", 100) == OK);
	CHECK(server->is_dirty());

	ERR_PRINT_OFF;
	CHECK(server->set_value("kills", 50) == ERR_INVALID_PARAMETER);
	CHECK(server->add_value("kills", -1) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(int64_t(server->get_value("kills")) == 100);

	CHECK(server->sync_value("kills", 40) == OK);
	CHECK(int64_t(server->get_value("kills")) == 40);
	CHECK(server->reset_value("kills") == OK);
	CHECK(int64_t(server->get_value("kills")) == 0);

	Array expected;
	expected.push_back(change("kills", 0, 1, false));
	expected.push_back(change("kills", 1, 3, false));
	expected.push_back(change("kills", 3, 100, false));
	expected.push_back(change("kills", 100, 40, true));
	expected.push_back(change("kills", 40, 0, false));
	CHECK(changes == expected);

	server->disconnect(SNAME("statistic_changed"), callable_mp_static(&record_change));
	clear_server();
}

TEST_CASE("[StatisticsServer] Adds without overflow and mixes INT and FLOAT") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	register_statistic(server, make_statistic("big"));
	register_statistic(server, make_statistic("meters", Statistic::TYPE_FLOAT));
	CHECK(server->set_value("big", INT64_MAX - 1) == OK);
	CHECK(server->add_value("big", 5) == OK);
	CHECK(int64_t(server->get_value("big")) == INT64_MAX);
	CHECK(server->add_value("meters", 2) == OK);
	CHECK(server->add_value("meters", 0.5) == OK);
	CHECK(server->get_value("meters").get_type() == Variant::FLOAT);
	CHECK(double(server->get_value("meters")) == doctest::Approx(2.5));
	clear_server();
}

TEST_CASE("[StatisticsServer] Subtracts, raises and lowers values") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	register_statistic(server, make_statistic("score"));
	register_statistic(server, make_statistic("meters", Statistic::TYPE_FLOAT));
	register_statistic(server, make_statistic("xp", Statistic::TYPE_INT, 0, 100, true));

	CHECK(server->set_value("score", 10) == OK);
	CHECK(server->subtract_value("score", 3) == OK);
	CHECK(int64_t(server->get_value("score")) == 7);
	CHECK(server->subtract_value("score", 1) == OK);
	CHECK(int64_t(server->get_value("score")) == 6);
	CHECK(server->set_value("score", INT64_MIN + 1) == OK);
	CHECK(server->subtract_value("score", 5) == OK);
	CHECK(int64_t(server->get_value("score")) == INT64_MIN);
	CHECK(server->set_value("meters", 2.5) == OK);
	CHECK(server->subtract_value("meters", 0.5) == OK);
	CHECK(double(server->get_value("meters")) == doctest::Approx(2.0));

	// Only a change emits the signal.
	CHECK(server->set_value("score", 10) == OK);
	changes.clear();
	server->connect(SNAME("statistic_changed"), callable_mp_static(&record_change));
	CHECK(server->raise_value("score", 4) == OK);
	CHECK(int64_t(server->get_value("score")) == 10);
	CHECK(changes.is_empty());
	CHECK(server->raise_value("score", 12) == OK);
	CHECK(int64_t(server->get_value("score")) == 12);
	CHECK(changes.size() == 1);
	CHECK(server->lower_value("score", 20) == OK);
	CHECK(int64_t(server->get_value("score")) == 12);
	CHECK(changes.size() == 1);
	CHECK(server->lower_value("score", 5) == OK);
	CHECK(int64_t(server->get_value("score")) == 5);
	CHECK(server->raise_value("meters", 9.5) == OK);
	CHECK(double(server->get_value("meters")) == doctest::Approx(9.5));
	server->disconnect(SNAME("statistic_changed"), callable_mp_static(&record_change));

	ERR_PRINT_OFF;
	CHECK(server->raise_value("unknown", 1) == ERR_DOES_NOT_EXIST);
	CHECK(server->lower_value("score", "low") == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;

	// increment_only refuses a lower value, also from subtract_value and lower_value, but raise_value is fine.
	CHECK(server->set_value("xp", 50) == OK);
	ERR_PRINT_OFF;
	CHECK(server->subtract_value("xp", 1) == ERR_INVALID_PARAMETER);
	CHECK(server->lower_value("xp", 10) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(server->raise_value("xp", 60) == OK);
	CHECK(int64_t(server->get_value("xp")) == 60);
	CHECK(server->raise_value("xp", 10) == OK);
	CHECK(int64_t(server->get_value("xp")) == 60);
	clear_server();
}

TEST_CASE("[StatisticsServer] Saves and loads a ConfigFile") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	const String path = TestUtils::get_temp_path("statistics_test.cfg");
	DirAccess::remove_absolute(path);

	// A value of an unregistered id is kept.
	Ref<ConfigFile> other;
	other.instantiate();
	other->set_value("statistics", "from_pack", 7);
	REQUIRE(other->save(path) == OK);

	register_statistic(server, make_statistic("kills"));
	register_statistic(server, make_statistic("meters", Statistic::TYPE_FLOAT));
	server->set_save_path(path);
	CHECK(server->get_save_path() == path);
	CHECK(server->load() == OK);
	CHECK_FALSE(server->has_statistic("from_pack"));

	server->add_value("kills", 12);
	server->add_value("meters", 3.25);
	const int64_t kills_time = server->get_state("kills")->get_changed_time();
	CHECK(kills_time > 0);
	CHECK(server->save() == OK);
	CHECK_FALSE(server->is_dirty());

	Ref<ConfigFile> written;
	written.instantiate();
	REQUIRE(written->load(path) == OK);
	CHECK_FALSE(written->has_section("achievements")); // The achievements have their own file.
	CHECK(int64_t(written->get_value("statistics", "kills")) == 12);
	CHECK(double(written->get_value("statistics", "meters")) == doctest::Approx(3.25));
	CHECK(int64_t(written->get_value("statistics", "from_pack")) == 7);
	CHECK(int64_t(written->get_value("statistics_changed_time", "kills")) == kills_time);
	CHECK_FALSE(written->has_section_key("statistics_changed_time", "from_pack"));

	server->reset_value("kills");
	CHECK(server->load() == OK);
	CHECK(int64_t(server->get_value("kills")) == 12);
	CHECK(server->get_state("kills")->get_changed_time() == kills_time);
	CHECK(register_statistic(server, make_statistic("from_pack")) == OK);
	CHECK(int64_t(server->get_value("from_pack")) == 7);
	CHECK(server->get_state("from_pack")->get_changed_time() == 0); // An old file has no time.

	// Unregistering keeps the value for the next registration.
	CHECK(unregister_statistic(server, "kills") == OK);
	CHECK_FALSE(server->has_statistic("kills"));
	CHECK(register_statistic(server, make_statistic("kills")) == OK);
	CHECK(int64_t(server->get_value("kills")) == 12);

	// A missing file resets every value to its default.
	DirAccess::remove_absolute(path);
	CHECK(server->load() == ERR_FILE_NOT_FOUND);
	CHECK(int64_t(server->get_value("kills")) == 0);
	clear_server();
}

TEST_CASE("[StatisticsServer] Applies changed limits to the stored value") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	server->connect(SNAME("statistic_changed"), callable_mp_static(&record_change));
	Ref<Statistic> level = make_statistic("level");
	register_statistic(server, level);
	server->set_value("level", 50);
	changes.clear();

	level->set_max_value(10);
	CHECK(int64_t(server->get_value("level")) == 10);
	CHECK(changes.size() == 1);
	CHECK(changes[0] == change("level", 50, 10, false));
	level->set_max_value(100);
	level->set_min_value(20);
	CHECK(int64_t(server->get_value("level")) == 20);
	level->set_value_type(Statistic::TYPE_FLOAT);
	CHECK(server->get_value("level").get_type() == Variant::FLOAT);

	// An unregistered statistic does not touch the kept value.
	unregister_statistic(server, "level");
	level->set_min_value(30);
	server->disconnect(SNAME("statistic_changed"), callable_mp_static(&record_change));
	clear_server();
}

TEST_CASE("[StatisticsServer] Replaces an unreadable save file") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	const String path = TestUtils::get_temp_path("statistics_damaged.cfg");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(String("[statistics") + String::chr(10) + "kills = = =" + String::chr(10));
	}
	register_statistic(server, make_statistic("kills"));
	server->set_save_path(path);
	server->add_value("kills", 4);
	ERR_PRINT_OFF;
	CHECK(server->save() == OK);
	ERR_PRINT_ON;
	CHECK(server->load() == OK);
	CHECK(int64_t(server->get_value("kills")) == 4);
	DirAccess::remove_absolute(path);
	clear_server();
}

TEST_CASE("[StatisticsServer] A failed save leaves the old file") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	const String path = TestUtils::get_temp_path("statistics_failed_save.cfg");
	register_statistic(server, make_statistic("kills"));
	server->set_save_path(path);
	server->add_value("kills", 1);
	REQUIRE(server->save() == OK);
	const String old_text = FileAccess::get_file_as_string(path);
	server->add_value("kills", 1);

	// A folder where the temporary file goes: it cannot be written.
	REQUIRE(DirAccess::make_dir_absolute(path + ".tmp") == OK);
	ERR_PRINT_OFF;
	CHECK(server->save() != OK);
	ERR_PRINT_ON;
	CHECK(server->is_dirty());
	CHECK(FileAccess::get_file_as_string(path) == old_text);
	DirAccess::remove_absolute(path + ".tmp");

	// A folder where the file goes: the temporary file is written but cannot be moved.
	const String folder = TestUtils::get_temp_path("statistics_failed_move.cfg");
	REQUIRE(DirAccess::make_dir_absolute(folder) == OK);
	server->set_save_path(folder);
	ERR_PRINT_OFF;
	CHECK(server->save() != OK);
	ERR_PRINT_ON;
	CHECK_FALSE(FileAccess::exists(folder + ".tmp"));

	DirAccess::remove_absolute(folder);
	DirAccess::remove_absolute(path);
	clear_server();
}

TEST_CASE("[StatisticsServer] A save replaces the old file and leaves no temporary file") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	const String path = TestUtils::get_temp_path("statistics_replaced.cfg");
	register_statistic(server, make_statistic("kills"));
	server->set_save_path(path);
	server->add_value("kills", 1);
	REQUIRE(server->save() == OK);
	server->add_value("kills", 1);
	CHECK(server->save() == OK);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	CHECK(server->load() == OK);
	CHECK(int64_t(server->get_value("kills")) == 2);

	DirAccess::remove_absolute(path);
	clear_server();
}

TEST_CASE("[StatisticsServer] Loads the temporary file when the file is missing") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	const String path = TestUtils::get_temp_path("statistics_restored.cfg");
	register_statistic(server, make_statistic("kills"));
	server->set_save_path(path);
	server->add_value("kills", 12);
	REQUIRE(server->save() == OK);
	// What a failed move on Windows can leave: only the temporary file.
	REQUIRE(DirAccess::rename_absolute(path, path + ".tmp") == OK);
	CHECK(server->load() == OK);
	CHECK(int64_t(server->get_value("kills")) == 12);
	CHECK(FileAccess::exists(path));
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);

	// Cut off inside a line: the number would be wrong.
	{
		Ref<FileAccess> file = FileAccess::open(path + ".tmp", FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("[statistics]\n\nkills=1");
	}
	CHECK(server->load() == ERR_FILE_NOT_FOUND);
	DirAccess::remove_absolute(path + ".tmp");
	clear_server();
}

TEST_CASE("[Statistics] Converts to and from JSON") {
	Ref<Statistics> source;
	source.instantiate();
	source->set_id("pack");
	source->set_priority(5);
	TypedArray<Statistic> entries;
	entries.push_back(make_statistic("kills", Statistic::TYPE_INT, 0, 100, true));
	entries.push_back(make_statistic("meters", Statistic::TYPE_FLOAT));
	source->set_entries(entries);
	CHECK(source->get_prefixed_id("kills") == StringName("pack/kills"));

	Ref<Statistics> parsed;
	parsed.instantiate();
	CHECK(parsed->parse_json(source->to_json()) == OK);
	CHECK(parsed->get_id() == StringName("pack"));
	CHECK(parsed->get_priority() == 5);
	REQUIRE(parsed->get_entries().size() == 2);
	Ref<Statistic> kills = parsed->get_entries()[0];
	CHECK(kills->get_id() == StringName("kills"));
	CHECK(kills->get_max_value() == 100);
	CHECK(kills->is_increment_only());
	Ref<Statistic> meters = parsed->get_entries()[1];
	CHECK(meters->get_value_type() == Statistic::TYPE_FLOAT);
	CHECK(Math::is_inf(meters->get_max_value()));

	ERR_PRINT_OFF;
	CHECK(parsed->parse_json("[1]") == ERR_PARSE_ERROR);
	CHECK(parsed->parse_json("{") != OK);
	ERR_PRINT_ON;
	CHECK(parsed->get_entries().size() == 2); // A failed parse keeps the content.
}

TEST_CASE("[StatisticsServer] Loads resources with prefix and unloads them") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	SIGNAL_WATCH(server, "statistics_loaded");
	SIGNAL_WATCH(server, "statistics_unloaded");

	Ref<Statistics> base;
	base.instantiate();
	base->set_id("base");
	TypedArray<Statistic> base_entries;
	base_entries.push_back(make_statistic("kills", Statistic::TYPE_INT, 0, 10));
	base->set_entries(base_entries);

	CHECK(server->add_statistics(base) == OK);
	CHECK(server->has_statistics("base"));
	CHECK(server->get_statistics("base") == base);
	CHECK(server->get_loaded_ids().size() == 1);
	CHECK(server->has_statistic("base/kills"));
	CHECK_FALSE(server->has_statistic("kills")); // The resource keeps its local ids.
	CHECK(server->set_value("base/kills", 50) == OK);
	CHECK(int64_t(server->get_value("base/kills")) == 10);
	SIGNAL_CHECK("statistics_loaded", emission(StringName("base")));

	CHECK(server->unload_statistics("base") == OK);
	SIGNAL_CHECK("statistics_unloaded", emission(StringName("base")));
	CHECK_FALSE(server->has_statistics("base"));
	CHECK_FALSE(server->has_statistic("base/kills"));
	CHECK(server->add_statistics(base) == OK);
	CHECK(int64_t(server->get_value("base/kills")) == 10); // The kept value returns.

	SIGNAL_UNWATCH(server, "statistics_loaded");
	SIGNAL_UNWATCH(server, "statistics_unloaded");
	clear_server();
}

TEST_CASE("[StatisticsServer] Lets the higher priority win") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	Ref<Statistics> low;
	low.instantiate();
	low->set_id("a");
	TypedArray<Statistic> low_entries;
	low_entries.push_back(make_statistic("x", Statistic::TYPE_INT, 0, 10));
	low->set_entries(low_entries);
	// The same full id "a/x" from a resource without prefix.
	Ref<Statistics> high;
	high.instantiate();
	high->set_priority(3);
	TypedArray<Statistic> high_entries;
	high_entries.push_back(make_statistic("a/x", Statistic::TYPE_INT, 0, 100));
	high->set_entries(high_entries);

	CHECK(server->add_statistics(low) == OK);
	CHECK(server->set_value("a/x", 50) == OK);
	CHECK(int64_t(server->get_value("a/x")) == 10);
	CHECK(server->add_statistics(high) == OK);
	CHECK(server->get_statistic("a/x")->get_max_value() == 100);
	CHECK(int64_t(server->get_value("a/x")) == 10);
	CHECK(server->unload_statistics(StringName()) == OK);
	CHECK(server->get_statistic("a/x")->get_max_value() == 10); // The lower definition is back.
	clear_server();
}

TEST_CASE("[StatisticsServer] Loads statistics.json and resource files") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	const String json_path = TestUtils::get_temp_path("statistics_defs.json");
	Ref<Statistics> source;
	source.instantiate();
	source->set_id("json");
	TypedArray<Statistic> entries;
	entries.push_back(make_statistic("jumps"));
	source->set_entries(entries);
	{
		Ref<FileAccess> file = FileAccess::open(json_path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(source->to_json());
	}
	CHECK(server->load_statistics(json_path) == OK);
	CHECK(server->has_statistic("json/jumps"));
	ERR_PRINT_OFF;
	CHECK(server->load_statistics(json_path) == ERR_ALREADY_EXISTS);
	CHECK(server->load_statistics("") == ERR_FILE_BAD_PATH);
	CHECK(server->load_statistics(TestUtils::get_temp_path("statistics_missing.json")) != OK);
	ERR_PRINT_ON;
	DirAccess::remove_absolute(json_path);
	clear_server();
}

TEST_CASE("[StatisticsServer] Loads statistics.json of a mounted pack only when enabled") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	const String pack_path = TestUtils::get_temp_path("statistics_pack.pck");
	{
		Ref<Statistics> source;
		source.instantiate();
		source->set_id("packed");
		TypedArray<Statistic> entries;
		entries.push_back(make_statistic("steps"));
		source->set_entries(entries);
		PCKPacker packer;
		REQUIRE(packer.pck_start(pack_path, 32, "0000000000000000000000000000000000000000000000000000000000000000") == OK);
		const CharString json = source->to_json().utf8();
		PackedByteArray bytes;
		bytes.resize(json.length());
		memcpy(bytes.ptrw(), json.get_data(), json.length());
		REQUIRE(packer.add_file_from_buffer("statistics_pack_test/statistics.json", bytes) == OK);
		REQUIRE(packer.flush() == OK);
	}
	ProjectSettings *settings = ProjectSettings::get_singleton();
	// `auto_load_packs` alone loads nothing: the server is not enabled.
	settings->set_setting(StatisticsServer::SETTING_AUTO_LOAD_PACKS, true);
	TestPackMountGuard pack_mount_guard; // mount() must not switch `res://` directory access for later tests.
	REQUIRE(PCKPackageServer::get_singleton()->mount(pack_path) == OK);
	CHECK_FALSE(server->has_statistics("packed"));
	REQUIRE(PCKPackageServer::get_singleton()->unmount(pack_path) == OK);

	settings->set_setting(StatisticsServer::SETTING_ENABLED, true);
	REQUIRE(PCKPackageServer::get_singleton()->mount(pack_path) == OK);
	CHECK(server->has_statistics("packed"));
	CHECK(server->has_statistic("packed/steps"));
	REQUIRE(PCKPackageServer::get_singleton()->unmount(pack_path) == OK);
	CHECK_FALSE(server->has_statistics("packed"));

	settings->set_setting(StatisticsServer::SETTING_ENABLED, false);
	settings->set_setting(StatisticsServer::SETTING_AUTO_LOAD_PACKS, false);
	DirAccess::remove_absolute(pack_path);
	clear_server();
}

TEST_CASE("[StatisticsServer] start() and the auto saves need analytics/statistics/enabled") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	const String path = TestUtils::get_temp_path("statistics_enabled.cfg");
	Ref<ConfigFile> file;
	file.instantiate();
	file->set_value("statistics", "kills", 5);
	REQUIRE(file->save(path) == OK);
	register_statistic(server, make_statistic("kills"));
	server->set_save_path(path);

	server->start(); // Not enabled: loads nothing.
	CHECK(int64_t(server->get_value("kills")) == 0);
	server->add_value("kills", 2);
	server->save_on_suspend();
	CHECK(server->is_dirty()); // Not saved either.

	ProjectSettings::get_singleton()->set_setting(StatisticsServer::SETTING_ENABLED, true);
	server->start();
	CHECK(int64_t(server->get_value("kills")) == 5);
	server->add_value("kills", 2);
	server->save_on_unlock(); // The default mode is On Unlock.
	CHECK_FALSE(server->is_dirty());
	server->add_value("kills", 1);
	server->finish(); // Saves on quit.
	file.instantiate();
	REQUIRE(file->load(path) == OK);
	CHECK(int64_t(file->get_value("statistics", "kills")) == 8);

	ProjectSettings::get_singleton()->set_setting(StatisticsServer::SETTING_ENABLED, false);
	server->set_save_path(String());
	DirAccess::remove_absolute(path);
	clear_server();
}

static void add_kills(int p_amount) {
	StatisticsServer::get_singleton()->add_value("kills", p_amount);
}

// Changes the value inside the signal and once more in a deferred call of it.
static void add_kills_on_leaving() {
	StatisticsServer::get_singleton()->add_value("kills", 1);
	callable_mp_static(&add_kills).call_deferred(10);
}

static void send_notification(int p_notification) {
	SceneTree::get_singleton()->notification(p_notification);
}

// -1: there is no file.
static int64_t get_saved_kills(const String &p_path) {
	Ref<ConfigFile> file;
	file.instantiate();
	return FileAccess::exists(p_path) && file->load(p_path) == OK ? int64_t(file->get_value("statistics", "kills", 0)) : -1;
}

TEST_CASE("[SceneTree][StatisticsServer] Saves after the signals of ApplicationServer") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	ApplicationServer *application = ApplicationServer::get_singleton();
	ProjectSettings *settings = ProjectSettings::get_singleton();
	clear_server();
	const String path = TestUtils::get_temp_path("statistics_background.cfg");
	DirAccess::remove_absolute(path);
	register_statistic(server, make_statistic("kills"));
	server->set_save_path(path);
	settings->set_setting(StatisticsServer::SETTING_ENABLED, true);
	server->start();
	SceneTree::get_singleton()->get_root()->set_mode(Window::MODE_WINDOWED);
	application->start();
	MessageQueue::get_singleton()->flush(); // No save of an earlier test case may be waiting.
	const Callable on_leaving = callable_mp_static(&add_kills_on_leaving);

	SUBCASE("A value changed in the signal and in its deferred call") {
		application->connect("background_entered", on_leaving);
		send_notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(get_saved_kills(path) == 11);
		application->disconnect("background_entered", on_leaving);
	}

	SUBCASE("The same while the deferred calls are running already") {
		application->connect("background_entered", on_leaving);
		callable_mp_static(&send_notification).call_deferred(int(MainLoop::NOTIFICATION_APPLICATION_PAUSED));
		MessageQueue::get_singleton()->flush();
		CHECK(get_saved_kills(path) == 11);
		application->disconnect("background_entered", on_leaving);
	}

	SUBCASE("The same when only the focus is lost") {
		application->connect("focus_exited", on_leaving);
		send_notification(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		CHECK(get_saved_kills(path) == -1); // The game runs on, so it saves behind the deferred calls.
		MessageQueue::get_singleton()->flush();
		CHECK(get_saved_kills(path) == 11);
		application->disconnect("focus_exited", on_leaving);
	}

	SUBCASE("All windows are minimized") {
		application->connect("background_entered", on_leaving);
		application->set_windows_visible(false);
		CHECK(get_saved_kills(path) == -1);
		MessageQueue::get_singleton()->flush();
		CHECK(get_saved_kills(path) == 11);
		application->disconnect("background_entered", on_leaving);
	}

	SUBCASE("The platform ends picture-in-picture while paused, without a notification") {
		send_notification(MainLoop::NOTIFICATION_APPLICATION_PIP_MODE_ENTERED);
		send_notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		server->add_value("kills", 1);
		CHECK(get_saved_kills(path) == -1);
		application->set_picture_in_picture(false);
		CHECK(get_saved_kills(path) == 1);
	}

	SUBCASE("Both leaving signals together save once") {
		application->connect("focus_exited", on_leaving);
		application->connect("background_entered", on_leaving);
		SIGNAL_WATCH(server, "saved");
		send_notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		Array one_save;
		one_save.push_back(Array());
		SIGNAL_CHECK("saved", one_save);
		SIGNAL_UNWATCH(server, "saved");
		CHECK(get_saved_kills(path) == 22);
		application->disconnect("focus_exited", on_leaving);
		application->disconnect("background_entered", on_leaving);
	}

	SUBCASE("A report without a signal") {
		server->add_value("kills", 1);
		send_notification(MainLoop::NOTIFICATION_APPLICATION_PIP_MODE_ENTERED);
		send_notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK_FALSE(application->is_application_in_background());
		CHECK(get_saved_kills(path) == 1);
		send_notification(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		server->add_value("kills", 1);
		send_notification(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
		CHECK(get_saved_kills(path) == 2);
	}

	SUBCASE("Unchanged values write no file") {
		send_notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(get_saved_kills(path) == -1);
	}

	SUBCASE("Never stays never") {
		settings->set_setting(StatisticsServer::SETTING_AUTO_SAVE, StatisticsServer::AUTO_SAVE_NEVER);
		application->connect("background_entered", on_leaving);
		send_notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
		CHECK(server->is_dirty());
		CHECK(get_saved_kills(path) == -1);
		application->disconnect("background_entered", on_leaving);
		settings->set_setting(StatisticsServer::SETTING_AUTO_SAVE, StatisticsServer::AUTO_SAVE_ON_UNLOCK);
	}

	send_notification(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
	send_notification(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
	application->start();
	server->finish();
	settings->set_setting(StatisticsServer::SETTING_ENABLED, false);
	server->set_save_path(String());
	DirAccess::remove_absolute(path);
	clear_server();
}

// iOS runs on after quit() and never reaches finish(), so these two notifications have to save.
TEST_CASE("[SceneTree][StatisticsServer] Paused and focus lost after quit() still save") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	ApplicationServer *application = ApplicationServer::get_singleton();
	ProjectSettings *settings = ProjectSettings::get_singleton();
	clear_server();
	const String path = TestUtils::get_temp_path("statistics_after_quit.cfg");
	DirAccess::remove_absolute(path);
	register_statistic(server, make_statistic("kills"));
	server->set_save_path(path);
	settings->set_setting(StatisticsServer::SETTING_ENABLED, true);
	server->start();
	SceneTree::get_singleton()->get_root()->set_mode(Window::MODE_WINDOWED);
	application->start();
	SIGNAL_WATCH(application, "focus_exited");
	SIGNAL_WATCH(application, "background_entered");
	SceneTree::get_singleton()->quit();

	server->add_value("kills", 1);
	callable_mp_static(&add_kills).call_deferred(10);
	send_notification(MainLoop::NOTIFICATION_APPLICATION_PAUSED);
	CHECK(get_saved_kills(path) == 1); // The deferred call did not run early.
	server->add_value("kills", 1);
	send_notification(MainLoop::NOTIFICATION_APPLICATION_FOCUS_OUT);
	CHECK(get_saved_kills(path) == 2);

	SIGNAL_CHECK_FALSE("focus_exited");
	SIGNAL_CHECK_FALSE("background_entered");
	CHECK_FALSE(application->is_application_in_background());

	SIGNAL_UNWATCH(application, "focus_exited");
	SIGNAL_UNWATCH(application, "background_entered");
	MessageQueue::get_singleton()->flush();
	send_notification(MainLoop::NOTIFICATION_APPLICATION_RESUMED);
	send_notification(MainLoop::NOTIFICATION_APPLICATION_FOCUS_IN);
	application->start();
	server->finish();
	settings->set_setting(StatisticsServer::SETTING_ENABLED, false);
	server->set_save_path(String());
	DirAccess::remove_absolute(path);
	clear_server();
}

#ifndef ADVANCED_GUI_DISABLED
// StatisticLabel and StatisticsView are registered only with the advanced GUI.
TEST_CASE("[SceneTree][StatisticLabel] Shows the value and follows statistic_changed") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	Ref<Statistic> kills = make_statistic("kills");
	kills->set_display_name("Enemies");
	register_statistic(server, kills);

	StatisticLabel *label = memnew(StatisticLabel);
	label->set_statistic("kills");
	SceneTree::get_singleton()->get_root()->add_child(label);
	CHECK(label->get_text() == "Enemies: 0");
	server->add_value("kills", 3);
	CHECK(label->get_text() == "Enemies: 3");
	label->set_format("{value}");
	CHECK(label->get_text() == "3");
	label->set_statistic("missing");
	CHECK(label->get_text() == "");
	memdelete(label);
	clear_server();
}

TEST_CASE("[SceneTree][StatisticsView] Lists the statistics read-only") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	register_statistic(server, make_statistic("kills"));

	StatisticsView *view = memnew(StatisticsView);
	view->get_column_width(0); // Measured without rows.
	SceneTree::get_singleton()->get_root()->add_child(view);
	CHECK_FALSE(view->is_editable());
	Ref<DataTable> table = view->get_table();
	REQUIRE(table.is_valid());
	CHECK(table->get_row_count() == 1);
	CHECK(table->get_cell(0, 0) == Variant("kills"));

	register_statistic(server, make_statistic("meters", Statistic::TYPE_FLOAT));
	CHECK(table->get_row_count() == 2);
	server->add_value("meters", 1.5);
	CHECK(double(table->get_cell(1, 1)) == doctest::Approx(1.5));
	CHECK(view->is_column_expand(0));
	CHECK_FALSE(view->is_column_expand(1));
#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
	// Widths follow the measured text; the dummy text server measures every text as empty.
	register_statistic(server, make_statistic("a_much_longer_statistic_name_for_the_width"));
	CHECK(view->get_column_width(0) > view->get_column_width(1));
#endif // MODULE_TEXT_SERVER_FB_ENABLED || MODULE_TEXT_SERVER_ADV_ENABLED
	memdelete(view);
	clear_server();
}
#endif // ADVANCED_GUI_DISABLED

} // namespace TestStatisticsServer
