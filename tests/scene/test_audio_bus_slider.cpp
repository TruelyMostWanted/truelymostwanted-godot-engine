/**************************************************************************/
/*  test_audio_bus_slider.cpp                                             */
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

TEST_FORCE_LINK(test_audio_bus_slider)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "scene/gui/audio_bus_slider.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "servers/audio/audio_server.h"
#include "servers/settings/audio_bus_settings_server.h"

namespace TestAudioBusSlider {

// "[SceneTree][Audio]" in the name: the test runner creates a SceneTree and an AudioServer with the dummy
// driver (bus "Master") per test case. The settings server is the one of the test program, shared by all
// tests: each test starts without the records of the one before.
struct TestSetup {
	TestSetup() {
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", false);
		AudioServer *audio_server = AudioServer::get_singleton();
		REQUIRE(audio_server != nullptr);
		audio_server->add_bus();
		audio_server->set_bus_name(1, "Music");
		audio_server->set_bus_volume_db(1, -6.0);
		AudioBusSettingsServer *server = AudioBusSettingsServer::get_singleton();
		REQUIRE(server != nullptr);
		server->clear_records(); // Reading keeps the records of buses that are gone.
		server->read_from_engine();
	}
	~TestSetup() {
		ProjectSettings::get_singleton()->set_setting("settings/general/autosave", true);
	}
};

// Range emits value_changed only inside the tree: a slider must be in the tree to reach its bus.
static void add_to_tree(Node *p_slider) {
	SceneTree::get_singleton()->get_root()->add_child(p_slider);
}

static void free_from_tree(Node *p_slider) {
	SceneTree::get_singleton()->get_root()->remove_child(p_slider);
	memdelete(p_slider);
}

TEST_CASE("[SceneTree][Audio][AudioBusSlider] The ranges follow the display mode") {
	TestSetup setup;
	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	CHECK(slider->get_display_mode() == AudioBusHSlider::DISPLAY_LINEAR);
	CHECK(slider->get_min() == 0.0);
	CHECK(slider->get_max() == 100.0);
	CHECK(slider->is_store());
	CHECK_FALSE(slider->is_mute_on_zero());
	slider->set_display_mode(AudioBusHSlider::DISPLAY_DECIBEL);
	CHECK(slider->get_min() == -80.0);
	CHECK(slider->get_max() == 24.0);
	memdelete(slider);
}

TEST_CASE("[Audio][AudioBusSlider] Linear and decibel mapping") {
	using Impl = AudioBusSliderImpl;
	CHECK(Impl::value_to_db(Impl::DISPLAY_LINEAR, 100.0) == doctest::Approx(0.0));
	CHECK(Impl::value_to_db(Impl::DISPLAY_LINEAR, 50.0) == doctest::Approx(-6.0206));
	CHECK(Impl::value_to_db(Impl::DISPLAY_LINEAR, 0.0) == doctest::Approx(-80.0));
	CHECK(Impl::value_to_db(Impl::DISPLAY_DECIBEL, -12.5) == doctest::Approx(-12.5));
	CHECK(Impl::value_to_db(Impl::DISPLAY_DECIBEL, 100.0) == doctest::Approx(24.0));
	CHECK(Impl::db_to_value(Impl::DISPLAY_LINEAR, 0.0) == doctest::Approx(100.0));
	CHECK(Impl::db_to_value(Impl::DISPLAY_LINEAR, 12.0) == doctest::Approx(100.0)); // Louder than 0 dB shows 100 %.
	CHECK(Impl::db_to_value(Impl::DISPLAY_LINEAR, -80.0) == doctest::Approx(0.0));
	CHECK(Impl::db_to_value(Impl::DISPLAY_DECIBEL, -6.0) == doctest::Approx(-6.0));
}

TEST_CASE("[SceneTree][Audio][AudioBusSlider] A slider sets the volume of its bus; the vertical slider is the same") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	slider->set_bus_name("Music");
	slider->set_store(false);
	add_to_tree(slider); // Reads -6 dB: 50 %.
	slider->set_value(25.0);
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(-12.0412).epsilon(0.001));
	CHECK(audio_server->get_bus_volume_db(0) == doctest::Approx(0.0)); // Other buses are untouched.
	slider->set_display_mode(AudioBusHSlider::DISPLAY_DECIBEL);
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(-12.0412).epsilon(0.001)); // Switching the mode keeps the bus.
	slider->set_value(-20.0);
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(-20.0));
	free_from_tree(slider);

	AudioBusVSlider *vertical = memnew(AudioBusVSlider);
	vertical->set_bus_name("Music");
	vertical->set_store(false);
	add_to_tree(vertical);
	vertical->set_value(100.0);
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(0.0));
	free_from_tree(vertical);
}

