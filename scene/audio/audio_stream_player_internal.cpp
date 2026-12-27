/**************************************************************************/
/*  audio_stream_player_internal.cpp                                      */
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

#include "audio_stream_player_internal.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_stream_player_server.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "scene/resources/audio/audio_stream_transitions.h"
#include "servers/audio/audio_server.h"

// A handler of a signal may free the player and this object with it. Ask after every call that can emit one.
static bool _is_freed(ObjectID p_player_id) {
	return ObjectDB::get_instance(p_player_id) == nullptr;
}

void AudioStreamPlayerInternal::_set_process(bool p_enabled) {
	if (physical) {
		node->set_physics_process_internal(p_enabled);
	} else {
		node->set_process_internal(p_enabled);
	}
}

void AudioStreamPlayerInternal::_update_stream_parameters() {
	if (stream.is_null()) {
		return;
	}

	List<AudioStream::Parameter> parameters;
	stream->get_parameter_list(&parameters);
	for (const AudioStream::Parameter &K : parameters) {
		const PropertyInfo &pi = K.property;
		StringName key = PARAM_PREFIX + pi.name;
		if (!playback_parameters.has(key)) {
			ParameterData pd;
			pd.path = pi.name;
			pd.value = K.default_value;
			playback_parameters.insert(key, pd);
		}
	}
}

bool AudioStreamPlayerInternal::_is_sample() {
	if (get_playback_type() == AuSE::PlaybackType::PLAYBACK_TYPE_DEFAULT) {
		// A sample would not reach the speakers of its bus.
		return AudioServer::get_singleton()->get_default_playback_type() == AuSE::PlaybackType::PLAYBACK_TYPE_SAMPLE && !AudioServer::get_singleton()->is_bus_streamed(bus);
	}
	return get_playback_type() == AuSE::PlaybackType::PLAYBACK_TYPE_SAMPLE;
}

void AudioStreamPlayerInternal::process() {
	const double delta = physical ? node->get_physics_process_delta_time() : node->get_process_delta_time();

	// Collected before the signals: a playback that a handler starts in 2D or 3D is not active yet, but has not ended.
	Vector<Ref<AudioStreamPlayback>> ended_playbacks;
	for (const Ref<AudioStreamPlayback> &playback : stream_playbacks) {
		if (playback.is_valid() && _has_ended(playback)) {
			ended_playbacks.push_back(playback);
		}
	}

	// Fades. The signals are emitted after the state is updated, so handlers may start new fades.
	if (!fades_paused) {
		for (uint32_t i = 0; i < fading_out.size();) {
			FadingPlayback &fading = fading_out[i];
			// `_has_ended()` searches all playbacks of the server, so it is only asked when the playback itself has stopped.
			const bool ended = !fading.playback->is_playing() && _has_ended(fading.playback);
			if (!ended && waiting.stream.is_valid() && fading.stream == waiting.stream) {
				i++; // Comes back where it is, so it keeps its gain until the others are silent.
				continue;
			}
			if (ended || fading.fade.advance(delta, fading.gain) || !fading.fade.active) {
				AudioServer::get_singleton()->stop_playback_stream(fading.playback);
				fading_out.remove_at_unordered(i);
				continue;
			}
			volumes_dirty = true;
			i++;
		}
		if (fade.active) {
			volumes_dirty = true;
			if (fade.advance(delta, fade_gain)) {
				if (waiting.stream.is_valid()) {
					_stop_playbacks(); // The old stream is silent. The change itself goes on.
				} else {
					if (fade_stop_at_end) {
						stop_callable.call();
					}
					node->emit_signal(SNAME("fade_finished"));
				}
			}
		}
	}

	// Track changes of playlists and the opt-in position signal.
	if (!stream_playbacks.is_empty()) {
		const Ref<AudioStreamPlayback> playback = stream_playbacks[stream_playbacks.size() - 1];
		AudioStreamPlayback::TrackInfo info;
		if (playback->get_track_info(info) && info.index >= 0 && (playback->get_instance_id() != track_playback || info.serial != track_serial)) {
			track_playback = playback->get_instance_id();
			track_serial = info.serial;
			node->emit_signal(SNAME("track_changed"), info.index, info.stream);
		}
		if (position_signal_interval > 0.0f) {
			position_signal_elapsed += delta;
			if (position_signal_elapsed >= position_signal_interval) {
				position_signal_elapsed = 0.0;
				node->emit_signal(SNAME("position_changed"), get_track_position());
			}
		}
	}

	if (!sample_warned && playback_type == AuSE::PlaybackType::PLAYBACK_TYPE_SAMPLE && AudioServer::get_singleton()->is_bus_streamed(bus) && OS::get_singleton()->has_feature("web")) {
		for (const Ref<AudioStreamPlayback> &playback : stream_playbacks) {
			if (playback.is_valid() && playback->get_sample_playback().is_valid()) {
				sample_warned = true;
				WARN_PRINT(vformat(R"(Speakers play the bus "%s", but the sound of "%s" is a sample and is heard directly. Set its "Playback Type" to "Default" or "Stream".)", get_bus(), node->get_path()));
				break;
			}
		}
	}

	bool any_ended = false;
	for (const Ref<AudioStreamPlayback> &playback : ended_playbacks) {
		any_ended = stream_playbacks.erase(playback) || any_ended;
	}
	if (waiting.stream.is_valid()) {
		// The old stream does not report `finished`, also if it ended early.
		if (!fades_paused && _can_start_waiting()) {
			_start_waiting();
		}
		return;
	}
	if (stream_playbacks.is_empty() && (any_ended || fading_out.is_empty())) {
		// This node is no longer actively playing audio.
		active.clear();
		_stop_fading_out(); // The old stream of a crossfade ends with the new one.
		fade.active = false; // A stream that is shorter than its fade in.
		_set_process(false);
		update_playing_state();
	}
	if (any_ended) {
		node->emit_signal(SceneStringName(finished));
	}
}

void AudioStreamPlayerInternal::ensure_playback_limit() {
	while (stream_playbacks.size() > max_polyphony) {
		AudioServer::get_singleton()->stop_playback_stream(stream_playbacks[0]);
		stream_playbacks.remove_at(0);
	}
}

