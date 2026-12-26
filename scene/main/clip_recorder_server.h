/**************************************************************************/
/*  clip_recorder_server.h                                                */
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
#include "core/os/condition_variable.h"
#include "core/os/mutex.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "scene/resources/clip_recording_options.h"
#include "servers/movie_writer/clip_writer.h"

class SceneTree;
class Viewport;

// Records a WebM of the whole game with a recorder of the platform, such as that of the browser, instead of a `ClipWriter`.
// Lets `scene/` use it without a header of the platform. All calls on the main thread, one clip at a time.
class ClipPlatformRecorder {
public:
	virtual String get_extension() const = 0; // Of the files it writes, without a dot. Empty if it cannot record.
	// The size in the settings is that of the window.
	virtual Error start(const String &p_path, const ClipWriter::Settings &p_settings, int p_frames_per_second, double p_max_length) = 0;
	virtual void stop() = 0; // The rest of the file still arrives.
	virtual bool is_done() const = 0; // Everything has arrived, or an error ended the clip.
	virtual Error finish() = 0; // Saves what has arrived. An error removes the file.
	virtual void cancel() = 0;

	virtual ~ClipPlatformRecorder() {}
};

// Records the main window or one viewport as a clip, one at a time. The main thread asks for pictures, a thread of its
// own writes them. The game never waits for the writer: if too many pictures wait, the next one is left out.
// The audio thread only copies the sound for the writer.
class ClipRecorderServer : public Object {
	GDCLASS(ClipRecorderServer, Object);

public:
	enum State : uint8_t {
		STATE_IDLE,
		STATE_RECORDING,
		STATE_SAVING,
		STATE_MAX,
	};

	typedef ClipPlatformRecorder *(*CreatePlatformRecorderFunc)();

	static CreatePlatformRecorderFunc create_platform_recorder; // Set it before the engine registers its types.

	static constexpr uint32_t MAX_WAITING_PICTURES = 4;
	static constexpr uint32_t MAX_WAITING_SOUND_BLOCKS = 128; // 1.4 seconds at 48 kHz.
	static constexpr int SOUND_BLOCK_FRAMES = 512;
	static constexpr uint64_t MAX_SOUND_SHIFT_USEC = 100000; // Hard to notice.
	static constexpr uint64_t MAX_SOUND_AHEAD_USEC = 1000000; // For so long the sound may run ahead: longer than one step of a driver.
	static constexpr uint64_t MAX_PICTURE_WAIT_USEC = 250000; // After the end, for the last pictures. Then they are fetched.

private:
	// The running clip, or the last one. All times are real time in microseconds, never the time of the game.
	struct ClipRecording {
		String path;
		ObjectID viewport; // Null if the pictures come from `add_picture()`.
		uint64_t start_usec = 0;
		uint64_t length_usec = 0; // Set at the end.
		uint64_t max_length_usec = 0;
		uint64_t picture_interval_usec = 0;
		uint64_t next_picture_usec = 0; // Since the start.
		uint64_t audio_frame_count = 0; // Given to the writer, silence too. Only the writer thread uses it.
		ClipPicture waiting_pictures[MAX_WAITING_PICTURES]; // A ring that starts at `first_waiting`, sorted by time.
		uint32_t first_waiting = 0;
		uint32_t waiting_count = 0;
		uint64_t last_taken_usec = 0; // Time of the last picture the writer took. An older one comes too late.
		Size2i size;
		uint32_t id = 0; // A picture that arrives late does not get into the next clip.
		uint32_t picture_count = 0; // With those left out.
		uint32_t dropped_picture_count = 0;
		uint32_t expected_picture_count = 0; // On their way from the graphics card.
		Error picture_error = OK; // The graphics card did not give a picture.
		Error error = OK;
		State state = STATE_IDLE;
		bool uses_platform = false; // `platform_recorder` writes it: no pictures, no sound and no thread here.
		bool ending = false; // No more pictures come. The writer thread writes what waits and closes the file.
		bool canceled = false;
		bool written = false; // The writer thread is done, `error` is final.
	};

	struct SoundBlock {
		uint64_t first_frame = 0; // Since the start of the clip, in the mix rate of the clip.
		int frame_count = 0; // In the mix rate of the driver.
		int clip_frame_count = 0; // The same time in the mix rate of the clip.
		AudioFrame frames[SOUND_BLOCK_FRAMES];
	};

	// The way of the sound from the audio thread to the writer thread, without a lock. Every block knows its place in the
	// clip, so what is missing becomes silence and never moves the rest.
	struct ClipSound {
		LocalVector<SoundBlock> blocks; // A ring, empty if the clip has no sound.
		SafeNumeric<uint32_t> written_count; // Only the audio thread changes it.
		SafeNumeric<uint32_t> read_count; // Only the writer thread changes it.
		uint64_t start_usec = 0;
		uint64_t next_frame = 0; // Belongs to the audio thread, as the next four.
		uint64_t in_step_usec = 0; // When the sound was last not too far ahead of the clock.
		uint64_t rate_rest = 0; // What is left of a frame when the driver has another rate.
		int driver_mix_rate = 0;
		bool has_started = false;
		AudioFrame last_frame; // Of the block before. Belongs to the writer thread.
		int mix_rate = 0; // Of the clip. It never changes, a driver may.