TEST_CASE("[SceneTree][Audio][AudioBusSlider] Switching the display mode does not change the bus") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	slider->set_bus_name("Music");
	slider->set_store(false);
	add_to_tree(slider);
	slider->set_value(50.0);
	const double db = audio_server->get_bus_volume_db(1);
	slider->set_display_mode(AudioBusHSlider::DISPLAY_DECIBEL); // 50 would clamp to 24 dB.
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(db));
	CHECK(slider->get_value() == doctest::Approx(db).epsilon(0.02));
	slider->set_display_mode(AudioBusHSlider::DISPLAY_LINEAR); // -6 dB would clamp to 0 %.
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(db));
	CHECK(slider->get_value() == doctest::Approx(50.0));
	free_from_tree(slider);
}

TEST_CASE("[SceneTree][Audio][AudioBusSlider] Loading a decibel slider does not change the bus") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	audio_server->set_bus_volume_db(1, 0.0);
	// Order of a saved scene: value, bus_name, display_mode.
	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	slider->set_value(100.0);
	slider->set_bus_name("Music");
	slider->set_display_mode(AudioBusHSlider::DISPLAY_DECIBEL);
	SceneTree::get_singleton()->get_root()->add_child(slider);
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(0.0));
	CHECK(slider->get_value() == doctest::Approx(0.0));
	SceneTree::get_singleton()->get_root()->remove_child(slider);
	memdelete(slider);
}

#ifdef TOOLS_ENABLED
// An export template has no editor hint to set.
TEST_CASE("[SceneTree][Audio][AudioBusSlider] In the editor the slider leaves the buses and its value alone") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	Engine::get_singleton()->set_editor_hint(true);
	slider->set_value(30.0);
	slider->set_bus_name("Music");
	add_to_tree(slider);
	CHECK(slider->get_value() == doctest::Approx(30.0)); // The saved value is not rewritten.
	slider->set_value(80.0);
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(-6.0));
	CHECK(AudioBusSettingsServer::get_singleton()->get_bus_volume_db("Music") == doctest::Approx(-6.0));
	free_from_tree(slider);
	Engine::get_singleton()->set_editor_hint(false);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][Audio][AudioBusSlider] With store the value goes through AudioBusSettingsServer") {
	TestSetup setup;
	AudioBusSettingsServer *server = AudioBusSettingsServer::get_singleton();
	REQUIRE(server != nullptr);
	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	slider->set_bus_name("Music");
	slider->set_display_mode(AudioBusHSlider::DISPLAY_DECIBEL);
	add_to_tree(slider);
	slider->set_value(-12.0);
	CHECK(server->get_bus_volume_db("Music") == doctest::Approx(-12.0));
	CHECK(AudioServer::get_singleton()->get_bus_volume_db(1) == doctest::Approx(-12.0));
	free_from_tree(slider);
}

TEST_CASE("[SceneTree][Audio][AudioBusSlider] Outside changes move the slider") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	AudioBusHSlider *first = memnew(AudioBusHSlider);
	AudioBusHSlider *second = memnew(AudioBusHSlider);
	for (AudioBusHSlider *slider : { first, second }) {
		slider->set_bus_name("Music");
		slider->set_display_mode(AudioBusHSlider::DISPLAY_DECIBEL);
		SceneTree::get_singleton()->get_root()->add_child(slider);
	}
	CHECK(first->get_value() == doctest::Approx(-6.0).epsilon(0.02)); // Read when entering the tree.

	audio_server->set_bus_volume_db(1, -30.0); // Code.
	audio_server->emit_signal(SNAME("bus_layout_changed"));
	CHECK(first->get_value() == doctest::Approx(-30.0));

	first->set_value(-10.0); // A second slider of the same bus, through the server.
	AudioBusSettingsServer::get_singleton()->set_bus_volume_db("Music", -10.0);
	CHECK(second->get_value() == doctest::Approx(-10.0));

	SceneTree::get_singleton()->get_root()->remove_child(first);
	SceneTree::get_singleton()->get_root()->remove_child(second);
	memdelete(first);
	memdelete(second);
}

