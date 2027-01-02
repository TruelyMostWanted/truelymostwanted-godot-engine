/**************************************************************************/
/*  test_audio_stream_aiff.cpp                                            */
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

TEST_FORCE_LINK(test_audio_stream_aiff)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "editor/import/resource_importer_wav.h"
#endif // TOOLS_ENABLED

namespace TestAudioStreamAIFF {

using Bytes = Vector<uint8_t>;

static void _add_text(Bytes &r_bytes, const char *p_text) {
	for (const char *c = p_text; *c; c++) {
		r_bytes.push_back(uint8_t(*c));
	}
}

static void _add_number(Bytes &r_bytes, uint64_t p_value, int p_size, bool p_little_endian = false) {
	for (int i = 0; i < p_size; i++) {
		r_bytes.push_back(uint8_t(p_value >> (8 * (p_little_endian ? i : p_size - 1 - i))));
	}
}

static void _add_chunk(Bytes &r_bytes, const char *p_id, const Bytes &p_data, bool p_little_endian = false) {
	_add_text(r_bytes, p_id);
	_add_number(r_bytes, p_data.size(), 4, p_little_endian);
	r_bytes.append_array(p_data);
	if (p_data.size() & 1) {
		r_bytes.push_back(0);
	}
}

static Bytes _text(const char *p_text) {
	Bytes bytes;
	_add_text(bytes, p_text);
	return bytes;
}

struct Kind {
	const char *type; // Empty: AIFF, else the kind of AIFF-C.
	int bits;
	bool is_float = false;
	bool is_little_endian = false;
	bool is_unsigned = false;
};

constexpr int FRAMES = 101; // Odd, so mono files of 8 and 24 bits need a padding byte.

static uint64_t _sample(int p_index, const Kind &p_kind) {
	const int32_t value = int32_t(uint32_t(p_index + 1) * 2654435761u); // Spread over the whole range.
	if (p_kind.is_float) {
		const double number = value / 2147483648.0;
		const float number_32 = float(number);
		uint64_t bits_64 = 0;
		uint32_t bits_32 = 0;
		memcpy(&bits_64, &number, sizeof(number));
		memcpy(&bits_32, &number_32, sizeof(number_32));
		return p_kind.bits == 64 ? bits_64 : bits_32;
	}
	return uint32_t(value) >> (32 - p_kind.bits);
}

static Bytes _samples(const Kind &p_kind, int p_channels, bool p_little_endian, bool p_unsigned) {
	Bytes bytes;
	for (int i = 0; i < FRAMES * p_channels; i++) {
		_add_number(bytes, _sample(i, p_kind) ^ (p_unsigned ? 0x80 : 0), p_kind.bits / 8, p_little_endian);
	}
	return bytes;
}

static Bytes _make_wav(const Kind &p_kind, int p_channels) {
	Bytes format;
	_add_number(format, p_kind.is_float ? 3 : 1, 2, true);
	_add_number(format, p_channels, 2, true);
	_add_number(format, 44100, 4, true);
	_add_number(format, 44100 * p_channels * p_kind.bits / 8, 4, true);
	_add_number(format, p_channels * p_kind.bits / 8, 2, true);
	_add_number(format, p_kind.bits, 2, true);
	Bytes content = _text("WAVE");
	_add_chunk(content, "fmt ", format, true);
	_add_chunk(content, "data", _samples(p_kind, p_channels, true, p_kind.bits == 8), true);
	Bytes file;
	_add_chunk(file, "RIFF", content, true);
	return file;
}

static Bytes _make_common(const Kind &p_kind, int p_channels) {
	Bytes common;
	_add_number(common, p_channels, 2);
	_add_number(common, FRAMES, 4);
	_add_number(common, p_kind.bits, 2);
	_add_number(common, 16383 + 15, 2); // 44100 as an 80-bit float.
	_add_number(common, uint64_t(44100) << 48, 8);
	if (*p_kind.type) {
		_add_text(common, p_kind.type);
		_add_number(common, 0, 2); // An empty name.
	}
	return common;
}

// `p_extra` holds whole chunks. They stand in front, so the samples are the end of the file.
static Bytes _make_aiff(const Kind &p_kind, int p_channels, const Bytes &p_extra = Bytes()) {
	Bytes sound;
	_add_number(sound, 4, 4); // Offset: 4 bytes to skip.
	_add_number(sound, 0, 4);
	_add_number(sound, 0x7f7f7f7f, 4);
	sound.append_array(_samples(p_kind, p_channels, p_kind.is_little_endian, p_kind.is_unsigned));
	Bytes content = _text(*p_kind.type ? "AIFC" : "AIFF");
	content.append_array(p_extra);
	_add_chunk(content, "COMM", _make_common(p_kind, p_channels));
	_add_chunk(content, "SSND", sound);
	Bytes file;
	_add_chunk(file, "FORM", content);
	return file;
}

// Two marks with the ids 1 and 2, the first with an odd and the second with an even name.
static Bytes _make_loop(int p_play_mode, uint32_t p_begin, uint32_t p_end, int p_end_id = 2) {
	Bytes marks;
	_add_number(marks, 2, 2);
	_add_number(marks, 1, 2);
	_add_number(marks, p_begin, 4);
	_add_number(marks, 3, 1);
	_add_text(marks, "beg");
	_add_number(marks, 2, 2);
	_add_number(marks, p_end, 4);
	_add_number(marks, 4, 1);
	_add_text(marks, "end");
	_add_number(marks, 0, 2);
	Bytes instrument;
	_add_number(instrument, 0, 8);
	_add_number(instrument, p_play_mode, 2);
	_add_number(instrument, 1, 2);
	_add_number(instrument, p_end_id, 2);
	_add_number(instrument, 0, 6); // No release loop.
	Bytes chunks;
	_add_chunk(chunks, "INST", instrument);
	_add_chunk(chunks, "MARK", marks);
	return chunks;
}

// Counts the messages and keeps the last one, without printing them.
struct Messages {
	ErrorHandlerList handler;
	int count = 0;
	String last;

