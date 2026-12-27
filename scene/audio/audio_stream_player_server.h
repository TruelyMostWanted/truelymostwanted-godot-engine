/**************************************************************************/
/*  audio_stream_player_server.h                                          */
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

#pragma once

#include "core/object/object.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/typed_array.h"
#include "scene/animation/tween.h"

class AudioCommand;
class AudioCommands;
class AudioStreamPlayer;
class Node;

// Knows every AudioStreamPlayer, AudioStreamPlayer2D and AudioStreamPlayer3D in the scene tree of the
// running game, finds them by name or path and controls them. The players add and remove themselves in
// AudioStreamPlayerInternal. Main thread only.
class AudioStreamPlayerServer : public Object {
	GDCLASS(AudioStreamPlayerServer, Object);

	static AudioStreamPlayerServer *singleton;

	struct PlayerEntry {
		ObjectID player_id;
		Ref<Tween> volume_tween; // Only while a command fades `volume_db`.
	};

	LocalVector<PlayerEntry> players; // In the order of entering the tree.
	HashSet<ObjectID> ignored_players; // Theme sounds, until they leave the tree.
	HashSet<String> warned_patterns; // Patterns of commands that found no player, one warning each.

	int64_t _find_entry(ObjectID p_player_id) const;
	static bool _is_playing(Node *p_player);
	// Empty if the pattern can fit a player.
	static String _get_pattern_error(const String &p_pattern);
	static bool _fits_pattern(const Node *p_player, const String &p_pattern);

	void _step_volume_move(float p_volume_db, ObjectID p_player_id);
	void _on_volume_tween_finished(ObjectID p_player_id, float p_volume_db);
	// ERR_DOES_NOT_EXIST if no player fits; r_message explains every other failure.
	Error _run_command(const AudioCommand &p_command, String &r_message);

#ifdef DEBUG_ENABLED
	// The editor asks while its "Audio Players" tab is visible, nothing is sent unasked.
	static Error _capture(void *p_server, const String &p_message, const Array &p_args, bool &r_captured);
#endif // DEBUG_ENABLED

protected:
	static void _bind_methods();

public:
	static AudioStreamPlayerServer *get_singleton() { return singleton; }

#ifdef DEBUG_ENABLED
	static constexpr const char *DEBUGGER_CAPTURE = "audio_players";
	static constexpr const char *DEBUGGER_MESSAGE_STATE = "audio_players:state";
	static constexpr uint32_t MAX_DEBUGGER_ROWS = 500;

	enum RowState : uint8_t {
		ROW_STOPPED,
		ROW_PLAYING,
		ROW_PAUSED,
	};
	enum RowClass : uint8_t {
		ROW_PLAYER,
		ROW_PLAYER_2D,
		ROW_PLAYER_3D,
	};

	// One player as the debugger shows it. It is sent as an array in the order of these fields.
	struct PlayerRow {
		ObjectID player_id;
		String path;
		String stream; // File path, else resource name or class. Empty without a stream.
		StringName bus;
		double position = 0.0;
		double length = 0.0; // 0 if the stream has no end.
		float volume_db = 0.0f;
		uint8_t state = ROW_STOPPED;
		uint8_t player_class = ROW_PLAYER;
	};

	// Fills at most MAX_DEBUGGER_ROWS rows, stopped players last. Returns the number of all players. Not bound.
	int get_player_rows(LocalVector<PlayerRow> &r_rows) const;
#endif // DEBUG_ENABLED

	TypedArray<Node> get_players() const;
	TypedArray<Node> get_playing_players() const;
	Node *find_player(const String &p_pattern) const;
	TypedArray<Node> find_players(const String &p_pattern) const;

	// They return how many players changed.
	int play(const String &p_pattern, float p_from_position = 0.0);
	int stop(const String &p_pattern, float p_fade_time = 0.0);
	int pause(const String &p_pattern);
	int resume(const String &p_pattern);

	// The playlist calls of the players. Players without a playlist are passed over.
	int restart_track(const String &p_pattern);
	int play_previous_track(const String &p_pattern, int p_amount = 1);
	int play_next_track(const String &p_pattern, int p_amount = 1);
	int finish_track(const String &p_pattern);
	int play_track(const String &p_pattern, int p_index);

	AudioStreamPlayer *get_or_add_global_player(const StringName &p_name);

	// `AudioCommand.channel` is the pattern.
	Error execute(const Ref<AudioCommand> &p_command);
	Error execute_commands(const Ref<AudioCommands> &p_commands);

	// Called by the players, not bound.
	void add_player(Node *p_player);
	void remove_player(Node *p_player);
	void ignore_player(Node *p_player); // Before the player enters the tree.
	void notify_playing_changed(Node *p_player, bool p_playing);
	void set_player_volume(Node *p_player, float p_volume_db, float p_fade_time); // For audio commands: a new one replaces the running one.
	void end_volume_move(Node *p_player); // `volume_db` stays where it stands.

	AudioStreamPlayerServer();
	~AudioStreamPlayerServer();
};
