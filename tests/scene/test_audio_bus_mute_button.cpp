/**************************************************************************/
/*  test_audio_bus_mute_button.cpp                                        */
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

TEST_FORCE_LINK(test_audio_bus_mute_button)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/input/input_map.h"
#include "core/input/shortcut.h"
#include "core/object/class_db.h"
#include "core/string/translation.h"
#include "core/string/translation_server.h"
#include "scene/gui/audio_bus_mute_button.h"
#include "scene/gui/audio_bus_slider.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/dpi_texture.h"
#include "scene/resources/placeholder_textures.h"
#include "scene/resources/theme.h"
#include "servers/audio/audio_server.h"
#include "servers/settings/audio_bus_settings_server.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

// One test per requirement of #1355 that a unit test can prove.
namespace TestAudioBusMuteButton {

// The bus "Music" at index 1, and the settings server of the test program. All tests share that server, so each
// test starts without the records of the one before, and gives the options back that it changed.
struct TestSetup {
	AudioBusSettingsServer *server = AudioBusSettingsServer::get_singleton();

	TestSetup() {
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", false);
		AudioServer *audio_server = AudioServer::get_singleton();
		REQUIRE(audio_server != nullptr);
		audio_server->add_bus();
		audio_server->set_bus_name(1, "Music");
		audio_server->set_bus_volume_db(1, -6.0);
		REQUIRE(server != nullptr);
		server->clear_records(); // Reading keeps the records of buses that are gone.
		server->read_from_engine();
		REQUIRE_FALSE(server->is_bus_mute("Music"));
		REQUIRE_FALSE(server->is_dirty());
	}
	~TestSetup() {
		server->set_apply_mode(SettingsServer::APPLY_MODE_IMMEDIATE);
		server->set_store_mute(true);
		server->set_file_path(String());
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", true);
	}
};

struct ErrorCollector {
	Vector<String> messages;
	ErrorHandlerList handler;

	static void collect(void *p_self, const char *, const char *, int, const char *p_error, const char *p_message, bool, ErrorHandlerType) {
		static_cast<ErrorCollector *>(p_self)->messages.push_back(String::utf8(p_error) + String::utf8(p_message));
	}
	ErrorCollector() {
		handler.errfunc = collect;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ErrorCollector() { remove_error_handler(&handler); }
};

// Reads what a screen reader gets.
class NamedMuteButton : public AudioBusMuteButton {
public:
	String read_name() const { return _get_accessibility_name(); }
};

static AudioBusMuteButton *add_button(const StringName &p_bus) {
	AudioBusMuteButton *button = memnew(AudioBusMuteButton);
	button->set_bus_name(p_bus);
	SceneTree::get_singleton()->get_root()->add_child(button);
	return button;
}

static void free_from_tree(Node *p_node) {
	SceneTree::get_singleton()->get_root()->remove_child(p_node);
	memdelete(p_node);
}

static void next_frame() {
	SceneTree::get_singleton()->process(0.0);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-1: a click mutes the bus, the next one unmutes it, the volume stays") {
	TestSetup setup;
	const AudioServer *audio_server = AudioServer::get_singleton();
	AudioBusMuteButton *button = add_button("Music");
	SIGNAL_WATCH(button, "toggled");

	button->press();
	CHECK(audio_server->is_bus_mute(1));
	CHECK(button->is_pressed());
	SIGNAL_CHECK("toggled", { { true } });

	button->press();
	CHECK_FALSE(audio_server->is_bus_mute(1));
	CHECK_FALSE(button->is_pressed());
	SIGNAL_CHECK("toggled", { { false } });

	button->set_pressed(true); // A script does the same as a click.
	CHECK(audio_server->is_bus_mute(1));
	SIGNAL_CHECK("toggled", { { true } });

	CHECK_FALSE(audio_server->is_bus_mute(0));
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(-6.0));

	button->set_toggle_mode(false); // Unmutes once, after that it is a plain button.
	CHECK_FALSE(audio_server->is_bus_mute(1));
	button->press();
	CHECK_FALSE(audio_server->is_bus_mute(1));

