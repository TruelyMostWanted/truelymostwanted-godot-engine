/**************************************************************************/
/*  test_audio_stream_pad.cpp                                             */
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

TEST_FORCE_LINK(test_audio_stream_pad)

#include "core/config/engine.h"
#include "core/error/error_macros.h"
#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/audio_stream_pad.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_server.h"

namespace TestAudioStreamPad {

// Every `pressed` and `toggled` of the pads under test, and if the pad played at that moment.
struct Hit {
	String signal;
	Object *pad = nullptr;
	bool playing = false;
};
static Vector<Hit> hits;

static void _record(const String &p_signal, Object *p_pad) {
	hits.push_back({ p_signal, p_pad, Object::cast_to<AudioStreamPad>(p_pad)->is_playing() });
}
static void _on_pressed(Object *p_pad) {
	_record("pressed", p_pad);
}
static void _on_toggled(bool p_on, Object *p_pad) {
	_record(p_on ? "on" : "off", p_pad);
}

static Ref<AudioStreamWAV> make_sound() {
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	Vector<uint8_t> data;
	data.resize_initialized(44100 * 2 * 10); // 10 seconds of silence.
	wav->set_data(data);
	return wav;
}

// The names drum_1, drum_2 and rain with a sound, crash without one.
static Ref<SoundBank> make_bank() {
	TypedDictionary<StringName, AudioStream> sounds;
	sounds.set(StringName("drum_1"), make_sound());
	sounds.set(StringName("drum_2"), make_sound());
	sounds.set(StringName("rain"), make_sound());
	sounds.set(StringName("crash"), Variant());
	Ref<SoundBank> bank;
	bank.instantiate();
	bank->set_sounds(sounds);
	return bank;
}

static AudioStreamPad *make_pad(const Ref<SoundBank> &p_bank, const PackedStringArray &p_names, bool p_toggle = false) {
	AudioStreamPad *pad = memnew(AudioStreamPad);
	pad->set_sound_bank(p_bank);
	pad->set_sound_names(p_names);
	pad->set_toggle_mode(p_toggle);
	pad->connect(SceneStringName(pressed), callable_mp_static(&_on_pressed).bind(pad));
	pad->connect(SceneStringName(toggled), callable_mp_static(&_on_toggled).bind(pad));
	SceneTree::get_singleton()->get_root()->add_child(pad);
	hits.clear();
	return pad;
}

// A stream that is no WAV and tells its loop by `has_loop()`, as OGG and MP3 do.
class LoopStream : public AudioStream {
	GDSOFTCLASS(LoopStream, AudioStream);

public:
	virtual bool has_loop() const override { return true; }
};

// The players below the pad that have something to play, in the order they were made.
static Vector<AudioStreamPlayer *> get_players(const AudioStreamPad *p_pad) {
	Vector<AudioStreamPlayer *> players;
	for (int i = 0; i < p_pad->get_child_count(true); i++) {
		AudioStreamPlayer *player = Object::cast_to<AudioStreamPlayer>(p_pad->get_child(i, true));
		if (player && player->has_stream_playback()) {
			players.push_back(player);
		}
	}
	return players;
}

// The sound is over: the server has no playback anymore, the player notices it in the next frame.
static void end_sound(AudioStreamPlayer *p_player) {
	AudioServer::get_singleton()->stop_playback_stream(p_player->get_stream_playback());
	SceneTree::get_singleton()->process(0.01);
}

static void send_midi(int p_pitch, int p_velocity) {
	Ref<InputEventMIDI> midi;
	midi.instantiate();
	midi->set_message(MIDIMessage::NOTE_ON);
	midi->set_pitch(p_pitch);
	midi->set_velocity(p_velocity);
	SceneTree::get_singleton()->get_root()->push_input(midi);
}

struct ErrorRecorder {
	ErrorHandlerList handler;
	Vector<String> messages;

	static void _record_error(void *p_self, const char *, const char *, int, const char *p_error, const char *p_message, bool, ErrorHandlerType p_type) {
		if (p_type == ERR_HANDLER_ERROR) {
			const String message = String::utf8(p_message);
			static_cast<ErrorRecorder *>(p_self)->messages.push_back(message.is_empty() ? String::utf8(p_error) : message);
		}
	}

