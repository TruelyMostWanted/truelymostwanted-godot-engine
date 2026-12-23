/**************************************************************************/
/*  test_interval.cpp                                                     */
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

TEST_FORCE_LINK(test_interval)

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/pair.h"
#include "scene/gui/interval.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

namespace TestInterval {

// Writes down what the control reports, in order.
class RecordingInterval : public Interval {
	void _lower_changed(double p_value) { log += vformat("lower=%s ", p_value); }
	void _upper_changed(double p_value) { log += vformat("upper=%s ", p_value); }
	void _both_changed(double p_lower, double p_upper) {
		log += vformat("both=%s,%s ", p_lower, p_upper);
		if (get_lower_value() != p_lower || get_upper_value() != p_upper) {
			log += "MIXED ";
		}
	}

protected:
	void _values_changed(double p_lower, double p_upper) override { log += vformat("virtual=%s,%s ", p_lower, p_upper); }

public:
	String log;

	String take_log() {
		const String taken = log.strip_edges();
		log = String();
		return taken;
	}

	RecordingInterval() {
		connect("lower_value_changed", callable_mp(this, &RecordingInterval::_lower_changed));
		connect("upper_value_changed", callable_mp(this, &RecordingInterval::_upper_changed));
		connect("values_changed", callable_mp(this, &RecordingInterval::_both_changed));
	}
};

static RecordingInterval *create_in_tree() {
	RecordingInterval *interval = memnew(RecordingInterval);
	SceneTree::get_singleton()->get_root()->add_child(interval);
	return interval;
}

static void check_values(const Interval *p_interval, double p_lower, double p_upper) {
	CHECK_EQ(p_interval->get_lower_value(), p_lower);
	CHECK_EQ(p_interval->get_upper_value(), p_upper);
}

TEST_CASE("[SceneTree][Interval] REQ-2: Range, step and both values can be set") {
	Interval *interval = memnew(Interval);
	CHECK_EQ(interval->get_min_value(), 0.0);
	CHECK_EQ(interval->get_max_value(), 100.0);
	CHECK_EQ(interval->get_step(), 1.0);
	CHECK_EQ(interval->get_min_distance(), 0.0);
	CHECK_FALSE(interval->is_exp_edit());
	check_values(interval, 0.0, 100.0);

	SceneTree::get_singleton()->get_root()->add_child(interval);
	interval->set("min_value", -50.0);
	interval->set("max_value", 200.0);
	interval->set("step", 5.0);
	interval->set("min_distance", 10.0);
	interval->set("exp_edit", true);
	interval->set("lower_value", 20.0);
	interval->set("upper_value", 150.0);
	CHECK_EQ(double(interval->get("min_value")), -50.0);
	CHECK_EQ(double(interval->get("max_value")), 200.0);
	CHECK_EQ(double(interval->get("step")), 5.0);
	CHECK_EQ(double(interval->get("min_distance")), 10.0);
	CHECK(bool(interval->get("exp_edit")));
	CHECK_EQ(double(interval->get("lower_value")), 20.0);
	CHECK_EQ(double(interval->get("upper_value")), 150.0);
	memdelete(interval);
}

TEST_CASE("[Interval] The defaults are known, although the class cannot be instantiated") {
	const Pair<StringName, Variant> defaults[] = {
		{ "min_value", 0.0 },
		{ "max_value", 100.0 },
		{ "step", 1.0 },
		{ "exp_edit", false },
		{ "min_distance", 0.0 },
		{ "lower_value", 0.0 },
		{ "upper_value", 100.0 },
	};
	for (const Pair<StringName, Variant> &expected : defaults) {
		CAPTURE(expected.first);
		bool valid = false;
		CHECK_EQ(ClassDB::class_get_default_property_value("Interval", expected.first, &valid), expected.second);
		CHECK(valid);
	}
}

TEST_CASE("[SceneTree][Interval] REQ-3: The price filter survives saving and loading the scene") {
	Interval *interval = memnew(Interval);
	interval->set_max_value(100000.0);
	interval->set_exp_edit(true);
	interval->set_values(1000.0, 25000.0);

	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE_EQ(scene->pack(interval), OK);
	const String path = TestUtils::get_temp_path("interval_price_filter.tscn");
	REQUIRE_EQ(ResourceSaver::save(scene, path), OK);
	Ref<PackedScene> loaded_scene = ResourceLoader::load(path, "PackedScene", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded_scene.is_valid());
	Interval *loaded = Object::cast_to<Interval>(loaded_scene->instantiate());
	REQUIRE(loaded);
	SceneTree::get_singleton()->get_root()->add_child(loaded);
	CHECK_EQ(loaded->get_max_value(), 100000.0);
	CHECK(loaded->is_exp_edit());
	check_values(loaded, 1000.0, 25000.0);
	memdelete(loaded);
	memdelete(interval);
}

TEST_CASE("[SceneTree][Interval] REQ-4: A value stops at the other one and never moves it") {
	RecordingInterval *interval = create_in_tree();
	interval->set_values(20.0, 60.0);

	interval->set_lower_value(80.0);
	check_values(interval, 60.0, 60.0);
	interval->set_lower_value(20.0);
	interval->set_upper_value(10.0);
	check_values(interval, 20.0, 20.0);
	memdelete(interval);
}

TEST_CASE("[SceneTree][Interval] REQ-5: The minimum distance") {
	RecordingInterval *interval = create_in_tree();

	SUBCASE("A value stops that far from the other one") {
		interval->set_min_distance(10.0);
		interval->set_values(20.0, 60.0);
		interval->set_lower_value(55.0);
		check_values(interval, 50.0, 60.0);
		interval->set_upper_value(0.0);
		check_values(interval, 50.0, 60.0);
	}
	SUBCASE("A new distance moves the upper value up, at the end the lower value down") {
		interval->set_values(50.0, 55.0);
		interval->set_min_distance(10.0);
		check_values(interval, 50.0, 60.0);
		interval->set_values(95.0, 98.0);
		check_values(interval, 90.0, 100.0);
	}
	SUBCASE("A distance beside the steps counts as the next larger step") {
		interval->set_step(10.0);
		interval->set_min_distance(12.0);
		interval->set_values(50.0, 50.0);
		check_values(interval, 50.0, 70.0);
		CHECK_EQ(interval->get_min_distance(), 12.0);
	}
	SUBCASE("The end beside the steps") {
		interval->set_step(30.0);
		interval->set_min_distance(30.0);
		interval->set_values(90.0, 100.0);
		check_values(interval, 60.0, 100.0);
	}
	SUBCASE("Without steps") {
		interval->set_step(0.0);
		interval->set_min_distance(0.25);
		interval->set_values(1.5, 1.5);
		check_values(interval, 1.5, 1.75);
	}
	SUBCASE("Larger than the range: both values stay at the ends, the distance stays as it was set") {
		interval->set_min_distance(500.0);
		check_values(interval, 0.0, 100.0);
		interval->set_lower_value(40.0);
		interval->set_upper_value(60.0);
		check_values(interval, 0.0, 100.0);
		CHECK_EQ(interval->get_min_distance(), 500.0);
	}
	SUBCASE("Wrong input") {
		interval->set_min_distance(-5.0);
		CHECK_EQ(interval->get_min_distance(), 0.0);
		interval->set_min_distance(5.0);
		ErrorDetector detector;
		ERR_PRINT_OFF;
		interval->set_min_distance(Math::NaN);
		ERR_PRINT_ON;
		CHECK(detector.has_error);
		CHECK_EQ(interval->get_min_distance(), 5.0);
	}
	memdelete(interval);
}

TEST_CASE("[SceneTree][Interval] REQ-9: Signals come in order, and only for a real change") {
	RecordingInterval *interval = create_in_tree();

	interval->set_lower_value(20.0);
	CHECK_EQ(interval->take_log(), "virtual=20.0,100.0 lower=20.0 both=20.0,100.0");
	interval->set_upper_value(60.0);
	CHECK_EQ(interval->take_log(), "virtual=20.0,60.0 upper=60.0 both=20.0,60.0");
	interval->set_lower_value(20.0);
	interval->set_lower_value(20.3); // Rounded to 20.
	interval->set_upper_value(60.0);
	interval->set_values(20.0, 60.0);
	CHECK_EQ(interval->take_log(), "");

	SceneTree::get_singleton()->get_root()->remove_child(interval);
	interval->set_values(30.0, 40.0);
	CHECK_EQ(interval->take_log(), "");
	check_values(interval, 30.0, 40.0);
	memdelete(interval);
}

TEST_CASE("[SceneTree][Interval] REQ-12: Both values at once, with one message or without any") {
	RecordingInterval *interval = create_in_tree();
	interval->set_values(10.0, 20.0);
	CHECK_EQ(interval->take_log(), "virtual=10.0,20.0 lower=10.0 upper=20.0 both=10.0,20.0");
	// Neither stops at the old value of the other one.
	interval->set_values(50.0, 60.0);
	CHECK_EQ(interval->take_log(), "virtual=50.0,60.0 lower=50.0 upper=60.0 both=50.0,60.0");

	interval->set_values_no_signal(5.0, 6.0);
	check_values(interval, 5.0, 6.0);
	CHECK_EQ(interval->take_log(), "virtual=5.0,6.0");
	memdelete(interval);
}

TEST_CASE("[SceneTree][Interval] REQ-13: Wrong input") {
	RecordingInterval *interval = create_in_tree();
	interval->set_values(20.0, 60.0);

	SUBCASE("A single value outside of the range goes to its nearer end") {
		interval->set_lower_value(-500.0);
		interval->set_upper_value(Math::INF);
		check_values(interval, 0.0, 100.0);
	}
	SUBCASE("An error changes nothing") {
		(void)interval->take_log();
		int errors = 0;
		ERR_PRINT_OFF;
		for (int i = 0; i < 10; i++) {
			ErrorDetector detector;
			switch (i) {
				case 0:
					interval->set_values(50.0, 10.0);
					break;
				case 1:
					interval->set_values_no_signal(50.0, 10.0);
					break;
				case 2:
					interval->set_values(Math::NaN, 10.0);
					break;
				case 3:
					interval->set_values_no_signal(10.0, Math::NaN);
					break;
				case 4:
					interval->set_lower_value(Math::NaN);
					break;
				case 5:
					interval->set_upper_value(Math::NaN);
					break;
				case 6:
					interval->set_min_value(-Math::INF);
					break;
				case 7:
					interval->set_max_value(Math::INF);
					break;
				case 8:
					interval->set_step(Math::NaN);
					break;
				case 9:
					interval->set_step(Math::INF);
					break;
			}
			errors += detector.has_error ? 1 : 0;
		}
		ERR_PRINT_ON;
		CHECK_EQ(errors, 10);
		check_values(interval, 20.0, 60.0);
		CHECK_EQ(interval->get_min_value(), 0.0);
		CHECK_EQ(interval->get_max_value(), 100.0);
		CHECK_EQ(interval->get_step(), 1.0);
		CHECK_EQ(interval->take_log(), "");
	}
	memdelete(interval);
}

TEST_CASE("[SceneTree][Interval] REQ-14: Both values stay inside when the range changes") {
	RecordingInterval *interval = create_in_tree();
	interval->set_values(20.0, 60.0);
	(void)interval->take_log();

	interval->set_max_value(50.0);
	CHECK_EQ(interval->take_log(), "virtual=20.0,50.0 upper=50.0 both=20.0,50.0");
	interval->set_max_value(200.0);
	CHECK_EQ(interval->take_log(), "");
	check_values(interval, 20.0, 50.0);
	interval->set_min_value(30.0);
	CHECK_EQ(interval->take_log(), "virtual=30.0,50.0 lower=30.0 both=30.0,50.0");
	interval->set_min_value(300.0);
	CHECK_EQ(interval->get_max_value(), 300.0);
	check_values(interval, 300.0, 300.0);
	interval->set_max_value(10.0);
	CHECK_EQ(interval->get_max_value(), 300.0);
	memdelete(interval);
}

TEST_CASE("[SceneTree][Interval] REQ-15: Values follow the step, and both ends can be reached") {
	RecordingInterval *interval = create_in_tree();

	SUBCASE("Steps that do not fit") {
		interval->set_step(30.0);
		const double wanted[] = { 0.0, 14.0, 16.0, 44.0, 89.0, 94.0, 96.0, 100.0 };
		const double expected[] = { 0.0, 0.0, 30.0, 30.0, 90.0, 90.0, 100.0, 100.0 };
		for (int i = 0; i < 8; i++) {
			CAPTURE(wanted[i]);
			interval->set_values(0.0, wanted[i]);
			check_values(interval, 0.0, expected[i]);
		}
	}
	SUBCASE("Steps count from the minimum") {
		interval->set_min_value(5.0);
		interval->set_step(10.0);
		interval->set_values(22.0, 58.0);
		check_values(interval, 25.0, 55.0);
	}
	SUBCASE("A new step rounds at once, 0 does not round") {
		interval->set_step(0.0);
		interval->set_values(20.25, 60.75);
		check_values(interval, 20.25, 60.75);
		interval->set_step(-1.0);
		CHECK_EQ(interval->get_step(), 0.0);
		interval->set_step(1.0);
		check_values(interval, 20.0, 61.0);
	}
	memdelete(interval);
}

TEST_CASE("[SceneTree][Interval] REQ-16: The uneven scale") {
	RecordingInterval *interval = create_in_tree();
	interval->set_exp_edit(true);

	SUBCASE("From 0 to 100,000 in steps of 1, the table of the requirements") {
		interval->set_max_value(100000.0);
		CHECK_EQ(interval->ratio_to_value(0.0), 0.0);
		CHECK_EQ(interval->ratio_to_value(0.25), 18.0);
		CHECK_EQ(interval->ratio_to_value(0.5), 316.0);
		CHECK_EQ(interval->ratio_to_value(0.75), 5623.0);
		CHECK_EQ(interval->ratio_to_value(1.0), 100000.0);

		CHECK_EQ(interval->ratio_from_value(0.0), 0.0);
		CHECK_EQ(interval->ratio_from_value(316.0), doctest::Approx(0.5).epsilon(0.001));
		CHECK_EQ(interval->ratio_from_value(100000.0), 1.0);
	}
	SUBCASE("From 0 to 1") {
		interval->set_max_value(1.0);
		interval->set_step(0.01);
		CHECK_EQ(interval->ratio_to_value(0.0), 0.0);
		CHECK_EQ(interval->ratio_to_value(0.5), doctest::Approx(0.1));
		CHECK_EQ(interval->ratio_from_value(0.1), doctest::Approx(0.5));
		// Without steps, the curve starts at a thousandth.
		interval->set_step(0.0);
		CHECK_EQ(interval->ratio_to_value(0.5), doctest::Approx(0.0316228));
		// A step as large as the range: even.
		interval->set_step(1.0);
		CHECK_EQ(interval->ratio_from_value(0.25), 0.25);
	}
	SUBCASE("Above 0, the curve starts at the minimum") {
		interval->set_max_value(1000.0);
		interval->set_min_value(10.0);
		CHECK_EQ(interval->ratio_to_value(0.5), 100.0);
		CHECK_EQ(interval->ratio_from_value(100.0), doctest::Approx(0.5));
	}
	SUBCASE("Below 0, the scale is even and there is a warning") {
		const int warnings = interval->get_configuration_warnings().size();
		interval->set_min_value(-100.0);
		CHECK_EQ(interval->ratio_from_value(0.0), 0.5);
		CHECK_EQ(interval->ratio_to_value(0.75), 50.0);
		REQUIRE_EQ(interval->get_configuration_warnings().size(), warnings + 1);
		CHECK_EQ(interval->get_configuration_warnings()[warnings], "If \"Exp Edit\" is enabled, \"Min Value\" must be greater or equal to 0.");
	}
	SUBCASE("Even scale and wrong input") {
		interval->set_exp_edit(false);
		CHECK_EQ(interval->ratio_from_value(25.0), 0.25);
		CHECK_EQ(interval->ratio_to_value(0.254), 25.0);
		CHECK_EQ(interval->ratio_from_value(500.0), 1.0);
		CHECK_EQ(interval->ratio_to_value(-3.0), 0.0);
		interval->set_min_value(40.0);
		ErrorDetector detector;
		ERR_PRINT_OFF;
		CHECK_EQ(interval->ratio_from_value(Math::NaN), 0.0);
		CHECK(detector.has_error);
		detector.clear();
		CHECK_EQ(interval->ratio_to_value(Math::NaN), 40.0);
		CHECK(detector.has_error);
		ERR_PRINT_ON;
		interval->set_max_value(40.0);
		CHECK_EQ(interval->ratio_from_value(40.0), 0.0);
	}
	memdelete(interval);
}

struct SavedInterval {
	double min_value, max_value, step, min_distance, lower_value, upper_value;
};

TEST_CASE("[SceneTree][Interval] REQ-29: A loaded or duplicated control has exactly the saved values") {
	// The table of the requirements.
	const SavedInterval rows[] = {
		{ 0.0, 100.0, 1.0, 0.0, 60.0, 80.0 },
		{ 0.0, 100000.0, 1.0, 0.0, 1000.0, 25000.0 },
		{ 150.0, 300.0, 1.0, 0.0, 160.0, 200.0 },
		{ -100.0, -10.0, 1.0, 0.0, -80.0, -50.0 },
		{ 0.0, 200.0, 1.0, 30.0, 120.0, 160.0 },
		{ 0.0, 100.0, 30.0, 0.0, 90.0, 100.0 },
		{ 0.1, 1.0, 0.1, 0.2, 0.1, 0.3 },
	};
	for (const SavedInterval &row : rows) {
		CAPTURE(row.lower_value);
		CAPTURE(row.upper_value);
		Interval *interval = memnew(Interval);
		SceneTree::get_singleton()->get_root()->add_child(interval);
		interval->set_max_value(row.max_value);
		interval->set_min_value(row.min_value);
		interval->set_max_value(row.max_value);
		interval->set_step(row.step);
		interval->set_min_distance(row.min_distance);
		interval->set_values(row.lower_value, row.upper_value);
		check_values(interval, row.lower_value, row.upper_value);

		Interval *copy = Object::cast_to<Interval>(interval->duplicate());
		REQUIRE(copy);
		SceneTree::get_singleton()->get_root()->add_child(copy);
		check_values(copy, row.lower_value, row.upper_value);
		memdelete(copy);

		Ref<PackedScene> scene;
		scene.instantiate();
		REQUIRE_EQ(scene->pack(interval), OK);
		const String path = TestUtils::get_temp_path("interval_saved.tscn");
		REQUIRE_EQ(ResourceSaver::save(scene, path), OK);
		Ref<PackedScene> loaded_scene = ResourceLoader::load(path, "PackedScene", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded_scene.is_valid());
		Interval *loaded = Object::cast_to<Interval>(loaded_scene->instantiate());
		REQUIRE(loaded);
		SceneTree::get_singleton()->get_root()->add_child(loaded);
		check_values(loaded, row.lower_value, row.upper_value);
		memdelete(loaded);
		memdelete(interval);

		// By code, whichever of the two is set first, and also before the range.
		for (int order = 0; order < 4; order++) {
			CAPTURE(order);
			Interval *made = memnew(Interval);
			for (int part = 0; part < 2; part++) {
				if ((part == 0) == (order < 2)) {
					made->set_min_value(row.min_value);
					made->set_max_value(row.max_value);
					made->set_step(row.step);
					made->set_min_distance(row.min_distance);
				} else if (order % 2 == 0) {
					made->set_lower_value(row.lower_value);
					made->set_upper_value(row.upper_value);
				} else {
					made->set_upper_value(row.upper_value);
					made->set_lower_value(row.lower_value);
				}
			}
			check_values(made, row.lower_value, row.upper_value);
			memdelete(made);
		}
	}
}

TEST_CASE("[SceneTree][Interval] REQ-29: What was set before counts only until the scene tree") {
	Interval *interval = memnew(Interval);
	interval->set_max_value(100000.0);
	interval->set_lower_value(1000.0);
	check_values(interval, 100.0, 100.0);
	interval->set_upper_value(25000.0);
	check_values(interval, 1000.0, 25000.0);

	interval->set_max_value(500.0);
	check_values(interval, 500.0, 500.0);
	SceneTree::get_singleton()->get_root()->add_child(interval);
	interval->set_max_value(100000.0);
	check_values(interval, 500.0, 500.0);
	memdelete(interval);
}

TEST_CASE("[SceneTree][Interval] REQ-5, REQ-29: Before the scene tree, a too small distance moves the upper value up") {
	for (int order = 0; order < 3; order++) {
		CAPTURE(order);
		Interval *interval = memnew(Interval);
		if (order == 0) {
			interval->set_min_distance(10.0);
		}
		interval->set_upper_value(50.0);
		interval->set_lower_value(48.0);
		if (order == 1) {
			interval->set_min_distance(10.0);
		}
		if (order == 2) {
			interval->set_lower_value(10.0);
			interval->set_min_distance(10.0);
			interval->set_lower_value(48.0);
		}
		check_values(interval, 48.0, 58.0);

		// At the end of the range, the lower value moves down.
		interval->set_upper_value(98.0);
		interval->set_lower_value(95.0);
		check_values(interval, 90.0, 100.0);

		// In the scene tree, the value that is set stops, and the other one stays.
		SceneTree::get_singleton()->get_root()->add_child(interval);
		interval->set_values(20.0, 60.0);
		interval->set_lower_value(55.0);
		check_values(interval, 50.0, 60.0);
		memdelete(interval);
	}
}

#ifdef TOOLS_ENABLED
// Sets a property and brings it back as the inspector does: first the property, then the linked ones.
static void check_undo(Interval *p_interval, const StringName &p_property, double p_value) {
	CAPTURE(String(p_property));
	CAPTURE(p_value);
	const double max_value = p_interval->get_max_value();
	const double lower_value = p_interval->get_lower_value();
	const double upper_value = p_interval->get_upper_value();
	const Variant old_value = p_interval->get(p_property);
	const PackedStringArray linked = p_interval->call("_get_linked_undo_properties", p_property, p_value);
	LocalVector<Variant> old_linked;
	for (const String &property : linked) {
		old_linked.push_back(p_interval->get(property));
	}

	p_interval->set(p_property, p_value);
	CHECK((p_interval->get_lower_value() != lower_value || p_interval->get_upper_value() != upper_value));

	p_interval->set(p_property, old_value);
	for (int i = 0; i < linked.size(); i++) {
		p_interval->set(linked[i], old_linked[i]);
	}
	CHECK_EQ(p_interval->get_max_value(), max_value);
	check_values(p_interval, lower_value, upper_value);
}

TEST_CASE("[SceneTree][Interval] REQ-31: Undo brings back the range and both values") {
	Interval *interval = memnew(Interval);
	SceneTree::get_singleton()->get_root()->add_child(interval);
	interval->set_values(60.0, 80.0);
	check_undo(interval, "max_value", 10.0);
	check_undo(interval, "min_value", 90.0);
	check_undo(interval, "min_value", 500.0);
	check_undo(interval, "step", 50.0);
	check_undo(interval, "min_distance", 30.0);
	interval->set_values(70.0, 80.0);
	check_undo(interval, "step", 100.0);
	interval->set_values(10.0, 20.0);
	check_undo(interval, "step", 100.0);
	interval->set_min_distance(5.0);
	interval->set_values(60.0, 80.0);
	check_undo(interval, "max_value", 10.0);
	check_undo(interval, "min_distance", 70.0);
	memdelete(interval);
}
#endif // TOOLS_ENABLED

} // namespace TestInterval
