/**************************************************************************/
/*  audio_file_reader_aiff.cpp                                            */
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

#include "audio_file_reader_aiff.h"

#include "scene/resources/audio/audio_sample_converter.h"
#include "scene/resources/audio/audio_stream_tags.h"

// See https://www.mmsp.ece.mcgill.ca/Documents/AudioFormats/AIFF/AIFF.html

static uint64_t _aiff_be(const uint8_t *p_data, int p_bytes) {
	uint64_t value = 0;
	for (int i = 0; i < p_bytes; i++) {
		value = (value << 8) | p_data[i];
	}
	return value;
}

static bool _aiff_is_id(const uint8_t *p_data, const char *p_id) {
	return memcmp(p_data, p_id, 4) == 0;
}

// The 80-bit float of the sample rate. Returns 0 for a rate that is no number from 1 to INT32_MAX.
static int _aiff_read_rate(const uint8_t *p_data) {
	const int exponent = int(_aiff_be(p_data, 2)) - 16383; // A negative number has the top bit set, so it is too large here.
	if (exponent < 0 || exponent > 30) {
		return 0;
	}
	const uint64_t mantissa = _aiff_be(p_data + 2, 8);
	const uint64_t rate = (mantissa >> (63 - exponent)) + ((mantissa >> (62 - exponent)) & 1); // Rounded.
	return rate > uint64_t(INT32_MAX) ? 0 : int(rate);
}

// The position of a mark in a `MARK` chunk, or -1.
static int64_t _aiff_find_mark(const uint8_t *p_data, int64_t p_size, uint64_t p_id) {
	int64_t pos = 2; // Behind the number of marks, which the size of the chunk limits anyway.
	while (pos + 7 <= p_size) {
		if (_aiff_be(p_data + pos, 2) == p_id) {
			return int64_t(_aiff_be(p_data + pos + 2, 4));
		}
		const int64_t name_size = 1 + int64_t(p_data[pos + 6]);
		pos += 6 + name_size + (name_size & 1);
	}
	return -1;
}

// Takes over the sustain loop. Returns false when its marks do not fit. No loop is no mistake.
static bool _aiff_read_loop(const uint8_t *p_inst, int64_t p_inst_size, const uint8_t *p_marks, int64_t p_marks_size, AudioSampleConverter &r_converter) {
	if (p_inst_size < 14) {
		return p_inst_size == 0;
	}
	const uint64_t play_mode = _aiff_be(p_inst + 8, 2);
	if (play_mode == 0) {
		return true;
	}
	// A mark lies between two samples. The player goes from `loop_end` to the sample behind `loop_begin`, so both stay as they are.
	const int64_t begin = _aiff_find_mark(p_marks, p_marks_size, _aiff_be(p_inst + 10, 2));
	const int64_t end = _aiff_find_mark(p_marks, p_marks_size, _aiff_be(p_inst + 12, 2));
	if (play_mode > 2 || begin < 0 || begin >= end || end > r_converter.frames) {
		return false;
	}
	if (end - begin == 1) {
		return true; // Some short sounds have it. It would hang on one sample for good.
	}
	r_converter.loop_mode = play_mode == 1 ? AudioStreamWAV::LOOP_FORWARD : AudioStreamWAV::LOOP_PINGPONG;
	r_converter.loop_begin = begin;
	r_converter.loop_end = end;
	return true;
}

static void _aiff_read_samples(const uint8_t *p_source, int64_t p_count, const AudioFileReaderAIFF::Format &p_format, float *r_samples) {
	const int bytes = p_format.sample_bytes;
	for (int64_t i = 0; i < p_count; i++) {
		const uint8_t *sample = p_source + i * bytes;
		uint64_t value = 0;
		for (int b = 0; b < bytes; b++) {
			value = (value << 8) | sample[p_format.is_little_endian ? bytes - 1 - b : b];
		}
		if (p_format.is_float) {
			if (bytes == 8) {
				double number;
				memcpy(&number, &value, sizeof(number));
				r_samples[i] = number;
			} else {
				const uint32_t value_32 = uint32_t(value);
				memcpy(&r_samples[i], &value_32, sizeof(float));
			}
			continue;
		}
		uint32_t aligned = uint32_t(value) << (32 - bytes * 8);
		if (p_format.is_unsigned) {
			aligned ^= 0x80000000u;
		}
		// Cut to 16 bits like in AudioFileReaderWAV, so both give the same samples.
		r_samples[i] = bytes == 1 ? (int32_t(aligned) >> 24) / 128.f : (int32_t(aligned) >> 16) / 32768.f;
	}
}

