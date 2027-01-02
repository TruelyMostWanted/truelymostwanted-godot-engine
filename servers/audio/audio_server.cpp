/**************************************************************************/
/*  audio_server.cpp                                                      */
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

#include "audio_server.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/debugger/engine_debugger.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_bus_layout.h"
#include "servers/audio/audio_driver.h"
#include "servers/audio/audio_frame.h"
#include "servers/audio/audio_tap.h"
#include "servers/audio/effects/audio_effect_compressor.h"

#ifdef TOOLS_ENABLED
#define MARK_EDITED set_edited(true);
#else
#define MARK_EDITED
#endif

// How loud center, rear and side are in the one signal of a speaker with a place.
static constexpr float SURROUND_DOWNMIX_GAIN = 0.707f;

void AudioServer::_driver_process(int p_frames, int32_t *p_buffer) {
	mix_count++;
	int todo = p_frames;

#ifdef DEBUG_ENABLED
	uint64_t prof_ticks = OS::get_singleton()->get_ticks_usec();
#endif

	if (channel_count != get_channel_count()) {
		// Amount of channels changed due to a output_device change
		// reinitialize the buses channels and buffers
		init_channels_and_buffers();
	}

	ERR_FAIL_COND_MSG(buses.is_empty() && todo, "AudioServer bus count is less than 1.");
	while (todo) {
		if (to_mix == 0) {
			_mix_step();
		}

		int to_copy = MIN(to_mix, todo);

		Bus *master = buses[0];

		int from = buffer_size - to_mix;
		int from_buf = p_frames - todo;

		//master master, send to output
		int cs = master->channels.size();

		// Take away 1 from the stride, as we are manually incrementing by 1 for stereo.
		uintptr_t stride_minus_one = (cs * 2) - 1;

		for (int k = 0; k < cs; k++) {
			// The destination start for data will be the same in all cases.
			int32_t *dest = &p_buffer[from_buf * (cs * 2) + (k * 2)];

#ifdef DEBUG_ENABLED
			if (!debug_mute && (master_output_used || master->channels[k].active)) {
#else
			if (master_output_used || master->channels[k].active) {
#endif // DEBUG_ENABLED
				const AudioFrame *buf = master_output_used ? master_output[k].ptr() : master->channels[k].buffer.ptr();

				for (int j = 0; j < to_copy; j++) {
					float l = CLAMP(buf[from + j].left, -1.0, 1.0);
					int32_t vl = l * ((1 << 20) - 1);
					int32_t vl2 = (vl < 0 ? -1 : 1) * (Math::abs(vl) << 11);
					*dest = vl2;
					dest++;

					float r = CLAMP(buf[from + j].right, -1.0, 1.0);
					int32_t vr = r * ((1 << 20) - 1);
					int32_t vr2 = (vr < 0 ? -1 : 1) * (Math::abs(vr) << 11);
					*dest = vr2;
					dest += stride_minus_one;
				}

			} else {
				// Bizarrely, profiling indicates that detecting the common case of cs == 1,
				// k == 0, and using memset is SLOWER than setting them individually.
				// Perhaps it gets optimized to a faster instruction than memset.
				for (int j = 0; j < to_copy; j++) {
					*dest = 0;
					dest++;
					*dest = 0;
					dest += stride_minus_one;
				}
			}
		}

		todo -= to_copy;
		to_mix -= to_copy;
	}

#ifdef DEBUG_ENABLED
	prof_time.add(OS::get_singleton()->get_ticks_usec() - prof_ticks);
#endif
}

void AudioServer::_mix_step() {
	bool solo_mode = false;

	for (BusSpeaker *speaker : bus_speaker_list) {
		speaker->mix_state = speaker->state.load();
	}

	for (int i = 0; i < buses.size(); i++) {
		Bus *bus = buses[i];
		bus->index_cache = i; //might be moved around by editor, so..
		for (int k = 0; k < bus->channels.size(); k++) {
			bus->channels.write[k].used = false;
		}

		if (bus->solo) {
			//solo chain
			solo_mode = true;
			bus->soloed = true;
			do {
				if (bus != buses[0]) {
					//everything has a send save for master bus
					if (!bus_map.has(bus->send)) {
						bus = buses[0]; //send to master
					} else {
						int prev_index_cache = bus->index_cache;
						bus = bus_map[bus->send];
						if (prev_index_cache >= bus->index_cache) { //invalid, send to master
							bus = buses[0];
						}
					}

					bus->soloed = true;
				} else {
					bus = nullptr;
				}

			} while (bus);
		} else {
			bus->soloed = false;
		}
	}

	// Silence, unless the source of the buffer adds something in this step.
	for (TapSource &source : tap_sources) {
		source.tap->clear_next(buffer_size);
	}

	// This is legacy code from 3.x that allows video players and other audio sources that do not implement AudioStreamPlayback to output audio.
	for (CallbackItem *ci : mix_callback_list) {
		ci->callback(ci->userdata);
	}

	// Main mixing loop for audio streams.
	// The basic idea here is to copy the samples returned by the AudioStreamPlayback's mix function into the audio buffers,
	//  while always maintaining a lookahead buffer of size AuSC::LOOKAHEAD_BUFFER_SIZE to allow fade-outs for sudden stoppages.
	for (AudioStreamPlaybackListNode *playback : playback_list) {
		// Paused streams are no-ops. Don't even mix audio from the stream playback.
		if (playback->state.load() == AudioStreamPlaybackListNode::PAUSED) {
			continue;
		}

		if (playback->stream_playback->get_is_sample()) {
			continue;
		}

		// If `fading_out` is true, we're in the process of fading out the stream playback.
		// TODO: Currently this sets the volume of the stream to 0 which creates a linear interpolation between its previous volume and silence.
		//  A more punchy option for fading out could be to just use the lookahead buffer.
		bool fading_out = playback->state.load() == AudioStreamPlaybackListNode::FADE_OUT_TO_DELETION || playback->state.load() == AudioStreamPlaybackListNode::FADE_OUT_TO_PAUSE;

		AudioFrame *buf = mix_buffer.ptrw();

		// Copy the old contents of the lookahead buffer into the beginning of the mix buffer.
		for (int i = 0; i < AuSC::LOOKAHEAD_BUFFER_SIZE; i++) {
			buf[i] = playback->lookahead[i];
		}

		// Mix the audio stream.
		unsigned int mixed_frames = playback->stream_playback->mix(&buf[AuSC::LOOKAHEAD_BUFFER_SIZE], playback->pitch_scale.get(), buffer_size);

		if (tag_used_audio_streams && playback->stream_playback->is_playing()) {
			playback->stream_playback->tag_used_streams();
		}

		// Check to see if the stream has run out of samples.
		if (mixed_frames != buffer_size) {
			// We know we have at least the size of our lookahead buffer for fade-out purposes.

			float fadeout_base = 0.94;
			float fadeout_coefficient = 1;
			static_assert(AuSC::LOOKAHEAD_BUFFER_SIZE == 64, "Update fadeout_base and comment here if you change AuSC::LOOKAHEAD_BUFFER_SIZE.");
			// 0.94 ^ 64 = 0.01906. There might still be a pop but it'll be way better than if we didn't do this.
			for (unsigned int idx = mixed_frames; idx < buffer_size; idx++) {
				fadeout_coefficient *= fadeout_base;
				buf[idx] *= fadeout_coefficient;
			}
			AudioStreamPlaybackListNode::PlaybackState new_state;
			new_state = AudioStreamPlaybackListNode::AWAITING_DELETION;
			playback->state.store(new_state);
		} else {
			// Move the last little bit of what we just mixed into our lookahead buffer for the next call to _mix_step.
			for (int i = 0; i < AuSC::LOOKAHEAD_BUFFER_SIZE; i++) {
				playback->lookahead[i] = buf[buffer_size + i];
			}
		}

		// Copy the playback into the buffers for live samples, before any volume.
		for (TapSource &source : tap_sources) {
			if (source.playbacks.has(playback->stream_playback->get_instance_id())) {
				source.tap->add_next(buf, buffer_size);
			}
		}

		// Get the bus details for this playback. This contains information about which buses the playback is assigned to and the volume of the playback on each bus.
		AudioStreamPlaybackBusDetails *bus_details_ptr = playback->bus_details.load();
		ERR_FAIL_NULL(bus_details_ptr);
		// Make a copy of the bus details so we can modify it without worrying about other threads.
		AudioStreamPlaybackBusDetails bus_details = *bus_details_ptr;

		// Mix to any active buses.
		for (int idx = 0; idx < AuSC::MAX_BUSES_PER_PLAYBACK; idx++) {
			if (!bus_details.bus_active[idx]) {
				continue;
			}
			// This is the AudioServer-internal index of the bus we're mixing to in this step of the loop. Not to be confused with `idx` which is an index into `AudioStreamPlaybackBusDetails` member var arrays.
			int bus_idx = thread_find_bus_index(bus_details.bus[idx]);

			// It's important to know whether or not this bus was active in the previous mix step of this stream. If it was, we need to perform volume interpolation to avoid pops.
			int prev_bus_idx = -1;
			for (int search_idx = 0; search_idx < AuSC::MAX_BUSES_PER_PLAYBACK; search_idx++) {
				if (!playback->prev_bus_details->bus_active[search_idx]) {
					continue;
				}
				// If the StringNames of the buses match, we've found the previous bus index. This indicates that this playback mixed to `prev_bus_details->bus[prev_bus_index]` in the previous mix step, which gives us a way to look up the playback's previous volume.
				if (playback->prev_bus_details->bus[search_idx].hash() == bus_details.bus[idx].hash()) {
					prev_bus_idx = search_idx;
					break;
				}
			}

			// It's now time to mix to the bus. We do this by going through each channel of the bus and mixing to it.
			//  The channels correspond to output channels of the audio device, e.g. stereo or 5.1. To reduce needless nesting, this is done with a helper method named `_mix_step_for_channel`.
			for (int channel_idx = 0; channel_idx < channel_count; channel_idx++) {
				AudioFrame *channel_buf = thread_get_channel_mix_buffer(bus_idx, channel_idx);
				// TODO: This `fading_out` check could be replaced with with an exponential fadeout of the samples from the lookahead buffer for more punchy results.
				if (fading_out) {
					bus_details.volume[idx][channel_idx] = AudioFrame(0, 0);
				}
				AudioFrame channel_vol = bus_details.volume[idx][channel_idx];

				// If this bus was not active in the previous mix step, we want to start playback at the full volume to avoid crushing transients.
				AudioFrame prev_channel_vol = channel_vol;
				// If this bus was active in the previous mix step, we need to interpolate between the previous volume and the current volume to avoid pops. Set `prev_channel_volume` accordingly.
				if (prev_bus_idx != -1) {
					prev_channel_vol = playback->prev_bus_details->volume[prev_bus_idx][channel_idx];
				}
				_mix_step_for_channel(channel_buf, buf, prev_channel_vol, channel_vol, playback->attenuation_filter_cutoff_hz.get(), playback->highshelf_gain.get(), &playback->filter_process[channel_idx * 2], &playback->filter_process[channel_idx * 2 + 1]);
			}
		}

		// Now go through and fade-out any buses that were being played to previously that we missed by going through current data.
		for (int idx = 0; idx < AuSC::MAX_BUSES_PER_PLAYBACK; idx++) {
			if (!playback->prev_bus_details->bus_active[idx]) {
				continue;
			}
			int bus_idx = thread_find_bus_index(playback->prev_bus_details->bus[idx]);

			int current_bus_idx = -1;
			for (int search_idx = 0; search_idx < AuSC::MAX_BUSES_PER_PLAYBACK; search_idx++) {
				if (bus_details.bus[search_idx] == playback->prev_bus_details->bus[idx]) {
					current_bus_idx = search_idx;
				}
			}
			if (current_bus_idx != -1) {
				// If we found a corresponding bus in the current bus assignments, we've already mixed to this bus.
				continue;
			}

			for (int channel_idx = 0; channel_idx < channel_count; channel_idx++) {
				AudioFrame *channel_buf = thread_get_channel_mix_buffer(bus_idx, channel_idx);
				AudioFrame prev_channel_vol = playback->prev_bus_details->volume[idx][channel_idx];
				// Fade out to silence. This could be replaced with an exponential fadeout of the samples from the lookahead buffer for more punchy results.
				_mix_step_for_channel(channel_buf, buf, prev_channel_vol, AudioFrame(0, 0), playback->attenuation_filter_cutoff_hz.get(), playback->highshelf_gain.get(), &playback->filter_process[channel_idx * 2], &playback->filter_process[channel_idx * 2 + 1]);
			}
		}

		// Copy the bus details we mixed with to the previous bus details to maintain volume ramps.
		for (int i = 0; i < AuSC::MAX_BUSES_PER_PLAYBACK; i++) {
			playback->prev_bus_details->bus_active[i] = bus_details.bus_active[i];
		}
		for (int i = 0; i < AuSC::MAX_BUSES_PER_PLAYBACK; i++) {
			playback->prev_bus_details->bus[i] = bus_details.bus[i];
		}
		for (int i = 0; i < AuSC::MAX_BUSES_PER_PLAYBACK; i++) {
			for (int j = 0; j < AuSC::MAX_CHANNELS_PER_BUS; j++) {
				playback->prev_bus_details->volume[i][j] = bus_details.volume[i][j];
			}
		}

		switch (playback->state.load()) {
			case AudioStreamPlaybackListNode::AWAITING_DELETION:
			case AudioStreamPlaybackListNode::FADE_OUT_TO_DELETION:
				// Remove the playback from the list.
				_delete_stream_playback_list_node(playback);
				break;
			case AudioStreamPlaybackListNode::FADE_OUT_TO_PAUSE: {
				// Pause the stream.
				playback->state.store(AudioStreamPlaybackListNode::PAUSED);
			} break;
			case AudioStreamPlaybackListNode::PLAYING:
			case AudioStreamPlaybackListNode::PAUSED:
				// No-op!
				break;
		}
	}

	// Now that all of the buses have their audio sources mixed into them, we can process the effects and bus sends.
	for (int i = buses.size() - 1; i >= 0; i--) {
		Bus *bus = buses[i];

		for (int k = 0; k < bus->channels.size(); k++) {
			if (bus->channels[k].active && !bus->channels[k].used) {
				// Buffer was not used, but it's still active, so it must be cleaned.
				AudioFrame *buf = bus->channels.write[k].buffer.ptrw();

				for (uint32_t j = 0; j < buffer_size; j++) {
					buf[j] = AudioFrame(0, 0);
				}
			}
		}

		// Process effects.
		if (!bus->bypass) {
			for (int j = 0; j < bus->effects.size(); j++) {
				if (!bus->effects[j].enabled) {
					continue;
				}

#ifdef DEBUG_ENABLED
				uint64_t ticks = OS::get_singleton()->get_ticks_usec();
#endif

				for (int k = 0; k < bus->channels.size(); k++) {
					if (!(bus->channels[k].active || bus->channels[k].effect_instances[j]->process_silence())) {
						continue;
					}
					bus->channels.write[k].effect_instances.write[j]->process(bus->channels[k].buffer.ptr(), temp_buffer.write[k].ptrw(), buffer_size);
				}

				// Swap buffers, so internal buffer always has the right data.
				for (int k = 0; k < bus->channels.size(); k++) {
					if (!(buses[i]->channels[k].active || bus->channels[k].effect_instances[j]->process_silence())) {
						continue;
					}
					SWAP(bus->channels.write[k].buffer, temp_buffer.write[k]);
				}

#ifdef DEBUG_ENABLED
				bus->effects.write[j].prof_time += OS::get_singleton()->get_ticks_usec() - ticks;
#endif
			}
		}

		// Copy the front channel into the buffers for live samples, after the effects and before volume, mute and solo.
		if (bus->channels[0].active) {
			for (TapSource &source : tap_sources) {
				if (source.from_bus && source.bus == bus->name) {
					source.tap->add_next(bus->channels[0].buffer.ptr(), buffer_size);
				}
			}
		}

		// Process send.

		Bus *send = nullptr;

		if (i > 0) {
			// Everything has a send except for the master bus.
			if (!bus_map.has(bus->send)) {
				send = buses[0];
			} else {
				send = bus_map[bus->send];
				if (send->index_cache >= bus->index_cache) { // Invalid, send to master.
					send = buses[0];
				}
			}
		}

		const float direct_gain_start = bus->output.direct_gain;
		const float direct_gain_final = _get_target_direct_gain(bus);
		const bool full_direct_gain = direct_gain_start == 1.0f && direct_gain_final == 1.0f;
		bus->output.direct_gain = direct_gain_final;

		for (int k = 0; k < bus->channels.size(); k++) {
			if (!bus->channels[k].active) {
				bus->channels.write[k].peak_volume = AudioFrame(AuSC::AUDIO_MIN_PEAK_DB, AuSC::AUDIO_MIN_PEAK_DB);
				continue;
			}

			AudioFrame *buf = bus->channels.write[k].buffer.ptrw();

			AudioFrame peak = AudioFrame(0, 0);

			float volume = Math::db_to_linear(bus->volume_db);

			if (solo_mode) {
				if (!bus->soloed) {
					volume = 0.0;
				}
			} else {
				if (bus->mute) {
					volume = 0.0;
				}
			}

			// Apply volume and compute peak.
			for (uint32_t j = 0; j < buffer_size; j++) {
				buf[j] *= volume;

				float l = Math::abs(buf[j].left);
				if (l > peak.left) {
					peak.left = l;
				}
				float r = Math::abs(buf[j].right);
				if (r > peak.right) {
					peak.right = r;
				}
			}

			bus->channels.write[k].peak_volume = AudioFrame(Math::linear_to_db(peak.left + AuSC::AUDIO_PEAK_OFFSET), Math::linear_to_db(peak.right + AuSC::AUDIO_PEAK_OFFSET));

			if (!bus->channels[k].used) {
				// See if any audio is contained, because channel was not used.

				if (MAX(peak.right, peak.left) > Math::db_to_linear(channel_disable_threshold_db)) {
					bus->channels.write[k].last_mix_with_audio = mix_frames;
				} else if (mix_frames - bus->channels[k].last_mix_with_audio > channel_disable_frames) {
					bus->channels.write[k].active = false;
					continue; //went inactive, don't mix.
				}
			}

			if (send) {
				// If not master bus, send.
				if (direct_gain_start == 0.0f && direct_gain_final == 0.0f) {
					continue; // Not heard directly.
				}
				AudioFrame *target_buf = thread_get_channel_mix_buffer(send->index_cache, k);

				if (full_direct_gain) {
					for (uint32_t j = 0; j < buffer_size; j++) {
						target_buf[j] += buf[j];
					}
				} else {
					for (uint32_t j = 0; j < buffer_size; j++) {
						target_buf[j] += buf[j] * Math::lerp(direct_gain_start, direct_gain_final, (float)j / buffer_size);
					}
				}
			}
		}

		if (!send) {
			// The device gets the buffer of the master bus. Its speakers need that buffer unchanged, so with them the device gets one of its own.
			master_output_used = _is_mixing_bus_speaker(bus->name, true);

			for (int k = 0; k < bus->channels.size(); k++) {
				const bool active = bus->channels[k].active;
				if (!master_output_used && (!active || full_direct_gain)) {
					continue;
				}
				AudioFrame *buf = bus->channels.write[k].buffer.ptrw();
				AudioFrame *output = master_output_used ? master_output.write[k].ptrw() : buf;
				for (uint32_t j = 0; j < buffer_size; j++) {
					output[j] = active ? buf[j] * Math::lerp(direct_gain_start, direct_gain_final, (float)j / buffer_size) : AudioFrame(0, 0);
				}
			}
		}

		if (send || master_output_used) {
			_mix_bus_speakers(bus, send);
		}
	}

	_silence_speakers_without_bus();
	for (TapSource &source : tap_sources) {
		source.tap->written.add(buffer_size);
	}

	mix_frames += buffer_size;
	to_mix = buffer_size;

	if (mixed_callback) {
		_call_mixed_callback();
	}
}

void AudioServer::_call_mixed_callback() {
	for (AudioFrame &frame : mixed_buffer) {
		frame = AudioFrame(0, 0);
	}
	const Bus *master = buses[0];
	for (int i = 0; i < master->channels.size(); i++) {
#ifdef DEBUG_ENABLED
		if (debug_mute) {
			break;
		}
#endif // DEBUG_ENABLED
		if (!master->channels[i].active) {
			continue;
		}
		// The front speakers stay as they are, all others join them 3 dB quieter. The second pair is center and LFE, and
		// the LFE is left out, as usual for two channels.
		const AudioFrame *buf = master->channels[i].buffer.ptr();
		for (uint32_t j = 0; j < buffer_size; j++) {
			if (i == 0) {
				mixed_buffer[j] = buf[j];
			} else {
				mixed_buffer[j] += (i == 1 ? AudioFrame(buf[j].left, buf[j].left) : buf[j]) * float(Math::SQRT12);
			}
		}
	}
	mixed_callback(mixed_userdata, mixed_buffer.ptr(), buffer_size);
}

void AudioServer::_mix_step_for_channel(AudioFrame *p_out_buf, AudioFrame *p_source_buf, AudioFrame p_vol_start, AudioFrame p_vol_final, float p_attenuation_filter_cutoff_hz, float p_highshelf_gain, AudioFilterSW::Processor *p_processor_l, AudioFilterSW::Processor *p_processor_r) {
	// TODO: In the future it could be nice to replace all of these hardcoded effects with something a bit cleaner and more flexible, but for now this is what we do to support 3D audio players.
	if (p_highshelf_gain != 0) {
		AudioFilterSW filter;
		filter.set_mode(AudioFilterSW::HIGHSHELF);
		filter.set_sampling_rate(AudioServer::get_singleton()->get_mix_rate());
		filter.set_cutoff(p_attenuation_filter_cutoff_hz);
		filter.set_resonance(1);
		filter.set_stages(1);
		filter.set_gain(p_highshelf_gain);

		ERR_FAIL_NULL(p_processor_l);
		ERR_FAIL_NULL(p_processor_r);

		bool is_just_started = p_vol_start.left == 0 && p_vol_start.right == 0;
		p_processor_l->set_filter(&filter, /* clear_history= */ is_just_started);
		p_processor_l->update_coeffs(buffer_size);
		p_processor_r->set_filter(&filter, /* clear_history= */ is_just_started);
		p_processor_r->update_coeffs(buffer_size);

		for (unsigned int frame_idx = 0; frame_idx < buffer_size; frame_idx++) {
			// TODO: Make lerp speed buffer-size-invariant if buffer_size ever becomes a project setting to avoid very small buffer sizes causing pops due to too-fast lerps.
			float lerp_param = (float)frame_idx / buffer_size;
			AudioFrame vol = p_vol_final * lerp_param + (1 - lerp_param) * p_vol_start;
			AudioFrame mixed = vol * p_source_buf[frame_idx];
			p_processor_l->process_one_interp(mixed.left);
			p_processor_r->process_one_interp(mixed.right);
			p_out_buf[frame_idx] += mixed;
		}

	} else {
		for (unsigned int frame_idx = 0; frame_idx < buffer_size; frame_idx++) {
			// TODO: Make lerp speed buffer-size-invariant if buffer_size ever becomes a project setting to avoid very small buffer sizes causing pops due to too-fast lerps.
			float lerp_param = (float)frame_idx / buffer_size;
			p_out_buf[frame_idx] += (p_vol_final * lerp_param + (1 - lerp_param) * p_vol_start) * p_source_buf[frame_idx];
		}
	}
}

bool AudioServer::_is_mixing_bus_speaker(const StringName &p_bus, bool p_include_fading_out) {
	for (const BusSpeaker *speaker : bus_speaker_list) {
		if (speaker->bus == p_bus && (speaker->mix_state == BusSpeaker::PLAYING || (p_include_fading_out && speaker->mix_state == BusSpeaker::FADE_OUT_TO_DELETION))) {
			return true;
		}
	}
	return false;
}

void AudioServer::_mix_bus_speakers(Bus *p_bus, const Bus *p_send) {
	bool bus_active = false;
	for (const Bus::Channel &channel : p_bus->channels) {
		bus_active = bus_active || channel.active;
	}

	// The one signal is the same for all speakers with the same side, so it is only mixed again for another side.
	AudioFrame *mono_buf = mix_buffer.ptrw();
	bool mono_valid = false;
	AuSE::StereoSide mono_side_start = AuSE::STEREO_SIDE_BOTH;
	AuSE::StereoSide mono_side_final = AuSE::STEREO_SIDE_BOTH;

	for (BusSpeaker *speaker : bus_speaker_list) {
		const BusSpeaker::State state = speaker->mix_state;
		if (state == BusSpeaker::AWAITING_DELETION || speaker->bus != p_bus->name) {
			continue;
		}

		// Make a copy, the main thread may replace the volumes at any time.
		SpeakerVolumes volumes = *speaker->volumes.load();
		const AuSE::StereoSide side_start = speaker->previous_stereo_side;
		const AuSE::StereoSide side_final = speaker->stereo_side.load();

		// In the editor speakers are silent, so previews sound as always.
		if (state == BusSpeaker::FADE_OUT_TO_DELETION || Engine::get_singleton()->is_editor_hint()) {
			for (AudioFrame &volume : volumes.volume) {
				volume = AudioFrame(0, 0);
			}
		}

		for (int k = 0; k < channel_count; k++) {
			const AudioFrame volume_start = speaker->previous_volumes.volume[k];
			const AudioFrame volume_final = volumes.volume[k];
			if (volume_start.left == 0 && volume_start.right == 0 && volume_final.left == 0 && volume_final.right == 0) {
				continue;
			}
			if (speaker->positioned ? !bus_active : !p_bus->channels[k].active) {
				continue; // Nothing to hear.
			}

			AudioFrame *source_buf = mono_buf;
			if (!speaker->positioned) {
				source_buf = p_bus->channels.write[k].buffer.ptrw();
			} else if (!mono_valid || mono_side_start != side_start || mono_side_final != side_final) {
				_mix_down_bus(p_bus, side_start, side_final, mono_buf);
				mono_valid = true;
				mono_side_start = side_start;
				mono_side_final = side_final;
			}

			AudioFrame *target_buf = p_send ? thread_get_channel_mix_buffer(p_send->index_cache, k) : master_output.write[k].ptrw();
			_mix_step_for_channel(target_buf, source_buf, volume_start, volume_final, volumes.attenuation_filter_cutoff_hz, volumes.highshelf_gain, &speaker->filter_process[k * 2], &speaker->filter_process[k * 2 + 1]);
		}

		speaker->previous_volumes = volumes;
		speaker->previous_stereo_side = side_final;
		if (state == BusSpeaker::FADE_OUT_TO_DELETION) {
			speaker->state.store(BusSpeaker::AWAITING_DELETION);
		}
	}
}

static AudioFrame _get_stereo_side_weights(AuSE::StereoSide p_side) {
	switch (p_side) {
		case AuSE::STEREO_SIDE_LEFT:
			return AudioFrame(1, 0);
		case AuSE::STEREO_SIDE_RIGHT:
			return AudioFrame(0, 1);
		case AuSE::STEREO_SIDE_BOTH:
			break;
	}
	return AudioFrame(0.5, 0.5);
}

void AudioServer::_mix_down_bus(Bus *p_bus, AuSE::StereoSide p_side_start, AuSE::StereoSide p_side_final, AudioFrame *r_buffer) const {
	for (uint32_t j = 0; j < buffer_size; j++) {
		r_buffer[j] = AudioFrame(0, 0);
	}

	// First all channels into left and right.
	for (int k = 0; k < p_bus->channels.size(); k++) {
		if (!p_bus->channels[k].active) {
			continue;
		}
		const AudioFrame *buf = p_bus->channels[k].buffer.ptr();
		if (k == 0) {
			for (uint32_t j = 0; j < buffer_size; j++) {
				r_buffer[j] += buf[j];
			}
		} else if (k == 1) {
			// Center on the left, bass on the right. A speaker feeds the bass by itself.
			for (uint32_t j = 0; j < buffer_size; j++) {
				r_buffer[j] += buf[j].left * SURROUND_DOWNMIX_GAIN;
			}
		} else {
			for (uint32_t j = 0; j < buffer_size; j++) {
				r_buffer[j] += buf[j] * SURROUND_DOWNMIX_GAIN;
			}
		}
	}

	// Then the wanted side into one signal.
	const AudioFrame weights_start = _get_stereo_side_weights(p_side_start);
	const AudioFrame weights_final = _get_stereo_side_weights(p_side_final);
	for (uint32_t j = 0; j < buffer_size; j++) {
		const AudioFrame weighted = r_buffer[j] * weights_start.lerp(weights_final, (float)j / buffer_size);
		const float mono = weighted.left + weighted.right;
		r_buffer[j] = AudioFrame(mono, mono);
	}
}

void AudioServer::_silence_speakers_without_bus() {
	for (BusSpeaker *speaker : bus_speaker_list) {
		if (bus_map.has(speaker->bus)) {
			continue;
		}
		// Fades in when a bus gets this name.
		for (AudioFrame &volume : speaker->previous_volumes.volume) {
			volume = AudioFrame(0, 0);
		}
		if (speaker->mix_state == BusSpeaker::FADE_OUT_TO_DELETION) {
			speaker->state.store(BusSpeaker::AWAITING_DELETION);
		}
	}
}

void AudioServer::_resize_master_output() {
	master_output.resize(channel_count);
	for (int i = 0; i < channel_count; i++) {
		master_output.write[i].resize(buffer_size);
	}
}

AudioServer::AudioStreamPlaybackListNode *AudioServer::_find_playback_list_node(Ref<AudioStreamPlayback> p_playback) {
	for (AudioStreamPlaybackListNode *playback_list_node : playback_list) {
		if (playback_list_node->stream_playback == p_playback) {
			return playback_list_node;
		}
	}
	return nullptr;
}

void AudioServer::_delete_stream_playback(Ref<AudioStreamPlayback> p_playback) {
	ERR_FAIL_COND(p_playback.is_null());
	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (playback_node) {
		_delete_stream_playback_list_node(playback_node);
	}
}

void AudioServer::_set_output_driver_sleep(bool p_enable) {
	AudioDriver *driver = AudioDriver::get_singleton();
	if (!driver) {
		return;
	}

	if (!driver->can_output_device_sleep() || output_driver_sleeping == p_enable) {
		return;
	}

	if (driver->set_output_device_sleep(p_enable)) {
		output_driver_sleeping = p_enable;
	}
}

void AudioServer::_delete_stream_playback_list_node(AudioStreamPlaybackListNode *p_playback_node) {
	if (!p_playback_node->removed_from_playback_list.set_if_clear()) {
		return;
	}

	int32_t previous_stream_count = playback_stream_count.postdecrement();
	if (previous_stream_count <= 0) {
		playback_stream_count.set(0);
		ERR_PRINT("AudioServer playback stream counter underflowed.");
	}

	// Remove the playback from the list, registering a destructor to be run on the main thread.
	playback_list.erase(p_playback_node, [](AudioStreamPlaybackListNode *p) {
		delete p->prev_bus_details;
		delete p->bus_details.load();
		p->stream_playback.unref();
		delete p;
	});
}

bool AudioServer::thread_has_channel_mix_buffer(int p_bus, int p_buffer) const {
	if (p_bus < 0 || p_bus >= buses.size()) {
		return false;
	}
	if (p_buffer < 0 || p_buffer >= buses[p_bus]->channels.size()) {
		return false;
	}
	return true;
}

AudioFrame *AudioServer::thread_get_channel_mix_buffer(int p_bus, int p_buffer) {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), nullptr);
	ERR_FAIL_INDEX_V(p_buffer, buses[p_bus]->channels.size(), nullptr);

	AudioFrame *data = buses.write[p_bus]->channels.write[p_buffer].buffer.ptrw();

	if (!buses[p_bus]->channels[p_buffer].used) {
		buses.write[p_bus]->channels.write[p_buffer].used = true;
		buses.write[p_bus]->channels.write[p_buffer].active = true;
		buses.write[p_bus]->channels.write[p_buffer].last_mix_with_audio = mix_frames;
		for (uint32_t i = 0; i < buffer_size; i++) {
			data[i] = AudioFrame(0, 0);
		}
	}

	return data;
}