void AudioStreamPlayerInternal::notification(int p_what) {
	switch (p_what) {
		case Node::NOTIFICATION_ENTER_TREE: {
			AudioStreamPlayerServer::get_singleton()->add_player(node); // Before autoplay, for its `playing_changed`.
			if (autoplay && !node->is_part_of_edited_scene()) {
				play_callable.call(0.0);
			}
			set_stream_paused(!node->can_process());
		} break;

		case Node::NOTIFICATION_EXIT_TREE: {
			set_stream_paused(true);
			AudioStreamPlayerServer::get_singleton()->remove_player(node);
		} break;

		case Node::NOTIFICATION_INTERNAL_PROCESS: {
			process();
		} break;

		case Node::NOTIFICATION_PREDELETE: {
			being_freed = true; // Before the node leaves the tree.
			_stop_playbacks();
			_stop_fading_out();
		} break;

		case Node::NOTIFICATION_SUSPENDED:
		case Node::NOTIFICATION_PAUSED: {
			bool can_process = node->is_inside_tree() && node->can_process();
			if (!can_process) {
				// Node can't process so we start fading out to silence
				set_stream_paused(true);
			}
		} break;

		case Node::NOTIFICATION_UNSUSPENDED: {
			if (node->get_tree()->is_paused()) {
				break;
			}
			[[fallthrough]];
		}

		case Node::NOTIFICATION_UNPAUSED: {
			set_stream_paused(false);
		} break;
	}
}

Ref<AudioStreamPlayback> AudioStreamPlayerInternal::play_basic() {
	Ref<AudioStreamPlayback> stream_playback;
	if (stream.is_null()) {
		return stream_playback;
	}
	ERR_FAIL_COND_V_MSG(!node->is_inside_tree(), stream_playback, "Playback can only happen when a node is inside the scene tree");
	if (!keep_fade_on_play) {
		// A plain play() ends a change of transition_to().
		waiting = WaitingStream();
		fades_paused = false;
		if (transitioning) {
			_stop_fading_out();
			transitioning = false;
		}
	}
	if (stream->is_monophonic() && is_playing()) {
		restarting = true;
		stop_callable.call();
		restarting = false;
	}
	stream_playback = stream->instantiate_playback();
	ERR_FAIL_COND_V_MSG(stream_playback.is_null(), stream_playback, "Failed to instantiate playback.");

	for (const KeyValue<StringName, ParameterData> &K : playback_parameters) {
		stream_playback->set_parameter(K.value.path, K.value.value);
	}
	_set_track_transitions(stream_playback);
	if (start_track >= 0) {
		stream_playback->set_start_track(start_track);
		start_track = -1; // A handler of `playing_changed` may call play() again.
	}

	// Sample handling.
	if (_is_sample()) {
		if (stream->can_be_sampled()) {
			stream_playback->set_is_sample(true);
			if (stream_playback->get_is_sample() && stream_playback->get_sample_playback().is_null()) {
				if (!AudioServer::get_singleton()->is_stream_registered_as_sample(stream)) {
					AudioServer::get_singleton()->register_stream_as_sample(stream);
				}
				Ref<AudioSamplePlayback> sample_playback;
				sample_playback.instantiate();
				sample_playback->stream = stream;
				sample_playback->pitch_scale = pitch_scale;
				stream_playback->set_sample_playback(sample_playback);
				if (playback_type == AuSE::PlaybackType::PLAYBACK_TYPE_DEFAULT) {
					AudioServer::get_singleton()->set_sample_playback_default(sample_playback);
				}
			}
		} else if (!stream->is_meta_stream()) {
			WARN_PRINT(vformat(R"(%s is trying to play a sample from a stream that cannot be sampled.)", node->get_path()));
		}
	}

	if (!keep_fade_on_play) {
		// A plain play() is not faded.
		fade.active = false;
		fade_gain = 1.0f;
	}
	position_signal_elapsed = 0.0;

	stream_playbacks.push_back(stream_playback);
	active.set();
	_set_process(true);
	return stream_playback;
}

static void _set_playback_paused(const Ref<AudioStreamPlayback> &p_playback, bool p_pause) {
	AudioServer::get_singleton()->set_playback_paused(p_playback, p_pause);
	// Not `_is_sample()`: a sample that plays keeps its kind when the bus gets speakers.
	if (p_playback->get_sample_playback().is_valid()) {
		AudioServer::get_singleton()->set_sample_playback_pause(p_playback->get_sample_playback(), p_pause);
	}
}

void AudioStreamPlayerInternal::set_stream_paused(bool p_pause) {
	// TODO this does not have perfect recall, fix that maybe? If there are zero playbacks registered with the AudioServer, this bool isn't persisted.
	// While something fades, it is kept in `fades_paused`.
	fades_paused = p_pause && (fades_paused || is_fading());
	for (const Ref<AudioStreamPlayback> &playback : stream_playbacks) {
		_set_playback_paused(playback, p_pause);
	}
	for (const FadingPlayback &fading : fading_out) {
		_set_playback_paused(fading.playback, p_pause);
	}
	starting_paused = p_pause && starting.is_valid();
	update_playing_state();
}

bool AudioStreamPlayerInternal::get_stream_paused() const {
	if (fades_paused) {
		return true;
	}
	// There's currently no way to pause some playback streams but not others. Check the first and don't bother looking at the rest.
	if (!stream_playbacks.is_empty()) {
		if (stream_playbacks[0] == starting) {
			return starting_paused;
		}
		return AudioServer::get_singleton()->is_playback_paused(stream_playbacks[0]);
	}
	return false;
}

bool AudioStreamPlayerInternal::set(const StringName &p_name, const Variant &p_value) {
	ParameterData *pd = playback_parameters.getptr(p_name);
	if (!pd) {
		return false;
	}
	pd->value = p_value;
	for (Ref<AudioStreamPlayback> &playback : stream_playbacks) {
		playback->set_parameter(pd->path, pd->value);
	}
	return true;
}

bool AudioStreamPlayerInternal::get(const StringName &p_name, Variant &r_ret) const {
	const ParameterData *pd = playback_parameters.getptr(p_name);
	if (!pd) {
		return false;
	}
	r_ret = pd->value;
	return true;
}

void AudioStreamPlayerInternal::get_property_list(List<PropertyInfo> *p_list) const {
	if (stream.is_null()) {
		return;
	}
	List<AudioStream::Parameter> parameters;
	stream->get_parameter_list(&parameters);
	for (const AudioStream::Parameter &K : parameters) {
		PropertyInfo pi = K.property;
		pi.name = PARAM_PREFIX + pi.name;

		const ParameterData *pd = playback_parameters.getptr(pi.name);
		if (pd && pd->value == K.default_value) {
			pi.usage &= ~PROPERTY_USAGE_STORAGE;
		}

		p_list->push_back(pi);
	}
}

