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
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_mixer_server.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/audio/audio_stream_player_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_mixer_channel.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "tests/audio_speaker_mixer.h"
#include "tests/test_utils.h"

#ifdef DEBUG_ENABLED
#include "core/debugger/engine_debugger.h"
#include "core/debugger/script_debugger.h"
#endif // DEBUG_ENABLED

#ifdef TOOLS_ENABLED
#include "editor/debugger/audio_players_debugger_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/theme.h"
#endif // TOOLS_ENABLED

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
	int warnings = 0;
	ErrorHandlerList handler;

	static void collect(void *p_self, const char *, const char *, int, const char *p_error, const char *p_message, bool, ErrorHandlerType p_type) {
		ErrorCollector *self = static_cast<ErrorCollector *>(p_self);
		// `ERR_PRINT()` and `WARN_PRINT()` have only the first text.
		self->messages.push_back(String::utf8(p_message && p_message[0] ? p_message : p_error));
		if (p_type == ERR_HANDLER_WARNING) {
			self->warnings++;
		}
	}
	// True if exactly this message was printed since the last call.
	bool take(const String &p_expected) {
		const bool same = messages.size() == 1 && messages[0] == p_expected;
		if (!same) {
			MESSAGE("Printed: ", String(" | ").join(messages));
		}
		messages.clear();
		return same;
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

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-8: One call plays, stops, pauses or resumes all it finds and counts them") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	AudioStreamPlayer *silent = memnew(AudioStreamPlayer); // Without a stream it is skipped.
	silent->set_name("Steps3");
	level.root->add_child(silent);

	CHECK(server->play("Steps*") == 2);
	CHECK(holds(server->get_playing_players(), { level.steps_a, level.steps_b }));
	CHECK(server->play("Steps") == 2); // Plays already: the same as its own `play()`.
	CHECK(server->play("/root/Level/House/Radio", 2.0f) == 1);
	CHECK(level.radio->get_playback_position() >= 1.9f);
	CHECK(holds(server->get_playing_players(), { level.radio, level.steps_a, level.steps_b }));

	CHECK(server->pause("/root/Level/House/*") == 1); // Radio2 does not play.
	CHECK(level.radio->get_stream_paused());
	CHECK(server->pause("*") == 2); // The radio is paused already.
	CHECK(server->get_playing_players().is_empty());
	CHECK(server->resume("/root/Level/House/Radio") == 1);
	CHECK(holds(server->get_playing_players(), { level.radio }));
	CHECK(server->resume("*") == 2);
	CHECK(server->resume("*") == 0);

	CHECK(server->pause("/root/Level/EnemyA/Steps") == 1);
	CHECK(server->stop("*") == 3); // Playing and paused ones.
	CHECK(server->stop("*") == 0);
	CHECK(server->get_playing_players().is_empty());
	CHECK_FALSE(level.steps_a->has_stream_playback());

#ifndef _2D_DISABLED
	AudioStreamPlayer2D *player_2d = memnew(AudioStreamPlayer2D);
	player_2d->set_name("Door2D");
	player_2d->set_stream(make_wav(10.0));
	level.root->add_child(player_2d);
	CHECK(server->play("Door2D") == 1);
	CHECK(player_2d->is_playing());
	CHECK(server->stop("Door2D") == 1);
	CHECK_FALSE(player_2d->is_playing());
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	AudioStreamPlayer3D *player_3d = memnew(AudioStreamPlayer3D);
	player_3d->set_name("Door3D");
	player_3d->set_stream(make_wav(10.0));
	level.root->add_child(player_3d);
	CHECK(server->play("Door3D") == 1);
	CHECK(player_3d->is_playing());
	CHECK(server->stop("Door3D") == 1);
	CHECK_FALSE(player_3d->is_playing());
#endif // _3D_DISABLED
}