int AudioServer::thread_get_mix_buffer_size() const {
	return buffer_size;
}

int AudioServer::thread_find_bus_index(const StringName &p_name) {
	if (bus_map.has(p_name)) {
		return bus_map[p_name]->index_cache;
	} else {
		return 0;
	}
}

#ifdef DEBUG_ENABLED
void AudioServer::set_debug_mute(bool p_mute) {
	debug_mute = p_mute;
}

bool AudioServer::get_debug_mute() const {
	return debug_mute;
}
#endif // DEBUG_ENABLED

void AudioServer::set_bus_count(int p_count) {
	ERR_FAIL_COND(p_count < 1);
	ERR_FAIL_INDEX(p_count, 256);

	MARK_EDITED

	lock();
	int cb = buses.size();

	if (p_count < buses.size()) {
		for (int i = p_count; i < buses.size(); i++) {
			bus_map.erase(buses[i]->name);
			memdelete(buses[i]);
		}
	}

	buses.resize(p_count);

	for (int i = cb; i < buses.size(); i++) {
		String attempt = "New Bus";
		int attempts = 1;
		while (true) {
			bool name_free = true;
			for (int j = 0; j < i; j++) {
				if (buses[j]->name == attempt) {
					name_free = false;
					break;
				}
			}

			if (!name_free) {
				attempts++;
				attempt = "New Bus " + itos(attempts);
			} else {
				break;
			}
		}

		buses.write[i] = memnew(Bus);
		buses.write[i]->channels.resize(channel_count);
		for (int j = 0; j < channel_count; j++) {
			buses.write[i]->channels.write[j].buffer.resize(buffer_size);
		}
		buses[i]->name = attempt;
		buses[i]->solo = false;
		buses[i]->mute = false;
		buses[i]->bypass = false;
		buses[i]->volume_db = 0;
		if (i > 0) {
			buses[i]->send = SceneStringName(Master);
		}

		bus_map[attempt] = buses[i];
	}

	unlock();

	AudioDriver::get_singleton()->set_sample_bus_count(p_count);

	emit_signal(SNAME("bus_layout_changed"));
}