void AudioStreamPlayerInternal::set_stream(Ref<AudioStream> p_stream) {
	const ObjectID player_id = node->get_instance_id();
	stop_callable.call();
	if (!_is_freed(player_id) && _assign_stream(p_stream) && !_is_freed(player_id)) {
		node->emit_signal(SNAME("stream_changed"), stream);
	}
}

bool AudioStreamPlayerInternal::set_cached_stream(const String &p_path) {
	const Ref<AudioStream> cached = ResourceLoader::get_loaded_ref(p_path);
	if (cached.is_null()) {
		return false;
	}
	set_stream(cached);
	return true; // No member from here on: a handler of `stream_changed` may have freed the player.
}

bool AudioStreamPlayerInternal::_assign_stream(const Ref<AudioStream> &p_stream) {
	if (stream.is_valid()) {
		stream->disconnect(SNAME("parameter_list_changed"), callable_mp(this, &AudioStreamPlayerInternal::_update_stream_parameters));
	}
	const bool changed = stream != p_stream;
	stream = p_stream;
	_update_stream_parameters();
	if (stream.is_valid()) {
		stream->connect(SNAME("parameter_list_changed"), callable_mp(this, &AudioStreamPlayerInternal::_update_stream_parameters));
	}
	node->notify_property_list_changed();
	return changed;
}

void AudioStreamPlayerInternal::seek(float p_seconds) {
	if (!stream_playbacks.is_empty() && is_playing()) {
		// A seek keeps a running fade.
		keep_fade_on_play = true;
		restarting = true;
		stop_callable.call();
		play_callable.call(p_seconds);
		restarting = false;
		keep_fade_on_play = false;
	}
}

void AudioStreamPlayerInternal::stop_basic() {
	_stop_playbacks();
	if (!keep_fade_on_play || !transitioning) {
		_stop_fading_out();
	}
	if (!keep_fade_on_play) {
		fade.active = false;
		waiting = WaitingStream();
		fades_paused = false;
		transitioning = false;
	}

	active.clear();
	_set_process(false);
	update_playing_state();
}

void AudioStreamPlayerInternal::set_starting(const Ref<AudioStreamPlayback> &p_playback) {
	if (starting.is_valid() && !starting->get_is_sample()) {
		stream_playbacks.erase(starting); // play() again in the same frame: the first one never sounds.
	}
	starting = p_playback;
	starting_paused = false;
}

bool AudioStreamPlayerInternal::take_starting() {
	const bool paused = fades_paused || starting_paused;
	starting.unref();
	starting_paused = false;
	return paused;
}

void AudioStreamPlayerInternal::_stop_playbacks() {
	starting.unref();
	starting_paused = false;
	for (const Ref<AudioStreamPlayback> &playback : stream_playbacks) {
		AudioServer::get_singleton()->stop_playback_stream(playback);
	}
	stream_playbacks.clear();
}

void AudioStreamPlayerInternal::_stop_fading_out() {
	for (const FadingPlayback &fading : fading_out) {
		AudioServer::get_singleton()->stop_playback_stream(fading.playback);
	}
	fading_out.clear();
}

void AudioStreamPlayerInternal::_move_to_fading_out(float p_duration, int p_curve) {
	for (const Ref<AudioStreamPlayback> &playback : stream_playbacks) {
		FadingPlayback fading;
		fading.playback = playback;
		fading.stream = stream;
		fading.gain = fade_gain;
		fading.pitch_scale = pitch_scale;
		fading.fade.start(fade_gain, 0.0f, p_duration, p_curve);
		fading.fade.active = true;
		fading_out.push_back(fading);
	}
	stream_playbacks.clear();
}

bool AudioStreamPlayerInternal::_has_ended(const Ref<AudioStreamPlayback> &p_playback) const {
	return !AudioServer::get_singleton()->is_playback_active(p_playback) && !AudioServer::get_singleton()->is_playback_paused(p_playback);
}

bool AudioStreamPlayerInternal::is_playing() const {
	if (waiting.stream.is_valid() && !get_stream_paused()) {
		return true; // Also in the short silence between both streams.
	}
	for (const Ref<AudioStreamPlayback> &playback : stream_playbacks) {
		if (playback == starting ? !starting_paused : AudioServer::get_singleton()->is_playback_active(playback)) {
			return true;
		}
	}
	return false;
}

float AudioStreamPlayerInternal::get_playback_position() {
	// Return the playback position of the most recently started playback stream.
	if (!stream_playbacks.is_empty()) {
		return AudioServer::get_singleton()->get_playback_position(stream_playbacks[stream_playbacks.size() - 1]);
	}
	return 0;
}

void AudioStreamPlayerInternal::set_playing(bool p_enable) {
	if (p_enable) {
		play_callable.call(0.0);
	} else {
		stop_callable.call();
	}
}

void AudioStreamPlayerInternal::update_playing_state() {
	if (restarting || being_freed) {
		return;
	}
	const bool now = (!stream_playbacks.is_empty() || waiting.stream.is_valid()) && !get_stream_paused();
	if (now != playing_state) {
		playing_state = now;
		const ObjectID player_id = node->get_instance_id();
		node->emit_signal(SNAME("playing_changed"), now);
		if (_is_freed(player_id)) {
			return;
		}
		AudioStreamPlayerServer::get_singleton()->notify_playing_changed(node, now);
	}
}

bool AudioStreamPlayerInternal::is_active() const {
	return active.is_set();
}

void AudioStreamPlayerInternal::set_volume_db(float p_volume_db) {
	if (volume_moving) {
		AudioStreamPlayerServer::get_singleton()->end_volume_move(node);
	}
	volume_db = p_volume_db;
}

void AudioStreamPlayerInternal::set_pitch_scale(float p_pitch_scale) {
	ERR_FAIL_COND(p_pitch_scale <= 0.0);
	pitch_scale = p_pitch_scale;

	for (Ref<AudioStreamPlayback> &playback : stream_playbacks) {
		AudioServer::get_singleton()->set_playback_pitch_scale(playback, pitch_scale);
	}
}

