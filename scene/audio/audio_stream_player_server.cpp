/**************************************************************************/
/*  audio_stream_player_server.cpp                                        */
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

#include "audio_stream_player_server.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/thread.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_fade.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/audio/audio_stream_player_internal.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/audio/audio_stream.h"

#ifdef DEBUG_ENABLED
#include "core/debugger/engine_debugger.h"
#endif // DEBUG_ENABLED

#ifndef _2D_DISABLED
#include "scene/2d/audio_stream_player_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

AudioStreamPlayerServer *AudioStreamPlayerServer::singleton = nullptr;

#define AUDIO_PLAYERS_MAIN_THREAD_V(m_retval) \
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), m_retval, "AudioStreamPlayerServer: call it on the main thread only.")

// Calls `p_function` with the player as its own class. The three players share only Node.
template <typename F>
static bool _with_player(Node *p_player, F p_function) {
	if (AudioStreamPlayer *player = Object::cast_to<AudioStreamPlayer>(p_player)) {
		return p_function(player);
	}
#ifndef _2D_DISABLED
	if (AudioStreamPlayer2D *player_2d = Object::cast_to<AudioStreamPlayer2D>(p_player)) {
		return p_function(player_2d);
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	if (AudioStreamPlayer3D *player_3d = Object::cast_to<AudioStreamPlayer3D>(p_player)) {
		return p_function(player_3d);
	}
#endif // _3D_DISABLED
	return false;
}

static AudioStreamPlayerInternal *_get_internal(Node *p_player) {
	AudioStreamPlayerInternal *internal = nullptr;
	_with_player(p_player, [&internal](auto *p_typed) {
		internal = p_typed->get_internal();
		return true;
	});
	return internal;
}

// Returns for how many players `p_function` returned true. A handler of `playing_changed` may free or remove
// players that are still to come, these are skipped.
template <typename F>
static int _change_players(const TypedArray<Node> &p_players, F p_function) {
	int changed = 0;
	for (int i = 0; i < p_players.size(); i++) {
		Node *player = Object::cast_to<Node>(p_players[i].get_validated_object());
		AudioStreamPlayerInternal *internal = player && player->is_inside_tree() ? _get_internal(player) : nullptr;
		if (internal && p_function(internal)) {
			changed++;
		}
	}
	return changed;
}

// Calls `p_function` with every player whose stream is a playlist. The others are passed over.
template <typename F>
static int _change_playlists(const TypedArray<Node> &p_players, F p_function) {
	return _change_players(p_players, [p_function](AudioStreamPlayerInternal *p_internal) { return p_internal->is_playlist() && p_function(p_internal); });
}

int64_t AudioStreamPlayerServer::_find_entry(ObjectID p_player_id) const {
	// From the end: players that come and go are mostly the newest ones.
	for (int64_t i = int64_t(players.size()) - 1; i >= 0; i--) {
		if (players[i].player_id == p_player_id) {
			return i;
		}
	}
	return -1;
}

bool AudioStreamPlayerServer::_is_playing(Node *p_player) {
	AudioStreamPlayerInternal *internal = _get_internal(p_player);
	return internal && internal->has_sound() && !internal->get_stream_paused();
}

String AudioStreamPlayerServer::_get_pattern_error(const String &p_pattern) {
	if (p_pattern.is_empty()) {
		return "The pattern is empty. Use \"*\" to find every player.";
	}
	if (p_pattern.contains_char('/') && p_pattern[0] != '/' && p_pattern[0] != '*' && p_pattern[0] != '?') {
		return vformat("The pattern \"%s\" can never fit: a path starts with \"/root\". Did you mean \"*/%s\"?", p_pattern, p_pattern);
	}
	return String();
}

bool AudioStreamPlayerServer::_fits_pattern(const Node *p_player, const String &p_pattern) {
	const String text = p_pattern.contains_char('/') ? String(p_player->get_path()) : String(p_player->get_name());
	return text.match(p_pattern);
}

TypedArray<Node> AudioStreamPlayerServer::get_players() const {
	TypedArray<Node> found;
	AUDIO_PLAYERS_MAIN_THREAD_V(found);
	for (const PlayerEntry &entry : players) {
		if (Node *player = ObjectDB::get_instance<Node>(entry.player_id)) {
			found.push_back(player);
		}
	}
	return found;
}

TypedArray<Node> AudioStreamPlayerServer::get_playing_players() const {
	TypedArray<Node> found;
	AUDIO_PLAYERS_MAIN_THREAD_V(found);
	for (const PlayerEntry &entry : players) {
		Node *player = ObjectDB::get_instance<Node>(entry.player_id);
		if (player && _is_playing(player)) {
			found.push_back(player);
		}
	}
	return found;
}

Node *AudioStreamPlayerServer::find_player(const String &p_pattern) const {
	AUDIO_PLAYERS_MAIN_THREAD_V(nullptr);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), nullptr, error);
	for (const PlayerEntry &entry : players) {
		Node *player = ObjectDB::get_instance<Node>(entry.player_id);
		if (player && _fits_pattern(player, p_pattern)) {
			return player;
		}
	}
	return nullptr;
}

