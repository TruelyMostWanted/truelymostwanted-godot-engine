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
#include "scene/resources/video_stream.h"
#include "servers/audio/audio_rb_resampler.h"

class BlitMaterial;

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

	Ref<VideoStreamPlayback> playback;
	Ref<VideoStream> stream;

	int sp_get_channel_count() const;
	bool mix(AudioFrame *p_buffer, int p_frames);

	Ref<Texture2D> texture;
	Size2 texture_size;
	void texture_changed(const Ref<Texture2D> &p_texture);
	void _remove_texture();

	AudioRBResampler resampler;
	Vector<AudioFrame> mix_buffer;
	SafeFlag mixing; // The film plays and is not paused. The audio thread asks only this, not the playback.
	int wait_resampler = 0;
	int wait_resampler_limit = 2;

	bool paused = false;
	bool paused_from_tree = false;
	bool playing_state = false; // Last value of `playing_changed`.
	bool autoplay = false;
	float volume = 1.0;
	float speed_scale = 1.0;
	bool expand = false;
	bool loop = false;
	bool first_frame = false;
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
	void _write_target(bool p_setup);

	void _play(bool p_new_start);
	void _update_playing_state();
	void _update_mixing();
	void _flush_sound();
	void _mix_audio();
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
	Ref<VideoStream> get_stream() const;

	void set_subtitle_path(const String &p_subtitle_path);
	String get_subtitle_path() const;

	void play();
	void stop();
	bool is_playing() const;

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

	// Internal: where the whole video lies in a target texture. As large as possible, in the middle.
	static Rect2i get_fitted_rect(const Size2i &p_video_size, const Size2i &p_target_size);

	~VideoStreamPlayer();
};

VARIANT_ENUM_CAST(VideoStreamPlayer::OutputMode);