int64_t AudioFileReaderAIFF::Format::count_frames(int64_t p_size, uint32_t p_offset) const {
	const int64_t samples_size = p_size - SSND_FIELDS_SIZE - int64_t(p_offset);
	return samples_size <= 0 ? 0 : MIN(frames, samples_size / (channels * sample_bytes));
}

bool AudioFileReaderAIFF::is_aiff(const Vector<uint8_t> &p_file_data) {
	return p_file_data.size() >= 4 && _aiff_is_id(p_file_data.ptr(), "FORM");
}

bool AudioFileReaderAIFF::is_aiff_extension(const String &p_path) {
	const String extension = p_path.get_extension().to_lower();
	return extension == "aif" || extension == "aiff" || extension == "aifc";
}

String AudioFileReaderAIFF::read_format(const uint8_t *p_data, int64_t p_size, bool p_is_aifc, Format &r_format) {
	if (p_size < (p_is_aifc ? 22 : 18)) {
		return "its chunk COMM is cut off";
	}
	r_format = Format();
	r_format.channels = int(_aiff_be(p_data, 2));
	r_format.frames = int64_t(_aiff_be(p_data + 2, 4));
	const int bits = int(_aiff_be(p_data + 6, 2));
	r_format.mix_rate = _aiff_read_rate(p_data + 8);
	r_format.sample_bytes = (bits + 7) / 8; // 12 bits lie in 2 bytes, with zeros behind them.

	if (p_is_aifc) {
		const uint8_t *type = p_data + 18;
		if (_aiff_is_id(type, "sowt")) {
			r_format.is_little_endian = true;
		} else if (_aiff_is_id(type, "raw ") && bits <= 8) {
			r_format.is_unsigned = true;
		} else if (_aiff_is_id(type, "in24")) {
			r_format.sample_bytes = 3;
		} else if (_aiff_is_id(type, "in32")) {
			r_format.sample_bytes = 4;
		} else if (_aiff_is_id(type, "fl32") || _aiff_is_id(type, "FL32")) {
			r_format.sample_bytes = 4;
			r_format.is_float = true;
		} else if (_aiff_is_id(type, "fl64") || _aiff_is_id(type, "FL64")) {
			r_format.sample_bytes = 8;
			r_format.is_float = true;
		} else if (!_aiff_is_id(type, "NONE") && !_aiff_is_id(type, "twos")) {
			String name;
			for (int i = 0; i < 4; i++) {
				name += type[i] >= 32 && type[i] < 127 ? char32_t(type[i]) : U'?';
			}
			return vformat("AIFF-C of the kind \"%s\" is not supported, save it without compression", name);
		}
	}

	if (r_format.channels < 1 || r_format.channels > 2) {
		return vformat("it has %d channels, only 1 or 2 are supported", r_format.channels);
	}
	if (r_format.sample_bytes < 1 || (r_format.sample_bytes > 4 && !r_format.is_float)) {
		return vformat("it has %d bits per sample, only 1 to 32 are supported", bits);
	}
	if (r_format.mix_rate == 0) {
		return "its sample rate is not valid";
	}
	return String();
}

