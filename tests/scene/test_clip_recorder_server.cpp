/**************************************************************************/
/*  test_clip_recorder_server.cpp                                         */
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

TEST_FORCE_LINK(test_clip_recorder_server)

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/os/semaphore.h"
#include "core/os/time.h"
#include "scene/main/clip_recorder_server.h"
#include "servers/audio/audio_server.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestClipRecorderServer {

// What a writer got. It outlives the writer, which the server frees.
struct WrittenClip {
	LocalVector<uint64_t> times_usec; // Read it only after the clip has ended.
	LocalVector<AudioFrame> sound; // Also only after the end.
	Semaphore picture_started;
	Semaphore picture_allowed; // One count per picture that may be written.
	int failing_picture = -1; // This one cannot be written.
};

// Waits before every picture until the test allows it, like a very slow device.
class SlowClipWriter : public ClipWriter {
	WrittenClip *written = nullptr;

protected:
	virtual Error write_begin() override { return store_data((const uint8_t *)"clip", 4); }
	virtual Error write_picture(const ClipPicture &p_picture) override {
		written->picture_started.post();
		written->picture_allowed.wait();
		if (written->failing_picture == int(written->times_usec.size())) {
			return ERR_FILE_CANT_WRITE;
		}
		written->times_usec.push_back(p_picture.time_usec);
		return OK;
	}
	virtual Error write_audio(const AudioFrame *p_frames, int p_frame_count) override {
		for (int i = 0; i < p_frame_count; i++) {
			written->sound.push_back(p_frames[i]);
		}
		return OK;
	}
	virtual Error write_end(uint64_t p_end_usec) override { return OK; }

public:
	SlowClipWriter(WrittenClip *p_written) :
			written(p_written) {}
};

static constexpr uint64_t PICTURE_USEC = 100000;

static Error start_slow_clip(WrittenClip *p_written, const String &p_path, int p_mix_rate = 0) {
	ClipWriter::Settings settings;
	settings.size = Size2i(4, 2);
	settings.mix_rate = p_mix_rate;
	return ClipRecorderServer::get_singleton()->start_clip(memnew(SlowClipWriter(p_written)), p_path, settings, 10, 60.0);
}

static void add_pictures(int p_first, int p_count) {
	for (int i = p_first; i < p_first + p_count; i++) {
		ClipPicture picture;
		picture.image = Image::create_empty(4, 2, false, Image::FORMAT_RGBA8);
		picture.time_usec = i * PICTURE_USEC;
		ClipRecorderServer::get_singleton()->add_picture(picture);
	}
}

// Calls the server once per frame, as the scene tree does, until the clip has ended.
static bool wait_until_idle() {
	ClipRecorderServer *server = ClipRecorderServer::get_singleton();
	const uint64_t start = Time::get_singleton()->get_ticks_msec();
	while (server->get_state() != ClipRecorderServer::STATE_IDLE && Time::get_singleton()->get_ticks_msec() - start < 10000) {
		server->process();
		OS::get_singleton()->delay_usec(1000);
	}
	return server->get_state() == ClipRecorderServer::STATE_IDLE;
}

static void remove_file(const String &p_path) {
	if (FileAccess::exists(p_path)) {
		DirAccess::remove_absolute(p_path);
	}
}

// Plays a steady tone on the Master bus, without a stream.
struct Tone {
	SafeFlag is_on;
	SafeNumeric<uint32_t> mix_count;
	SafeNumeric<uint64_t> start_usec; // When the first tone was mixed.

	static void mix(void *p_tone) {
		Tone *tone = static_cast<Tone *>(p_tone);
		if (tone->is_on.is_set()) {
			if (tone->start_usec.get() == 0) {
				tone->start_usec.set(Time::get_singleton()->get_ticks_usec());
			}
			AudioFrame *frames = AudioServer::get_singleton()->thread_get_channel_mix_buffer(0, 0);
			for (int i = 0; i < AudioServer::get_singleton()->thread_get_mix_buffer_size(); i++) {
				frames[i] += AudioFrame(0.5f, -0.25f);
			}
		}
		tone->mix_count.increment();
	}