	static void _add(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		Messages *self = static_cast<Messages *>(p_self);
		self->count++;
		self->last = String::utf8(p_message && *p_message ? p_message : p_error);
	}

	Messages() {
		handler.errfunc = _add;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~Messages() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static String _write(const String &p_name, const Bytes &p_bytes) {
	const String dir = TestUtils::get_temp_path("audio_stream_aiff");
	DirAccess::make_dir_recursive_absolute(dir);
	const String path = dir.path_join(p_name);
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer(p_bytes);
	return path;
}

constexpr Kind PCM_16 = { "", 16 };

TEST_CASE("[Audio][AudioStreamAIFF] The same sound as WAV gives the same samples") {
	const Kind kinds[] = {
		{ "", 8 }, { "", 16 }, { "", 24 }, { "", 32 },
		{ "NONE", 16 }, { "twos", 16 }, { "sowt", 16, false, true }, { "sowt", 24, false, true },
		{ "raw ", 8, false, false, true }, { "in24", 24 }, { "in32", 32 }, { "fl32", 32, true }, { "FL64", 64, true }
	};
	for (const Kind &kind : kinds) {
		for (int channels = 1; channels <= 2; channels++) {
			INFO(kind.type, " ", kind.bits, " ", channels);
			const Ref<AudioStreamWAV> wav = AudioStreamWAV::load_from_buffer(_make_wav(kind, channels), Dictionary());
			const Ref<AudioStreamWAV> aiff = AudioStreamWAV::load_from_buffer(_make_aiff(kind, channels), Dictionary());
			REQUIRE(wav.is_valid());
			REQUIRE(aiff.is_valid());
			CHECK(aiff->get_data() == wav->get_data());
			CHECK(aiff->get_format() == wav->get_format());
			CHECK(aiff->get_mix_rate() == 44100);
			CHECK(aiff->is_stereo() == (channels == 2));
			CHECK(aiff->get_loop_mode() == AudioStreamWAV::LOOP_DISABLED);
		}
	}
}

TEST_CASE("[Audio][AudioStreamAIFF] The loop goes from mark to mark") {
	struct Loop {
		Bytes chunks;
		AudioStreamWAV::LoopMode mode;
		int warnings;
	};
	const Loop loops[] = {
		{ _make_loop(1, 10, 90), AudioStreamWAV::LOOP_FORWARD, 0 },
		{ _make_loop(2, 10, FRAMES), AudioStreamWAV::LOOP_PINGPONG, 0 },
		{ _make_loop(0, 10, 90), AudioStreamWAV::LOOP_DISABLED, 0 },
		{ _make_loop(1, 0, 1), AudioStreamWAV::LOOP_DISABLED, 0 }, // A single sample is no loop.
		{ _make_loop(1, 90, 10), AudioStreamWAV::LOOP_DISABLED, 1 },
		{ _make_loop(1, 10, 0xffffffff), AudioStreamWAV::LOOP_DISABLED, 1 },
		{ _make_loop(1, 10, 90, 7), AudioStreamWAV::LOOP_DISABLED, 1 }, // No such mark.
	};
	for (const Loop &loop : loops) {
		const Bytes file = _make_aiff(PCM_16, 2, loop.chunks);
		Messages messages;
		const Ref<AudioStreamWAV> stream = AudioStreamWAV::load_from_buffer(file, Dictionary());
		REQUIRE(stream.is_valid());
		CHECK(stream->get_loop_mode() == loop.mode);
		CHECK(messages.count == loop.warnings);
		if (loop.mode != AudioStreamWAV::LOOP_DISABLED) {
			CHECK(stream->get_loop_begin() == 10);
			CHECK(stream->get_loop_end() == (loop.mode == AudioStreamWAV::LOOP_FORWARD ? 90 : FRAMES));
		}

		Dictionary options;
		options["edit/loop_mode"] = 1; // Disabled.
		CHECK(AudioStreamWAV::load_from_buffer(file, options)->get_loop_mode() == AudioStreamWAV::LOOP_DISABLED);
		CHECK(messages.count == loop.warnings);
	}
}

TEST_CASE("[Audio][AudioStreamAIFF] Wrong files give one message with path and reason") {
	struct Wrong {
		Bytes file;
		const char *reason;
	};
	Bytes no_rate = _make_aiff(PCM_16, 1);
	for (int i = 0; i < 10; i++) {
		no_rate.write[12 + 8 + 8 + i] = 0xff;
	}
	const Wrong wrongs[] = {
		{ _text("This is no sound."), "no AIFF" },
		{ _make_aiff(PCM_16, 1).slice(0, 56), "no samples" },
		{ _make_aiff({ "ima4", 16 }, 1), "ima4" },
		{ _make_wav(PCM_16, 1), "WAV" },
		{ _make_aiff(PCM_16, 6), "6 channels" },
		{ no_rate, "sample rate" },
	};
	for (const Wrong &wrong : wrongs) {
		INFO(wrong.reason);
		const String path = _write("wrong.aiff", wrong.file);
		const bool is_wav = String(wrong.reason) == "WAV";
		{
			Messages messages;
			const Ref<AudioStreamWAV> stream = AudioStreamWAV::load_from_file(path, Dictionary());
			CHECK(stream.is_valid() == is_wav); // Here the content counts.
			CHECK(messages.count == (is_wav ? 0 : 1));
			if (!is_wav) {
				CHECK(messages.last.contains(path));
				CHECK(messages.last.contains(wrong.reason));
			}
		}
		Messages messages;
		CHECK(ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE).is_null());
		CHECK(messages.count >= 1);
		DirAccess::remove_absolute(path);
	}

	// load_info() does not take it for MP3.
	{
		const String path = _write("wrong.aiff", _text("This is no sound."));
		Messages messages;
		CHECK(AudioStream::load_info(path).is_null());
		CHECK(messages.count == 1);
		CHECK(messages.last.contains(path));
		CHECK(messages.last.contains("no AIFF"));
		DirAccess::remove_absolute(path);
	}

	// AIFF in a WAV file is refused by load() too.
	{
		const String path = _write("wrong.wav", _make_aiff(PCM_16, 1));
		Messages messages;
		CHECK(ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE).is_null());
		DirAccess::remove_absolute(path);
	}