TypedArray<Node> AudioStreamPlayerServer::find_players(const String &p_pattern) const {
	TypedArray<Node> found;
	AUDIO_PLAYERS_MAIN_THREAD_V(found);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), found, error);
	for (const PlayerEntry &entry : players) {
		Node *player = ObjectDB::get_instance<Node>(entry.player_id);
		if (player && _fits_pattern(player, p_pattern)) {
			found.push_back(player);
		}
	}
	return found;
}

int AudioStreamPlayerServer::play(const String &p_pattern, float p_from_position) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	ERR_FAIL_COND_V_MSG(p_from_position < 0.0f, 0, "The position to play from cannot be negative.");
	return _change_players(find_players(p_pattern), [p_from_position](AudioStreamPlayerInternal *p_internal) { return p_internal->try_play(p_from_position); });
}

int AudioStreamPlayerServer::stop(const String &p_pattern, float p_fade_time) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_players(find_players(p_pattern), [p_fade_time](AudioStreamPlayerInternal *p_internal) { return p_internal->try_stop(p_fade_time); });
}

int AudioStreamPlayerServer::pause(const String &p_pattern) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_players(find_players(p_pattern), [](AudioStreamPlayerInternal *p_internal) { return p_internal->try_pause(); });
}

int AudioStreamPlayerServer::resume(const String &p_pattern) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_players(find_players(p_pattern), [](AudioStreamPlayerInternal *p_internal) { return p_internal->try_resume(); });
}

int AudioStreamPlayerServer::restart_track(const String &p_pattern) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_playlists(find_players(p_pattern), [](AudioStreamPlayerInternal *p_internal) { return p_internal->move_track(AudioStreamPlayback::TRACK_MOVE_RESTART); });
}

int AudioStreamPlayerServer::play_previous_track(const String &p_pattern, int p_amount) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	ERR_FAIL_COND_V_MSG(p_amount < 0, 0, "The amount must not be negative.");
	return _change_playlists(find_players(p_pattern), [p_amount](AudioStreamPlayerInternal *p_internal) { return p_internal->step_tracks(p_amount, false); });
}

int AudioStreamPlayerServer::play_next_track(const String &p_pattern, int p_amount) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	ERR_FAIL_COND_V_MSG(p_amount < 0, 0, "The amount must not be negative.");
	return _change_playlists(find_players(p_pattern), [p_amount](AudioStreamPlayerInternal *p_internal) { return p_internal->step_tracks(p_amount, true); });
}

int AudioStreamPlayerServer::finish_track(const String &p_pattern) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_playlists(find_players(p_pattern), [](AudioStreamPlayerInternal *p_internal) { return p_internal->move_track(AudioStreamPlayback::TRACK_MOVE_FINISH); });
}

int AudioStreamPlayerServer::play_track(const String &p_pattern, int p_index) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_playlists(find_players(p_pattern), [p_index](AudioStreamPlayerInternal *p_internal) { return p_internal->move_track(AudioStreamPlayback::TRACK_MOVE_TO, p_index); });
}