static void free_player(Node *p_player, bool p_playing, ObjectID p_victim) {
	Node *victim = ObjectDB::get_instance<Node>(p_victim);
	if (victim && victim != p_player) {
		memdelete(victim);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-8: A player that is freed during the call is skipped") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	const Callable handler = callable_mp_static(&free_player).bind(level.steps_b->get_instance_id());
	server->connect("playing_changed", handler);
	CHECK(server->play("Steps") == 1);
	server->disconnect("playing_changed", handler);
	CHECK(holds(server->find_players("Steps"), { level.steps_a }));
}

static void remove_player(Node *p_player, bool p_playing, ObjectID p_victim) {
	Node *victim = ObjectDB::get_instance<Node>(p_victim);
	if (victim && victim != p_player && victim->get_parent()) {
		victim->get_parent()->remove_child(victim);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-2, REQ-8: A player that leaves the tree during the call is skipped") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	const Callable handler = callable_mp_static(&remove_player).bind(level.steps_b->get_instance_id());
	server->connect("playing_changed", handler);
	CHECK(server->play("Steps") == 1);
	server->disconnect("playing_changed", handler);
	CHECK(holds(server->find_players("Steps"), { level.steps_a }));
	CHECK_FALSE(level.steps_b->has_stream_playback()); // Not started outside the tree.
	memdelete(level.steps_b);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-7, REQ-8: A player that waits for its next stream counts as playing") {
	if (!ClassDB::class_exists("AudioStreamTransition")) {
		MESSAGE("Not checked: this build has no transition_to() (#952), so no player can wait.");
		return;
	}
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	const Ref<Resource> out_in = Object::cast_to<Resource>(ClassDB::instantiate("AudioStreamTransition"));
	REQUIRE(out_in.is_valid());
	out_in->set("mode", 2); // Fade Out In.
	out_in->set("fade_out_duration", 100.0);

	// The first stream still fades out when the short second one has ended: the third one waits, no current stream is left.
	level.radio->play();
	level.radio->crossfade_to(make_wav(0.02), 100.0f);
	level.radio->call("transition_to", make_wav(10.0), out_in);
	for (int i = 0; i < 300 && level.radio->has_stream_playback(); i++) {
		OS::get_singleton()->delay_usec(10000); // The dummy driver mixes in its own thread.
		SceneTree::get_singleton()->process(0.01);
	}
	REQUIRE_FALSE(level.radio->has_stream_playback());
	REQUIRE(level.radio->is_playing());

	CHECK(holds(server->get_playing_players(), { level.radio }));
#ifdef DEBUG_ENABLED
	LocalVector<AudioStreamPlayerServer::PlayerRow> rows;
	server->get_player_rows(rows);
	REQUIRE(rows.size() == 4);
	CHECK(rows[0].player_id == level.radio->get_instance_id());
	CHECK(rows[0].state == AudioStreamPlayerServer::ROW_PLAYING);
#endif // DEBUG_ENABLED

	CHECK(server->pause("Radio") == 1);
	CHECK(server->get_playing_players().is_empty());
	CHECK(server->resume("Radio") == 1);
	CHECK(holds(server->get_playing_players(), { level.radio }));

	SUBCASE("Stopped") {
		CHECK(server->stop("*") == 1);
	}
	SUBCASE("Paused, then stopped") {
		CHECK(server->pause("*") == 1);
		CHECK(server->stop("*") == 1);
	}
	CHECK(server->stop("*") == 0);
	SceneTree::get_singleton()->process(200.0);
	CHECK_FALSE(level.radio->has_stream_playback()); // The waiting stream does not start.
	CHECK_FALSE(level.radio->is_playing());
	CHECK(server->get_playing_players().is_empty());
}

// The track that plays after the next blocks of sound.
static int get_track_after_mix(TestAudioSpeakerMixer::SpeakerMixer &r_mixer, AudioStreamPlayer *p_player) {
	for (int i = 0; i < 4; i++) {
		r_mixer.mix_block();
	}
	return p_player->get_current_track_index();
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-30: One call moves through the playlist of every player that fits") {
	if (!ClassDB::class_exists("AudioStreamPlaylist")) {
		return; // Built without the module interactive_music.
	}
	TestAudioSpeakerMixer::SpeakerMixer mixer;
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	for (AudioStreamPlayer *player : { level.radio, level.radio2 }) {
		const Ref<AudioStream> playlist = Object::cast_to<AudioStream>(ClassDB::instantiate("AudioStreamPlaylist"));
		REQUIRE(playlist.is_valid());
		for (int i = 0; i < (player == level.radio ? 4 : 2); i++) {
			playlist->call("add_stream", make_wav(10.0));
		}
		player->set_stream(playlist);
	}
	level.radio->play();
	level.steps_a->play();
	get_track_after_mix(mixer, level.radio);

	ErrorCollector errors;
	ERR_PRINT_OFF;
	// The second radio starts, the steps have no playlist and are passed over.
	CHECK(server->play_next_track("*") == 2);
	CHECK(get_track_after_mix(mixer, level.radio) == 1);
	CHECK(level.radio2->get_current_track_index() == 0);
	CHECK_FALSE(level.steps_b->is_playing());
	CHECK(server->play_previous_track("Radio") == 1);
	CHECK(get_track_after_mix(mixer, level.radio) == 0);
	CHECK(server->finish_track("*/House/Radio*") == 2);
	CHECK(get_track_after_mix(mixer, level.radio) == 1);
	CHECK(level.radio2->get_current_track_index() == 1);
	CHECK(server->restart_track("*") == 2);
	CHECK(get_track_after_mix(mixer, level.radio) == 1);
	CHECK(server->play_next_track("Steps") == 0);
	CHECK(server->play_next_track("Nobody") == 0);
	CHECK(server->play_next_track("*", 0) == 0);
	CHECK(errors.messages.is_empty());

	// Only the second radio has no track 3.
	CHECK(server->play_track("*", 3) == 1);
	CHECK(errors.take("Track 3 is not in the playlist, it has 2 tracks."));
	CHECK(get_track_after_mix(mixer, level.radio) == 3);
	CHECK(level.radio2->get_current_track_index() == 1);

	// A negative amount gives one error, not one for each player.
	CHECK(server->play_next_track("*", -1) == 0);
	CHECK(errors.take("The amount must not be negative."));
	CHECK(server->play_previous_track("*", -1) == 0);
	CHECK(errors.take("The amount must not be negative."));
	CHECK(server->restart_track("") == 0);
	CHECK(server->play_previous_track("") == 0);
	CHECK(server->play_next_track("") == 0);
	CHECK(server->finish_track("House/Radio") == 0);
	CHECK(server->play_track("", 0) == 0);
	CHECK(errors.messages.size() == 5);
	ERR_PRINT_ON;
	CHECK(get_track_after_mix(mixer, level.radio) == 3);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-9: Stopping can fade out, a paused player stops at once") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	CHECK(server->play("Steps") == 2);
	level.steps_b->set_stream_paused(true);

	CHECK(server->stop("Steps", 0.5f) == 2);
	CHECK(level.steps_a->is_fading());
	CHECK_FALSE(level.steps_b->has_stream_playback());
	SceneTree::get_singleton()->process(0.3);
	CHECK(holds(server->get_playing_players(), { level.steps_a })); // Still fades.
	SceneTree::get_singleton()->process(0.3);
	CHECK_FALSE(level.steps_a->has_stream_playback());

	// 0 or less stops at once.
	level.radio->play();
	CHECK(server->stop("Radio", 0.0f) == 1);
	CHECK_FALSE(level.radio->has_stream_playback());
	level.radio->play();
	CHECK(server->stop("Radio", -1.0f) == 1);
	CHECK_FALSE(level.radio->has_stream_playback());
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
	CHECK(server->play("Dragon") == 0);
	CHECK(server->stop("Dragon", 0.5f) == 0);
	CHECK(server->pause("/root/Level/Dragon") == 0);
	CHECK(server->resume("*/Dragon/*") == 0);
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

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-11: A wrong pattern, position or name changes nothing") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	level.radio->play();
	level.radio2->play();
	level.radio2->set_stream_paused(true);

	ErrorCollector errors;
	ERR_PRINT_OFF;
	for (const String pattern : { "", "House/Radio" }) {
		CHECK(server->play(pattern) == 0);
		CHECK(server->stop(pattern) == 0);
		CHECK(server->pause(pattern) == 0);
		CHECK(server->resume(pattern) == 0);
	}
	CHECK(errors.messages.size() == 8);
	CHECK(errors.messages[errors.messages.size() - 1] == "The pattern \"House/Radio\" can never fit: a path starts with \"/root\". Did you mean \"*/House/Radio\"?");
	errors.messages.clear();
	CHECK(server->play("Steps", -1.0f) == 0);
	CHECK(errors.messages.size() == 1);
	errors.messages.clear();

	CHECK(server->get_or_add_global_player("") == nullptr);
	CHECK(errors.messages.size() == 1);
	errors.messages.clear();
	CHECK(server->get_or_add_global_player("Music/Forest") == nullptr);
	REQUIRE(errors.messages.size() == 1);
	CHECK(errors.messages[0] == "A global player cannot be called \"Music/Forest\": a node name must not contain \"/\".");
	for (const String name : { "Music.Forest", "Music:Forest", "@Music", "\"Music\"", "%Music" }) {
		CHECK(server->get_or_add_global_player(name) == nullptr);
	}
	CHECK(errors.messages.size() == 6);
	ERR_PRINT_ON;

	CHECK(server->get_players().size() == 4);
	CHECK(holds(server->get_playing_players(), { level.radio }));
	CHECK(level.radio2->get_stream_paused());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-16: A global player goes on when the scene changes") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	SceneTree *tree = SceneTree::get_singleton();
	SignalRecorder recorder;
	Node *forest = memnew(Node);
	AudioStreamPlayer *birds = add_player(forest, "Birds");
	birds->set_autoplay(true);
	CHECK(tree->change_scene_to_node(forest) == OK);
	tree->process(0.01);
	CHECK(SignalRecorder::take({ "server Birds true" }));

	AudioStreamPlayer *music = server->get_or_add_global_player("Music");
	REQUIRE(music != nullptr);
	CHECK(music->get_stream().is_null());
	CHECK(String(music->get_path()) == "/root/GlobalPlayers/Music");
	CHECK(holds(server->find_players("Music"), { music }));
	music->set_stream(make_wav(10.0));
	CHECK(server->play("Music") == 1);
	CHECK(SignalRecorder::take({ "server Music true" }));
	const Ref<AudioStreamPlayback> playback = music->get_stream_playback();

	CHECK(tree->change_scene_to_node(memnew(Node)) == OK);
	tree->process(0.01);
	CHECK(SignalRecorder::take({ "server Birds false" })); // The music has no gap.
	CHECK(music->is_playing());
	CHECK(music->get_stream_playback() == playback);
	CHECK(holds(server->get_players(), { music }));

	// It also goes on while the game is paused, a player of the scene does not.
	AudioStreamPlayer *steps = add_player(tree->get_current_scene(), "Steps");
	steps->play();
	tree->set_pause(true);
	CHECK(steps->get_stream_paused());
	CHECK(holds(server->get_playing_players(), { music }));
	music->set_process_mode(Node::PROCESS_MODE_PAUSABLE);
	CHECK_FALSE(music->can_process());
	tree->set_pause(false);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-17: The same name gives the same global player") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	AudioStreamPlayer *music = server->get_or_add_global_player("Music");
	REQUIRE(music != nullptr);
	CHECK(server->get_or_add_global_player("Music") == music);
	CHECK(server->get_players().size() == 1);
	AudioStreamPlayer *wind = server->get_or_add_global_player("Wind");
	CHECK(wind != music);

	// A player of a scene with the same name is not touched, but the pattern finds both.
	AudioStreamPlayer *scene_music = add_player(SceneTree::get_singleton()->get_root(), "Music");
	CHECK(server->get_or_add_global_player("Music") == music);
	CHECK(holds(server->find_players("Music"), { music, scene_music }));
	memdelete(scene_music);

	// One that is queued for deletion gives its name to a new one.
	const ObjectID old_id = music->get_instance_id();
	music->queue_free();
	AudioStreamPlayer *new_music = server->get_or_add_global_player("Music");
	REQUIRE(new_music != nullptr);
	CHECK(new_music != music);
	CHECK(String(new_music->get_path()) == "/root/GlobalPlayers/Music");
	CHECK(holds(server->find_players("Music"), { new_music }));
	SceneTree::get_singleton()->process(0.01);
	CHECK(ObjectDB::get_instance(old_id) == nullptr);
	CHECK(server->get_or_add_global_player("Music") == new_music);
}

static void start_music() {
	AudioStreamPlayer *music = AudioStreamPlayerServer::get_singleton()->get_or_add_global_player("Music");
	REQUIRE(music != nullptr);
	music->set_stream(make_wav(10.0));
	music->play();
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-18: Music can start in _ready() of the very first scene") {
	Window *root = SceneTree::get_singleton()->get_root();
	CHECK(root->get_child_count() == 0); // Nothing in the tree before the first global player.

	Node *level = memnew(Node);
	level->connect("ready", callable_mp_static(&start_music));
	root->add_child(level);
	CHECK(root->get_child(0) == level);
	const Node *global_players = root->get_node_or_null(NodePath("GlobalPlayers"));
	REQUIRE(global_players != nullptr);
	CHECK(root->get_child_count(false) == 1); // Internal, so old projects find their children.
	CHECK(root->get_child_count() == 2);
	const AudioStreamPlayer *music = Object::cast_to<AudioStreamPlayer>(global_players->get_node_or_null(NodePath("Music")));
	REQUIRE(music != nullptr);
	CHECK(music->is_playing());
	memdelete(level);
	CHECK(music->is_playing());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-18: Music can start while the root window is busy") {
	// As in the first scene: the root window visits its children then, and `add_child()` refuses.
	Window *root = SceneTree::get_singleton()->get_root();
	Node *level = add_node(root, "Level");
	level->connect("tree_exiting", callable_mp_static(&start_music));
	root->remove_child(level);
	memdelete(level);

	const AudioStreamPlayer *music = Object::cast_to<AudioStreamPlayer>(root->get_node_or_null(NodePath("GlobalPlayers/Music")));
	REQUIRE(music != nullptr);
	CHECK(music->is_inside_tree());
	CHECK(music->is_ready());
	CHECK(music->is_playing());
	CHECK(root->get_child_count(false) == 0);
	CHECK(root->get_child_count() == 1);
	CHECK(root->get_child(0) == music->get_parent());
}

static void find_music_at_the_end(AudioStreamPlayer *p_music) {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	CHECK(server->get_or_add_global_player("Music") == p_music);
	CHECK(server->stop("Music") == 1);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-16: Global players leave the tree after the scenes when the game ends") {
	SceneTree *tree = SceneTree::get_singleton();
	Node *level = add_node(tree->get_root(), "Level");
	start_music();
	AudioStreamPlayer *music = AudioStreamPlayerServer::get_singleton()->get_or_add_global_player("Music");
	level->connect("tree_exiting", callable_mp_static(&find_music_at_the_end).bind(music));
	tree->finalize();
	CHECK(AudioStreamPlayerServer::get_singleton()->get_players().is_empty());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-17: Another node called GlobalPlayers is not used") {
	Node *other = add_node(SceneTree::get_singleton()->get_root(), "GlobalPlayers");
	ErrorCollector errors;
	ERR_PRINT_OFF;
	CHECK(AudioStreamPlayerServer::get_singleton()->get_or_add_global_player("Music") == nullptr);
	ERR_PRINT_ON;
	CHECK(errors.messages.size() == 1);
	CHECK(other->get_child_count() == 0);
	memdelete(other);
	CHECK(AudioStreamPlayerServer::get_singleton()->get_or_add_global_player("Music") != nullptr);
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

static Ref<AudioCommand> make_command(AudioCommand::Command p_type, const StringName &p_channel, float p_fade_time = -1.0f) {
	Ref<AudioCommand> command;
	command.instantiate();
	command->set_command(p_type);
	command->set_channel(p_channel);
	command->set_fade_time(p_fade_time);
	return command;
}

// A saved WAV for `stream_path`, removed at the end of the test case.
struct SongFile {
	String path;

	explicit SongFile(const String &p_file) {
		path = TestUtils::get_temp_path(p_file);
		CHECK(ResourceSaver::save(make_wav(10.0), path) == OK);
	}
	~SongFile() { DirAccess::remove_absolute(path); }
};

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Play") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	SongFile song("player_server_play.wav");

	// Without a `stream_path`, the stream of the player.
	const Ref<AudioStream> own_stream = level.radio->get_stream();
	Ref<AudioCommand> play = make_command(AudioCommand::COMMAND_PLAY, "/root/Level/House/Radio");
	play->set_position(2.0f);
	CHECK(server->execute(play) == OK);
	CHECK(holds(server->get_playing_players(), { level.radio }));
	CHECK(level.radio->get_stream() == own_stream);
	CHECK(level.radio->get_playback_position() >= 1.9f);

	// With one, every player that fits gets it.
	play->set_channel("Steps");
	play->set_stream_path(song.path);
	CHECK(server->execute(play) == OK);
	CHECK(holds(server->get_playing_players(), { level.radio, level.steps_a, level.steps_b }));
	CHECK(level.steps_a->get_stream()->get_path() == song.path);
	CHECK(level.steps_b->get_stream() == level.steps_a->get_stream());
	CHECK(level.steps_a->get_playback_position() >= 1.9f);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Toggle looks at each player on its own") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	level.steps_a->play();
	level.radio->play();
	level.radio->set_stream_paused(true);

	const Ref<AudioCommand> toggle = make_command(AudioCommand::COMMAND_TOGGLE, "*");
	CHECK(server->execute(toggle) == OK);
	CHECK(holds(server->get_playing_players(), { level.radio2, level.steps_b }));
	CHECK_FALSE(level.radio->has_stream_playback()); // A paused one stops.
	CHECK(server->execute(toggle) == OK);
	CHECK(holds(server->get_playing_players(), { level.radio, level.steps_a }));

	// It stops with `fade_time`, and does not need the file of `stream_path` for that.
	const Ref<AudioCommand> fading = make_command(AudioCommand::COMMAND_TOGGLE, "/root/Level/EnemyA/Steps", 0.5f);
	fading->set_stream_path(TestUtils::get_temp_path("player_server_nothing.wav"));
	CHECK(server->execute(fading) == OK);
	CHECK(level.steps_a->is_fading());
	SceneTree::get_singleton()->process(0.3);
	CHECK(level.steps_a->has_stream_playback());
	SceneTree::get_singleton()->process(0.3);
	CHECK_FALSE(level.steps_a->has_stream_playback());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Stop") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	server->play("*");
	CHECK(server->execute(make_command(AudioCommand::COMMAND_STOP, "Radio*")) == OK); // A negative time stops at once.
	CHECK(holds(server->get_playing_players(), { level.steps_a, level.steps_b }));

	CHECK(server->execute(make_command(AudioCommand::COMMAND_STOP, "Steps", 0.5f)) == OK);
	CHECK(level.steps_a->is_fading());
	SceneTree::get_singleton()->process(0.3);
	CHECK(holds(server->get_playing_players(), { level.steps_a, level.steps_b }));
	SceneTree::get_singleton()->process(0.3);
	CHECK(server->get_playing_players().is_empty());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Commands Pause and Resume") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	server->play("*");
	CHECK(server->execute(make_command(AudioCommand::COMMAND_PAUSE, "/root/Level/House/*")) == OK);
	CHECK(level.radio->get_stream_paused());
	CHECK(holds(server->get_playing_players(), { level.steps_a, level.steps_b }));
	CHECK(server->execute(make_command(AudioCommand::COMMAND_RESUME, "Radio")) == OK);
	CHECK(holds(server->get_playing_players(), { level.radio, level.steps_a, level.steps_b }));
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Fade In") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	SongFile song("player_server_fade_in.wav");

	CHECK(server->execute(make_command(AudioCommand::COMMAND_FADE_IN, "Steps", 1.0f)) == OK);
	CHECK(holds(server->get_playing_players(), { level.steps_a, level.steps_b }));
	CHECK(level.steps_a->get_fade_gain() == doctest::Approx(0.0f));
	SceneTree::get_singleton()->process(0.5);
	CHECK(level.steps_a->get_fade_gain() == doctest::Approx(0.5f));
	SceneTree::get_singleton()->process(0.6);
	CHECK(level.steps_a->get_fade_gain() == doctest::Approx(1.0f));
	CHECK_FALSE(level.steps_a->is_fading());

	// With a `stream_path`, it cross-fades to it. `fade_curve` is used.
	const Ref<AudioCommand> other_song = make_command(AudioCommand::COMMAND_FADE_IN, "/root/Level/EnemyA/Steps", 1.0f);
	other_song->set_stream_path(song.path);
	other_song->set_fade_curve(AudioMixerServer::FADE_CURVE_EASE_IN);
	CHECK(server->execute(other_song) == OK);
	CHECK(level.steps_a->get_stream()->get_path() == song.path);
	SceneTree::get_singleton()->process(0.5);
	CHECK(level.steps_a->get_fade_gain() == doctest::Approx(0.25f));

	// A negative time acts at once.
	CHECK(server->execute(make_command(AudioCommand::COMMAND_FADE_IN, "Radio")) == OK);
	SceneTree::get_singleton()->process(0.01);
	CHECK(level.radio->get_fade_gain() == doctest::Approx(1.0f));
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Fade Out") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	level.radio->play();
	level.steps_a->play();

	const Ref<AudioCommand> fade_out = make_command(AudioCommand::COMMAND_FADE_OUT, "/root/Level/House/Radio", 1.0f);
	fade_out->set_fade_curve(AudioMixerServer::FADE_CURVE_EASE_IN);
	CHECK(server->execute(fade_out) == OK);
	SceneTree::get_singleton()->process(0.5);
	CHECK(level.radio->get_fade_gain() == doctest::Approx(0.75f));
	SceneTree::get_singleton()->process(0.6);
	CHECK_FALSE(level.radio->has_stream_playback());
	CHECK(holds(server->get_playing_players(), { level.steps_a }));

	CHECK(server->execute(make_command(AudioCommand::COMMAND_FADE_OUT, "Steps")) == OK);
	SceneTree::get_singleton()->process(0.01);
	CHECK_FALSE(level.steps_a->has_stream_playback());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Cross Fade") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	SongFile song("player_server_cross_fade.wav");
	level.radio->play();
	SignalRecorder recorder;

	const Ref<AudioCommand> cross_fade = make_command(AudioCommand::COMMAND_CROSS_FADE, "Radio*", 1.0f);
	cross_fade->set_stream_path(song.path);
	CHECK(server->execute(cross_fade) == OK);
	CHECK(SignalRecorder::take({ "server Radio2 true" })); // The radio has no gap, the silent one starts.
	CHECK(level.radio->get_stream()->get_path() == song.path);
	CHECK(level.radio->is_fading());
	SceneTree::get_singleton()->process(0.5);
	CHECK(level.radio->get_fade_gain() == doctest::Approx(0.5f));
	SceneTree::get_singleton()->process(0.6);
	CHECK_FALSE(level.radio->is_fading());
	CHECK(holds(server->get_playing_players(), { level.radio, level.radio2 }));
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Set Volume") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	SceneTree *tree = SceneTree::get_singleton();
	Level level;

	// At once, also on a silent player.
	const Ref<AudioCommand> volume = make_command(AudioCommand::COMMAND_SET_VOLUME, "Steps");
	volume->set_volume_db(-6.0f);
	CHECK(server->execute(volume) == OK);
	CHECK(level.steps_a->get_volume_db() == doctest::Approx(-6.0f));
	CHECK(level.steps_b->get_volume_db() == doctest::Approx(-6.0f));
	CHECK(level.radio->get_volume_db() == doctest::Approx(0.0f));

	// Over time in a straight line, without the `fade_curve`.
	volume->set_channel("Radio");
	volume->set_volume_db(-18.0f);
	volume->set_fade_time(0.5f);
	volume->set_fade_curve(AudioMixerServer::FADE_CURVE_EASE_IN);
	CHECK(server->execute(volume) == OK);
	CHECK(level.radio->get_volume_db() == doctest::Approx(0.0f));
	tree->process(0.25);
	CHECK(level.radio->get_volume_db() == doctest::Approx(-9.0f));

	// It waits in the pause menu, because the player does.
	tree->set_pause(true);
	tree->process(1.0);
	CHECK(level.radio->get_volume_db() == doctest::Approx(-9.0f));
	tree->set_pause(false);

	// A new one replaces it and starts where the volume is.
	volume->set_volume_db(-1.0f);
	volume->set_fade_time(1.0f);
	CHECK(server->execute(volume) == OK);
	tree->process(0.5);
	CHECK(level.radio->get_volume_db() == doctest::Approx(-5.0f));
	volume->set_volume_db(-3.0f);
	volume->set_fade_time(-1.0f);
	CHECK(server->execute(volume) == OK);
	tree->process(1.0);
	CHECK(level.radio->get_volume_db() == doctest::Approx(-3.0f));

	// A player that leaves the tree has its new volume when it comes back.
	volume->set_volume_db(-12.0f);
	volume->set_fade_time(1.0f);
	CHECK(server->execute(volume) == OK);
	tree->process(0.5);
	level.house->remove_child(level.radio);
	CHECK(level.radio->get_volume_db() == doctest::Approx(-12.0f));
	level.house->add_child(level.radio);
	level.radio->set_volume_db(0.0f);
	tree->process(1.0);
	CHECK(level.radio->get_volume_db() == doctest::Approx(0.0f));

	// A player that is freed while it fades does no harm.
	CHECK(server->execute(volume) == OK);
	memdelete(level.radio);
	tree->process(1.0);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Set Pitch") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	const Ref<AudioCommand> pitch = make_command(AudioCommand::COMMAND_SET_PITCH, "Radio*");
	pitch->set_pitch_scale(0.8f);
	CHECK(server->execute(pitch) == OK);
	CHECK(level.radio->get_pitch_scale() == doctest::Approx(0.8f));
	CHECK(level.radio2->get_pitch_scale() == doctest::Approx(0.8f));
	CHECK(level.steps_a->get_pitch_scale() == doctest::Approx(1.0f));
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Seek") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	level.radio->play();
	const Ref<AudioCommand> seek = make_command(AudioCommand::COMMAND_SEEK, "Radio*");
	seek->set_position(5.0f);
	CHECK(server->execute(seek) == OK); // Radio2 does not play, one is enough.
	CHECK(level.radio->get_playback_position() >= 4.9f);
	CHECK_FALSE(level.radio2->has_stream_playback());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Switch To Clip") {
	if (!ClassDB::class_exists("AudioStreamInteractive")) {
		return; // Built without the module interactive_music.
	}
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	const Ref<AudioStream> music = Object::cast_to<AudioStream>(ClassDB::instantiate("AudioStreamInteractive"));
	REQUIRE(music.is_valid());
	music->call("set_clip_count", 2);
	music->call("set_clip_name", 0, "Calm");
	music->call("set_clip_stream", 0, make_wav(10.0));
	music->call("set_clip_name", 1, "Battle");
	music->call("set_clip_stream", 1, make_wav(10.0));
	level.radio->set_stream(music);
	server->play("*");

	const Ref<AudioCommand> clip = make_command(AudioCommand::COMMAND_SWITCH_TO_CLIP, "*");
	clip->set_clip_name("Battle");
	CHECK(server->execute(clip) == OK); // The other three play a WAV, one is enough.
	CHECK(String(level.radio->get_stream_playback()->get_parameter("switch_to_clip")) == "Battle");
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Command Stop All") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	ErrorCollector errors;
	CHECK(server->execute(make_command(AudioCommand::COMMAND_STOP_ALL, StringName())) == OK); // Without a player.

	Level level;
	server->play("*");
	level.radio->set_stream_paused(true);
	CHECK(server->execute(make_command(AudioCommand::COMMAND_STOP_ALL, StringName(), 0.5f)) == OK);
	CHECK_FALSE(level.radio->has_stream_playback());
	CHECK(level.steps_a->is_fading());
	CHECK(server->execute(make_command(AudioCommand::COMMAND_STOP_ALL, "Radio")) == OK); // It needs no channel.
	CHECK(server->get_playing_players().is_empty());
	CHECK(errors.messages.is_empty());
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-13: Commands reach 2D and 3D players") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	LocalVector<Node *> doors;
#ifndef _2D_DISABLED
	AudioStreamPlayer2D *player_2d = memnew(AudioStreamPlayer2D);
	player_2d->set_stream(make_wav(10.0));
	doors.push_back(player_2d);
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	AudioStreamPlayer3D *player_3d = memnew(AudioStreamPlayer3D);
	player_3d->set_stream(make_wav(10.0));
	doors.push_back(player_3d);
#endif // _3D_DISABLED
	for (Node *door : doors) {
		door->set_name("Door");
		level.root->add_child(door);
		const String path = String(door->get_path());
		CHECK(server->execute(make_command(AudioCommand::COMMAND_PLAY, path)) == OK);
		CHECK(holds(server->get_playing_players(), { door }));
		const Ref<AudioCommand> volume = make_command(AudioCommand::COMMAND_SET_VOLUME, path, 0.5f);
		volume->set_volume_db(-10.0f);
		CHECK(server->execute(volume) == OK);
		SceneTree::get_singleton()->process(0.6);
		CHECK(double(door->get("volume_db")) == doctest::Approx(-10.0));
		CHECK(server->execute(make_command(AudioCommand::COMMAND_TOGGLE, path)) == OK);
		CHECK(server->get_playing_players().is_empty());
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-14: Queue commands and one-shots name AudioMixerServer") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	level.radio->play();
	ErrorCollector errors;
	ERR_PRINT_OFF;
	for (const AudioCommand::Command type : { AudioCommand::COMMAND_ENQUEUE, AudioCommand::COMMAND_DEQUEUE, AudioCommand::COMMAND_CLEAR, AudioCommand::COMMAND_SET_QUEUE_INDEX, AudioCommand::COMMAND_PLAY_NEXT, AudioCommand::COMMAND_PLAY_PREVIOUS }) {
		const Ref<AudioCommand> command = make_command(type, "Radio");
		command->set_command_name("next_song");
		CHECK(server->execute(command) == ERR_UNAVAILABLE);
		CHECK(errors.take(vformat("Audio command \"next_song\" (%s) failed: players have no queue. Run it with AudioMixerServer.", AudioCommand::get_command_label(type))));
	}
	CHECK(server->execute(make_command(AudioCommand::COMMAND_PLAY_ONE_SHOT, "Radio")) == ERR_UNAVAILABLE);
	CHECK(errors.take("Audio command Play One Shot failed: players have no one-shots. Run it with AudioMixerServer."));
	ERR_PRINT_ON;
	CHECK(errors.warnings == 0);
	CHECK(holds(server->get_playing_players(), { level.radio }));
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-11: A wrong command gives an error and changes nothing") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	level.radio->play();
	const Ref<AudioStream> own_stream = level.radio->get_stream();
	ErrorCollector errors;
	ERR_PRINT_OFF;

	CHECK(server->execute(Ref<AudioCommand>()) == ERR_INVALID_PARAMETER);
	CHECK(errors.messages.size() == 1);
	CHECK(server->execute_commands(Ref<AudioCommands>()) == ERR_INVALID_PARAMETER);
	CHECK(errors.messages.size() == 2);
	CHECK(server->execute(make_command(AudioCommand::COMMAND_STOP, StringName())) == ERR_INVALID_PARAMETER);
	CHECK(errors.messages.size() == 3);
	errors.messages.clear();
	CHECK(server->execute(make_command(AudioCommand::COMMAND_STOP, "House/Radio")) == ERR_INVALID_PARAMETER);
	CHECK(errors.take("Audio command Stop failed: The pattern \"House/Radio\" can never fit: a path starts with \"/root\". Did you mean \"*/House/Radio\"?"));

	CHECK(server->execute(make_command(AudioCommand::COMMAND_CROSS_FADE, "Radio")) == ERR_INVALID_PARAMETER); // No `stream_path`.
	CHECK(server->execute(make_command(AudioCommand::COMMAND_SWITCH_TO_CLIP, "Radio")) == ERR_INVALID_PARAMETER); // No `clip_name`.
	const Ref<AudioCommand> pitch = make_command(AudioCommand::COMMAND_SET_PITCH, "Radio");
	pitch->set_pitch_scale(0.0f);
	CHECK(server->execute(pitch) == ERR_INVALID_PARAMETER);
	CHECK(errors.messages.size() == 3);

	// The stream file is missing or is no audio.
	const Ref<AudioCommand> play = make_command(AudioCommand::COMMAND_PLAY, "Radio");
	play->set_stream_path(TestUtils::get_temp_path("player_server_nothing.wav"));
	CHECK(server->execute(play) == ERR_FILE_NOT_FOUND);
	CHECK(errors.messages.size() == 4);
	const String no_audio = TestUtils::get_temp_path("player_server_no_audio.tres");
	Ref<AudioCommands> no_stream;
	no_stream.instantiate();
	CHECK(ResourceSaver::save(no_stream, no_audio) == OK);
	play->set_stream_path(no_audio);
	CHECK(server->execute(play) == ERR_FILE_UNRECOGNIZED);
	CHECK(errors.messages.size() == 5);
	DirAccess::remove_absolute(no_audio);
	ERR_PRINT_ON;

	CHECK(errors.warnings == 0);
	CHECK(holds(server->get_playing_players(), { level.radio }));
	CHECK(level.radio->get_stream() == own_stream);
	CHECK(level.radio->get_pitch_scale() == doctest::Approx(1.0f));
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-14: Players fit, but none can do it") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	level.radio->set_stream(Ref<AudioStream>());
	ErrorCollector errors;
	ERR_PRINT_OFF;
	CHECK(server->execute(make_command(AudioCommand::COMMAND_SEEK, "Radio")) == ERR_UNAVAILABLE);
	CHECK(errors.take("Audio command Seek failed: no player that fits \"Radio\" is playing."));
	for (const AudioCommand::Command type : { AudioCommand::COMMAND_PLAY, AudioCommand::COMMAND_TOGGLE, AudioCommand::COMMAND_FADE_IN, AudioCommand::COMMAND_STOP, AudioCommand::COMMAND_PAUSE, AudioCommand::COMMAND_RESUME, AudioCommand::COMMAND_FADE_OUT }) {
		CHECK(server->execute(make_command(type, "Radio")) == ERR_UNAVAILABLE);
		CHECK(errors.messages.size() == 1);
		errors.messages.clear();
	}
	level.steps_a->play();
	const Ref<AudioCommand> clip = make_command(AudioCommand::COMMAND_SWITCH_TO_CLIP, "Steps");
	clip->set_clip_name("Battle");
	CHECK(server->execute(clip) == ERR_UNAVAILABLE); // A WAV is not an AudioStreamInteractive.
	CHECK(errors.messages.size() == 1);

	// A seek does nothing on a paused player.
	level.steps_a->set_stream_paused(true);
	CHECK(server->execute(make_command(AudioCommand::COMMAND_SEEK, "Steps")) == ERR_UNAVAILABLE);
	ERR_PRINT_ON;
	CHECK(errors.warnings == 0);
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-10: A command that finds no player gives one warning per pattern") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	ErrorCollector errors;
	ERR_PRINT_OFF;
	const Ref<AudioCommand> quiet = make_command(AudioCommand::COMMAND_SET_VOLUME, "Step");
	quiet->set_command_name("quiet_steps");
	CHECK(server->execute(quiet) == ERR_DOES_NOT_EXIST);
	CHECK(errors.warnings == 1);
	CHECK(errors.take("Audio command \"quiet_steps\" (Set Volume) found no player for \"Step\"."));
	CHECK(server->execute(quiet) == ERR_DOES_NOT_EXIST);
	CHECK(errors.messages.is_empty());
	quiet->set_channel("Stepp");
	CHECK(server->execute(quiet) == ERR_DOES_NOT_EXIST);
	CHECK(errors.warnings == 2);
	ERR_PRINT_ON;
}

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] A command with a loop_mode runs and gives one warning") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	const Ref<AudioCommand> play = make_command(AudioCommand::COMMAND_PLAY, "Steps");
	play->set_loop_mode(AudioCommand::LOOP_MODE_ON);
	ErrorCollector errors;
	ERR_PRINT_OFF;
	CHECK(server->execute(play) == OK);
	ERR_PRINT_ON;
	CHECK(errors.messages.size() == 1); // Not one per player.
	CHECK(errors.warnings == 1);
	CHECK(holds(server->get_playing_players(), { level.steps_a, level.steps_b }));
}

#ifndef DISABLE_DEPRECATED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-15: An old file with audio commands still runs on the mixer") {
	AudioMixerServer *mixer = AudioMixerServer::get_singleton();
	REQUIRE(mixer != nullptr);
	Ref<AudioMixerChannel> channel;
	channel.instantiate();
	channel->set_channel_name("music");
	mixer->add_channel(channel);
	AudioStreamPlayer *player = add_player(SceneTree::get_singleton()->get_root(), "music"); // Not meant by the mixer.
	const SongFile song("player_server_old_song.wav");

	const String path = TestUtils::get_temp_path("player_server_old_commands.tres");
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(vformat("[gd_resource type=\"AudioCommandList\" format=3]\n\n[sub_resource type=\"AudioCommand\" id=\"1\"]\ncommand_name = &\"song\"\nchannel = &\"music\"\nstream_path = \"%s\"\n\n[resource]\ncommands = [SubResource(\"1\")]\n", song.path));
	file.unref();
	const Ref<AudioCommands> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	DirAccess::remove_absolute(path);
	REQUIRE(loaded.is_valid());

	CHECK(mixer->register_commands(loaded) == OK);
	CHECK(mixer->execute_named("song") == OK);
	CHECK(mixer->is_playing("music"));
	CHECK_FALSE(player->has_stream_playback());

	mixer->reset();
	memdelete(player);
	OS::get_singleton()->delay_usec(100000); // The audio thread removes stopped playbacks in its next step.
}
#endif // DISABLE_DEPRECATED

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-14: All commands of a file run, the first error is returned") {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	Level level;
	Ref<AudioCommands> list;
	list.instantiate();
	list->add_command(make_command(AudioCommand::COMMAND_PLAY, "Radio*"));
	list->add_command(make_command(AudioCommand::COMMAND_PLAY_NEXT, "Radio"));
	list->add_command(make_command(AudioCommand::COMMAND_CROSS_FADE, "Radio"));
	const Ref<AudioCommand> volume = make_command(AudioCommand::COMMAND_SET_VOLUME, "Steps");
	volume->set_volume_db(-18.0f);
	list->add_command(volume);
	const String path = TestUtils::get_temp_path("player_server_commands.tres");
	CHECK(ResourceSaver::save(list, path) == OK);
	const Ref<AudioCommands> loaded = ResourceLoader::load(path, "AudioCommands", ResourceLoader::CACHE_MODE_IGNORE);
	DirAccess::remove_absolute(path);
	REQUIRE(loaded.is_valid());

	ErrorCollector errors;
	ERR_PRINT_OFF;
	CHECK(server->execute_commands(loaded) == ERR_UNAVAILABLE); // Play Next, not the one of Cross Fade.
	ERR_PRINT_ON;
	CHECK(errors.messages.size() == 2);
	CHECK(holds(server->get_playing_players(), { level.radio, level.radio2 }));
	CHECK(level.steps_b->get_volume_db() == doctest::Approx(-18.0f));

	Ref<AudioCommands> good;
	good.instantiate();
	CHECK(server->execute_commands(good) == OK);
	good->add_command(volume);
	CHECK(server->execute_commands(good) == OK);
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

	ErrorCollector errors;
	ERR_PRINT_OFF;
	CHECK(server->get_or_add_global_player("Music") == nullptr);
	ERR_PRINT_ON;
	CHECK(errors.messages.size() == 1);
	SceneTree *editor_tree = memnew(SceneTree);
	const Window *editor_root = editor_tree->get_root();
	CHECK(editor_root->get_child_count() == 0); // No `GlobalPlayers`.
	memdelete(editor_tree);
	Engine::get_singleton()->set_editor_hint(false);
	CHECK(SignalRecorder::take({}));
}
#endif // TOOLS_ENABLED

