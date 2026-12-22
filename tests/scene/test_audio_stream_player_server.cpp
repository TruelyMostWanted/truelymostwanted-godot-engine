/**************************************************************************/
/*  test_audio_stream_player_server.cpp                                   */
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

TEST_FORCE_LINK(test_audio_stream_player_server)

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/audio/audio_stream_player_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_wav.h"

#ifndef _2D_DISABLED
#include "scene/2d/audio_stream_player_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

namespace TestAudioStreamPlayerServer {

static Ref<AudioStreamWAV> make_wav(double p_seconds) {
	// Silent 16-bit mono WAV; the tests check state, not sound.
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	wav->set_stereo(false);
	Vector<uint8_t> data;
	data.resize(MAX(2, int(p_seconds * 44100.0) * 2));
	memset(data.ptrw(), 0, data.size());
	wav->set_data(data);
	return wav;
}

static Node *add_node(Node *p_parent, const String &p_name) {
	Node *node = memnew(Node);
	node->set_name(p_name);
	p_parent->add_child(node);
	return node;
}

static AudioStreamPlayer *add_player(Node *p_parent, const String &p_name) {
	AudioStreamPlayer *player = memnew(AudioStreamPlayer);
	player->set_name(p_name);
	player->set_stream(make_wav(10.0));
	p_parent->add_child(player);
	return player;
}

// Exactly these nodes in this order.
static bool holds(const TypedArray<Node> &p_found, std::initializer_list<Node *> p_expected) {
	if (p_found.size() != int(p_expected.size())) {
		return false;
	}
	int i = 0;
	for (Node *expected : p_expected) {
		if (Object::cast_to<Node>(p_found[i]) != expected) {
			return false;
		}
		i++;
	}
	return true;
}

// The level of the class page: two radios in the house and the steps of two enemies.
struct Level {
	Node *root = nullptr;
	Node *house = nullptr;
	AudioStreamPlayer *radio = nullptr;
	AudioStreamPlayer *radio2 = nullptr;
	AudioStreamPlayer *steps_a = nullptr;
	AudioStreamPlayer *steps_b = nullptr;

	Level() {
		root = add_node(SceneTree::get_singleton()->get_root(), "Level");
		house = add_node(root, "House");
		radio = add_player(house, "Radio");
		radio2 = add_player(house, "Radio2");
		steps_a = add_player(add_node(root, "EnemyA"), "Steps");
		steps_b = add_player(add_node(root, "EnemyB"), "Steps");
	}
	~Level() {
		memdelete(root);
	}
};

// The messages printed while it is alive.
struct ErrorCollector {
	Vector<String> messages;
	ErrorHandlerList handler;

	static void collect(void *p_self, const char *, const char *, int, const char *, const char *p_message, bool, ErrorHandlerType) {
		static_cast<ErrorCollector *>(p_self)->messages.push_back(String::utf8(p_message));
	}
	ErrorCollector() {
		handler.errfunc = collect;
		handler.userdata = this;
		add_error_handler(&handler);
	}
	~ErrorCollector() { remove_error_handler(&handler); }
};

// Records `playing_changed` of a player ("player") and of the server ("server"), in the order of the calls.
struct SignalRecorder {
	static inline Vector<String> calls;

	static void player_changed(bool p_playing) {
		calls.push_back(p_playing ? "player true" : "player false");
	}
	static void server_changed(Node *p_player, bool p_playing) {
		calls.push_back("server " + String(p_player->get_name()) + (p_playing ? " true" : " false"));
	}
	static bool take(const Vector<String> &p_expected) {
		const bool same = calls == p_expected;
		if (!same) {
			MESSAGE("Recorded: ", String(", ").join(calls));
		}
		calls.clear();
		return same;
	}

	SignalRecorder() {
		calls.clear();
		AudioStreamPlayerServer::get_singleton()->connect("playing_changed", callable_mp_static(&SignalRecorder::server_changed));
	}
	~SignalRecorder() {
		AudioStreamPlayerServer::get_singleton()->disconnect("playing_changed", callable_mp_static(&SignalRecorder::server_changed));
		calls.clear();
	}
};

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-1: Every player in the tree is in the list, in the order of entering") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	REQUIRE(server != nullptr);
	CHECK(Engine::get_singleton()->has_singleton("AudioStreamPlayerServer"));
	CHECK(server->get_players().is_empty());

