/**************************************************************************/
/*  audio_stream_player_internal.h                                        */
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

#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "scene/audio/audio_fade.h"
#include "scene/resources/audio/audio_stream.h"
#include "servers/audio/audio_server_enums.h"

class AudioCommand;
class AudioCommands;
class AudioStreamTransition;
class AudioStreamTransitions;
class AudioSamplePlayback;
class Node;
struct AudioFrame;

class AudioStreamPlayerInternal : public Object {
	GDCLASS(AudioStreamPlayerInternal, Object);

	friend class AudioSpectrumTexture; // Reads the playbacks.

private:
	struct ParameterData {
		StringName path;
		Variant value;
	};

	static inline const String PARAM_PREFIX = "parameters/";

	Node *node = nullptr;
	Callable play_callable;
	Callable stop_callable;
	bool physical = false;
	AuSE::PlaybackType playback_type = AuSE::PlaybackType::PLAYBACK_TYPE_DEFAULT;

	HashMap<StringName, ParameterData> playback_parameters;

	void _set_process(bool p_enabled);
	void _update_stream_parameters();

	bool _is_sample();
	bool sample_warned = false; // One message per player.

	// Playbacks of the previous stream of a crossfade; not counted in polyphony, no `finished`.
	struct FadingPlayback {
		Ref<AudioStreamPlayback> playback;
		Ref<AudioStream> stream; // Finds a stream that comes back while it fades out.
		AudioFade fade;
		float gain = 1.0f;
		float pitch_scale = 1.0f; // Of the player when it started to fade out.
	};
	LocalVector<FadingPlayback> fading_out;

	// The stream of transition_to() that starts when all others are silent. No stream: nothing waits.
	struct WaitingStream {
		Ref<AudioStream> stream;
		float fade_in_duration = 0.0f;
		int32_t curve = 0;
	};
	WaitingStream waiting;
	bool transitioning = false; // The fades belong to transition_to(): seek() keeps them, play() ends them.
	AudioFade fade;
	bool fade_stop_at_end = false;
	bool keep_fade_on_play = false;
	ObjectID track_playback;
	uint32_t track_serial = 0;
	int start_track = -1; // Of a playlist, for the next play_basic() only.
	double position_signal_elapsed = 0.0;
	bool playing_state = false; // Last value of `playing_changed`.
	bool being_freed = false; // A handler of `playing_changed` could free the player a second time.
	bool restarting = false; // Stop and start of seek() and monophonic restarts: no `playing_changed`.
	Ref<AudioStreamPlayback> starting; // Of a 2D or 3D player, from play() until AudioServer gets it in the next physics frame.
	bool starting_paused = false;

	bool _assign_stream(const Ref<AudioStream> &p_stream); // Returns whether the stream is a different one.
	void _stop_playbacks();
	void _stop_fading_out();
	void _move_to_fading_out(float p_duration, int p_curve);
	bool _has_ended(const Ref<AudioStreamPlayback> &p_playback) const;
	bool _can_start_waiting() const;
	void _start_waiting();
	Ref<AudioStreamTransition> _find_transition_to(const Ref<AudioStream> &p_to) const;
	void _set_track_transitions(const Ref<AudioStreamPlayback> &p_playback) const;

public:
	Vector<Ref<AudioStreamPlayback>> stream_playbacks;
	Ref<AudioStream> stream;
	Ref<AudioStreamTransitions> transitions; // Asked before the list of the project.

	SafeFlag active;

	float pitch_scale = 1.0;
	float volume_db = 0.0;
	bool volume_moving = false; // AudioStreamPlayerServer moves `volume_db`, and the next set_volume_db() ends that.
	bool autoplay = false;
	StringName bus;
	int max_polyphony = 1;
	float fade_gain = 1.0f; // Multiplies the volume of the current playbacks.
	bool fades_paused = false; // Fades stand still, and a playback that starts now starts paused.
	bool volumes_dirty = false; // A fade gain changed; cleared by apply_bus_volumes().
	float position_signal_interval = 0.0f;
	String subtitle_path; // Override of `AudioStream.subtitle_path` for `SubtitlePlayer`.

	void process();
	void ensure_playback_limit();

	void notification(int p_what);
	bool set(const StringName &p_name, const Variant &p_value);
	bool get(const StringName &p_name, Variant &r_ret) const;
	void get_property_list(List<PropertyInfo> *p_list) const;

