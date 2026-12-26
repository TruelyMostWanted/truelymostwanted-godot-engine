/**************************************************************************/
/*  clip_writer_webm.cpp                                                  */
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

#include "clip_writer_webm.h"

#ifdef WEBM_ENCODER_ENABLED

#include "core/io/marshalls.h"
#include "core/os/os.h"
#include "core/templates/list.h"
#include "core/templates/local_vector.h"

// Without this, the headers define one static function per setting. MSVC warns about each unused one (C4505).
#define VPX_DISABLE_CTRL_TYPECHECKS 1
#include <mkvmuxer/mkvmuxer.h>
#include <opus/opus.h>
#include <vpx/vp8cx.h>
#include <vpx/vpx_encoder.h>

static constexpr uint64_t NSEC_PER_MSEC = 1000000;

// Steps of the encoder, 1 to 16: a higher one is faster and looks worse.
static constexpr int REALTIME_SPEED = 16;
static constexpr int OFFLINE_SPEED = 3;
static constexpr int MAX_THREADS = 4;
static constexpr uint64_t MAX_KEY_DISTANCE_MSEC = 2000;
static constexpr unsigned long USUAL_PICTURE_MSEC = 33; // Only a first guess for the bit rate, then the times of the pictures count.

static constexpr int OPUS_RATE = 48000;
static constexpr int OPUS_BIT_RATE = 128000;
static constexpr int OPUS_PACKET_FRAMES = OPUS_RATE / 50;
static constexpr uint64_t OPUS_PACKET_MSEC = 20;
static constexpr int OPUS_MAX_PACKET_SIZE = 4000; // As the documentation of Opus advises.
static constexpr uint64_t OPUS_SEEK_NSEC = 80 * NSEC_PER_MSEC; // The decoder needs this much sound before a new position.

static uint64_t to_msec(uint64_t p_usec) {
	return (p_usec + 500) / 1000;
}

struct ClipWriterWebM::Encoders {
	// Changes the sound to 48 kHz with a windowed sinc. The cubic one of the players would add faint tones to a recording.
	class SoundRateChanger {
		static constexpr int ZERO_CROSSINGS = 16; // Of the sinc, to each side.
		static constexpr int STEPS = 256; // Rows of the table between two frames. In between, two rows are mixed.

		uint64_t rate = 0;
		int half = 0; // Frames to each side that count for one new frame.
		uint64_t position = 0; // Of the next new frame in `input`, in 1/48000 of a frame.
		LocalVector<float> weights;
		LocalVector<AudioFrame> input;

	public:
		void open(int p_rate) {
			rate = p_rate;
			const double cutoff = MIN(1.0, double(OPUS_RATE) / p_rate);
			half = int(Math::ceil(ZERO_CROSSINGS / cutoff));
			weights.resize((STEPS + 1) * half * 2);
			for (int step = 0; step <= STEPS; step++) {
				for (int i = 0; i < half * 2; i++) {
					const double x = i - (half - 1) - double(step) / STEPS;
					const double angle = Math::PI * x / half;
					const double window = 0.42 + 0.5 * Math::cos(angle) + 0.08 * Math::cos(2.0 * angle); // Blackman.
					weights[step * half * 2 + i] = float(cutoff * Math::sincn(cutoff * x) * window);
				}
			}
			input.resize_initialized(half - 1); // Silence before the first frame.
			position = uint64_t(half - 1) * OPUS_RATE;
		}

		void convert(const AudioFrame *p_frames, int p_frame_count, LocalVector<AudioFrame> &r_output) {
			const uint32_t old_size = input.size();
			input.resize_uninitialized(old_size + p_frame_count);
			memcpy(input.ptr() + old_size, p_frames, p_frame_count * sizeof(AudioFrame));

			const int width = half * 2;
			while (position / OPUS_RATE + half < input.size()) {
				const AudioFrame *frames = input.ptr() + position / OPUS_RATE - (half - 1);
				const float exact_step = float(position % OPUS_RATE) * STEPS / OPUS_RATE;
				const int step = MIN(int(exact_step), STEPS - 1);
				const float mix = exact_step - step;
				const float *row = weights.ptr() + step * width;
				float left = 0.0f;
				float right = 0.0f;
				for (int i = 0; i < width; i++) {
					const float weight = row[i] + (row[i + width] - row[i]) * mix;
					left += frames[i].left * weight;
					right += frames[i].right * weight;
				}
				r_output.push_back(AudioFrame(left, right));
				position += rate;
			}

			// Keep what the next new frame still needs.
			const uint32_t used = MIN(uint32_t(position / OPUS_RATE) - (half - 1), input.size());
			memmove(input.ptr(), input.ptr() + used, (input.size() - used) * sizeof(AudioFrame));
			input.resize(input.size() - used);
			position -= uint64_t(used) * OPUS_RATE;
		}

