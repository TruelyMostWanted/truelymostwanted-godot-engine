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
#include "core/input/input_map.h"
#include "core/object/message_queue.h"
#include "scene/gui/gpu_option_button.h"
#include "scene/gui/input_action_option_button.h"
#include "scene/gui/input_device_option_button.h"
#include "scene/gui/resolution_option_button.h"
#include "scene/gui/screen_option_button.h"
#include "scene/gui/tts_voice_option_button.h"
#include "scene/gui/window_option_button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/display/display_server.h"
#include "servers/settings/input_settings_server.h"
#include "servers/settings/window_settings_server.h"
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
	SIGNAL_CHECK("device_selected", { { 0 } });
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
	SIGNAL_CHECK("screen_selected", { { int(DisplayServerEnums::SCREEN_PRIMARY) } });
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
	SIGNAL_CHECK("resolution_selected", { { Vector2i(button->get_item_metadata(0)) } });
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

TEST_CASE("[SceneTree][ResolutionOptionButton] A stored size that is not offered is Custom; never a blank selection") {
	ResolutionOptionButton *button = memnew(ResolutionOptionButton);
	button->set_include_current(false);
	button->set_resolutions(PackedVector2Array({ Vector2(640, 480) }));
	SceneTree::get_singleton()->get_root()->add_child(button);

	CHECK(button->get_selected() == -1);
	CHECK(button->get_text() == "Select a resolution");

	button->set_resolution(Vector2i(10000, 9000));
	REQUIRE(button->get_selected() >= 0);
	CHECK(button->get_item_text(button->get_selected()) == String(U"Custom (10000 \u00D7 9000)"));
	CHECK(button->get_text() == String(U"Custom (10000 \u00D7 9000)"));

	// Nothing stored and the current window size listed: the window size is shown, the stored value stays empty.
	button->set_resolution(Vector2i());
	button->set_include_current(true);
	button->refresh();
	const Vector2i window_size = DisplayServer::get_singleton()->window_get_size(DisplayServerEnums::MAIN_WINDOW_ID);
	if (window_size.x > 0 && window_size.y > 0) {
		REQUIRE(button->get_selected() >= 0);
		CHECK(Vector2i(button->get_item_metadata(button->get_selected())) == window_size);
	}
	CHECK(button->get_resolution() == Vector2i());

	memdelete(button);
}

TEST_CASE("[SceneTree][GPUOptionButton] Without a RenderingDevice only Automatic, disabled") {
	GPUOptionButton *button = memnew(GPUOptionButton);
	SceneTree::get_singleton()->get_root()->add_child(button);

	const int adapters = GPUOptionButton::get_adapter_names().size();
	CHECK(button->get_item_count() == adapters + 1);
	CHECK(int(button->get_item_metadata(0)) == GPUOptionButton::GPU_INDEX_AUTOMATIC);
	CHECK(button->get_selected() == 0);
	CHECK(button->is_disabled() == (adapters == 0));

	button->set_gpu_index(adapters + 3);
	CHECK(int(button->get_item_metadata(button->get_selected())) == adapters + 3);

	SIGNAL_WATCH(button, "gpu_selected");
	button->emit_signal("item_selected", 0);
	SIGNAL_CHECK("gpu_selected", { { GPUOptionButton::GPU_INDEX_AUTOMATIC } });
	SIGNAL_UNWATCH(button, "gpu_selected");

	memdelete(button);
}

TEST_CASE("[SceneTree][GPUOptionButton] The stored GPU is a window setting that needs a restart") {
	TestSetup setup;
	WindowSettingsServer *settings = WindowSettingsServer::get_singleton();
	REQUIRE(settings != nullptr);
	CHECK(settings->get_setting_flags("gpu_index").has_flag(SettingsServer::SETTING_FLAG_RESTART_REQUIRED));
	CHECK(int(settings->get_default_value("gpu_index")) == GPUOptionButton::GPU_INDEX_AUTOMATIC);
	CHECK(settings->get_setting_flags("gpu_name").has_flag(SettingsServer::SETTING_FLAG_RESTART_REQUIRED));
	CHECK(String(settings->get_default_value("gpu_name")).is_empty());
	settings->set_gpu_index(1);
	CHECK(settings->get_gpu_index() == 1);
	// The adapter name is stored with the index; without a RenderingDevice (tests) no name is known.
	const PackedStringArray adapters = GPUOptionButton::get_adapter_names();
	CHECK(settings->get_gpu_name() == (adapters.size() > 1 ? adapters[1] : String()));
	settings->set_gpu_index(GPUOptionButton::GPU_INDEX_AUTOMATIC);
}

