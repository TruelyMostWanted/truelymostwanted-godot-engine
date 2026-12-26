/**************************************************************************/
/*  clip_recorder_web.cpp                                                 */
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

#include "clip_recorder_web.h"

#include "core/io/dir_access.h"

#ifdef PROXY_TO_PTHREAD_ENABLED
#include "core/object/callable_mp.h"
#include "core/os/thread.h"
#endif

extern "C" {
extern int godot_js_clip_recorder_container_get();
extern int godot_js_clip_recorder_start(int p_clip_id, int p_frames_per_second, int p_bit_rate, int p_with_sound, int p_max_msec, void (*p_data_callback)(int p_clip_id, const uint8_t *p_data, int p_size), void (*p_end_callback)(int p_clip_id, int p_failed));
extern void godot_js_clip_recorder_stop();
extern void godot_js_clip_recorder_cancel();
}

ClipRecorderWeb *ClipRecorderWeb::singleton = nullptr;

ClipPlatformRecorder *ClipRecorderWeb::_create() {
	return memnew(ClipRecorderWeb);
}

// Runs before `main()`, so the server finds it when the engine creates that.
bool ClipRecorderWeb::is_registered = [] {
	ClipRecorderServer::create_platform_recorder = &ClipRecorderWeb::_create;
	return true;
}();

String ClipRecorderWeb::get_extension() const {
	switch (godot_js_clip_recorder_container_get()) {
		case 1:
			return "webm";
		case 2:
			return "mp4";
		default:
			return String();
	}
}

Error ClipRecorderWeb::start(const String &p_path, const ClipWriter::Settings &p_settings, int p_frames_per_second, double p_max_length) {
	ERR_FAIL_COND_V(file.is_valid(), ERR_BUSY);

	Error open_error = OK;
	// Not `WRITE`: in the editor that writes to a second temporary file.
	file = FileAccess::open(p_path + ClipWriter::PART_SUFFIX, FileAccess::WRITE_READ, &open_error);
	if (file.is_null()) {
		return open_error != OK ? open_error : ERR_FILE_CANT_OPEN;
	}
	path = p_path;
	clip_id++;
	is_ended = false;
	error = OK;

	// The same as in the WebM writer of the other platforms: 4000 kbit/s for 1280 x 720 at a quality of 0.75.
	const double quality = CLAMP(double(p_settings.quality), 0.01, 1.0) / 0.75;
	const double view_share = double(p_settings.size.width) * p_settings.size.height / (1280 * 720);
	const int bit_rate = int(CLAMP(4000000 * view_share * quality * quality, 50000.0, 1000000000.0));
	const int max_msec = int(MIN(p_max_length * 1000.0, double(INT32_MAX)));
	if (godot_js_clip_recorder_start(clip_id, p_frames_per_second, bit_rate, p_settings.mix_rate > 0, max_msec, &ClipRecorderWeb::_data_callback, &ClipRecorderWeb::_end_callback) != 0) {
		_remove_part();
		return ERR_UNAVAILABLE;
	}
	return OK;
}

void ClipRecorderWeb::_data_callback(int p_clip_id, const uint8_t *p_data, int p_size) {
	PackedByteArray data;
	data.resize(p_size);
	memcpy(data.ptrw(), p_data, p_size);
#ifdef PROXY_TO_PTHREAD_ENABLED
	if (!Thread::is_main_thread()) {
		callable_mp_static(ClipRecorderWeb::_add_data).call_deferred(p_clip_id, data);
		return;
	}
#endif
	_add_data(p_clip_id, data);
}

void ClipRecorderWeb::_add_data(int p_clip_id, const PackedByteArray &p_data) {
	if (!singleton || p_clip_id != singleton->clip_id || singleton->file.is_null() || singleton->error != OK) {
		return;
	}
	if (!singleton->file->store_buffer(p_data.ptr(), p_data.size())) {
		singleton->error = singleton->file->get_write_error(ERR_FILE_CANT_WRITE);
		if (singleton->error == OK) {
			singleton->error = ERR_FILE_CANT_WRITE;
		}
	}
}

void ClipRecorderWeb::_end_callback(int p_clip_id, int p_failed) {
#ifdef PROXY_TO_PTHREAD_ENABLED
	if (!Thread::is_main_thread()) {
		callable_mp_static(ClipRecorderWeb::_end).call_deferred(p_clip_id, p_failed != 0);
		return;
	}
#endif
	_end(p_clip_id, p_failed != 0);
}

void ClipRecorderWeb::_end(int p_clip_id, bool p_failed) {
	if (!singleton || p_clip_id != singleton->clip_id || singleton->file.is_null()) {
		return;
	}
	singleton->is_ended = true;
	if (p_failed && singleton->error == OK) {
		singleton->error = FAILED;
	}
}

void ClipRecorderWeb::_remove_part() {
	file.unref();
	DirAccess::remove_absolute(path + ClipWriter::PART_SUFFIX);
}

void ClipRecorderWeb::stop() {
	godot_js_clip_recorder_stop();
}

bool ClipRecorderWeb::is_done() const {
	return file.is_valid() && (is_ended || error != OK);
}

Error ClipRecorderWeb::finish() {
	ERR_FAIL_COND_V(file.is_null(), ERR_UNCONFIGURED);
	godot_js_clip_recorder_cancel(); // At the end of the game or after an error it still runs.

	if (error == OK && file->get_position() == 0) {
		error = ERR_INVALID_DATA; // The browser sent nothing.
	}
	if (error == OK) {
		// The last bytes may still be in memory. Writing nothing tells whether `flush()` worked.
		const uint8_t nothing = 0;
		file->flush();
		file->store_buffer(&nothing, 0);
		error = file->get_write_error(ERR_FILE_CANT_WRITE);
	}
	if (error == OK) {
		file.unref();
		Ref<DirAccess> dir = DirAccess::create_for_path(path);
		const Error replace_error = dir.is_valid() ? dir->replace_file(path + ClipWriter::PART_SUFFIX, path) : ERR_CANT_CREATE;
		if (replace_error == OK) {
			return OK;
		}
		error = FileAccess::get_replace_error(path, replace_error);
	}
	_remove_part();
	return error;
}

void ClipRecorderWeb::cancel() {
	if (file.is_valid()) {
		godot_js_clip_recorder_cancel();
		_remove_part();
	}
}

ClipRecorderWeb::ClipRecorderWeb() {
	singleton = this;
}

ClipRecorderWeb::~ClipRecorderWeb() {
	cancel();
	singleton = nullptr;
}
