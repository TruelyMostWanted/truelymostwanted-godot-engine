/**************************************************************************/
/*  audio_stream_playlist.h                                               */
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

#include "core/templates/safe_refcount.h"
#include "scene/audio/audio_fade.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/audio/audio_stream_transition.h"

class AudioStreamPlaybackPlaylist;

class AudioStreamPlaylist : public AudioStream {
	GDCLASS(AudioStreamPlaylist, AudioStream)
	OBJ_SAVE_TYPE(AudioStream)

private:
	friend class AudioStreamPlaybackPlaylist;

	enum {
		MAX_STREAMS = 64
	};

	bool shuffle = false;
	bool loop = true;
	bool loop_track = false;
	double fade_time = 0.3;

	int stream_count = 0;
	Ref<AudioStream> audio_streams[MAX_STREAMS];
	HashSet<AudioStreamPlaybackPlaylist *> playbacks;

	Vector<Ref<AudioStream>> _get_list() const;
	void _set_list(const Vector<Ref<AudioStream>> &p_list);

public:
	virtual double get_bpm() const override;
	void set_stream_count(int p_count);
	int get_stream_count() const;
	void set_fade_time(float p_time);
	float get_fade_time() const;
	void set_shuffle(bool p_shuffle);
	bool get_shuffle() const;
	void set_loop(bool p_loop);
	virtual bool has_loop() const override;
	void set_loop_track(bool p_loop_track);
	bool has_loop_track() const;
	void set_list_stream(int p_stream_index, Ref<AudioStream> p_stream);
	Ref<AudioStream> get_list_stream(int p_stream_index) const;

	// Typed list API (the stream_count and stream_N properties stay for old files).
	void set_streams(const TypedArray<AudioStream> &p_streams);
	TypedArray<AudioStream> get_streams() const;
	void add_stream(const Ref<AudioStream> &p_stream);
	void insert_stream(int p_index, const Ref<AudioStream> &p_stream);
	void remove_stream(int p_index);
	void move_stream(int p_from, int p_to);
	int find_stream(const Ref<AudioStream> &p_stream) const;
	String get_stream_name(int p_index) const;

	// Time helpers in list order; tracks follow each other without overlap (see fade_time).
	double get_stream_length(int p_index) const;
	double get_stream_start_time(int p_index) const;
	int get_stream_index_at(double p_time) const;

	virtual Ref<AudioStreamPlayback> instantiate_playback() override;
	virtual double get_length() const override;
	virtual bool is_meta_stream() const override { return true; }
	virtual bool is_monophonic() const override { return false; } // Each playback has its own order, see `max_polyphony` of the players.
	virtual int get_playlist_size() const override { return stream_count; }
	virtual bool can_play_track(int p_index) const override;

protected:
	static void _bind_methods();
};

///////////////////////////////////////

class AudioStreamPlaybackPlaylist : public AudioStreamPlayback {
	GDCLASS(AudioStreamPlaybackPlaylist, AudioStreamPlayback)
	friend class AudioStreamPlaylist;

private:
	enum {
		MIX_BUFFER_SIZE = 128
	};
	AudioFrame mix_buffer[MIX_BUFFER_SIZE];
	AudioFrame fade_buffer[MIX_BUFFER_SIZE];

	Ref<AudioStreamPlaylist> playlist;
	Ref<AudioStreamPlayback> playback[AudioStreamPlaylist::MAX_STREAMS];

	// The order in which the tracks play, as indices of `AudioStreamPlaylist.streams`. Without `shuffle` it is 0, 1, 2, ...
	struct PlaylistOrder {
		int32_t previous_round[AudioStreamPlaylist::MAX_STREAMS] = {}; // At the start the same as `current_round`.
		int32_t current_round[AudioStreamPlaylist::MAX_STREAMS] = {};
		int32_t next_round[AudioStreamPlaylist::MAX_STREAMS] = {}; // Drawn when the last track starts (only with transitions), or when a move leads back.
		int32_t position = 0; // Place of the track that plays, or that comes in.
		bool next_ready = false;
	};