#ifdef THREADS_ENABLED
struct ThreadResult {
	bool empty = false;
};

static void call_from_thread(void *p_result) {
	AudioStreamPlayerServer *server = AudioStreamPlayerServer::get_singleton();
	const bool unchanged = server->play("*") == 0 && server->stop("*") == 0 && server->pause("*") == 0 && server->resume("*") == 0 && server->get_or_add_global_player("Music") == nullptr && server->execute(Ref<AudioCommand>()) == ERR_UNAVAILABLE && server->execute_commands(Ref<AudioCommands>()) == ERR_UNAVAILABLE;
	static_cast<ThreadResult *>(p_result)->empty = unchanged && server->get_players().is_empty() && server->get_playing_players().is_empty() && server->find_players("*").is_empty() && server->find_player("*") == nullptr;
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
	CHECK(level.radio->is_playing());
	REQUIRE(errors.messages.size() == 11);
	for (const String &message : errors.messages) {
		CHECK(message == "AudioStreamPlayerServer: call it on the main thread only.");
	}
}
#endif // THREADS_ENABLED

#ifdef DEBUG_ENABLED
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-20: Debugger rows of playing, paused and stopped players") {
	Level level;
	level.radio2->get_stream()->set_path_cache("res://radio.wav");
	level.radio2->play();
	level.radio2->set_stream_paused(true);
	level.steps_a->get_stream()->set_name("Creak");
	level.steps_a->set_volume_db(-6.0);
	level.steps_a->play();
	level.steps_b->set_stream(Ref<AudioStream>());

	LocalVector<AudioStreamPlayerServer::PlayerRow> rows;
	CHECK(AudioStreamPlayerServer::get_singleton()->get_player_rows(rows) == 4);
	REQUIRE(rows.size() == 4);
	// Stopped players come last, else the order of entering.
	CHECK(rows[0].player_id == level.radio2->get_instance_id());
	CHECK(rows[1].player_id == level.steps_a->get_instance_id());
	CHECK(rows[2].player_id == level.radio->get_instance_id());
	CHECK(rows[3].player_id == level.steps_b->get_instance_id());

	CHECK(rows[0].path == "/root/Level/House/Radio2");
	CHECK(rows[0].state == AudioStreamPlayerServer::ROW_PAUSED);
	CHECK(rows[0].stream == "res://radio.wav");
	CHECK(rows[0].length == doctest::Approx(10.0));
	CHECK(rows[1].state == AudioStreamPlayerServer::ROW_PLAYING);
	CHECK(rows[1].stream == "Creak");
	CHECK(rows[1].bus == StringName("Master"));
	CHECK(rows[1].volume_db == doctest::Approx(-6.0));
	CHECK(rows[2].state == AudioStreamPlayerServer::ROW_STOPPED);
	CHECK(rows[2].stream == "AudioStreamWAV");
	CHECK(rows[2].position == 0.0);
	CHECK(rows[2].player_class == AudioStreamPlayerServer::ROW_PLAYER);
	CHECK(rows[3].stream.is_empty());
	CHECK(rows[3].length == 0.0);
}