		void finish(LocalVector<AudioFrame> &r_output) {
			LocalVector<AudioFrame> silence;
			silence.resize_initialized(half);
			convert(silence.ptr(), half, r_output);
		}
	};

	struct Packet {
		Vector<uint8_t> data;
		uint64_t time_msec = 0;
		bool key = false;
	};

	// Gives the bytes of `mkvmuxer` to the file of the writer. Keeps the first error, because `mkvmuxer` loses some.
	class Output : public mkvmuxer::IMkvWriter {
	public:
		ClipWriterWebM *writer = nullptr;
		Error error = OK;

		virtual mkvmuxer::int32 Write(const void *p_data, mkvmuxer::uint32 p_size) override {
			if (error == OK) {
				error = writer->store_data(static_cast<const uint8_t *>(p_data), p_size);
			}
			return error == OK ? 0 : -1;
		}
		virtual mkvmuxer::int64 Position() const override { return writer->get_file()->get_position(); }
		virtual mkvmuxer::int32 Position(mkvmuxer::int64 p_position) override {
			writer->get_file()->seek(p_position);
			return 0;
		}
		virtual bool Seekable() const override { return true; }
		virtual void ElementStartNotify(mkvmuxer::uint64 p_element_id, mkvmuxer::int64 p_position) override {}
	};

	vpx_codec_ctx_t picture_encoder = {};
	vpx_image_t converted = {}; // The picture in the format of VP8.
	bool picture_encoder_open = false;
	bool has_picture = false;
	uint64_t last_picture_msec = 0;
	uint64_t last_key_msec = 0;

	OpusEncoder *sound_encoder = nullptr;
	int sound_delay = 0; // Frames that Opus puts in front of the sound.
	uint64_t sound_packet_count = 0;
	SoundRateChanger rate_changer;
	LocalVector<AudioFrame> sound; // At 48 kHz, not encoded yet.

	Output output;
	mkvmuxer::Segment segment; // After `output`, so it goes first.
	uint64_t picture_track = 0;
	uint64_t sound_track = 0;

	// Encoded, but not in the file yet.
	List<Packet> picture_packets;
	List<Packet> sound_packets;

	Error check(bool p_success) const {
		if (output.error != OK) {
			return output.error;
		}
		return p_success ? OK : FAILED;
	}

	Error store_packet(const Packet &p_packet, uint64_t p_track, uint64_t p_length_msec) {
		mkvmuxer::Frame frame;
		if (!frame.Init(p_packet.data.ptr(), p_packet.data.size())) {
			return ERR_OUT_OF_MEMORY;
		}
		frame.set_track_number(p_track);
		frame.set_timestamp(p_packet.time_msec * NSEC_PER_MSEC);
		frame.set_is_key(p_packet.key);
		if (p_length_msec > 0) {
			frame.set_duration(p_length_msec * NSEC_PER_MSEC);
		}
		return check(segment.AddGenericFrame(&frame));
	}

	~Encoders() {
		if (picture_encoder_open) {
			vpx_codec_destroy(&picture_encoder);
		}
		vpx_img_free(&converted);
		if (sound_encoder) {
			opus_encoder_destroy(sound_encoder);
		}
	}
};