void AudioServer::remove_bus(int p_index) {
	ERR_FAIL_INDEX(p_index, buses.size());
	ERR_FAIL_COND(p_index == 0);

	MARK_EDITED

	lock();
	bus_map.erase(buses[p_index]->name);
	memdelete(buses[p_index]);
	buses.remove_at(p_index);
	unlock();

	AudioDriver::get_singleton()->remove_sample_bus(p_index);

	emit_signal(SNAME("bus_layout_changed"));
}

void AudioServer::add_bus(int p_at_pos) {
	MARK_EDITED

	if (p_at_pos >= buses.size()) {
		p_at_pos = -1;
	} else if (p_at_pos == 0) {
		if (buses.size() > 1) {
			p_at_pos = 1;
		} else {
			p_at_pos = -1;
		}
	}

	String attempt = "New Bus";
	int attempts = 1;
	while (true) {
		bool name_free = true;
		for (int j = 0; j < buses.size(); j++) {
			if (buses[j]->name == attempt) {
				name_free = false;
				break;
			}
		}

		if (!name_free) {
			attempts++;
			attempt = "New Bus " + itos(attempts);
		} else {
			break;
		}
	}

	lock(); // Also for `channel_count`, which the audio thread changes with the output device.
	Bus *bus = memnew(Bus);
	bus->channels.resize(channel_count);
	for (int j = 0; j < channel_count; j++) {
		bus->channels.write[j].buffer.resize(buffer_size);
	}
	bus->name = attempt;
	bus->solo = false;
	bus->mute = false;
	bus->bypass = false;
	bus->volume_db = 0;

	bus_map[attempt] = bus;

	if (p_at_pos == -1) {
		p_at_pos = buses.size();
		buses.push_back(bus);
	} else {
		buses.insert(p_at_pos, bus);
	}
	unlock();

	AudioDriver::get_singleton()->add_sample_bus(p_at_pos);

	emit_signal(SNAME("bus_layout_changed"));
}

void AudioServer::move_bus(int p_bus, int p_to_pos) {
	ERR_FAIL_COND(p_bus < 1 || p_bus >= buses.size());
	ERR_FAIL_COND(p_to_pos != -1 && (p_to_pos < 1 || p_to_pos > buses.size()));

	MARK_EDITED

	if (p_bus == p_to_pos) {
		return;
	}

	lock();
	Bus *bus = buses[p_bus];
	buses.remove_at(p_bus);

	if (p_to_pos == -1) {
		buses.push_back(bus);
	} else if (p_to_pos < p_bus) {
		buses.insert(p_to_pos, bus);
	} else {
		buses.insert(p_to_pos - 1, bus);
	}
	unlock();

	AudioDriver::get_singleton()->move_sample_bus(p_bus, p_to_pos);

	emit_signal(SNAME("bus_layout_changed"));
}

int AudioServer::get_bus_count() const {
	return buses.size();
}

void AudioServer::set_bus_name(int p_bus, const String &p_name) {
	ERR_FAIL_INDEX(p_bus, buses.size());
	if (p_bus == 0 && p_name != "Master") {
		return; // Bus 0 is always "Master".
	}

	MARK_EDITED

	lock();

	StringName old_name = buses[p_bus]->name;

	if (old_name == p_name) {
		unlock();
		return;
	}

	String attempt = p_name;
	int attempts = 1;

	while (true) {
		bool name_free = true;
		for (int i = 0; i < buses.size(); i++) {
			if (buses[i]->name == attempt) {
				name_free = false;
				break;
			}
		}

		if (name_free) {
			break;
		}

		attempts++;
		attempt = p_name + " " + itos(attempts);
	}
	bus_map.erase(old_name);
	buses[p_bus]->name = attempt;
	bus_map[attempt] = buses[p_bus];
	unlock();

	emit_signal(SNAME("bus_renamed"), p_bus, old_name, attempt);
}

String AudioServer::get_bus_name(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), String());
	return buses[p_bus]->name;
}

int AudioServer::get_bus_index(const StringName &p_bus_name) const {
	for (int i = 0; i < buses.size(); ++i) {
		if (buses[i]->name == p_bus_name) {
			return i;
		}
	}
	return -1;
}