#if !defined(_2D_DISABLED) && !defined(_3D_DISABLED)
TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-20: A debugger row tells the class of the player") {
	Node *root = add_node(SceneTree::get_singleton()->get_root(), "Level");
	root->add_child(memnew(AudioStreamPlayer2D));
	root->add_child(memnew(AudioStreamPlayer3D));

	LocalVector<AudioStreamPlayerServer::PlayerRow> rows;
	AudioStreamPlayerServer::get_singleton()->get_player_rows(rows);
	REQUIRE(rows.size() == 2);
	CHECK(rows[0].player_class == AudioStreamPlayerServer::ROW_PLAYER_2D);
	CHECK(rows[1].player_class == AudioStreamPlayerServer::ROW_PLAYER_3D);

	memdelete(root);
}
#endif // !_2D_DISABLED && !_3D_DISABLED

TEST_CASE("[SceneTree][Audio][AudioStreamPlayerServer] REQ-20: Above 500 players the stopped ones are left out first") {
	Node *root = add_node(SceneTree::get_singleton()->get_root(), "Crowd");
	LocalVector<AudioStreamPlayer *> stopped;
	for (int i = 0; i < 500; i++) {
		stopped.push_back(memnew(AudioStreamPlayer));
		root->add_child(stopped[i]);
	}
	AudioStreamPlayer *playing = add_player(root, "Last");
	playing->play();

	LocalVector<AudioStreamPlayerServer::PlayerRow> rows;
	CHECK(AudioStreamPlayerServer::get_singleton()->get_player_rows(rows) == 501);
	REQUIRE(rows.size() == 500);
	CHECK(rows[0].player_id == playing->get_instance_id());
	CHECK(rows[1].player_id == stopped[0]->get_instance_id());
	CHECK(rows[499].player_id == stopped[498]->get_instance_id());

	memdelete(root);
}