void AudioStreamPlayerInternal::set_max_polyphony(int p_max_polyphony) {
	if (p_max_polyphony > 0) {
		max_polyphony = p_max_polyphony;
	}
}

bool AudioStreamPlayerInternal::has_stream_playback() {
	return !stream_playbacks.is_empty();
}

Ref<AudioStreamPlayback> AudioStreamPlayerInternal::get_stream_playback() {
	ERR_FAIL_COND_V_MSG(stream_playbacks.is_empty(), Ref<AudioStreamPlayback>(), "Player is inactive. Call play() before requesting get_stream_playback().");
	return stream_playbacks[stream_playbacks.size() - 1];
}

void AudioStreamPlayerInternal::set_playback_type(AuSE::PlaybackType p_playback_type) {
	playback_type = p_playback_type;
}

AuSE::PlaybackType AudioStreamPlayerInternal::get_playback_type() const {
	return playback_type;
}

void AudioStreamPlayerInternal::fade_in(float p_duration, int p_curve) {
	waiting = WaitingStream();
	if (!is_playing()) {
		// Start silent; the node applies the gain to the first mix block.
		fade_gain = 0.0f;
		keep_fade_on_play = true;
		const ObjectID player_id = node->get_instance_id();
		play_callable.call(0.0);
		if (_is_freed(player_id)) {
			return;
		}
		keep_fade_on_play = false;
		if (stream_playbacks.is_empty()) {
			fade_gain = 1.0f; // Nothing to play.
			return;
		}
	}
	fade.start(fade_gain, 1.0f, p_duration, p_curve);
	fade.active = true; // A duration of 0 finishes in the next frame and emits `fade_finished` there.
	fade_stop_at_end = false;
}

void AudioStreamPlayerInternal::fade_out(float p_duration, int p_curve, bool p_stop_at_end) {
	waiting = WaitingStream();
	if (stream_playbacks.is_empty()) {
		return;
	}
	fade.start(fade_gain, 0.0f, p_duration, p_curve);
	fade.active = true;
	fade_stop_at_end = p_stop_at_end;
}

void AudioStreamPlayerInternal::crossfade_to(const Ref<AudioStream> &p_stream, float p_duration, int p_curve) {
	ERR_FAIL_COND_MSG(p_stream.is_null(), "Cannot crossfade to a null stream; use fade_out() to fade to silence.");
	// The current playbacks fade out from their gain and stop at the end; the new stream fades in from 0.
	transitioning = false;
	fades_paused = false;
	_move_to_fading_out(p_duration, p_curve);
	const ObjectID player_id = node->get_instance_id();
	if (_assign_stream(p_stream) && !_is_freed(player_id)) {
		node->emit_signal(SNAME("stream_changed"), stream);
	}
	if (!_is_freed(player_id)) {
		fade_in(p_duration, p_curve);
	}
}

void AudioStreamPlayerInternal::transition_to(const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition) {
	ERR_FAIL_COND_MSG(p_stream.is_null(), "Cannot change to a null stream; use fade_out() to fade to silence.");
	ERR_FAIL_COND_MSG(!node->is_inside_tree(), "Cannot change the stream outside the scene tree.");

	// The same stream again goes on, unless it is getting quiet.
	const bool is_current = !stream_playbacks.is_empty() && stream == p_stream;
	if (waiting.stream.is_valid()) {
		if (waiting.stream == p_stream) {
			return;
		}
	} else if (is_current && (fade.active ? fade.to : fade_gain) >= 1.0f) {
		return;
	}

	// Without a transition in the call and in the lists: a crossfade of one second.
	AudioStreamTransition::Mode mode = AudioStreamTransition::MODE_CROSSFADE;
	float fade_out_duration = 1.0f;
	float fade_in_duration = 1.0f;
	int curve = AudioFade::CURVE_EQUAL_POWER;
	const Ref<AudioStreamTransition> transition = p_transition.is_valid() ? p_transition : _find_transition_to(p_stream);
	if (transition.is_valid()) {
		mode = transition->get_mode();
		curve = transition->get_curve();
		fade_out_duration = mode == AudioStreamTransition::MODE_CUT ? 0.0f : transition->get_fade_out_duration();
		fade_in_duration = mode == AudioStreamTransition::MODE_CUT ? 0.0f : transition->get_fade_in_duration();
	}

	fades_paused = get_stream_paused();
	transitioning = true;
	waiting.stream = p_stream;
	waiting.fade_in_duration = fade_in_duration;
	waiting.curve = curve;

	// Everything else gets quiet from the gain it has.
	fade_stop_at_end = false;
	if (is_current) {
		fade.active = false;
	} else if (mode == AudioStreamTransition::MODE_FADE_OUT_IN) {
		// Stays the current stream until it is silent. If it is silent already, nobody waits for it.
		fade.start(fade_gain, 0.0f, fade_gain > 0.0f ? fade_out_duration : 0.0f, curve);
		fade.active = !stream_playbacks.is_empty();
	} else {
		_move_to_fading_out(fade_out_duration, curve);
	}
	for (FadingPlayback &fading : fading_out) {
		fading.fade.start(fading.gain, 0.0f, fade_out_duration, curve);
		fading.fade.active = true; // A duration of 0 stops it in the next frame that is not paused.
	}
	if (fade_out_duration <= 0.0f && !fades_paused) {
		for (uint32_t i = 0; i < fading_out.size();) {
			if (fading_out[i].stream == p_stream) {
				i++;
				continue;
			}
			AudioServer::get_singleton()->stop_playback_stream(fading_out[i].playback);
			fading_out.remove_at_unordered(i);
		}
		if (!is_current) {
			_stop_playbacks();
		}
	}

	if (mode != AudioStreamTransition::MODE_FADE_OUT_IN || _can_start_waiting()) {
		_start_waiting();
	}
}

Ref<AudioStreamTransition> AudioStreamPlayerInternal::_find_transition_to(const Ref<AudioStream> &p_to) const {
	Ref<AudioStream> from;
	Ref<AudioStreamPlayback> playback;
	if (!stream_playbacks.is_empty()) {
		from = stream;
		playback = stream_playbacks[stream_playbacks.size() - 1];
	} else if (waiting.stream.is_valid()) {
		// The stream before ended early: the loudest one that still fades out.
		float loudest = 0.0f;
		for (const FadingPlayback &fading : fading_out) {
			if (fading.gain > loudest) {
				loudest = fading.gain;
				from = fading.stream;
				playback = fading.playback;
			}
		}
	}
	AudioStreamPlayback::TrackInfo info;
	return find_transition(from, playback.is_valid() && playback->get_track_info(info) ? info.stream : from, p_to);
}

