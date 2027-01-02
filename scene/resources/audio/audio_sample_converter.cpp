/**************************************************************************/
/*  audio_sample_converter.cpp                                            */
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

#include "audio_sample_converter.h"

#include "core/io/marshalls.h"

const float TRIM_DB_LIMIT = -50;
const int TRIM_FADE_OUT_FRAMES = 500;

void AudioSampleConverter::_compress_ima_adpcm(const Vector<float> &p_data, Vector<uint8_t> &r_dst_data) {
	static const int16_t _ima_adpcm_step_table[89] = {
		7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
		19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
		50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
		130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
		337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
		876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
		2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
		5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
		15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
	};

	static const int8_t _ima_adpcm_index_table[16] = {
		-1, -1, -1, -1, 2, 4, 6, 8,
		-1, -1, -1, -1, 2, 4, 6, 8
	};

	int datalen = p_data.size();
	int datamax = datalen;
	if (datalen & 1) {
		datalen++;
	}

	r_dst_data.resize(datalen / 2 + 4);
	uint8_t *w = r_dst_data.ptrw();

	int i, step_idx = 0, prev = 0;
	uint8_t *out = w;
	const float *in = p_data.ptr();

	// Initial value is zero.
	*(out++) = 0;
	*(out++) = 0;
	// Table index initial value.
	*(out++) = 0;
	// Unused.
	*(out++) = 0;

	for (i = 0; i < datalen; i++) {
		int step, diff, vpdiff, mask;
		uint8_t nibble;
		int16_t xm_sample;

		if (i >= datamax) {
			xm_sample = 0;
		} else {
			xm_sample = CLAMP(in[i] * 32767.0, -32768, 32767);
		}

		diff = (int)xm_sample - prev;

		nibble = 0;
		step = _ima_adpcm_step_table[step_idx];
		vpdiff = step >> 3;
		if (diff < 0) {
			nibble = 8;
			diff = -diff;
		}
		mask = 4;
		while (mask) {
			if (diff >= step) {
				nibble |= mask;
				diff -= step;
				vpdiff += step;
			}

			step >>= 1;
			mask >>= 1;
		}

		if (nibble & 8) {
			prev -= vpdiff;
		} else {
			prev += vpdiff;
		}

		prev = CLAMP(prev, -32768, 32767);

		step_idx += _ima_adpcm_index_table[nibble];
		step_idx = CLAMP(step_idx, 0, 88);

		if (i & 1) {
			*out |= nibble << 4;
			out++;
		} else {
			*out = nibble;
		}
	}
}

void AudioSampleConverter::_compress_qoa(const Vector<float> &p_data, Vector<uint8_t> &dst_data, qoa_desc *p_desc) {
	uint32_t frames_len = (p_desc->samples + QOA_FRAME_LEN - 1) / QOA_FRAME_LEN * (QOA_LMS_LEN * 4 * p_desc->channels + 8);
	uint32_t slices_len = (p_desc->samples + QOA_SLICE_LEN - 1) / QOA_SLICE_LEN * 8 * p_desc->channels;
	dst_data.resize(8 + frames_len + slices_len);

	for (uint32_t c = 0; c < p_desc->channels; c++) {
		memset(p_desc->lms[c].history, 0, sizeof(p_desc->lms[c].history));
		memset(p_desc->lms[c].weights, 0, sizeof(p_desc->lms[c].weights));
		p_desc->lms[c].weights[2] = -(1 << 13);
		p_desc->lms[c].weights[3] = (1 << 14);
	}

	TightLocalVector<int16_t> data16;
	data16.resize(QOA_FRAME_LEN * p_desc->channels);

	uint8_t *dst_ptr = dst_data.ptrw();
	dst_ptr += qoa_encode_header(p_desc, dst_data.ptrw());

	uint32_t frame_len = QOA_FRAME_LEN;
	for (uint32_t s = 0; s < p_desc->samples; s += frame_len) {
		frame_len = MIN(frame_len, p_desc->samples - s);
		for (uint32_t i = 0; i < frame_len * p_desc->channels; i++) {
			data16[i] = CLAMP(p_data[s * p_desc->channels + i] * 32767.0, -32768, 32767);
		}
		dst_ptr += qoa_encode_frame(data16.ptr(), p_desc, frame_len, dst_ptr);
	}
}

