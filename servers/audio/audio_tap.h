/**************************************************************************/
/*  audio_tap.h                                                           */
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

#include "core/math/math_funcs_binary.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "servers/audio/audio_frame.h"

// The latest samples of one bus or of one player, copied by the audio mixer (see `AudioServer::add_tap()`).
// The audio thread writes, one other thread reads.
struct AudioTap {
	// Ring, its size is a power of two. Sample number `n` is at `samples[n & (samples.size() - 1)]`.
	LocalVector<AudioFrame> samples;
	// Counts all samples so far. The mixer raises it after a whole mix step, so everything before it is complete.
	// The next step overwrites the oldest samples: read at most `samples.size()` minus one mix step.
	SafeNumeric<uint64_t> written;

	// Makes room for at least `p_frames` samples, all silent. Only while the mixer does not know this buffer.
	void resize(uint32_t p_frames) {
		samples.clear();
		samples.resize_initialized(Math::next_power_of_2(p_frames));
		written.set(0);
	}

	// Audio thread only: silences the place of the next `p_frames` samples.
	void clear_next(uint32_t p_frames) {
		const uint32_t mask = samples.size() - 1;
		const uint32_t from = uint32_t(written.get()) & mask;
		AudioFrame *ring = samples.ptr();
		for (uint32_t i = 0; i < p_frames; i++) {
			ring[(from + i) & mask] = AudioFrame(0, 0);
		}
	}

	// Audio thread only: adds to the next `p_frames` samples.
	void add_next(const AudioFrame *p_source, uint32_t p_frames) {
		const uint32_t mask = samples.size() - 1;
		const uint32_t from = uint32_t(written.get()) & mask;
		AudioFrame *ring = samples.ptr();
		for (uint32_t i = 0; i < p_frames; i++) {
			ring[(from + i) & mask] += p_source[i];
		}
	}
};