AudioStreamPlayer *AudioStreamPlayerServer::get_or_add_global_player(const StringName &p_name) {
	AUDIO_PLAYERS_MAIN_THREAD_V(nullptr);
	const String name = p_name;
	ERR_FAIL_COND_V_MSG(name.is_empty(), nullptr, "A global player needs a name.");
	const String valid_name = name.validate_node_name();
	for (int i = 0; i < name.length(); i++) {
		ERR_FAIL_COND_V_MSG(name[i] != valid_name[i], nullptr, vformat("A global player cannot be called \"%s\": a node name must not contain \"%s\".", name, String::chr(name[i])));
	}

	SceneTree *tree = SceneTree::get_singleton();
	Node *global_players = tree ? tree->get_or_add_global_players() : nullptr;
	ERR_FAIL_NULL_V_MSG(global_players, nullptr, vformat("The global player \"%s\" is not available: global players exist only in the scene tree of the running game, and no other node may be called \"/root/GlobalPlayers\".", name));

	if (Node *existing = global_players->get_node_or_null(NodePath(name))) {
		if (!existing->is_queued_for_deletion()) {
			AudioStreamPlayer *player = Object::cast_to<AudioStreamPlayer>(existing);
			ERR_FAIL_NULL_V_MSG(player, nullptr, vformat("The global player \"%s\" is not available: a node of another class has this name.", name));
			return player;
		}
		global_players->remove_child(existing); // Still freed at the end of the frame.
	}

	AudioStreamPlayer *player = memnew(AudioStreamPlayer);
	player->set_name(name);
	global_players->add_child(player);
	if (!player->get_parent()) {
		memdelete(player); // Called while another global player leaves the tree, `add_child()` printed the error.
		return nullptr;
	}
	return player;
}

void AudioStreamPlayerServer::set_player_volume(Node *p_player, float p_volume_db, float p_fade_time) {
	const int64_t index = _find_entry(p_player->get_instance_id());
	if (index < 0) {
		p_player->set(SNAME("volume_db"), p_volume_db); // Not in the list, as in the editor: nothing could end a fade.
		return;
	}
	end_volume_move(p_player);
	if (p_fade_time <= 0.0f) {
		p_player->set(SNAME("volume_db"), p_volume_db);
		return;
	}
	Ref<Tween> &volume_tween = players[index].volume_tween;
	volume_tween = p_player->create_tween(); // Bound to the player, so it waits while the player is paused by the tree.
	ERR_FAIL_COND(volume_tween.is_null());
	// Silence is no number to calculate with. The exact value comes at the end.
	const float from_db = p_player->get(SNAME("volume_db"));
	const Callable step = callable_mp(this, &AudioStreamPlayerServer::_step_volume_move).bind(p_player->get_instance_id());
	volume_tween->tween_method(step, Math::is_inf(from_db) ? AudioFade::SILENT_DB : from_db, Math::is_inf(p_volume_db) ? AudioFade::SILENT_DB : p_volume_db, p_fade_time);
	volume_tween->connect(SceneStringName(finished), callable_mp(this, &AudioStreamPlayerServer::_on_volume_tween_finished).bind(p_player->get_instance_id(), p_volume_db));
	_get_internal(p_player)->volume_moving = true;
}

void AudioStreamPlayerServer::end_volume_move(Node *p_player) {
	_get_internal(p_player)->volume_moving = false;
	const int64_t index = _find_entry(p_player->get_instance_id());
	if (index >= 0 && players[index].volume_tween.is_valid()) {
		players[index].volume_tween->kill();
		players[index].volume_tween.unref();
	}
}

void AudioStreamPlayerServer::_step_volume_move(float p_volume_db, ObjectID p_player_id) {
	Node *player = ObjectDB::get_instance<Node>(p_player_id);
	ERR_FAIL_NULL(player);
	AudioStreamPlayerInternal *internal = _get_internal(player);
	internal->volume_moving = false; // Its own step does not end the move.
	player->set(SNAME("volume_db"), p_volume_db);
	internal->volume_moving = true;
}

