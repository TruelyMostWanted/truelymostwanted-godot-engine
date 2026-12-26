/**************************************************************************/
/*  video_stream_player.h                                                 */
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

#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "scene/gui/control.h"
#include "scene/resources/drawable_texture_2d.h"
#include "scene/resources/video_list_run.h"
#include "scene/resources/video_stream.h"
#include "scene/resources/video_stream_transition.h"
#include "scene/resources/video_transition_mixer.h"
#include "servers/audio/audio_rb_resampler.h"

class BlitMaterial;
class VideoCommand;
class VideoCommands;
class VideoStreamTransitions;

class VideoStreamPlayer : public Control {
	GDCLASS(VideoStreamPlayer, Control);

public:
	enum OutputMode {
		OUTPUT_MODE_AUTO,
		OUTPUT_MODE_DIRECT_AND_TEXTURE,
		OUTPUT_MODE_TEXTURE_ONLY,
	};

private:
	enum TargetError {
		TARGET_ERROR_NONE,
		TARGET_ERROR_PAINTED,
		TARGET_ERROR_FORMAT,
		TARGET_ERROR_TOO_LARGE,
	};

	// The player that wrote last into a texture. While it plays, no other player writes.
	struct VideoTargetWriter {
		ObjectID texture;
		ObjectID player;
	};

	// What to open: a film alone, or a film of a playlist.
	struct VideoFilm {
		Ref<VideoStream> stream;
		Ref<VideoStreamPlaylist> playlist;
		int index = -1; // In `films`. -1 if the list does not play.
		Vector<Ref<VideoStream>> films; // The playlist as it was when the film was opened.

		Ref<VideoStream> get_source() const { return playlist.is_valid() ? Ref<VideoStream>(playlist) : stream; }
	};

	// A film that is open. A second one exists only during a change, and just before the next film of a playlist.
	struct VideoTrack : public VideoFilm {
		Ref<VideoStreamPlayback> playback;
		AudioRBResampler resampler;
		SafeFlag mixing; // The film plays and is not paused. The audio thread asks only this, not the playback.
		int wait_resampler = 0;
		float gain = 1.0f; // Of the change, on top of the volume. Guarded by the lock of the AudioServer, as the next one.
		float mixed_gain = 1.0f; // At the end of the last mix block.
		uint64_t end_msec = 0; // Not 0: the film is closed, and its sound is over at this time at the latest.
		double wait_time = 0.0; // Seconds without a first picture.
		double end_position = -1.0; // Not negative: the film ended during the change, and its last picture stays.
		bool has_picture = false;
		bool first_frame = false;
	};

	// The running change from one film to the next.
	struct VideoChange {
		VideoTrack *old_track = nullptr; // Plays together with the current film. Only a crossfade and a shader have it.
		VideoTrack *next_track = nullptr; // Open, but not started: it has no picture yet, or the player is paused.
		VideoFilm next_film; // Until the new film starts.
		VideoTransitionMixer mixer;
		Ref<Texture2D> old_texture; // The own picture of each film.
		Ref<Texture2D> new_texture;
		Ref<DrawableTexture2D> old_picture; // A copy, because a film that ends may lose its last picture. Or the still picture of the change before.
		Ref<DrawableTexture2D> mixed_picture;
		VideoStreamTransition::Mode mode = VideoStreamTransition::MODE_CROSSFADE;
		float fade_out_duration = 0.0f;
		float fade_in_duration = 1.0f; // The whole duration, if the change does not go through a color.
		float progress = 0.0f; // From 0 to 1. Through a color, the new film starts at 0.5.
		bool backwards = false;
		bool is_started = false; // The new film is the current one.
		bool from_nothing = false; // No film plays at its start. The last picture of an earlier one may still be there.
		bool is_frozen = false; // The current film stands still and is silent until the next one starts.

		bool has_mixed_picture() const { return mode != VideoStreamTransition::MODE_CUT && (is_started || (progress > 0.0f && !from_nothing)); }
		// Whether the picture is neither the old film nor the new one.
		bool is_mixed() const { return is_frozen || has_mixed_picture(); }
	};

	// The volume on its way to another one, after the command "Set Volume".
	struct VideoVolumeMove {
		float from_db = 0.0f;
		float to_db = 0.0f;
		float duration = 0.0f; // In seconds, as the next one.
		float elapsed = 0.0f;
		bool active = false;
	};