Ref<AudioStreamWAV> AudioSampleConverter::create_stream(const Dictionary &p_options) {
	// STEP 2, APPLY CONVERSIONS

	bool is16 = format_bits != 8;
	uint32_t rate = format_freq;

	/*
	print_line("Input Sample: ");
	print_line("\tframes: " + itos(frames));
	print_line("\tformat_channels: " + itos(format_channels));
	print_line("\t16bits: " + itos(is16));
	print_line("\trate: " + itos(rate));
	print_line("\tloop: " + itos(loop));
	print_line("\tloop begin: " + itos(loop_begin));
	print_line("\tloop end: " + itos(loop_end));
	*/

	//apply frequency limit

	bool limit_rate = p_options.get("force/max_rate", false);
	uint32_t limit_rate_hz = p_options.get("force/max_rate_hz", 0);
	if (limit_rate && rate > limit_rate_hz && rate > 0 && frames > 0) {
		// resample!
		int64_t new_data_frames = (int64_t)(frames * (float)limit_rate_hz / (float)rate);

		Vector<float> new_data;
		ERR_FAIL_COND_V(new_data.resize(new_data_frames * format_channels) != OK, Ref<AudioStreamWAV>());

		const float *data_ptr = data.ptr();
		float *new_data_ptrw = new_data.ptrw();

		for (int c = 0; c < format_channels; c++) {
			float frac = 0.0;
			int64_t ipos = 0;

			for (int64_t i = 0; i < new_data_frames; i++) {
				// Cubic interpolation should be enough.

				float y0 = data_ptr[MAX(0, ipos - 1) * format_channels + c];
				float y1 = data_ptr[ipos * format_channels + c];
				float y2 = data_ptr[MIN(frames - 1, ipos + 1) * format_channels + c];
				float y3 = data_ptr[MIN(frames - 1, ipos + 2) * format_channels + c];

				new_data_ptrw[i * format_channels + c] = Math::cubic_interpolate(y1, y2, y0, y3, frac);

				// update position and always keep fractional part within ]0...1]
				// in order to avoid 32bit floating point precision errors

				frac += (float)rate / (float)limit_rate_hz;
				int64_t tpos = (int64_t)Math::floor(frac);
				ipos += tpos;
				frac -= tpos;
			}
		}

		if (loop_mode) {
			loop_begin = (int64_t)(loop_begin * (float)new_data_frames / (float)frames);
			loop_end = (int64_t)(loop_end * (float)new_data_frames / (float)frames);
		}

		data = new_data;
		rate = limit_rate_hz;
		frames = new_data_frames;
	}

	bool normalize = p_options.get("edit/normalize", false);

	if (normalize) {
		float max = 0.0;

		const float *data_ptr = data.ptr();
		float *data_ptrw = data.ptrw();

		for (int i = 0; i < data.size(); i++) {
			float amp = Math::abs(data_ptr[i]);
			if (amp > max) {
				max = amp;
			}
		}

		if (max > 0) {
			float mult = 1.0 / max;

			for (int i = 0; i < data.size(); i++) {
				data_ptrw[i] = data_ptr[i] * mult;
			}
		}
	}

	bool trim = p_options.get("edit/trim", false);

	if (trim && (loop_mode == AudioStreamWAV::LOOP_DISABLED) && format_channels > 0) {
		int64_t first = 0;
		int64_t last = (frames / format_channels) - 1;
		bool found = false;
		float limit = Math::db_to_linear(TRIM_DB_LIMIT);

		const float *data_ptr = data.ptr();

		for (int64_t i = 0; i < data.size() / format_channels; i++) {
			float amp_channel_sum = 0.0;
			for (uint16_t j = 0; j < format_channels; j++) {
				amp_channel_sum += Math::abs(data_ptr[(i * format_channels) + j]);
			}

			float amp = Math::abs(amp_channel_sum / (float)format_channels);

			if (!found && amp > limit) {
				first = i;
				found = true;
			}

			if (found && amp > limit) {
				last = i;
			}
		}

		if (first < last) {
			Vector<float> new_data;
			ERR_FAIL_COND_V(new_data.resize((last - first) * format_channels) != OK, Ref<AudioStreamWAV>());

			float *new_data_ptrw = new_data.ptrw();

			for (int64_t i = first; i < last; i++) {
				float fade_out_mult = 1.0;

				if (last - i < TRIM_FADE_OUT_FRAMES) {
					fade_out_mult = ((float)(last - i - 1) / (float)TRIM_FADE_OUT_FRAMES);
				}

				for (uint16_t j = 0; j < format_channels; j++) {
					new_data_ptrw[((i - first) * format_channels) + j] = data_ptr[(i * format_channels) + j] * fade_out_mult;
				}
			}

			data = new_data;
			frames = data.size() / format_channels;
		}
	}

	int import_loop_mode = p_options.get("edit/loop_mode", 0);
	if (import_loop_mode >= 2) {
		loop_mode = (AudioStreamWAV::LoopMode)(import_loop_mode - 1);
		loop_begin = p_options.get("edit/loop_begin", 0);
		loop_end = p_options.get("edit/loop_end", 0);
		// Wrap around to max frames, so `-1` can be used to select the end, etc.
		if (loop_begin < 0) {
			loop_begin = CLAMP(loop_begin + frames, 0, frames - 1);
		}
		if (loop_end < 0) {
			loop_end = CLAMP(loop_end + frames, 0, frames - 1);
		}
	}

	int compression = p_options.get("compress/mode", 0);
	bool force_mono = p_options.get("force/mono", false);

	if (force_mono && format_channels == 2) {
		Vector<float> new_data;
		ERR_FAIL_COND_V(new_data.resize(data.size() / 2) != OK, Ref<AudioStreamWAV>());

		const float *data_ptr = data.ptr();
		float *new_data_ptrw = new_data.ptrw();

		for (int64_t i = 0; i < frames; i++) {
			new_data_ptrw[i] = (data_ptr[i * 2 + 0] + data_ptr[i * 2 + 1]) / 2.0;
		}

		data = new_data;
		format_channels = 1;
	}

	bool force_8_bit = p_options.get("force/8_bit", false);
	if (force_8_bit) {
		is16 = false;
	}

	Vector<uint8_t> dst_data;
	AudioStreamWAV::Format dst_format;

	if (compression == 1) {
		dst_format = AudioStreamWAV::FORMAT_IMA_ADPCM;
		if (format_channels == 1) {
			_compress_ima_adpcm(data, dst_data);
		} else {
			//byte interleave
			Vector<float> left;
			Vector<float> right;

			int64_t tframes = data.size() / 2;
			ERR_FAIL_COND_V(left.resize(tframes) != OK, Ref<AudioStreamWAV>());
			ERR_FAIL_COND_V(right.resize(tframes) != OK, Ref<AudioStreamWAV>());

			const float *data_ptr = data.ptr();
			float *left_ptrw = left.ptrw();
			float *right_ptrw = right.ptrw();

			for (int64_t i = 0; i < tframes; i++) {
				left_ptrw[i] = data_ptr[i * 2 + 0];
				right_ptrw[i] = data_ptr[i * 2 + 1];
			}

			Vector<uint8_t> bleft;
			Vector<uint8_t> bright;

			_compress_ima_adpcm(left, bleft);
			_compress_ima_adpcm(right, bright);

			int dl = bleft.size();
			ERR_FAIL_COND_V(dst_data.resize(dl * 2) != OK, Ref<AudioStreamWAV>());

			uint8_t *w = dst_data.ptrw();
			const uint8_t *rl = bleft.ptr();
			const uint8_t *rr = bright.ptr();

			for (int i = 0; i < dl; i++) {
				w[i * 2 + 0] = rl[i];
				w[i * 2 + 1] = rr[i];
			}
		}

	} else if (compression == 2) {
		dst_format = AudioStreamWAV::FORMAT_QOA;

		qoa_desc desc = {};
		desc.samplerate = rate;
		desc.samples = frames;
		desc.channels = format_channels;

		_compress_qoa(data, dst_data, &desc);
	} else {
		dst_format = is16 ? AudioStreamWAV::FORMAT_16_BITS : AudioStreamWAV::FORMAT_8_BITS;
		ERR_FAIL_COND_V(dst_data.resize(data.size() * (is16 ? 2 : 1)) != OK, Ref<AudioStreamWAV>());
		{
			uint8_t *w = dst_data.ptrw();
			const float *data_ptr = data.ptr();

			int ds = data.size();
			for (int i = 0; i < ds; i++) {
				// Cast to unsigned for storage, but this is really a signed value.
				if (is16) {
					int16_t v = CLAMP(data_ptr[i] * 32768, -32768, 32767);
					encode_uint16((uint16_t)v, &w[i * 2]);
				} else {
					int8_t v = CLAMP(data_ptr[i] * 128, -128, 127);
					w[i] = (uint8_t)v;
				}
			}
		}
	}

	Ref<AudioStreamWAV> sample;
	sample.instantiate();
	sample->set_data(dst_data);
	sample->set_format(dst_format);
	sample->set_mix_rate(rate);
	sample->set_loop_mode(loop_mode);
	sample->set_loop_begin(loop_begin);
	sample->set_loop_end(loop_end);
	sample->set_stereo(format_channels == 2);

	return sample;
}
