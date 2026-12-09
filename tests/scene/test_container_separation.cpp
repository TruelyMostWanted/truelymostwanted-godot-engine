/**************************************************************************/
/*  test_container_separation.cpp                                         */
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

TEST_FORCE_LINK(test_container_separation)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "scene/gui/box_container.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/split_container.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/theme.h"
#include "scene/theme/theme_db.h"
#include "tests/test_utils.h"

namespace TestContainerSeparation {

static int _default_constant(const StringName &p_name, const StringName &p_type) {
	return ThemeDB::get_singleton()->get_default_theme()->get_constant(p_name, p_type);
}

static bool _has_property(Object *p_object, const StringName &p_name, uint32_t &r_usage) {
	List<PropertyInfo> list;
	p_object->get_property_list(&list);
	for (const PropertyInfo &pi : list) {
		if (pi.name == p_name) {
			r_usage = pi.usage;
			return true;
		}
	}
	return false;
}

TEST_CASE("[SceneTree][ContainerSeparation] Getter outside the tree returns the theme value") {
	HBoxContainer *hbox = memnew(HBoxContainer);
	CHECK(hbox->get_separation() == _default_constant("separation", "HBoxContainer"));
	CHECK(hbox->get_separation() != 0);
	CHECK_FALSE(hbox->has_theme_constant_override("separation"));

	GridContainer *grid = memnew(GridContainer);
	CHECK(grid->get_h_separation() == _default_constant("h_separation", "GridContainer"));
	CHECK(grid->get_v_separation() == _default_constant("v_separation", "GridContainer"));

	HFlowContainer *flow = memnew(HFlowContainer);
	CHECK(flow->get_h_separation() == _default_constant("h_separation", "HFlowContainer"));
	CHECK(flow->get_v_separation() == _default_constant("v_separation", "HFlowContainer"));

#ifndef ADVANCED_GUI_DISABLED
	// SplitContainer is not registered without the advanced GUI.
	HSplitContainer *split = memnew(HSplitContainer);
	CHECK(split->get_separation() == _default_constant("separation", "HSplitContainer"));
	memdelete(split);
#endif // ADVANCED_GUI_DISABLED

	MarginContainer *margin = memnew(MarginContainer);
	CHECK(margin->get_margin_left() == 0);

	memdelete(margin);
	memdelete(flow);
	memdelete(grid);
	memdelete(hbox);
}

TEST_CASE("[SceneTree][ContainerSeparation] Setter writes the theme constant override") {
	VBoxContainer *vbox = memnew(VBoxContainer);
	vbox->set_separation(11);
	CHECK(vbox->get_separation() == 11);
	CHECK(vbox->has_theme_constant_override("separation"));

	vbox->add_theme_constant_override("separation", 7);
	CHECK(vbox->get_separation() == 7);

	GridContainer *grid = memnew(GridContainer);
	grid->set_h_separation(3);
	grid->set_v_separation(9);
	CHECK(grid->get_h_separation() == 3);
	CHECK(grid->get_v_separation() == 9);

	HFlowContainer *flow = memnew(HFlowContainer);
	flow->set_h_separation(-2);
	CHECK_MESSAGE(flow->get_h_separation() == -2, "Negative values are legal.");

#ifndef ADVANCED_GUI_DISABLED
	VSplitContainer *split = memnew(VSplitContainer);
	split->set_separation(20);
	CHECK(split->get_separation() == 20);
	memdelete(split);
#endif // ADVANCED_GUI_DISABLED

	MarginContainer *margin = memnew(MarginContainer);
	margin->set_margin_left(1);
	margin->set_margin_top(2);
	margin->set_margin_right(3);
	margin->set_margin_bottom(4);
	CHECK(margin->get_margin_left() == 1);
	CHECK(margin->get_margin_bottom() == 4);

	memdelete(margin);
	memdelete(flow);
	memdelete(grid);
	memdelete(vbox);
}

TEST_CASE("[SceneTree][ContainerSeparation] Property is in the editor, not stored") {
	HBoxContainer *hbox = memnew(HBoxContainer);
	uint32_t usage = 0;
	REQUIRE(_has_property(hbox, "separation", usage));
	CHECK((usage & PROPERTY_USAGE_EDITOR));
	CHECK_FALSE((usage & PROPERTY_USAGE_STORAGE));

	MarginContainer *margin = memnew(MarginContainer);
	REQUIRE(_has_property(margin, "margin_top", usage));
	CHECK_FALSE((usage & PROPERTY_USAGE_STORAGE));

	GridContainer *grid = memnew(GridContainer);
	REQUIRE(_has_property(grid, "v_separation", usage));
	CHECK_FALSE((usage & PROPERTY_USAGE_STORAGE));

	memdelete(grid);
	memdelete(margin);
	memdelete(hbox);
}

TEST_CASE("[SceneTree][ContainerSeparation] Revert removes the override") {
	Window *root = SceneTree::get_singleton()->get_root();
	HBoxContainer *hbox = memnew(HBoxContainer);
	root->add_child(hbox);
	const int inherited = hbox->get_separation();

	// The revert value is always the theme value; the inspector hides the arrow when the current value equals it.
	CHECK(hbox->property_can_revert("separation"));
	CHECK(hbox->property_get_revert("separation") == Variant(inherited));

	hbox->set_separation(inherited + 10);
	CHECK(hbox->property_can_revert("separation"));
	CHECK(hbox->property_get_revert("separation") == Variant(inherited));

	hbox->set_separation(inherited);
	CHECK_MESSAGE(!hbox->has_theme_constant_override("separation"), "Setting the theme value inside the tree removes the override.");
	CHECK(hbox->get_separation() == inherited);

	root->remove_child(hbox);
	memdelete(hbox);
}

TEST_CASE("[SceneTree][ContainerSeparation] Theme type variation") {
	Window *root = SceneTree::get_singleton()->get_root();
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_type_variation("WideBox", "HBoxContainer");
	theme->set_constant("separation", "WideBox", 30);

	Control *holder = memnew(Control);
	holder->set_theme(theme);
	root->add_child(holder);
	HBoxContainer *hbox = memnew(HBoxContainer);
	hbox->set_theme_type_variation("WideBox");
	holder->add_child(hbox);

	CHECK(hbox->get_separation() == 30);
	hbox->set_separation(5);
	CHECK(hbox->get_separation() == 5);
	hbox->remove_theme_constant_override("separation");
	CHECK(hbox->get_separation() == 30);

	root->remove_child(holder);
	memdelete(holder);
}

TEST_CASE("[SceneTree][ContainerSeparation] Parent theme gives the revert value") {
	Window *root = SceneTree::get_singleton()->get_root();
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_constant("separation", "HBoxContainer", 30);

	Control *holder = memnew(Control);
	holder->set_theme(theme);
	root->add_child(holder);
	HBoxContainer *hbox = memnew(HBoxContainer);
	holder->add_child(hbox);

	CHECK(hbox->get_separation() == 30);
	CHECK(hbox->property_get_revert("separation") == Variant(30));

	hbox->set_separation(5);
	CHECK(hbox->has_theme_constant_override("separation"));
	CHECK(hbox->property_get_revert("separation") == Variant(30));

	// What the inspector revert does: set the revert value, the override is gone.
	hbox->set_separation(30);
	CHECK_FALSE(hbox->has_theme_constant_override("separation"));
	CHECK(hbox->get_separation() == 30);

	root->remove_child(holder);
	memdelete(holder);
}

TEST_CASE("[SceneTree][ContainerSeparation] Script property of the same name is not a proxy") {
	Window *root = SceneTree::get_singleton()->get_root();
	Control *control = memnew(Control);
	root->add_child(control);
	CHECK_FALSE(control->property_can_revert("separation"));
	CHECK_FALSE(control->property_can_revert("margin_left"));
	root->remove_child(control);
	memdelete(control);
}

TEST_CASE("[SceneTree][ContainerSeparation] Changing the value moves the children") {
	Window *root = SceneTree::get_singleton()->get_root();
	HBoxContainer *hbox = memnew(HBoxContainer);
	root->add_child(hbox);
	Control *a = memnew(Control);
	Control *b = memnew(Control);
	a->set_custom_minimum_size(Size2(10, 10));
	b->set_custom_minimum_size(Size2(10, 10));
	hbox->add_child(a);
	hbox->add_child(b);
	hbox->set_separation(4);
	SceneTree::get_singleton()->process(0);
	CHECK(hbox->get_minimum_size().x == doctest::Approx(24));

	// Same steps as an animation track: 4 -> 20.
	for (int sep = 4; sep <= 20; sep += 4) {
		hbox->set_separation(sep);
		SceneTree::get_singleton()->process(0);
	}
	CHECK(hbox->get_minimum_size().x == doctest::Approx(40));
	CHECK(b->get_position().x == doctest::Approx(30));

	root->remove_child(hbox);
	memdelete(hbox);
}

TEST_CASE("[SceneTree][ContainerSeparation] Scene round trip stores only the override") {
	HBoxContainer *hbox = memnew(HBoxContainer);
	hbox->set_name("Box");
	hbox->set_separation(13);

	Ref<PackedScene> packed;
	packed.instantiate();
	REQUIRE(packed->pack(hbox) == OK);

	Ref<SceneState> state = packed->get_state();
	bool has_override = false;
	bool has_proxy = false;
	for (int i = 0; i < state->get_node_property_count(0); i++) {
		const StringName name = state->get_node_property_name(0, i);
		has_override = has_override || name == StringName("theme_override_constants/separation");
		has_proxy = has_proxy || name == StringName("separation");
	}
	CHECK(has_override);
	CHECK_FALSE(has_proxy);

	HBoxContainer *copy = Object::cast_to<HBoxContainer>(packed->instantiate());
	REQUIRE(copy != nullptr);
	CHECK(copy->get_separation() == 13);

	memdelete(copy);
	memdelete(hbox);
}

TEST_CASE("[SceneTree][ContainerSeparation] Old scenes load through the override") {
	// What an old build wrote: only theme_override_constants/*, no proxy property.
	const String path = TestUtils::get_temp_path("container_separation_old.tscn");
	{
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("[gd_scene format=3]\n\n[node name=\"Old\" type=\"HBoxContainer\"]\ntheme_override_constants/separation = 21\n");
	}
	Ref<PackedScene> packed = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(packed.is_valid());
	HBoxContainer *loaded = Object::cast_to<HBoxContainer>(packed->instantiate());
	REQUIRE(loaded != nullptr);
	CHECK(loaded->get_separation() == 21);
	CHECK(loaded->get_theme_constant("separation") == 21);

	memdelete(loaded);
	DirAccess::remove_absolute(path);
}

} // namespace TestContainerSeparation