#ifdef TOOLS_ENABLED
// Stands for the connection to the editor and keeps the last message.
class FakeDebugger final : public EngineDebugger {
public:
	String message;
	Array data;
	int count = 0;

	void send_message(const String &p_msg, const Array &p_data) override {
		message = p_msg;
		data = p_data;
		count++;
	}
	void send_error(const String &p_func, const String &p_file, int p_line, const String &p_err, const String &p_descr, bool p_editor_notify, ErrorHandlerType p_type) override {}
	void debug(bool p_can_continue = true, bool p_is_error_breakpoint = false) override {}

	FakeDebugger() {
		singleton = this;
		script_debugger = memnew(ScriptDebugger);
	}
};

// The tab "Audio Players" with the seven players of the mockup. The theme holds only what the tests compare.
struct PlayersTab {
	const Color gray = Color(0.1, 0.2, 0.3);
	const Color yellow = Color(0.9, 0.8, 0.1);
	Ref<ImageTexture> icons[3];
	AudioPlayersDebuggerPanel *panel = nullptr;
	LineEdit *filter = nullptr;
	CheckBox *playing_only = nullptr;
	Label *count = nullptr;
	TextureRect *left_out = nullptr;
	Tree *tree = nullptr;
	Label *empty = nullptr;

	// In the order of `AudioStreamPlayerServer::PlayerRow`.
	static Array make_row(int p_id, const String &p_path, const String &p_stream, const StringName &p_bus, double p_position, double p_length, float p_volume_db, int p_state, int p_class) {
		Array row;
		row.push_back(p_id);
		row.push_back(p_path);
		row.push_back(p_stream);
		row.push_back(p_bus);
		row.push_back(p_position);
		row.push_back(p_length);
		row.push_back(p_volume_db);
		row.push_back(p_state);
		row.push_back(p_class);
		return row;
	}