TEST_CASE("[GPUOptionButton] The stored GPU is current while the adapter in use has its name") {
	CHECK(WindowSettingsServer::is_stored_gpu_current(1, "GPU A", "GPU A"));
	CHECK_FALSE(WindowSettingsServer::is_stored_gpu_current(1, "GPU A", "GPU B"));
	CHECK_FALSE(WindowSettingsServer::is_stored_gpu_current(0, "GPU A", String()));
	// Automatic selection and an empty name (older saves) have nothing to compare.
	CHECK(WindowSettingsServer::is_stored_gpu_current(-1, "GPU A", "GPU B"));
	CHECK(WindowSettingsServer::is_stored_gpu_current(1, String(), "GPU B"));
}

TEST_CASE("[SceneTree][WindowOptionButton] The root first, windows follow the tree") {
	Window *root = SceneTree::get_singleton()->get_root();
	WindowOptionButton *button = memnew(WindowOptionButton);
	root->add_child(button);
	const int count = button->get_item_count();
	REQUIRE(count >= 1);
	CHECK(button->get_selected() == 0);
	CHECK(button->get_selected_window() == root);

	Window *tool = memnew(Window);
	tool->set_title("Tool window");
	root->add_child(tool);
	MessageQueue::get_singleton()->flush();
	CHECK(button->get_item_count() == count + 1);
	CHECK(find_item_with_text(button, "Tool window") >= 0);
	CHECK(button->get_selected_window() == root);

	SIGNAL_WATCH(button, "window_selected");
	const int tool_item = find_item_with_text(button, "Tool window");
	button->select(tool_item);
	button->emit_signal("item_selected", tool_item);
	SIGNAL_CHECK("window_selected", { { tool } });
	SIGNAL_UNWATCH(button, "window_selected");

	memdelete(tool);
	MessageQueue::get_singleton()->flush();
	CHECK(button->get_item_count() == count);
	memdelete(button);
}

TEST_CASE("[SceneTree][InputActionOptionButton] Own actions, built-in actions on request, changes follow") {
	InputActionOptionButton *button = memnew(InputActionOptionButton);
	SceneTree::get_singleton()->get_root()->add_child(button);
	CHECK(find_item_with_text(button, "ui_accept") == -1);

	button->set_show_builtin_actions(true);
	CHECK(find_item_with_text(button, "ui_accept") >= 0);

	InputMap::get_singleton()->add_action("test_option_button_jump");
	MessageQueue::get_singleton()->flush();
	const int jump = find_item_with_text(button, "test_option_button_jump");
	CHECK(jump >= 0);

	button->set_action("test_option_button_jump");
	CHECK(button->get_selected() == jump);
	SIGNAL_WATCH(button, "action_selected");
	button->emit_signal("item_selected", jump);
	SIGNAL_CHECK("action_selected", { { StringName("test_option_button_jump") } });
	SIGNAL_UNWATCH(button, "action_selected");

	InputMap::get_singleton()->erase_action("test_option_button_jump");
	MessageQueue::get_singleton()->flush();
	CHECK(find_item_with_text(button, "test_option_button_jump") == -1);
	memdelete(button);
}

TEST_CASE("[SceneTree][InputActionOptionButton] No blank button without a listed action") {
	InputActionOptionButton *button = memnew(InputActionOptionButton);
	SceneTree::get_singleton()->get_root()->add_child(button);

	CHECK(button->get_selected() == -1);
	CHECK(button->get_text() == "Select an action");

	button->set_action("test_option_button_missing");
	CHECK(button->get_selected() == -1);
	CHECK(button->get_text() == "test_option_button_missing");
	CHECK(find_item_with_text(button, "test_option_button_missing") == -1);

	memdelete(button);
}

TEST_CASE("[SceneTree][TTSVoiceOptionButton] Default first; without text-to-speech the button is disabled") {
	TTSVoiceOptionButton *button = memnew(TTSVoiceOptionButton);
	button->set_voice_language("en");
	SceneTree::get_singleton()->get_root()->add_child(button);

	CHECK(button->get_voice_language() == "en");
	CHECK(String(button->get_item_metadata(0)).is_empty());
	CHECK(button->get_selected() == 0);
	CHECK(button->is_disabled() == !TTSVoiceOptionButton::is_tts_available());

	button->set_voice("voice-that-does-not-exist");
	CHECK(String(button->get_item_metadata(button->get_selected())) == "voice-that-does-not-exist");

	SIGNAL_WATCH(button, "voice_selected");
	button->emit_signal("item_selected", 0);
	SIGNAL_CHECK("voice_selected", { { String() } });
	SIGNAL_UNWATCH(button, "voice_selected");
	CHECK(button->get_voice().is_empty());

	memdelete(button);
}

} // namespace TestDeviceOptionButtons

#endif // ADVANCED_GUI_DISABLED