	// The change that runs between two tracks.
	struct PlaylistChange {
		int32_t old_index = -1; // The track that gets quiet beside the current one, -1 for none.
		int32_t new_index = -1; // The current track. During a wait it is still the one that gets quiet.
		double old_gain = 1.0;
		float new_gain = 1.0f;
		float wait = 0.0f; // Seconds until the track at `PlaylistOrder.position` starts. 0 outside of a wait.
	};

	PlaylistOrder order;
	PlaylistChange change;
	int order_count = 0; // Number of tracks the rounds were drawn for.

	// Moves of a script. They only change the order, the next mix() runs the change.
	struct Move {
		TrackMove move = TRACK_MOVE_STEP;
		int value = 0;
	};
	LocalVector<Move> early_moves; // Called before start(): the 2D and 3D players start in the next physics frame.
	int start_track = -1;
	bool started = false;
	bool nothing_heard = false; // Nothing was mixed since start(), so nothing has to fade out.
	bool moved = false; // The order has changed since the last mix().
	bool restart_requested = false;
	bool list_ended = false; // The place in the order is behind the last track.

	bool restarting = false; // The wait is one of restart_track().
	bool ending = false; // The last track fades out, then the playback stops.
	float wait_fade_in = 0.0f; // Fade in of the track that comes after the wait.
	int wait_curve = 0;

	// Transitions between the tracks, handed over before start(). mix() only reads them.
	TrackTransitions track_transitions;
	int transitions_track_count = 0;
	TrackTransition next_transition; // From the current track to the next one.
	bool has_next_transition = false;
	bool next_starts_over = false; // The next track belongs to the next round.
	bool fading_to_next = false; // The current track fades out before its end.

	double stream_todo = 0.0;
	double old_todo = 0.0; // The same for the track that gets quiet.
	AudioFade old_track_fade; // The track at `old_index` in a crossfade. Not active: `fade_time` counts.
	AudioFade track_fade; // The current track, from or to silence.
	double offset = 0.0;

	int loop_count = 0;

	bool active = false;

	// Track info written by start() and mix(), read on the main thread without a lock.
	double track_length = 0.0;
	double track_start = 0.0; // Start of the current track in the playlist, in play order.
	SafeNumeric<int> current_index{ -1 };
	SafeNumeric<uint32_t> track_serial;
	bool track_started = false; // A track started since the last _publish_track().
	SafeNumeric<float> track_position;
	SafeNumeric<float> playlist_position;
	void _update_track_start();
	void _publish_track();

	void _draw_round(int32_t *r_round) const;
	void _go_to_next_round();
	void _go_to_previous_round();
	void _find_next_transition();

	bool _can_play(int p_index) const;
	void _update_order_count();
	bool _advance(int p_direction);
	void _end_order();
	void _step(int p_amount);
	void _go_to(int p_index);
	void _finish();
	void _choose_track(int p_index);
	void _apply_order_move(const Move &p_move);

	void _start(double p_from_pos);
	void _start_track(int p_index, float p_fade_in, int p_curve);
	void _shorten_old_track(double p_duration);
	void _swap_tracks(float p_fade_out, float p_fade_in, int p_curve);
	void _run_move();
	void _run_silent_move();
	void _end_wait();

	void _update_playback_instances();

protected:
	static void _bind_methods();

public:
	virtual void start(double p_from_pos = 0.0) override;
	virtual void stop() override;
	virtual bool is_playing() const override;
	virtual int get_loop_count() const override; // times it looped
	virtual double get_playback_position() const override;
	virtual void seek(double p_time) override;
	virtual int mix(AudioFrame *p_buffer, float p_rate_scale, int p_frames) override;

	virtual void tag_used_streams() override;

	int get_current_index() const;
	Ref<AudioStream> get_current_stream() const;
	double get_position_in_stream() const;
	double get_position_in_playlist() const;
	virtual bool get_track_info(TrackInfo &r_info) const override;
	virtual Vector<Ref<AudioStream>> get_track_streams() const override;
	virtual double get_track_length(int p_index) const override;
	virtual void set_track_transitions(const TrackTransitions &p_transitions) override;
	virtual void set_start_track(int p_index) override;
	virtual bool move_track(TrackMove p_move, int p_value = 0) override;

	~AudioStreamPlaybackPlaylist();
};
