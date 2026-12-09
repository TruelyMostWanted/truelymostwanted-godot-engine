/**************************************************************************/
/*  audio_waveform_data.cpp                                               */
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

#include "audio_waveform_data.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "servers/audio/audio_server.h"

Ref<AudioWaveformData> AudioWaveformData::create(const Ref<AudioStream> &p_stream, int p_frames_per_peak) {
	ERR_FAIL_COND_V_MSG(p_stream.is_null(), Ref<AudioWaveformData>(), "AudioWaveformData needs an AudioStream.");
	ERR_FAIL_COND_V_MSG(p_frames_per_peak < 1, Ref<AudioWaveformData>(), "frames_per_peak must be 1 or more.");
	ERR_FAIL_NULL_V(AudioServer::get_singleton(), Ref<AudioWaveformData>());

	Ref<AudioWaveformData> data;
	data.instantiate();
	data->stream = p_stream;
	data->frames_per_peak = p_frames_per_peak;
	data->mix_rate = AudioServer::get_singleton()->get_mix_rate();
	data->length = MAX(0.0, p_stream->get_length());
	data->_start();
	return data;
}

void AudioWaveformData::_start() {
	frames_total = int64_t(double(length) * double(mix_rate));
	if (frames_total > 0) {
		playback = stream->instantiate_playback();
	}
	if (playback.is_null()) {
		// No length (generator, microphone, interactive) or no playback: ready with no peaks, no error.
		frames_total = 0;
		_finish();
		return;
	}

	const int64_t peak_count = (frames_total + frames_per_peak - 1) / frames_per_peak;
	if (peak_count * 2 > int64_t(UINT32_MAX)) {
		ERR_PRINT(vformat("The stream is too long for %d frames per peak; increase frames_per_peak.", frames_per_peak));
		frames_total = 0;
		playback.unref();
		_finish();
		return;
	}
	peaks.resize(uint32_t(peak_count * 2));
	const int peaks_per_chunk = MAX(1, CHUNK_FRAMES / frames_per_peak);
	mix_buffer.resize(uint32_t(peaks_per_chunk * frames_per_peak));
	playback->start(0.0);

#ifdef THREADS_ENABLED
	task_id = WorkerThreadPool::get_singleton()->add_native_task(&AudioWaveformData::_generate_task, this, false, "AudioWaveformData");
#else
	// Single-threaded (Web): a slice per frame on the main thread, so a long stream fills in over several frames.
	SceneTree *tree = SceneTree::get_singleton();
	if (tree) {
		slicing = true;
		tree->connect(SNAME("process_frame"), callable_mp(this, &AudioWaveformData::_process_slice));
		return;
	}
	while (!_generate_chunk()) {
	}
	_finish();
#endif // THREADS_ENABLED
}

bool AudioWaveformData::_generate_chunk() {
	const int64_t frames_left = frames_total - frames_done;
	if (frames_left <= 0) {
		return true;
	}
	const int frames = int(MIN(int64_t(mix_buffer.size()), frames_left));
	const int mixed = playback->mix(mix_buffer.ptr(), 1.0, frames);
	for (int i = MAX(mixed, 0); i < frames; i++) {
		mix_buffer[i] = AudioFrame(0, 0);
	}

	uint32_t peak = uint32_t(frames_done / frames_per_peak);
	for (int from = 0; from < frames; from += frames_per_peak) {
		const int to = MIN(from + frames_per_peak, frames);
		float min_value = 1.0;
		float max_value = -1.0;
		for (int j = from; j < to; j++) {
			const AudioFrame &frame = mix_buffer[j];
			min_value = MIN(min_value, MIN(frame.left, frame.right));
			max_value = MAX(max_value, MAX(frame.left, frame.right));
		}
		peaks[peak * 2 + 0] = int8_t(CLAMP(Math::round(min_value * 127.0f), -127.0f, 127.0f));
		peaks[peak * 2 + 1] = int8_t(CLAMP(Math::round(max_value * 127.0f), -127.0f, 127.0f));
		peak++;
	}

	frames_done += frames;
	peaks_published.set(peak);
	return frames_done >= frames_total;
}