void AudioServer::set_bus_volume_db(int p_bus, float p_volume_db) {
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	buses[p_bus]->volume_db = p_volume_db;

	AudioDriver::get_singleton()->set_sample_bus_volume_db(p_bus, p_volume_db);
}

float AudioServer::get_bus_volume_db(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), 0);
	return buses[p_bus]->volume_db;
}

void AudioServer::set_bus_volume_linear(int p_bus, float p_volume_linear) {
	set_bus_volume_db(p_bus, Math::linear_to_db(p_volume_linear));
}

float AudioServer::get_bus_volume_linear(int p_bus) const {
	return Math::db_to_linear(get_bus_volume_db(p_bus));
}

int AudioServer::get_bus_channels(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), 0);
	return buses[p_bus]->channels.size();
}

void AudioServer::set_bus_send(int p_bus, const StringName &p_send) {
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	lock();
	buses[p_bus]->send = p_send;
	unlock();

	AudioDriver::get_singleton()->set_sample_bus_send(p_bus, p_send);
}

StringName AudioServer::get_bus_send(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), StringName());
	return buses[p_bus]->send;
}

void AudioServer::set_bus_solo(int p_bus, bool p_enable) {
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	buses[p_bus]->solo = p_enable;

	AudioDriver::get_singleton()->set_sample_bus_solo(p_bus, p_enable);
}

bool AudioServer::is_bus_solo(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), false);

	return buses[p_bus]->solo;
}

void AudioServer::set_bus_mute(int p_bus, bool p_enable) {
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	buses[p_bus]->mute = p_enable;

	AudioDriver::get_singleton()->set_sample_bus_mute(p_bus, p_enable);
}

bool AudioServer::is_bus_mute(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), false);

	return buses[p_bus]->mute;
}

void AudioServer::set_bus_bypass_effects(int p_bus, bool p_enable) {
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	buses[p_bus]->bypass = p_enable;
}

bool AudioServer::is_bus_bypassing_effects(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), false);

	return buses[p_bus]->bypass;
}

void AudioServer::set_bus_output_mode(int p_bus, AuSE::BusOutputMode p_mode) {
	ERR_FAIL_INDEX(p_bus, buses.size());
	ERR_FAIL_INDEX(int(p_mode), AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY + 1);

	MARK_EDITED

	if (buses[p_bus]->output.output_mode == p_mode) {
		return;
	}
	buses[p_bus]->output.output_mode = p_mode;
	// No `bus_layout_changed`: it would reset the values of AudioBusSettings and rebuild the audio panel.
	emit_signal(SNAME("bus_output_mode_changed"), p_bus, p_mode);
}

AuSE::BusOutputMode AudioServer::get_bus_output_mode(int p_bus) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), AuSE::BUS_OUTPUT_MODE_AUTO);

	return buses[p_bus]->output.output_mode;
}

float AudioServer::_get_target_direct_gain(const Bus *p_bus) {
	// In the editor every bus is heard directly, so previews always sound.
	if (Engine::get_singleton()->is_editor_hint()) {
		return 1.0f;
	}
	switch (p_bus->output.output_mode.load()) {
		case AuSE::BUS_OUTPUT_MODE_AUTO:
			// Volume and distance do not count: out of range of all speakers it is silent.
			return _is_mixing_bus_speaker(p_bus->name, false) ? 0.0f : 1.0f;
		case AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS:
			return 1.0f;
		case AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY:
			return 0.0f;
	}
	return 1.0f;
}

AudioServer::BusSpeaker *AudioServer::add_bus_speaker(const StringName &p_bus, bool p_positioned, const SpeakerVolumes &p_volumes, AuSE::StereoSide p_stereo_side) {
	ERR_FAIL_INDEX_V(int(p_stereo_side), AuSE::STEREO_SIDE_RIGHT + 1, nullptr);

	if (p_bus == SceneStringName(Master)) {
		lock(); // Also for the question: the audio thread resizes it with the output device.
		if (master_output.is_empty()) {
			_resize_master_output();
		}
		unlock();
	}

	BusSpeaker *speaker = memnew(BusSpeaker);
	speaker->bus = p_bus;
	speaker->positioned = p_positioned;
	speaker->volumes.store(memnew(SpeakerVolumes(p_volumes)));
	speaker->stereo_side.store(p_stereo_side);
	speaker->previous_stereo_side = p_stereo_side;
	bus_speaker_list.insert(speaker);
	return speaker;
}

void AudioServer::set_bus_speaker_volumes(BusSpeaker *p_speaker, const SpeakerVolumes &p_volumes) {
	ERR_FAIL_NULL(p_speaker);

	// The audio thread may still copy the old volumes, so they are freed later.
	speaker_volumes_graveyard.insert(p_speaker->volumes.exchange(memnew(SpeakerVolumes(p_volumes))));
}

void AudioServer::set_bus_speaker_stereo_side(BusSpeaker *p_speaker, AuSE::StereoSide p_stereo_side) {
	ERR_FAIL_NULL(p_speaker);
	ERR_FAIL_INDEX(int(p_stereo_side), AuSE::STEREO_SIDE_RIGHT + 1);

	p_speaker->stereo_side.store(p_stereo_side);
}

void AudioServer::remove_bus_speaker(BusSpeaker *p_speaker) {
	ERR_FAIL_NULL(p_speaker);

	// The audio thread fades it out, then `_cleanup_lists()` frees it.
	p_speaker->removed_msec = OS::get_singleton()->get_ticks_msec();
	p_speaker->state.store(BusSpeaker::FADE_OUT_TO_DELETION);
}

int AudioServer::get_bus_speaker_count() {
	int count = 0;
	for ([[maybe_unused]] const BusSpeaker *speaker : bus_speaker_list) {
		count++;
	}
	return count;
}

bool AudioServer::is_bus_streamed(const StringName &p_bus) {
	// In the editor every bus is heard directly.
	if (Engine::get_singleton()->is_editor_hint()) {
		return false;
	}
	int index = MAX(get_bus_index(p_bus), 0); // Players on a missing bus play on `Master`.
	while (true) {
		const Bus *bus = buses[index];
		if (bus->output.output_mode != AuSE::BUS_OUTPUT_MODE_AUTO) {
			return true;
		}
		for (const BusSpeaker *speaker : bus_speaker_list) {
			if (speaker->bus == bus->name && speaker->state.load() == BusSpeaker::PLAYING) {
				return true;
			}
		}
		if (index == 0) {
			return false;
		}
		// The same way as in the mixer: a missing or invalid send goes to `Master`.
		const int send = get_bus_index(bus->send);
		index = send < index ? MAX(send, 0) : 0;
	}
}

bool AudioServer::is_playback_streamed(const Ref<AudioStreamPlayback> &p_playback) {
	const AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return false;
	}
	const AudioStreamPlaybackBusDetails *bus_details = playback_node->bus_details.load();
	for (int i = 0; i < AuSC::MAX_BUSES_PER_PLAYBACK; i++) {
		if (bus_details->bus_active[i] && is_bus_streamed(bus_details->bus[i])) {
			return true;
		}
	}
	return false;
}

void AudioServer::_update_bus_effects(int p_bus) {
	for (int i = 0; i < buses[p_bus]->channels.size(); i++) {
		buses.write[p_bus]->channels.write[i].effect_instances.resize(buses[p_bus]->effects.size());
		for (int j = 0; j < buses[p_bus]->effects.size(); j++) {
			Ref<AudioEffectInstance> fx = buses.write[p_bus]->effects.write[j].effect->instantiate();
			if (Object::cast_to<AudioEffectCompressorInstance>(*fx)) {
				Object::cast_to<AudioEffectCompressorInstance>(*fx)->set_current_channel(i);
			}
			buses.write[p_bus]->channels.write[i].effect_instances.write[j] = fx;
		}
	}
}

void AudioServer::add_bus_effect(int p_bus, const Ref<AudioEffect> &p_effect, int p_at_pos) {
	ERR_FAIL_COND(p_effect.is_null());
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	lock();

	Bus::Effect fx;
	fx.effect = p_effect;
	//fx.instance=p_effect->instantiate();
	fx.enabled = true;
#ifdef DEBUG_ENABLED
	fx.prof_time = 0;
#endif

	if (p_at_pos >= buses[p_bus]->effects.size() || p_at_pos < 0) {
		buses[p_bus]->effects.push_back(fx);
	} else {
		buses[p_bus]->effects.insert(p_at_pos, fx);
	}

	_update_bus_effects(p_bus);

	unlock();
}

void AudioServer::remove_bus_effect(int p_bus, int p_effect) {
	ERR_FAIL_INDEX(p_bus, buses.size());

	MARK_EDITED

	lock();

	buses[p_bus]->effects.remove_at(p_effect);
	_update_bus_effects(p_bus);

	unlock();
}

int AudioServer::get_bus_effect_count(int p_bus) {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), 0);

	return buses[p_bus]->effects.size();
}

Ref<AudioEffectInstance> AudioServer::get_bus_effect_instance(int p_bus, int p_effect, int p_channel) {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), Ref<AudioEffectInstance>());
	ERR_FAIL_INDEX_V(p_effect, buses[p_bus]->effects.size(), Ref<AudioEffectInstance>());
	ERR_FAIL_INDEX_V(p_channel, buses[p_bus]->channels.size(), Ref<AudioEffectInstance>());

	return buses[p_bus]->channels[p_channel].effect_instances[p_effect];
}

Ref<AudioEffect> AudioServer::get_bus_effect(int p_bus, int p_effect) {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), Ref<AudioEffect>());
	ERR_FAIL_INDEX_V(p_effect, buses[p_bus]->effects.size(), Ref<AudioEffect>());

	return buses[p_bus]->effects[p_effect].effect;
}

void AudioServer::swap_bus_effects(int p_bus, int p_effect, int p_by_effect) {
	ERR_FAIL_INDEX(p_bus, buses.size());
	ERR_FAIL_INDEX(p_effect, buses[p_bus]->effects.size());
	ERR_FAIL_INDEX(p_by_effect, buses[p_bus]->effects.size());

	MARK_EDITED

	lock();
	SWAP(buses.write[p_bus]->effects.write[p_effect], buses.write[p_bus]->effects.write[p_by_effect]);
	_update_bus_effects(p_bus);
	unlock();
}

void AudioServer::set_bus_effect_enabled(int p_bus, int p_effect, bool p_enabled) {
	ERR_FAIL_INDEX(p_bus, buses.size());
	ERR_FAIL_INDEX(p_effect, buses[p_bus]->effects.size());

	MARK_EDITED

	lock();
	buses.write[p_bus]->effects.write[p_effect].enabled = p_enabled;
	unlock();
}

bool AudioServer::is_bus_effect_enabled(int p_bus, int p_effect) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), false);
	ERR_FAIL_INDEX_V(p_effect, buses[p_bus]->effects.size(), false);
	return buses[p_bus]->effects[p_effect].enabled;
}

float AudioServer::get_bus_peak_volume_left_db(int p_bus, int p_channel) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), 0);
	ERR_FAIL_INDEX_V(p_channel, buses[p_bus]->channels.size(), 0);

	return buses[p_bus]->channels[p_channel].peak_volume.left;
}

float AudioServer::get_bus_peak_volume_right_db(int p_bus, int p_channel) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), 0);
	ERR_FAIL_INDEX_V(p_channel, buses[p_bus]->channels.size(), 0);

	return buses[p_bus]->channels[p_channel].peak_volume.right;
}

bool AudioServer::is_bus_channel_active(int p_bus, int p_channel) const {
	ERR_FAIL_INDEX_V(p_bus, buses.size(), false);
	ERR_FAIL_INDEX_V(p_channel, buses[p_bus]->channels.size(), false);

	return buses[p_bus]->channels[p_channel].active;
}

void AudioServer::set_playback_speed_scale(float p_scale) {
	ERR_FAIL_COND(p_scale <= 0);

	playback_speed_scale = p_scale;
}

float AudioServer::get_playback_speed_scale() const {
	return playback_speed_scale;
}

void AudioServer::start_playback_stream(Ref<AudioStreamPlayback> p_playback, const StringName &p_bus, Vector<AudioFrame> p_volume_db_vector, float p_start_time, float p_pitch_scale, bool p_paused) {
	ERR_FAIL_COND(p_playback.is_null());

	HashMap<StringName, Vector<AudioFrame>> map;
	map[p_bus] = p_volume_db_vector;

	start_playback_stream(p_playback, map, p_start_time, p_pitch_scale, 0, 0, p_paused);
}

