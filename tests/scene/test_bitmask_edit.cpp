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

#include "core/config/project_settings.h"
#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/string/translation.h"
#include "core/string/translation_domain.h"
#include "core/string/translation_server.h"
#include "scene/gui/bitmask_edit.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/scroll_container.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/font.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/style_box_flat.h"
#include "tests/display_server_mock.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "editor/inspector/bitmask_edit_editor_plugin.h"
#include "editor/themes/bitmask_edit_styles.h"
#include "editor/themes/editor_theme.h"
#include "editor/themes/theme_classic.h"
#include "editor/themes/theme_modern.h"
#include "editor/themes/theme_truely.h"
#endif

#include "modules/modules_enabled.gen.h" // IWYU pragma: keep. Needed for MODULE_TEXT_SERVER_FB_ENABLED and MODULE_TEXT_SERVER_ADV_ENABLED definitions.

// Without a text server, every text is 0 wide and 0 high.
#if defined(MODULE_TEXT_SERVER_FB_ENABLED) || defined(MODULE_TEXT_SERVER_ADV_ENABLED)
#define WITH_TEXT_SERVER
#endif

namespace TestBitmaskEdit {

// Changes a project setting and brings the old value back at the end of the test.
class TemporarySetting {
	String name;
	Variant old_value;

public:
	void set_value(const Variant &p_value) { ProjectSettings::get_singleton()->set_setting(name, p_value); }

	TemporarySetting(const String &p_name, const Variant &p_value) :
			name(p_name), old_value(ProjectSettings::get_singleton()->get_setting(p_name)) {
		set_value(p_value);
	}
	~TemporarySetting() { set_value(old_value); }
};

static const char *NO_NAMES_WARNING = "The project setting \"game/target\" has no names. The cells show numbers.";
static const char *NOTHING_SHOWN_WARNING = "No bit has a name, so nothing is shown.";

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

TEST_CASE("[SceneTree][BitmaskEdit] REQ-2: names from the project settings") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	CHECK(edit->get_names_setting() == "");
	CHECK(edit->get_bit_name(1) == "");

	SUBCASE("A list of texts") {
		TemporarySetting targets("game/targets", PackedStringArray({ "Walkers", "Flyers", "Swimmers", "Bosses" }));
		edit->set_names_setting("game/targets");
		CHECK(edit->get_names_setting() == "game/targets");
		CHECK(edit->get_bit_name(1) == "Walkers");
		CHECK(edit->get_bit_name(2) == "Flyers");
		CHECK(edit->get_bit_name(4) == "Bosses");
		CHECK(edit->get_bit_name(5) == "");

		// A changed setting changes the names at once.
		targets.set_value(PackedStringArray({ "Ground", "Air" }));
		CHECK(edit->get_bit_name(1) == "Ground");
		CHECK(edit->get_bit_name(3) == "");
		targets.set_value(Variant());
		CHECK(edit->get_bit_name(1) == "");
	}

	SUBCASE("An Array, only its texts are names") {
		Array names;
		names.push_back("Walkers");
		names.push_back(2);
		names.push_back(StringName("Swimmers"));
		TemporarySetting targets("game/targets", names);
		edit->set_names_setting("game/targets");
		CHECK(edit->get_bit_name(1) == "Walkers");
		CHECK(edit->get_bit_name(2) == "");
		CHECK(edit->get_bit_name(3) == "Swimmers");
		CHECK(edit->get_bit_name(4) == "");
	}

	SUBCASE("A group with one setting per bit") {
		TemporarySetting layer_1("layer_names/2d_physics/layer_1", "Player");
		TemporarySetting layer_2("layer_names/2d_physics/layer_2", "");
		TemporarySetting layer_32("layer_names/2d_physics/layer_32", "Walls");
		edit->set_bit_count(128);
		edit->set_names_setting("layer_names/2d_physics");
		CHECK(edit->get_bit_name(1) == "Player");
		CHECK(edit->get_bit_name(2) == "");
		CHECK(edit->get_bit_name(32) == "Walls");
		CHECK(edit->get_bit_name(33) == "");

		layer_1.set_value("Enemy");
		CHECK(edit->get_bit_name(1) == "Enemy");
	}

	SUBCASE("The group of the node tags has 64 names") {
		TemporarySetting layer_1("layer_names/node_tags/layer_1", "Boss");
		TemporarySetting layer_64("layer_names/node_tags/layer_64", "Burning");
		edit->set_bit_count(128);
		edit->set_names_setting("layer_names/node_tags");
		CHECK(edit->get_bit_name(1) == "Boss");
		CHECK(edit->get_bit_name(2) == "");
		CHECK(edit->get_bit_name(64) == "Burning");
		CHECK(edit->get_bit_name(65) == "");
	}

	SUBCASE("A wrong path or another type gives no names and no error") {
		TemporarySetting targets("game/targets", 5);
		ErrorDetector error_detector;
		edit->set_names_setting("game/targets");
		CHECK(edit->get_bit_name(1) == "");
		edit->set_names_setting("game/target");
		CHECK(edit->get_bit_name(1) == "");
		CHECK_FALSE(error_detector.has_error);
	}
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] The inspector suggests the layer groups") {
	List<PropertyInfo> properties;
	ClassDB::get_property_list("BitmaskEdit", &properties, true);
	bool found = false;
	for (const PropertyInfo &property : properties) {
		if (property.name == "names_setting") {
			found = true;
			CHECK(property.hint == PROPERTY_HINT_ENUM_SUGGESTION);
			CHECK(property.hint_string == "layer_names/2d_render,layer_names/2d_physics,layer_names/2d_navigation,layer_names/3d_render,layer_names/3d_physics,layer_names/3d_navigation,layer_names/avoidance,layer_names/node_tags");
		}
	}
	CHECK(found);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-3: names of a script win bit by bit") {
	TemporarySetting targets("game/targets", PackedStringArray({ "Walkers", "Flyers", "Swimmers", "Bosses" }));
	BitmaskEdit *edit = memnew(BitmaskEdit);
	CHECK(edit->get_bit_names().is_empty());
	edit->set_names_setting("game/targets");

	edit->set_bit_names({ "Ground" });
	CHECK(edit->get_bit_name(1) == "Ground");
	CHECK(edit->get_bit_name(2) == "Flyers");

	// An empty text counts as no name.
	edit->set_bit_names({ "", "Air", "", "", "Boats" });
	CHECK(edit->get_bit_name(1) == "Walkers");
	CHECK(edit->get_bit_name(2) == "Air");
	CHECK(edit->get_bit_name(3) == "Swimmers");
	CHECK(edit->get_bit_name(5) == "Boats");
	CHECK(edit->get_bit_name(6) == "");

	// Names above bit_count are kept.
	edit->set_bit_count(2);
	CHECK(edit->get_bit_names().size() == 5);
	edit->set_bit_count(8);
	CHECK(edit->get_bit_name(5) == "Boats");
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] A scene keeps the path of the names and the own names") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	edit->set_names_setting("game/targets");
	edit->set_bit_names({ "", "Air" });
	edit->set_unnamed_bits_visible(false);
	Ref<PackedScene> packed;
	packed.instantiate();
	REQUIRE(packed->pack(edit) == OK);
	memdelete(edit);

	BitmaskEdit *copy = Object::cast_to<BitmaskEdit>(packed->instantiate());
	REQUIRE(copy != nullptr);
	CHECK(copy->get_names_setting() == "game/targets");
	CHECK(copy->get_bit_names() == PackedStringArray({ "", "Air" }));
	CHECK_FALSE(copy->are_unnamed_bits_visible());
	memdelete(copy);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-4, REQ-14: hidden bits keep their state") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	CHECK(edit->are_unnamed_bits_visible());
	edit->set_bit_names({ "Walkers", "", "Swimmers" });
	edit->set_bit_count(128);
	edit->set_value(7);
	edit->set_high_value(3);
	edit->set_bit_mixed(4, true);

	edit->set_unnamed_bits_visible(false);
	CHECK_FALSE(edit->are_unnamed_bits_visible());
	CHECK(edit->get_value() == 7);
	CHECK(edit->get_high_value() == 3);
	CHECK(edit->get_bit_value(2));
	CHECK(edit->is_bit_mixed(4));

	edit->set_bit_value(1, false);
	CHECK(edit->get_value() == 6);
	CHECK(edit->get_high_value() == 3);
	CHECK(edit->is_bit_mixed(4));
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-16: warnings in the scene dock") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	CHECK(edit->get_configuration_warnings().is_empty());

	SUBCASE("The names are not found") {
		TemporarySetting target("game/target", Variant());
		edit->set_names_setting("game/target");
		CHECK(edit->get_configuration_warnings() == PackedStringArray({ NO_NAMES_WARNING }));

		target.set_value(5);
		CHECK(edit->get_configuration_warnings() == PackedStringArray({ NO_NAMES_WARNING }));
		target.set_value(PackedStringArray({ "", "" }));
		CHECK(edit->get_configuration_warnings() == PackedStringArray({ NO_NAMES_WARNING }));
		target.set_value(PackedStringArray({ "", "Flyers" }));
		CHECK(edit->get_configuration_warnings().is_empty());
	}

	SUBCASE("A layer group whose names are all empty") {
		TemporarySetting layer_1("game/target/layer_1", "");
		TemporarySetting layer_2("game/target/layer_2", "");
		edit->set_names_setting("game/target");
		CHECK(edit->get_configuration_warnings() == PackedStringArray({ NO_NAMES_WARNING }));
		layer_2.set_value("Flyers");
		CHECK(edit->get_configuration_warnings().is_empty());
	}

	SUBCASE("No bit is left to show") {
		edit->set_unnamed_bits_visible(false);
		CHECK(edit->get_configuration_warnings() == PackedStringArray({ NOTHING_SHOWN_WARNING }));

		// Bit 2 has a name, but only bit 1 is there.
		edit->set_bit_names({ "", "Flyers" });
		CHECK(edit->get_configuration_warnings().is_empty());
		edit->set_bit_count(1);
		CHECK(edit->get_configuration_warnings() == PackedStringArray({ NOTHING_SHOWN_WARNING }));
		edit->set_unnamed_bits_visible(true);
		CHECK(edit->get_configuration_warnings().is_empty());
	}

	SUBCASE("Both at once") {
		TemporarySetting target("game/target", Variant());
		edit->set_names_setting("game/target");
		edit->set_unnamed_bits_visible(false);
		CHECK(edit->get_configuration_warnings() == PackedStringArray({ NO_NAMES_WARNING, NOTHING_SHOWN_WARNING }));
	}
	memdelete(edit);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][BitmaskEdit] REQ-2, REQ-16: a changed setting refreshes the warnings") {
	SceneTree *tree = SceneTree::get_singleton();
	Node *old_root = tree->get_edited_scene_root();
	BitmaskEdit *edit = memnew(BitmaskEdit);
	edit->set_names_setting("game/target");
	tree->get_root()->add_child(edit);
	tree->set_edited_scene_root(edit);
	MessageQueue::get_singleton()->flush();

	Array arguments;
	arguments.push_back(edit);
	Array one_emission;
	one_emission.push_back(arguments);
	SIGNAL_WATCH(tree, "node_configuration_warning_changed");
	{
		TemporarySetting target("game/target", PackedStringArray({ "Walkers" }));
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK("node_configuration_warning_changed", one_emission);

		// Outside the tree it no longer listens.
		tree->get_root()->remove_child(edit);
		target.set_value(PackedStringArray({ "Flyers" }));
		MessageQueue::get_singleton()->flush();
		SIGNAL_CHECK_FALSE("node_configuration_warning_changed");
	}
	SIGNAL_UNWATCH(tree, "node_configuration_warning_changed");

	tree->set_edited_scene_root(old_root);
	memdelete(edit);
	MessageQueue::get_singleton()->flush();
}
#endif // TOOLS_ENABLED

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
	PackedStringArray names;
	names.resize(128);
	names.fill("Name");
	edit->set_bit_names(names);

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
		CHECK(edit->get_bit_name(bit_number) == "");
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