	static Array make_rows() {
		Array rows;
		rows.push_back(make_row(1, "/root/GlobalPlayers/Music", "res://music/forest.ogg", "Music", 42.9, 130.0, -6.0, 1, 0));
		rows.push_back(make_row(2, "/root/Level/House/Radio", "res://sfx/radio.ogg", "SFX", 7.0, 30.0, 0.0, 2, 2));
		rows.push_back(make_row(3, "/root/Level/House/Fridge", "res://sfx/hum.wav", "SFX", 1.0, 2.0, -18.0, 1, 2));
		rows.push_back(make_row(4, "/root/Level/Goblin/Steps", "res://sfx/steps.wav", "SFX", 0.0, 1.0, -3.0, 1, 2));
		rows.push_back(make_row(5, "/root/Level/Orc/Steps", "res://sfx/steps.wav", "SFX", 0.0, 1.0, -3.0, 1, 1));
		rows.push_back(make_row(6, "/root/Level/Door/Creak", "res://sfx/creak.wav", "SFX", 0.0, 3.0, 0.0, 0, 2));
		rows.push_back(make_row(7, "/root/Level/Hud/Coin", "", "Master", 0.0, 0.0, 0.0, 0, 0));
		return rows;
	}

	void type(const String &p_text) {
		filter->set_text(p_text);
		filter->emit_signal(SNAME("text_changed"), p_text);
	}