void AudioServer::start_playback_stream(Ref<AudioStreamPlayback> p_playback, const HashMap<StringName, Vector<AudioFrame>> &p_bus_volumes, float p_start_time, float p_pitch_scale, float p_highshelf_gain, float p_attenuation_cutoff_hz, bool p_paused) {
	ERR_FAIL_COND(p_playback.is_null());

	AudioStreamPlaybackListNode *playback_node = new AudioStreamPlaybackListNode();
	playback_node->stream_playback = p_playback;
	playback_node->stream_playback->start(p_start_time);

	AudioStreamPlaybackBusDetails *new_bus_details = new AudioStreamPlaybackBusDetails();
	int idx = 0;
	for (KeyValue<StringName, Vector<AudioFrame>> pair : p_bus_volumes) {
		if (pair.value.size() < channel_count || pair.value.size() != AuSC::MAX_CHANNELS_PER_BUS) {
			delete playback_node;
			delete new_bus_details;
			ERR_FAIL();
		}

		new_bus_details->bus_active[idx] = true;
		new_bus_details->bus[idx] = pair.key;
		for (int channel_idx = 0; channel_idx < AuSC::MAX_CHANNELS_PER_BUS; channel_idx++) {
			new_bus_details->volume[idx][channel_idx] = pair.value[channel_idx];
		}
		idx++;
	}
	playback_node->bus_details.store(new_bus_details);
	playback_node->prev_bus_details = new AudioStreamPlaybackBusDetails();

	playback_node->pitch_scale.set(p_pitch_scale);
	playback_node->highshelf_gain.set(p_highshelf_gain);
	playback_node->attenuation_filter_cutoff_hz.set(p_attenuation_cutoff_hz);

	memset(playback_node->prev_bus_details->volume, 0, sizeof(playback_node->prev_bus_details->volume));

	for (AudioFrame &frame : playback_node->lookahead) {
		frame = AudioFrame(0, 0);
	}

	playback_node->state.store(p_paused ? AudioStreamPlaybackListNode::PAUSED : AudioStreamPlaybackListNode::PLAYING);

	playback_list.insert(playback_node);
	playback_stream_count.increment();
	playback_stream_idle_since_msec = 0;
	_set_output_driver_sleep(false);
}

void AudioServer::stop_playback_stream(Ref<AudioStreamPlayback> p_playback) {
	ERR_FAIL_COND(p_playback.is_null());

	// Handle sample playback.
	if (p_playback->get_is_sample()) {
		if (p_playback->get_sample_playback().is_valid()) {
			AudioServer::get_singleton()->stop_sample_playback(p_playback->get_sample_playback());
		} else {
			// Truely (#926): the audio thread removes ended streams under this lock. Two removals of neighbors at once could
			// leave one of them linked in the list, where it is used after it is freed.
			lock();
			_delete_stream_playback(p_playback);
			unlock();
		}
		return;
	}

	if (!p_playback->is_playing()) {
		p_playback->stop();
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}

	AudioStreamPlaybackListNode::PlaybackState new_state, old_state;
	do {
		old_state = playback_node->state.load();
		if (old_state == AudioStreamPlaybackListNode::AWAITING_DELETION) {
			break; // Don't fade out again.
		}
		new_state = AudioStreamPlaybackListNode::FADE_OUT_TO_DELETION;

	} while (!playback_node->state.compare_exchange_strong(old_state, new_state));
}

void AudioServer::set_playback_bus_exclusive(Ref<AudioStreamPlayback> p_playback, const StringName &p_bus, Vector<AudioFrame> p_volumes) {
	ERR_FAIL_COND(p_volumes.size() != AuSC::MAX_CHANNELS_PER_BUS);

	HashMap<StringName, Vector<AudioFrame>> map;
	map[p_bus] = p_volumes;

	set_playback_bus_volumes_linear(p_playback, map);
}

void AudioServer::set_playback_bus_volumes_linear(Ref<AudioStreamPlayback> p_playback, const HashMap<StringName, Vector<AudioFrame>> &p_bus_volumes) {
	ERR_FAIL_COND(p_bus_volumes.size() > AuSC::MAX_BUSES_PER_PLAYBACK);

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		Ref<AudioSamplePlayback> sample_playback = p_playback->get_sample_playback();
		AudioDriver::get_singleton()->set_sample_playback_bus_volumes_linear(sample_playback, p_bus_volumes);
		// The list node gets them only if the sample goes on as a stream. The volumes are shared here, not copied.
		sample_playback->last_bus_volumes.clear();
		for (const KeyValue<StringName, Vector<AudioFrame>> &pair : p_bus_volumes) {
			sample_playback->last_bus_volumes.push_back({ pair.key, pair.value });
		}
		return;
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}
	AudioStreamPlaybackBusDetails *old_bus_details, *new_bus_details = new AudioStreamPlaybackBusDetails();

	int idx = 0;
	for (KeyValue<StringName, Vector<AudioFrame>> pair : p_bus_volumes) {
		if (idx >= AuSC::MAX_BUSES_PER_PLAYBACK) {
			break;
		}
		if (pair.value.size() < channel_count || pair.value.size() != AuSC::MAX_CHANNELS_PER_BUS) {
			delete new_bus_details;
			ERR_FAIL();
		}

		new_bus_details->bus_active[idx] = true;
		new_bus_details->bus[idx] = pair.key;
		for (int channel_idx = 0; channel_idx < AuSC::MAX_CHANNELS_PER_BUS; channel_idx++) {
			new_bus_details->volume[idx][channel_idx] = pair.value[channel_idx];
		}
		idx++;
	}

	do {
		old_bus_details = playback_node->bus_details.load();
	} while (!playback_node->bus_details.compare_exchange_strong(old_bus_details, new_bus_details));

	bus_details_graveyard.insert(old_bus_details);
}

void AudioServer::set_playback_all_bus_volumes_linear(Ref<AudioStreamPlayback> p_playback, Vector<AudioFrame> p_volumes) {
	ERR_FAIL_COND(p_playback.is_null());
	ERR_FAIL_COND(p_volumes.size() != AuSC::MAX_CHANNELS_PER_BUS);

	HashMap<StringName, Vector<AudioFrame>> map;

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}
	for (int bus_idx = 0; bus_idx < AuSC::MAX_BUSES_PER_PLAYBACK; bus_idx++) {
		if (playback_node->bus_details.load()->bus_active[bus_idx]) {
			map[playback_node->bus_details.load()->bus[bus_idx]] = p_volumes;
		}
	}

	set_playback_bus_volumes_linear(p_playback, map);
}

void AudioServer::set_playback_pitch_scale(Ref<AudioStreamPlayback> p_playback, float p_pitch_scale) {
	ERR_FAIL_COND(p_playback.is_null());

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		Ref<AudioSamplePlayback> sample_playback = p_playback->get_sample_playback();
		AudioServer::get_singleton()->update_sample_playback_pitch_scale(sample_playback, p_pitch_scale);
		sample_playback->pitch_scale = p_pitch_scale; // The list node gets it only if the sample goes on as a stream.
		return;
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}

	playback_node->pitch_scale.set(p_pitch_scale);
}

void AudioServer::set_playback_paused(Ref<AudioStreamPlayback> p_playback, bool p_paused) {
	ERR_FAIL_COND(p_playback.is_null());

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}

	AudioStreamPlaybackListNode::PlaybackState new_state, old_state;
	do {
		old_state = playback_node->state.load();
		new_state = p_paused ? AudioStreamPlaybackListNode::FADE_OUT_TO_PAUSE : AudioStreamPlaybackListNode::PLAYING;
		if (!p_paused && old_state == AudioStreamPlaybackListNode::PLAYING) {
			return; // No-op.
		}
		if (p_paused && (old_state == AudioStreamPlaybackListNode::PAUSED || old_state == AudioStreamPlaybackListNode::FADE_OUT_TO_PAUSE)) {
			return; // No-op.
		}

	} while (!playback_node->state.compare_exchange_strong(old_state, new_state));
}

void AudioServer::set_playback_highshelf_params(Ref<AudioStreamPlayback> p_playback, float p_gain, float p_attenuation_cutoff_hz) {
	ERR_FAIL_COND(p_playback.is_null());

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return;
	}

	playback_node->attenuation_filter_cutoff_hz.set(p_attenuation_cutoff_hz);
	playback_node->highshelf_gain.set(p_gain);
}

bool AudioServer::is_playback_active(Ref<AudioStreamPlayback> p_playback) {
	ERR_FAIL_COND_V(p_playback.is_null(), false);

	if (p_playback->get_is_sample()) {
		if (p_playback->get_sample_playback().is_valid()) {
			return _has_sample_playback(p_playback->get_sample_playback());
		} else {
			return false;
		}
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return false;
	}

	return playback_node->state.load() == AudioStreamPlaybackListNode::PLAYING;
}

float AudioServer::get_playback_position(Ref<AudioStreamPlayback> p_playback) {
	ERR_FAIL_COND_V(p_playback.is_null(), 0);

	// Samples.
	if (p_playback->get_is_sample() && p_playback->get_sample_playback().is_valid()) {
		Ref<AudioSamplePlayback> sample_playback = p_playback->get_sample_playback();
		return AudioServer::get_singleton()->get_sample_playback_position(sample_playback);
	}

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return 0;
	}

	return playback_node->stream_playback->get_playback_position();
}

bool AudioServer::is_playback_paused(Ref<AudioStreamPlayback> p_playback) {
	ERR_FAIL_COND_V(p_playback.is_null(), false);

	AudioStreamPlaybackListNode *playback_node = _find_playback_list_node(p_playback);
	if (!playback_node) {
		return false;
	}

	return playback_node->state.load() == AudioStreamPlaybackListNode::PAUSED || playback_node->state.load() == AudioStreamPlaybackListNode::FADE_OUT_TO_PAUSE;
}

uint64_t AudioServer::get_mix_count() const {
	return mix_count;
}

uint64_t AudioServer::get_mixed_frames() const {
	return mix_frames;
}

String AudioServer::get_driver_name() const {
	return AudioDriver::get_singleton()->get_name();
}

void AudioServer::notify_listener_changed() {
	for (CallbackItem *ci : listener_changed_callback_list) {
		ci->callback(ci->userdata);
	}
}

void AudioServer::init_channels_and_buffers() {
	channel_count = get_channel_count();
	temp_buffer.resize(channel_count);
	mix_buffer.resize(buffer_size + AuSC::LOOKAHEAD_BUFFER_SIZE);
	mixed_buffer.resize(buffer_size);

	for (int i = 0; i < temp_buffer.size(); i++) {
		temp_buffer.write[i].resize(buffer_size);
	}

	for (int i = 0; i < buses.size(); i++) {
		buses[i]->channels.resize(channel_count);
		for (int j = 0; j < channel_count; j++) {
			buses.write[i]->channels.write[j].buffer.resize(buffer_size);
		}
		_update_bus_effects(i);
	}

	if (!master_output.is_empty()) {
		_resize_master_output();
	}
}

void AudioServer::init() {
	channel_disable_threshold_db = GLOBAL_DEF_RST(PropertyInfo(Variant::FLOAT, "audio/buses/channel_disable_threshold_db", PROPERTY_HINT_RANGE, "-80,0,0.1,suffix:dB"), -60.0);
	channel_disable_frames = float(GLOBAL_DEF_RST(PropertyInfo(Variant::FLOAT, "audio/buses/channel_disable_time", PROPERTY_HINT_RANGE, "0,5,0.01,or_greater"), 2.0)) * get_mix_rate();
	// TODO: Buffer size is hardcoded for now. This would be really nice to have as a project setting because currently it limits audio latency to an absolute minimum of 11ms with default mix rate, but there's some additional work required to make that happen. See TODOs in `_mix_step_for_channel`.
	// When this becomes a project setting, it should be specified in milliseconds rather than raw sample count, because 512 samples at 192khz is shorter than it is at 48khz, for example.
	buffer_size = 512;

	init_channels_and_buffers();

	mix_count = 0;
	set_bus_count(1);
	set_bus_name(0, "Master");

	if (AudioDriver::get_singleton()) {
		AudioDriver::get_singleton()->start();
		AudioDriver::get_singleton()->set_sample_bus_count(1);
	}

#ifdef TOOLS_ENABLED
	set_edited(false); //avoid editors from thinking this was edited
#endif

	GLOBAL_DEF_RST(PropertyInfo(Variant::INT, "audio/video/video_delay_compensation_ms", PROPERTY_HINT_RANGE, "-1000,1000,1,suffix:ms"), 0);
}