	// `false` if the audio thread does not run.
	bool wait_for_mixes(uint32_t p_count) const {
		const uint32_t first = mix_count.get();
		const uint64_t start = Time::get_singleton()->get_ticks_msec();
		while (mix_count.get() - first < p_count && Time::get_singleton()->get_ticks_msec() - start < 20000) {
			OS::get_singleton()->delay_usec(1000);
		}
		return mix_count.get() - first >= p_count;
	}

	Tone() { AudioServer::get_singleton()->add_mix_callback(mix, this); }
	~Tone() {
		AudioServer::get_singleton()->lock(); // No mix runs while the callback goes.
		AudioServer::get_singleton()->remove_mix_callback(mix, this);
		AudioServer::get_singleton()->unlock();
	}
};

// The dummy driver mixes 8 blocks of 512 frames at once.
static constexpr uint32_t DRIVER_STEP_MIXES = 8;

// The sound is as long as the clip. The last step of the driver may be a little ahead of the clock.
static void check_sound_length(const WrittenClip &p_written) {
	const double mix_rate = AudioServer::get_singleton()->get_mix_rate();
	const double length = ClipRecorderServer::get_singleton()->get_recording_length();
	const double sound_length = p_written.sound.size() / mix_rate;
	CHECK(sound_length >= length - 0.001);
	CHECK(sound_length <= length + ClipRecorderServer::MAX_SOUND_SHIFT_USEC / 1000000.0 + 0.02);
}

static Array make_states(const LocalVector<int> &p_states) {
	Array states;
	for (int state : p_states) {
		states.push_back(Array({ state }));
	}
	return states;
}

TEST_CASE("[ClipRecording][ClipRecorderServer][Audio] REQ-3: A clip has the sound of the Master bus, with its volume and mute") {
	ClipRecorderServer *server = ClipRecorderServer::get_singleton();
	AudioServer *audio = AudioServer::get_singleton();
	const String path = TestUtils::get_temp_path("clip_sound.webm");
	Tone tone;
	tone.is_on.set();
	audio->set_bus_volume_db(0, Math::linear_to_db(0.5f));

	for (bool muted : { false, true }) {
		remove_file(path);
		audio->set_bus_mute(0, muted);
		WrittenClip written;
		written.picture_allowed.post(1);
		REQUIRE(start_slow_clip(&written, path, audio->get_mix_rate()) == OK);
		add_pictures(0, 1);
		REQUIRE(tone.wait_for_mixes(3 * DRIVER_STEP_MIXES));
		server->stop_recording();
		REQUIRE(wait_until_idle());
		CHECK(FileAccess::exists(path));

		uint32_t loud_count = 0;
		uint32_t wrong_count = 0;
		for (const AudioFrame &frame : written.sound) {
			if (frame.left == 0 && frame.right == 0) {
				continue;
			}
			loud_count++;
			if (!Math::is_equal_approx(frame.left, 0.25f) || !Math::is_equal_approx(frame.right, -0.125f)) {
				wrong_count++;
			}
		}
		CHECK(wrong_count == 0);
		if (muted) {
			CHECK(loud_count == 0);
		} else {
			CHECK(loud_count >= DRIVER_STEP_MIXES * audio->thread_get_mix_buffer_size());
		}
		check_sound_length(written);
	}
	remove_file(path);
}

TEST_CASE("[ClipRecording][ClipRecorderServer][Audio] REQ-4: A GIF and a clip without record_audio get no sound") {
	const int mix_rate = AudioServer::get_singleton()->get_mix_rate();
	CHECK(ClipRecorderServer::get_sound_mix_rate(ClipRecordingOptions::FORMAT_WEBM, true) == mix_rate);
	CHECK(ClipRecorderServer::get_sound_mix_rate(ClipRecordingOptions::FORMAT_WEBM, false) == 0);
	CHECK(ClipRecorderServer::get_sound_mix_rate(ClipRecordingOptions::FORMAT_GIF, true) == 0);
	CHECK(ClipRecorderServer::get_sound_mix_rate(ClipRecordingOptions::FORMAT_GIF, false) == 0);

	const String path = TestUtils::get_temp_path("clip_no_sound.webm");
	remove_file(path);
	Tone tone;
	tone.is_on.set();
	WrittenClip written;
	written.picture_allowed.post(1);
	REQUIRE(start_slow_clip(&written, path, 0) == OK);
	add_pictures(0, 1);
	REQUIRE(tone.wait_for_mixes(2 * DRIVER_STEP_MIXES));
	ClipRecorderServer::get_singleton()->stop_recording();
	REQUIRE(wait_until_idle());
	CHECK(FileAccess::exists(path));
	CHECK(written.times_usec.size() == 1);
	CHECK(written.sound.is_empty());
	remove_file(path);
}

