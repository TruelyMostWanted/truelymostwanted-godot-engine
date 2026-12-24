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

// Returns for how many players `p_function` returned true. A handler of `playing_changed` may free or remove
// players that are still to come, these are skipped.
template <typename F>
static int _change_players(const TypedArray<Node> &p_players, F p_function) {
	int changed = 0;
	for (int i = 0; i < p_players.size(); i++) {
		Node *player = Object::cast_to<Node>(p_players[i].get_validated_object());
		if (player && player->is_inside_tree() && _with_player(player, p_function)) {
			changed++;
		}
	}
	return changed;
}

// Calls `p_function` with the shared code of every player whose stream is a playlist. The others are passed over.
template <typename F>
static int _change_playlists(const TypedArray<Node> &p_players, F p_function) {
	return _change_players(p_players, [p_function](auto *p_player) {
		AudioStreamPlayerInternal *internal = p_player->get_internal();
		return internal->is_playlist() && p_function(internal);
	});
}

template <typename T>
static bool _play_player(T *p_player, float p_from_position) {
	if (p_player->get_stream().is_null()) {
		return false;
	}
	p_player->play(p_from_position);
	return p_player->has_stream_playback();
}

// Something sounds, is paused, or waits for the old stream to get silent (`transition_to()`). The same rule as `playing_changed`.
template <typename T>
static bool _has_sound(T *p_player) {
	return p_player->has_stream_playback() || p_player->is_playing() || p_player->get_stream_paused();
}

template <typename T>
static bool _stop_player(T *p_player, float p_fade_time) {
	if (!_has_sound(p_player)) {
		return false;
	}
	if (p_fade_time > 0.0f && !p_player->get_stream_paused()) {
		p_player->fade_out(p_fade_time);
	} else {
		p_player->stop(); // A fade does not run on a paused player.
	}
	return true;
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
	return _with_player(p_player, [](auto *p_typed) { return _has_sound(p_typed) && !p_typed->get_stream_paused(); });
}

bool AudioStreamPlayerServer::_is_paused(Node *p_player) {
	return _with_player(p_player, [](auto *p_typed) { return p_typed->get_stream_paused(); });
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
	return _change_players(find_players(p_pattern), [p_from_position](auto *p_player) { return _play_player(p_player, p_from_position); });
}

int AudioStreamPlayerServer::stop(const String &p_pattern, float p_fade_time) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_players(find_players(p_pattern), [p_fade_time](auto *p_player) { return _stop_player(p_player, p_fade_time); });
}

int AudioStreamPlayerServer::pause(const String &p_pattern) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_players(find_players(p_pattern), [](auto *p_player) {
		if (!_is_playing(p_player)) {
			return false;
		}
		p_player->set_stream_paused(true);
		return p_player->get_stream_paused();
	});
}