	void set_stream(Ref<AudioStream> p_stream);
	bool set_cached_stream(const String &p_path);
	void set_volume_db(float p_volume_db); // Ends a move of "Set Volume": the last call wins.
	void set_pitch_scale(float p_pitch_scale);
	void set_max_polyphony(int p_max_polyphony);

	StringName get_bus() const;

	Ref<AudioStreamPlayback> play_basic();
	void seek(float p_seconds);
	void stop_basic();
	// For players that start their playback in the next physics frame. Until then it counts as playing or paused.
	void set_starting(const Ref<AudioStreamPlayback> &p_playback);
	bool take_starting(); // At the start. Returns whether the playback starts paused.
	bool is_playing() const;
	float get_playback_position();

	void set_playing(bool p_enable);
	// Emits `playing_changed` when "has a running, unpaused playback" changed, then the one of AudioStreamPlayerServer.
	void update_playing_state();
	bool is_active() const;

	void set_stream_paused(bool p_pause);
	bool get_stream_paused() const;

	bool has_stream_playback();
	Ref<AudioStreamPlayback> get_stream_playback();

	void set_playback_type(AuSE::PlaybackType p_playback_type);
	AuSE::PlaybackType get_playback_type() const;

	// Fades and crossfade. The nodes set every playback volume through apply_bus_volumes() and start
	// playbacks with get_faded_volumes(), so the fade gains apply on top of their own volume.
	void fade_in(float p_duration, int p_curve);
	void fade_out(float p_duration, int p_curve, bool p_stop_at_end);
	void crossfade_to(const Ref<AudioStream> &p_stream, float p_duration, int p_curve);
	void transition_to(const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition);
	// The transition of the lists, or null: rule of the player, rule of the project, general one of the player, general
	// one of the project. `p_from` is the file that plays and `p_from_track` its track, the same if it has no tracks.
	Ref<AudioStreamTransition> find_transition(const Ref<AudioStream> &p_from, const Ref<AudioStream> &p_from_track, const Ref<AudioStream> &p_to) const;
	bool is_fading() const;
	void apply_bus_volumes(const HashMap<StringName, Vector<AudioFrame>> &p_bus_volumes);
	// For players at a place: streams that transition_to() fades out follow it too. `p_doppler` multiplies their pitch.
	void update_place_of_fading_out(float p_highshelf_gain, float p_attenuation_cutoff_hz, float p_doppler);
	Vector<AudioFrame> get_faded_volumes(const Vector<AudioFrame> &p_volumes) const;

	// Track info: playlists report their current track, single streams index 0.
	int get_current_track_index();
	Ref<AudioStream> get_current_track_stream();
	double get_track_position();
	double get_position_in_playlist();

	// Moves through the playlist in `stream`, for the playback that was started last. If nothing plays, the playlist
	// starts. They return whether it worked; on invalid input they print an error and change nothing.
	bool is_playlist() const;
	bool step_tracks(int p_amount, bool p_forward);
	bool move_track(AudioStreamPlayback::TrackMove p_move, int p_value = 0);

	// The calls of AudioStreamPlayerServer for one player. They return whether something changed.
	bool has_sound(); // Something sounds, is paused, or waits for the old stream to get silent (`transition_to()`).
	bool try_play(float p_from_position);
	bool try_stop(float p_fade_time);
	bool try_pause();
	bool try_resume();

	// Audio commands. execute() is the call of the nodes, AudioStreamPlayerServer uses the steps below it for each player that fits.
	Error execute(const Ref<AudioCommand> &p_command);
	Error execute_commands(const Ref<AudioCommands> &p_commands);
	// Looks for values that no player can use; r_message explains the failure.
	static Error check_command(const AudioCommand &p_command, String &r_message);
	static bool is_playlist_command(const AudioCommand &p_command);
	// What a player must be like for the command. Completes "a player that ...".
	static String get_command_need(const AudioCommand &p_command);
	bool takes_command_stream(const AudioCommand &p_command);
	// `p_stream` and `p_transition` are the loaded `stream_path` and `transition_path` or null. Returns whether the player could do it.
	// The player may be freed afterwards, by a handler of a signal.
	bool run_command(const AudioCommand &p_command, const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition);

	AudioStreamPlayerInternal(Node *p_node, const Callable &p_play_callable, const Callable &p_stop_callable, bool p_physical);
};