		uint64_t usec_to_frames(uint64_t p_usec) const { return p_usec * mix_rate / 1000000; }
		uint32_t get_waiting_count() const { return written_count.get() - read_count.get(); }
	};

	static ClipRecorderServer *singleton;

	// The writer thread and the render thread see `clip` only under this lock. Only the main thread changes the state.
	BinaryMutex mutex;
	ConditionVariable writer_wakeup;
	ClipRecording clip;
	Thread writer_thread;
	ClipWriter *writer = nullptr; // Belongs to the writer thread while that runs.
	ClipSound sound;
	ClipPlatformRecorder *platform_recorder = nullptr; // Only on a platform that has one.

	// A small view that draws the recorded one in clip size, so that only few pixels are read.
	RID view;
	RID view_canvas;
	RID view_item;
	RID view_shader;
	RID view_material;
	bool is_view_busy = false; // A picture is asked for, but not drawn yet.
	bool is_view_read = false; // The picture is read once it is drawn.

	uint64_t _get_running_usec() const;
	void _set_state(State p_state);
	void _watch_tree(SceneTree *p_tree);
	bool _uses_platform(ClipRecordingOptions::Format p_format) const;
	String _get_extension(ClipRecordingOptions::Format p_format) const;
	void _reset_clip(const String &p_path, int p_frames_per_second, double p_max_length);
	Error _start_platform_clip(const String &p_path, const ClipWriter::Settings &p_settings, int p_frames_per_second, double p_max_length, SceneTree *p_tree);

	void _create_view(Viewport *p_viewport);
	void _free_view();
	void _update_view_colors(const Viewport *p_viewport);
	bool _update_view();
	void _request_picture(uint64_t p_time_usec);
	void _await_view(bool p_read);
	void _view_frame_starting();
	void _view_drawn(uint32_t p_clip_id, bool p_read);
	static void _read_on_render_thread(RID p_texture, const Size2i &p_size, uint32_t p_clip_id, uint64_t p_time_usec);
	static void _picture_read(const PackedByteArray &p_data, const Size2i &p_size, uint32_t p_clip_id, uint64_t p_time_usec);
	void _add_picture(uint32_t p_clip_id, const ClipPicture &p_picture);
	void _fail_picture(uint32_t p_clip_id, Error p_error);
	uint32_t _get_clip_id() const;

	void _look_for_pictures(bool &r_expected, bool &r_arrived) const;
	void _wait_for_last_pictures();
	void _fetch_last_pictures();
	void _end_pictures();
	void _viewport_exiting();

	void _start_sound(int p_mix_rate);
	void _stop_sound();
	static void _sound_mixed(void *p_server, const AudioFrame *p_frames, int p_frame_count);
	Error _write_silence(uint64_t p_end_frame);
	Error _write_block(const SoundBlock &p_block, uint64_t p_end_frame);
	Error _write_sound(uint64_t p_filled_frame, uint64_t p_end_frame);

	static void _writer_thread_func(void *p_server);
	bool _has_work() const;
	bool _write_next(Error &r_error);
	void _write_clip();
	void _close_clip(Error p_error);
	void _write_between_frames();
	void _free_writer();
	void _finish_clip();

protected:
	static void _bind_methods();

public:
	static ClipRecorderServer *get_singleton();

	Error start_recording(Viewport *p_viewport = nullptr, const Ref<ClipRecordingOptions> &p_options = Ref<ClipRecordingOptions>(), const String &p_path = String());
	void stop_recording();
	void cancel_recording();

	State get_state() const;
	bool is_recording() const;
	double get_recording_length() const;
	int get_dropped_frame_count() const;
	bool is_format_supported(ClipRecordingOptions::Format p_format) const;
	String make_recording_path(ClipRecordingOptions::Format p_format) const;

	// For `ClipWriter::Settings`: 0 if the clip gets no sound.
	static int get_sound_mix_rate(ClipRecordingOptions::Format p_format, bool p_record_audio);

	// Asks the renderer: a window with HDR output is drawn with HDR 2D too, but its property `use_hdr_2d` stays off.
	static bool is_drawn_with_hdr_2d(const Viewport *p_viewport);

	// Even numbers, never larger than the view. Zero if the view has no size.
	static Size2i get_clip_size(const Size2i &p_source, ClipRecordingOptions::Format p_format, int p_max_height);

	// Starts a clip with a writer, which it frees at the end. Without a viewport the pictures come from `add_picture()`.
	Error start_clip(ClipWriter *p_writer, const String &p_path, const ClipWriter::Settings &p_settings, int p_frames_per_second, double p_max_length, Viewport *p_viewport = nullptr);
	void expect_picture(); // One is on its way: a clip that stops waits for its `add_picture()` or `fail_picture()`.
	void add_picture(const ClipPicture &p_picture); // From any thread. Leaves the picture out if too many wait, or if a newer one is written already.
	void fail_picture(Error p_error); // From any thread. The clip cannot be saved.
	void add_sound(const AudioFrame *p_frames, int p_frame_count, uint64_t p_time_usec, int p_mix_rate); // From one thread, only for a clip with sound. The time is that since the start.
	void process(); // Once per frame.
	void finish(); // Saves the clip and waits for it, at the end of the game.

	ClipRecorderServer();
	~ClipRecorderServer();
};

VARIANT_ENUM_CAST(ClipRecorderServer::State);