// The closest rule of one list. A playlist counts with its file and with its track.
static Ref<AudioStreamTransition> _find_rule_transition(const Ref<AudioStreamTransitions> &p_list, const Ref<AudioStream> &p_from, const Ref<AudioStream> &p_from_track, const Ref<AudioStream> &p_to) {
	if (p_list.is_null()) {
		return Ref<AudioStreamTransition>();
	}
	int closeness = 0;
	Ref<AudioStreamTransitionRule> rule = p_list->find_closest_rule(p_from_track, p_to, closeness);
	if (p_from != p_from_track) {
		int file_closeness = 0;
		const Ref<AudioStreamTransitionRule> file_rule = p_list->find_closest_rule(p_from, p_to, file_closeness);
		if (file_closeness > closeness) { // If both are equally close, the track counts.
			rule = file_rule;
		}
	}
	return rule.is_valid() ? rule->get_transition() : Ref<AudioStreamTransition>();
}

Ref<AudioStreamTransition> AudioStreamPlayerInternal::find_transition(const Ref<AudioStream> &p_from, const Ref<AudioStream> &p_from_track, const Ref<AudioStream> &p_to) const {
	Ref<AudioStreamTransition> found = _find_rule_transition(transitions, p_from, p_from_track, p_to);
	if (found.is_valid()) {
		return found; // The list of the project is not loaded for it.
	}
	const Ref<AudioStreamTransitions> project_list = AudioStreamTransitions::get_project_list();
	found = _find_rule_transition(project_list, p_from, p_from_track, p_to);
	if (found.is_null() && transitions.is_valid()) {
		found = transitions->get_default_transition();
	}
	if (found.is_null() && project_list.is_valid()) {
		found = project_list->get_default_transition();
	}
	return found;
}

// The order of find_transition() for all pairs of tracks. Without a table the tracks follow each other as before.
void AudioStreamPlayerInternal::_set_track_transitions(const Ref<AudioStreamPlayback> &p_playback) const {
	const Vector<Ref<AudioStream>> tracks = p_playback->get_track_streams();
	const uint32_t count = tracks.size();
	if (count < 2) {
		return;
	}
	const Ref<AudioStreamTransitions> project_list = AudioStreamTransitions::get_project_list();
	if (transitions.is_null() && project_list.is_null()) {
		return;
	}

	LocalVector<const AudioStreamTransition *> found;
	found.resize_initialized(count * count);
	Ref<AudioStreamTransition> general;
	for (const Ref<AudioStreamTransitions> &list : { transitions, project_list }) {
		if (list.is_valid()) {
			list->find_track_transitions(tracks, found);
			if (general.is_null()) {
				general = list->get_default_transition();
			}
		}
	}

	TrackTransitions table;
	table.pairs.resize_initialized(count * count);
	for (uint32_t from = 0; from < count; from++) {
		for (uint32_t to = 0; to < count; to++) {
			const uint32_t pair = from * count + to;
			const AudioStreamTransition *transition = found[pair] ? found[pair] : general.ptr();
			if (!transition || tracks[from].is_null() || tracks[to].is_null() || tracks[from] == tracks[to]) {
				continue; // The same track again goes on as before.
			}
			const float longest = 0.5 * MIN(p_playback->get_track_length(from), p_playback->get_track_length(to));
			if (longest <= 0.0f) {
				continue; // Without a known length nobody knows when to start.
			}
			TrackTransition values;
			values.mode = transition->get_mode();
			if (values.mode != AudioStreamTransition::MODE_CUT) {
				values.curve = transition->get_curve();
				values.fade_out_duration = MIN(transition->get_fade_out_duration(), longest);
				values.fade_in_duration = MIN(transition->get_fade_in_duration(), longest);
			}
			int64_t index = table.transitions.find(values);
			if (index < 0) {
				index = table.transitions.size();
				table.transitions.push_back(values);
			}
			table.pairs[pair] = index + 1;
		}
	}
	if (!table.transitions.is_empty()) {
		p_playback->set_track_transitions(table);
	}
}

bool AudioStreamPlayerInternal::_can_start_waiting() const {
	if (!stream_playbacks.is_empty() && stream != waiting.stream) {
		return false;
	}
	for (const FadingPlayback &fading : fading_out) {
		if (fading.stream != waiting.stream) {
			return false;
		}
	}
	return true;
}

void AudioStreamPlayerInternal::_start_waiting() {
	const WaitingStream next = waiting;
	waiting = WaitingStream();
	const bool goes_on = !stream_playbacks.is_empty(); // Only the waiting stream itself can still be here.
	bool comes_back = false;
	if (!goes_on) {
		// If it can still be heard, it comes back where it is. Of two copies the louder one.
		uint32_t loudest = UINT32_MAX;
		for (uint32_t i = 0; i < fading_out.size(); i++) {
			const FadingPlayback &fading = fading_out[i];
			if (fading.stream == next.stream && fading.gain > 0.0f && !_has_ended(fading.playback) && (loudest == UINT32_MAX || fading.gain > fading_out[loudest].gain)) {
				loudest = i;
			}
		}
		comes_back = loudest != UINT32_MAX;
		if (comes_back) {
			stream_playbacks.push_back(fading_out[loudest].playback);
			fade_gain = fading_out[loudest].gain;
			fading_out.remove_at_unordered(loudest);
		} else {
			fade_gain = next.fade_in_duration > 0.0f ? 0.0f : 1.0f; // At once means that the first block is loud too.
		}
	}
	fade.start(fade_gain, 1.0f, next.fade_in_duration, next.curve);
	fade.active = true; // A duration of 0 finishes in the next frame and emits `fade_finished` there.
	fade_stop_at_end = false;
	if (goes_on) {
		return;
	}

	const ObjectID player_id = node->get_instance_id();
	_assign_stream(next.stream);
	if (_is_freed(player_id)) {
		return;
	}
	if (!comes_back) {
		keep_fade_on_play = true;
		play_callable.call(0.0);
		if (_is_freed(player_id)) {
			return;
		}
		keep_fade_on_play = false;
		if (stream_playbacks.is_empty()) {
			fade.active = false; // Nothing to play.
			fade_gain = 1.0f;
		}
	}
	// After the start, so handlers see a player that plays.
	node->emit_signal(SNAME("stream_changed"), stream);
}