	SIGNAL_UNWATCH(button, "toggled");
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-2: without a choice it is the bus Master") {
	TestSetup setup;
	AudioBusMuteButton *button = memnew(AudioBusMuteButton);
	CHECK(button->get_bus_name() == StringName("Master"));
	CHECK(button->is_store());
	CHECK(button->is_toggle_mode());
	SceneTree::get_singleton()->get_root()->add_child(button);
	button->press();
	CHECK(AudioServer::get_singleton()->is_bus_mute(0));
	CHECK_FALSE(AudioServer::get_singleton()->is_bus_mute(1));
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-3: the button follows a script, a slider, a second button and a new layout") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	const Ref<AudioBusLayout> layout = audio_server->generate_bus_layout();
	audio_server->set_bus_mute(1, true);
	const Ref<AudioBusLayout> muted_layout = audio_server->generate_bus_layout();
	AudioBusMuteButton *button = add_button("Music");
	CHECK(button->is_pressed()); // Read when it enters the tree.
	SIGNAL_WATCH(button, "toggled");

	audio_server->set_bus_mute(1, false);
	next_frame();
	CHECK_FALSE(button->is_pressed());

	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	slider->set_bus_name("Music");
	slider->set_mute_on_zero(true);
	SceneTree::get_singleton()->get_root()->add_child(slider);
	slider->set_value(0.0);
	next_frame();
	CHECK(button->is_pressed());
	slider->set_value(50.0);
	next_frame();
	CHECK_FALSE(button->is_pressed());

	AudioBusMuteButton *second = add_button("Music");
	second->press();
	next_frame();
	CHECK(button->is_pressed());

	audio_server->set_bus_layout(layout);
	next_frame();
	CHECK_FALSE(button->is_pressed());
	audio_server->set_bus_layout(muted_layout);
	next_frame();
	CHECK(button->is_pressed());

	button->set_bus_name("Master"); // Another bus: shown at once, the old one stays muted.
	CHECK_FALSE(button->is_pressed());
	CHECK(audio_server->is_bus_mute(1));

	button->set_pressed_no_signal(true); // Only the picture, and the next frame takes it back.
	next_frame();
	CHECK_FALSE(button->is_pressed());
	CHECK_FALSE(audio_server->is_bus_mute(0));

	SIGNAL_CHECK_FALSE("toggled");
	SIGNAL_UNWATCH(button, "toggled");
	free_from_tree(second);
	free_from_tree(slider);
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-4: the button follows while the game is paused") {
	TestSetup setup;
	AudioBusMuteButton *button = add_button("Music");
	SceneTree::get_singleton()->set_pause(true);
	AudioServer::get_singleton()->set_bus_mute(1, true);
	next_frame();
	CHECK(button->is_pressed());
	SceneTree::get_singleton()->set_pause(false);
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-5: the choice is back after a restart, not without store") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	const String path = TestUtils::get_temp_path("audio_bus_mute_button.ini");
	setup.server->set_file_path(path);
	AudioBusMuteButton *button = add_button("Music");

	button->set_store(false);
	button->press();
	CHECK(audio_server->is_bus_mute(1));
	CHECK_FALSE(setup.server->is_bus_mute("Music"));
	button->press();
	CHECK_FALSE(audio_server->is_bus_mute(1));

	button->set_store(true);
	button->press();
	CHECK(setup.server->is_bus_mute("Music"));
	CHECK(setup.server->save() == OK);

	// The restart: the layout is not muted, then a new server reads the file, as at the start of a game.
	audio_server->set_bus_mute(1, false);
	AudioBusSettingsServer *restarted = memnew(AudioBusSettingsServer);
	restarted->set_file_path(path);
	next_frame();
	CHECK_FALSE(button->is_pressed());
	restarted->startup();
	next_frame();
	CHECK(audio_server->is_bus_mute(1));
	CHECK(button->is_pressed());
	memdelete(restarted);

	// A bus that the project does not save works all the same.
	setup.server->set_store_mute(false);
	button->press();
	CHECK_FALSE(audio_server->is_bus_mute(1));
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-6: with Apply and Cancel the new choice is shown at once") {
	TestSetup setup;
	const AudioServer *audio_server = AudioServer::get_singleton();
	setup.server->set_apply_mode(SettingsServer::APPLY_MODE_MANUAL);
	AudioBusMuteButton *button = add_button("Music");

	button->press();
	next_frame();
	CHECK(button->is_pressed());
	CHECK_FALSE(audio_server->is_bus_mute(1)); // Waits for apply().

