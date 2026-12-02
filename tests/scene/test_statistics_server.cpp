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

#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/time.h"
#include "scene/gui/statistic_label.h"
#include "scene/gui/statistics_view.h"
#include "scene/main/scene_tree.h"
#include "scene/main/statistics_server.h"
#include "scene/main/window.h"
#include "tests/test_utils.h"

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

// Leaves the singleton empty: unregisters everything and loads a missing file, which drops the kept values.
static void clear_server() {
	StatisticsServer *server = StatisticsServer::get_singleton();
	const TypedArray<StringName> ids = server->get_statistic_ids();
	for (int i = 0; i < ids.size(); i++) {
		server->unregister_statistic(ids[i]);
	}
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
	server->register_statistic(stack);
	CHECK(server->set_value("stack", 7) == OK);
	CHECK(int64_t(server->get_value("stack")) == 5);
	CHECK(server->add_value("stack", 3) == OK);
	CHECK(int64_t(server->get_value("stack")) == 10);
	clear_server();
}

TEST_CASE("[StatisticsServer] Returns read-only states") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	server->register_statistic(make_statistic("kills"));
	server->register_statistic(make_statistic("meters", Statistic::TYPE_FLOAT));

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
	CHECK(server->register_statistic(kills) == OK);
	CHECK(server->register_statistic(kills) == OK);
	CHECK(server->has_statistic("kills"));
	CHECK(server->get_statistic("kills") == kills);
	CHECK(int64_t(server->get_value("kills")) == 0);
	CHECK(server->get_statistic_ids().size() == 1);

	ERR_PRINT_OFF;
	CHECK(server->register_statistic(make_statistic("kills")) == ERR_ALREADY_EXISTS);
	CHECK(server->register_statistic(make_statistic(StringName())) == ERR_INVALID_PARAMETER);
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
	server->register_statistic(make_statistic("big"));
	server->register_statistic(make_statistic("meters", Statistic::TYPE_FLOAT));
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
	server->register_statistic(make_statistic("score"));
	server->register_statistic(make_statistic("meters", Statistic::TYPE_FLOAT));
	server->register_statistic(make_statistic("xp", Statistic::TYPE_INT, 0, 100, true));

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

	// Another section of the file stays; a value of an unregistered id is kept.
	Ref<ConfigFile> other;
	other.instantiate();
	other->set_value("achievements", "first_blood", true);
	other->set_value("statistics", "from_pack", 7);
	REQUIRE(other->save(path) == OK);

	server->register_statistic(make_statistic("kills"));
	server->register_statistic(make_statistic("meters", Statistic::TYPE_FLOAT));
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
	CHECK(bool(written->get_value("achievements", "first_blood")) == true);
	CHECK(int64_t(written->get_value("statistics", "kills")) == 12);
	CHECK(double(written->get_value("statistics", "meters")) == doctest::Approx(3.25));
	CHECK(int64_t(written->get_value("statistics", "from_pack")) == 7);
	CHECK(int64_t(written->get_value("statistics_changed_time", "kills")) == kills_time);
	CHECK_FALSE(written->has_section_key("statistics_changed_time", "from_pack"));

	server->reset_value("kills");
	CHECK(server->load() == OK);
	CHECK(int64_t(server->get_value("kills")) == 12);
	CHECK(server->get_state("kills")->get_changed_time() == kills_time);
	CHECK(server->register_statistic(make_statistic("from_pack")) == OK);
	CHECK(int64_t(server->get_value("from_pack")) == 7);
	CHECK(server->get_state("from_pack")->get_changed_time() == 0); // An old file has no time.

	// Unregistering keeps the value for the next registration.
	CHECK(server->unregister_statistic("kills") == OK);
	CHECK_FALSE(server->has_statistic("kills"));
	CHECK(server->register_statistic(make_statistic("kills")) == OK);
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
	server->register_statistic(level);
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
	server->unregister_statistic("level");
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
	server->register_statistic(make_statistic("kills"));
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

TEST_CASE("[SceneTree][StatisticLabel] Shows the value and follows statistic_changed") {
	StatisticsServer *server = StatisticsServer::get_singleton();
	clear_server();
	Ref<Statistic> kills = make_statistic("kills");
	kills->set_display_name("Enemies");
	server->register_statistic(kills);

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
	server->register_statistic(make_statistic("kills"));

	StatisticsView *view = memnew(StatisticsView);
	view->get_column_width(0); // Measured without rows.
	SceneTree::get_singleton()->get_root()->add_child(view);
	CHECK_FALSE(view->is_editable());
	Ref<DataTable> table = view->get_table();
	REQUIRE(table.is_valid());
	CHECK(table->get_row_count() == 1);
	CHECK(table->get_cell(0, 0) == Variant("kills"));

	server->register_statistic(make_statistic("meters", Statistic::TYPE_FLOAT));
	CHECK(table->get_row_count() == 2);
	server->add_value("meters", 1.5);
	CHECK(double(table->get_cell(1, 1)) == doctest::Approx(1.5));
	CHECK(view->is_column_expand(0));
	CHECK_FALSE(view->is_column_expand(1));
	server->register_statistic(make_statistic("a_much_longer_statistic_name_for_the_width"));
	CHECK(view->get_column_width(0) > view->get_column_width(1));
	memdelete(view);
	clear_server();
}

} // namespace TestStatisticsServer