void AudioStreamPlayerServer::_on_volume_tween_finished(ObjectID p_player_id, float p_volume_db) {
	Node *player = ObjectDB::get_instance<Node>(p_player_id);
	if (!player) {
		return; // It left the list before it was freed.
	}
	end_volume_move(player);
	if (Math::is_inf(p_volume_db)) {
		player->set(SNAME("volume_db"), p_volume_db);
	}
}

Error AudioStreamPlayerServer::_run_command(const AudioCommand &p_command, String &r_message) {
	const AudioCommand::Command type = p_command.get_command();
	switch (type) {
		case AudioCommand::COMMAND_STOP_ALL: {
			stop("*", MAX(0.0f, p_command.get_fade_time()));
			return OK;
		}
		case AudioCommand::COMMAND_ENQUEUE:
		case AudioCommand::COMMAND_DEQUEUE:
		case AudioCommand::COMMAND_CLEAR: {
			r_message = "players have no queue. Run it with AudioMixerServer.";
			return ERR_UNAVAILABLE;
		}
		case AudioCommand::COMMAND_PLAY_ONE_SHOT: {
			r_message = "players have no one-shots. Run it with AudioMixerServer.";
			return ERR_UNAVAILABLE;
		}
		default: {
			const Error err = AudioStreamPlayerInternal::check_command(p_command, r_message);
			if (err != OK) {
				return err;
			}
		} break;
	}

	const String pattern = p_command.get_channel();
	if (pattern.is_empty()) {
		r_message = "the command has no channel. Write the name or path of the players into it.";
		return ERR_INVALID_PARAMETER;
	}
	r_message = _get_pattern_error(pattern);
	if (!r_message.is_empty()) {
		return ERR_INVALID_PARAMETER;
	}
	const TypedArray<Node> found = find_players(pattern);
	if (found.is_empty()) {
		return ERR_DOES_NOT_EXIST;
	}
	if (AudioStreamPlayerInternal::is_playlist_command(p_command) && _change_playlists(found, [](AudioStreamPlayerInternal *p_internal) { return true; }) == 0) {
		r_message = vformat("it needs a playlist, and no player that fits \"%s\" has one.", pattern);
		return ERR_UNAVAILABLE;
	}

	const String path = p_command.get_stream_path();
	Ref<AudioStream> stream;
	if (!path.is_empty() && _change_players(found, [&](AudioStreamPlayerInternal *p_internal) { return p_internal->takes_command_stream(p_command); }) > 0) {
		const Error err = AudioCommandRegistry::load_stream(path, stream, r_message);
		if (err != OK) {
			return err;
		}
	}
	Ref<AudioStreamTransition> transition;
	if (type == AudioCommand::COMMAND_USE_TRANSITION && !p_command.get_transition_path().is_empty()) {
		const Error err = AudioCommandRegistry::load_transition(p_command.get_transition_path(), transition, r_message);
		if (err != OK) {
			return err;
		}
	}
	if (_change_players(found, [&](AudioStreamPlayerInternal *p_internal) { return p_internal->run_command(p_command, stream, transition); }) == 0) {
		r_message = vformat("no player that fits \"%s\" %s.", pattern, AudioStreamPlayerInternal::get_command_need(p_command));
		return ERR_UNAVAILABLE;
	}
	return OK;
}

Error AudioStreamPlayerServer::execute(const Ref<AudioCommand> &p_command) {
	AUDIO_PLAYERS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(p_command.is_null(), ERR_INVALID_PARAMETER, "The audio command is null.");
	const Ref<AudioCommand> held = p_command; // A signal handler may drop the last reference while it runs.
	const String label = AudioCommand::get_command_label(held->get_command());
	const String title = held->get_command_name() == StringName() ? vformat("Audio command %s", label) : vformat("Audio command \"%s\" (%s)", held->get_command_name(), label);
	const String pattern = held->get_channel();

	String message;
	const Error err = _run_command(*held.ptr(), message);
	if (err == ERR_DOES_NOT_EXIST) {
		if (!warned_patterns.has(pattern)) {
			warned_patterns.insert(pattern);
			WARN_PRINT(vformat("%s found no player for \"%s\".", title, pattern));
		}
	} else if (err != OK) {
		ERR_PRINT(vformat("%s failed: %s", title, message));
	} else if (held->get_loop_mode() != AudioCommand::LOOP_MODE_CHANNEL) {
		WARN_PRINT(vformat("%s: loop_mode is not used, the stream of the player decides.", title));
	}
	return err;
}

