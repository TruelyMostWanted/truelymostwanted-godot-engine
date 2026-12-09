/**************************************************************************/
/*  test_audio_device_option_button.cpp                                   */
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

TEST_FORCE_LINK(test_audio_device_option_button)

#ifndef ADVANCED_GUI_DISABLED

#include "core/config/project_settings.h"
#include "scene/gui/audio_device_option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/settings/audio_device_settings_server.h"
#include "tests/signal_watcher.h"

namespace TestAudioDeviceOptionButton {

// Restores the device settings and keeps them from saving a file.
struct TestSetup {
	AudioDeviceSettingsServer *settings = AudioDeviceSettingsServer::get_singleton();

	TestSetup() {
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", false);
	}
	~TestSetup() {
		settings->set_output_device("Default");
		settings->set_input_device("Default");
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", true);
	}
};

TEST_CASE("[AudioDeviceOptionButton] The system devices start with Default, each name once") {
	for (const AudioDeviceOptionButton::Kind kind : { AudioDeviceOptionButton::KIND_OUTPUT, AudioDeviceOptionButton::KIND_INPUT }) {
		const PackedStringArray devices = AudioDeviceOptionButton::get_system_devices(kind);
		REQUIRE_FALSE(devices.is_empty());
		CHECK(devices[0] == "Default");
		CHECK(devices.find("Default", 1) < 0);
	}
}

TEST_CASE("[SceneTree][AudioDeviceOptionButton] The list is built when the button enters the tree") {
	AudioDeviceOptionButton *button = memnew(AudioDeviceOptionButton);
	CHECK(button->get_item_count() == 0);
	SceneTree::get_singleton()->get_root()->add_child(button);

	CHECK(button->get_devices() == AudioDeviceOptionButton::get_system_devices(AudioDeviceOptionButton::KIND_OUTPUT));
	CHECK(button->get_item_count() == button->get_devices().size());
	CHECK(button->get_selected() == 0);
	CHECK(button->get_device() == "Default");
	CHECK(button->get_popup()->is_search_bar_enabled());

	button->set_device_kind(AudioDeviceOptionButton::KIND_INPUT);
	CHECK(button->get_devices() == AudioDeviceOptionButton::get_system_devices(AudioDeviceOptionButton::KIND_INPUT));

	memdelete(button);
}

TEST_CASE("[SceneTree][AudioDeviceOptionButton] A stored device that is not plugged in stays in the list") {
	AudioDeviceOptionButton *button = memnew(AudioDeviceOptionButton);
	SceneTree::get_singleton()->get_root()->add_child(button);

	button->set_device("Headset (unplugged)");
	CHECK(button->get_devices().has("Headset (unplugged)"));
	CHECK(button->get_item_metadata(button->get_selected()) == "Headset (unplugged)");
	CHECK(button->get_devices()[0] == "Default");
	button->set_device(String());
	CHECK(button->get_device() == "Default");
	CHECK(button->get_selected() == 0);

	memdelete(button);
}

TEST_CASE("[SceneTree][AudioDeviceOptionButton] Selecting an entry emits device_selected") {
	AudioDeviceOptionButton *button = memnew(AudioDeviceOptionButton);
	SceneTree::get_singleton()->get_root()->add_child(button);
	button->set_device("Headset (unplugged)");

	SIGNAL_WATCH(button, "device_selected");
	button->emit_signal("item_selected", 0);
	CHECK(button->get_device() == "Default");
	Array expected;
	expected.push_back(Array({ "Default" }));
	SIGNAL_CHECK("device_selected", expected);
	SIGNAL_UNWATCH(button, "device_selected");

	memdelete(button);
}

TEST_CASE("[SceneTree][AudioDeviceOptionButton] Bound to the settings, the selection goes both ways") {
	TestSetup setup;
	REQUIRE(setup.settings != nullptr);
	AudioDeviceOptionButton *output = memnew(AudioDeviceOptionButton);
	AudioDeviceOptionButton *input = memnew(AudioDeviceOptionButton);
	input->set_device_kind(AudioDeviceOptionButton::KIND_INPUT);
	output->set_apply_to_settings(true);
	input->set_apply_to_settings(true);
	SceneTree::get_singleton()->get_root()->add_child(output);
	SceneTree::get_singleton()->get_root()->add_child(input);

	// The driver of the tests knows only "Default": the settings refuse another name and the button shows "Default".
	output->emit_signal("item_selected", 0);
	CHECK(setup.settings->get_output_device() == "Default");
	CHECK(setup.settings->get_input_device() == "Default");

	// Not bound: the settings stay untouched.
	AudioDeviceOptionButton *free_button = memnew(AudioDeviceOptionButton);
	SceneTree::get_singleton()->get_root()->add_child(free_button);
	free_button->set_device("Headset (unplugged)");
	free_button->emit_signal("item_selected", free_button->get_devices().find("Headset (unplugged)"));
	CHECK(free_button->get_device() == "Headset (unplugged)");
	CHECK(setup.settings->get_output_device() == "Default");

	memdelete(free_button);
	memdelete(input);
	memdelete(output);
}

} // namespace TestAudioDeviceOptionButton

#endif // ADVANCED_GUI_DISABLED