	// What comes after the current film of a playlist. Exists only in the last part of the film.
	struct VideoPlan {
		VideoListRun run;
		VideoTrack *track = nullptr; // Null if no film is left.
		Ref<VideoStreamTransition> transition; // Null for a cut.
		double lead = 0.0; // So many seconds before the end of the film the change starts.
		bool is_open = false; // Tried to open the film.
		bool loop = false; // The settings of the list that this was made for.
		bool loop_track = false;
	};

	VideoListRun *run = nullptr; // Only while a playlist plays. Already at the film that comes in.
	VideoPlan *plan = nullptr;
	bool is_start_failing = false; // While `finished` tells that no film of the list can be opened.
	VideoTrack *track = nullptr; // The current film: `stream` and all that belongs to it. Never null.
	VideoChange *change = nullptr;
	uint32_t change_id = 0; // Another value: the films are not the same any more.
	bool picture_arrived = false;
	LocalVector<VideoTrack *> sounding_tracks; // Changed under the lock of the AudioServer, read by the audio thread.
	Ref<VideoStreamTransitions> transitions;

	int sp_get_channel_count() const;
	bool mix(VideoTrack *p_track, AudioFrame *p_buffer, int p_frames);

	Ref<Texture2D> texture;
	Size2 texture_size;
	void texture_changed(const Ref<Texture2D> &p_texture);
	void _remove_texture();

	Vector<AudioFrame> mix_buffer;
	int wait_resampler_limit = 2;

	bool paused = false;
	bool paused_from_tree = false;
	bool playing_state = false; // Last value of `playing_changed`.
	bool being_freed = false; // A handler of `playing_changed` could free the player a second time.
	bool autoplay = false;
	bool film_processing = false; // The films need the internal processing. A volume move can need it without them.
	VideoVolumeMove volume_move;
	float volume = 1.0;
	float mixed_volume = 1.0f; // At the end of the last mix block. Guarded by the lock of the AudioServer.
	float speed_scale = 1.0;
	bool expand = false;
	bool loop = false;
	int buffering_ms = 500;
	int audio_track = 0;
	int bus_index = 0;

	StringName bus;
	String subtitle_path;

	Ref<DrawableTexture2D> target_texture;
	OutputMode output_mode = OUTPUT_MODE_AUTO;
	TargetError target_error = TARGET_ERROR_NONE; // The last reported problem, so it is printed once.

	static Mutex target_mutex; // Guards the three below.
	static LocalVector<VideoTargetWriter> target_writers;
	static Ref<BlitMaterial> target_material; // Freed with the last target.
	static int target_count;

	VideoStreamPlayer *_get_target_writer() const;
	void _set_target_writer();
	void _claim_target();
	void _remove_target_writer();
	void _link_target();
	void _unlink_target();
	void _target_changed();
	void _update_target_error();
	bool _has_picture() const;
	bool _is_drawing_itself() const;
	void _update_drawing_itself();
	void _refresh_target();
	void _write_new_picture();
	void _write_unreported_picture();
	void _copy_old_picture();
	void _mix_pictures();
	void _show_change();
	void _write_target(bool p_setup);

	void _play(bool p_new_start);
	void _update_playing_state();
	static bool _is_freed(ObjectID p_player) { return ObjectDB::get_instance(p_player) == nullptr; } // To be asked after each signal and each call of a format: its script can free the player.
	void _disconnect_film();
	void _connect_film();

	Ref<VideoStreamTransition> _find_transition(const VideoFilm &p_from, const VideoFilm &p_to) const;
	void _picture_arrived();
	void _prepare_film(VideoTrack *p_track, double p_step);
	VideoTrack *_open_film(const VideoFilm &p_film, bool p_is_quiet = false);
	bool _can_open(const Ref<VideoStream> &p_stream);
	bool _open_next_film();
	static void _close_playback(VideoTrack *p_track);
	static void _drop_opened_track(VideoTrack *p_track);
	void _close_track(VideoTrack *p_track);
	void _end_track(VideoTrack *p_track);
	void _free_ending_tracks(bool p_all);
	void _update_film(VideoTrack *p_track, double p_step);
	void _set_films_paused(bool p_paused);
	bool _transition_to(const Ref<VideoStream> &p_stream, const Ref<VideoStreamTransition> &p_transition);
	bool _turn_change(const Ref<VideoStream> &p_stream, bool p_cut);
	void _start_change(VideoTrack *p_new_track, const Ref<VideoStreamTransition> &p_transition, bool p_nothing_plays);
	VideoTrack *_switch_film(VideoTrack *p_new_track);
	void _film_started(const Ref<VideoStream> &p_old_source);
	void _start_next_film();
	void _update_gains();
	void _process_change(double p_step);
	void _unfreeze_film();
	void _free_change(VideoChange *p_change);
	void _drop_change();
	bool _end_change();
	void _finish_change();