	setup.server->revert();
	next_frame();
	CHECK_FALSE(button->is_pressed());

	button->press();
	button->press(); // Back to the applied state: nothing waits.
	CHECK_FALSE(button->is_pressed());
	CHECK_FALSE(setup.server->is_dirty());

	button->press();
	CHECK(setup.server->apply() == OK);
	next_frame();
	CHECK(button->is_pressed());
	CHECK(audio_server->is_bus_mute(1));
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-7: a click works when a script changed the bus past the settings") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	AudioBusMuteButton *button = add_button("Music");
	for (SettingsServer::ApplyMode mode : { SettingsServer::APPLY_MODE_IMMEDIATE, SettingsServer::APPLY_MODE_MANUAL }) {
		setup.server->set_apply_mode(mode);
		audio_server->set_bus_mute(1, true);
		CHECK_FALSE(setup.server->is_bus_mute("Music"));
		next_frame();
		CHECK(button->is_pressed());
		button->press();
		CHECK_FALSE(audio_server->is_bus_mute(1));
		CHECK_FALSE(button->is_pressed());
	}
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-7: a waiting volume does not hide a mute from a script") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	setup.server->set_apply_mode(SettingsServer::APPLY_MODE_MANUAL);
	audio_server->add_bus(); // After the settings were read: a bus without an applied record.
	audio_server->set_bus_name(2, "Effects");
	AudioBusMuteButton *button = add_button("Effects");
	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	slider->set_bus_name("Effects");
	SceneTree::get_singleton()->get_root()->add_child(slider);
	slider->set_value(50.0);
	CHECK(setup.server->is_dirty()); // The volume waits for apply().
	next_frame();
	CHECK_FALSE(button->is_pressed());

	audio_server->set_bus_mute(2, true);
	next_frame();
	CHECK(button->is_pressed());
	button->press();
	CHECK_FALSE(audio_server->is_bus_mute(2));
	CHECK_FALSE(button->is_pressed());

	button->press(); // This mute waits.
	next_frame();
	CHECK(button->is_pressed());
	CHECK_FALSE(audio_server->is_bus_mute(2));
	setup.server->revert();
	next_frame();
	CHECK_FALSE(button->is_pressed());

	free_from_tree(slider);
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-8: a missing bus warns, a click gives an error and mutes nothing") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	AudioBusMuteButton *button = add_button("Musik");
	button->set_name("Mute");
	PackedStringArray warnings = button->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "The project has no audio bus \"Musik\".");
	SIGNAL_WATCH(button, "toggled");
	{
		ErrorCollector errors;
		ERR_PRINT_OFF;
		button->press();
		ERR_PRINT_ON;
		REQUIRE(errors.messages.size() == 1);
		CHECK(errors.messages[0] == "There is no audio bus \"Musik\", so the button \"Mute\" does nothing.");
	}
	SIGNAL_CHECK("toggled", { { true } });
	CHECK_FALSE(button->is_pressed());
	CHECK_FALSE(audio_server->is_bus_mute(0));
	CHECK_FALSE(audio_server->is_bus_mute(1));

	button->set_store(false); // The settings would warn about the old name.
	audio_server->set_bus_name(1, "Musik"); // The bus is back.
	CHECK(button->get_configuration_warnings().is_empty());
	button->press();
	CHECK(button->is_pressed());
	CHECK(audio_server->is_bus_mute(1));
	audio_server->set_bus_name(1, "Music"); // And renamed: it counts as missing.
	next_frame();
	CHECK_FALSE(button->is_pressed());
	CHECK(audio_server->is_bus_mute(1));