	Node *level = memnew(Node);
	level->set_name("Level");
	AudioStreamPlayer *music = add_player(level, "Music");
	CHECK(server->get_players().is_empty()); // Not in the tree yet.
	SceneTree::get_singleton()->get_root()->add_child(level);
	CHECK(holds(server->get_players(), { music }));

#ifndef _2D_DISABLED
	AudioStreamPlayer2D *player_2d = memnew(AudioStreamPlayer2D);
	level->add_child(player_2d);
	CHECK(holds(server->get_players(), { music, player_2d }));
	memdelete(player_2d);
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	AudioStreamPlayer3D *player_3d = memnew(AudioStreamPlayer3D);
	level->add_child(player_3d);
	CHECK(holds(server->get_players(), { music, player_3d }));
	memdelete(player_3d);
#endif // _3D_DISABLED

	// Internal children of another node too.
	AudioStreamPlayer *internal_player = memnew(AudioStreamPlayer);
	level->add_child(internal_player, false, Node::INTERNAL_MODE_BACK);
	CHECK(holds(server->find_players("*"), { music, internal_player }));

	memdelete(level);
	CHECK(server->get_players().is_empty());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-2: A player that leaves the tree leaves the list") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	const TypedArray<Node> before = server->get_players();
	CHECK(holds(before, { level.radio, level.radio2, level.steps_a, level.steps_b }));

	level.house->remove_child(level.radio);
	CHECK(holds(server->get_players(), { level.radio2, level.steps_a, level.steps_b }));
	CHECK(server->find_player("Radio") == nullptr);
	CHECK(before.size() == 4); // The array is a copy.

	// Back in the tree it is the last one.
	level.house->add_child(level.radio);
	CHECK(holds(server->get_players(), { level.radio2, level.steps_a, level.steps_b, level.radio }));

	// A freed one does no harm.
	level.steps_a->play();
	memdelete(level.steps_a);
	CHECK(holds(server->get_players(), { level.radio2, level.steps_b, level.radio }));
	CHECK(holds(server->find_players("Steps"), { level.steps_b }));
	CHECK(server->get_playing_players().is_empty());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-3: Renamed and moved players are found under the new name and path") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;

	level.radio->set_name("Speaker");
	CHECK(server->find_player("Speaker") == level.radio);
	CHECK(server->find_player("/root/Level/House/Speaker") == level.radio);
	CHECK(server->find_player("Radio") == nullptr);
	CHECK(server->find_player("/root/Level/House/Radio") == nullptr);

	Node *cave = add_node(level.root, "Cave");
	level.radio->reparent(cave);
	CHECK(server->find_player("/root/Level/Cave/Speaker") == level.radio);
	CHECK(server->find_player("/root/Level/House/Speaker") == nullptr);

	// Also when a node above it is renamed.
	cave->set_name("Forest");
	CHECK(server->find_player("/root/Level/Forest/Speaker") == level.radio);
	CHECK(server->find_player("/root/Level/Cave/Speaker") == nullptr);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-4: A name finds all players with that name") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;

	CHECK(holds(server->find_players("Steps"), { level.steps_a, level.steps_b }));
	CHECK(server->find_player("Steps") == level.steps_a); // The first one.
	CHECK(holds(server->find_players("Radio"), { level.radio })); // The whole name has to fit.
	CHECK(server->find_players("steps").is_empty()); // Upper and lower case matter.
	CHECK(server->find_players("House").is_empty()); // A node, but no player.
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-5: A path finds one player") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;

	CHECK(server->find_player("/root/Level/House/Radio") == level.radio);
	CHECK(holds(server->find_players("/root/Level/EnemyB/Steps"), { level.steps_b }));
	CHECK(server->find_player("/root/Level/House") == nullptr);
	// An absolute NodePath works too, as from a script.
	const Variant found = server->call("find_player", level.radio2->get_path());
	CHECK(Object::cast_to<Node>(found) == level.radio2);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-6: Parts of a name or path can stay open") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	AudioStreamPlayer *radio_old = add_player(add_node(level.house, "Attic"), "RadioOld");