Error ClipWriterWebM::_open_picture_encoder() {
	const Settings &clip = get_settings();
	vpx_codec_enc_cfg_t config;
	if (vpx_codec_enc_config_default(vpx_codec_vp8_cx(), &config, 0) != VPX_CODEC_OK) {
		return ERR_CANT_CREATE;
	}
	config.g_w = clip.size.width;
	config.g_h = clip.size.height;
	config.g_timebase.num = 1;
	config.g_timebase.den = 1000;
	config.g_lag_in_frames = 0; // The live mode allows nothing else.
	// Half of the processor stays free for the game.
	config.g_threads = CLAMP(OS::get_singleton()->get_processor_count() / 2, 1, MAX_THREADS);
	// 4000 kbit/s and the sound are 0.5 MiB per second. The square gives the lower half of the range small files.
	const double quality = CLAMP(double(clip.quality), 0.01, 1.0) / 0.75;
	const double view_share = double(clip.size.width) * clip.size.height / (1280 * 720);
	config.rc_target_bitrate = MAX(int(4000 * view_share * quality * quality), 50);
	config.kf_max_dist = INT32_MAX; // The distance is a time here, see `write_picture()`.

	if (vpx_codec_enc_init(&encoders->picture_encoder, vpx_codec_vp8_cx(), &config, 0) != VPX_CODEC_OK) {
		return ERR_CANT_CREATE; // For example more than 16383 pixels to one side.
	}
	encoders->picture_encoder_open = true;
	// Negative: always this step. Else the encoder changes it with the load of the processor.
	const int speed = clip.realtime ? REALTIME_SPEED : OFFLINE_SPEED;
	if (vpx_codec_control(&encoders->picture_encoder, VP8E_SET_CPUUSED, -speed) != VPX_CODEC_OK ||
			vpx_codec_control(&encoders->picture_encoder, VP8E_SET_TOKEN_PARTITIONS, int(VP8_FOUR_TOKENPARTITION)) != VPX_CODEC_OK) {
		return ERR_CANT_CREATE;
	}
	vpx_image_t &converted = encoders->converted;
	if (!vpx_img_alloc(&converted, VPX_IMG_FMT_I420, config.g_w, config.g_h, 16)) {
		return ERR_OUT_OF_MEMORY;
	}
	// Black, in case the sound has to go on before the first picture.
	const size_t chroma_height = (converted.d_h + 1) / 2;
	memset(converted.planes[VPX_PLANE_Y], 16, size_t(converted.stride[VPX_PLANE_Y]) * converted.d_h);
	memset(converted.planes[VPX_PLANE_U], 128, converted.stride[VPX_PLANE_U] * chroma_height);
	memset(converted.planes[VPX_PLANE_V], 128, converted.stride[VPX_PLANE_V] * chroma_height);
	return OK;
}

Error ClipWriterWebM::_open_sound_encoder() {
	int opus_error = OPUS_OK;
	encoders->sound_encoder = opus_encoder_create(OPUS_RATE, 2, OPUS_APPLICATION_AUDIO, &opus_error);
	if (opus_error != OPUS_OK ||
			opus_encoder_ctl(encoders->sound_encoder, OPUS_SET_BITRATE(OPUS_BIT_RATE)) != OPUS_OK ||
			opus_encoder_ctl(encoders->sound_encoder, OPUS_GET_LOOKAHEAD(&encoders->sound_delay)) != OPUS_OK) {
		return ERR_CANT_CREATE;
	}
	encoders->rate_changer.open(get_settings().mix_rate);
	return OK;
}

Error ClipWriterWebM::_open_tracks() {
	const Settings &clip = get_settings();
	mkvmuxer::Segment &segment = encoders->segment;
	encoders->output.writer = this;
	if (!segment.Init(&encoders->output)) {
		return FAILED;
	}

	encoders->picture_track = segment.AddVideoTrack(clip.size.width, clip.size.height, 0);
	if (encoders->picture_track == 0) {
		return FAILED;
	}
	// Without these, some players guess other colors for a high picture.
	mkvmuxer::Colour colors;
	colors.set_matrix_coefficients(mkvmuxer::Colour::kSmpte170MMc);
	colors.set_range(mkvmuxer::Colour::kBroadcastRange);
	colors.set_transfer_characteristics(mkvmuxer::Colour::kIec6196621);
	colors.set_primaries(mkvmuxer::Colour::kIturBt709P);
	if (!static_cast<mkvmuxer::VideoTrack *>(segment.GetTrackByNumber(encoders->picture_track))->SetColour(colors)) {
		return FAILED;
	}

	if (clip.mix_rate > 0) {
		encoders->sound_track = segment.AddAudioTrack(OPUS_RATE, 2, 0);
		if (encoders->sound_track == 0) {
			return FAILED;
		}
		// RFC 7845, section 5.1: version 1, two channels, delay, rate of the source, no gain, plain stereo.
		uint8_t header[19] = { 'O', 'p', 'u', 's', 'H', 'e', 'a', 'd', 1, 2 };
		encode_uint16(encoders->sound_delay, &header[10]);
		encode_uint32(clip.mix_rate, &header[12]);
		mkvmuxer::Track *track = segment.GetTrackByNumber(encoders->sound_track);
		track->set_codec_id(mkvmuxer::Tracks::kOpusCodecId);
		track->set_codec_delay(uint64_t(encoders->sound_delay) * 1000 * NSEC_PER_MSEC / OPUS_RATE);
		track->set_seek_pre_roll(OPUS_SEEK_NSEC);
		if (!track->SetCodecPrivate(header, sizeof(header))) {
			return ERR_OUT_OF_MEMORY;
		}
	}
	segment.CuesTrack(encoders->picture_track);
	return OK;
}