	button->set_bus_name(StringName());
	warnings = button->get_configuration_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "No audio bus is set, so the button does nothing.");
	{
		ErrorCollector errors;
		ERR_PRINT_OFF;
		button->press();
		ERR_PRINT_ON;
		REQUIRE(errors.messages.size() == 1);
		CHECK(errors.messages[0] == "There is no audio bus \"\", so the button \"Mute\" does nothing.");
	}
	CHECK_FALSE(button->is_pressed());
	CHECK_FALSE(audio_server->is_bus_mute(0));
	SIGNAL_UNWATCH(button, "toggled");
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-9: a scene saves no state and mutes nothing while it loads") {
	TestSetup setup;
	AudioBusMuteButton *button = memnew(AudioBusMuteButton);
	List<PropertyInfo> properties;
	button->get_property_list(&properties);
	int found = 0;
	for (const PropertyInfo &property : properties) {
		if (property.name == "button_pressed" || property.name == "icon") {
			found++;
			CHECK(property.usage == PROPERTY_USAGE_NONE);
		} else if (property.name == "bus_name" || property.name == "store") {
			found++;
			CHECK((property.usage & PROPERTY_USAGE_DEFAULT) == PROPERTY_USAGE_DEFAULT);
		}
	}
	CHECK(found == 4);
	button->set_bus_name("Music");
	button->set_pressed(true); // As a scene file written by hand could do.
	CHECK_FALSE(AudioServer::get_singleton()->is_bus_mute(1));
	memdelete(button);
}

#ifdef DEBUG_ENABLED
// Release builds keep no argument names.
TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] The setters name their argument as the class page does") {
	for (const StringName &method : { StringName("set_bus_name"), StringName("set_store") }) {
		MethodInfo info;
		REQUIRE(ClassDB::get_method_info("AudioBusMuteButton", method, &info));
		REQUIRE(info.arguments.size() == 1);
		CHECK(info.arguments[0].name == "value");
	}
}
#endif // DEBUG_ENABLED

#ifdef TOOLS_ENABLED
// An export template has no editor hint to set.
TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-9: in the editor the button changes no bus and shows sound on") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	Engine::get_singleton()->set_editor_hint(true);
	AudioBusMuteButton *button = add_button("Music");
	button->press();
	CHECK_FALSE(audio_server->is_bus_mute(1));
	CHECK_FALSE(button->is_pressed());
	audio_server->set_bus_mute(1, true);
	SceneTree::get_singleton()->emit_signal(SNAME("process_frame"));
	CHECK_FALSE(button->is_pressed());
	free_from_tree(button);
	Engine::get_singleton()->set_editor_hint(false);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-10: gamepad A switches exactly once, without and with A in ui_accept") {
	TestSetup setup;
	const AudioServer *audio_server = AudioServer::get_singleton();
	Window *root = SceneTree::get_singleton()->get_root();
	AudioBusMuteButton *button = add_button("Music");
	button->grab_focus();
	Ref<InputEventJoypadButton> press;
	press.instantiate();
	press->set_button_index(JoyButton::A);
	press->set_pressed(true);
	const Ref<InputEventJoypadButton> release = press->duplicate();
	release->set_pressed(false);
	Ref<InputEventJoypadButton> any_a; // As the project settings save it: for every gamepad.
	any_a.instantiate();
	any_a->set_button_index(JoyButton::A);
	any_a->set_device(InputMap::ALL_DEVICES);
	REQUIRE_FALSE(press->is_action("ui_accept", true));

	for (const bool in_ui_accept : { false, true }) {
		CAPTURE(in_ui_accept);
		if (in_ui_accept) {
			InputMap::get_singleton()->action_add_event("ui_accept", any_a);
			CHECK(press->is_action("ui_accept", true));
		}
		for (const bool with_shortcut : { false, true }) {
			CAPTURE(with_shortcut);
			Ref<Shortcut> shortcut;
			if (with_shortcut) {
				shortcut.instantiate();
				shortcut->set_events({ any_a });
			}
			button->set_shortcut(shortcut);
			SIGNAL_WATCH(button, "toggled");
			root->push_input(press);
			CHECK_FALSE(audio_server->is_bus_mute(1)); // As a click: on the release.
			root->push_input(release);
			CHECK(audio_server->is_bus_mute(1));
			CHECK(button->is_pressed());
			SIGNAL_CHECK("toggled", { { true } });
			root->push_input(press);
			root->push_input(release);
			CHECK_FALSE(audio_server->is_bus_mute(1));
			CHECK_FALSE(button->is_pressed());
			SIGNAL_CHECK("toggled", { { false } });
			SIGNAL_UNWATCH(button, "toggled");
		}
	}
	InputMap::get_singleton()->action_erase_event("ui_accept", any_a);

	button->set_disabled(true);
	root->push_input(press);
	root->push_input(release);
	CHECK_FALSE(audio_server->is_bus_mute(1));
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] With expand_icon, the picture has as many pixels as it is shown with") {
	TestSetup setup;
	AudioBusMuteButton *button = add_button("Music");
	button->set_custom_minimum_size(Size2(44, 44));
	next_frame();
	CHECK(button->get_button_icon() == button->get_theme_icon("unmuted"));

	button->set_expand_icon(true);
	next_frame();
	REQUIRE(button->get_size() == Size2(44, 44));
	for (const bool muted : { false, true }) {
		CAPTURE(muted);
		button->set_pressed(muted);
		next_frame();
		const Ref<DPITexture> icon = button->get_button_icon();
		REQUIRE(icon.is_valid());
		CHECK(icon->get_source() == Ref<DPITexture>(button->get_theme_icon(muted ? "muted" : "unmuted"))->get_source());
		CHECK(icon->get_image()->get_size() == Size2i(36, 36)); // 44 px without the 4 px of the frame on each side.
		CHECK(icon->get_size() == Size2(16, 16)); // The layout does not change.
	}

	button->set_custom_minimum_size(Size2(72, 72)); // It follows a new size.
	next_frame();
	CHECK(button->get_button_icon()->get_image()->get_size() == Size2i(64, 64));

	Ref<PlaceholderTexture2D> own_muted; // Not an SVG: stays as it is.
	own_muted.instantiate();
	own_muted->set_size(Size2(16, 16));
	button->add_theme_icon_override("muted", own_muted);
	next_frame();
	CHECK(button->get_button_icon() == own_muted);
	button->remove_theme_icon_override("muted");

	button->set_expand_icon(false);
	next_frame();
	CHECK(button->get_button_icon() == button->get_theme_icon("muted"));
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-12: own pictures for one button and for a theme") {
	TestSetup setup;
	AudioBusMuteButton *button = add_button("Music");
	const Ref<Texture2D> unmuted = button->get_theme_icon("unmuted");
	const Ref<Texture2D> muted = button->get_theme_icon("muted");
	REQUIRE(unmuted.is_valid());
	REQUIRE(muted.is_valid());
	CHECK(unmuted != muted);
	CHECK(button->get_button_icon() == unmuted);
	button->press();
	CHECK(button->get_button_icon() == muted);

	Ref<PlaceholderTexture2D> theme_muted;
	theme_muted.instantiate();
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_icon("muted", "AudioBusMuteButton", theme_muted);
	button->set_theme(theme);
	CHECK(button->get_button_icon() == theme_muted);

	Ref<PlaceholderTexture2D> own_unmuted;
	own_unmuted.instantiate();
	button->add_theme_icon_override("unmuted", own_unmuted);
	CHECK(button->get_button_icon() == theme_muted);
	AudioServer::get_singleton()->set_bus_mute(1, false); // From outside, the picture follows too.
	next_frame();
	CHECK(button->get_button_icon() == own_unmuted);
	free_from_tree(button);
}

