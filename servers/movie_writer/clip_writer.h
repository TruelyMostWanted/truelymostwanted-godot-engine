/**************************************************************************/
/*  clip_writer.h                                                         */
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

#include "core/io/file_access.h"
#include "core/io/image.h"
#include "servers/audio/audio_frame.h"

// One picture of a clip. The time is in microseconds since the start of the clip.
struct ClipPicture {
	Ref<Image> image;
	uint64_t time_usec = 0;
};

// Writes one clip to a file, picture by picture. Used by the clip recorder and by Movie Maker, internal.
//
// - One object writes one file: `open()`, then pictures and sound, then `close()` or `cancel()`.
// - The data goes to `<path>.part`. Only `close()` replaces the file at `path`; an error or a cancel removes the part.
// - It never reads the clock: every picture brings its time.
// - A file error is returned, not printed: the caller reports it. After the first one every call returns that error.
// - No locks inside. Any thread may use a writer, but only one at a time.
class ClipWriter {
public:
	// The same values as `ClipRecordingOptions::Format`.
	enum Format {
		FORMAT_WEBM,
		FORMAT_GIF,
		FORMAT_MAX,
	};

	struct Settings {
		Size2i size; // Every picture has this size.
		float quality = 0.75f; // 0.01 to 1. A GIF ignores it.
		int mix_rate = 0; // Sound frames per second, 0 without sound. A GIF ignores it.
		bool realtime = true; // `false`: the game waits, so the writer may take longer for a better picture.
	};

	typedef ClipWriter *(*CreateFunc)();

	static constexpr const char *PART_SUFFIX = ".part";

private:
	enum State {
		STATE_NEW,
		STATE_OPEN,
		STATE_ENDED,
	};

	struct FormatInfo {
		const char *extension = nullptr;
		CreateFunc create = nullptr;
	};

	static FormatInfo formats[FORMAT_MAX];

	Settings settings;
	String path;
	Ref<FileAccess> file;
	uint64_t last_time_usec = 0;
	uint32_t picture_count = 0;
	State state = STATE_NEW;
	Error error = OK;

	void _remove_part();
	Error _check(Error p_error);

protected:
	const Settings &get_settings() const { return settings; }
	const Ref<FileAccess> &get_file() const { return file; }
	Error store_data(const uint8_t *p_data, uint64_t p_size);

	// Any error of these ends the clip and removes the part. The arguments are checked already.
	virtual Error write_begin() = 0;
	virtual Error write_picture(const ClipPicture &p_picture) = 0;
	virtual Error write_audio(const AudioFrame *p_frames, int p_frame_count) { return OK; }
	virtual Error write_end(uint64_t p_end_usec) = 0;

public:
	// The list of formats. Fill it while the engine registers its types, from then on every thread may read it.
	static void add_format(Format p_format, const char *p_extension, CreateFunc p_create);
	static bool has_format(Format p_format);
	static String get_format_extension(Format p_format); // Without a dot, empty if the format is missing.
	static Format find_format_for_file(const String &p_path); // `FORMAT_MAX` if no writer has this ending.
	static ClipWriter *create(Format p_format); // Free it with `memdelete()`. `nullptr` if the format is missing.

	Error open(const String &p_path, const Settings &p_settings);
	Error add_picture(const ClipPicture &p_picture);
	Error add_audio(const AudioFrame *p_frames, int p_frame_count);
	Error close(uint64_t p_end_usec); // The last picture is shown until this time.
	void cancel();

	bool is_open() const { return state == STATE_OPEN; }

	ClipWriter() {}
	ClipWriter(const ClipWriter &) = delete;
	ClipWriter &operator=(const ClipWriter &) = delete;
	virtual ~ClipWriter();
};
