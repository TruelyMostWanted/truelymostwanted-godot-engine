/**************************************************************************/
/*  test_audio_waveform_data.cpp                                          */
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

TEST_FORCE_LINK(test_audio_waveform_data)

#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "scene/audio/audio_waveform_data.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "servers/audio/audio_server.h"

namespace TestAudioWaveformData {

// Mono PCM16 at the mix rate, all samples 0.5. Short, so the worker task ends while the test already polls.
static Ref<AudioStreamWAV> _make_short_stream() {
	const int rate = int(AudioServer::get_singleton()->get_mix_rate());
	const int frames = rate / 100;
	PackedByteArray bytes;
	bytes.resize(frames * 2);
	uint8_t *bytes_ptr = bytes.ptrw();
	for (int i = 0; i < frames; i++) {
		bytes_ptr[i * 2 + 0] = 0x00;
		bytes_ptr[i * 2 + 1] = 0x40;
	}
	Ref<AudioStreamWAV> stream;
	stream.instantiate();
	stream->set_format(AudioStreamWAV::FORMAT_16_BITS);
	stream->set_mix_rate(rate);
	stream->set_stereo(false);
	stream->set_data(bytes);
	return stream;
}

// Polls without a pause (at most 10 s), to look at the data in the first moment it is ready.
static bool _spin_until_ready(const Ref<AudioWaveformData> &p_data) {
	const uint64_t until = OS::get_singleton()->get_ticks_msec() + 10000;
	while (!p_data->is_ready()) {
		if (OS::get_singleton()->get_ticks_msec() >= until) {
			return false;
		}
	}
	return true;
}

static int emitted = 0;
static int emitted_while_ready = 0;

static void _on_generated(ObjectID p_data_id) {
	emitted++;
	const AudioWaveformData *data = ObjectDB::get_instance<AudioWaveformData>(p_data_id);
	if (data && data->is_ready()) {
		emitted_while_ready++;
	}
}

TEST_CASE("[Audio][AudioWaveformData] When is_ready() is true, generated is already queued") {
	constexpr int ROUNDS = 500;
	const Ref<AudioStreamWAV> stream = _make_short_stream();
	emitted = 0;
	emitted_while_ready = 0;
	int missing = 0;
	for (int i = 0; i < ROUNDS; i++) {
		const Ref<AudioWaveformData> data = AudioWaveformData::create(stream);
		REQUIRE(data.is_valid());
		data->connect("generated", callable_mp_static(&_on_generated).bind(data->get_instance_id()));
		REQUIRE(_spin_until_ready(data));
		const int before = emitted;
		MessageQueue::get_singleton()->flush(); // Once: the signal must be in the queue by now.
		if (emitted != before + 1) {
			missing++;
			MessageQueue::get_singleton()->flush();
		}
	}
	CHECK(missing == 0);
	CHECK(emitted == ROUNDS);
	CHECK(emitted_while_ready == ROUNDS);
}

TEST_CASE("[Audio][AudioWaveformData] A listener sees is_ready() when the queue runs during the generation") {
	constexpr int ROUNDS = 500;
	const Ref<AudioStreamWAV> stream = _make_short_stream();
	emitted = 0;
	emitted_while_ready = 0;
	for (int i = 0; i < ROUNDS; i++) {
		const Ref<AudioWaveformData> data = AudioWaveformData::create(stream);
		REQUIRE(data.is_valid());
		data->connect("generated", callable_mp_static(&_on_generated).bind(data->get_instance_id()));
		const uint64_t until = OS::get_singleton()->get_ticks_msec() + 10000;
		while (emitted == i && OS::get_singleton()->get_ticks_msec() < until) {
			MessageQueue::get_singleton()->flush();
		}
		REQUIRE(emitted == i + 1);
	}
	CHECK(emitted_while_ready == ROUNDS);
}

#ifdef THREADS_ENABLED
struct CreateOnThread {
	Ref<AudioStreamWAV> stream;
	Ref<AudioWaveformData> data;
	SafeFlag done;

	static void run(void *p_userdata) {
		CreateOnThread *self = static_cast<CreateOnThread *>(p_userdata);
		self->data = AudioWaveformData::create(self->stream);
		self->done.set();
	}
};

// The checks pass with and without `task_id_mutex`: only a run with the thread sanitizer (TSAN) can show a race here.
TEST_CASE("[Audio][AudioWaveformData] create() on another thread while the main thread runs the queue") {
	const Ref<AudioStreamWAV> stream = _make_short_stream();
	for (int i = 0; i < 100; i++) {
		CreateOnThread creation;
		creation.stream = stream;
		Thread thread;
		thread.start(&CreateOnThread::run, &creation);
		while (!creation.done.is_set()) {
			MessageQueue::get_singleton()->flush();
		}
		thread.wait_to_finish();
		REQUIRE(creation.data.is_valid());
		REQUIRE(_spin_until_ready(creation.data));
		MessageQueue::get_singleton()->flush();
		REQUIRE(creation.data->get_max(0.0, 0.005) == doctest::Approx(0.5).epsilon(0.02));
	}
}
#endif // THREADS_ENABLED

} // namespace TestAudioWaveformData