	// The cells of all rows, "|" between the columns.
	Vector<String> get_lines() const {
		Vector<String> lines;
		for (TreeItem *item = tree->get_root()->get_first_child(); item; item = item->get_next()) {
			Vector<String> cells;
			for (int column = 0; column < tree->get_columns(); column++) {
				cells.push_back(item->get_text(column));
			}
			lines.push_back(String("|").join(cells));
		}
		return lines;
	}

	TreeItem *get_item(int p_index) const { return tree->get_root()->get_child(p_index); }

	PlayersTab() {
		Ref<Theme> theme;
		theme.instantiate();
		const char *names[3] = { "AudioStreamPlayer", "AudioStreamPlayer2D", "AudioStreamPlayer3D" };
		for (int i = 0; i < 3; i++) {
			icons[i] = ImageTexture::create_from_image(Image::create_empty(16, 16, false, Image::FORMAT_RGBA8));
			theme->set_icon(names[i], "EditorIcons", icons[i]);
		}
		theme->set_color("font_unselected_color", "TabContainer", gray);
		theme->set_color("warning_color", "Editor", yellow);

		panel = memnew(AudioPlayersDebuggerPanel(Ref<EditorDebuggerSession>()));
		panel->set_theme(theme);
		SceneTree::get_singleton()->get_root()->add_child(panel);
		filter = Object::cast_to<LineEdit>(panel->find_child("Filter Players", true, false));
		playing_only = Object::cast_to<CheckBox>(panel->find_child("Playing Only", true, false));
		count = Object::cast_to<Label>(panel->find_child("Count", true, false));
		left_out = Object::cast_to<TextureRect>(panel->find_child("Left Out", true, false));
		tree = Object::cast_to<Tree>(panel->find_child("Tree", true, false));
		empty = Object::cast_to<Label>(panel->find_child("Empty", true, false));
	}
	~PlayersTab() { memdelete(panel); }
};

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-20: Six columns, playing and paused players at first") {
	PlayersTab tab;
	CHECK(tab.panel->get_name() == StringName("Audio Players"));
	const Vector<String> titles = { "Player", "State", "Stream", "Bus", "Position", "Volume" };
	REQUIRE(tab.tree->get_columns() == titles.size());
	for (int column = 0; column < titles.size(); column++) {
		CHECK(tab.tree->get_column_title(column) == titles[column]);
		CHECK(tab.tree->get_column_title_alignment(column) == HORIZONTAL_ALIGNMENT_LEFT);
	}

	tab.panel->set_state(PlayersTab::make_rows(), 7);
	CHECK(tab.playing_only->is_pressed());
	Vector<String> expected = {
		"/root/GlobalPlayers/Music|Playing|res://music/forest.ogg|Music|0:42 / 2:10|-6.0 dB",
		"/root/Level/House/Radio|Paused|res://sfx/radio.ogg|SFX|0:07 / 0:30|0.0 dB",
		"/root/Level/House/Fridge|Playing|res://sfx/hum.wav|SFX|0:01 / 0:02|-18.0 dB",
		"/root/Level/Goblin/Steps|Playing|res://sfx/steps.wav|SFX|0:00 / 0:01|-3.0 dB",
		"/root/Level/Orc/Steps|Playing|res://sfx/steps.wav|SFX|0:00 / 0:01|-3.0 dB",
	};
	CHECK(tab.get_lines() == expected);
	CHECK(tab.count->get_text() == "5 of 7 players");
	CHECK_FALSE(tab.empty->is_visible());
	CHECK(tab.get_item(0)->get_icon(0) == tab.icons[0]);
	CHECK(tab.get_item(1)->get_icon(0) == tab.icons[2]);
	CHECK(tab.get_item(4)->get_icon(0) == tab.icons[1]);

	tab.playing_only->set_pressed(false);
	expected.push_back("/root/Level/Door/Creak|Stopped|res://sfx/creak.wav|SFX|0:00 / 0:03|0.0 dB");
	expected.push_back("/root/Level/Hud/Coin|Stopped|no stream|Master||0.0 dB");
	CHECK(tab.get_lines() == expected);
	CHECK(tab.count->get_text() == "7 players");
	for (int column = 0; column < titles.size(); column++) {
		CHECK(tab.get_item(5)->get_custom_color(column) == tab.gray);
		CHECK(tab.get_item(4)->get_custom_color(column) != tab.gray);
	}
}