	void _drop_plan();
	void _end_list();
	void _finish_list();
	VideoTrack *_open_list_film(VideoListRun &r_run, int p_direction, int p_current_index = -1);
	void _start_list(int p_index = -1);
	double _get_longest_change(const VideoTrack *p_next_track) const;
	void _plan_change();
	void _process_list();
	void _change_to(VideoTrack *p_new_track, const Ref<VideoStreamTransition> &p_transition);
	void _go_to(VideoListRun &r_new_run, int p_direction, bool p_is_end);
	bool _can_go_through_list() const;
	void _step_track(int p_amount, bool p_is_end);

	void _set_film_processing(bool p_enabled);
	void _apply_volume_db(float p_db);
	void _seek_or_finish(double p_position);
	void _advance_volume_move(double p_delta);
	void _end_volume_move();

	void _update_mixing(VideoTrack *p_track);
	void _flush_sound(VideoTrack *p_track);
	void _set_up_sound(VideoTrack *p_track);
	void _mix_audio();
	void _mix_audio_of(VideoTrack *p_track, float p_volume_from);
	static int _audio_mix_callback(void *p_udata, const float *p_data, int p_frames);
	static void _mix_audios(void *p_self);

protected:
	static void _bind_methods();
	void _notification(int p_notification);

public:
	Size2 get_minimum_size() const override;
	PackedStringArray get_configuration_warnings() const override;

	void set_expand(bool p_expand);
	bool has_expand() const;

	Ref<Texture2D> get_video_texture() const;

	void set_stream(const Ref<VideoStream> &p_stream);
	bool set_cached_video_stream(const String &p_path);
	Ref<VideoStream> get_stream() const;

	void set_subtitle_path(const String &p_subtitle_path);
	String get_subtitle_path() const;

	void play();
	void stop();
	bool is_playing() const;

	void set_transitions(const Ref<VideoStreamTransitions> &p_transitions);
	Ref<VideoStreamTransitions> get_transitions() const;

	void transition_to(const Ref<VideoStream> &p_stream, const Ref<VideoStreamTransition> &p_transition = Ref<VideoStreamTransition>());
	bool is_transitioning() const;

	void restart_track();
	void play_previous_track(int p_amount = 1);
	void play_next_track(int p_amount = 1);
	void finish_track();
	void play_track(int p_index);
	int get_current_track_index() const;
	Ref<VideoStream> get_current_track_stream() const;

	void set_loop(bool p_loop);
	bool has_loop() const;

	void set_paused(bool p_paused);
	bool is_paused() const;

	void set_volume(float p_vol);
	float get_volume() const;

	void set_volume_db(float p_db);
	float get_volume_db() const;

	void set_speed_scale(float p_speed_scale);
	float get_speed_scale() const;

	Error execute(const Ref<VideoCommand> &p_command);
	Error execute_commands(const Ref<VideoCommands> &p_commands);

	String get_stream_name() const;
	double get_stream_length() const;
	double get_stream_position() const;
	void set_stream_position(double p_position);

	void set_autoplay(bool p_enable);
	bool has_autoplay() const;

	void set_audio_track(int p_track);
	int get_audio_track() const;

	void set_buffering_msec(int p_msec);
	int get_buffering_msec() const;

	void set_bus(const StringName &p_bus);
	StringName get_bus() const;

	void set_target_texture(const Ref<DrawableTexture2D> &p_texture);
	Ref<DrawableTexture2D> get_target_texture() const;

	void set_output_mode(OutputMode p_mode);
	OutputMode get_output_mode() const;

	// Internal, for the inspector: `loop` is for a single film and does nothing with a playlist.
	bool is_loop_ignored() const;
	static String get_loop_warning_text();

	// Internal: the picture that the player and its target texture show. During a change, it is not the one of the film.
	Ref<Texture2D> get_shown_picture() const;
	// Internal: where the whole video lies in a target texture. As large as possible, in the middle.
	static Rect2i get_fitted_rect(const Size2i &p_video_size, const Size2i &p_target_size);

	VideoStreamPlayer();
	~VideoStreamPlayer();
};

VARIANT_ENUM_CAST(VideoStreamPlayer::OutputMode);