// RGBA8 to I420 with the colors that VP8 is made for: BT.601, 16 to 235. Alpha is ignored.
void ClipWriterWebM::_convert_picture(const uint8_t *p_pixels) {
	const int width = get_settings().size.width;
	const int height = get_settings().size.height;
	const vpx_image_t &target = encoders->converted;
	for (int y = 0; y < height; y++) {
		const uint8_t *pixel = p_pixels + size_t(y) * width * 4;
		uint8_t *luma = target.planes[VPX_PLANE_Y] + size_t(y) * target.stride[VPX_PLANE_Y];
		for (int x = 0; x < width; x++, pixel += 4) {
			luma[x] = (16829 * pixel[0] + 33039 * pixel[1] + 6416 * pixel[2] + (16 << 16) + (1 << 15)) >> 16;
		}
	}
	// One color for four pixels. An odd side repeats its last pixel.
	for (int y = 0; y < height; y += 2) {
		const uint8_t *row = p_pixels + size_t(y) * width * 4;
		const uint8_t *next_row = y + 1 < height ? row + size_t(width) * 4 : row;
		uint8_t *u = target.planes[VPX_PLANE_U] + size_t(y / 2) * target.stride[VPX_PLANE_U];
		uint8_t *v = target.planes[VPX_PLANE_V] + size_t(y / 2) * target.stride[VPX_PLANE_V];
		for (int x = 0; x < width; x += 2) {
			const int a = x * 4;
			const int b = x + 1 < width ? a + 4 : a;
			const int red = row[a] + row[b] + next_row[a] + next_row[b];
			const int green = row[a + 1] + row[b + 1] + next_row[a + 1] + next_row[b + 1];
			const int blue = row[a + 2] + row[b + 2] + next_row[a + 2] + next_row[b + 2];
			u[x / 2] = (-9714 * red - 19070 * green + 28784 * blue + (128 << 18) + (1 << 17)) >> 18;
			v[x / 2] = (28784 * red - 24103 * green - 4681 * blue + (128 << 18) + (1 << 17)) >> 18;
		}
	}
}

// Encodes the picture in `converted`.
Error ClipWriterWebM::_encode_picture(uint64_t p_time_msec) {
	const bool force_key = p_time_msec - encoders->last_key_msec >= MAX_KEY_DISTANCE_MSEC;
	if (vpx_codec_encode(&encoders->picture_encoder, &encoders->converted, p_time_msec, USUAL_PICTURE_MSEC, force_key ? VPX_EFLAG_FORCE_KF : 0, VPX_DL_REALTIME) != VPX_CODEC_OK) {
		return FAILED;
	}
	encoders->has_picture = true;
	encoders->last_picture_msec = p_time_msec;

	vpx_codec_iter_t iterator = nullptr;
	while (const vpx_codec_cx_pkt_t *encoded = vpx_codec_get_cx_data(&encoders->picture_encoder, &iterator)) {
		if (encoded->kind != VPX_CODEC_CX_FRAME_PKT) {
			continue;
		}
		Encoders::Packet packet;
		packet.data.resize(encoded->data.frame.sz);
		memcpy(packet.data.ptrw(), encoded->data.frame.buf, encoded->data.frame.sz);
		packet.time_msec = p_time_msec;
		packet.key = encoded->data.frame.flags & VPX_FRAME_IS_KEY;
		if (packet.key) {
			encoders->last_key_msec = p_time_msec;
		}
		encoders->picture_packets.push_back(packet);
	}
	return OK;
}

// Encodes all full packets, with `p_last` also the rest.
Error ClipWriterWebM::_encode_sound(bool p_last) {
	LocalVector<AudioFrame> &sound = encoders->sound;
	if (p_last) {
		encoders->rate_changer.finish(sound);
		// The delay of Opus pushes the end of the sound back.
		const uint32_t size = sound.size() + encoders->sound_delay;
		sound.resize_initialized(Math::division_round_up(size, uint32_t(OPUS_PACKET_FRAMES)) * OPUS_PACKET_FRAMES);
	}

	uint32_t used = 0;
	for (; used + OPUS_PACKET_FRAMES <= sound.size(); used += OPUS_PACKET_FRAMES) {
		AudioFrame *frames = sound.ptr() + used;
		for (int i = 0; i < OPUS_PACKET_FRAMES; i++) {
			// What is louder, the player did not hear either.
			frames[i] = AudioFrame(CLAMP(frames[i].left, -1.0f, 1.0f), CLAMP(frames[i].right, -1.0f, 1.0f));
		}
		uint8_t data[OPUS_MAX_PACKET_SIZE];
		const int size = opus_encode_float(encoders->sound_encoder, &frames->left, OPUS_PACKET_FRAMES, data, OPUS_MAX_PACKET_SIZE);
		if (size <= 0) {
			return FAILED;
		}
		Encoders::Packet packet;
		packet.data.resize(size);
		memcpy(packet.data.ptrw(), data, size);
		packet.time_msec = encoders->sound_packet_count++ * OPUS_PACKET_MSEC;
		packet.key = true;
		encoders->sound_packets.push_back(packet);
	}
	memmove(sound.ptr(), sound.ptr() + used, (sound.size() - used) * sizeof(AudioFrame));
	sound.resize(sound.size() - used);
	return OK;
}