TEST_CASE("[ClipRecording][ClipRecorderServer][Audio] REQ-13: The sound stays in step when the writer is too slow") {
	ClipRecorderServer *server = ClipRecorderServer::get_singleton();
	const double mix_rate = AudioServer::get_singleton()->get_mix_rate();
	const String path = TestUtils::get_temp_path("clip_slow_sound.webm");
	remove_file(path);
	Tone tone;
	WrittenClip written;
	const uint64_t start_usec = Time::get_singleton()->get_ticks_usec();
	REQUIRE(start_slow_clip(&written, path, mix_rate) == OK);
	const uint64_t started_usec = Time::get_singleton()->get_ticks_usec();
	add_pictures(0, 1);
	written.picture_started.wait();
	add_pictures(1, 6);
	CHECK(server->get_dropped_frame_count() == 2);

	// The writer hangs until more sound came than can wait: about 0.5 seconds of it are lost.
	REQUIRE(tone.wait_for_mixes(ClipRecorderServer::MAX_WAITING_SOUND_BLOCKS + 5 * DRIVER_STEP_MIXES));
	written.picture_allowed.post(5);
	for (int i = 0; i < 4; i++) {
		written.picture_started.wait();
	}
	tone.is_on.set();
	REQUIRE(tone.wait_for_mixes(4 * DRIVER_STEP_MIXES));
	server->stop_recording();
	ERR_PRINT_OFF; // The warning about the pictures that were left out.
	REQUIRE(wait_until_idle());
	ERR_PRINT_ON;

	CHECK(written.times_usec.size() == 5);
	check_sound_length(written);
	uint32_t first_loud = 0;
	while (first_loud < written.sound.size() && written.sound[first_loud].left == 0) {
		first_loud++;
	}
	REQUIRE(first_loud < written.sound.size());
	// The tone is in the clip at the time it was mixed.
	const double sound_usec = first_loud * 1000000.0 / mix_rate;
	const double max_shift_usec = ClipRecorderServer::MAX_SOUND_SHIFT_USEC + 20000;
	CHECK(sound_usec >= double(tone.start_usec.get() - started_usec) - max_shift_usec);
	CHECK(sound_usec <= double(tone.start_usec.get() - start_usec) + max_shift_usec);
	remove_file(path);
}

TEST_CASE("[ClipRecording][ClipRecorderServer] REQ-7: A clip lands in the folder of the screenshots, with the same placeholders") {
	REQUIRE(Engine::get_singleton()->has_singleton("ClipRecorderServer"));
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant old_folder = GLOBAL_GET("display/screenshots/folder");
	const Variant old_name = GLOBAL_GET("display/clips/file_name");
	const Variant old_project = GLOBAL_GET("application/config/name");
	const String folder = TestUtils::get_temp_path("clip_paths");
	settings->set_setting("display/screenshots/folder", folder);
	settings->set_setting("display/clips/file_name", "{project}: clip");
	settings->set_setting("application/config/name", "Game");

	const ClipRecorderServer *server = ClipRecorderServer::get_singleton();
	CHECK(server->make_recording_path(ClipRecordingOptions::FORMAT_WEBM) == folder.path_join("Game- clip.webm"));
	CHECK(server->make_recording_path(ClipRecordingOptions::FORMAT_GIF) == folder.path_join("Game- clip.gif"));
	ERR_PRINT_OFF;
	CHECK(server->make_recording_path(ClipRecordingOptions::FORMAT_MAX) == String());
	ERR_PRINT_ON;

	settings->set_setting("display/screenshots/folder", old_folder);
	settings->set_setting("display/clips/file_name", old_name);
	settings->set_setting("application/config/name", old_project);
}

