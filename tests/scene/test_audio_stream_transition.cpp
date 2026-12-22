/**************************************************************************/
/*  test_audio_stream_transition.cpp                                      */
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

TEST_FORCE_LINK(test_audio_stream_transition)

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/math/math_funcs.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestAudioStreamTransition {

// Keeps the text of the last error while it lives. The console stays quiet.
struct ErrorText {
	ErrorHandlerList handler;
	String text;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorText *>(p_self)->text = String::utf8(p_message);
	}

	String take() {
		const String taken = text;
		text = String();
		return taken;
	}

	ErrorText() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}

	~ErrorText() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static uint32_t get_usage(const Ref<AudioStreamTransition> &p_transition, const String &p_name) {
	List<PropertyInfo> properties;
	p_transition->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == p_name) {
			return property.usage;
		}
	}
	return 0;
}

TEST_CASE("[AudioStreamTransition] Defaults and constants (REQ-1, REQ-5)") {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	CHECK(transition->get_mode() == AudioStreamTransition::MODE_CROSSFADE);
	CHECK(transition->get_curve() == AudioMixerServer::FADE_CURVE_EQUAL_POWER);
	CHECK(transition->get_fade_out_duration() == 1.0f);
	CHECK(transition->get_fade_in_duration() == 1.0f);

	CHECK(int(AudioStreamTransition::MODE_CUT) == 0);
	CHECK(int(AudioStreamTransition::MODE_CROSSFADE) == 1);
	CHECK(int(AudioStreamTransition::MODE_FADE_OUT_IN) == 2);
	CHECK(int(AudioStreamTransition::MODE_MAX) == 3);
}

TEST_CASE("[AudioStreamTransition] The two times are separate values, 0 is allowed (REQ-5)") {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	transition->set_fade_out_duration(1.5f);
	transition->set_fade_in_duration(0.0f);
	CHECK(transition->get_fade_out_duration() == 1.5f);
	CHECK(transition->get_fade_in_duration() == 0.0f);

	transition->set_fade_out_duration(0.0f);
	transition->set_fade_in_duration(2.0f);
	CHECK(transition->get_fade_out_duration() == 0.0f);
	CHECK(transition->get_fade_in_duration() == 2.0f);
}

TEST_CASE("[AudioStreamTransition] Saves only values that differ from the default (REQ-1)") {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	transition->set_mode(AudioStreamTransition::MODE_FADE_OUT_IN);
	transition->set_fade_in_duration(2.0f);

	const String path = TestUtils::get_temp_path("audio_stream_transition.tres");
	REQUIRE(ResourceSaver::save(transition, path) == OK);
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.begins_with("[gd_resource type=\"AudioStreamTransition\""));
	CHECK(text.get_slice("[resource]", 1).strip_edges() == "mode = 2\nfade_in_duration = 2.0");

	Ref<AudioStreamTransition> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_mode() == AudioStreamTransition::MODE_FADE_OUT_IN);
	CHECK(loaded->get_curve() == AudioMixerServer::FADE_CURVE_EQUAL_POWER);
	CHECK(loaded->get_fade_out_duration() == 1.0f);
	CHECK(loaded->get_fade_in_duration() == 2.0f);
}