TEST_CASE("[SceneTree][BitmaskEdit] REQ-1, REQ-4: the grid of the number cells") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	CHECK(edit->get_columns() == 8);

	// The sizes of the mockup: cells of 32 x 32 px with 4 px between them.
	edit->set_bit_count(8);
	CHECK(edit->get_minimum_size() == Size2(284, 32));
	edit->set_bit_count(20);
	CHECK(edit->get_minimum_size() == Size2(284, 104));
	CHECK(edit->get_cell_rect(1) == Rect2(0, 0, 32, 32));
	CHECK(edit->get_cell_rect(8) == Rect2(252, 0, 32, 32));
	CHECK(edit->get_cell_rect(9) == Rect2(0, 36, 32, 32));
	CHECK(edit->get_cell_rect(20) == Rect2(108, 72, 32, 32));
	CHECK(edit->get_cell_rect(21) == Rect2());

	edit->set_columns(5);
	CHECK(edit->get_minimum_size() == Size2(176, 140));
	edit->set_bit_count(128);
	edit->set_columns(16);
	CHECK(edit->get_minimum_size() == Size2(572, 284));

	SUBCASE("Hidden bits leave no gap") {
		edit->set_columns(8);
		edit->set_bit_names({ "Walkers", "Flyers", "Swimmers", "Bosses", "", "", "", "", "Ghosts" });
		edit->set_unnamed_bits_visible(false);
		CHECK(edit->get_minimum_size() == Size2(176, 32));
		CHECK(edit->get_cell_rect(4) == Rect2(108, 0, 32, 32));
		CHECK(edit->get_cell_rect(5) == Rect2());
		CHECK(edit->get_cell_rect(9) == Rect2(144, 0, 32, 32));

		edit->set_bit_names(PackedStringArray());
		CHECK(edit->get_minimum_size() == Size2());
	}

	SUBCASE("Wrong columns are an error and change nothing") {
		const int wrong_columns[] = { -1, 0, 129 };
		for (const int columns : wrong_columns) {
			INFO("Columns ", columns);
			ErrorDetector error_detector;
			ERR_PRINT_OFF;
			edit->set_columns(columns);
			ERR_PRINT_ON;
			CHECK(error_detector.has_error);
			CHECK(edit->get_columns() == 16);
		}
		edit->set_columns(1);
		CHECK(edit->get_columns() == 1);
		edit->set_columns(128);
		CHECK(edit->get_columns() == 128);
	}
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-19: sizes come from the theme") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_bit_count(28);
	edit->set_columns(7);

	// Touch, as in the mockup.
	edit->add_theme_constant_override("cell_height", 44);
	CHECK(edit->get_minimum_size() == Size2(332, 188));

#ifdef WITH_TEXT_SERVER
	// The digits stand as high as in the mockup, with the default font.
	CHECK(edit->get_text_baseline(32) == 22);
	CHECK(edit->get_text_baseline(44) == 28);
#endif

	edit->add_theme_constant_override("h_separation", 10);
	edit->add_theme_constant_override("v_separation", 0);
	CHECK(edit->get_minimum_size() == Size2(368, 176));

	// A negative number counts as 0.
	edit->add_theme_constant_override("h_separation", -5);
	edit->add_theme_constant_override("v_separation", -5);
	CHECK(edit->get_minimum_size() == Size2(308, 176));

	// The number still fits into its cell.
	edit->add_theme_constant_override("cell_height", -5);
	const Size2 cell_size = edit->get_cell_rect(28).size;
	const Size2 number_size = edit->get_theme_font("font")->get_string_size("28", HORIZONTAL_ALIGNMENT_LEFT, -1, edit->get_theme_font_size("font_size"));
	CHECK(cell_size.width >= number_size.width);
	CHECK(cell_size.height >= number_size.height);
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-20: the cells start on the right in right to left") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_bit_count(20);
	edit->set_size(Size2(300, 104));
	CHECK(edit->get_cell_rect(1).position == Point2(0, 0));

	edit->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
	CHECK(edit->get_minimum_size() == Size2(284, 104));
	CHECK(edit->get_cell_rect(1).position == Point2(268, 0));
	CHECK(edit->get_cell_rect(2).position == Point2(232, 0));
	CHECK(edit->get_cell_rect(9).position == Point2(268, 36));
	CHECK(edit->get_cell_rect(20).position == Point2(160, 72));
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-10: a script still changes a read-only control") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	CHECK(edit->is_editable());
	edit->set_editable(false);
	CHECK_FALSE(edit->is_editable());
	edit->set_bit_value(3, true);
	CHECK(edit->get_value() == 4);
	memdelete(edit);
}

// Left margin, icon, space, name and right margin of the mockup, without the name.
constexpr float NAME_CELL_MARGIN = 4 + 16 + 6 + 8;
const char *LONG_NAME = "Ships and all other swimming enemies";

