/**************************************************************************/
/*  audio_waveform_data.h                                                 */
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

#include "core/object/ref_counted.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "scene/resources/audio/audio_stream.h"

// Min/max and RMS peaks of an AudioStream per channel, generated in the background.
// Own generator in scene/: Godot's editor AudioStreamPreview stays untouched (#749).
class AudioWaveformData : public RefCounted {
	GDCLASS(AudioWaveformData, RefCounted);

	// What the message queue holds instead of the data. It does not keep the data alive, but knows safely whether it still is.
	// `ObjectDB::get_ref()` is not enough: another thread can free the data between its lookup and its reference.
	class Link : public RefCounted {
		GDSOFTCLASS(Link, RefCounted);

		Mutex mutex;
		AudioWaveformData *data = nullptr;

	public:
		void set_data(AudioWaveformData *p_data);
		Ref<AudioWaveformData> get_data(); // Null if the last reference is gone.
	};

	static constexpr int CHUNK_FRAMES = 4096;
	static constexpr uint64_t SLICE_USEC = 4000;

	Ref<Link> link;
	Ref<AudioStream> stream;
	Ref<AudioStreamPlayback> playback;
	// Per peak: left min, left max, right min, right max; signed, -127..127 maps to -1..1.
	LocalVector<int8_t> peaks;
	// Per peak: left RMS, right RMS; 0..255 maps to 0..1.
	LocalVector<uint8_t> rms;
	LocalVector<AudioFrame> mix_buffer;
	float length = 0.0;
	float mix_rate = 0.0;
	int frames_per_peak = 20;
	int64_t frames_total = 0;
	int64_t frames_done = 0;
	// Peaks written so far. Readers see only these (no race with the generator).
	SafeNumeric<uint32_t> peaks_published;
	SafeFlag ready;
	SafeFlag cancel;
	Mutex task_id_mutex; // Held while create() stores `task_id`.
	WorkerThreadPool::TaskID task_id = WorkerThreadPool::INVALID_TASK_ID;
	bool slicing = false;

	static void _generate_task(void *p_userdata);
	bool _generate_chunk();
	void _finish();
	static void _emit_generated_if_alive(const Ref<RefCounted> &p_link);
	void _emit_generated();
	void _process_slice();
	void _start();
	void _get_peak_range(float p_from, float p_to, uint32_t &r_begin, uint32_t &r_end) const;

protected:
	static void _bind_methods();

public:
	static Ref<AudioWaveformData> create(const Ref<AudioStream> &p_stream, int p_frames_per_peak = 20);

	float get_length() const;
	float get_min(float p_from, float p_to) const;
	float get_max(float p_from, float p_to) const;
	bool is_ready() const;

	// C++ only: what the data was generated from.
	Ref<AudioStream> get_stream() const;
	int get_frames_per_peak() const;
	// C++ only: the number of finished peaks. It only grows.
	uint32_t get_published_count() const;
	// C++ only: the results of `get_min()` and `get_max()` in one walk, not yet divided by 127.
	void get_peak_range_values(float p_from, float p_to, int8_t &r_min, int8_t &r_max) const;
	// C++ only: p_channel 0 = left, 1 = right, -1 = both channels mixed.
	float get_channel_min(int p_channel, float p_from, float p_to) const;
	float get_channel_max(int p_channel, float p_from, float p_to) const;
	float get_rms(int p_channel, float p_from, float p_to) const;

	AudioWaveformData();
	~AudioWaveformData();
};