TEST_CASE("[AudioStreamTransition] A cut hides the times and the curve, they stay saved (REQ-19)") {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	transition->set_fade_out_duration(1.5f);
	transition->set_fade_in_duration(2.0f);
	transition->set_curve(AudioMixerServer::FADE_CURVE_LINEAR);

	const Vector<String> unused_by_cut = { "fade_out_duration", "fade_in_duration", "curve" };
	for (const AudioStreamTransition::Mode mode : { AudioStreamTransition::MODE_CROSSFADE, AudioStreamTransition::MODE_FADE_OUT_IN }) {
		transition->set_mode(mode);
		for (const String &name : unused_by_cut) {
			CHECK_MESSAGE((get_usage(transition, name) & PROPERTY_USAGE_EDITOR) != 0, name);
		}
	}

	SIGNAL_WATCH(*transition, "property_list_changed");
	transition->set_mode(AudioStreamTransition::MODE_CUT);
	Array emissions;
	emissions.push_back(Array());
	SIGNAL_CHECK("property_list_changed", emissions);
	SIGNAL_UNWATCH(*transition, "property_list_changed");
	CHECK((get_usage(transition, "mode") & PROPERTY_USAGE_EDITOR) != 0);
	for (const String &name : unused_by_cut) {
		CHECK_MESSAGE((get_usage(transition, name) & PROPERTY_USAGE_EDITOR) == 0, name);
		CHECK_MESSAGE((get_usage(transition, name) & PROPERTY_USAGE_STORAGE) != 0, name);
	}

	const String path = TestUtils::get_temp_path("audio_stream_transition_cut.tres");
	REQUIRE(ResourceSaver::save(transition, path) == OK);
	Ref<AudioStreamTransition> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_mode() == AudioStreamTransition::MODE_CUT);
	CHECK(loaded->get_fade_out_duration() == 1.5f);
	CHECK(loaded->get_fade_in_duration() == 2.0f);
	CHECK(loaded->get_curve() == AudioMixerServer::FADE_CURVE_LINEAR);
}

TEST_CASE("[AudioStreamTransition] Each change emits changed") {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	Array emissions;
	emissions.push_back(Array());

	SIGNAL_WATCH(*transition, "changed");
	transition->set_mode(AudioStreamTransition::MODE_FADE_OUT_IN);
	SIGNAL_CHECK("changed", emissions);
	transition->set_fade_out_duration(1.5f);
	SIGNAL_CHECK("changed", emissions);
	transition->set_fade_in_duration(0.0f);
	SIGNAL_CHECK("changed", emissions);
	transition->set_curve(AudioMixerServer::FADE_CURVE_EASE_IN);
	SIGNAL_CHECK("changed", emissions);
	SIGNAL_UNWATCH(*transition, "changed");
}

TEST_CASE("[AudioStreamTransition] Invalid values give an error and change nothing") {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	transition->set_fade_out_duration(1.5f);
	transition->set_fade_in_duration(2.0f);

	SIGNAL_WATCH(*transition, "changed");
	{
		ErrorText error;
		transition->set_fade_out_duration(-1.0f);
		CHECK(error.take() == "The fade out cannot take a negative time: -1 s. Nothing changed.");
		transition->set_fade_in_duration(-0.5f);
		CHECK(error.take() == "The fade in cannot take a negative time: -0.5 s. Nothing changed.");
		transition->set_fade_out_duration(float(Math::NaN));
		CHECK_FALSE(error.take().is_empty());
		transition->set_fade_in_duration(float(Math::NaN));
		CHECK_FALSE(error.take().is_empty());
		transition->set("mode", 7);
		CHECK(error.take() == "Unknown mode: 7. Nothing changed.");
		transition->set("mode", int(AudioStreamTransition::MODE_MAX));
		CHECK(error.take() == "Unknown mode: 3. Nothing changed.");
		transition->set("mode", -1);
		CHECK(error.take() == "Unknown mode: -1. Nothing changed.");
		transition->set("curve", 7);
		CHECK(error.take() == "Unknown curve: 7. Nothing changed.");
		transition->set("curve", 4);
		CHECK(error.take() == "Unknown curve: 4. Nothing changed.");
		transition->set("curve", -1);
		CHECK(error.take() == "Unknown curve: -1. Nothing changed.");
	}
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(*transition, "changed");

	CHECK(transition->get_mode() == AudioStreamTransition::MODE_CROSSFADE);
	CHECK(transition->get_curve() == AudioMixerServer::FADE_CURVE_EQUAL_POWER);
	CHECK(transition->get_fade_out_duration() == 1.5f);
	CHECK(transition->get_fade_in_duration() == 2.0f);
}

} // namespace TestAudioStreamTransition