// Fills the converter and the tags. Returns why the file cannot be read, or an empty text.
// What is wrong but does not stop the reading is added to `r_warnings`.
static String _aiff_read_file(const uint8_t *p_data, int64_t p_size, bool p_read_loop, AudioSampleConverter &r_converter, Dictionary &r_tags, Vector<String> &r_warnings) {
	if (p_size >= 4 && _aiff_is_id(p_data, "RIFF")) {
		return "it holds WAV, not AIFF, so it needs the ending .wav";
	}
	if (p_size < 12 || !_aiff_is_id(p_data, "FORM") || (!_aiff_is_id(p_data + 8, "AIFF") && !_aiff_is_id(p_data + 8, "AIFC"))) {
		return "it is no AIFF file";
	}
	const bool is_aifc = _aiff_is_id(p_data + 8, "AIFC");

	struct Chunk {
		const uint8_t *data = nullptr;
		int64_t size = 0; // Never behind the end of the file.
	};
	Chunk common, samples, marks, instrument;

	// The chunks come in any order, the first of a kind counts.
	for (int64_t pos = 12; pos + 8 <= p_size;) {
		const uint8_t *id = p_data + pos;
		Chunk chunk;
		chunk.data = id + 8;
		chunk.size = MIN(int64_t(_aiff_be(id + 4, 4)), p_size - pos - 8);
		if (_aiff_is_id(id, "COMM") && !common.data) {
			common = chunk;
		} else if (_aiff_is_id(id, "SSND") && !samples.data) {
			samples = chunk;
		} else if (_aiff_is_id(id, "MARK") && !marks.data) {
			marks = chunk;
		} else if (_aiff_is_id(id, "INST") && !instrument.data) {
			instrument = chunk;
		} else {
			AudioStreamTags::add_aiff_text(r_tags, id, chunk.data, chunk.size);
		}
		pos += 8 + chunk.size + (chunk.size & 1);
	}

	if (!common.data) {
		return "its chunk COMM is missing";
	}
	AudioFileReaderAIFF::Format format;
	const String reason = AudioFileReaderAIFF::read_format(common.data, common.size, is_aifc, format);
	if (!reason.is_empty()) {
		return reason;
	}
	const uint32_t offset = samples.size >= AudioFileReaderAIFF::SSND_FIELDS_SIZE ? uint32_t(_aiff_be(samples.data, 4)) : 0;
	const int64_t frames = format.count_frames(samples.size, offset);
	if (frames == 0) {
		return "it holds no samples";
	}
	if (frames < format.frames) {
		r_warnings.push_back(vformat("it is cut off and plays only %d of %d samples", frames, format.frames));
	}

	if (r_converter.data.resize(frames * format.channels) != OK) {
		return "there is not enough memory";
	}
	_aiff_read_samples(samples.data + AudioFileReaderAIFF::SSND_FIELDS_SIZE + offset, frames * format.channels, format, r_converter.data.ptrw());
	r_converter.frames = frames;
	r_converter.format_bits = format.sample_bytes * 8;
	r_converter.format_channels = format.channels;
	r_converter.format_freq = format.mix_rate;
	if (p_read_loop && !_aiff_read_loop(instrument.data, instrument.size, marks.data, marks.size, r_converter)) {
		r_warnings.push_back("its loop marks do not fit, so it plays without a loop");
	}
	return String();
}

Ref<AudioStreamWAV> AudioFileReaderAIFF::load_from_buffer(const Vector<uint8_t> &p_stream_data, const Dictionary &p_options, const String &p_path) {
	const String name = p_path.is_empty() ? String("AIFF data") : vformat("AIFF file \"%s\"", p_path);

	AudioSampleConverter converter;
	Dictionary tags;
	Vector<String> warnings;
	const int import_loop_mode = p_options.get("edit/loop_mode", 0);
	const String reason = _aiff_read_file(p_stream_data.ptr(), p_stream_data.size(), import_loop_mode == 0, converter, tags, warnings);
	ERR_FAIL_COND_V_MSG(!reason.is_empty(), Ref<AudioStreamWAV>(), vformat("Cannot read the %s: %s.", name, reason));
	if (!warnings.is_empty()) {
		WARN_PRINT(vformat("The %s is damaged: %s.", name, String("; ").join(warnings)));
	}

	Ref<AudioStreamWAV> stream = converter.create_stream(p_options);
	if (stream.is_null()) {
		return stream;
	}
	if (!tags.is_empty()) {
		stream->set_tags(tags);
	}
	AudioStreamTags::read_file_tags(stream.ptr(), p_stream_data);
	return stream;
}