	CHECK(holds(server->find_players("Radio*"), { level.radio, level.radio2, radio_old })); // `*` is also no text.
	CHECK(holds(server->find_players("Radio?"), { level.radio2 })); // `?` is exactly one character.
	CHECK(holds(server->find_players("/root/Level/House/*"), { level.radio, level.radio2, radio_old })); // Also deeper.
	CHECK(holds(server->find_players("*/House/Radio"), { level.radio }));
	CHECK(holds(server->find_players("?root/Level/Enemy?/Steps"), { level.steps_a, level.steps_b }));
	CHECK(holds(server->find_players("*"), { level.radio, level.radio2, level.steps_a, level.steps_b, radio_old }));
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-7: All players or only those that play") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	CHECK(server->get_playing_players().is_empty());

	level.steps_a->play();
	level.radio->play();
	CHECK(holds(server->get_playing_players(), { level.radio, level.steps_a }));
	CHECK(server->get_players().size() == 4);

	level.radio->set_stream_paused(true);
	CHECK(holds(server->get_playing_players(), { level.steps_a }));
	level.radio->set_stream_paused(false);
	CHECK(holds(server->get_playing_players(), { level.radio, level.steps_a }));

	level.radio->fade_out(1.0f);
	SceneTree::get_singleton()->process(0.1);
	CHECK(holds(server->get_playing_players(), { level.radio, level.steps_a })); // Fades out, still in.
	level.radio->stop();
	level.steps_a->stop();
	CHECK(server->get_playing_players().is_empty());

#ifndef _2D_DISABLED
	AudioStreamPlayer2D *player_2d = memnew(AudioStreamPlayer2D);
	player_2d->set_stream(make_wav(10.0));
	level.root->add_child(player_2d);
	CHECK(server->get_playing_players().is_empty());
	player_2d->play();
	CHECK(holds(server->get_playing_players(), { player_2d }));
	player_2d->stop();
	CHECK(server->get_playing_players().is_empty());
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	AudioStreamPlayer3D *player_3d = memnew(AudioStreamPlayer3D);
	player_3d->set_stream(make_wav(10.0));
	level.root->add_child(player_3d);
	CHECK(server->get_playing_players().is_empty());
	player_3d->play();
	CHECK(holds(server->get_playing_players(), { player_3d }));
	player_3d->stop();
	CHECK(server->get_playing_players().is_empty());
#endif // _3D_DISABLED
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-10: Nothing found is no error") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	ErrorCollector errors;
	CHECK(server->get_players().is_empty());
	CHECK(server->get_playing_players().is_empty());
	CHECK(server->find_player("*") == nullptr);

	Level level;
	CHECK(server->find_player("Dragon") == nullptr);
	CHECK(server->find_players("Dragon").is_empty());
	CHECK(server->find_players("/root/Level/Dragon").is_empty());
	CHECK(server->find_players("*/Dragon/*").is_empty());
	CHECK(errors.messages.is_empty());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-11: An empty pattern and one that can never fit give an error") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	level.radio->play();

	ErrorCollector errors;
	ERR_PRINT_OFF;
	CHECK(server->find_player("") == nullptr);
	CHECK(server->find_players("").is_empty());
	CHECK(errors.messages.size() == 2);
	errors.messages.clear();

	CHECK(server->find_player("House/Radio") == nullptr);
	CHECK(server->find_players("House/Radio").is_empty());
	ERR_PRINT_ON;
	REQUIRE(errors.messages.size() == 2);
	const String expected = "The pattern \"House/Radio\" can never fit: a path starts with \"/root\". Did you mean \"*/House/Radio\"?";
	CHECK(errors.messages[0] == expected);
	CHECK(errors.messages[1] == expected);

	// Nothing changed.
	CHECK(server->get_players().size() == 4);
	CHECK(level.radio->is_playing());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-12: One signal tells when any player starts or stops to sound") {
	Level level;
	level.radio->connect("playing_changed", callable_mp_static(&SignalRecorder::player_changed));
	SignalRecorder recorder;