void AudioServer::update() {
#ifdef DEBUG_ENABLED
	if (EngineDebugger::is_profiling(SNAME("servers"))) {
		// Driver time includes server time + effects times
		// Server time includes effects times
		uint64_t driver_time = AudioDriver::get_singleton()->get_profiling_time();
		uint64_t server_time = prof_time.get();

		// Subtract the server time from the driver time
		if (driver_time > server_time) {
			driver_time -= server_time;
		}

		Array values;

		for (int i = buses.size() - 1; i >= 0; i--) {
			Bus *bus = buses[i];
			if (bus->bypass) {
				continue;
			}

			for (int j = 0; j < bus->effects.size(); j++) {
				if (!bus->effects[j].enabled) {
					continue;
				}

				values.push_back(String(bus->name) + bus->effects[j].effect->get_name());
				values.push_back(USEC_TO_SEC(bus->effects[j].prof_time));

				// Subtract the effect time from the driver and server times
				if (driver_time > bus->effects[j].prof_time) {
					driver_time -= bus->effects[j].prof_time;
				}
				if (server_time > bus->effects[j].prof_time) {
					server_time -= bus->effects[j].prof_time;
				}
			}
		}

		values.push_back("audio_server");
		values.push_back(USEC_TO_SEC(server_time));
		values.push_back("audio_driver");
		values.push_back(USEC_TO_SEC(driver_time));

		values.push_front("audio_thread");
		EngineDebugger::profiler_add_frame_data("servers", values);
	}

	// Reset profiling times
	for (int i = buses.size() - 1; i >= 0; i--) {
		Bus *bus = buses[i];
		if (bus->bypass) {
			continue;
		}

		for (int j = 0; j < bus->effects.size(); j++) {
			if (!bus->effects[j].enabled) {
				continue;
			}

			bus->effects.write[j].prof_time = 0;
		}
	}

	AudioDriver::get_singleton()->reset_profiling_time();
	prof_time.set(0);
#endif

	for (CallbackItem *ci : update_callback_list) {
		ci->callback(ci->userdata);
	}

	_continue_samples_as_streams();

	int playing_mix_callbacks = 0;
	for (CallbackItem *ci : mix_callback_list) {
		if (ci->is_playing) {
			playing_mix_callbacks++;
		}
	}

	if (AudioDriver::get_singleton()->can_output_device_sleep()) {
		if (playback_stream_count.get() == 0 && playing_mix_callbacks == 0) {
			uint64_t now_msec = OS::get_singleton()->get_ticks_msec();
			if (playback_stream_idle_since_msec == 0) {
				playback_stream_idle_since_msec = now_msec;
			} else if (now_msec - playback_stream_idle_since_msec >= AUDIO_DRIVER_SLEEP_DELAY_MSEC) {
				_set_output_driver_sleep(true);
			}
		} else {
			playback_stream_idle_since_msec = 0;
			_set_output_driver_sleep(false);
		}
	}

	_cleanup_lists();
}

void AudioServer::_cleanup_lists() {
	mix_callback_list.maybe_cleanup();
	update_callback_list.maybe_cleanup();
	listener_changed_callback_list.maybe_cleanup();
	// Truely (#926): the audio thread copies the bus details while it walks the playbacks. `maybe_cleanup()` returns true
	// only if nobody walked them, so nobody can still read details that were replaced before.
	if (playback_list.maybe_cleanup()) {
		for (AudioStreamPlaybackBusDetails *bus_details : bus_details_graveyard_frame_old) {
			bus_details_graveyard_frame_old.erase(bus_details, [](AudioStreamPlaybackBusDetails *d) { delete d; });
		}
	}
	for (AudioStreamPlaybackBusDetails *bus_details : bus_details_graveyard) {
		bus_details_graveyard_frame_old.insert(bus_details);
		bus_details_graveyard.erase(bus_details);
	}
	bus_details_graveyard.maybe_cleanup();
	bus_details_graveyard_frame_old.maybe_cleanup();

	for (BusSpeaker *speaker : bus_speaker_list) {
		const BusSpeaker::State state = speaker->state.load();
		// While the device sleeps nothing is mixed, so there is no fade-out to wait for.
		if (state == BusSpeaker::AWAITING_DELETION || (state == BusSpeaker::FADE_OUT_TO_DELETION && OS::get_singleton()->get_ticks_msec() - speaker->removed_msec > SPEAKER_FADE_OUT_LIMIT_MSEC)) {
			bus_speaker_list.erase(speaker, [](BusSpeaker *p_speaker) {
				memdelete(p_speaker->volumes.load());
				memdelete(p_speaker);
			});
		}
	}
	// As for the bus details, replaced volumes wait one frame, and until nobody walks the speakers.
	if (bus_speaker_list.maybe_cleanup()) {
		for (SpeakerVolumes *volumes : speaker_volumes_graveyard_frame_old) {
			speaker_volumes_graveyard_frame_old.erase(volumes, [](SpeakerVolumes *p_volumes) { memdelete(p_volumes); });
		}
	}
	for (SpeakerVolumes *volumes : speaker_volumes_graveyard) {
		speaker_volumes_graveyard_frame_old.insert(volumes);
		speaker_volumes_graveyard.erase(volumes);
	}
	speaker_volumes_graveyard.maybe_cleanup();
	speaker_volumes_graveyard_frame_old.maybe_cleanup();
}

void AudioServer::load_default_bus_layout() {
	String layout_path = GLOBAL_GET("audio/buses/default_bus_layout");

	if (ResourceLoader::exists(layout_path)) {
		Ref<AudioBusLayout> default_layout = ResourceLoader::load(layout_path);
		if (default_layout.is_valid()) {
			set_bus_layout(default_layout);
		}
	}
}

void AudioServer::finish() {
	for (int i = 0; i < AudioDriverManager::get_driver_count(); i++) {
		AudioDriverManager::get_driver(i)->finish();
	}

	// The mix thread has stopped: free the playbacks that are still listed (still playing, or stopped
	// but not yet cleaned up by the mix thread), so their list nodes do not leak.
	for (AudioStreamPlaybackListNode *playback_node : playback_list) {
		_delete_stream_playback_list_node(playback_node);
	}
	_cleanup_lists();

	for (int i = 0; i < buses.size(); i++) {
		memdelete(buses[i]);
	}

	buses.clear();
}

/* MISC config */

void AudioServer::lock() {
	AudioDriver::get_singleton()->lock();
}

void AudioServer::unlock() {
	AudioDriver::get_singleton()->unlock();
}

AuSE::SpeakerMode AudioServer::get_speaker_mode() const {
	return (AuSE::SpeakerMode)AudioDriver::get_singleton()->get_speaker_mode();
}

float AudioServer::get_mix_rate() const {
	return AudioDriver::get_singleton()->get_mix_rate();
}

float AudioServer::get_input_mix_rate() const {
	return AudioDriver::get_singleton()->get_input_mix_rate();
}

float AudioServer::read_output_peak_db() const {
	return 0;
}

AudioServer *AudioServer::get_singleton() {
	return singleton;
}

double AudioServer::get_output_latency() const {
	return AudioDriver::get_singleton()->get_latency();
}

double AudioServer::get_time_to_next_mix() const {
	return AudioDriver::get_singleton()->get_time_to_next_mix();
}

double AudioServer::get_time_since_last_mix() const {
	return AudioDriver::get_singleton()->get_time_since_last_mix();
}

AudioServer *AudioServer::singleton = nullptr;

void AudioServer::add_update_callback(AudioCallback p_callback, void *p_userdata) {
	CallbackItem *ci = new CallbackItem();
	ci->callback = p_callback;
	ci->userdata = p_userdata;
	update_callback_list.insert(ci);
}

void AudioServer::remove_update_callback(AudioCallback p_callback, void *p_userdata) {
	for (CallbackItem *ci : update_callback_list) {
		if (ci->callback == p_callback && ci->userdata == p_userdata) {
			update_callback_list.erase(ci, [](CallbackItem *c) { delete c; });
		}
	}
}

void AudioServer::add_mix_callback(AudioCallback p_callback, void *p_userdata) {
	CallbackItem *ci = new CallbackItem();
	ci->callback = p_callback;
	ci->userdata = p_userdata;
	mix_callback_list.insert(ci);
}

void AudioServer::set_mix_callback_state(AudioCallback p_callback, void *p_userdata, bool p_is_playing) {
	for (CallbackItem *ci : mix_callback_list) {
		if (ci->callback == p_callback && ci->userdata == p_userdata) {
			ci->is_playing = p_is_playing;
		}
	}
}

void AudioServer::set_mixed_callback(MixedCallback p_callback, void *p_userdata) {
	lock();
	mixed_callback = p_callback;
	mixed_userdata = p_userdata;
	unlock();
}

void AudioServer::remove_mix_callback(AudioCallback p_callback, void *p_userdata) {
	for (CallbackItem *ci : mix_callback_list) {
		if (ci->callback == p_callback && ci->userdata == p_userdata) {
			mix_callback_list.erase(ci, [](CallbackItem *c) { delete c; });
		}
	}
}

void AudioServer::add_listener_changed_callback(AudioCallback p_callback, void *p_userdata) {
	CallbackItem *ci = new CallbackItem();
	ci->callback = p_callback;
	ci->userdata = p_userdata;
	listener_changed_callback_list.insert(ci);
}

void AudioServer::remove_listener_changed_callback(AudioCallback p_callback, void *p_userdata) {
	for (CallbackItem *ci : listener_changed_callback_list) {
		if (ci->callback == p_callback && ci->userdata == p_userdata) {
			listener_changed_callback_list.erase(ci, [](CallbackItem *c) { delete c; });
		}
	}
}

AudioServer::TapSource *AudioServer::_find_tap_source(const AudioTap *p_tap) {
	for (TapSource &source : tap_sources) {
		if (source.tap == p_tap) {
			return &source;
		}
	}
	return nullptr;
}

void AudioServer::add_tap(AudioTap *p_tap) {
	ERR_FAIL_NULL(p_tap);
	ERR_FAIL_COND_MSG(!Math::is_power_of_2(p_tap->samples.size()) || p_tap->samples.size() < buffer_size, vformat("The size of a buffer for live samples must be a power of two and at least %d.", buffer_size));

	TapSource source;
	source.tap = p_tap;

	lock();
	const bool added = _find_tap_source(p_tap) != nullptr;
	if (!added) {
		tap_sources.push_back(std::move(source));
	}
	unlock();
	ERR_FAIL_COND_MSG(added, "The buffer for live samples is already added.");
}

void AudioServer::remove_tap(AudioTap *p_tap) {
	lock();
	TapSource *source = _find_tap_source(p_tap);
	if (source) {
		tap_sources.remove_at_unordered(source - tap_sources.ptr());
	}
	unlock();
	ERR_FAIL_COND_MSG(!source, "The buffer for live samples was never added.");
}

void AudioServer::set_tap_bus(AudioTap *p_tap, const StringName &p_bus) {
	lock();
	TapSource *source = _find_tap_source(p_tap);
	if (source) {
		source->from_bus = true;
		source->bus = p_bus;
		source->playbacks.clear();
	}
	unlock();
	ERR_FAIL_COND_MSG(!source, "The buffer for live samples was never added.");
}

void AudioServer::set_tap_playbacks(AudioTap *p_tap, const Vector<Ref<AudioStreamPlayback>> &p_playbacks) {
	LocalVector<ObjectID> playbacks;
	for (const Ref<AudioStreamPlayback> &playback : p_playbacks) {
		if (playback.is_valid()) {
			playbacks.push_back(playback->get_instance_id());
		}
	}

	lock();
	TapSource *source = _find_tap_source(p_tap);
	if (source) {
		source->from_bus = false;
		source->playbacks = std::move(playbacks);
	}
	unlock();
	ERR_FAIL_COND_MSG(!source, "The buffer for live samples was never added.");
}

bool AudioServer::is_source_sampled(const StringName &p_bus) {
	if (sample_playback_count.get() == 0) {
		return false; // Asked in every frame: some drivers skip a buffer when they meet the lock.
	}
	bool sampled = false;
	lock();
	for (const Ref<AudioSamplePlayback> &sample_playback : sample_playback_list) {
		// From bus to bus as in `_mix_step()`: an unknown bus is Master, a wrong send goes to Master.
		int bus = MAX(0, get_bus_index(sample_playback->bus));
		while (bus > 0 && buses[bus]->name != p_bus) {
			const int send = get_bus_index(buses[bus]->send);
			bus = send < bus ? MAX(0, send) : 0;
		}
		if (buses[bus]->name == p_bus) {
			sampled = true;
			break;
		}
	}
	unlock();
	return sampled;
}

bool AudioServer::is_source_sampled(const LocalVector<ObjectID> &p_playbacks) {
	if (sample_playback_count.get() == 0) {
		return false; // As above.
	}
	bool sampled = false;
	lock();
	for (const Ref<AudioSamplePlayback> &sample_playback : sample_playback_list) {
		if (sample_playback->stream_playback.is_valid() && p_playbacks.has(sample_playback->stream_playback->get_instance_id())) {
			sampled = true;
			break;
		}
	}
	unlock();
	return sampled;
}