bool AudioStreamPlayerInternal::is_fading() const {
	return fade.active || !fading_out.is_empty() || waiting.stream.is_valid();
}

static HashMap<StringName, Vector<AudioFrame>> _scale_bus_volumes(const HashMap<StringName, Vector<AudioFrame>> &p_bus_volumes, float p_gain) {
	HashMap<StringName, Vector<AudioFrame>> scaled(p_bus_volumes);
	for (KeyValue<StringName, Vector<AudioFrame>> &E : scaled) {
		for (AudioFrame &frame : E.value) {
			frame *= p_gain;
		}
	}
	return scaled;
}

void AudioStreamPlayerInternal::apply_bus_volumes(const HashMap<StringName, Vector<AudioFrame>> &p_bus_volumes) {
	volumes_dirty = false;
	AudioServer *audio_server = AudioServer::get_singleton();
	if (!stream_playbacks.is_empty()) {
		// Unfaded players pass the map through, as before.
		const HashMap<StringName, Vector<AudioFrame>> faded = fade_gain == 1.0f ? HashMap<StringName, Vector<AudioFrame>>() : _scale_bus_volumes(p_bus_volumes, fade_gain);
		for (const Ref<AudioStreamPlayback> &playback : stream_playbacks) {
			audio_server->set_playback_bus_volumes_linear(playback, fade_gain == 1.0f ? p_bus_volumes : faded);
		}
	}
	for (const FadingPlayback &fading : fading_out) {
		audio_server->set_playback_bus_volumes_linear(fading.playback, _scale_bus_volumes(p_bus_volumes, fading.gain));
	}
}

void AudioStreamPlayerInternal::update_place_of_fading_out(float p_highshelf_gain, float p_attenuation_cutoff_hz, float p_doppler) {
	if (!transitioning) {
		return; // The old stream of crossfade_to() keeps its values, as before.
	}
	for (const FadingPlayback &fading : fading_out) {
		AudioServer::get_singleton()->set_playback_highshelf_params(fading.playback, p_highshelf_gain, p_attenuation_cutoff_hz);
		AudioServer::get_singleton()->set_playback_pitch_scale(fading.playback, fading.pitch_scale * p_doppler);
	}
}

Vector<AudioFrame> AudioStreamPlayerInternal::get_faded_volumes(const Vector<AudioFrame> &p_volumes) const {
	Vector<AudioFrame> faded = p_volumes;
	if (fade_gain != 1.0f) {
		for (AudioFrame &frame : faded) {
			frame *= fade_gain;
		}
	}
	return faded;
}

int AudioStreamPlayerInternal::get_current_track_index() {
	if (stream_playbacks.is_empty()) {
		return -1;
	}
	AudioStreamPlayback::TrackInfo info;
	return stream_playbacks[stream_playbacks.size() - 1]->get_track_info(info) ? info.index : 0;
}

Ref<AudioStream> AudioStreamPlayerInternal::get_current_track_stream() {
	if (stream_playbacks.is_empty()) {
		return Ref<AudioStream>();
	}
	AudioStreamPlayback::TrackInfo info;
	return stream_playbacks[stream_playbacks.size() - 1]->get_track_info(info) ? info.stream : stream;
}

double AudioStreamPlayerInternal::get_track_position() {
	if (stream_playbacks.is_empty()) {
		return 0.0;
	}
	AudioStreamPlayback::TrackInfo info;
	return stream_playbacks[stream_playbacks.size() - 1]->get_track_info(info) ? info.position : (double)get_playback_position();
}

double AudioStreamPlayerInternal::get_position_in_playlist() {
	if (stream_playbacks.is_empty()) {
		return 0.0;
	}
	AudioStreamPlayback::TrackInfo info;
	return stream_playbacks[stream_playbacks.size() - 1]->get_track_info(info) ? info.list_position : (double)get_playback_position();
}

bool AudioStreamPlayerInternal::is_playlist() const {
	return stream.is_valid() && stream->get_playlist_size() >= 0;
}

bool AudioStreamPlayerInternal::step_tracks(int p_amount, bool p_forward) {
	ERR_FAIL_COND_V_MSG(p_amount < 0, false, "The amount must not be negative.");
	if (p_amount == 0) {
		return false;
	}
	return move_track(AudioStreamPlayback::TRACK_MOVE_STEP, p_forward ? p_amount : -p_amount);
}

bool AudioStreamPlayerInternal::move_track(AudioStreamPlayback::TrackMove p_move, int p_value) {
	ERR_FAIL_COND_V_MSG(!node->is_inside_tree(), false, "Cannot change the track outside the scene tree.");
	ERR_FAIL_COND_V_MSG(!is_playlist(), false, "The stream is no AudioStreamPlaylist.");
	const bool to_index = p_move == AudioStreamPlayback::TRACK_MOVE_TO;
	const int size = stream->get_playlist_size();
	ERR_FAIL_COND_V_MSG(to_index && (p_value < 0 || p_value >= size), false, vformat("Track %d is not in the playlist, it has %d tracks.", p_value, size));
	bool can_play = false;
	for (int i = 0; i < size && !can_play; i++) {
		can_play = stream->can_play_track(i);
	}
	ERR_FAIL_COND_V_MSG(!can_play, false, "The playlist has no track that can play.");
	if (to_index && !stream->can_play_track(p_value)) {
		ERR_PRINT(vformat("Track %d of the playlist cannot play. The next one comes.", p_value));
	}

	if (!stream_playbacks.is_empty()) {
		const Ref<AudioStreamPlayback> playback = stream_playbacks[stream_playbacks.size() - 1];
		if (playback->move_track(p_move, p_value)) {
			return true;
		}
	}
	if (waiting.stream.is_valid()) {
		return false; // The playlist has ended, and transition_to() goes on to the next stream.
	}

	start_track = to_index ? p_value : -1;
	const ObjectID player_id = node->get_instance_id();
	play_callable.call(0.0);
	if (_is_freed(player_id)) {
		return true; // It played.
	}
	start_track = -1;
	return !stream_playbacks.is_empty();
}

bool AudioStreamPlayerInternal::has_sound() {
	return has_stream_playback() || is_playing() || get_stream_paused();
}