TEST_CASE("[SceneTree][Audio][AudioPlayersDebuggerPanel] REQ-20: The tab shows what the game answers") {
	Level level;
	level.radio->get_stream()->set_path_cache("res://radio.wav");
	level.radio->set_volume_db(-6.0);
	level.radio->play();
	level.radio->set_stream_paused(true);

	Array answer;
	{
		FakeDebugger debugger;
		bool captured = false;
		CHECK(EngineDebugger::get_singleton()->capture_parse(AudioStreamPlayerServer::DEBUGGER_CAPTURE, "unknown", Array(), captured) == OK);
		CHECK_FALSE(captured);
		CHECK(debugger.count == 0);
		CHECK(EngineDebugger::get_singleton()->capture_parse(AudioStreamPlayerServer::DEBUGGER_CAPTURE, "request", Array(), captured) == OK);
		CHECK(captured);
		CHECK(debugger.count == 1); // One answer for one request.
		CHECK(debugger.message == AudioStreamPlayerServer::DEBUGGER_MESSAGE_STATE);
		answer = debugger.data;
	}
	REQUIRE(answer.size() == 2);
	CHECK(int(answer[1]) == 4);

	// Both sides use the same order of the values.
	PlayersTab tab;
	tab.panel->set_state(answer[0], answer[1]);
	const Vector<String> expected = { "/root/Level/House/Radio|Paused|res://radio.wav|Master|0:00 / 0:10|-6.0 dB" };
	CHECK(tab.get_lines() == expected);
	CHECK(tab.get_item(0)->get_icon(0) == tab.icons[0]);
	CHECK(tab.count->get_text() == "1 of 4 players");
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-20: A stream without an end shows only the position") {
	PlayersTab tab;
	Array rows;
	rows.push_back(PlayersTab::make_row(1, "/root/Radio", "AudioStreamGenerator", "Master", 42.0, 0.0, 0.0, 1, 0));
	tab.panel->set_state(rows, 1);
	REQUIRE(tab.get_lines().size() == 1);
	CHECK(tab.get_item(0)->get_text(4) == "0:42");
	CHECK(tab.count->get_text() == "1 player");
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-20: The filter finds a part of the path or stream") {
	PlayersTab tab;
	tab.panel->set_state(PlayersTab::make_rows(), 7);
	tab.type("HUM"); // Only in the stream.
	REQUIRE(tab.get_lines().size() == 1);
	CHECK(tab.get_item(0)->get_text(0) == "/root/Level/House/Fridge");
	CHECK(tab.count->get_text() == "1 of 7 players");
	tab.type("goblin"); // Only in the path.
	REQUIRE(tab.get_lines().size() == 1);
	CHECK(tab.get_item(0)->get_text(0) == "/root/Level/Goblin/Steps");
	tab.type("creak"); // Stopped.
	CHECK(tab.get_lines().is_empty());
	tab.playing_only->set_pressed(false);
	CHECK(tab.get_lines().size() == 1);
	tab.type("no stream"); // The text of an empty cell is not a stream.
	CHECK(tab.get_lines().is_empty());
	tab.type("");
	CHECK(tab.get_lines().size() == 7);
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-20: An empty list says why") {
	PlayersTab tab;
	CHECK(tab.empty->is_visible());
	CHECK(tab.empty->get_text() == "Run the game to see its audio players.");
	CHECK(tab.count->get_text().is_empty());

	tab.panel->set_state(PlayersTab::make_rows(), 7);
	tab.type("Musik");
	CHECK(tab.empty->is_visible());
	CHECK(tab.empty->get_text() == String(U"No playing player or stream contains \u201CMusik\u201D."));
	CHECK(tab.count->get_text() == "0 of 7 players");
	tab.playing_only->set_pressed(false);
	CHECK(tab.empty->get_text() == String(U"No player or stream contains \u201CMusik\u201D."));
	tab.playing_only->set_pressed(true);
	CHECK(tab.empty->get_text() == String(U"No playing player or stream contains \u201CMusik\u201D."));

	tab.type("");
	tab.panel->set_state(PlayersTab::make_rows().slice(5), 2);
	CHECK(tab.empty->is_visible());
	CHECK(tab.empty->get_text() == "No player is playing. Sounds of AudioMixerServer are not listed here.");
	CHECK(tab.count->get_text() == "0 of 2 players");

	tab.panel->clear();
	CHECK(tab.empty->get_text() == "Run the game to see its audio players.");
	CHECK(tab.count->get_text().is_empty());
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-20: Above 500 players the tab says how many are left out") {
	PlayersTab tab;
	Array rows;
	for (int i = 0; i < 500; i++) {
		rows.push_back(PlayersTab::make_row(i + 1, "/root/Crowd/Steps" + itos(i), "res://sfx/steps.wav", "SFX", 0.0, 1.0, 0.0, 1, 0));
	}
	tab.panel->set_state(rows, 1240);
	CHECK(tab.count->get_text() == "500 of 1,240 players, 740 left out");
	CHECK(tab.count->get_theme_color(SNAME("font_color")) == tab.yellow);
	CHECK(tab.left_out->is_visible());

	tab.panel->set_state(rows, 500);
	CHECK(tab.count->get_text() == "500 players");
	CHECK(tab.count->get_theme_color(SNAME("font_color")) == tab.gray);
	CHECK_FALSE(tab.left_out->is_visible());
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-20: The marked player stays marked in a new answer") {
	PlayersTab tab;
	tab.playing_only->set_pressed(false);
	Array rows = PlayersTab::make_rows();
	tab.panel->set_state(rows, 7);
	TreeItem *first = tab.get_item(0);
	tab.get_item(5)->select(0);

	// The door creaks now, so it comes before the players that stand still, and a new player is the first.
	rows.remove_at(5);
	rows.insert(0, PlayersTab::make_row(6, "/root/Level/Door/Creak", "res://sfx/creak.wav", "SFX", 1.0, 3.0, 0.0, 1, 2));
	rows.insert(0, PlayersTab::make_row(8, "/root/New", "res://sfx/new.wav", "SFX", 0.0, 3.0, 0.0, 1, 0));
	tab.panel->set_state(rows, 8);
	REQUIRE(tab.tree->get_selected());
	CHECK(tab.tree->get_selected()->get_text(0) == "/root/Level/Door/Creak");
	CHECK(tab.tree->get_selected() == tab.get_item(1));
	CHECK_FALSE(tab.get_item(5)->is_selected(0));
	CHECK(tab.get_item(0) == first); // Changed in place, so the list keeps its scroll position.

	rows.remove_at(1);
	tab.panel->set_state(rows, 7);
	CHECK(tab.tree->get_selected() == nullptr);
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-20: A player that starts is no longer gray") {
	PlayersTab tab;
	tab.playing_only->set_pressed(false);
	Array rows;
	rows.push_back(PlayersTab::make_row(1, "/root/Door", "res://creak.wav", "SFX", 0.0, 3.0, 0.0, 0, 0));
	tab.panel->set_state(rows, 1);
	REQUIRE(tab.get_lines().size() == 1);
	CHECK(tab.get_item(0)->get_custom_color(0) == tab.gray);
	rows[0] = PlayersTab::make_row(1, "/root/Door", "res://creak.wav", "SFX", 1.0, 3.0, 0.0, 1, 0);
	tab.panel->set_state(rows, 1);
	CHECK(tab.get_item(0)->get_custom_color(0) != tab.gray);
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] A bad message shows only what is right in it") {
	PlayersTab tab;
	Array rows;
	Array short_row;
	short_row.push_back(1);
	rows.push_back(short_row);
	rows.push_back("no row");
	rows.push_back(PlayersTab::make_row(1, "/root/A", "res://a.wav", "SFX", Math::NaN, 3.0, 0.0, 1, 0));
	rows.push_back(PlayersTab::make_row(2, "/root/B", "res://b.wav", "SFX", Math::INF, 3.0, 0.0, 1, 0));
	rows.push_back(PlayersTab::make_row(3, "/root/C", "res://c.wav", "SFX", 1e300, 3.0, 0.0, 1, 0));
	rows.push_back(PlayersTab::make_row(4, "/root/D", "res://d.wav", "SFX", -5.0, 3.0, 0.0, 1, 0));
	rows.push_back(PlayersTab::make_row(5, "/root/E", "res://e.wav", "SFX", 2.0, Math::INF, 0.0, 1, 0));
	ERR_PRINT_OFF;
	tab.panel->set_state(rows, 5);
	ERR_PRINT_ON;
	const Vector<String> expected = {
		"/root/A|Playing|res://a.wav|SFX||0.0 dB",
		"/root/B|Playing|res://b.wav|SFX||0.0 dB",
		"/root/C|Playing|res://c.wav|SFX||0.0 dB",
		"/root/D|Playing|res://d.wav|SFX||0.0 dB",
		"/root/E|Playing|res://e.wav|SFX|0:02|0.0 dB",
	};
	CHECK(tab.get_lines() == expected);

	rows.clear();
	for (int i = 0; i < 600; i++) {
		rows.push_back(PlayersTab::make_row(i + 1, "/root/Steps" + itos(i), "res://sfx/steps.wav", "SFX", 0.0, 1.0, 0.0, 1, 0));
	}
	tab.panel->set_state(rows, 600);
	CHECK(tab.get_lines().size() == 500);
	CHECK(tab.count->get_text() == "500 of 600 players, 100 left out");
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-21: The tab waits for the answer, without one it asks again after two seconds") {
	PlayersTab tab;
	CHECK(tab.panel->begin_request(1000));
	CHECK_FALSE(tab.panel->begin_request(1250));
	CHECK_FALSE(tab.panel->begin_request(2999));
	CHECK(tab.panel->begin_request(3000));
	CHECK_FALSE_MESSAGE(tab.panel->begin_request(4999), "The two seconds start again with the second request.");

	tab.panel->set_state(PlayersTab::make_rows(), 7);
	CHECK_MESSAGE(tab.panel->begin_request(5000), "After an answer the tab asks at the next turn.");
	CHECK_FALSE(tab.panel->begin_request(5250));

	tab.panel->set_state(Array(), 0);
	CHECK_MESSAGE(tab.panel->begin_request(5250), "An empty list is an answer too.");

	tab.panel->clear();
	CHECK_MESSAGE(tab.panel->begin_request(5500), "The next game does not wait for the answer of the last one.");
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-21: A hidden tab asks nothing") {
	PlayersTab tab;
	const TypedArray<Node> timers = tab.panel->find_children("*", "Timer", false, false);
	REQUIRE(timers.size() == 1);
	Timer *timer = Object::cast_to<Timer>(timers[0]);
	REQUIRE(tab.panel->is_visible_in_tree());

	// Without a game the tab does not start its timer itself. Every request comes from a turn of this timer.
	timer->start();
	timer->emit_signal(SNAME("timeout"));
	CHECK_FALSE(timer->is_stopped());
	tab.panel->hide();
	CHECK(timer->is_stopped());

	timer->start();
	timer->emit_signal(SNAME("timeout"));
	CHECK_MESSAGE(timer->is_stopped(), "A turn of a hidden tab ends the timer before it asks.");
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-20: The sizes of the mockup") {
	PlayersTab tab;
	tab.panel->set_size(Size2(1036, 300) * EDSCALE);
	tab.panel->set_state(PlayersTab::make_rows(), 7);
	CHECK(tab.filter->get_combined_minimum_size().width == doctest::Approx(280 * EDSCALE));
	const int widths[6] = { 0, 96, 210, 80, 130, 90 };
	for (int column = 1; column < 6; column++) {
		CHECK(tab.tree->get_column_width(column) == int(widths[column] * EDSCALE));
	}
}

TEST_CASE("[SceneTree][AudioPlayersDebuggerPanel] REQ-20: The path of a player fits into the smallest column") {
	PlayersTab tab;
	tab.panel->set_state(PlayersTab::make_rows(), 7);
	TreeItem *fridge = tab.get_item(2);
	REQUIRE(fridge->get_text(0) == "/root/Level/House/Fridge");

	fridge->set_text_overrun_behavior(0, TextServer::OVERRUN_NO_TRIMMING); // The minimum size has the whole text only without trimming.
	const int indent = tab.tree->get_theme_constant("item_margin") + tab.tree->get_theme_constant("h_separation");
	const int needed = indent + int(Math::ceil(fridge->get_minimum_size(0).width));
	CHECK(needed > indent + 100); // The text is measured, not only the icon.
	CHECK(tab.tree->get_column_minimum_width(0) >= needed);
}
#endif // TOOLS_ENABLED
#endif // DEBUG_ENABLED

} // namespace TestAudioStreamPlayerServer