TEST_CASE("[SceneTree][Audio][AudioBusSlider] An unknown or empty bus changes nothing and does not error") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	slider->set_bus_name("Nope");
	add_to_tree(slider);
	slider->set_value(10.0);
	CHECK(audio_server->get_bus_volume_db(0) == doctest::Approx(0.0));
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(-6.0));
	CHECK(slider->get_configuration_warnings().size() == 1);
	slider->set_bus_name(StringName());
	slider->set_value(20.0);
	CHECK(audio_server->get_bus_volume_db(1) == doctest::Approx(-6.0));
	CHECK(slider->get_configuration_warnings().is_empty());
	slider->toggle_mute(); // No bus: nothing.
	free_from_tree(slider);
}

TEST_CASE("[SceneTree][Audio][AudioBusSlider] mute_on_zero and toggle_mute") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	slider->set_bus_name("Music");
	slider->set_store(false);
	slider->set_mute_on_zero(true);
	add_to_tree(slider);
	slider->set_value(30.0);
	CHECK_FALSE(audio_server->is_bus_mute(1));
	slider->set_value(0.0);
	CHECK(audio_server->is_bus_mute(1));
	slider->set_value(30.0);
	CHECK_FALSE(audio_server->is_bus_mute(1));
	slider->toggle_mute();
	CHECK(audio_server->is_bus_mute(1));
	slider->set_value(40.0); // Muted by toggle_mute(): the slider leaves it.
	CHECK(audio_server->is_bus_mute(1));
	slider->toggle_mute();
	CHECK_FALSE(audio_server->is_bus_mute(1));
	free_from_tree(slider);
}

TEST_CASE("[SceneTree][Audio][AudioBusSlider] After a restart leaving zero unmutes the bus") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	for (const double start : { 0.0, 50.0 }) {
		// What a restart leaves: the stored volume and mute on the bus, and a new slider.
		AudioBusSettingsServer::get_singleton()->set_bus_volume_linear("Music", start / 100.0);
		AudioBusSettingsServer::get_singleton()->set_bus_mute("Music", true);
		AudioBusHSlider *slider = memnew(AudioBusHSlider);
		slider->set_bus_name("Music");
		slider->set_mute_on_zero(true);
		add_to_tree(slider);
		CHECK(slider->get_value() == doctest::Approx(start));
		CHECK(audio_server->is_bus_mute(1));
		slider->set_value(30.0);
		CHECK(audio_server->is_bus_mute(1) == (start > 0.0)); // Muted at 50: the player did it, it stays.
		free_from_tree(slider);
	}
}

TEST_CASE("[SceneTree][Audio][AudioBusSlider] toggle_mute works when the settings and the bus disagree") {
	TestSetup setup;
	AudioServer *audio_server = AudioServer::get_singleton();
	AudioBusSettingsServer *server = AudioBusSettingsServer::get_singleton();
	CHECK_FALSE(server->is_bus_mute("Music")); // Also reads the buses before the script changes one.
	AudioBusHSlider *slider = memnew(AudioBusHSlider);
	slider->set_bus_name("Music");
	add_to_tree(slider);
	audio_server->set_bus_mute(1, true); // A script, past the settings.
	slider->toggle_mute();
	CHECK_FALSE(audio_server->is_bus_mute(1));

	const SettingsServer::ApplyMode old_mode = server->get_apply_mode();
	server->set_apply_mode(SettingsServer::APPLY_MODE_MANUAL);
	slider->toggle_mute();
	CHECK(server->is_bus_mute("Music"));
	CHECK_FALSE(audio_server->is_bus_mute(1)); // Waits for apply().
	slider->toggle_mute();
	CHECK_FALSE(server->is_bus_mute("Music")); // Takes the waiting choice back.
	server->set_apply_mode(old_mode);
	free_from_tree(slider);
}

} // namespace TestAudioBusSlider