bool AudioStreamPlayerInternal::try_play(float p_from_position) {
	if (stream.is_null()) {
		return false;
	}
	const ObjectID player_id = node->get_instance_id();
	play_callable.call(p_from_position);
	return _is_freed(player_id) || has_stream_playback(); // A handler that freed it heard it play.
}

bool AudioStreamPlayerInternal::try_stop(float p_fade_time) {
	if (!has_sound()) {
		return false;
	}
	if (p_fade_time > 0.0f && !get_stream_paused()) {
		fade_out(p_fade_time, AudioMixerServer::FADE_CURVE_LINEAR, true);
	} else {
		stop_callable.call(); // A fade does not run on a paused player.
	}
	return true;
}

bool AudioStreamPlayerInternal::try_pause() {
	if (!has_sound() || get_stream_paused()) {
		return false;
	}
	const ObjectID player_id = node->get_instance_id();
	set_stream_paused(true);
	return _is_freed(player_id) || get_stream_paused();
}

bool AudioStreamPlayerInternal::try_resume() {
	if (!get_stream_paused()) {
		return false;
	}
	set_stream_paused(false);
	return true;
}

Error AudioStreamPlayerInternal::check_command(const AudioCommand &p_command, String &r_message) {
	const AudioCommand::Command type = p_command.get_command();
	if ((int)type < 0 || (int)type > (int)AudioCommand::COMMAND_USE_TRANSITION) {
		r_message = vformat("%d is not a valid command.", (int)type);
	} else if ((type == AudioCommand::COMMAND_CROSS_FADE || type == AudioCommand::COMMAND_USE_TRANSITION) && p_command.get_stream_path().is_empty()) {
		r_message = "the command needs a stream_path.";
	} else if (type == AudioCommand::COMMAND_SET_PITCH && p_command.get_pitch_scale() <= 0.0f) {
		r_message = "pitch_scale must be greater than 0.";
	} else if (type == AudioCommand::COMMAND_SWITCH_TO_CLIP && p_command.get_clip_name() == StringName()) {
		r_message = "the command needs a clip_name.";
	} else {
		r_message = p_command.get_volume_error();
		if (r_message.is_empty()) {
			return OK;
		}
	}
	return ERR_INVALID_PARAMETER;
}

bool AudioStreamPlayerInternal::is_playlist_command(const AudioCommand &p_command) {
	switch (p_command.get_command()) {
		case AudioCommand::COMMAND_SET_QUEUE_INDEX:
		case AudioCommand::COMMAND_PLAY_NEXT:
		case AudioCommand::COMMAND_PLAY_PREVIOUS:
		case AudioCommand::COMMAND_RESTART_TRACK:
		case AudioCommand::COMMAND_FINISH_TRACK:
			return true;
		default:
			return false;
	}
}

String AudioStreamPlayerInternal::get_command_need(const AudioCommand &p_command) {
	if (is_playlist_command(p_command)) {
		return "can change its track";
	}
	switch (p_command.get_command()) {
		case AudioCommand::COMMAND_PLAY:
		case AudioCommand::COMMAND_TOGGLE:
		case AudioCommand::COMMAND_FADE_IN:
		case AudioCommand::COMMAND_CROSS_FADE:
		case AudioCommand::COMMAND_USE_TRANSITION:
			return "has a stream";
		case AudioCommand::COMMAND_RESUME:
			return "is paused";
		case AudioCommand::COMMAND_SWITCH_TO_CLIP:
			return "plays an AudioStreamInteractive";
		default:
			return "is playing";
	}
}

bool AudioStreamPlayerInternal::takes_command_stream(const AudioCommand &p_command) {
	switch (p_command.get_command()) {
		case AudioCommand::COMMAND_PLAY:
		case AudioCommand::COMMAND_FADE_IN:
		case AudioCommand::COMMAND_CROSS_FADE:
		case AudioCommand::COMMAND_USE_TRANSITION:
			return true;
		case AudioCommand::COMMAND_TOGGLE:
			return !has_sound(); // Else it stops.
		default:
			return false;
	}
}

bool AudioStreamPlayerInternal::run_command(const AudioCommand &p_command, const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition) {
	const AudioCommand::Command type = p_command.get_command();
	const float fade_time = MAX(0.0f, p_command.get_fade_time());
	const AudioMixerServer::FadeCurve curve = p_command.get_fade_curve();
	const ObjectID player_id = node->get_instance_id();
	if (is_playlist_command(p_command) && !is_playlist()) {
		return false;
	}

	switch (type) {
		case AudioCommand::COMMAND_PLAY:
		case AudioCommand::COMMAND_TOGGLE: {
			if (type == AudioCommand::COMMAND_TOGGLE && has_sound()) {
				return try_stop(fade_time);
			}
			if (p_stream.is_valid()) {
				set_stream(p_stream);
				if (_is_freed(player_id)) {
					return false; // By the end of the old stream. The new one never played.
				}
			}
			return try_play(p_command.get_position());
		}
		case AudioCommand::COMMAND_STOP:
			return try_stop(fade_time);
		case AudioCommand::COMMAND_PAUSE:
			return try_pause();
		case AudioCommand::COMMAND_RESUME:
			return try_resume();
		case AudioCommand::COMMAND_FADE_IN:
		case AudioCommand::COMMAND_CROSS_FADE: {
			if (p_stream.is_valid()) {
				crossfade_to(p_stream, fade_time, curve);
			} else {
				fade_in(fade_time, curve);
			}
			return _is_freed(player_id) || has_stream_playback();
		}
		case AudioCommand::COMMAND_FADE_OUT: {
			if (!has_sound()) {
				return false;
			}
			fade_out(fade_time, curve, true);
			return true;
		}
		case AudioCommand::COMMAND_SET_VOLUME: {
			AudioStreamPlayerServer::get_singleton()->set_player_volume(node, p_command.get_volume_db(), fade_time);
			return true;
		}
		case AudioCommand::COMMAND_SET_PITCH: {
			set_pitch_scale(p_command.get_pitch_scale());
			return true;
		}
		case AudioCommand::COMMAND_SEEK: {
			if (!has_stream_playback()) {
				return false;
			}
			// A seek starts a new playback. It does nothing on a paused player.
			const Ref<AudioStreamPlayback> before = get_stream_playback();
			seek(p_command.get_position());
			return has_stream_playback() && get_stream_playback() != before;
		}
		case AudioCommand::COMMAND_SWITCH_TO_CLIP: {
			if (!has_stream_playback()) {
				return false;
			}
			// AudioStreamPlaybackInteractive lives in the optional interactive_music module, so it is called by name.
			const Ref<AudioStreamPlayback> playback = get_stream_playback();
			if (!playback->has_method(SNAME("switch_to_clip_by_name"))) {
				return false;
			}
			playback->call(SNAME("switch_to_clip_by_name"), p_command.get_clip_name());
			return true;
		}
		case AudioCommand::COMMAND_SET_QUEUE_INDEX:
			return move_track(AudioStreamPlayback::TRACK_MOVE_TO, p_command.get_queue_index());
		case AudioCommand::COMMAND_PLAY_NEXT:
			return step_tracks(1, true);
		case AudioCommand::COMMAND_PLAY_PREVIOUS:
			return step_tracks(1, false);
		case AudioCommand::COMMAND_RESTART_TRACK:
			return move_track(AudioStreamPlayback::TRACK_MOVE_RESTART);
		case AudioCommand::COMMAND_FINISH_TRACK:
			return move_track(AudioStreamPlayback::TRACK_MOVE_FINISH);
		case AudioCommand::COMMAND_USE_TRANSITION: {
			transition_to(p_stream, p_transition); // The stream that plays already goes on.
			return _is_freed(player_id) || has_sound();
		}
		default:
			return false; // Works at other places only.
	}
}