	// Cut off anywhere: no crash. In the samples it plays up to there.
	const Bytes whole = _make_aiff(PCM_16, 2, _make_loop(1, 10, 90));
	const int samples_start = whole.size() - FRAMES * 4;
	const Bytes samples = AudioStreamWAV::load_from_buffer(whole, Dictionary())->get_data();
	for (int size = 4; size < whole.size(); size++) {
		Messages messages;
		const Ref<AudioStreamWAV> stream = AudioStreamWAV::load_from_buffer(whole.slice(0, size), Dictionary());
		const int frames = MAX(0, size - samples_start) / 4;
		CHECK(messages.count == 1);
		CHECK(stream.is_valid() == (frames > 0));
		if (stream.is_valid()) {
			CHECK(stream->get_data() == samples.slice(0, frames * 4));
		}
	}
}

TEST_CASE("[Audio][AudioStreamAIFF] Texts, load() and load_info()") {
	Bytes texts;
	_add_chunk(texts, "NAME", _text("Theme"));
	_add_chunk(texts, "AUTH", _text("Somebody"));
	_add_chunk(texts, "(c) ", _text("2027"));
	_add_chunk(texts, "ANNO", _text("One"));
	_add_chunk(texts, "ANNO", _text("Two"));
	Bytes id3 = _text("ID3");
	_add_number(id3, 0x030000, 3);
	_add_number(id3, 10 + 6, 4); // Below 128, so the 7-bit size is the same.
	_add_text(id3, "TIT2");
	_add_number(id3, 6, 4);
	_add_number(id3, 0, 3); // Flags and the encoding Latin-1.
	_add_text(id3, "Other");
	_add_chunk(texts, "ID3 ", id3);

	for (const char *name : { "theme.aif", "theme.aiff", "theme.AIFC" }) {
		const String path = _write(name, _make_aiff(PCM_16, 2, texts));
		CHECK(ResourceLoader::get_resource_type(path) == "AudioStreamWAV");
		const Ref<AudioStreamWAV> stream = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(stream.is_valid());
		const Ref<AudioStream> info = AudioStream::load_info(path);
		REQUIRE(info.is_valid());
		CHECK(info->get_length() == doctest::Approx(stream->get_length()));
		CHECK(info->get_sample_rate() == 44100);
		CHECK(info->get_channel_count() == 2);
		for (const Ref<AudioStream> &track : { Ref<AudioStream>(stream), info }) {
			CHECK(track->get_title() == "Other"); // The ID3 tag wins in the fields.
			CHECK(track->get_artist() == "Somebody");
			CHECK(track->get_copyright() == "2027");
			CHECK(track->get_comment() == "One\nTwo");
		}

		// The texts of the file are kept in a WAV file.
		const String wav_path = path.get_basename() + ".wav";
		REQUIRE(stream->save_to_wav(wav_path) == OK);
		const Dictionary tags = AudioStreamWAV::load_from_file(wav_path, Dictionary())->get_tags();
		CHECK(tags.get("title", String()) == Variant("Theme"));
		CHECK(tags.get("artist", String()) == Variant("Somebody"));
		DirAccess::remove_absolute(wav_path);
		DirAccess::remove_absolute(path);
	}

	// Very many comments: the rest is left out.
	Bytes comments;
	for (int i = 0; i < 50000; i++) {
		_add_chunk(comments, "ANNO", _text("ab"));
	}
	const String path = _write("comments.aiff", _make_aiff(PCM_16, 1, comments));
	const Ref<AudioStreamWAV> stream = AudioStreamWAV::load_from_file(path, Dictionary());
	const Ref<AudioStream> info = AudioStream::load_info(path);
	REQUIRE(stream.is_valid());
	REQUIRE(info.is_valid());
	CHECK(stream->get_comment().begins_with("ab\nab\nab"));
	CHECK(stream->get_comment().length() >= 65536);
	CHECK(stream->get_comment().length() < 65536 + 3);
	CHECK(info->get_comment() == stream->get_comment());
	DirAccess::remove_absolute(path);
}

#ifdef TOOLS_ENABLED
TEST_CASE("[Audio][AudioStreamAIFF] The WAV importer knows only wav") {
	Ref<ResourceImporterWAV> importer;
	importer.instantiate();
	List<String> extensions;
	importer->get_recognized_extensions(&extensions);
	REQUIRE(extensions.size() == 1);
	CHECK(extensions.front()->get() == "wav");
}
#endif // TOOLS_ENABLED

} // namespace TestAudioStreamAIFF
