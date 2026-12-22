/**************************************************************************/
/*  test_bitmask_edit.cpp                                                 */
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

TEST_FORCE_LINK(test_bitmask_edit)

#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/gui/bitmask_edit.h"
#include "scene/resources/packed_scene.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

namespace TestBitmaskEdit {

static uint32_t get_property_usage(const BitmaskEdit *p_edit, const String &p_name) {
	List<PropertyInfo> properties;
	p_edit->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == p_name) {
			return property.usage;
		}
	}
	return PROPERTY_USAGE_NONE;
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-1: up to 128 bits, each one on its own") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	CHECK(edit->get_bit_count() == 32);
	CHECK(edit->get_value() == 0);
	CHECK(edit->get_high_value() == 0);

	const int counts[] = { 1, 8, 64, 65, 128 };
	for (const int count : counts) {
		edit->set_bit_count(count);
		CHECK(edit->get_bit_count() == count);
	}

	for (int i = 1; i <= 128; i++) {
		INFO("Bit ", i);
		edit->set_bit_value(i, true);
		const uint64_t bit = uint64_t(1) << ((i - 1) % 64);
		CHECK(uint64_t(edit->get_value()) == (i <= 64 ? bit : 0));
		CHECK(uint64_t(edit->get_high_value()) == (i <= 64 ? 0 : bit));
		edit->set_bit_value(i, false);
		CHECK(edit->get_value() == 0);
		CHECK(edit->get_high_value() == 0);
	}
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] The inspector shows high_value only above 64 bits") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	edit->set_bit_count(64);
	CHECK_FALSE((get_property_usage(edit, "high_value") & PROPERTY_USAGE_EDITOR));
	CHECK((get_property_usage(edit, "high_value") & PROPERTY_USAGE_STORAGE));
	CHECK((get_property_usage(edit, "value") & PROPERTY_USAGE_EDITOR));

	SIGNAL_WATCH(edit, "property_list_changed");
	edit->set_bit_count(65);
	Array one_emission = { {} };
	SIGNAL_CHECK("property_list_changed", one_emission);
	CHECK((get_property_usage(edit, "high_value") & PROPERTY_USAGE_EDITOR));
	CHECK((get_property_usage(edit, "high_value") & PROPERTY_USAGE_STORAGE));
	SIGNAL_UNWATCH(edit, "property_list_changed");
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-11: several units and the mixed state") {
	BitmaskEdit *edit = memnew(BitmaskEdit);

	SUBCASE("show_values() gives on, off or mixed") {
		edit->show_values({ 5, 4 }); // Swimmers on, Walkers mixed.
		CHECK(edit->get_value() == 4);
		CHECK(edit->is_bit_mixed(1));
		CHECK_FALSE(edit->get_bit_value(1));
		CHECK_FALSE(edit->is_bit_mixed(2));
		CHECK_FALSE(edit->get_bit_value(2));
		CHECK_FALSE(edit->is_bit_mixed(3));
		CHECK(edit->get_bit_value(3));
	}

	SUBCASE("One unit has no mixed bit") {
		edit->show_values({ 5, 4 });
		edit->show_values({ 5 });
		CHECK(edit->get_value() == 5);
		CHECK_FALSE(edit->is_bit_mixed(1));
	}

	SUBCASE("An empty list turns bits 1 to 64 off, without an error") {
		edit->set_bit_count(128);
		edit->set_high_value(3);
		edit->set_bit_mixed(70, true);
		edit->show_values({ 5, 4 });
		ErrorDetector error_detector;
		edit->show_values({});
		CHECK_FALSE(error_detector.has_error);
		CHECK(edit->get_value() == 0);
		CHECK_FALSE(edit->is_bit_mixed(1));
		CHECK(edit->get_high_value() == 3);
		CHECK(edit->is_bit_mixed(70));
	}

	SUBCASE("Bit 64 can be mixed") {
		edit->set_bit_count(64);
		edit->show_values({ INT64_MIN, 0 });
		CHECK(edit->is_bit_mixed(64));
		CHECK(edit->get_value() == 0);
	}

	SUBCASE("set_bit_mixed() turns the bit off") {
		edit->set_bit_count(128);
		edit->set_value(5);
		edit->set_high_value(3);
		edit->set_bit_mixed(1, true);
		edit->set_bit_mixed(66, true);
		CHECK(edit->is_bit_mixed(1));
		CHECK(edit->is_bit_mixed(66));
		CHECK_FALSE(edit->get_bit_value(66));
		CHECK(edit->get_value() == 4);
		CHECK(edit->get_high_value() == 1);

		// Ending the mixed state leaves the bit off, a bit that is not mixed stays as it is.
		edit->set_bit_mixed(1, false);
		edit->set_bit_mixed(3, false);
		CHECK_FALSE(edit->is_bit_mixed(1));
		CHECK(edit->get_value() == 4);
		CHECK(edit->is_bit_mixed(66));
	}

	SUBCASE("A new number or bit ends the mixed state of its bits") {
		edit->set_bit_count(128);
		edit->set_bit_mixed(1, true);
		edit->set_bit_mixed(2, true);
		edit->set_bit_mixed(65, true);

		edit->set_bit_value(1, true);
		CHECK_FALSE(edit->is_bit_mixed(1));
		CHECK(edit->get_bit_value(1));
		CHECK(edit->is_bit_mixed(2));

		edit->set_value(0);
		CHECK_FALSE(edit->is_bit_mixed(2));
		CHECK(edit->is_bit_mixed(65));

		edit->set_high_value(0);
		CHECK_FALSE(edit->is_bit_mixed(65));
	}
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-12: a change by a script is silent") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	CHECK(edit->has_signal("bit_toggled"));
	CHECK(edit->has_signal("value_changed"));

	SIGNAL_WATCH(edit, "bit_toggled");
	SIGNAL_WATCH(edit, "value_changed");
	edit->set_bit_count(128);
	edit->set_value(5);
	edit->set_high_value(3);
	edit->set_bit_value(2, true);
	edit->set_bit_value(70, true);
	edit->set_bit_mixed(3, true);
	edit->set_bit_mixed(3, false);
	edit->show_values({ 5, 4 });
	SIGNAL_CHECK_FALSE("bit_toggled");
	SIGNAL_CHECK_FALSE("value_changed");
	SIGNAL_UNWATCH(edit, "bit_toggled");
	SIGNAL_UNWATCH(edit, "value_changed");
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-13: one bit by the number of its cell") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	edit->set_value(5); // Walkers and Swimmers.
	CHECK(edit->get_bit_value(1));
	CHECK_FALSE(edit->get_bit_value(2));
	CHECK(edit->get_bit_value(3));
	CHECK_FALSE(edit->get_bit_value(4));

	edit->set_bit_value(2, true); // Flyers.
	CHECK(edit->get_value() == 7);
	edit->set_bit_value(1, false);
	CHECK(edit->get_value() == 6);

	edit->set_bit_count(128);
	edit->set_high_value(2);
	CHECK_FALSE(edit->get_bit_value(65));
	CHECK(edit->get_bit_value(66));
	edit->set_bit_value(70, true);
	CHECK(edit->get_bit_value(70));
	CHECK(edit->get_high_value() == 34);
	CHECK(edit->get_value() == 6);

	// Bit 64 makes the number negative.
	edit->set_value(0);
	edit->set_bit_value(64, true);
	CHECK(edit->get_value() == INT64_MIN);
	CHECK(edit->get_bit_value(64));
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-14: bits above bit_count keep their state") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	edit->set_bit_count(8);
	edit->set_value(0x101); // Bits 1 and 9.
	edit->set_high_value(5);
	CHECK(edit->get_value() == 0x101);
	CHECK(edit->get_high_value() == 5);

	edit->set_bit_value(1, false);
	CHECK(edit->get_value() == 0x100);

	edit->set_bit_count(128);
	CHECK(edit->get_bit_value(9));
	CHECK(edit->get_bit_value(65));
	edit->set_bit_mixed(70, true);
	edit->set_bit_count(1);
	edit->set_bit_count(128);
	CHECK(edit->get_value() == 0x100);
	CHECK(edit->get_high_value() == 5);
	CHECK(edit->is_bit_mixed(70));
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-15: a wrong number is an error and changes nothing") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	edit->set_value(5);
	edit->set_high_value(3);
	edit->set_bit_mixed(2, true);

	const int wrong_counts[] = { -1, 0, 129 };
	for (const int count : wrong_counts) {
		INFO("Count ", count);
		ErrorDetector error_detector;
		ERR_PRINT_OFF;
		edit->set_bit_count(count);
		ERR_PRINT_ON;
		CHECK(error_detector.has_error);
		CHECK(edit->get_bit_count() == 32);
	}

	const int wrong_bits[] = { -1, 0, 33, 65, 129 };
	for (const int bit_number : wrong_bits) {
		INFO("Bit ", bit_number);
		ErrorDetector error_detector;
		ERR_PRINT_OFF;
		CHECK_FALSE(edit->get_bit_value(bit_number));
		CHECK(error_detector.has_error);
		error_detector.clear();
		CHECK_FALSE(edit->is_bit_mixed(bit_number));
		CHECK(error_detector.has_error);
		error_detector.clear();
		edit->set_bit_value(bit_number, true);
		CHECK(error_detector.has_error);
		error_detector.clear();
		edit->set_bit_mixed(bit_number, true);
		CHECK(error_detector.has_error);
		ERR_PRINT_ON;
		CHECK(edit->get_value() == 5);
		CHECK(edit->get_high_value() == 3);
		CHECK(edit->is_bit_mixed(2));
	}

	// No bit above the count became mixed.
	edit->set_bit_count(128);
	CHECK_FALSE(edit->is_bit_mixed(33));
	CHECK_FALSE(edit->is_bit_mixed(65));
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-21: a scene keeps all 128 bits, not the mixed state") {
	const int64_t numbers[][2] = {
		{ -1, -1 }, // All 128 bits.
		{ INT64_MIN, INT64_MIN }, // Bits 64 and 128.
		{ (int64_t(1) << 53) + 1, INT64_MAX }, // Not exact as a float.
	};
	const char *extensions[] = { "tscn", "scn" };
	for (const char *extension : extensions) {
		const String path = TestUtils::get_temp_path(String("bitmask_edit.") + extension);
		for (const int64_t (&number)[2] : numbers) {
			INFO("File ", path, ", value ", number[0], ", high_value ", number[1]);
			// 32 bits are shown, the others are saved as well.
			BitmaskEdit *edit = memnew(BitmaskEdit);
			edit->set_value(number[0]);
			edit->set_high_value(number[1]);
			Ref<PackedScene> packed;
			packed.instantiate();
			REQUIRE(packed->pack(edit) == OK);
			REQUIRE(ResourceSaver::save(packed, path) == OK);
			memdelete(edit);

			Ref<PackedScene> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
			REQUIRE(loaded.is_valid());
			BitmaskEdit *copy = Object::cast_to<BitmaskEdit>(loaded->instantiate());
			REQUIRE(copy != nullptr);
			CHECK(copy->get_value() == number[0]);
			CHECK(copy->get_high_value() == number[1]);
			memdelete(copy);
		}
		DirAccess::remove_absolute(path);
	}

	BitmaskEdit *edit = memnew(BitmaskEdit);
	edit->show_values({ 5, 4 });
	Ref<PackedScene> packed;
	packed.instantiate();
	REQUIRE(packed->pack(edit) == OK);
	memdelete(edit);
	BitmaskEdit *copy = Object::cast_to<BitmaskEdit>(packed->instantiate());
	REQUIRE(copy != nullptr);
	CHECK(copy->get_value() == 4);
	CHECK_FALSE(copy->is_bit_mixed(1));
	memdelete(copy);
}

} // namespace TestBitmaskEdit