	// Right after the signal of the player.
	level.radio->play();
	CHECK(SignalRecorder::take({ "player true", "server Radio true" }));
	level.radio->play(); // Starts again while it plays.
	level.radio->seek(1.0f);
	CHECK(SignalRecorder::take({}));

	level.radio->set_stream_paused(true);
	CHECK(SignalRecorder::take({ "player false", "server Radio false" }));
	level.radio->set_stream_paused(false);
	CHECK(SignalRecorder::take({ "player true", "server Radio true" }));
	level.radio->stop();
	CHECK(SignalRecorder::take({ "player false", "server Radio false" }));

	level.steps_b->play();
	CHECK(SignalRecorder::take({ "server Steps true" }));

	// Leaving the tree and coming back.
	Node *enemy = level.steps_b->get_parent();
	enemy->remove_child(level.steps_b);
	CHECK(SignalRecorder::take({ "server Steps false" }));
	enemy->add_child(level.steps_b);
	CHECK(SignalRecorder::take({ "server Steps true" }));
	level.steps_b->stop();
	CHECK(SignalRecorder::take({ "server Steps false" }));

	// Autoplay starts while the player enters the tree.
	AudioStreamPlayer *music = memnew(AudioStreamPlayer);
	music->set_name("Music");
	music->set_stream(make_wav(0.02));
	music->set_autoplay(true);
	level.root->add_child(music);
	CHECK(SignalRecorder::take({ "server Music true" }));

	// The end of the stream; the dummy driver mixes in its own thread.
	for (int i = 0; i < 300 && SignalRecorder::calls.is_empty(); i++) {
		OS::get_singleton()->delay_usec(10000);
		SceneTree::get_singleton()->process(0.01);
	}
	CHECK(SignalRecorder::take({ "server Music false" }));
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-19: Theme sounds are not in the list") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	SignalRecorder recorder;
	SceneTree::get_singleton()->play_theme_sound(make_wav(10.0));

	AudioStreamPlayer *click = Object::cast_to<AudioStreamPlayer>(SceneTree::get_singleton()->get_root()->get_node_or_null(NodePath("_theme_sound")));
	REQUIRE(click != nullptr);
	CHECK(click->is_playing());
	CHECK(server->get_players().is_empty());
	CHECK(server->get_playing_players().is_empty());
	CHECK(server->find_player("*") == nullptr);
	CHECK(server->find_player("/root/_theme_sound") == nullptr);

	memdelete(click);
	CHECK(SignalRecorder::take({}));
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] The list stays empty in the editor") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	SignalRecorder recorder;
	Engine::get_singleton()->set_editor_hint(true);
	AudioStreamPlayer *player = add_player(SceneTree::get_singleton()->get_root(), "Radio");
	player->play();
	CHECK(server->get_players().is_empty());
	CHECK(server->find_player("Radio") == nullptr);
	memdelete(player);
	Engine::get_singleton()->set_editor_hint(false);
	CHECK(SignalRecorder::take({}));
}
#endif // TOOLS_ENABLED

#ifdef THREADS_ENABLED
struct ThreadResult {
	bool empty = false;
};

static void call_from_thread(void *p_result) {
	const AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	static_cast<ThreadResult *>(p_result)->empty = server->get_players().is_empty() && server->get_playing_players().is_empty() && server->find_players("*").is_empty() && server->find_player("*") == nullptr;
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] A call from another thread gives an error and nothing") {
	Level level;
	level.radio->play();
	ThreadResult result;
	ErrorCollector errors;
	ERR_PRINT_OFF;
	Thread thread;
	thread.start(call_from_thread, &result);
	thread.wait_to_finish();
	ERR_PRINT_ON;
	CHECK(result.empty);
	REQUIRE(errors.messages.size() == 4);
	for (const String &message : errors.messages) {
		CHECK(message == "AudioStreamPlayerServer: call it on the main thread only.");
	}
}
#endif // THREADS_ENABLED

} // namespace TestAudioStreamPlayerServer