	ErrorRecorder() {
		handler.errfunc = _record_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

TEST_CASE("[SceneTree][Audio][AudioStreamPad] A new pad has the documented defaults, wrong values are refused") {
	AudioStreamPad *pad = memnew(AudioStreamPad);
	CHECK(Object::cast_to<Pad>(pad) != nullptr);
	CHECK(ClassDB::can_instantiate("AudioStreamPad"));
	CHECK(pad->get("bus") == Variant(StringName("Master")));
	CHECK(pad->get("max_polyphony") == Variant(4));
	CHECK(pad->get_sound_bank().is_null());
	CHECK(pad->get("sound_names") == Variant(PackedStringArray()));
	CHECK(pad->get("velocity_sensitive") == Variant(true));
	CHECK(double(pad->get("volume_db")) == doctest::Approx(0.0));
	CHECK_FALSE(bool(pad->call("is_playing")));

	pad->set_max_polyphony(2);
	pad->set_volume_db(-3.0f);
	{
		ErrorRecorder errors;
		pad->set_max_polyphony(0);
		pad->set_volume_db(NAN);
		CHECK(errors.messages.size() == 2);
	}
	CHECK(pad->get_max_polyphony() == 2);
	CHECK(pad->get_volume_db() == doctest::Approx(-3.0));
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-11: Many pads use one bank") {
	const Ref<SoundBank> bank = make_bank();
	AudioStreamPad *kick = make_pad(bank, { "drum_1" });
	AudioStreamPad *snare = make_pad(bank, { "drum_2" });
	kick->press();
	snare->press();
	REQUIRE(get_players(kick).size() == 1);
	REQUIRE(get_players(snare).size() == 1);
	CHECK(get_players(kick)[0]->get_stream() == Ref<AudioStream>(bank->get_sounds()[StringName("drum_1")]));
	CHECK(get_players(snare)[0]->get_stream() == Ref<AudioStream>(bank->get_sounds()[StringName("drum_2")]));

	// A new bank stops the pad, the same one does not.
	kick->set_sound_bank(bank);
	CHECK(kick->is_playing());
	kick->set_sound_bank(make_bank());
	CHECK_FALSE(kick->is_playing());
	CHECK(snare->is_playing());
	memdelete(kick);
	memdelete(snare);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-12, REQ-23: All names play before press() returns") {
	AudioStreamPad *pad = make_pad(make_bank(), { "drum_1", "drum_2" });
	pad->press();
	const Vector<AudioStreamPlayer *> players = get_players(pad);
	REQUIRE(players.size() == 2);
	CHECK(players[0]->is_playing());
	CHECK(players[1]->is_playing());
	CHECK(players[0]->get_name() == StringName("drum_1"));
	CHECK(players[1]->get_name() == StringName("drum_2"));
	CHECK(pad->get_child_count(false) == 0);
	REQUIRE(hits.size() == 1);
	CHECK(hits[0].signal == "pressed");
	CHECK(hits[0].playing);

	// Bus and names.
	pad->set_bus("Drums");
	CHECK(pad->get_bus() == StringName("Drums"));
	CHECK(players[0]->get_bus() == StringName("Master")); // There is no such bus.
	AudioServer *audio_server = AudioServer::get_singleton();
	const int bus = audio_server->get_bus_count();
	audio_server->add_bus();
	audio_server->set_bus_name(bus, "Drums");
	CHECK(players[0]->get_bus() == StringName("Drums"));
	CHECK(players[1]->get_bus() == StringName("Drums"));
	pad->press(); // Other players, made after the bus was set.
	REQUIRE(get_players(pad).size() == 4);
	CHECK(get_players(pad)[2]->get_bus() == StringName("Drums"));
	pad->set_bus("Master");
	CHECK(players[0]->get_bus() == StringName("Master"));
	pad->stop();
	pad->set_bus("Drums"); // Players that are used again.
	pad->press();
	CHECK(get_players(pad)[0]->get_bus() == StringName("Drums"));
	audio_server->remove_bus(bus);
	pad->set_sound_names({ "rain" });
	CHECK(get_players(pad).size() == 2); // Counts from the next press on.
	pad->press();
	REQUIRE(get_players(pad).size() == 3);
	CHECK(get_players(pad)[2]->get_name() == StringName("rain"));
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-12: No player gets the name of another sound") {
	AudioStreamPad *pad = make_pad(make_bank(), { "drum_1" });
	Node *child = memnew(Node); // A child of the scene keeps its name.
	child->set_name("rain");
	pad->add_child(child);

	pad->press();
	pad->press();
	Vector<AudioStreamPlayer *> players = get_players(pad);
	REQUIRE(players.size() == 2);
	CHECK(players[0]->get_name() == StringName("drum_1"));
	CHECK(players[1]->get_name() == StringName("drum_1 #2"));

	pad->set_sound_names({ "drum_2", "rain" });
	pad->press();
	players = get_players(pad);
	REQUIRE(players.size() == 4);
	CHECK(players[2]->get_name() == StringName("drum_2"));
	CHECK(players[3]->get_name() == StringName("rain #2"));

	// The players are used again and keep their names.
	const int child_count = pad->get_child_count(true);
	pad->stop();
	pad->press();
	CHECK(pad->get_child_count(true) == child_count);
	REQUIRE(get_players(pad).size() == 2);
	CHECK(get_players(pad)[0] == players[2]);
	CHECK(get_players(pad)[1] == players[3]);
	CHECK(players[2]->get_name() == StringName("drum_2"));
	CHECK(players[3]->get_name() == StringName("rain #2"));
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-13: A soft hit is quieter and does not change a loud one") {
	AudioStreamPad *pad = make_pad(make_bank(), { "drum_1" });
	pad->set_midi_note(36);
	const double soft_db = -5.9525; // Half the strength (64 of 127), about 6 dB less.

	send_midi(36, 127);
	send_midi(36, 64);
	Vector<AudioStreamPlayer *> players = get_players(pad);
	REQUIRE(players.size() == 2);
	CHECK(players[0]->get_volume_db() == doctest::Approx(0.0));
	CHECK(players[1]->get_volume_db() == doctest::Approx(soft_db));

	// The volume of the pad is heard at once, also after silence.
	pad->set_volume_db(-10.0f);
	CHECK(players[0]->get_volume_db() == doctest::Approx(-10.0));
	CHECK(players[1]->get_volume_db() == doctest::Approx(-10.0 + soft_db));
	pad->set_volume_db(Math::linear_to_db(0.0f));
	pad->set_volume_db(0.0f);
	CHECK(players[0]->get_volume_db() == doctest::Approx(0.0));
	CHECK(players[1]->get_volume_db() == doctest::Approx(soft_db));

	pad->set_velocity_sensitive(false);
	CHECK(players[1]->get_volume_db() == doctest::Approx(soft_db)); // Still rings as before.
	send_midi(36, 64);
	players = get_players(pad);
	REQUIRE(players.size() == 3);
	CHECK(players[2]->get_volume_db() == doctest::Approx(0.0));
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-14: Hits overlap up to the limit, one more stops the oldest") {
	AudioStreamPad *pad = make_pad(make_bank(), { "drum_1", "drum_2" });
	pad->set_max_polyphony(2);
	pad->press();
	const Ref<AudioStreamPlayback> first = get_players(pad)[0]->get_stream_playback();
	const Ref<AudioStreamPlayback> first_too = get_players(pad)[1]->get_stream_playback();
	pad->press();
	CHECK(get_players(pad).size() == 4);
	const Ref<AudioStreamPlayback> second = get_players(pad)[2]->get_stream_playback();
	CHECK(AudioServer::get_singleton()->is_playback_active(first));

	pad->press(); // Both sounds of the first hit stop together.
	CHECK(get_players(pad).size() == 4);
	CHECK_FALSE(AudioServer::get_singleton()->is_playback_active(first));
	CHECK_FALSE(AudioServer::get_singleton()->is_playback_active(first_too));
	CHECK(AudioServer::get_singleton()->is_playback_active(second));
	CHECK(hits.size() == 3);

	// 1 cuts each hit off with the next.
	pad->set_max_polyphony(1);
	pad->press();
	CHECK(get_players(pad).size() == 2);
	CHECK_FALSE(AudioServer::get_singleton()->is_playback_active(second));

	// With `toggle_mode` the limit has no effect, the hit from before rings on.
	pad->set_toggle_mode(true);
	pad->press();
	CHECK(pad->is_pressed());
	CHECK(get_players(pad).size() == 4);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-15: The first press starts the loop, the second stops it") {
	AudioStreamPad *pad = make_pad(make_bank(), { "rain" }, true);
	pad->press();
	CHECK(pad->is_pressed());
	CHECK(get_players(pad).size() == 1);
	pad->press();
	CHECK_FALSE(pad->is_pressed());
	CHECK_FALSE(pad->is_playing());
	REQUIRE(hits.size() == 4);
	CHECK(hits[0].signal == "on");
	CHECK(hits[0].playing);
	CHECK(hits[1].signal == "pressed");
	CHECK(hits[2].signal == "off");
	CHECK_FALSE(hits[2].playing);
	CHECK(hits[3].signal == "pressed");

	pad->set_pressed(true);
	CHECK(pad->is_playing());
	pad->set_pressed_no_signal(false);
	CHECK_FALSE(pad->is_playing());
	pad->set_pressed(true);
	pad->set_toggle_mode(false);
	CHECK_FALSE(pad->is_playing());
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-15: The pad goes out with the last sound") {
	AudioStreamPad *pad = make_pad(make_bank(), { "drum_1", "drum_2" }, true);
	pad->press();
	hits.clear();
	const Vector<AudioStreamPlayer *> players = get_players(pad);
	REQUIRE(players.size() == 2);

	SUBCASE("The sounds end") {
		end_sound(players[0]);
		CHECK(pad->is_pressed());
		CHECK(hits.is_empty());
		end_sound(players[1]);
		CHECK_FALSE(pad->is_pressed());
		REQUIRE(hits.size() == 1);
		CHECK(hits[0].signal == "off");
	}
	SUBCASE("Something else stops the players") {
		players[0]->stop();
		CHECK(pad->is_pressed());
		players[1]->stop();
		CHECK_FALSE(pad->is_pressed());
		CHECK(hits.size() == 1);
	}
	SUBCASE("Something else stops the players while the tree is paused") {
		SceneTree::get_singleton()->set_pause(true);
		CHECK(pad->is_pressed());
		CHECK(pad->is_playing());
		players[0]->stop();
		players[1]->stop();
		CHECK_FALSE(pad->is_playing());
		SceneTree::get_singleton()->set_pause(false);
		CHECK_FALSE(pad->is_pressed());
		CHECK(hits.size() == 1);
	}
	SUBCASE("A disabled pad goes out without a signal") {
		pad->set_disabled(true);
		end_sound(players[0]);
		end_sound(players[1]);
		CHECK_FALSE(pad->is_pressed());
		CHECK(hits.is_empty());
	}
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-15, REQ-23: Only a pad with toggle_mode watches its players") {
	AudioStreamPad *pad = make_pad(make_bank(), { "drum_1", "drum_2" });
	pad->press();
	const Vector<AudioStreamPlayer *> players = get_players(pad);
	REQUIRE(players.size() == 2);
	CHECK_FALSE(players[0]->has_connections(SNAME("playing_changed"))); // It would make each press slower.
	CHECK_FALSE(players[1]->has_connections(SNAME("playing_changed")));

	// One sound is over before the pad gets `toggle_mode`, the other one rings on.
	end_sound(players[0]);
	pad->set_toggle_mode(true);
	pad->set_toggle_mode(true);
	CHECK(players[0]->has_connections(SNAME("playing_changed")));
	CHECK(players[1]->has_connections(SNAME("playing_changed")));
	pad->set_pressed_no_signal(true);
	CHECK(pad->is_pressed());
	end_sound(players[1]);
	CHECK_FALSE(pad->is_pressed()); // Goes out with its last sound.

	// Players that are made later, and one that a script takes.
	pad->set_sound_names({ "rain" });
	pad->press();
	Vector<AudioStreamPlayer *> later = get_players(pad);
	REQUIRE(later.size() == 1);
	CHECK(later[0]->has_connections(SNAME("playing_changed")));

	pad->set_toggle_mode(false);
	CHECK_FALSE(pad->is_playing());
	CHECK_FALSE(players[0]->has_connections(SNAME("playing_changed")));
	CHECK_FALSE(later[0]->has_connections(SNAME("playing_changed")));
	ErrorRecorder errors;
	memdelete(later[0]);
	CHECK(errors.messages.is_empty());
	pad->press();
	CHECK(get_players(pad).size() == 1);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-15: A pad that has nothing to play does not stay lit") {
	AudioStreamPad *pad = make_pad(make_bank(), { "wrong", "crash" }, true);
	ErrorRecorder errors;
	int expected_errors = 2;

	SUBCASE("press()") {
		pad->press();
		MessageQueue::get_singleton()->flush();
		REQUIRE(hits.size() == 3);
		CHECK(hits[0].signal == "on");
		CHECK(hits[1].signal == "pressed");
		CHECK(hits[2].signal == "off"); // The last word, so a light of the game goes out too.
	}
	SUBCASE("Switched on by a script") {
		pad->set_pressed(true);
		MessageQueue::get_singleton()->flush();
		CHECK(hits.size() == 2);
	}
	SUBCASE("Lit in the scene") {
		SceneTree::get_singleton()->get_root()->remove_child(pad);
		pad->set_pressed(true);
		MessageQueue::get_singleton()->flush();
		CHECK(pad->is_pressed()); // Outside of the tree it only waits.
		SceneTree::get_singleton()->get_root()->add_child(pad);
		MessageQueue::get_singleton()->flush();
	}
	SUBCASE("Without a bank") {
		pad->set_sound_bank(Ref<SoundBank>());
		pad->press();
		MessageQueue::get_singleton()->flush();
		expected_errors = 0;
	}
	CHECK_FALSE(pad->is_pressed());
	CHECK(errors.messages.size() == expected_errors);

	// One name with a sound is enough.
	pad->set_sound_bank(make_bank());
	pad->set_sound_names({ "wrong", "rain" });
	pad->press();
	MessageQueue::get_singleton()->flush();
	CHECK(pad->is_pressed());
	CHECK(pad->is_playing());
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] A script can free or take the player of a sound") {
	AudioStreamPad *pad = make_pad(make_bank(), { "drum_1", "drum_2" }, true);
	pad->press();
	hits.clear();
	const Vector<AudioStreamPlayer *> players = get_players(pad);
	REQUIRE(players.size() == 2);

	memdelete(players[0]);
	MessageQueue::get_singleton()->flush();
	CHECK(pad->is_playing());
	CHECK(pad->is_pressed());

	Window *root = SceneTree::get_singleton()->get_root();
	pad->remove_child(players[1]);
	root->add_child(players[1]);
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(pad->is_playing());
	CHECK_FALSE(pad->is_pressed()); // Goes out with its last sound.
	REQUIRE(hits.size() == 1);
	CHECK(hits[0].signal == "off");

	// The pad does not touch the player that it lost.
	pad->set_volume_db(-10.0f);
	pad->stop();
	CHECK(players[1]->has_stream_playback());
	CHECK(players[1]->get_volume_db() == doctest::Approx(0.0));

	// It makes new ones with the same names.
	pad->press();
	REQUIRE(get_players(pad).size() == 2);
	CHECK(get_players(pad)[0]->get_name() == StringName("drum_1"));
	CHECK(get_players(pad)[1]->get_name() == StringName("drum_2"));
	players[1]->stop();
	CHECK(pad->is_pressed());
	memdelete(players[1]);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-15: A pad that is lit in the scene plays as soon as it is there") {
	AudioStreamPad *pad = memnew(AudioStreamPad);
	pad->set_sound_bank(make_bank());
	pad->set_sound_names({ "rain" });
	pad->set_toggle_mode(true);
	pad->set_pressed(true);
	CHECK_FALSE(pad->is_playing());

	Window *root = SceneTree::get_singleton()->get_root();
	root->add_child(pad);
	CHECK(pad->is_playing());
	CHECK(get_players(pad).size() == 1);

	root->remove_child(pad);
	CHECK_FALSE(pad->is_playing());
	root->add_child(pad);
	CHECK(pad->is_playing());
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-15: A disabled pad that is lit in the scene does not play, also not when it is enabled") {
	AudioStreamPad *pad = memnew(AudioStreamPad);
	pad->set_sound_bank(make_bank());
	pad->set_sound_names({ "rain" });
	pad->set_toggle_mode(true);
	pad->set_pressed(true);
	pad->set_disabled(true);

	SceneTree::get_singleton()->get_root()->add_child(pad);
	CHECK(pad->is_pressed());
	CHECK_FALSE(pad->is_playing());
	pad->set_disabled(false);
	CHECK(pad->is_pressed());
	CHECK_FALSE(pad->is_playing());

	// From here on it is a normal pad: one press switches it off, the next one plays.
	pad->press();
	CHECK_FALSE(pad->is_pressed());
	CHECK_FALSE(pad->is_playing());
	pad->press();
	CHECK(pad->is_playing());
	memdelete(pad);
}

static void _light_pad(Object *p_pad) {
	Object::cast_to<AudioStreamPad>(p_pad)->set_pressed(true);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-15: Entering the tree starts the loop once and without errors") {
	AudioStreamPad *pad = memnew(AudioStreamPad);
	pad->set_sound_bank(make_bank());
	pad->set_sound_names({ "drum_1", "rain" });
	pad->set_toggle_mode(true);
	bool light_on_enter = false;
	SUBCASE("The pad is lit before") {
	}
	SUBCASE("A script lights the pad while it enters") {
		light_on_enter = true;
		pad->connect(SceneStringName(tree_entered), callable_mp_static(&_light_pad).bind(pad));
	}

	Window *root = SceneTree::get_singleton()->get_root();
	ErrorRecorder errors;
	for (int i = 0; i < 3; i++) {
		pad->set_pressed(!light_on_enter);
		root->add_child(pad);
		CHECK(pad->is_pressed());
		CHECK(get_players(pad).size() == 2);
		CHECK(pad->get_child_count(true) == 2);
		root->remove_child(pad);
		CHECK_FALSE(pad->is_playing());
	}
	CHECK(errors.messages.is_empty());
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-16: In a group a new pad stops the one before") {
	const Ref<SoundBank> bank = make_bank();
	AudioStreamPad *forest = make_pad(bank, { "rain" }, true);
	AudioStreamPad *cave = make_pad(bank, { "drum_1" }, true);
	Ref<ButtonGroup> group;
	group.instantiate();
	forest->set_button_group(group);
	cave->set_button_group(group);

	forest->press();
	const Ref<AudioStreamPlayback> playback = get_players(forest)[0]->get_stream_playback();

	SUBCASE("The lit pad plays on if it is pressed again") {
		forest->press();
		CHECK(forest->is_pressed());
		REQUIRE(get_players(forest).size() == 1);
		CHECK(get_players(forest)[0]->get_stream_playback() == playback);
		CHECK(hits.size() == 4); // Both presses report `toggled(true)` and `pressed`.
	}
	SUBCASE("With allow_unpress it goes out") {
		group->set_allow_unpress(true);
		forest->press();
		CHECK_FALSE(forest->is_pressed());
		CHECK_FALSE(forest->is_playing());
	}
	SUBCASE("Another pad stops it") {
		cave->press();
		CHECK_FALSE(forest->is_pressed());
		CHECK_FALSE(forest->is_playing());
		CHECK(cave->is_playing());
	}
	SUBCASE("Another pad stops it, also if it is disabled") {
		forest->set_disabled(true);
		CHECK(forest->is_playing());
		cave->press();
		CHECK_FALSE(forest->is_pressed());
		CHECK_FALSE(forest->is_playing());
		CHECK(cave->is_playing());
	}
	memdelete(forest);
	memdelete(cave);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-17: A script stops a pad and asks if it plays") {
	AudioStreamPad *pad = make_pad(make_bank(), { "drum_1", "drum_2" });
	pad->stop(); // Nothing plays, nothing happens.
	pad->press();
	pad->press();
	CHECK(bool(pad->call("is_playing")));
	pad->call("stop");
	CHECK_FALSE(bool(pad->call("is_playing")));
	CHECK(get_players(pad).is_empty());

	pad->set_toggle_mode(true);
	pad->press();
	hits.clear();
	pad->stop();
	CHECK_FALSE(pad->is_pressed());
	pad->stop();
	REQUIRE(hits.size() == 1);
	CHECK(hits[0].signal == "off");

	// A hidden pad goes on playing, a paused one still counts as playing.
	pad->press();
	pad->hide();
	CHECK(pad->is_playing());
	SceneTree::get_singleton()->set_pause(true);
	CHECK(pad->is_playing());
	CHECK(pad->is_pressed());
	SceneTree::get_singleton()->set_pause(false);
	CHECK(pad->is_playing());
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-18: A name without a sound gives an error, the others play") {
	const Ref<SoundBank> bank = make_bank();
	bank->set_path("res://audio/test_audio_stream_pad_drums.tres");
	AudioStreamPad *pad = make_pad(bank, { "drum2", "crash", "drum_1" });
	pad->set_name("Snare");
	{
		ErrorRecorder errors;
		pad->press();
		REQUIRE(errors.messages.size() == 2);
		CHECK(errors.messages[0] == vformat("The pad \"%s\" cannot play \"drum2\": the bank \"res://audio/test_audio_stream_pad_drums.tres\" has no such name.", String(pad->get_path())));
		CHECK(errors.messages[1] == vformat("The pad \"%s\" cannot play \"crash\": the name has no sound in the bank \"res://audio/test_audio_stream_pad_drums.tres\".", String(pad->get_path())));
		pad->press();
		CHECK(errors.messages.size() == 4); // On each press.
	}
	CHECK(get_players(pad).size() == 2);
	pad->stop();
	hits.clear();

	// Without names or without a bank it is silent, `pressed` is still emitted.
	{
		ErrorRecorder errors;
		pad->set_sound_names(PackedStringArray());
		pad->press();
		pad->set_sound_names({ "drum_1" });
		pad->set_sound_bank(Ref<SoundBank>());
		pad->press();
		CHECK(errors.messages.is_empty());
	}
	CHECK_FALSE(pad->is_playing());
	CHECK(hits.size() == 2);
	memdelete(pad);
}

static int count_theme_sounds() {
	int count = 0;
	Window *root = SceneTree::get_singleton()->get_root();
	for (int i = 0; i < root->get_child_count(); i++) {
		count += Object::cast_to<AudioStreamPlayer>(root->get_child(i)) != nullptr;
	}
	return count;
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-20: Only a sound pad leaves out the click of the theme") {
	AudioStreamPad *pad = make_pad(make_bank(), { "drum_1" });
	Pad *other = memnew(Pad);
	SceneTree::get_singleton()->get_root()->add_child(other);
	for (Control *control : { static_cast<Control *>(pad), static_cast<Control *>(other) }) {
		control->add_theme_sound_override("pressed_sound", make_sound());
		control->add_theme_sound_override("pressed_disabled_sound", make_sound());
	}
	Ref<InputEventKey> key;
	key.instantiate();
	key->set_physical_keycode(Key::K);
	key->set_pressed(true);
	Array events;
	events.push_back(key);
	Ref<Shortcut> shortcut;
	shortcut.instantiate();
	shortcut->set_events(events);

	pad->press();
	pad->set_shortcut(shortcut);
	pad->set_disabled(true);
	SceneTree::get_singleton()->get_root()->push_input(key);
	CHECK(count_theme_sounds() == 0);
	pad->set_shortcut(Ref<Shortcut>());

	other->press();
	CHECK(count_theme_sounds() == 1);
	other->set_shortcut(shortcut);
	other->set_disabled(true);
	SceneTree::get_singleton()->get_root()->push_input(key);
	CHECK(count_theme_sounds() == 2);
	memdelete(pad);
	memdelete(other);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-22: Silent in the editor") {
	AudioStreamPad *pad = make_pad(make_bank(), { "drum_1" });
	Engine::get_singleton()->set_editor_hint(true);
	pad->press();
	pad->set_toggle_mode(true);
	pad->set_pressed(true);
	Engine::get_singleton()->set_editor_hint(false);
	CHECK_FALSE(pad->is_playing());
	memdelete(pad);
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][Audio][AudioStreamPad] Silent and without errors outside of the tree") {
	AudioStreamPad *outside = memnew(AudioStreamPad);
	outside->set_sound_bank(make_bank());
	outside->set_sound_names({ "drum_1", "wrong" });
	{
		ErrorRecorder errors;
		outside->press();
		CHECK(errors.messages.is_empty());
	}
	CHECK_FALSE(outside->is_playing());
	memdelete(outside);
}

static String get_names_hint(const AudioStreamPad *p_pad) {
	List<PropertyInfo> properties;
	p_pad->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == "sound_names") {
			CHECK(property.hint == PROPERTY_HINT_TYPE_STRING);
			return property.hint_string;
		}
	}
	return String();
}