TEST_CASE("[ClipRecording][ClipRecorderServer] REQ-8: Without an own path no file is overwritten") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant old_folder = GLOBAL_GET("display/screenshots/folder");
	const Variant old_name = GLOBAL_GET("display/clips/file_name");
	const String folder = TestUtils::get_temp_path("clip_names");
	DirAccess::make_dir_recursive_absolute(folder);
	settings->set_setting("display/screenshots/folder", folder);
	settings->set_setting("display/clips/file_name", "same");
	const String names[] = { "same.gif", "same (2).gif", "same (3).gif" };
	for (const String &name : names) {
		remove_file(folder.path_join(name));
	}

	for (const String &name : names) {
		const String path = ClipRecorderServer::get_singleton()->make_recording_path(ClipRecordingOptions::FORMAT_GIF);
		CHECK(path == folder.path_join(name));
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_8(0);
	}

	for (const String &name : names) {
		remove_file(folder.path_join(name));
	}
	settings->set_setting("display/screenshots/folder", old_folder);
	settings->set_setting("display/clips/file_name", old_name);
}

TEST_CASE("[ClipRecording][ClipRecorderServer] REQ-13: A slow writer leaves pictures out, the others keep their times") {
	ClipRecorderServer *server = ClipRecorderServer::get_singleton();
	const String path = TestUtils::get_temp_path("clip_slow/clip.gif");
	remove_file(path);
	WrittenClip written;
	SIGNAL_WATCH(server, "state_changed");
	SIGNAL_WATCH(server, "recording_saved");
	SIGNAL_WATCH(server, "recording_failed");

	REQUIRE(start_slow_clip(&written, path) == OK);
	CHECK(server->is_recording());
	add_pictures(0, 1);
	written.picture_started.wait(); // The writer is busy with the first one from now on.
	add_pictures(1, 6); // Four wait, two are left out.
	CHECK(server->get_dropped_frame_count() == 2);

	written.picture_allowed.post(2);
	written.picture_started.wait();
	written.picture_started.wait(); // Two are written, so there is room again.
	add_pictures(9, 1);
	CHECK(server->get_dropped_frame_count() == 2);

	server->stop_recording();
	CHECK(server->get_state() == ClipRecorderServer::STATE_SAVING);
	CHECK_FALSE(server->is_recording());
	add_pictures(10, 1); // Too late.
	written.picture_allowed.post(4);
	ERR_PRINT_OFF; // The warning about the pictures that were left out.
	REQUIRE(wait_until_idle());
	ERR_PRINT_ON;

	const int expected[] = { 0, 1, 2, 3, 4, 9 };
	REQUIRE(written.times_usec.size() == std_size(expected));
	for (uint32_t i = 0; i < written.times_usec.size(); i++) {
		CHECK(written.times_usec[i] == expected[i] * PICTURE_USEC);
	}
	CHECK(server->get_dropped_frame_count() == 2);
	CHECK(FileAccess::exists(path));
	CHECK_FALSE(FileAccess::exists(path + ".part"));
	const Array states = make_states({ ClipRecorderServer::STATE_RECORDING, ClipRecorderServer::STATE_SAVING, ClipRecorderServer::STATE_IDLE });
	SIGNAL_CHECK("state_changed", states);
	Array saved;
	saved.push_back(Array({ path }));
	SIGNAL_CHECK("recording_saved", saved);
	SIGNAL_CHECK_FALSE("recording_failed");

	SIGNAL_UNWATCH(server, "state_changed");
	SIGNAL_UNWATCH(server, "recording_saved");
	SIGNAL_UNWATCH(server, "recording_failed");
	remove_file(path);
}

