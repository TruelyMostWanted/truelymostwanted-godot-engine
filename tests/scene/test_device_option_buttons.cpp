/**************************************************************************/
/*  test_device_option_buttons.cpp                                        */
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

TEST_FORCE_LINK(test_device_option_buttons)

#ifndef ADVANCED_GUI_DISABLED

#include "core/config/project_settings.h"
#include "scene/gui/graphics_preset_option_button.h"
#include "scene/gui/input_device_option_button.h"
#include "scene/gui/resolution_option_button.h"
#include "scene/gui/screen_option_button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"
#include "servers/settings/graphics_preset_settings_server.h"
#include "servers/settings/input_settings_server.h"
#include "tests/signal_watcher.h"

namespace TestDeviceOptionButtons {

// Keeps the settings from saving a file and restores the first player device.
struct TestSetup {
	TestSetup() {
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", false);
	}
	~TestSetup() {
		if (InputSettingsServer::get_singleton() != nullptr) {
			InputSettingsServer::get_singleton()->set_first_player_device_id(InputDeviceOptionButton::DEVICE_ANY);
		}
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", true);
	}
};

int find_item_with_text(const OptionButton *p_button, const String &p_text) {
	for (int idx = 0; idx < p_button->get_item_count(); idx++) {
		if (p_button->get_item_text(idx) == p_text) {
			return idx;
		}
	}
	return -1;
}

TEST_CASE("[SceneTree][InputDeviceOptionButton] Any device, keyboard and mouse come first") {
	InputDeviceOptionButton *button = memnew(InputDeviceOptionButton);
	SceneTree::get_singleton()->get_root()->add_child(button);

	REQUIRE(button->get_item_count() >= 3);
	CHECK(int(button->get_item_metadata(0)) == InputDeviceOptionButton::DEVICE_ANY);
	CHECK(int(button->get_item_metadata(1)) == 0);
	CHECK(int(button->get_item_metadata(2)) == 0);
	CHECK(button->get_selected() == 0);

	button->set_show_any(false);
	button->set_device(0);
	CHECK(find_item_with_text(button, "Any device") == -1);
	CHECK(button->get_selected() == find_item_with_text(button, "Keyboard"));

	memdelete(button);
}

TEST_CASE("[SceneTree][InputDeviceOptionButton] A stored gamepad that is not connected stays in the list") {
	InputDeviceOptionButton *button = memnew(InputDeviceOptionButton);
	SceneTree::get_singleton()->get_root()->add_child(button);
	button->set_device(7);
	const int stored = find_item_with_text(button, "Gamepad 8");
	CHECK(stored >= 0);
	CHECK(button->get_selected() == stored);
	memdelete(button);
}

TEST_CASE("[SceneTree][InputDeviceOptionButton] Selecting the mouse keeps it selected and sets the settings") {
	TestSetup setup;
	InputDeviceOptionButton *button = memnew(InputDeviceOptionButton);
	button->set_apply_to_settings(true);
	SceneTree::get_singleton()->get_root()->add_child(button);

	const int mouse = find_item_with_text(button, "Mouse");
	REQUIRE(mouse >= 0);
	SIGNAL_WATCH(button, "device_selected");
	button->select(mouse);
	button->emit_signal("item_selected", mouse);
	SIGNAL_CHECK("device_selected", Array({ Array({ 0 }) }));
	SIGNAL_UNWATCH(button, "device_selected");
	CHECK(InputSettingsServer::get_singleton()->get_first_player_device_id() == 0);
	CHECK(button->get_selected() == mouse);

	memdelete(button);
}

TEST_CASE("[SceneTree][ScreenOptionButton] Primary first, then one entry per screen") {
	ScreenOptionButton *button = memnew(ScreenOptionButton);
	SceneTree::get_singleton()->get_root()->add_child(button);

	const int screen_count = DisplayServer::get_singleton()->get_screen_count();
	CHECK(button->get_item_count() == screen_count + 1);
	CHECK(int(button->get_item_metadata(0)) == DisplayServerEnums::SCREEN_PRIMARY);
	CHECK(button->get_selected() == 0);

	button->set_screen(screen_count + 2);
	CHECK(button->get_item_count() == screen_count + 2);
	CHECK(int(button->get_item_metadata(button->get_selected())) == screen_count + 2);

	SIGNAL_WATCH(button, "screen_selected");
	button->emit_signal("item_selected", 0);
	SIGNAL_CHECK("screen_selected", Array({ Array({ int(DisplayServerEnums::SCREEN_PRIMARY) }) }));
	SIGNAL_UNWATCH(button, "screen_selected");
	CHECK(button->get_screen() == DisplayServerEnums::SCREEN_PRIMARY);

	memdelete(button);
}

TEST_CASE("[SceneTree][ResolutionOptionButton] Own sizes are sorted and a stored size stays") {
	ResolutionOptionButton *button = memnew(ResolutionOptionButton);
	button->set_include_current(false);
	button->set_resolutions(PackedVector2Array({ Vector2(800, 600), Vector2(640, 480) }));
	button->set_resolution(Vector2i(800, 600));
	SceneTree::get_singleton()->get_root()->add_child(button);

	const LocalVector<Vector2i> listed = button->get_listed_resolutions();
	REQUIRE(listed.size() >= 1);
	for (uint32_t i = 1; i < listed.size(); i++) {
		CHECK(listed[i - 1] < listed[i]);
	}
	const Size2i screen_size = DisplayServer::get_singleton()->screen_get_size(DisplayServerEnums::SCREEN_PRIMARY);
	if (screen_size.width <= 0 || screen_size.width >= 800) {
		CHECK(Vector2i(button->get_item_metadata(button->get_selected())) == Vector2i(800, 600));
	}

	button->set_resolution(Vector2i(10000, 9000));
	CHECK(Vector2i(button->get_item_metadata(button->get_selected())) == Vector2i(10000, 9000));

	SIGNAL_WATCH(button, "resolution_selected");
	button->emit_signal("item_selected", 0);
	SIGNAL_CHECK("resolution_selected", Array({ Array({ Vector2i(button->get_item_metadata(0)) }) }));
	SIGNAL_UNWATCH(button, "resolution_selected");

	memdelete(button);
}

TEST_CASE("[SceneTree][ResolutionOptionButton] The built-in list is used without own sizes") {
	ResolutionOptionButton *button = memnew(ResolutionOptionButton);
	button->set_include_current(false);
	SceneTree::get_singleton()->get_root()->add_child(button);
	const Size2i screen_size = DisplayServer::get_singleton()->screen_get_size(DisplayServerEnums::SCREEN_PRIMARY);
	if (screen_size.width <= 0) {
		CHECK(button->get_item_count() == 10);
		CHECK(Vector2i(button->get_item_metadata(0)) == Vector2i(1280, 720));
	}
	for (int idx = 0; idx < button->get_item_count(); idx++) {
		const Vector2i size = button->get_item_metadata(idx);
		CHECK((screen_size.width <= 0 || size.x <= screen_size.width));
	}
	memdelete(button);
}

TEST_CASE("[SceneTree][GraphicsPresetOptionButton] The presets plus Custom") {
	GraphicsPresetOptionButton *button = memnew(GraphicsPresetOptionButton);
	SceneTree::get_singleton()->get_root()->add_child(button);

	const GraphicsPresetSettingsServer *settings = GraphicsPresetSettingsServer::get_singleton();
	const int preset_count = settings != nullptr ? settings->get_preset_names().size() : 0;
	REQUIRE(button->get_item_count() == preset_count + 1);
	const int custom = button->get_item_count() - 1;
	CHECK(String(button->get_item_metadata(custom)) == GraphicsPresetSettingsServer::get_custom_preset_name());

	button->set_preset("Missing preset");
	CHECK(String(button->get_item_metadata(button->get_selected())) == "Missing preset");

	SIGNAL_WATCH(button, "preset_selected");
	button->emit_signal("item_selected", custom);
	SIGNAL_CHECK("preset_selected", Array({ Array({ GraphicsPresetSettingsServer::get_custom_preset_name() }) }));
	SIGNAL_UNWATCH(button, "preset_selected");

	memdelete(button);
}

} // namespace TestDeviceOptionButtons

#endif // ADVANCED_GUI_DISABLED
