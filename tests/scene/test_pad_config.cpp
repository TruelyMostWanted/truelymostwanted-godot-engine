/**************************************************************************/
/*  test_pad_config.cpp                                                   */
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

TEST_FORCE_LINK(test_pad_config)

#include "core/error/error_macros.h"
#include "core/input/input_event.h"
#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/resources/pad_config.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestPadConfig {

static Ref<PadConfig> make_config() {
	Ref<PadConfig> config;
	config.instantiate();
	return config;
}

static Array make_key_events(Key p_key) {
	Ref<InputEventKey> key;
	key.instantiate();
	key->set_physical_keycode(p_key);
	Array events;
	events.push_back(key);
	return events;
}

struct ErrorRecorder {
	ErrorHandlerList handler;
	Vector<String> messages;

	static void _record(void *p_self, const char *, const char *, int, const char *, const char *p_message, bool, ErrorHandlerType p_type) {
		if (p_type == ERR_HANDLER_ERROR) {
			static_cast<ErrorRecorder *>(p_self)->messages.push_back(String::utf8(p_message));
		}
	}

	ErrorRecorder() {
		handler.errfunc = _record;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

TEST_CASE("[PadConfig] REQ-27: A new config has no value set") {
	Ref<PadConfig> config = make_config();
	CHECK(config->get("text") == Variant(""));
	CHECK(config->get_icon().is_null());
	CHECK(config->get_shortcut().is_null());
	CHECK(config->get("color") == Variant(Color(0, 0, 0, 0)));
	CHECK(config->get("midi_note") == Variant(-1));
	CHECK(config->get("midi_channel") == Variant(-1));
}

TEST_CASE("[PadConfig] REQ-27: Every change emits changed") {
	Ref<PadConfig> config = make_config();
	SIGNAL_WATCH(config.ptr(), "changed");

	config->set_text("Rain");
	SIGNAL_CHECK("changed", Array({ {} }));
	CHECK(config->get_text() == "Rain");

	const Ref<Texture2D> icon = memnew(PlaceholderTexture2D);
	config->set_icon(icon);
	SIGNAL_CHECK("changed", Array({ {} }));
	CHECK(config->get_icon() == icon);

	Ref<Shortcut> shortcut;
	shortcut.instantiate();
	config->set_shortcut(shortcut);
	SIGNAL_CHECK("changed", Array({ {} }));
	CHECK(config->get_shortcut() == shortcut);

	config->set_color(Color(0.29, 0.56, 0.88));
	SIGNAL_CHECK("changed", Array({ {} }));
	CHECK(config->get_color() == Color(0.29, 0.56, 0.88));

	config->set_midi_note(39);
	SIGNAL_CHECK("changed", Array({ {} }));
	CHECK(config->get_midi_note() == 39);

	config->set_midi_channel(9);
	SIGNAL_CHECK("changed", Array({ {} }));
	CHECK(config->get_midi_channel() == 9);

	SIGNAL_UNWATCH(config.ptr(), "changed");
}

TEST_CASE("[PadConfig] REQ-27: A change inside the shortcut emits changed") {
	Ref<Shortcut> shortcut;
	shortcut.instantiate();
	Ref<PadConfig> config = make_config();
	config->set_shortcut(shortcut); // Without events: no error, still set.
	CHECK(config->get_shortcut() == shortcut);

	SIGNAL_WATCH(config.ptr(), "changed");
	shortcut->set_events(make_key_events(Key::R));
	SIGNAL_CHECK("changed", Array({ {} }));

	config->set_shortcut(Ref<Shortcut>());
	SIGNAL_CHECK("changed", Array({ {} }));
	shortcut->set_events(make_key_events(Key::T)); // No longer part of the config.
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(config.ptr(), "changed");
}

TEST_CASE("[PadConfig] REQ-27: The values stand in a file") {
	Ref<Shortcut> shortcut;
	shortcut.instantiate();
	shortcut->set_events(make_key_events(Key::R));
	Ref<PadConfig> config = make_config();
	config->set_text("Rain");
	config->set_shortcut(shortcut);
	config->set_color(Color(0.25, 0.5, 0.75));
	config->set_midi_note(39);
	config->set_midi_channel(0);

	const String path = TestUtils::get_temp_path("pad_config_rain.tres");
	REQUIRE(ResourceSaver::save(config, path) == OK);
	Ref<PadConfig> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	DirAccess::remove_absolute(path);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_text() == "Rain");
	CHECK(loaded->get_icon().is_null()); // Not set in the file.
	CHECK(loaded->get_color() == Color(0.25, 0.5, 0.75));
	CHECK(loaded->get_midi_note() == 39);
	CHECK(loaded->get_midi_channel() == 0);
	REQUIRE(loaded->get_shortcut().is_valid());
	REQUIRE(loaded->get_shortcut()->get_events().size() == 1);
	const Ref<InputEventKey> key = loaded->get_shortcut()->get_events()[0];
	REQUIRE(key.is_valid());
	CHECK(key->get_physical_keycode() == Key::R);

	SIGNAL_WATCH(loaded.ptr(), "changed");
	loaded->get_shortcut()->set_events(make_key_events(Key::T));
	SIGNAL_CHECK("changed", Array({ {} }));
	SIGNAL_UNWATCH(loaded.ptr(), "changed");
}

TEST_CASE("[PadConfig] REQ-33: A wrong MIDI note gives an error and the old value stays") {
	Ref<PadConfig> config = make_config();
	config->set_midi_note(0);
	CHECK(config->get_midi_note() == 0);
	config->set_midi_note(127);
	CHECK(config->get_midi_note() == 127);
	config->set_midi_note(39);

	SIGNAL_WATCH(config.ptr(), "changed");
	{
		ErrorRecorder errors;
		config->set_midi_note(128);
		CHECK(config->get_midi_note() == 39);
		config->set_midi_note(-2);
		CHECK(config->get_midi_note() == 39);
		REQUIRE(errors.messages.size() == 2);
		CHECK(errors.messages[0] == "The MIDI note 128 is not between 0 and 127. Use -1 for none.");
		CHECK(errors.messages[1] == "The MIDI note -2 is not between 0 and 127. Use -1 for none.");
	}
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(config.ptr(), "changed");

	config->set_midi_note(-1);
	CHECK(config->get_midi_note() == -1);
}

TEST_CASE("[PadConfig] REQ-33: A wrong MIDI channel gives an error and the old value stays") {
	Ref<PadConfig> config = make_config();
	config->set_midi_channel(0);
	CHECK(config->get_midi_channel() == 0);
	config->set_midi_channel(15);
	CHECK(config->get_midi_channel() == 15);
	config->set_midi_channel(9);

	SIGNAL_WATCH(config.ptr(), "changed");
	{
		ErrorRecorder errors;
		config->set_midi_channel(16);
		CHECK(config->get_midi_channel() == 9);
		config->set_midi_channel(-2);
		CHECK(config->get_midi_channel() == 9);
		REQUIRE(errors.messages.size() == 2);
		CHECK(errors.messages[0] == "The MIDI channel 16 is not between 0 and 15. Use -1 for any.");
		CHECK(errors.messages[1] == "The MIDI channel -2 is not between 0 and 15. Use -1 for any.");
	}
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(config.ptr(), "changed");

	config->set_midi_channel(-1);
	CHECK(config->get_midi_channel() == -1);
}

TEST_CASE("[PadConfig] REQ-34: The text is one entry of the translation list") {
	Ref<PadConfig> config = make_config();
	CHECK(config->has_method("get_translatable_strings")); // The editor asks by this name.
	CHECK(config->get_translatable_strings().is_empty());

	config->set_text("Rain");
	const Array strings = config->get_translatable_strings();
	REQUIRE(strings.size() == 1);
	const PackedStringArray entry = strings[0];
	REQUIRE(entry.size() == 1);
	CHECK(entry[0] == "Rain");
}

TEST_CASE("[PadConfig] REQ-21: The inspector offers MIDI notes by name and an empty entry") {
	const PackedStringArray notes = PadConfig::get_midi_note_hint("None").split(",");
	REQUIRE(notes.size() == 129);
	CHECK(notes[0] == "None:-1");
	CHECK(notes[1] == "0 (C-1)");
	CHECK(notes[37] == "36 (C2)");
	CHECK(notes[40] == "39 (D#2)");
	CHECK(notes[61] == "60 (C4)");
	CHECK(notes[128] == "127 (G9)");

	const PackedStringArray channels = PadConfig::get_midi_channel_hint("Any").split(",");
	REQUIRE(channels.size() == 17);
	CHECK(channels[0] == "Any:-1");
	CHECK(channels[1] == "0");
	CHECK(channels[16] == "15");

	// In the file, empty means that the pad decides.
	Ref<PadConfig> config;
	config.instantiate();
	List<PropertyInfo> properties;
	config->get_property_list(&properties);
	int found = 0;
	for (const PropertyInfo &property : properties) {
		if (property.name == "midi_note" || property.name == "midi_channel") {
			found++;
			CHECK(property.hint == PROPERTY_HINT_ENUM);
			CHECK(property.hint_string.begins_with("From Pad:-1,0"));
		}
	}
	CHECK(found == 2);
}

} // namespace TestPadConfig