void AudioServer::set_bus_layout(const Ref<AudioBusLayout> &p_bus_layout) {
	ERR_FAIL_COND(p_bus_layout.is_null() || p_bus_layout->buses.is_empty());

	lock();
	for (int i = 0; i < buses.size(); i++) {
		memdelete(buses[i]);
	}
	buses.resize(p_bus_layout->buses.size());
	bus_map.clear();

	AudioDriver::get_singleton()->set_sample_bus_count(buses.size());

	for (int i = 0; i < p_bus_layout->buses.size(); i++) {
		Bus *bus = memnew(Bus);
		if (i == 0) {
			bus->name = SceneStringName(Master);
		} else {
			bus->name = p_bus_layout->buses[i].name;
			bus->send = p_bus_layout->buses[i].send;
			AudioDriver::get_singleton()->set_sample_bus_send(i, bus->send);
		}

		bus->solo = p_bus_layout->buses[i].solo;
		bus->mute = p_bus_layout->buses[i].mute;
		bus->bypass = p_bus_layout->buses[i].bypass;
		bus->volume_db = p_bus_layout->buses[i].volume_db;
		bus->output.output_mode = p_bus_layout->buses[i].output_mode;
		bus->output.direct_gain = _get_target_direct_gain(bus); // A loaded bus does not fade.

		AudioDriver::get_singleton()->set_sample_bus_solo(i, bus->solo);
		AudioDriver::get_singleton()->set_sample_bus_mute(i, bus->mute);
		AudioDriver::get_singleton()->set_sample_bus_volume_db(i, bus->volume_db);

		for (int j = 0; j < p_bus_layout->buses[i].effects.size(); j++) {
			Ref<AudioEffect> fx = p_bus_layout->buses[i].effects[j].effect;

			if (fx.is_valid()) {
				Bus::Effect bfx;
				bfx.effect = fx;
				bfx.enabled = p_bus_layout->buses[i].effects[j].enabled;
#ifdef DEBUG_ENABLED
				bfx.prof_time = 0;
#endif
				bus->effects.push_back(bfx);
			}
		}

		bus_map[bus->name] = bus;
		buses.write[i] = bus;

		buses[i]->channels.resize(channel_count);
		for (int j = 0; j < channel_count; j++) {
			buses.write[i]->channels.write[j].buffer.resize(buffer_size);
		}
		_update_bus_effects(i);
	}
#ifdef TOOLS_ENABLED
	set_edited(false);
#endif
	unlock();

	// Samples bus sync.

	emit_signal(SNAME("bus_layout_changed"));
}

Ref<AudioBusLayout> AudioServer::generate_bus_layout() const {
	Ref<AudioBusLayout> state;
	state.instantiate();

	state->buses.resize(buses.size());

	for (int i = 0; i < buses.size(); i++) {
		state->buses.write[i].name = buses[i]->name;
		state->buses.write[i].send = buses[i]->send;
		state->buses.write[i].mute = buses[i]->mute;
		state->buses.write[i].solo = buses[i]->solo;
		state->buses.write[i].bypass = buses[i]->bypass;
		state->buses.write[i].volume_db = buses[i]->volume_db;
		state->buses.write[i].output_mode = buses[i]->output.output_mode;
		for (int j = 0; j < buses[i]->effects.size(); j++) {
			AudioBusLayout::Bus::Effect fx;
			fx.effect = buses[i]->effects[j].effect;
			fx.enabled = buses[i]->effects[j].enabled;
			state->buses.write[i].effects.push_back(fx);
		}
	}

	return state;
}

PackedStringArray AudioServer::get_output_device_list() {
	return AudioDriver::get_singleton()->get_output_device_list();
}

String AudioServer::get_output_device() {
	return AudioDriver::get_singleton()->get_output_device();
}

void AudioServer::set_output_device(const String &p_name) {
	AudioDriver::get_singleton()->set_output_device(p_name);
}

PackedStringArray AudioServer::get_input_device_list() {
	return AudioDriver::get_singleton()->get_input_device_list();
}

String AudioServer::get_input_device() {
	return AudioDriver::get_singleton()->get_input_device();
}

void AudioServer::set_input_device(const String &p_name) {
	AudioDriver::get_singleton()->set_input_device(p_name);
}

Error AudioServer::set_input_device_active(bool p_is_active) {
	if (input_device_active == p_is_active) {
		return OK;
	}
	if (p_is_active) {
		if (!GLOBAL_GET("audio/driver/enable_input")) {
			WARN_PRINT("You must enable the project setting \"audio/driver/enable_input\" to use audio capture.");
			return FAILED;
		}

		input_buffer_ofs = 0;
		const Error err = AudioDriver::get_singleton()->input_start();
		input_device_active = err == OK;
		return err;
	} else {
		input_device_active = false;
		return AudioDriver::get_singleton()->input_stop();
	}
}

int AudioServer::get_input_frames_available() {
	AudioDriver *ad = AudioDriver::get_singleton();
	ad->lock();
	int64_t input_position = ad->get_input_position();
	if (input_position < input_buffer_ofs) {
		input_position += ad->get_input_buffer().size();
	}
	ad->unlock();
	return (int)((input_position - input_buffer_ofs) / 2); // Buffer is stereo.
}

int AudioServer::get_input_buffer_length_frames() {
	AudioDriver *ad = AudioDriver::get_singleton();
	ad->lock();
	int buffsize = ad->get_input_buffer().size();
	ad->unlock();
	return buffsize / 2;
}

PackedVector2Array AudioServer::get_input_frames(int p_frames) {
	PackedVector2Array ret;
	AudioDriver *ad = AudioDriver::get_singleton();
	ad->lock();
	int input_position = ad->get_input_position();
	Vector<int32_t> buf = ad->get_input_buffer();
	if (input_position < input_buffer_ofs) {
		input_position += buf.size();
	}
	if ((input_buffer_ofs + p_frames * 2 <= input_position) && (p_frames >= 0)) {
		ret.resize(p_frames);
		for (int i = 0; i < p_frames; i++) {
			float l = (buf[input_buffer_ofs++] >> 16) / 32768.f;
			if (input_buffer_ofs >= buf.size()) {
				input_buffer_ofs = 0;
			}
			float r = (buf[input_buffer_ofs++] >> 16) / 32768.f;
			if (input_buffer_ofs >= buf.size()) {
				input_buffer_ofs = 0;
			}
			ret.write[i] = Vector2(l, r);
		}
	}
	ad->unlock();
	return ret;
}

void AudioServer::set_enable_tagging_used_audio_streams(bool p_enable) {
	tag_used_audio_streams = p_enable;
}

#ifdef TOOLS_ENABLED
void AudioServer::get_argument_options(const StringName &p_function, int p_idx, List<String> *r_options) const {
	const String pf = p_function;
	if ((p_idx == 0 && pf == "get_bus_index") || (p_idx == 1 && pf == "set_bus_send")) {
		for (const AudioServer::Bus *E : buses) {
			r_options->push_back(String(E->name).quote());
		}
	}

	Object::get_argument_options(p_function, p_idx, r_options);
}
#endif

AuSE::PlaybackType AudioServer::get_default_playback_type() const {
	int playback_type = GLOBAL_GET_CACHED(int, "audio/general/default_playback_type");
	ERR_FAIL_COND_V_MSG(
			playback_type < 0 || playback_type >= AuSE::PlaybackType::PLAYBACK_TYPE_MAX,
			AuSE::PlaybackType::PLAYBACK_TYPE_STREAM,
			vformat(R"(Project settings value (%s) for "audio/general/default_playback_type" is not supported)", playback_type));

	switch (playback_type) {
		case 1: {
			return AuSE::PlaybackType::PLAYBACK_TYPE_SAMPLE;
		} break;

		case 0:
		default: {
			return AuSE::PlaybackType::PLAYBACK_TYPE_STREAM;
		} break;
	}
}

bool AudioServer::is_stream_registered_as_sample(const Ref<AudioStream> &p_stream) {
	ERR_FAIL_COND_V_MSG(p_stream.is_null(), false, "Parameter p_stream is null.");
	return AudioDriver::get_singleton()->is_stream_registered_as_sample(p_stream);
}

void AudioServer::register_stream_as_sample(const Ref<AudioStream> &p_stream) {
	ERR_FAIL_COND_MSG(p_stream.is_null(), "Parameter p_stream is null.");
	ERR_FAIL_COND_MSG(!(p_stream->can_be_sampled()), "Parameter p_stream cannot be sampled.");
	Ref<AudioSample> sample = p_stream->generate_sample();
	register_sample(sample);
}

void AudioServer::unregister_stream_as_sample(const Ref<AudioStream> &p_stream) {
	ERR_FAIL_COND_MSG(p_stream.is_null(), "Parameter p_stream is null.");
	ERR_FAIL_COND_MSG(!(p_stream->can_be_sampled()), "Parameter p_stream cannot be sampled.");
	Ref<AudioSample> sample = p_stream->generate_sample();
	unregister_sample(sample);
}

void AudioServer::register_sample(const Ref<AudioSample> &p_sample) {
	ERR_FAIL_COND_MSG(p_sample.is_null(), "Parameter p_sample is null.");
	ERR_FAIL_COND_MSG(p_sample->stream.is_null(), "Parameter p_sample->stream is null.");
	ERR_FAIL_COND_MSG(!(p_sample->stream->can_be_sampled()), "Parameter p_stream cannot be sampled.");
	AudioDriver::get_singleton()->register_sample(p_sample);
}

void AudioServer::unregister_sample(const Ref<AudioSample> &p_sample) {
	ERR_FAIL_COND_MSG(p_sample.is_null(), "Parameter p_sample is null.");
	ERR_FAIL_COND_MSG(p_sample->stream.is_null(), "Parameter p_sample->stream is null.");
	AudioDriver::get_singleton()->unregister_sample(p_sample);
}

bool AudioServer::_has_sample_playback(const Ref<AudioSamplePlayback> &p_playback) {
	if (sample_playback_count.get() == 0) {
		return false;
	}
	lock();
	const bool found = sample_playback_list.has(p_playback);
	unlock();
	return found;
}

bool AudioServer::_erase_sample_playback(const Ref<AudioSamplePlayback> &p_playback) {
	lock();
	const bool erased = sample_playback_list.erase(p_playback);
	sample_playback_count.set(sample_playback_list.size());
	unlock();
	return erased;
}

void AudioServer::start_sample_playback(const Ref<AudioSamplePlayback> &p_playback, bool p_paused) {
	ERR_FAIL_COND_MSG(p_playback.is_null(), "Parameter p_playback is null.");
	AudioDriver::get_singleton()->start_sample_playback(p_playback, p_paused);
	lock();
	sample_playback_list.ordered_insert(p_playback);
	sample_playback_count.set(sample_playback_list.size());
	unlock();
}

void AudioServer::stop_sample_playback(const Ref<AudioSamplePlayback> &p_playback) {
	ERR_FAIL_COND_MSG(p_playback.is_null(), "Parameter p_playback is null.");
	if (!_erase_sample_playback(p_playback)) {
		return;
	}
	lock(); // Called on the main thread, and by polyphonic streams on the audio thread, which already holds the lock.
	for (uint32_t i = 0; i < default_sample_list.size(); i++) {
		if (default_sample_list[i].sample == p_playback) {
			default_sample_list.remove_at_unordered(i);
			break;
		}
	}
	default_sample_count.set(default_sample_list.size());
	unlock();
	AudioDriver::get_singleton()->stop_sample_playback(p_playback);
	p_playback->stream_playback->set_sample_playback(nullptr);
	stop_playback_stream(p_playback->stream_playback);
}

void AudioServer::set_sample_playback_default(const Ref<AudioSamplePlayback> &p_playback, ObjectID p_polyphonic_playback) {
	ERR_FAIL_COND_MSG(p_playback.is_null(), "Parameter p_playback is null.");
	lock(); // Polyphonic streams stop their samples on the audio thread.
	default_sample_list.push_back({ p_playback, p_polyphonic_playback });
	default_sample_count.set(default_sample_list.size());
	unlock();
}

bool AudioServer::_is_sample_streamed(const DefaultSample &p_sample) {
	if (_find_playback_list_node(p_sample.sample->stream_playback)) {
		return is_playback_streamed(p_sample.sample->stream_playback);
	}
	// A sound of a polyphonic stream: its own bus, or the bus of the player.
	const Ref<AudioStreamPlayback> polyphonic_playback = ObjectDB::get_ref<AudioStreamPlayback>(p_sample.polyphonic_playback);
	return is_bus_streamed(p_sample.sample->bus) || (polyphonic_playback.is_valid() && is_playback_streamed(polyphonic_playback));
}