TEST_CASE("[ClipRecording][ClipRecorderServer] REQ-17: A clip that cannot be written fails once and leaves no file") {
	ClipRecorderServer *server = ClipRecorderServer::get_singleton();
	const String path = TestUtils::get_temp_path("clip_failed.gif");
	remove_file(path);
	WrittenClip written;
	written.failing_picture = 1;
	written.picture_allowed.post(2);
	SIGNAL_WATCH(server, "recording_saved");
	SIGNAL_WATCH(server, "recording_failed");

	REQUIRE(start_slow_clip(&written, path) == OK);
	add_pictures(0, 2);
	ERR_PRINT_OFF;
	REQUIRE(wait_until_idle()); // Nobody called stop_recording().
	ERR_PRINT_ON;
	CHECK_FALSE(FileAccess::exists(path));
	CHECK_FALSE(FileAccess::exists(path + ".part"));
	Array failed;
	failed.push_back(Array({ path, ERR_FILE_CANT_WRITE }));
	SIGNAL_CHECK("recording_failed", failed);
	SIGNAL_CHECK_FALSE("recording_saved");

	SIGNAL_UNWATCH(server, "recording_saved");
	SIGNAL_UNWATCH(server, "recording_failed");

	// A file cannot be a folder, so this one does not even start.
	const String no_folder = TestUtils::get_temp_path("clip_no_folder");
	FileAccess::open(no_folder, FileAccess::WRITE)->store_8(0);
	WrittenClip never;
	ERR_PRINT_OFF;
	CHECK(start_slow_clip(&never, no_folder.path_join("clip.gif")) == ERR_FILE_CANT_WRITE);
	ERR_PRINT_ON;
	CHECK(server->get_state() == ClipRecorderServer::STATE_IDLE);
	remove_file(no_folder);
}

TEST_CASE("[ClipRecording][ClipRecorderServer] REQ-19: A wrong call gives an error and the running clip goes on") {
	ClipRecorderServer *server = ClipRecorderServer::get_singleton();
	server->stop_recording(); // Without a clip nothing happens.
	server->cancel_recording();
	CHECK(server->get_state() == ClipRecorderServer::STATE_IDLE);

	ERR_PRINT_OFF;
	CHECK(server->start_recording(nullptr, Ref<ClipRecordingOptions>(), "jump.mp4") == ERR_FILE_UNRECOGNIZED);
	CHECK(server->start_recording(nullptr, Ref<ClipRecordingOptions>(), "jump") == ERR_FILE_UNRECOGNIZED);
	CHECK(server->start_recording(nullptr, Ref<ClipRecordingOptions>(), "jump.gif") == ERR_UNAVAILABLE); // No picture here.
	ERR_PRINT_ON;
	CHECK(server->get_state() == ClipRecorderServer::STATE_IDLE);
	CHECK_FALSE(FileAccess::exists("jump.gif.part"));

	const String path = TestUtils::get_temp_path("clip_twice.gif");
	remove_file(path);
	WrittenClip written;
	written.picture_allowed.post(1);
	REQUIRE(start_slow_clip(&written, path) == OK);
	SIGNAL_WATCH(server, "recording_saved");
	SIGNAL_WATCH(server, "recording_failed");
	ERR_PRINT_OFF;
	CHECK(server->start_recording() == ERR_BUSY);
	ERR_PRINT_ON;
	CHECK(server->is_recording());

	server->cancel_recording();
	CHECK(server->get_state() == ClipRecorderServer::STATE_IDLE);
	CHECK_FALSE(FileAccess::exists(path));
	CHECK_FALSE(FileAccess::exists(path + ".part"));
	SIGNAL_CHECK_FALSE("recording_saved");
	SIGNAL_CHECK_FALSE("recording_failed");
	SIGNAL_UNWATCH(server, "recording_saved");
	SIGNAL_UNWATCH(server, "recording_failed");
}

TEST_CASE("[ClipRecording][ClipRecorderServer] REQ-24: The game can ask whether a format works") {
	const ClipRecorderServer *server = ClipRecorderServer::get_singleton();
	CHECK(server->is_format_supported(ClipRecordingOptions::FORMAT_GIF));
	// Only a build with the WebM writer has it.
	CHECK(server->is_format_supported(ClipRecordingOptions::FORMAT_WEBM) == ClipWriter::has_format(ClipWriter::FORMAT_WEBM));
	CHECK_FALSE(server->is_format_supported(ClipRecordingOptions::FORMAT_MAX));
	// As a script passes it.
	for (int value : { -1, 2, 99, 256 }) {
		CHECK_FALSE(bool(ClipRecorderServer::get_singleton()->call("is_format_supported", value)));
	}
}

} // namespace TestClipRecorderServer
