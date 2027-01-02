/**************************************************************************/
/*  audio_file_reader_aiff.h                                              */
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

#include "scene/resources/audio/audio_stream_wav.h"

// Reads an AIFF or AIFF-C file without compression: samples, sustain loop and texts.
// The editing by the import options is done by AudioSampleConverter.
// Every size and position of the file is checked against its real length before it is used.
class AudioFileReaderAIFF {
public:
	// What the `COMM` chunk says about the samples.
	struct Format {
		int channels = 0;
		int64_t frames = 0;
		int mix_rate = 0;
		int sample_bytes = 0; // The size of one sample in the file.
		bool is_little_endian = false;
		bool is_unsigned = false;
		bool is_float = false;

		// The frames that are really there, in an `SSND` chunk with `p_size` bytes inside the file.
		// `p_offset` is the first field of the chunk.
		int64_t count_frames(int64_t p_size, uint32_t p_offset) const;
	};

	// The samples of an `SSND` chunk start behind its two fields, offset and block size.
	static constexpr int64_t SSND_FIELDS_SIZE = 8;

	// Files that start like an AIFF file. The rest may still be wrong.
	static bool is_aiff(const Vector<uint8_t> &p_file_data);
	static bool is_aiff_extension(const String &p_path);

	// Reads a `COMM` chunk. Returns why its sound cannot be read, or an empty text.
	static String read_format(const uint8_t *p_data, int64_t p_size, bool p_is_aifc, Format &r_format);

	// Prints one message with `p_path` and returns null when the file cannot be read.
	static Ref<AudioStreamWAV> load_from_buffer(const Vector<uint8_t> &p_stream_data, const Dictionary &p_options, const String &p_path = String());
};