Error AudioStreamPlayerInternal::execute(const Ref<AudioCommand> &p_command) {
	ERR_FAIL_COND_V_MSG(p_command.is_null(), ERR_INVALID_PARAMETER, "The audio command is null.");
	const String player_name = node->get_name();
	ERR_FAIL_COND_V_MSG(!node->is_inside_tree(), ERR_UNCONFIGURED, vformat("The player '%s' is not in the scene tree. Nothing was changed.", player_name));
	const Ref<AudioCommand> held = p_command; // A signal handler may drop the last reference while it runs.
	const AudioCommand::Command type = held->get_command();
	const String label = AudioCommand::get_command_label(type);

	String message;
	Error err = check_command(**held, message);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("'%s' failed on the player '%s': %s", label, player_name, message));
	ERR_FAIL_COND_V_MSG(type == AudioCommand::COMMAND_STOP_ALL, ERR_UNAVAILABLE, "'Stop All' works on AudioStreamPlayerServer.");
	ERR_FAIL_COND_V_MSG(!(AudioCommand::get_command_places(type) & AudioCommand::PLACE_PLAYER), ERR_UNAVAILABLE, vformat("'%s' works on AudioMixerServer channels, not on a player.", label));
	ERR_FAIL_COND_V_MSG(is_playlist_command(**held) && !is_playlist(), ERR_UNAVAILABLE, vformat("'%s' needs a playlist on the player '%s'.", label, player_name));

	Ref<AudioStream> command_stream;
	if (!held->get_stream_path().is_empty() && takes_command_stream(**held)) {
		err = AudioCommandRegistry::load_stream(held->get_stream_path(), command_stream, message);
		ERR_FAIL_COND_V_MSG(err != OK, err, vformat("'%s' failed on the player '%s': %s", label, player_name, message));
	}
	Ref<AudioStreamTransition> transition;
	if (type == AudioCommand::COMMAND_USE_TRANSITION && !held->get_transition_path().is_empty()) {
		err = AudioCommandRegistry::load_transition(held->get_transition_path(), transition, message);
		ERR_FAIL_COND_V_MSG(err != OK, err, vformat("'%s' failed on the player '%s': %s", label, player_name, message));
	}
	const ObjectID player_id = node->get_instance_id();
	const bool done = run_command(**held, command_stream, transition);
	ERR_FAIL_COND_V_MSG(!done && _is_freed(player_id), ERR_UNAVAILABLE, vformat("'%s' ended early: the player '%s' was freed by a signal.", label, player_name));
	ERR_FAIL_COND_V_MSG(!done, ERR_UNAVAILABLE, vformat("'%s' needs a player that %s. Nothing was changed on '%s'.", label, get_command_need(**held), player_name));
	if (held->get_loop_mode() != AudioCommand::LOOP_MODE_CHANNEL) {
		WARN_PRINT(vformat("'%s' on the player '%s': loop_mode is not used, the stream of the player decides.", label, player_name));
	}
	return OK;
}

Error AudioStreamPlayerInternal::execute_commands(const Ref<AudioCommands> &p_commands) {
	ERR_FAIL_COND_V_MSG(p_commands.is_null(), ERR_INVALID_PARAMETER, "The AudioCommands resource is null.");
	const TypedArray<AudioCommand> commands = p_commands->get_commands().duplicate(); // A signal handler may change the list.
	const String player_name = node->get_name();
	const ObjectID player_id = node->get_instance_id();
	Error first_error = OK;
	for (int i = 0; i < commands.size(); i++) {
		const Error err = execute(commands[i]);
		if (first_error == OK) {
			first_error = err;
		}
		const int left = commands.size() - 1 - i;
		if (left > 0 && _is_freed(player_id)) {
			ERR_PRINT(vformat("The player '%s' was freed by a signal of command %d. %d more did not run.", player_name, i + 1, left));
			return first_error == OK ? ERR_UNCONFIGURED : first_error;
		}
	}
	return first_error;
}

StringName AudioStreamPlayerInternal::get_bus() const {
	const String bus_name = bus;
	for (int i = 0; i < AudioServer::get_singleton()->get_bus_count(); i++) {
		if (AudioServer::get_singleton()->get_bus_name(i) == bus_name) {
			return bus;
		}
	}
	return SceneStringName(Master);
}

AudioStreamPlayerInternal::AudioStreamPlayerInternal(Node *p_node, const Callable &p_play_callable, const Callable &p_stop_callable, bool p_physical) {
	node = p_node;
	play_callable = p_play_callable;
	stop_callable = p_stop_callable;
	physical = p_physical;
	bus = SceneStringName(Master);

	AudioServer::get_singleton()->connect("bus_layout_changed", callable_mp((Object *)node, &Object::notify_property_list_changed));
	AudioServer::get_singleton()->connect("bus_renamed", callable_mp((Object *)node, &Object::notify_property_list_changed).unbind(3));
}