float get_text_width(const BitmaskEdit *p_edit, const String &p_text) {
	return Math::ceil(p_edit->get_theme_font("font")->get_string_size(p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, p_edit->get_theme_font_size("font_size")).width);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-4, REQ-5: the grid of the name cells") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_bit_count(4);
	edit->set_columns(2);
	edit->set_bit_names({ "Walkers", "Flyers", "Swimmers", "Bosses" });
	CHECK_FALSE(edit->are_names_visible());
	CHECK(edit->get_minimum_size() == Size2(68, 68));

	edit->set_names_visible(true);
	CHECK(edit->are_names_visible());

	// Each column is as wide as its widest name.
	const float first_width = NAME_CELL_MARGIN + get_text_width(edit, "Swimmers");
	const float second_width = NAME_CELL_MARGIN + MAX(get_text_width(edit, "Flyers"), get_text_width(edit, "Bosses"));
#ifdef WITH_TEXT_SERVER
	REQUIRE(first_width > second_width);
#endif
	CHECK(edit->get_minimum_size() == Size2(first_width + 4 + second_width, 68));
	edit->set_size(Size2());
	CHECK(edit->get_cell_rect(1) == Rect2(0, 0, first_width, 32));
	CHECK(edit->get_cell_rect(2) == Rect2(first_width + 4, 0, second_width, 32));
	CHECK(edit->get_cell_rect(3) == Rect2(0, 36, first_width, 32));

	// Icon and name stand as in the mockup.
	const Rect2 cell_rect(100, 36, 150, 32);
	CHECK(edit->get_icon_rect(cell_rect) == Rect2(104, 44, 16, 16));
	CHECK(edit->get_name_rect(cell_rect) == Rect2(126, 36, 116, 32));

	SUBCASE("A wider control has equal columns, as the tower menu of the mockup") {
		edit->set_size(Size2(304, 68));
		CHECK(edit->get_cell_rect(1) == Rect2(0, 0, 150, 32));
		CHECK(edit->get_cell_rect(4) == Rect2(154, 36, 150, 32));
	}

	SUBCASE("Touch: one column, the whole row is the cell") {
		edit->set_columns(1);
		edit->add_theme_constant_override("cell_height", 44);
		edit->set_size(Size2(300, 188));
		CHECK(edit->get_minimum_size() == Size2(first_width, 188));
		CHECK(edit->get_cell_rect(2) == Rect2(0, 48, 300, 44));
	}

	SUBCASE("The number stands for a missing name, and it is never cut") {
		edit->set_columns(1);
		edit->set_bit_names(PackedStringArray());
		const float number_width = NAME_CELL_MARGIN + get_text_width(edit, "4");
		CHECK(edit->get_minimum_size() == Size2(number_width, 140));
		edit->add_theme_constant_override("name_max_width", 0);
		CHECK(edit->get_minimum_size() == Size2(number_width, 140));
	}

	SUBCASE("The icon still fits into its cell") {
		edit->add_theme_constant_override("cell_height", 0);
		edit->add_theme_font_size_override("font_size", 4);
		CHECK(edit->get_cell_rect(1).size.height >= 16);
	}
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-6: a long name is cut, the tooltip shows it in full") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_tooltip_text("Targets");
	edit->set_bit_count(3);
	edit->set_columns(1);
	edit->set_bit_names({ "Walkers", LONG_NAME });
	const float full_width = NAME_CELL_MARGIN + get_text_width(edit, LONG_NAME);
#ifdef WITH_TEXT_SERVER
	REQUIRE(full_width > 234);
#endif

	// In a number cell the name is the tooltip. Without a name it is the one of the control.
	edit->set_size(Size2());
	CHECK(edit->get_tooltip(edit->get_cell_rect(1).get_center()) == "Walkers");
	CHECK(edit->get_tooltip(edit->get_cell_rect(2).get_center()) == LONG_NAME);
	CHECK(edit->get_tooltip(edit->get_cell_rect(3).get_center()) == "Targets");

	edit->set_names_visible(true);
#ifdef WITH_TEXT_SERVER
	CHECK(edit->get_minimum_size() == Size2(234, 104));
#endif
	edit->set_size(Size2());
#ifdef WITH_TEXT_SERVER
	CHECK(edit->get_name_rect(edit->get_cell_rect(2)).size.width == 200);
#endif
	CHECK(edit->get_tooltip(edit->get_cell_rect(1).get_center()) == "Targets");
#ifdef WITH_TEXT_SERVER
	CHECK(edit->get_tooltip(edit->get_cell_rect(2).get_center()) == LONG_NAME);
#endif
	CHECK(edit->get_tooltip(edit->get_cell_rect(3).get_center()) == "Targets");

	SUBCASE("The theme sets the limit") {
		edit->add_theme_constant_override("name_max_width", 100);
#ifdef WITH_TEXT_SERVER
		CHECK(edit->get_minimum_size().width == 134);
#endif
		edit->add_theme_constant_override("name_max_width", 1000);
		CHECK(edit->get_minimum_size().width == full_width);

		// A negative number counts as 0, the number of bit 3 stays.
		edit->add_theme_constant_override("name_max_width", -5);
		CHECK(edit->get_minimum_size().width == NAME_CELL_MARGIN + get_text_width(edit, "3"));
	}

	SUBCASE("A wider control shows more") {
		edit->set_size(Size2(full_width - 1, 104));
#ifdef WITH_TEXT_SERVER
		CHECK(edit->get_cell_rect(2).size.width == full_width - 1);
		CHECK(edit->get_tooltip(edit->get_cell_rect(2).get_center()) == LONG_NAME);
#endif
		edit->set_size(Size2(full_width, 104));
		CHECK(edit->get_tooltip(edit->get_cell_rect(2).get_center()) == "Targets");
	}

	SUBCASE("The cut column gets the room first") {
		edit->set_columns(2);
#ifdef WITH_TEXT_SERVER
		const float walkers_width = edit->get_cell_rect(1).size.width;
		edit->set_size(Size2(edit->get_minimum_size().width + 10, 68));
		CHECK(edit->get_cell_rect(1).size.width == walkers_width);
		CHECK(edit->get_cell_rect(2).size.width == 244);
#endif

		edit->set_size(Size2(4 + 2 * (full_width + 20), 68));
		CHECK(edit->get_cell_rect(1).size.width == full_width + 20);
		CHECK(edit->get_cell_rect(2).size.width == full_width + 20);
	}
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-20: names are translated, the icon is on the right in right to left") {
	const String translated_name = "Schwimmende Gegner";
	TranslationServer *translation_server = TranslationServer::get_singleton();
	const String locale = translation_server->get_locale();
	Ref<Translation> german;
	german.instantiate();
	german->set_locale("de");
	german->add_message("Swimmers", translated_name);
	translation_server->get_or_add_domain("bitmask_edit_test")->add_translation(german);
	translation_server->set_locale("de");

	BitmaskEdit *edit = memnew(BitmaskEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_bit_count(1);
	edit->set_bit_names({ "Swimmers" });
	edit->set_names_visible(true);
	const float width = NAME_CELL_MARGIN + get_text_width(edit, "Swimmers");
	const float translated_width = NAME_CELL_MARGIN + get_text_width(edit, translated_name);
#ifdef WITH_TEXT_SERVER
	REQUIRE(translated_width > width);
#endif
	CHECK(edit->get_minimum_size().width == width);

	edit->set_translation_domain("bitmask_edit_test");
	CHECK(edit->get_minimum_size().width == translated_width);
	CHECK(edit->get_bit_name(1) == "Swimmers");

	// The tooltip is translated once, not again by its label.
	edit->set_names_visible(false);
	edit->set_size(Size2());
	const Point2 cell_center = edit->get_cell_rect(1).get_center();
	CHECK(edit->get_tooltip(cell_center) == translated_name);
	CHECK(edit->get_tooltip_auto_translate_mode_at(cell_center) == Node::AUTO_TRANSLATE_MODE_DISABLED);
	CHECK(edit->get_tooltip_auto_translate_mode_at(Point2(-10, -10)) == edit->get_tooltip_auto_translate_mode());

	edit->set_names_visible(true);
	edit->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
	CHECK(edit->get_minimum_size().width == width);

	// The margins of the mockup: 4 px on the left, 8 px on the right.
	edit->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
	const Rect2 cell_rect(100, 36, 150, 32);
	CHECK(edit->get_icon_rect(cell_rect) == Rect2(226, 44, 16, 16));
	CHECK(edit->get_name_rect(cell_rect) == Rect2(104, 36, 116, 32));

	// The columns are mirrored, each with its own width.
	edit->set_bit_count(2);
	edit->set_bit_names({ "Swimmers", "Flyers" });
	edit->set_size(Size2());
	const float second_width = NAME_CELL_MARGIN + get_text_width(edit, "Flyers");
	CHECK(edit->get_cell_rect(1) == Rect2(second_width + 4, 0, width, 32));
	CHECK(edit->get_cell_rect(2) == Rect2(0, 0, second_width, 32));

	memdelete(edit);
	translation_server->remove_domain("bitmask_edit_test");
	translation_server->set_locale(locale);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-19: the icons are the ones of PopupMenu") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	const char *icons[] = { "checked", "checked_disabled", "unchecked", "unchecked_disabled", "indeterminate", "indeterminate_disabled" };
	for (const char *icon : icons) {
		INFO("Icon ", icon);
		CHECK(edit->has_theme_icon(icon));
		CHECK(edit->get_theme_icon(icon) == edit->get_theme_icon(icon, "PopupMenu"));
	}
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-19: a taller fallback font changes only the name cells") {
	const int font_size = 24;
	Ref<FontFile> tall_fallback; // Has a height, but no digits.
	tall_fallback.instantiate();
	tall_fallback->set_fixed_size(font_size);
	tall_fallback->set_cache_ascent(0, font_size, 60);
	tall_fallback->set_cache_descent(0, font_size, 20);

	BitmaskEdit *edit = memnew(BitmaskEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	Ref<FontVariation> font;
	font.instantiate();
	font->set_base_font(edit->get_theme_font("font"));
	TypedArray<Font> fallbacks;
	fallbacks.push_back(tall_fallback);
	font->set_fallbacks(fallbacks);

	edit->set_bit_count(8);
	edit->add_theme_font_override("font", font);
	edit->add_theme_font_size_override("font_size", font_size);
	edit->add_theme_constant_override("cell_height", 0);

	const float digit_height = font->get_string_size("8", HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).height;
#ifdef WITH_TEXT_SERVER
	REQUIRE(digit_height > 0);
	REQUIRE(digit_height < 80);
	REQUIRE(font->get_height(font_size) == 80);
#endif
	CHECK(edit->get_minimum_size().height == digit_height);
	CHECK(edit->get_cell_rect(8).size.height == digit_height);

	edit->set_names_visible(true);
#ifdef WITH_TEXT_SERVER
	CHECK(edit->get_minimum_size().height == 80);
#endif
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-2, REQ-5: a renamed layer changes the size") {
	const String layer_setting = "layer_names/2d_physics/layer_1";
	TemporarySetting layer_1(layer_setting, "Walkers");
	MessageQueue::get_singleton()->flush();

	BitmaskEdit *edit = memnew(BitmaskEdit);
	SceneTree::get_singleton()->get_root()->add_child(edit);
	edit->set_bit_count(1);
	edit->set_names_setting("layer_names/2d_physics");
	edit->set_names_visible(true);
	MessageQueue::get_singleton()->flush();
	const float walkers_width = NAME_CELL_MARGIN + get_text_width(edit, "Walkers");
	CHECK(edit->get_combined_minimum_size() == Size2(walkers_width, 32));
	CHECK(edit->get_size() == Size2(walkers_width, 32));

	// The combined size is cached, so only the signal of the project settings renews it.
	layer_1.set_value("Swimmers");
	MessageQueue::get_singleton()->flush();
	const float swimmers_width = NAME_CELL_MARGIN + get_text_width(edit, "Swimmers");
#ifdef WITH_TEXT_SERVER
	REQUIRE(swimmers_width > walkers_width);
#endif
	CHECK(edit->get_combined_minimum_size() == Size2(swimmers_width, 32));
	CHECK(edit->get_size() == Size2(swimmers_width, 32));
	memdelete(edit);
}

// What the game hears, in its order. Both signals already see the new value.
static PackedStringArray heard;

static void on_bit_toggled(int p_bit_number, bool p_toggled_on, BitmaskEdit *p_edit) {
	heard.push_back(vformat("bit %d %s, value is %d", p_bit_number, p_toggled_on ? "on" : "off", p_edit->get_value()));
}

static void on_value_changed(int64_t p_value) {
	heard.push_back(vformat("value %d", p_value));
}

// In the root window, with the ears of the game.
static BitmaskEdit *add_edit(int p_bit_count, Node *p_parent = nullptr) {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	edit->set_bit_count(p_bit_count);
	edit->connect("bit_toggled", callable_mp_static(&on_bit_toggled).bind(edit));
	edit->connect("value_changed", callable_mp_static(&on_value_changed));
	(p_parent ? p_parent : SceneTree::get_singleton()->get_root())->add_child(edit);
	MessageQueue::get_singleton()->flush();
	heard.clear();
	return edit;
}

static Point2 get_cell_center(const BitmaskEdit *p_edit, int p_bit_number) {
	return p_edit->get_global_position() + p_edit->get_cell_rect(p_bit_number).get_center();
}

static void press_mouse(const Point2 &p_position) {
	SEND_GUI_MOUSE_MOTION_EVENT(p_position, MouseButtonMask::NONE, Key::NONE);
	SEND_GUI_MOUSE_BUTTON_EVENT(p_position, MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
}

static void release_mouse(const Point2 &p_position) {
	SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(p_position, MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
}

static void click(const BitmaskEdit *p_edit, int p_bit_number) {
	press_mouse(get_cell_center(p_edit, p_bit_number));
	release_mouse(get_cell_center(p_edit, p_bit_number));
}

static void touch(const Point2 &p_position, bool p_pressed, bool p_canceled = false, int p_index = 0, bool p_long_press = false) {
	Ref<InputEventScreenTouch> event;
	event.instantiate();
	event->set_index(p_index);
	event->set_position(p_position);
	event->set_pressed(p_pressed);
	event->set_canceled(p_canceled);
	event->set_long_press(p_long_press);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

static void swipe(const Point2 &p_from, const Point2 &p_to) {
	Ref<InputEventScreenDrag> event;
	event.instantiate();
	event->set_position(p_to);
	event->set_relative(p_to - p_from);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

static void push_gamepad_button(JoyButton p_button) {
	for (const bool pressed : { true, false }) {
		Ref<InputEventJoypadButton> event;
		event.instantiate();
		event->set_button_index(p_button);
		event->set_pressed(pressed);
		_SEND_DISPLAYSERVER_EVENT(event);
		MessageQueue::get_singleton()->flush();
	}
}

static void move_stick(JoyAxis p_axis, float p_value) {
	Ref<InputEventJoypadMotion> event;
	event.instantiate();
	event->set_axis(p_axis);
	event->set_axis_value(p_value);
	_SEND_DISPLAYSERVER_EVENT(event);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-7: a click switches a bit, a drag gives all bits the same state") {
	BitmaskEdit *edit = add_edit(8);
	edit->set_value(5);

	SUBCASE("A click") {
		click(edit, 2);
		CHECK(edit->get_value() == 7);
		click(edit, 2);
		CHECK(edit->get_value() == 5);

		// Only the left button.
		SEND_GUI_MOUSE_BUTTON_EVENT(get_cell_center(edit, 2), MouseButton::RIGHT, MouseButtonMask::RIGHT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(get_cell_center(edit, 2), MouseButton::RIGHT, MouseButtonMask::NONE, Key::NONE);
		CHECK(edit->get_value() == 5);

		// Between two cells.
		press_mouse(Point2(34, 16));
		release_mouse(Point2(34, 16));
		CHECK(edit->get_value() == 5);
	}

	SUBCASE("A drag turns bits on, also the ones a fast mouse jumps over") {
		press_mouse(get_cell_center(edit, 2));
		CHECK(edit->get_value() == 7);
		SEND_GUI_MOUSE_MOTION_EVENT(get_cell_center(edit, 6), MouseButtonMask::LEFT, Key::NONE);
		CHECK(edit->get_value() == 63);
		// One signal per bit that changed, in the order of the way. Bit 3 was already on.
		CHECK(heard == PackedStringArray({ "bit 2 on, value is 7", "value 7", "bit 4 on, value is 15", "value 15", "bit 5 on, value is 31", "value 31", "bit 6 on, value is 63", "value 63" }));

		// The way back changes nothing.
		SEND_GUI_MOUSE_MOTION_EVENT(get_cell_center(edit, 2), MouseButtonMask::LEFT, Key::NONE);
		CHECK(edit->get_value() == 63);
		CHECK(heard.size() == 8);
		release_mouse(get_cell_center(edit, 2));

		// Without the button, the mouse switches nothing.
		SEND_GUI_MOUSE_MOTION_EVENT(get_cell_center(edit, 8), MouseButtonMask::NONE, Key::NONE);
		CHECK(edit->get_value() == 63);
	}

	SUBCASE("A drag turns bits off, from right to left") {
		press_mouse(get_cell_center(edit, 3));
		SEND_GUI_MOUSE_MOTION_EVENT(get_cell_center(edit, 1), MouseButtonMask::LEFT, Key::NONE);
		release_mouse(get_cell_center(edit, 1));
		CHECK(edit->get_value() == 0);
		CHECK(heard == PackedStringArray({ "bit 3 off, value is 1", "value 1", "bit 1 off, value is 0", "value 0" }));
	}

	SUBCASE("A button released somewhere else ends the drag") {
		press_mouse(get_cell_center(edit, 2));
		SEND_GUI_MOUSE_MOTION_EVENT(get_cell_center(edit, 4), MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(get_cell_center(edit, 6), MouseButtonMask::LEFT, Key::NONE);
		CHECK(edit->get_value() == 7);
		release_mouse(get_cell_center(edit, 6));
	}
	memdelete(edit);
}

static void turn_off_again(int p_bit_number, bool p_toggled_on, BitmaskEdit *p_edit) {
	p_edit->set_bit_value(p_bit_number, false);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-7: a bit the game takes back is heard once while the mouse stays on its cell") {
	BitmaskEdit *edit = add_edit(8);
	edit->connect("bit_toggled", callable_mp_static(&turn_off_again).bind(edit));
	const Point2 position = get_cell_center(edit, 2);

	press_mouse(position);
	SEND_GUI_MOUSE_MOTION_EVENT(position + Point2(2, 0), MouseButtonMask::LEFT, Key::NONE);
	release_mouse(position + Point2(2, 0));
	CHECK(edit->get_value() == 0);
	CHECK(heard == PackedStringArray({ "bit 2 on, value is 2", "value 0" }));
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-8: a tap switches a bit, a swipe scrolls the page") {
	ScrollContainer *page = memnew(ScrollContainer);
	SceneTree::get_singleton()->get_root()->add_child(page);
	page->set_deadzone(0);
	page->set_size(Size2(300, 100));
	BitmaskEdit *edit = add_edit(128, page);
	edit->set_value(5);
	const Point2 cell_2 = get_cell_center(edit, 2);

	SUBCASE("A tap counts when the finger lifts") {
		touch(cell_2, true);
		CHECK(edit->get_value() == 5);
		CHECK(heard.is_empty());
		touch(cell_2, false);
		CHECK(edit->get_value() == 7);
		CHECK(heard == PackedStringArray({ "bit 2 on, value is 7", "value 7" }));
	}

	SUBCASE("The mouse events made from a tap do not switch it back") {
		Input *input = Input::get_singleton();
		const bool emulated = input->is_emulating_mouse_from_touch();
		input->set_emulate_mouse_from_touch(true);
		touch(cell_2, true);
		CHECK(edit->get_value() == 5);
		touch(cell_2, false);
		CHECK(edit->get_value() == 7);
		input->set_emulate_mouse_from_touch(emulated);
	}

	SUBCASE("A swipe scrolls and changes nothing") {
		const Point2 cell_10 = get_cell_center(edit, 10);
		touch(cell_10, true);
		swipe(cell_10, cell_10 - Point2(0, 40));
		CHECK(page->get_v_scroll() == 40);
		touch(cell_10 - Point2(0, 40), false);
		CHECK(edit->get_value() == 5);
		CHECK(heard.is_empty());
	}

	SUBCASE("A finger that goes to another cell and a canceled touch change nothing") {
		page->set_vertical_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
		page->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
		touch(cell_2, true);
		swipe(cell_2, get_cell_center(edit, 4));
		swipe(get_cell_center(edit, 4), cell_2);
		touch(cell_2, false);
		CHECK(edit->get_value() == 5);

		touch(cell_2, true);
		touch(cell_2, false, true);
		CHECK(edit->get_value() == 5);
		CHECK(heard.is_empty());
	}

	SUBCASE("A long press in the middle of a swipe changes nothing") {
		page->set_vertical_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
		page->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
		const Point2 cell_4 = get_cell_center(edit, 4);
		touch(cell_2, true);
		swipe(cell_2, cell_4);
		touch(cell_4, true, false, 0, true);
		touch(cell_4, false);
		CHECK(edit->get_value() == 5);
		CHECK(heard.is_empty());
	}

	SUBCASE("A long press of a swipe from another control changes nothing") {
		touch(cell_2, true, false, 0, true);
		touch(cell_2, false);
		CHECK(edit->get_value() == 5);
		CHECK(heard.is_empty());
	}

	SUBCASE("A long tap switches once") {
		touch(cell_2, true);
		touch(cell_2, true, false, 0, true);
		CHECK(edit->get_value() == 5);
		touch(cell_2, false, false, 0, true); // Android marks the release too.
		CHECK(edit->get_value() == 7);
		CHECK(heard == PackedStringArray({ "bit 2 on, value is 7", "value 7" }));
	}

	SUBCASE("Only the first finger counts") {
		touch(cell_2, true);
		touch(get_cell_center(edit, 4), true, false, 1);
		touch(get_cell_center(edit, 4), false, false, 1);
		CHECK(edit->get_value() == 5);
		touch(cell_2, false);
		CHECK(edit->get_value() == 7);
	}
	memdelete(page);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-8: a swipe inside of one wide name cell changes nothing") {
	BitmaskEdit *edit = add_edit(4);
	edit->set_names_visible(true);
	edit->set_columns(1);
	edit->add_theme_constant_override("cell_height", 44);
	edit->set_size(Size2(300, 188));
	const Point2 start = get_cell_center(edit, 2);

	touch(start, true);
	swipe(start, start + Point2(80, 0));
	touch(start + Point2(80, 0), false);
	CHECK(edit->get_value() == 0);

	// A finger that only trembles still taps.
	touch(start, true);
	swipe(start, start + Point2(5, 0));
	touch(start + Point2(5, 0), false);
	CHECK(edit->get_value() == 2);
	memdelete(edit);
}

// The tests start with the keys only, as the editor does. This adds the gamepad events that every game has by default.
class DefaultGamepadEvents {
	LocalVector<Pair<StringName, Ref<InputEvent>>> added;

public:
	DefaultGamepadEvents() {
		InputMap *input_map = InputMap::get_singleton();
		for (const KeyValue<String, List<Ref<InputEvent>>> &E : input_map->get_builtins_with_feature_overrides_applied()) {
			for (const Ref<InputEvent> &event : E.value) {
				const Ref<InputEventKey> key_event = event;
				if (key_event.is_null() && !input_map->action_has_event(E.key, event)) {
					input_map->action_add_event(E.key, event);
					added.push_back(Pair<StringName, Ref<InputEvent>>(E.key, event));
				}
			}
		}
	}
	~DefaultGamepadEvents() {
		for (const Pair<StringName, Ref<InputEvent>> &entry : added) {
			InputMap::get_singleton()->action_erase_event(entry.first, entry.second);
		}
	}
};

TEST_CASE("[SceneTree][BitmaskEdit] REQ-9: keyboard and gamepad reach every bit and leave the control") {
	// Arrows only find controls with a common parent control, as in the menu of a game. Tab does not need one.
	Control *page = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(page);
	BitmaskEdit *edit = add_edit(20, page);
	Button *right_button = memnew(Button);
	page->add_child(right_button);
	right_button->set_position(Point2(320, 0));
	right_button->set_size(Size2(60, 104));
	Button *bottom_button = memnew(Button);
	page->add_child(bottom_button);
	bottom_button->set_position(Point2(0, 140));
	bottom_button->set_size(Size2(284, 40));
	MessageQueue::get_singleton()->flush();

	// The first cell has the frame at first.
	CHECK(edit->get_focus_mode() == Control::FOCUS_ALL);
	edit->grab_focus();
	CHECK(edit->get_current_bit() == 1);

	SUBCASE("Arrows move, Enter and Space switch") {
		SEND_GUI_KEY_EVENT(Key::RIGHT);
		CHECK(edit->get_current_bit() == 2);
		SEND_GUI_KEY_EVENT(Key::DOWN);
		CHECK(edit->get_current_bit() == 10);
		SEND_GUI_KEY_EVENT(Key::LEFT);
		CHECK(edit->get_current_bit() == 9);
		SEND_GUI_KEY_EVENT(Key::UP);
		CHECK(edit->get_current_bit() == 1);
		CHECK(edit->has_focus());
		CHECK(edit->get_value() == 0);
		CHECK(heard.is_empty());

		SEND_GUI_KEY_EVENT(Key::ENTER);
		CHECK(edit->get_value() == 1);
		SEND_GUI_KEY_EVENT(Key::SPACE);
		CHECK(edit->get_value() == 0);
		CHECK(heard == PackedStringArray({ "bit 1 on, value is 1", "value 1", "bit 1 off, value is 0", "value 0" }));
	}

	SUBCASE("Every bit is reached") {
		for (int row = 0; row < 3; row++) {
			const int first_bit = row * 8 + 1;
			const int last_bit = MIN(first_bit + 7, 20);
			for (int bit = first_bit; bit <= last_bit; bit++) {
				CHECK(edit->get_current_bit() == bit);
				if (bit < last_bit) {
					SEND_GUI_KEY_EVENT(Key::RIGHT);
				}
			}
			for (int bit = last_bit; bit > first_bit; bit--) {
				SEND_GUI_KEY_EVENT(Key::LEFT);
			}
			if (row < 2) {
				SEND_GUI_KEY_EVENT(Key::DOWN);
			}
		}
		CHECK(edit->get_current_bit() == 17);
		CHECK(edit->has_focus());
	}

	SUBCASE("The gamepad moves and switches") {
		const DefaultGamepadEvents gamepad_events;
		SEND_GUI_KEY_UP_EVENT(Key::DOWN); // Another test may still hold it.
		push_gamepad_button(JoyButton::DPAD_RIGHT);
		CHECK(edit->get_current_bit() == 2);
		push_gamepad_button(JoyButton::A);
		CHECK(edit->get_value() == 2);

		// A held stick moves only once.
		move_stick(JoyAxis::LEFT_Y, 1.0);
		CHECK(edit->get_current_bit() == 10);
		move_stick(JoyAxis::LEFT_Y, 0.9);
		CHECK(edit->get_current_bit() == 10);
		move_stick(JoyAxis::LEFT_Y, 0.0);
		CHECK(edit->get_current_bit() == 10);
	}

	SUBCASE("An arrow at the edge leaves") {
		for (int i = 0; i < 7; i++) {
			SEND_GUI_KEY_EVENT(Key::RIGHT);
		}
		CHECK(edit->get_current_bit() == 8);
		CHECK(edit->has_focus());
		SEND_GUI_KEY_EVENT(Key::RIGHT);
		CHECK(right_button->has_focus());

		// Back on the last cell the player used. The last row has no cell below bit 16.
		edit->grab_focus();
		CHECK(edit->get_current_bit() == 8);
		SEND_GUI_KEY_EVENT(Key::DOWN);
		CHECK(edit->get_current_bit() == 16);
		SEND_GUI_KEY_EVENT(Key::DOWN);
		CHECK(bottom_button->has_focus());
	}

	SUBCASE("Tab leaves") {
		SEND_GUI_KEY_EVENT(Key::TAB);
		CHECK_FALSE(edit->has_focus());
		CHECK(right_button->has_focus());
	}

	SUBCASE("A click moves the frame, the next key shows it") {
		click(edit, 12);
		CHECK(edit->get_current_bit() == 12);
		SEND_GUI_KEY_EVENT(Key::RIGHT);
		CHECK(edit->get_current_bit() == 13);
		CHECK(edit->has_focus(true));
	}

	SUBCASE("From right to left, the arrows go where they point") {
		edit->set_layout_direction(Control::LAYOUT_DIRECTION_RTL);
		SEND_GUI_KEY_EVENT(Key::LEFT);
		CHECK(edit->get_current_bit() == 2);
		SEND_GUI_KEY_EVENT(Key::RIGHT);
		CHECK(edit->get_current_bit() == 1);
	}

	SUBCASE("A cell that is gone gives the frame to the first one") {
		click(edit, 12);
		edit->set_bit_count(8);
		CHECK(edit->get_current_bit() == 1);
		edit->set_unnamed_bits_visible(false);
		CHECK(edit->get_current_bit() == 0);
		SEND_GUI_KEY_EVENT(Key::ENTER);
		CHECK(heard.size() == 2); // Only the click.
	}
	memdelete(page);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-9: a page with follow_focus follows the frame") {
	ScrollContainer *outer_page = memnew(ScrollContainer);
	outer_page->set_follow_focus(true);
	outer_page->set_size(Size2(340, 60));
	SceneTree::get_singleton()->get_root()->add_child(outer_page);
	ScrollContainer *page = memnew(ScrollContainer);
	page->set_follow_focus(true);
	page->set_custom_minimum_size(Size2(300, 100));
	outer_page->add_child(page);
	BitmaskEdit *edit = add_edit(128, page);
	edit->grab_focus();

	for (int i = 0; i < 5; i++) {
		SEND_GUI_KEY_EVENT(Key::DOWN);
	}
	CHECK(edit->get_current_bit() == 41);
	Rect2 cell_rect = edit->get_global_transform().xform(edit->get_cell_rect(41));
	CHECK(page->get_global_rect().encloses(cell_rect));
	CHECK(outer_page->get_global_rect().encloses(cell_rect));

	for (int i = 0; i < 5; i++) {
		SEND_GUI_KEY_EVENT(Key::UP);
	}
	CHECK(edit->get_current_bit() == 1);
	cell_rect = edit->get_global_transform().xform(edit->get_cell_rect(1));
	CHECK(page->get_global_rect().encloses(cell_rect));
	CHECK(outer_page->get_global_rect().encloses(cell_rect));
	memdelete(outer_page);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-9: Tab back into a tall control shows the current cell") {
	ScrollContainer *page = memnew(ScrollContainer);
	page->set_follow_focus(true);
	page->set_size(Size2(340, 100));
	SceneTree::get_singleton()->get_root()->add_child(page);
	VBoxContainer *box = memnew(VBoxContainer);
	page->add_child(box);
	BitmaskEdit *edit = add_edit(128, box);
	Button *bottom_button = memnew(Button);
	box->add_child(bottom_button);
	MessageQueue::get_singleton()->flush();
	edit->grab_focus();
	MessageQueue::get_singleton()->flush();

	// A row in the middle: neither the start nor the end of the control shows it.
	for (int i = 0; i < 7; i++) {
		SEND_GUI_KEY_EVENT(Key::DOWN);
	}
	CHECK(edit->get_current_bit() == 57);
	SEND_GUI_KEY_EVENT(Key::TAB);
	CHECK(bottom_button->has_focus());
	SEND_GUI_KEY_EVENT(Key::TAB | KeyModifierMask::SHIFT);
	CHECK(edit->has_focus());
	CHECK(edit->get_current_bit() == 57);
	CHECK(page->get_global_rect().encloses(edit->get_global_transform().xform(edit->get_cell_rect(57))));
	memdelete(page);
}

// As in the guidelines for web content (WCAG): 1 is the same color, a frame needs 3.
static constexpr float MIN_FRAME_CONTRAST = 3.0f;

static float get_contrast(const Color &p_a, const Color &p_b) {
	const float a = p_a.srgb_to_linear().get_luminance() + 0.05f;
	const float b = p_b.srgb_to_linear().get_luminance() + 0.05f;
	return MAX(a, b) / MIN(a, b);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-9: the frame can be seen on a cell that is on") {
	BitmaskEdit *edit = add_edit(8);
	edit->set_value(1);
	const float cell_height = edit->get_cell_rect(1).size.height;

	SUBCASE("The colors of the default theme") {
		const Color background = Color(0.3, 0.3, 0.3); // The default clear color.
		const Ref<StyleBoxFlat> on_style = edit->get_theme_stylebox("on");
		const Ref<StyleBoxFlat> off_style = edit->get_theme_stylebox("off");
		const Ref<StyleBoxFlat> frame = edit->get_theme_stylebox("focus");
		REQUIRE(on_style.is_valid());
		REQUIRE(off_style.is_valid());
		REQUIRE(frame.is_valid());
		const Color on_color = background.blend(on_style->get_bg_color());
		const Color frame_color = background.blend(frame->get_border_color());
		CHECK(get_contrast(frame_color, background.blend(off_style->get_bg_color())) >= MIN_FRAME_CONTRAST);

		const Ref<StyleBoxFlat> line = edit->get_focus_line_style(1, cell_height);
		REQUIRE(line.is_valid());
		CHECK(get_contrast(line->get_border_color(), on_color) >= MIN_FRAME_CONTRAST);
		CHECK(get_contrast(line->get_border_color(), frame_color) >= MIN_FRAME_CONTRAST);
		CHECK_FALSE(line->is_draw_center_enabled());
		CHECK(line->get_border_width(SIDE_LEFT) == 2);
		// This frame is around the cell, so the line starts at the edge of the cell.
		CHECK(line->get_expand_margin(SIDE_LEFT) == 0);
	}

	SUBCASE("The line is inside of a frame that covers the cell") {
		Ref<StyleBoxFlat> frame;
		frame.instantiate();
		frame->set_border_width_all(3);
		frame->set_expand_margin(SIDE_TOP, 1);
		edit->add_theme_style_override("focus", frame);
		const Ref<StyleBoxFlat> line = edit->get_focus_line_style(1, cell_height);
		REQUIRE(line.is_valid());
		CHECK(line->get_expand_margin(SIDE_LEFT) == -3);
		CHECK(line->get_expand_margin(SIDE_TOP) == -2);
	}

	SUBCASE("Only a number cell that is on has the line") {
		CHECK(edit->get_focus_line_style(2, cell_height).is_null());
		edit->set_bit_mixed(3, true);
		CHECK(edit->get_focus_line_style(3, cell_height).is_null());
		edit->set_names_visible(true);
		CHECK(edit->get_focus_line_style(1, cell_height).is_null());
	}

	SUBCASE("A game without a frame gets no line") {
		Ref<StyleBoxEmpty> empty;
		empty.instantiate();
		edit->add_theme_style_override("focus", empty);
		CHECK(edit->get_focus_line_style(1, cell_height).is_null());
	}
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-10: read-only takes no focus and no input") {
	BitmaskEdit *edit = add_edit(8);
	edit->set_value(5);
	edit->grab_focus();
	CHECK(edit->has_focus());

	edit->set_editable(false);
	CHECK_FALSE(edit->has_focus());
	CHECK(edit->get_focus_mode() == Control::FOCUS_NONE);
	click(edit, 2);
	CHECK_FALSE(edit->has_focus());
	touch(get_cell_center(edit, 2), true);
	touch(get_cell_center(edit, 2), false);
	SEND_GUI_KEY_EVENT(Key::ENTER);
	CHECK(edit->get_value() == 5);
	CHECK(heard.is_empty());

	edit->set_editable(true);
	CHECK(edit->get_focus_mode() == Control::FOCUS_ALL);
	click(edit, 2);
	CHECK(edit->get_value() == 7);

	// It also ends a drag.
	press_mouse(get_cell_center(edit, 4));
	edit->set_editable(false);
	edit->set_editable(true);
	SEND_GUI_MOUSE_MOTION_EVENT(get_cell_center(edit, 6), MouseButtonMask::LEFT, Key::NONE);
	release_mouse(get_cell_center(edit, 6));
	CHECK(edit->get_value() == 15);
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-11: a click turns a mixed bit on, the others stay mixed") {
	BitmaskEdit *edit = add_edit(8);
	edit->show_values({ 7, 4 }); // Bits 1 and 2 are mixed, bit 3 is on.
	REQUIRE(edit->is_bit_mixed(1));
	REQUIRE(edit->is_bit_mixed(2));

	click(edit, 1);
	CHECK(edit->get_value() == 5);
	CHECK_FALSE(edit->is_bit_mixed(1));
	CHECK(edit->is_bit_mixed(2));
	CHECK(heard == PackedStringArray({ "bit 1 on, value is 5", "value 5" }));

	// The next click turns it off.
	click(edit, 1);
	CHECK(edit->get_value() == 4);
	CHECK(edit->is_bit_mixed(2));

	// A drag that turns bits off reaches mixed ones too, and the game hears it.
	heard.clear();
	press_mouse(get_cell_center(edit, 3));
	SEND_GUI_MOUSE_MOTION_EVENT(get_cell_center(edit, 2), MouseButtonMask::LEFT, Key::NONE);
	release_mouse(get_cell_center(edit, 2));
	CHECK(edit->get_value() == 0);
	CHECK_FALSE(edit->is_bit_mixed(2));
	CHECK(heard == PackedStringArray({ "bit 3 off, value is 0", "value 0", "bit 2 off, value is 0", "value 0" }));
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-12: the game hears a bit above 64 too") {
	BitmaskEdit *edit = add_edit(128);
	edit->set_columns(16);
	edit->set_value(5);
	MessageQueue::get_singleton()->flush();

	click(edit, 70);
	CHECK(edit->get_bit_value(70));
	CHECK(edit->get_high_value() == 32);
	CHECK(heard == PackedStringArray({ "bit 70 on, value is 5", "value 5" }));
	heard.clear();
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-22: the inspector starts with the bits, then their count") {
	BitmaskEdit *edit = memnew(BitmaskEdit);
	List<PropertyInfo> properties;
	edit->get_property_list(&properties);
	PackedStringArray names;
	for (const PropertyInfo &property : properties) {
		if (property.name == "value" || property.name == "high_value" || property.name == "bit_count" || property.name == "columns") {
			names.push_back(property.name);
		}
	}
	CHECK(names == PackedStringArray({ "value", "high_value", "bit_count", "columns" }));
	memdelete(edit);
}

TEST_CASE("[SceneTree][BitmaskEdit] REQ-22: cells that count from 65") {
	BitmaskEdit *edit = add_edit(96);
	CHECK(edit->get_first_bit_number() == 1);
	edit->set_first_bit_number(65);
	MessageQueue::get_singleton()->flush();
	CHECK(edit->get_first_bit_number() == 65);

	SUBCASE("Only bits 65 to 96 have a cell") {
		CHECK(edit->get_cell_rect(64) == Rect2());
		CHECK(edit->get_cell_rect(65).position == Point2());
		CHECK(edit->get_cell_rect(72).position.y == 0);
		CHECK(edit->get_cell_rect(73).position.x == 0);
		CHECK(edit->get_cell_rect(73).position.y > 0);
		CHECK(edit->get_cell_rect(96).has_area());
		CHECK(edit->get_minimum_size() == edit->get_cell_rect(96).get_end());
	}

	SUBCASE("A click switches the bit of the cell, the others stay") {
		edit->set_value(5);
		click(edit, 65);
		CHECK(edit->get_high_value() == 1);
		CHECK(edit->get_value() == 5);
		CHECK(heard == PackedStringArray({ "bit 65 on, value is 5", "value 5" }));
		click(edit, 96);
		CHECK(edit->get_high_value() == (int64_t(1) << 31) + 1);
		click(edit, 65);
		CHECK(edit->get_high_value() == (int64_t(1) << 31));
	}

	SUBCASE("The frame starts at 65") {
		CHECK(edit->get_current_bit() == 65);
	}

	SUBCASE("Names keep the number of their bit") {
		PackedStringArray names;
		names.resize(66);
		names.set(0, "Walkers");
		names.set(65, "Flyers");
		edit->set_bit_names(names);
		CHECK(edit->get_bit_name(66) == "Flyers");
		CHECK(edit->get_tooltip(edit->get_cell_rect(65).get_center()) == "");
		CHECK(edit->get_tooltip(edit->get_cell_rect(66).get_center()) == "Flyers");
	}

	SUBCASE("A wrong first number changes nothing") {
		ERR_PRINT_OFF;
		edit->set_first_bit_number(0);
		edit->set_first_bit_number(129);
		ERR_PRINT_ON;
		CHECK(edit->get_first_bit_number() == 65);
	}
	memdelete(edit);
}

#ifdef TOOLS_ENABLED
static void on_property_changed(const StringName &p_property, const Variant &p_value, const StringName &p_field, bool p_changing) {
	heard.push_back(vformat("%s = %d", p_property, p_value));
}

// A row of the inspector for one number of a BitmaskEdit.
static EditorPropertyBitmaskEdit *add_row(BitmaskEdit *p_edited, const StringName &p_property) {
	EditorPropertyBitmaskEdit *row = memnew(EditorPropertyBitmaskEdit(p_property == StringName("high_value")));
	row->set_label(p_property);
	// For a node without an owner, an editable row asks EditorNode for the open scenes. Tests have no EditorNode.
	row->set_read_only(true);
	row->set_object_and_property(p_edited, p_property);
	row->set_read_only(false);
	row->connect("property_changed", callable_mp_static(&on_property_changed));
	SceneTree::get_singleton()->get_root()->add_child(row);
	row->update_property();
	MessageQueue::get_singleton()->flush();
	heard.clear();
	return row;
}

TEST_CASE("[Editor][BitmaskEdit] REQ-22: a click in the inspector gives the exact number") {
	BitmaskEdit *edited = memnew(BitmaskEdit);
	edited->set_bit_count(96);

	SUBCASE("Value has bits 1 to 64") {
		// A number field would lose bit 1 here.
		edited->set_value((int64_t(1) << 53) + 1);
		EditorPropertyBitmaskEdit *row = add_row(edited, "value");
		CHECK(row->get_edit()->get_bit_count() == 64);
		CHECK(row->get_edit()->get_cell_rect(1).has_area());
		CHECK(row->get_edit()->get_cell_rect(65) == Rect2());
		click(row->get_edit(), 2);
		CHECK(heard == PackedStringArray({ "value = 9007199254740995" }));
		memdelete(row);
	}

	SUBCASE("Value shows no more cells than bit_count") {
		edited->set_bit_count(10);
		EditorPropertyBitmaskEdit *row = add_row(edited, "value");
		CHECK(row->get_edit()->get_bit_count() == 10);
		memdelete(row);
	}

	SUBCASE("High Value has bits 65 to 96") {
		edited->set_value(5);
		edited->set_high_value(2);
		EditorPropertyBitmaskEdit *row = add_row(edited, "high_value");
		CHECK(row->get_edit()->get_bit_value(66));
		CHECK(row->get_edit()->get_cell_rect(64) == Rect2());
		CHECK(row->get_edit()->get_cell_rect(96).has_area());
		CHECK(row->get_edit()->get_cell_rect(97) == Rect2());
		click(row->get_edit(), 65);
		CHECK(heard == PackedStringArray({ "high_value = 3" }));
		memdelete(row);
	}

	SUBCASE("Undo and reset show the number of the control again") {
		EditorPropertyBitmaskEdit *row = add_row(edited, "value");
		click(row->get_edit(), 1);
		edited->set_value(8);
		row->update_property();
		CHECK(row->get_edit()->get_value() == 8);
		CHECK(heard == PackedStringArray({ "value = 1" }));
		memdelete(row);
	}

	SUBCASE("A read-only row takes no click") {
		EditorPropertyBitmaskEdit *row = add_row(edited, "value");
		row->set_read_only(true);
		click(row->get_edit(), 1);
		CHECK(heard.is_empty());
		memdelete(row);
	}
	memdelete(edited);
}

TEST_CASE("[Editor][BitmaskEdit] REQ-22: a new bit count keeps the inspector, the cells follow") {
	BitmaskEdit *edited = memnew(BitmaskEdit);
	EditorPropertyBitmaskEdit *row = add_row(edited, "value");
	row->update_cache();

	SIGNAL_WATCH(edited, "property_list_changed");
	edited->set_bit_count(33); // One step of an arrow of the number field.
	SIGNAL_CHECK_FALSE("property_list_changed");
	SIGNAL_UNWATCH(edited, "property_list_changed");

	// The inspector updates a row whose cache is not valid.
	CHECK_FALSE(row->is_cache_valid());
	row->update_property();
	row->update_cache();
	CHECK(row->is_cache_valid());
	CHECK(row->get_edit()->get_bit_count() == 33);
	memdelete(row);
	memdelete(edited);
}

TEST_CASE("[Editor][BitmaskEdit] REQ-19: 16 cells in a row, 8 in a narrow inspector") {
	BitmaskEdit *edited = memnew(BitmaskEdit);
	EditorPropertyBitmaskEdit *row = add_row(edited, "value");
	const BitmaskEdit *edit = row->get_edit();
	const Size2 cell_size = edit->get_cell_rect(1).size;

	row->set_size(Size2(cell_size.width * 20, 0));
	MessageQueue::get_singleton()->flush();
	CHECK(edit->get_columns() == 16);

	row->set_size(Size2(cell_size.width * 12, 0));
	MessageQueue::get_singleton()->flush();
	CHECK(edit->get_columns() == 8);
	CHECK(row->get_size().width == cell_size.width * 12);
	// Four rows of cells are inside of the row.
	CHECK(row->get_size().height > cell_size.height * 4);

	row->set_size(Size2(cell_size.width * 20, 0));
	MessageQueue::get_singleton()->flush();
	CHECK(edit->get_columns() == 16);
	memdelete(row);
	memdelete(edited);
}

TEST_CASE("[Editor][BitmaskEdit] REQ-19: the frame can be seen in every editor theme, dark and light") {
	struct Preset {
		const char *name;
		Color base;
		Color accent;
		bool dark;
	};
	// The colors of EditorThemeManager.
	const Preset presets[] = {
		{ "Default", Color(0.161, 0.161, 0.161), Color(0.337, 0.62, 1.0), true },
		{ "Black (OLED)", Color(0, 0, 0), Color(0.45, 0.75, 1.0), true },
		{ "Breeze Dark", Color(0.1255, 0.1373, 0.149), Color(0.239, 0.682, 0.914), true },
		{ "Godot 2", Color(0.24, 0.23, 0.27), Color(0.53, 0.67, 0.89), true },
		{ "Godot 3", Color(0.21, 0.24, 0.29), Color(0.44, 0.73, 0.98), true },
		{ "Gray", Color(0.24, 0.24, 0.24), Color(0.44, 0.73, 0.98), true },
		{ "Light", Color(0.9, 0.9, 0.9), Color(0.18, 0.50, 1.00), false },
		{ "Solarized (Dark)", Color(0.03, 0.21, 0.26), Color(0.15, 0.55, 0.82), true },
		{ "Solarized (Light)", Color(0.89, 0.86, 0.79), Color(0.15, 0.55, 0.82), false },
	};
	for (const char *style : { "Classic", "Modern", "Truely" }) {
		for (const Preset &preset : presets) {
			const bool truely = String(style) == ThemeTruely::STYLE_NAME;
			if (truely && &preset != presets) {
				break; // One look for every preset.
			}
			EditorThemeManager::ThemeConfiguration config;
			config.style = style;
			config.base_color = preset.base;
			config.accent_color = preset.accent;
			config.contrast = preset.dark ? 0.3 : -0.06;
			config.dark_theme = preset.dark;
			config.dark_icon_and_font = preset.dark;
			Ref<EditorTheme> theme;
			theme.instantiate();
			if (String(style) == "Classic") {
				ThemeClassic::populate_shared_styles(theme, config);
				BitmaskEditStyles::populate(theme, config, config.button_style_focus);
			} else {
				if (truely) {
					ThemeTruely::configure(config);
				}
				ThemeModern::populate_shared_styles(theme, config);
				BitmaskEditStyles::populate(theme, config, config.focus_style);
			}

			const Ref<StyleBoxFlat> on_style = theme->get_stylebox("on", "BitmaskEdit");
			const Ref<StyleBoxFlat> off_style = theme->get_stylebox("off", "BitmaskEdit");
			const Ref<StyleBoxFlat> frame = theme->get_stylebox("focus", "BitmaskEdit");
			REQUIRE(on_style.is_valid());
			REQUIRE(off_style.is_valid());
			REQUIRE(frame.is_valid());
			const Color on_color = config.base_color.blend(on_style->get_bg_color());
			const Color off_color = config.base_color.blend(off_style->get_bg_color());
			const float frame_contrast = get_contrast(off_color.blend(frame->get_border_color()), off_color);
			// The line inside of the frame has the color of the digits.
			const float line_contrast = get_contrast(theme->get_color("font_on_color", "BitmaskEdit"), on_color);
			const String text = vformat("%s, %s: frame %.2f, line %.2f", style, preset.name, frame_contrast, line_contrast);
			CHECK_MESSAGE(frame_contrast >= MIN_FRAME_CONTRAST, text);
			CHECK_MESSAGE(line_contrast >= MIN_FRAME_CONTRAST, text);
		}
	}
}

TEST_CASE("[Editor][BitmaskEdit] REQ-22: the inspector plugin takes only a BitmaskEdit") {
	Ref<EditorInspectorPluginBitmaskEdit> plugin;
	plugin.instantiate();
	BitmaskEdit *edit = memnew(BitmaskEdit);
	Control *control = memnew(Control);
	CHECK(plugin->can_handle(edit));
	CHECK_FALSE(plugin->can_handle(control));
	CHECK_FALSE(plugin->can_handle(nullptr)); // Values in arrays and dictionaries ask with null.
	memdelete(control);
	memdelete(edit);
}
#endif // TOOLS_ENABLED

} // namespace TestBitmaskEdit