Error AudioStreamPlayerServer::execute_commands(const Ref<AudioCommands> &p_commands) {
	AUDIO_PLAYERS_MAIN_THREAD_V(ERR_UNAVAILABLE);
	ERR_FAIL_COND_V_MSG(p_commands.is_null(), ERR_INVALID_PARAMETER, "The AudioCommands resource is null.");
	const TypedArray<AudioCommand> commands = p_commands->get_commands().duplicate(); // A signal handler may change the list.
	Error first_error = OK;
	for (int i = 0; i < commands.size(); i++) {
		const Error err = execute(commands[i]);
		if (err != OK && first_error == OK) {
			first_error = err;
		}
	}
	return first_error;
}

#ifdef DEBUG_ENABLED
static AudioStreamPlayerServer::PlayerRow _make_row(Node *p_player) {
	AudioStreamPlayerServer::PlayerRow row;
	row.player_id = p_player->get_instance_id();
	row.path = String(p_player->get_path());
	_with_player(p_player, [&row](auto *p_typed) {
		row.bus = p_typed->get_bus();
		row.volume_db = p_typed->get_volume_db();
		row.position = p_typed->get_playback_position();
		if (p_typed->get_internal()->has_sound()) {
			row.state = p_typed->get_stream_paused() ? AudioStreamPlayerServer::ROW_PAUSED : AudioStreamPlayerServer::ROW_PLAYING;
		}
		const Ref<AudioStream> stream = p_typed->get_stream();
		if (stream.is_valid()) {
			if (!stream->is_built_in()) {
				row.stream = stream->get_path();
			} else {
				row.stream = stream->get_name().is_empty() ? String(stream->get_class()) : String(stream->get_name());
			}
			row.length = stream->get_length();
		}
		return true;
	});
#ifndef _2D_DISABLED
	if (Object::cast_to<AudioStreamPlayer2D>(p_player)) {
		row.player_class = AudioStreamPlayerServer::ROW_PLAYER_2D;
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	if (Object::cast_to<AudioStreamPlayer3D>(p_player)) {
		row.player_class = AudioStreamPlayerServer::ROW_PLAYER_3D;
	}
#endif // _3D_DISABLED
	return row;
}

int AudioStreamPlayerServer::get_player_rows(LocalVector<PlayerRow> &r_rows) const {
	r_rows.clear();
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	LocalVector<Node *> stopped;
	int total = 0;
	for (const PlayerEntry &entry : players) {
		Node *player = ObjectDB::get_instance<Node>(entry.player_id);
		if (!player) {
			continue;
		}
		total++;
		if (!_get_internal(player)->has_sound()) {
			stopped.push_back(player);
		} else if (r_rows.size() < MAX_DEBUGGER_ROWS) {
			r_rows.push_back(_make_row(player));
		}
	}
	for (uint32_t i = 0; i < stopped.size() && r_rows.size() < MAX_DEBUGGER_ROWS; i++) {
		r_rows.push_back(_make_row(stopped[i]));
	}
	return total;
}

Error AudioStreamPlayerServer::_capture(void *p_server, const String &p_message, const Array &p_args, bool &r_captured) {
	r_captured = p_message == "request";
	if (r_captured) {
		LocalVector<PlayerRow> rows;
		const int total = static_cast<const AudioStreamPlayerServer *>(p_server)->get_player_rows(rows);
		Array sent_rows;
		for (const PlayerRow &row : rows) {
			sent_rows.push_back(Array({ row.player_id, row.path, row.stream, row.bus, row.position, row.length, row.volume_db, row.state, row.player_class }));
		}
		Array data;
		data.push_back(sent_rows);
		data.push_back(total);
		EngineDebugger::get_singleton()->send_message(DEBUGGER_MESSAGE_STATE, data);
	}
	return OK;
}
#endif // DEBUG_ENABLED

void AudioStreamPlayerServer::add_player(Node *p_player) {
	const ObjectID player_id = p_player->get_instance_id();
	if (Engine::get_singleton()->is_editor_hint() || ignored_players.has(player_id)) {
		return;
	}
	PlayerEntry entry;
	entry.player_id = player_id;
	players.push_back(entry);
}

void AudioStreamPlayerServer::remove_player(Node *p_player) {
	const ObjectID player_id = p_player->get_instance_id();
	ignored_players.erase(player_id);
	const int64_t index = _find_entry(player_id);
	if (index >= 0) {
		const Ref<Tween> volume_tween = players[index].volume_tween;
		players.remove_at(index); // Keeps the order.
		if (volume_tween.is_valid()) {
			volume_tween->custom_step(Math::INF); // Nobody could replace it later, so the volume arrives now.
		}
	}
}

void AudioStreamPlayerServer::ignore_player(Node *p_player) {
	ignored_players.insert(p_player->get_instance_id());
}

void AudioStreamPlayerServer::notify_playing_changed(Node *p_player, bool p_playing) {
	if (_find_entry(p_player->get_instance_id()) >= 0) {
		emit_signal(SNAME("playing_changed"), p_player, p_playing);
	}
}

void AudioStreamPlayerServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_players"), &AudioStreamPlayerServer::get_players);
	ClassDB::bind_method(D_METHOD("get_playing_players"), &AudioStreamPlayerServer::get_playing_players);
	ClassDB::bind_method(D_METHOD("find_player", "pattern"), &AudioStreamPlayerServer::find_player);
	ClassDB::bind_method(D_METHOD("find_players", "pattern"), &AudioStreamPlayerServer::find_players);
	ClassDB::bind_method(D_METHOD("play", "pattern", "from_position"), &AudioStreamPlayerServer::play, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("stop", "pattern", "fade_time"), &AudioStreamPlayerServer::stop, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("pause", "pattern"), &AudioStreamPlayerServer::pause);
	ClassDB::bind_method(D_METHOD("resume", "pattern"), &AudioStreamPlayerServer::resume);
	ClassDB::bind_method(D_METHOD("restart_track", "pattern"), &AudioStreamPlayerServer::restart_track);
	ClassDB::bind_method(D_METHOD("play_previous_track", "pattern", "amount"), &AudioStreamPlayerServer::play_previous_track, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("play_next_track", "pattern", "amount"), &AudioStreamPlayerServer::play_next_track, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("finish_track", "pattern"), &AudioStreamPlayerServer::finish_track);
	ClassDB::bind_method(D_METHOD("play_track", "pattern", "index"), &AudioStreamPlayerServer::play_track);
	ClassDB::bind_method(D_METHOD("get_or_add_global_player", "name"), &AudioStreamPlayerServer::get_or_add_global_player);
	ClassDB::bind_method(D_METHOD("execute", "command"), &AudioStreamPlayerServer::execute);
	ClassDB::bind_method(D_METHOD("execute_commands", "commands"), &AudioStreamPlayerServer::execute_commands);

	ADD_SIGNAL(MethodInfo("playing_changed", PropertyInfo(Variant::OBJECT, "player", PROPERTY_HINT_RESOURCE_TYPE, Node::get_class_static()), PropertyInfo(Variant::BOOL, "playing")));
}

AudioStreamPlayerServer::AudioStreamPlayerServer() {
	singleton = this;
#ifdef DEBUG_ENABLED
	EngineDebugger::register_message_capture(DEBUGGER_CAPTURE, EngineDebugger::Capture(this, _capture));
#endif // DEBUG_ENABLED
}

AudioStreamPlayerServer::~AudioStreamPlayerServer() {
#ifdef DEBUG_ENABLED
	if (EngineDebugger::has_capture(DEBUGGER_CAPTURE)) {
		EngineDebugger::unregister_message_capture(DEBUGGER_CAPTURE);
	}
#endif // DEBUG_ENABLED
	singleton = nullptr;
}