int AudioStreamPlayerServer::resume(const String &p_pattern) {
	AUDIO_PLAYERS_MAIN_THREAD_V(0);
	const String error = _get_pattern_error(p_pattern);
	ERR_FAIL_COND_V_MSG(!error.is_empty(), 0, error);
	return _change_players(find_players(p_pattern), [](auto *p_player) {
		if (!_is_paused(p_player)) {
			return false;
		}
		p_player->set_stream_paused(false);
		return true;
	});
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

void AudioStreamPlayerServer::_set_player_volume(Node *p_player, float p_volume_db, float p_fade_time) {
	const int64_t index = _find_entry(p_player->get_instance_id());
	ERR_FAIL_COND(index < 0);
	Ref<Tween> &volume_tween = players[index].volume_tween;
	if (volume_tween.is_valid()) {
		volume_tween->kill();
		volume_tween.unref();
	}
	if (p_fade_time <= 0.0f) {
		p_player->set(SNAME("volume_db"), p_volume_db);
		return;
	}
	volume_tween = p_player->create_tween(); // Bound to the player, so it waits while the player is paused by the tree.
	ERR_FAIL_COND(volume_tween.is_null());
	volume_tween->tween_property(p_player, NodePath("volume_db"), p_volume_db, p_fade_time);
	volume_tween->connect(SceneStringName(finished), callable_mp(this, &AudioStreamPlayerServer::_on_volume_tween_finished).bind(p_player->get_instance_id()));
}

void AudioStreamPlayerServer::_on_volume_tween_finished(ObjectID p_player_id) {
	const int64_t index = _find_entry(p_player_id);
	if (index >= 0) {
		players[index].volume_tween.unref();
	}
}

Error AudioStreamPlayerServer::_run_command(const AudioCommand &p_command, String &r_message) {
	const AudioCommand::Command type = p_command.get_command();
	const float fade = MAX(0.0f, p_command.get_fade_time());
	const String path = p_command.get_stream_path();

	switch (type) {
		case AudioCommand::COMMAND_STOP_ALL: {
			stop("*", fade);
			return OK;
		}
		case AudioCommand::COMMAND_ENQUEUE:
		case AudioCommand::COMMAND_DEQUEUE:
		case AudioCommand::COMMAND_CLEAR:
		case AudioCommand::COMMAND_SET_QUEUE_INDEX:
		case AudioCommand::COMMAND_PLAY_NEXT:
		case AudioCommand::COMMAND_PLAY_PREVIOUS: {
			r_message = "players have no queue. Run it with AudioMixerServer.";
			return ERR_UNAVAILABLE;
		}
		case AudioCommand::COMMAND_PLAY_ONE_SHOT: {
			r_message = "players have no one-shots. Run it with AudioMixerServer.";
			return ERR_UNAVAILABLE;
		}
		case AudioCommand::COMMAND_CROSS_FADE: {
			if (path.is_empty()) {
				r_message = "the command needs a stream_path.";
				return ERR_INVALID_PARAMETER;
			}
		} break;
		case AudioCommand::COMMAND_SET_PITCH: {
			if (p_command.get_pitch_scale() <= 0.0f) {
				r_message = "pitch_scale must be greater than 0.";
				return ERR_INVALID_PARAMETER;
			}
		} break;
		case AudioCommand::COMMAND_SWITCH_TO_CLIP: {
			if (p_command.get_clip_name() == StringName()) {
				r_message = "the command needs a clip_name.";
				return ERR_INVALID_PARAMETER;
			}
		} break;
		default: {
			if ((int)type < 0 || (int)type > (int)AudioCommand::COMMAND_STOP_ALL) {
				r_message = vformat("%d is not a valid command.", (int)type);
				return ERR_INVALID_PARAMETER;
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

	bool takes_stream = type == AudioCommand::COMMAND_PLAY || type == AudioCommand::COMMAND_FADE_IN || type == AudioCommand::COMMAND_CROSS_FADE;
	if (type == AudioCommand::COMMAND_TOGGLE) {
		// Only if a player starts.
		takes_stream = _change_players(found, [](auto *p_player) { return !_has_sound(p_player); }) > 0;
	}
	Ref<AudioStream> stream;
	if (takes_stream && !path.is_empty()) {
		const Error err = AudioCommandRegistry::load_stream(path, stream, r_message);
		if (err != OK) {
			return err;
		}
	}

	const AudioMixerServer::FadeCurve curve = p_command.get_fade_curve();
	const float position = p_command.get_position();
	int changed = 0;
	String reason = "is playing"; // Completes "no player that fits ...".
	switch (type) {
		case AudioCommand::COMMAND_PLAY:
		case AudioCommand::COMMAND_TOGGLE: {
			reason = "has a stream";
			changed = _change_players(found, [&](auto *p_player) {
				if (type == AudioCommand::COMMAND_TOGGLE && _has_sound(p_player)) {
					return _stop_player(p_player, fade);
				}
				if (stream.is_valid()) {
					p_player->set_stream(stream);
				}
				return _play_player(p_player, position);
			});
		} break;
		case AudioCommand::COMMAND_STOP: {
			changed = stop(pattern, fade);
		} break;
		case AudioCommand::COMMAND_PAUSE: {
			changed = pause(pattern);
		} break;
		case AudioCommand::COMMAND_RESUME: {
			reason = "is paused";
			changed = resume(pattern);
		} break;
		case AudioCommand::COMMAND_FADE_IN:
		case AudioCommand::COMMAND_CROSS_FADE: {
			reason = "has a stream";
			changed = _change_players(found, [&](auto *p_player) {
				if (stream.is_valid()) {
					p_player->crossfade_to(stream, fade, curve);
				} else {
					p_player->fade_in(fade, curve);
				}
				return p_player->has_stream_playback();
			});
		} break;
		case AudioCommand::COMMAND_FADE_OUT: {
			changed = _change_players(found, [&](auto *p_player) {
				if (!_has_sound(p_player)) {
					return false;
				}
				p_player->fade_out(fade, curve);
				return true;
			});
		} break;
		case AudioCommand::COMMAND_SET_VOLUME: {
			changed = _change_players(found, [&](auto *p_player) {
				_set_player_volume(p_player, p_command.get_volume_db(), fade);
				return true;
			});
		} break;
		case AudioCommand::COMMAND_SET_PITCH: {
			changed = _change_players(found, [&](auto *p_player) {
				p_player->set_pitch_scale(p_command.get_pitch_scale());
				return true;
			});
		} break;
		case AudioCommand::COMMAND_SEEK: {
			changed = _change_players(found, [&](auto *p_player) {
				if (!p_player->has_stream_playback()) {
					return false;
				}
				// A seek starts a new playback. It does nothing on a paused player.
				const Ref<AudioStreamPlayback> before = p_player->get_stream_playback();
				p_player->seek(position);
				return p_player->has_stream_playback() && p_player->get_stream_playback() != before;
			});
		} break;
		case AudioCommand::COMMAND_SWITCH_TO_CLIP: {
			reason = "plays an AudioStreamInteractive";
			changed = _change_players(found, [&](auto *p_player) {
				if (!p_player->has_stream_playback()) {
					return false;
				}
				// AudioStreamPlaybackInteractive lives in the optional interactive_music module, so it is called by name.
				const Ref<AudioStreamPlayback> playback = p_player->get_stream_playback();
				if (!playback->has_method(SNAME("switch_to_clip_by_name"))) {
					return false;
				}
				playback->call(SNAME("switch_to_clip_by_name"), p_command.get_clip_name());
				return true;
			});
		} break;
		default: {
			// Handled above.
		} break;
	}
	if (changed == 0) {
		r_message = vformat("no player that fits \"%s\" %s.", pattern, reason);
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
	const TypedArray<AudioCommand> commands = p_commands->get_commands();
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
		if (_has_sound(p_typed)) {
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
		if (!_with_player(player, [](auto *p_typed) { return _has_sound(p_typed); })) {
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