TEST_CASE("[SceneTree][Audio][AudioBusMuteButton] REQ-13: the name for a screen reader") {
	TestSetup setup;
	NamedMuteButton *button = memnew(NamedMuteButton);
	button->set_bus_name("Music");
	SceneTree::get_singleton()->get_root()->add_child(button);
	CHECK(button->read_name() == "Mute Music");
	button->press();
	CHECK(button->read_name() == "Mute Music"); // The state is the pressed button, not the name.

	TranslationServer *translation_server = TranslationServer::get_singleton();
	const String old_locale = translation_server->get_locale();
	Ref<Translation> translation;
	translation.instantiate();
	translation->set_locale("de");
	translation->add_message("Mute %s", "%s stumm");
	translation->add_message("Music", "Musik");
	translation->add_message("No sound", "Kein Ton");
	translation_server->add_translation(translation);
	translation_server->set_locale("de");
	CHECK(button->read_name() == "Musik stumm");
	button->set_tooltip_text("No sound");
	CHECK(button->read_name() == "Kein Ton");
	translation_server->set_locale(old_locale);
	translation_server->remove_translation(translation);

	button->set_text("Quiet");
	CHECK(button->read_name() == "Quiet");
	button->set_text("");
	button->set_accessibility_name("Silence");
	CHECK(button->read_name() == "Silence");
	free_from_tree(button);
}

} // namespace TestAudioBusMuteButton
