/**************************************************************************/
/*  test_clip_writer_webm.h                                               */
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

#include "servers/movie_writer/clip_writer.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

// The players of the engine cannot open a clip in a build without VP8.
#if defined(WEBM_ENCODER_ENABLED) && !defined(LIBSIMPLEWEBM_DISABLE_VP8)
#define TEST_WEBM_CLIPS
#endif

#ifdef TEST_WEBM_CLIPS

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/marshalls.h"
#include "core/io/resource_loader.h"
#include "scene/resources/texture.h"
#include "scene/resources/video_stream.h"

#include "modules/webm/clip_writer_webm.h"

#include <thirdparty/libopus/opus/opus.h>

// Without this, the headers define one static function per setting. MSVC warns about each unused one (C4505).
#ifndef VPX_DISABLE_CTRL_TYPECHECKS
#define VPX_DISABLE_CTRL_TYPECHECKS 1
#endif
#include <thirdparty/libvpx/vpx/vp8dx.h>
#include <thirdparty/libvpx/vpx/vpx_decoder.h>

#endif // TEST_WEBM_CLIPS

namespace TestClipWriterWebM {

TEST_CASE("[ClipRecording][ClipWriterWebM] REQ-24: the list of writers tells whether this build writes WebM") {
#ifdef WEBM_ENCODER_ENABLED
	CHECK(ClipWriter::has_format(ClipWriter::FORMAT_WEBM));
	ClipWriter *writer = ClipWriter::create(ClipWriter::FORMAT_WEBM);
	REQUIRE(writer != nullptr);
	CHECK_FALSE(writer->is_open());
	memdelete(writer);
#else
	CHECK_FALSE(ClipWriter::has_format(ClipWriter::FORMAT_WEBM));
	CHECK(ClipWriter::create(ClipWriter::FORMAT_WEBM) == nullptr);
#endif
	CHECK_MESSAGE(ClipWriter::has_format(ClipWriter::FORMAT_GIF), "The GIF does not need the WebM module.");
}

#ifdef TEST_WEBM_CLIPS

struct WebMPacket {
	int64_t time = 0; // In ms.
	int64_t length = 0; // Only if the file has it.
	bool key = false;
	Vector<uint8_t> data;
};

struct WebMTrack {
	int number = 0;
	String codec;
	Size2i size;
	double rate = 0.0;
	int channels = 0;
	Vector<uint8_t> header;
	LocalVector<WebMPacket> packets;
};

struct WebMContent {
	bool valid = false; // Everything up to the last byte was understood.
	bool ordered = true; // No packet is earlier than the one before, over all tracks.
	String type;
	double length = 0.0; // In ms.
	LocalVector<WebMTrack> tracks;
	LocalVector<uint64_t> cluster_positions; // From the start of the segment, as in the table of contents.
	LocalVector<int64_t> cue_times;
	LocalVector<uint64_t> cue_positions;
};

static uint64_t read_number(const Vector<uint8_t> &p_data) {
	uint64_t number = 0;
	for (const uint8_t byte : p_data) {
		number = number << 8 | byte;
	}
	return number;
}

static double read_float(const Vector<uint8_t> &p_data) {
	const uint64_t bits = read_number(p_data);
	if (p_data.size() == 4) {
		MarshallFloat value;
		value.i = uint32_t(bits);
		return value.f;
	}
	MarshallDouble value;
	value.l = bits;
	return value.d;
}

// Reads the elements as the Matroska text (RFC 9559) describes them. An element with others inside is entered, not skipped.
static WebMContent read_webm(const String &p_path) {
	WebMContent content;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
	if (f.is_null()) {
		return content;
	}
	const uint64_t file_size = f->get_length();
	uint64_t segment_start = 0;
	uint64_t segment_size = 0;
	int64_t cluster_time = 0;
	int64_t last_time = 0;
	WebMPacket *group_packet = nullptr;

	while (f->get_position() < file_size) {
		const uint64_t start = f->get_position();
		uint64_t id = f->get_8();
		for (int mask = 0x80; mask && !(id & mask); mask >>= 1) {
			id = id << 8 | f->get_8();
			if (id >= 0x100) {
				// The first byte alone tells the length.
				const int first = id >> 8;
				for (int other = mask >> 1; other && !(first & other); other >>= 1) {
					id = id << 8 | f->get_8();
				}
				break;
			}
		}
		const int first = f->get_8();
		int size_bytes = 1;
		while (size_bytes < 8 && !(first & (0x100 >> size_bytes))) {
			size_bytes++;
		}
		uint64_t size = first & ((0x100 >> size_bytes) - 1);
		for (int i = 1; i < size_bytes; i++) {
			size = size << 8 | f->get_8();
		}
		if (f->get_position() + size > file_size) {
			return content;
		}

		switch (id) {
			case 0x18538067: // Segment.
				segment_start = f->get_position();
				segment_size = size;
				continue;
			case 0x1F43B675: // Cluster.
				content.cluster_positions.push_back(start - segment_start);
				continue;
			case 0xAE: // One track.
				content.tracks.push_back(WebMTrack());
				continue;
			case 0x1A45DFA3: // Head of the file.
			case 0x1549A966: // Info.
			case 0x1654AE6B: // Tracks.
			case 0xE0: // Picture settings.
			case 0xE1: // Sound settings.
			case 0xA0: // Block group.
			case 0x1C53BB6B: // Table of contents.
			case 0xBB:
			case 0xB7:
				continue;
			default:
				break;
		}

		const Vector<uint8_t> data = f->get_buffer(size);
		if (id == 0x4282) {
			content.type = String::ascii(Span<char>(reinterpret_cast<const char *>(data.ptr()), data.size()));
		} else if (id == 0x4489) {
			content.length = read_float(data);
		} else if (id == 0xE7) {
			cluster_time = read_number(data);
		} else if (id == 0xB3) {
			content.cue_times.push_back(read_number(data));
		} else if (id == 0xF1) {
			content.cue_positions.push_back(read_number(data));
		} else if (id == 0xA3 || id == 0xA1) {
			WebMPacket packet;
			packet.time = cluster_time + int16_t(data[1] << 8 | data[2]);
			packet.key = id == 0xA1 || (data[3] & 0x80);
			packet.data = data.slice(4);
			content.ordered = content.ordered && packet.time >= last_time;
			last_time = packet.time;
			group_packet = nullptr;
			for (WebMTrack &track : content.tracks) {
				if (track.number == (data[0] & 0x7F)) {
					track.packets.push_back(packet);
					group_packet = &track.packets[track.packets.size() - 1];
				}
			}
			if (!group_packet) {
				return content;
			}
		} else if (id == 0x9B && group_packet) {
			group_packet->length = read_number(data);
		} else if (id == 0xFB && group_packet) {
			group_packet->key = false; // It refers to another one.
		} else if (!content.tracks.is_empty()) {
			WebMTrack &track = content.tracks[content.tracks.size() - 1];
			switch (id) {
				case 0xD7:
					track.number = read_number(data);
					break;
				case 0x86:
					track.codec = String::ascii(Span<char>(reinterpret_cast<const char *>(data.ptr()), data.size()));
					break;
				case 0xB0:
					track.size.width = read_number(data);
					break;
				case 0xBA:
					track.size.height = read_number(data);
					break;
				case 0xB5:
					track.rate = read_float(data);
					break;
				case 0x9F:
					track.channels = read_number(data);
					break;
				case 0x63A2:
					track.header = data;
					break;
				default:
					break;
			}
		}
	}
	content.valid = segment_start > 0 && segment_start + segment_size == file_size;
	return content;
}

static const Color LEFT_COLOR = Color::from_rgba8(200, 40, 30);
static const Color RIGHT_COLOR = Color::from_rgba8(20, 60, 210);

// Two colors, and from the second picture on a white square that moves.
static Ref<Image> make_picture(const Size2i &p_size, int p_number) {
	Ref<Image> image = Image::create_empty(p_size.width, p_size.height, false, Image::FORMAT_RGBA8);
	image->fill(LEFT_COLOR);
	image->fill_rect(Rect2i(p_size.width / 2, 0, p_size.width - p_size.width / 2, p_size.height), RIGHT_COLOR);
	if (p_number > 0) {
		image->fill_rect(Rect2i(p_number % (p_size.width - 8), 4, 8, 8), Color(1, 1, 1));
	}
	return image;
}

static constexpr double LEFT_TONE = 1000.0;
static constexpr double RIGHT_TONE = 3000.0;

// Writes a clip with 30 pictures per second. The sound comes in small pieces beside the pictures, as in a game.
static void write_clip(const String &p_path, const Size2i &p_size, int p_picture_count, int p_mix_rate) {
	for (const String &file : { p_path, p_path + ".part" }) {
		if (FileAccess::exists(file)) {
			DirAccess::remove_absolute(file);
		}
	}
	ClipWriter::Settings settings;
	settings.size = p_size;
	settings.mix_rate = p_mix_rate;
	ClipWriterWebM writer;
	REQUIRE(writer.open(p_path, settings) == OK);
	int64_t sound_frame = 0;
	for (int i = 0; i < p_picture_count; i++) {
		CHECK(writer.add_picture({ make_picture(p_size, i), uint64_t(i) * 1000000 / 30 }) == OK);
		LocalVector<AudioFrame> frames;
		for (; sound_frame < int64_t(i + 1) * p_mix_rate / 30; sound_frame++) {
			const double time = double(sound_frame) / p_mix_rate;
			frames.push_back(AudioFrame(0.5 * Math::sin(Math::TAU * LEFT_TONE * time), 0.25 * Math::sin(Math::TAU * RIGHT_TONE * time)));
		}
		CHECK(writer.add_audio(frames.ptr(), frames.size()) == OK);
	}
	CHECK(writer.close(uint64_t(p_picture_count) * 1000000 / 30) == OK);
	CHECK_FALSE(FileAccess::exists(p_path + ".part"));
}

// The part of `p_tone` in one channel: x in step with the tone that was written, y a quarter of a wave beside it.
static Vector2 measure_tone(const LocalVector<float> &p_samples, int p_channel, double p_tone, int p_begin, int p_end) {
	Vector2 sum;
	for (int i = p_begin; i < p_end; i++) {
		const double angle = Math::TAU * p_tone * i / 48000.0;
		const double sample = p_samples[i * 2 + p_channel];
		sum += Vector2(sample * Math::sin(angle), sample * Math::cos(angle));
	}
	return sum * 2.0 / (p_end - p_begin);
}

TEST_CASE("[ClipRecording][ClipWriterWebM] REQ-3: a WebM has picture and sound, both in step") {
	int mix_rate = 0;
	SUBCASE("Sound of 44100 Hz") {
		mix_rate = 44100;
	}
	SUBCASE("Sound of 48000 Hz") {
		mix_rate = 48000;
	}
	SUBCASE("Sound of 96000 Hz") {
		mix_rate = 96000;
	}

	const String path = TestUtils::get_temp_path("clip_sound.webm");
	const Size2i size(64, 48);
	write_clip(path, size, 75, mix_rate);
	const WebMContent webm = read_webm(path);
	DirAccess::remove_absolute(path);

	CHECK(webm.valid);
	CHECK(webm.type == "webm");
	CHECK(webm.ordered);
	CHECK(webm.length == doctest::Approx(2500.0));
	REQUIRE(webm.tracks.size() == 2);

	const WebMTrack &pictures = webm.tracks[0];
	CHECK(pictures.codec == "V_VP8");
	CHECK(pictures.size == size);
	REQUIRE(pictures.packets.size() == 75);
	for (int i = 0; i < 75; i++) {
		CHECK(pictures.packets[i].time == Math::round(i * 1000.0 / 30.0));
	}
	CHECK_MESSAGE(pictures.packets[74].time + pictures.packets[74].length == 2500, "The last picture is shown until the end.");

	const WebMTrack &sound = webm.tracks[1];
	CHECK(sound.codec == "A_OPUS");
	CHECK(sound.rate == 48000.0);
	CHECK(sound.channels == 2);
	CHECK_MESSAGE(sound.packets.size() == 125, "2.5 seconds in packets of 0.02 seconds.");
	REQUIRE(sound.header.size() == 19);
	const int delay = sound.header[10] | sound.header[11] << 8;

	int error = 0;
	OpusDecoder *decoder = opus_decoder_create(48000, 2, &error);
	REQUIRE(error == OPUS_OK);
	LocalVector<float> samples;
	for (uint32_t i = 0; i < sound.packets.size(); i++) {
		CHECK(sound.packets[i].time == int64_t(i) * 20);
		float decoded[960 * 2] = {};
		CHECK(opus_decode_float(decoder, sound.packets[i].data.ptr(), sound.packets[i].data.size(), decoded, 960, 0) == 960);
		for (int j = i == 0 ? delay * 2 : 0; j < 960 * 2; j++) {
			samples.push_back(decoded[j]);
		}
	}
	opus_decoder_destroy(decoder);

	// From 0.5 to 2 seconds. One frame too early or too late would be 0.065 for the left tone.
	const Vector2 left = measure_tone(samples, 0, LEFT_TONE, 24000, 96000);
	const Vector2 right = measure_tone(samples, 1, RIGHT_TONE, 24000, 96000);
	CHECK(left.x == doctest::Approx(0.5).epsilon(0.05));
	CHECK(Math::abs(left.y) < 0.03);
	CHECK(right.x == doctest::Approx(0.25).epsilon(0.05));
	CHECK(Math::abs(right.y) < 0.03);
	CHECK_MESSAGE(measure_tone(samples, 0, RIGHT_TONE, 24000, 96000).length() < 0.01, "The channels are not mixed.");
}

TEST_CASE("[ClipRecording][ClipWriterWebM] REQ-4: a WebM without sound has no sound track") {
	const String path = TestUtils::get_temp_path("clip_silent.webm");
	write_clip(path, Size2i(64, 48), 15, 0);

	const WebMContent webm = read_webm(path);
	CHECK(webm.valid);
	REQUIRE(webm.tracks.size() == 1);
	CHECK(webm.tracks[0].codec == "V_VP8");
	CHECK(webm.tracks[0].packets.size() == 15);
	CHECK(webm.length == doctest::Approx(500.0));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[ClipRecording][ClipWriterWebM] REQ-22: a player can seek with the table of contents") {
	const String path = TestUtils::get_temp_path("clip_seek.webm");
	write_clip(path, Size2i(64, 48), 150, 44100);
	const WebMContent webm = read_webm(path);
	DirAccess::remove_absolute(path);

	CHECK(webm.valid);
	REQUIRE(webm.tracks.size() == 2);
	REQUIRE(webm.cue_times.size() >= 3); // 0, 2 and 4 seconds.
	REQUIRE(webm.cue_times.size() == webm.cue_positions.size());
	CHECK(webm.cue_times[0] == 0);
	for (uint32_t i = 0; i < webm.cue_times.size(); i++) {
		CHECK(webm.cluster_positions.has(webm.cue_positions[i]));
		bool key = false;
		for (const WebMPacket &packet : webm.tracks[0].packets) {
			key = key || (packet.time == webm.cue_times[i] && packet.key);
		}
		CHECK_MESSAGE(key, "A player can start here.");
		const int64_t next = i + 1 < webm.cue_times.size() ? webm.cue_times[i + 1] : 5000;
		CHECK(next - webm.cue_times[i] <= 2034); // Two seconds and one picture.
	}
}

static int count_frames(void *p_count, const float *p_data, int p_frames) {
	*static_cast<int *>(p_count) += p_frames;
	return p_frames;
}

TEST_CASE("[ClipRecording][ClipWriterWebM] REQ-14: a window without pictures does not let the sound pile up") {
	// A minimized window draws nothing. 40 seconds are also more than one block of a WebM can be away from the next.
	bool has_first_picture = false;
	SUBCASE("Minimized during the clip") {
		has_first_picture = true;
	}
	SUBCASE("Minimized from the start") {
		has_first_picture = false;
	}
	const String path = TestUtils::get_temp_path("clip_minimized.webm");
	const Size2i size(64, 48);
	ClipWriter::Settings settings;
	settings.size = size;
	settings.mix_rate = 48000;
	ClipWriterWebM writer;
	REQUIRE(writer.open(path, settings) == OK);
	if (has_first_picture) {
		CHECK(writer.add_picture({ make_picture(size, 0), 0 }) == OK);
	}
	LocalVector<AudioFrame> frames;
	frames.resize_initialized(4800);
	for (int i = 0; i < 400; i++) {
		CHECK(writer.add_audio(frames.ptr(), frames.size()) == OK);
	}
	CHECK(writer.add_picture({ make_picture(size, 1), 40000000 }) == OK);
	CHECK(writer.close(40100000) == OK);
	const WebMContent webm = read_webm(path);
	DirAccess::remove_absolute(path);

	CHECK(webm.valid);
	CHECK(webm.ordered);
	CHECK(webm.length == doctest::Approx(40100.0));
	REQUIRE(webm.tracks.size() == 2);
	const LocalVector<WebMPacket> &pictures = webm.tracks[0].packets;
	REQUIRE(pictures.size() >= 2);
	CHECK(pictures[0].time == 0);
	CHECK(pictures[pictures.size() - 1].time == 40000);
	int64_t longest_gap = 0;
	for (uint32_t i = 1; i < pictures.size(); i++) {
		longest_gap = MAX(longest_gap, pictures[i].time - pictures[i - 1].time);
	}
	CHECK_MESSAGE(longest_gap <= 4000, "The sound waits for the next picture, so this is how much of it was in memory.");
	CHECK(webm.tracks[1].packets.size() >= 2000); // 40 seconds in packets of 0.02 seconds.
}

TEST_CASE("[ClipRecording][ClipWriterWebM] REQ-14: a WebM without sound may have more than 32 seconds between two pictures") {
	const String path = TestUtils::get_temp_path("clip_long_gap.webm");
	const Size2i size(64, 48);
	ClipWriter::Settings settings;
	settings.size = size;
	ClipWriterWebM writer;
	REQUIRE(writer.open(path, settings) == OK);
	for (int i = 0; i < 3; i++) {
		CHECK(writer.add_picture({ make_picture(size, i), uint64_t(i) * 40000000 }) == OK);
	}
	CHECK(writer.close(80100000) == OK);
	const WebMContent webm = read_webm(path);
	DirAccess::remove_absolute(path);

	CHECK(webm.valid);
	REQUIRE(webm.tracks.size() == 1);
	REQUIRE(webm.tracks[0].packets.size() == 3);
	for (int i = 0; i < 3; i++) {
		CHECK(webm.tracks[0].packets[i].time == i * 40000);
	}
}

TEST_CASE("[SceneTree][ClipRecording][ClipWriterWebM] REQ-22: VideoStreamWebm plays a clip") {
	const String path = TestUtils::get_temp_path("clip_plays.webm");
	const Size2i size(64, 48);
	write_clip(path, size, 90, 44100);

	Ref<VideoStream> stream = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(stream.is_valid());
	CHECK(stream->get_class() == "VideoStreamWebm");
	Ref<VideoStreamPlayback> playback = stream->instantiate_playback();
	REQUIRE(playback.is_valid());
	CHECK(playback->get_length() == doctest::Approx(3.0));
	REQUIRE(playback->get_texture().is_valid());
	CHECK(playback->get_texture()->get_size() == Size2(size));
	CHECK(playback->get_channels() == 2);
	CHECK(playback->get_mix_rate() == 48000);

	int frame_count = 0;
	playback->set_mix_callback(count_frames, &frame_count);
	playback->play();
	double last_position = 0.0;
	int update_count = 0;
	while (playback->is_playing() && update_count < 300) {
		last_position = MAX(last_position, playback->get_playback_position());
		playback->update(1.0 / 60.0);
		update_count++;
	}
	CHECK_FALSE(playback->is_playing());
	CHECK(update_count / 60.0 == doctest::Approx(3.0).epsilon(0.05));
	CHECK(last_position == doctest::Approx(2.967).epsilon(0.02)); // The last picture.
	CHECK(frame_count / 48000.0 == doctest::Approx(3.0).epsilon(0.05));

	playback->play();
	playback->seek(2.5);
	for (int i = 0; i < 90; i++) {
		playback->update(0.0);
	}
	CHECK(playback->get_playback_position() == doctest::Approx(2.5).epsilon(0.02));
	playback.unref(); // Windows removes only closed files.

	// The texture of a test has no pixels, so the first picture is decoded here.
	const WebMContent webm = read_webm(path);
	DirAccess::remove_absolute(path);
	REQUIRE(webm.tracks.size() == 2);
	REQUIRE(webm.tracks[0].packets.size() == 90);
	const Vector<uint8_t> &data = webm.tracks[0].packets[0].data;
	vpx_codec_ctx_t decoder;
	REQUIRE(vpx_codec_dec_init(&decoder, vpx_codec_vp8_dx(), nullptr, 0) == VPX_CODEC_OK);
	CHECK(vpx_codec_decode(&decoder, data.ptr(), data.size(), nullptr, 0) == VPX_CODEC_OK);
	vpx_codec_iter_t iterator = nullptr;
	const vpx_image_t *picture = vpx_codec_get_frame(&decoder, &iterator);
	REQUIRE(picture != nullptr);
	CHECK(Size2i(picture->d_w, picture->d_h) == size);
	for (const bool right : { false, true }) {
		const Point2i point(right ? 48 : 16, 24);
		// BT.601 with 16 to 235, as every player reads VP8.
		const double y = (picture->planes[VPX_PLANE_Y][point.y * picture->stride[VPX_PLANE_Y] + point.x] - 16) / 219.0;
		const double u = (picture->planes[VPX_PLANE_U][point.y / 2 * picture->stride[VPX_PLANE_U] + point.x / 2] - 128) / 224.0;
		const double v = (picture->planes[VPX_PLANE_V][point.y / 2 * picture->stride[VPX_PLANE_V] + point.x / 2] - 128) / 224.0;
		const Color expected = right ? RIGHT_COLOR : LEFT_COLOR;
		CHECK(Math::abs(y + 1.402 * v - expected.r) < 0.05);
		CHECK(Math::abs(y - 0.344136 * u - 0.714136 * v - expected.g) < 0.05);
		CHECK(Math::abs(y + 1.772 * u - expected.b) < 0.05);
	}
	CHECK(vpx_codec_destroy(&decoder) == VPX_CODEC_OK);
}

TEST_CASE("[ClipRecording][ClipWriterWebM] The quality sets the size of the file") {
	const String path = TestUtils::get_temp_path("clip_quality.webm");
	const Size2i size(320, 240);
	uint64_t sizes[2] = {};
	for (int i = 0; i < 2; i++) {
		ClipWriter::Settings settings;
		settings.size = size;
		settings.quality = i == 0 ? 0.25f : 0.75f;
		ClipWriterWebM writer;
		REQUIRE(writer.open(path, settings) == OK);
		uint32_t noise = 1;
		for (int j = 0; j < 30; j++) {
			// Grain that changes with every picture: there is always more to store than the quality allows.
			Vector<uint8_t> pixels;
			pixels.resize(size.width * size.height * 3);
			for (uint8_t &value : pixels) {
				noise = noise * 1664525 + 1013904223;
				value = 108 + (noise >> 24) % 40;
			}
			Ref<Image> image = memnew(Image(size.width, size.height, false, Image::FORMAT_RGB8, pixels));
			CHECK(writer.add_picture({ image, uint64_t(j) * 1000000 / 30 }) == OK);
		}
		CHECK(writer.close(1000000) == OK);
		sizes[i] = FileAccess::get_file_as_bytes(path).size();
		DirAccess::remove_absolute(path);
	}
	CHECK(sizes[0] * 2 < sizes[1]);
}

#endif // TEST_WEBM_CLIPS

} // namespace TestClipWriterWebM