void AudioServer::_continue_samples_as_streams() {
	if (default_sample_count.get() == 0) {
		return;
	}
	bool any_bus_streamed = false;
	for (const Bus *bus : buses) {
		any_bus_streamed = any_bus_streamed || is_bus_streamed(bus->name);
	}
	if (!any_bus_streamed) {
		return;
	}

	LocalVector<Ref<AudioSamplePlayback>> samples;
	lock();
	for (uint32_t i = 0; i < default_sample_list.size();) {
		if (_is_sample_streamed(default_sample_list[i])) {
			samples.push_back(default_sample_list[i].sample);
			default_sample_list.remove_at_unordered(i);
		} else {
			i++;
		}
	}
	default_sample_count.set(default_sample_list.size());
	unlock();

	for (const Ref<AudioSamplePlayback> &sample : samples) {
		if (!_erase_sample_playback(sample)) {
			continue; // Already stopped.
		}
		Ref<AudioStreamPlayback> playback = sample->stream_playback;
		const double position = get_sample_playback_position(sample); // The driver forgets it with the stop.
		AudioDriver::get_singleton()->stop_sample_playback(sample);

		// Not mixed yet, because it is still marked as a sample.
		playback->start(position);
		// IMA ADPCM cannot seek and starts at 0, so the part before is mixed and thrown away.
		AudioFrame skipped[512];
		for (int todo = (position - playback->get_playback_position()) * get_mix_rate(); todo > 0; todo -= 512) {
			playback->mix(skipped, 1.0f / playback_speed_scale, MIN(todo, 512));
		}

		HashMap<StringName, Vector<AudioFrame>> bus_volumes;
		for (const Pair<StringName, Vector<AudioFrame>> &pair : sample->last_bus_volumes) {
			bus_volumes[pair.first] = pair.second;
		}

		lock();
		playback->set_sample_playback(nullptr);
		playback->set_is_sample(false);
		if (!bus_volumes.is_empty()) {
			set_playback_bus_volumes_linear(playback, bus_volumes);
		}
		set_playback_pitch_scale(playback, sample->pitch_scale);
		unlock();
	}
}

void AudioServer::set_sample_playback_pause(const Ref<AudioSamplePlayback> &p_playback, bool p_paused) {
	ERR_FAIL_COND_MSG(p_playback.is_null(), "Parameter p_playback is null.");
	AudioDriver::get_singleton()->set_sample_playback_pause(p_playback, p_paused);
}

bool AudioServer::is_sample_playback_active(const Ref<AudioSamplePlayback> &p_playback) {
	ERR_FAIL_COND_V_MSG(p_playback.is_null(), false, "Parameter p_playback is null.");
	return _has_sample_playback(p_playback);
}

double AudioServer::get_sample_playback_position(const Ref<AudioSamplePlayback> &p_playback) {
	ERR_FAIL_COND_V_MSG(p_playback.is_null(), false, "Parameter p_playback is null.");
	return AudioDriver::get_singleton()->get_sample_playback_position(p_playback);
}

void AudioServer::update_sample_playback_pitch_scale(const Ref<AudioSamplePlayback> &p_playback, float p_pitch_scale) {
	ERR_FAIL_COND_MSG(p_playback.is_null(), "Parameter p_playback is null.");
	return AudioDriver::get_singleton()->update_sample_playback_pitch_scale(p_playback, p_pitch_scale);
}

void AudioServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bus_count", "amount"), &AudioServer::set_bus_count);
	ClassDB::bind_method(D_METHOD("get_bus_count"), &AudioServer::get_bus_count);

	ClassDB::bind_method(D_METHOD("remove_bus", "index"), &AudioServer::remove_bus);
	ClassDB::bind_method(D_METHOD("add_bus", "at_position"), &AudioServer::add_bus, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("move_bus", "index", "to_index"), &AudioServer::move_bus);

	ClassDB::bind_method(D_METHOD("set_bus_name", "bus_idx", "name"), &AudioServer::set_bus_name);
	ClassDB::bind_method(D_METHOD("get_bus_name", "bus_idx"), &AudioServer::get_bus_name);
	ClassDB::bind_method(D_METHOD("get_bus_index", "bus_name"), &AudioServer::get_bus_index);

	ClassDB::bind_method(D_METHOD("get_bus_channels", "bus_idx"), &AudioServer::get_bus_channels);

	ClassDB::bind_method(D_METHOD("set_bus_volume_db", "bus_idx", "volume_db"), &AudioServer::set_bus_volume_db);
	ClassDB::bind_method(D_METHOD("get_bus_volume_db", "bus_idx"), &AudioServer::get_bus_volume_db);

	ClassDB::bind_method(D_METHOD("set_bus_volume_linear", "bus_idx", "volume_linear"), &AudioServer::set_bus_volume_linear);
	ClassDB::bind_method(D_METHOD("get_bus_volume_linear", "bus_idx"), &AudioServer::get_bus_volume_linear);

	ClassDB::bind_method(D_METHOD("set_bus_send", "bus_idx", "send"), &AudioServer::set_bus_send);
	ClassDB::bind_method(D_METHOD("get_bus_send", "bus_idx"), &AudioServer::get_bus_send);

	ClassDB::bind_method(D_METHOD("set_bus_solo", "bus_idx", "enable"), &AudioServer::set_bus_solo);
	ClassDB::bind_method(D_METHOD("is_bus_solo", "bus_idx"), &AudioServer::is_bus_solo);

	ClassDB::bind_method(D_METHOD("set_bus_mute", "bus_idx", "enable"), &AudioServer::set_bus_mute);
	ClassDB::bind_method(D_METHOD("is_bus_mute", "bus_idx"), &AudioServer::is_bus_mute);

	ClassDB::bind_method(D_METHOD("set_bus_bypass_effects", "bus_idx", "enable"), &AudioServer::set_bus_bypass_effects);
	ClassDB::bind_method(D_METHOD("is_bus_bypassing_effects", "bus_idx"), &AudioServer::is_bus_bypassing_effects);

	ClassDB::bind_method(D_METHOD("set_bus_output_mode", "bus_idx", "mode"), &AudioServer::set_bus_output_mode);
	ClassDB::bind_method(D_METHOD("get_bus_output_mode", "bus_idx"), &AudioServer::get_bus_output_mode);

	ClassDB::bind_method(D_METHOD("add_bus_effect", "bus_idx", "effect", "at_position"), &AudioServer::add_bus_effect, DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("remove_bus_effect", "bus_idx", "effect_idx"), &AudioServer::remove_bus_effect);

	ClassDB::bind_method(D_METHOD("get_bus_effect_count", "bus_idx"), &AudioServer::get_bus_effect_count);
	ClassDB::bind_method(D_METHOD("get_bus_effect", "bus_idx", "effect_idx"), &AudioServer::get_bus_effect);
	ClassDB::bind_method(D_METHOD("get_bus_effect_instance", "bus_idx", "effect_idx", "channel"), &AudioServer::get_bus_effect_instance, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("swap_bus_effects", "bus_idx", "effect_idx", "by_effect_idx"), &AudioServer::swap_bus_effects);

	ClassDB::bind_method(D_METHOD("set_bus_effect_enabled", "bus_idx", "effect_idx", "enabled"), &AudioServer::set_bus_effect_enabled);
	ClassDB::bind_method(D_METHOD("is_bus_effect_enabled", "bus_idx", "effect_idx"), &AudioServer::is_bus_effect_enabled);

	ClassDB::bind_method(D_METHOD("get_bus_peak_volume_left_db", "bus_idx", "channel"), &AudioServer::get_bus_peak_volume_left_db);
	ClassDB::bind_method(D_METHOD("get_bus_peak_volume_right_db", "bus_idx", "channel"), &AudioServer::get_bus_peak_volume_right_db);

	ClassDB::bind_method(D_METHOD("set_playback_speed_scale", "scale"), &AudioServer::set_playback_speed_scale);
	ClassDB::bind_method(D_METHOD("get_playback_speed_scale"), &AudioServer::get_playback_speed_scale);

	ClassDB::bind_method(D_METHOD("lock"), &AudioServer::lock);
	ClassDB::bind_method(D_METHOD("unlock"), &AudioServer::unlock);

	ClassDB::bind_method(D_METHOD("get_speaker_mode"), &AudioServer::get_speaker_mode);
	ClassDB::bind_method(D_METHOD("get_mix_rate"), &AudioServer::get_mix_rate);
	ClassDB::bind_method(D_METHOD("get_input_mix_rate"), &AudioServer::get_input_mix_rate);

	ClassDB::bind_method(D_METHOD("get_driver_name"), &AudioServer::get_driver_name);

	ClassDB::bind_method(D_METHOD("get_output_device_list"), &AudioServer::get_output_device_list);
	ClassDB::bind_method(D_METHOD("get_output_device"), &AudioServer::get_output_device);
	ClassDB::bind_method(D_METHOD("set_output_device", "name"), &AudioServer::set_output_device);

	ClassDB::bind_method(D_METHOD("get_time_to_next_mix"), &AudioServer::get_time_to_next_mix);
	ClassDB::bind_method(D_METHOD("get_time_since_last_mix"), &AudioServer::get_time_since_last_mix);
	ClassDB::bind_method(D_METHOD("get_output_latency"), &AudioServer::get_output_latency);

	ClassDB::bind_method(D_METHOD("get_input_device_list"), &AudioServer::get_input_device_list);
	ClassDB::bind_method(D_METHOD("get_input_device"), &AudioServer::get_input_device);
	ClassDB::bind_method(D_METHOD("set_input_device", "name"), &AudioServer::set_input_device);
	ClassDB::bind_method(D_METHOD("set_input_device_active", "active"), &AudioServer::set_input_device_active);
	ClassDB::bind_method(D_METHOD("get_input_frames_available"), &AudioServer::get_input_frames_available);
	ClassDB::bind_method(D_METHOD("get_input_buffer_length_frames"), &AudioServer::get_input_buffer_length_frames);
	ClassDB::bind_method(D_METHOD("get_input_frames", "frames"), &AudioServer::get_input_frames);

	ClassDB::bind_method(D_METHOD("set_bus_layout", "bus_layout"), &AudioServer::set_bus_layout);
	ClassDB::bind_method(D_METHOD("generate_bus_layout"), &AudioServer::generate_bus_layout);

	ClassDB::bind_method(D_METHOD("set_enable_tagging_used_audio_streams", "enable"), &AudioServer::set_enable_tagging_used_audio_streams);

	ClassDB::bind_method(D_METHOD("is_stream_registered_as_sample", "stream"), &AudioServer::is_stream_registered_as_sample);
	ClassDB::bind_method(D_METHOD("register_stream_as_sample", "stream"), &AudioServer::register_stream_as_sample);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "bus_count"), "set_bus_count", "get_bus_count");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "output_device"), "set_output_device", "get_output_device");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "input_device"), "set_input_device", "get_input_device");
	// The default value may be set to an empty string by the platform-specific audio driver.
	// Override for class reference generation purposes.
	ADD_PROPERTY_DEFAULT("input_device", "Default");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "playback_speed_scale"), "set_playback_speed_scale", "get_playback_speed_scale");

	ADD_SIGNAL(MethodInfo("bus_layout_changed"));
	ADD_SIGNAL(MethodInfo("bus_output_mode_changed", PropertyInfo(Variant::INT, "bus_index"), PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "AudioServer.BusOutputMode")));
	ADD_SIGNAL(MethodInfo("bus_renamed", PropertyInfo(Variant::INT, "bus_index"), PropertyInfo(Variant::STRING_NAME, "old_name"), PropertyInfo(Variant::STRING_NAME, "new_name")));

	BIND_ENUM_CONSTANT(AuSE::SPEAKER_MODE_STEREO);
	BIND_ENUM_CONSTANT(AuSE::SPEAKER_SURROUND_31);
	BIND_ENUM_CONSTANT(AuSE::SPEAKER_SURROUND_51);
	BIND_ENUM_CONSTANT(AuSE::SPEAKER_SURROUND_71);

	BIND_ENUM_CONSTANT(AuSE::PLAYBACK_TYPE_DEFAULT);
	BIND_ENUM_CONSTANT(AuSE::PLAYBACK_TYPE_STREAM);
	BIND_ENUM_CONSTANT(AuSE::PLAYBACK_TYPE_SAMPLE);
	BIND_ENUM_CONSTANT(AuSE::PLAYBACK_TYPE_MAX);

	BIND_ENUM_CONSTANT(AuSE::BUS_OUTPUT_MODE_AUTO);
	BIND_ENUM_CONSTANT(AuSE::BUS_OUTPUT_MODE_DIRECT_AND_SPEAKERS);
	BIND_ENUM_CONSTANT(AuSE::BUS_OUTPUT_MODE_SPEAKERS_ONLY);

	BIND_ENUM_CONSTANT(AuSE::STEREO_SIDE_BOTH);
	BIND_ENUM_CONSTANT(AuSE::STEREO_SIDE_LEFT);
	BIND_ENUM_CONSTANT(AuSE::STEREO_SIDE_RIGHT);
}

AudioServer::AudioServer() {
	singleton = this;
}

AudioServer::~AudioServer() {
	// The mix thread has stopped, so no speaker needs its fade-out anymore.
	for (BusSpeaker *speaker : bus_speaker_list) {
		speaker->state.store(BusSpeaker::AWAITING_DELETION);
	}

	// Cleanup resources while we still have an active AudioServer singleton,
	// for resources that depend on the singleton still existing.
	_cleanup_lists();
	// Bus details wait one frame in each graveyard; the mix thread has stopped, so free both generations.
	_cleanup_lists();

	singleton = nullptr;
}