void AudioWaveformData::_generate_task(void *p_userdata) {
	AudioWaveformData *data = static_cast<AudioWaveformData *>(p_userdata);
	while (!data->cancel.is_set()) {
		if (data->_generate_chunk()) {
			data->_finish();
			return;
		}
	}
}

void AudioWaveformData::_process_slice() {
	const uint64_t until = OS::get_singleton()->get_ticks_usec() + SLICE_USEC;
	bool done = false;
	while (!done && OS::get_singleton()->get_ticks_usec() < until) {
		done = _generate_chunk();
	}
	if (!done) {
		return;
	}
	slicing = false;
	SceneTree::get_singleton()->disconnect(SNAME("process_frame"), callable_mp(this, &AudioWaveformData::_process_slice));
	_finish();
}

void AudioWaveformData::_finish() {
	if (playback.is_valid()) {
		playback->stop();
	}
	ready.set();
	// Main thread: the message queue skips the call if this object is gone by then.
	callable_mp(this, &AudioWaveformData::_emit_generated).call_deferred();
}

void AudioWaveformData::_emit_generated() {
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
		task_id = WorkerThreadPool::INVALID_TASK_ID;
	}
	mix_buffer.clear();
	playback.unref(); // The decoder state is not needed after the generation.
	emit_signal(SNAME("generated"));
}

void AudioWaveformData::_get_peak_range(float p_from, float p_to, uint32_t &r_begin, uint32_t &r_end) const {
	const uint32_t published = peaks_published.get();
	const double peaks_per_second = double(mix_rate) / double(frames_per_peak);
	const int64_t begin = int64_t(Math::floor(double(MAX(p_from, 0.0f)) * peaks_per_second));
	int64_t end = int64_t(Math::ceil(double(MAX(p_to, 0.0f)) * peaks_per_second));
	if (end <= begin) {
		end = begin + 1;
	}
	r_begin = uint32_t(MIN(begin, int64_t(published)));
	r_end = uint32_t(MIN(end, int64_t(published)));
}

float AudioWaveformData::get_min(float p_from, float p_to) const {
	uint32_t begin = 0;
	uint32_t end = 0;
	_get_peak_range(p_from, p_to, begin, end);
	if (begin >= end) {
		return 0.0;
	}
	int8_t value = 127;
	for (uint32_t i = begin; i < end; i++) {
		value = MIN(value, peaks[i * 2 + 0]);
	}
	return value / 127.0f;
}

float AudioWaveformData::get_max(float p_from, float p_to) const {
	uint32_t begin = 0;
	uint32_t end = 0;
	_get_peak_range(p_from, p_to, begin, end);
	if (begin >= end) {
		return 0.0;
	}
	int8_t value = -127;
	for (uint32_t i = begin; i < end; i++) {
		value = MAX(value, peaks[i * 2 + 1]);
	}
	return value / 127.0f;
}

float AudioWaveformData::get_length() const {
	return length;
}

bool AudioWaveformData::is_ready() const {
	return ready.is_set();
}

Ref<AudioStream> AudioWaveformData::get_stream() const {
	return stream;
}

int AudioWaveformData::get_frames_per_peak() const {
	return frames_per_peak;
}

void AudioWaveformData::_bind_methods() {
	ClassDB::bind_static_method("AudioWaveformData", D_METHOD("create", "stream", "frames_per_peak"), &AudioWaveformData::create, DEFVAL(20));
	ClassDB::bind_method(D_METHOD("get_length"), &AudioWaveformData::get_length);
	ClassDB::bind_method(D_METHOD("get_min", "from", "to"), &AudioWaveformData::get_min);
	ClassDB::bind_method(D_METHOD("get_max", "from", "to"), &AudioWaveformData::get_max);
	ClassDB::bind_method(D_METHOD("is_ready"), &AudioWaveformData::is_ready);

	ADD_SIGNAL(MethodInfo("generated"));
}

AudioWaveformData::~AudioWaveformData() {
	cancel.set();
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
	}
	if (slicing && SceneTree::get_singleton()) {
		SceneTree::get_singleton()->disconnect(SNAME("process_frame"), callable_mp(this, &AudioWaveformData::_process_slice));
	}
}