// Stores all packets whose turn is sure, in the order of their times. At the same time the sound comes first.
// The newest picture always waits: if it is the last one, it is stored with its length.
Error ClipWriterWebM::_store_packets(bool p_last, uint64_t p_end_msec) {
	List<Encoders::Packet> &pictures = encoders->picture_packets;
	List<Encoders::Packet> &sounds = encoders->sound_packets;
	const bool has_sound = encoders->sound_track != 0;
	while (!pictures.is_empty() || (p_last && !sounds.is_empty())) {
		Error err = OK;
		if (!sounds.is_empty() && (pictures.is_empty() || sounds.front()->get().time_msec <= pictures.front()->get().time_msec)) {
			const Encoders::Packet &packet = sounds.front()->get();
			if (!p_last || packet.time_msec < p_end_msec) {
				err = encoders->store_packet(packet, encoders->sound_track, 0);
			}
			sounds.pop_front();
		} else if (p_last || (pictures.size() > 1 && (!has_sound || !sounds.is_empty()))) {
			const Encoders::Packet &packet = pictures.front()->get();
			const uint64_t length = pictures.size() == 1 ? p_end_msec - packet.time_msec : 0;
			err = encoders->store_packet(packet, encoders->picture_track, length);
			pictures.pop_front();
		} else {
			break;
		}
		if (err != OK) {
			return err;
		}
	}
	return OK;
}

Error ClipWriterWebM::write_begin() {
	encoders = memnew(Encoders);
	Error err = _open_picture_encoder();
	if (err == OK && get_settings().mix_rate > 0) {
		err = _open_sound_encoder();
	}
	return err == OK ? _open_tracks() : err;
}

Error ClipWriterWebM::write_picture(const ClipPicture &p_picture) {
	uint64_t time = to_msec(p_picture.time_usec);
	if (!encoders->has_picture) {
		time = 0;
	} else if (time <= encoders->last_picture_msec) {
		return OK;
	}

	Ref<Image> image = p_picture.image;
	if (image->get_format() != Image::FORMAT_RGBA8) {
		image = image->duplicate();
		image->convert(Image::FORMAT_RGBA8);
	}
	_convert_picture(image->ptr());

	const Error err = _encode_picture(time);
	return err == OK ? _store_packets(false, 0) : err;
}

Error ClipWriterWebM::write_audio(const AudioFrame *p_frames, int p_frame_count) {
	encoders->rate_changer.convert(p_frames, p_frame_count, encoders->sound);
	Error err = _encode_sound(false);
	// Without a picture the sound would wait in memory. Half of the distance stays free for pictures that come late.
	const uint64_t sound_msec = encoders->sound_packet_count * OPUS_PACKET_MSEC;
	while (err == OK && sound_msec >= encoders->last_picture_msec + 2 * MAX_KEY_DISTANCE_MSEC) {
		err = _encode_picture(encoders->has_picture ? encoders->last_picture_msec + MAX_KEY_DISTANCE_MSEC : 0);
	}
	return err == OK ? _store_packets(false, 0) : err;
}

Error ClipWriterWebM::write_end(uint64_t p_end_usec) {
	const uint64_t end = MAX(to_msec(p_end_usec), encoders->last_picture_msec + 1);
	if (encoders->sound_encoder) {
		const Error err = _encode_sound(true);
		if (err != OK) {
			return err;
		}
	}
	const Error err = _store_packets(true, end);
	if (err != OK) {
		return err;
	}
	encoders->segment.set_duration(double(end));
	return encoders->check(encoders->segment.Finalize());
}

ClipWriterWebM::~ClipWriterWebM() {
	if (encoders) {
		memdelete(encoders);
	}
}

#endif // WEBM_ENCODER_ENABLED