static int list_changes = 0;
static void _on_property_list_changed() {
	list_changes++;
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-21: The inspector offers the names of the bank") {
	const String prefix = vformat("%d/%d:", Variant::STRING, PROPERTY_HINT_ENUM_SUGGESTION);
	const Ref<SoundBank> bank = make_bank();
	AudioStreamPad *pad = make_pad(Ref<SoundBank>(), PackedStringArray());
	CHECK(get_names_hint(pad) == prefix);

	pad->set_sound_bank(bank);
	CHECK(get_names_hint(pad) == prefix + "drum_1,drum_2,rain,crash");

	pad->connect(CoreStringName(property_list_changed), callable_mp_static(&_on_property_list_changed));
	list_changes = 0;
	bank->set_sounds(bank->get_sounds()); // The same names: the inspector stays as it is.
	CHECK(list_changes == 0);

	TypedDictionary<StringName, AudioStream> sounds;
	sounds.set(StringName("hihat"), Variant());
	sounds.set(StringName(), Variant()); // Neither an empty name nor one with a comma fits into the list.
	sounds.set(StringName("a,b"), Variant());
	bank->set_sounds(sounds);
	CHECK(list_changes == 1);
	CHECK(get_names_hint(pad) == prefix + "hihat");

	pad->set_sound_bank(Ref<SoundBank>());
	CHECK(list_changes == 2);
	bank->set_sounds(TypedDictionary<StringName, AudioStream>()); // The pad let go of the old bank.
	CHECK(list_changes == 2);
	CHECK(get_names_hint(pad) == prefix);
	memdelete(pad);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPad] REQ-19: The editor warns about pads that are silent, wrong or never stop") {
	const String silent = "This pad is silent. Set Sound Bank and add a name to Sound Names.";
	const Ref<SoundBank> bank = make_bank();
	AudioStreamPad *pad = make_pad(bank, PackedStringArray({ "drum_1", "drum_2" }));
	CHECK(pad->get_configuration_warnings().is_empty());

	SUBCASE("Silent") {
		pad->set_sound_names(PackedStringArray());
		CHECK(pad->get_configuration_warnings() == PackedStringArray({ silent }));
		pad->set_sound_names(PackedStringArray({ "" })); // A new entry in the inspector.
		CHECK(pad->get_configuration_warnings() == PackedStringArray({ silent }));
		pad->set_sound_names(PackedStringArray({ "drum_1" }));
		pad->set_sound_bank(Ref<SoundBank>());
		CHECK(pad->get_configuration_warnings() == PackedStringArray({ silent }));
	}
	SUBCASE("Wrong name") {
		pad->set_sound_names(PackedStringArray({ "drum_1", "drum2" }));
		CHECK(pad->get_configuration_warnings() == PackedStringArray({ "The sound \"drum2\" is not in the bank." }));
		bank->set_path("res://audio/pad_warning_drums.tres");
		CHECK(pad->get_configuration_warnings() == PackedStringArray({ "The sound \"drum2\" is not in the bank \"pad_warning_drums.tres\"." }));

		// A change of the bank counts at once.
		TypedDictionary<StringName, AudioStream> sounds = bank->get_sounds();
		sounds.set(StringName("drum2"), make_sound());
		bank->set_sounds(sounds);
		CHECK(pad->get_configuration_warnings().is_empty());
	}
	SUBCASE("Name without a sound") {
		pad->set_sound_names(PackedStringArray({ "drum_1", "crash", "drum2" }));
		CHECK(pad->get_configuration_warnings() == PackedStringArray({ "The name \"crash\" has no sound in the bank.", "The sound \"drum2\" is not in the bank." }));
		pad->set_sound_names(PackedStringArray({ "drum_1", "crash" }));
		bank->set_path("res://audio/pad_warning_empty.tres");
		CHECK(pad->get_configuration_warnings() == PackedStringArray({ "The name \"crash\" has no sound in the bank \"pad_warning_empty.tres\"." }));
		pad->set_toggle_mode(true); // Not only for hits.
		CHECK(pad->get_configuration_warnings().size() == 1);

		// The warning goes as soon as the entry has a sound.
		TypedDictionary<StringName, AudioStream> sounds = bank->get_sounds();
		sounds.set(StringName("crash"), make_sound());
		bank->set_sounds(sounds);
		CHECK(pad->get_configuration_warnings().is_empty());
	}
	SUBCASE("Loop without toggle_mode") {
		pad->set_sound_names(PackedStringArray({ "rain" }));
		CHECK(pad->get_configuration_warnings().is_empty());
		const Ref<AudioStreamWAV> rain = Variant(bank->get_sounds()[StringName("rain")]);
		REQUIRE(rain.is_valid());
		rain->set_loop_mode(AudioStreamWAV::LOOP_FORWARD);
		CHECK(pad->get_configuration_warnings() == PackedStringArray({ "The sound \"rain\" loops and cannot be stopped with this pad. Turn on Toggle Mode." }));
		pad->set_toggle_mode(true);
		CHECK(pad->get_configuration_warnings().is_empty());

		// Not only a WAV.
		Ref<LoopStream> wind;
		wind.instantiate();
		TypedDictionary<StringName, AudioStream> sounds;
		sounds.set(StringName("wind"), wind);
		bank->set_sounds(sounds);
		pad->set_sound_names(PackedStringArray({ "wind" }));
		CHECK(pad->get_configuration_warnings().is_empty());
		pad->set_toggle_mode(false);
		CHECK(pad->get_configuration_warnings() == PackedStringArray({ "The sound \"wind\" loops and cannot be stopped with this pad. Turn on Toggle Mode." }));
	}
	memdelete(pad);
}

} // namespace TestAudioStreamPad
