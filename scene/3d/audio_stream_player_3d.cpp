/**************************************************************************/
/*  audio_stream_player_3d.cpp                                            */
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

#include "audio_stream_player_3d.h"
#include "audio_stream_player_3d.compat.inc"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/audio_listener_3d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/velocity_tracker_3d.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_speaker_internal.h"
#include "scene/audio/audio_stream_player_internal.h"
#include "scene/main/viewport.h"
#include "scene/resources/audio/audio_stream.h"
#include "servers/audio/audio_server.h"
#include "servers/subtitle/subtitle.h"

#ifndef PHYSICS_3D_DISABLED
#include "scene/3d/physics/area_3d.h"
#include "servers/physics_3d/physics_server_3d.h"
#endif // PHYSICS_3D_DISABLED

#ifndef PHYSICS_3D_DISABLED
void AudioStreamPlayer3D::_calc_reverb_vol(Area3D *area, Vector3 listener_area_pos, const FixedVector<AudioFrame, VOLUME_VECTOR_SIZE> &direct_path_vol, FixedVector<AudioFrame, VOLUME_VECTOR_SIZE> &reverb_vol) {
	reverb_vol.resize_uninitialized(VOLUME_VECTOR_SIZE);
	for (AudioFrame &frame : reverb_vol) {
		frame = AudioFrame(0, 0);
	}

	float uniformity = area->get_reverb_uniformity();
	float area_send = area->get_reverb_amount();

	if (uniformity > 0.0) {
		float distance = listener_area_pos.length();
		float attenuation = Math::db_to_linear(AudioSpeakerInternal::get_attenuation_db(_get_place(), distance));

		// Determine the fraction of sound that would come from each speaker if they were all driven uniformly.
		float center_val[3] = { 0.5f, 0.25f, 0.16666f };
		int channel_count = AudioServer::get_singleton()->get_channel_count();
		AudioFrame center_frame(center_val[channel_count - 1], center_val[channel_count - 1]);

		if (attenuation < 1.0) {
			//pan the uniform sound
			Vector3 rev_pos = listener_area_pos;
			rev_pos.y = 0;
			rev_pos.normalize();

			// Stereo pair.
			float c = rev_pos.x * 0.5 + 0.5;
			reverb_vol[0].left = 1.0 - c;
			reverb_vol[0].right = c;

			if (channel_count >= 3) {
				// Center pair + Side pair
				float xl = Vector3(-1, 0, -1).normalized().dot(rev_pos) * 0.5 + 0.5;
				float xr = Vector3(1, 0, -1).normalized().dot(rev_pos) * 0.5 + 0.5;

				reverb_vol[1].left = xl;
				reverb_vol[1].right = xr;
				reverb_vol[2].left = 1.0 - xr;
				reverb_vol[2].right = 1.0 - xl;
			}

			if (channel_count >= 4) {
				// Rear pair
				// FIXME: Not sure what math should be done here
				reverb_vol[3].left = 1.0 - c;
				reverb_vol[3].right = c;
			}

			for (int i = 0; i < channel_count; i++) {
				reverb_vol[i] = reverb_vol[i].lerp(center_frame, attenuation);
			}
		} else {
			for (int i = 0; i < channel_count; i++) {
				reverb_vol[i] = center_frame;
			}
		}

		for (int i = 0; i < channel_count; i++) {
			reverb_vol[i] = direct_path_vol[i].lerp(reverb_vol[i] * attenuation, uniformity);
			reverb_vol[i] *= area_send;
		}

	} else {
		for (int i = 0; i < 4; i++) {
			reverb_vol[i] = direct_path_vol[i] * area_send;
		}
	}
}
#endif // PHYSICS_3D_DISABLED

AudioPlace3D AudioStreamPlayer3D::_get_place() const {
	AudioPlace3D place;
	place.transform = get_global_transform();
	place.volume_db = internal->volume_db;
	place.unit_size = unit_size;
	place.max_db = max_db;
	place.max_distance = max_distance;
	place.panning_strength = cached_global_panning_strength * panning_strength;
	place.attenuation_model = attenuation_model;
	place.attenuation_filter_db = attenuation_filter_db;
	place.emission_angle_enabled = emission_angle_enabled;
	place.emission_angle = emission_angle;
	place.emission_angle_filter_attenuation_db = emission_angle_filter_attenuation_db;
	return place;
}

void AudioStreamPlayer3D::_notification(int p_what) {
	internal->notification(p_what);
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			velocity_tracker->reset(get_global_transform().origin);
			AudioServer::get_singleton()->add_listener_changed_callback(_listener_changed_cb, this);
		} break;

		case NOTIFICATION_EXIT_TREE: {
			AudioServer::get_singleton()->remove_listener_changed_callback(_listener_changed_cb, this);
		} break;

		case NOTIFICATION_TRANSFORM_CHANGED: {
			if (doppler_tracking != DOPPLER_TRACKING_DISABLED) {
				velocity_tracker->update_position(get_global_transform().origin);
			}
		} break;

		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			// Update anything related to position first, if possible of course.
			Vector<AudioFrame> volume_vector;
			if (setplay.get() >= 0 || (internal->active.is_set() && last_mix_count != AudioServer::get_singleton()->get_mix_count()) || force_update_panning) {
				force_update_panning = false;
				volume_vector = _update_panning();
				last_mix_count = AudioServer::get_singleton()->get_mix_count();
			}

			if (setplayback.is_valid() && setplay.get() >= 0) {
				const bool start_paused = internal->take_starting();
				// A change that was turned around in the same frame has dropped it.
				if (internal->stream_playbacks.has(setplayback)) {
					internal->active.set();
					HashMap<StringName, Vector<AudioFrame>> bus_map;
					bus_map[_get_actual_bus()] = internal->get_faded_volumes(volume_vector);
					AudioServer::get_singleton()->start_playback_stream(setplayback, bus_map, setplay.get(), actual_pitch_scale, linear_attenuation, attenuation_filter_cutoff_hz, start_paused);
				}
				setplayback.unref();
				setplay.set(-1);
			}

			if (internal->active.is_set()) {
				internal->process();
			}
			internal->ensure_playback_limit();
		} break;
	}
}

#ifndef PHYSICS_3D_DISABLED
// Interacts with PhysicsServer3D, so can only be called during _physics_process
Area3D *AudioStreamPlayer3D::_get_overriding_area() {
	if (area_mask == 0) {
		return nullptr;
	}

	//check if any area is diverting sound into a bus
	Ref<World3D> world_3d = get_world_3d();
	ERR_FAIL_COND_V(world_3d.is_null(), nullptr);

	Vector3 global_pos = get_global_transform().origin;

	PhysicsDirectSpaceState3D *space_state = PhysicsServer3D::get_singleton()->space_get_direct_state(world_3d->get_space());

	PS3DT::ShapeResult sr[MAX_INTERSECT_AREAS];

	PS3DT::PointParameters point_params;
	point_params.position = global_pos;
	point_params.collision_mask = area_mask;
	point_params.collide_with_bodies = false;
	point_params.collide_with_areas = true;

	int areas = space_state->intersect_point(point_params, sr, MAX_INTERSECT_AREAS);

	for (int i = 0; i < areas; i++) {
		if (!sr[i].collider_id.is_valid()) {
			continue;
		}
		Area3D *tarea = ObjectDB::get_instance<Area3D>(sr[i].collider_id);
		if (!tarea) {
			continue;
		}

		if (!tarea->is_overriding_audio_bus() && !tarea->is_using_reverb_bus()) {
			continue;
		}

		return tarea;
	}
	return nullptr;
}
#endif // PHYSICS_3D_DISABLED

// Interacts with PhysicsServer3D, so can only be called during _physics_process.
StringName AudioStreamPlayer3D::_get_actual_bus() {
#ifndef PHYSICS_3D_DISABLED
	Area3D *overriding_area = _get_overriding_area();
	if (overriding_area && overriding_area->is_overriding_audio_bus() && !overriding_area->is_using_reverb_bus()) {
		return overriding_area->get_audio_bus_name();
	}
#endif // PHYSICS_3D_DISABLED
	return internal->bus;
}

static float _get_max_volume(const FixedVector<AudioFrame, AuSC::MAX_CHANNELS_PER_BUS> &p_src_volume_vector) {
	float max_vol = 0.0;
	for (const AudioFrame &frame : p_src_volume_vector) {
		max_vol = MAX(max_vol, MAX(frame.left, frame.right));
	}
	return max_vol;
}

// Interacts with PhysicsServer3D, so can only be called during _physics_process.
Vector<AudioFrame> AudioStreamPlayer3D::_update_panning() {
	Vector<AudioFrame> output_volume_vector;
	output_volume_vector.resize(VOLUME_VECTOR_SIZE);
	output_volume_vector.fill(AudioFrame(0, 0));

	if (!internal->active.is_set() || internal->stream.is_null()) {
		return output_volume_vector;
	}

	Vector3 linear_velocity;

	//compute linear velocity for doppler
	if (doppler_tracking != DOPPLER_TRACKING_DISABLED) {
		linear_velocity = velocity_tracker->get_tracked_linear_velocity();
	}

	const AudioPlace3D place = _get_place();
	const Vector3 global_pos = place.transform.origin;

	Ref<World3D> world_3d = get_world_3d();
	ERR_FAIL_COND_V(world_3d.is_null(), output_volume_vector);

	HashSet<Camera3D *> cameras(world_3d->get_cameras());
	cameras.insert(get_viewport()->get_camera_3d());

#ifndef PHYSICS_3D_DISABLED
	PhysicsDirectSpaceState3D *space_state = PhysicsServer3D::get_singleton()->space_get_direct_state(world_3d->get_space());
	Area3D *area = _get_overriding_area();
#endif // PHYSICS_3D_DISABLED

	// set pitch to default value
	// this will only change if the Doppler effect is activated
	actual_pitch_scale = internal->pitch_scale;

	Vector<AudioFrame> output_reverb_vector;
	output_reverb_vector.resize(VOLUME_VECTOR_SIZE);
	output_reverb_vector.fill(AudioFrame(0, 0));

	// keep track of a weighted average of the pitch
	float pitch_scale_sum = 0.0F;
	float pitch_scale_weight = 0.0F;

	bool has_any_listener_in_range = false;
	linear_attenuation = 0;
	for (Camera3D *camera : cameras) {
		Node3D *listener_node = AudioSpeakerInternal::get_listener_3d(camera);
		if (!listener_node) {
			continue;
		}

		Vector3 local_pos = listener_node->get_global_transform().orthonormalized().affine_inverse().xform(global_pos);

		float dist = local_pos.length();

#ifndef PHYSICS_3D_DISABLED
		Vector3 area_sound_pos;
		Vector3 listener_area_pos;

		if (area && area->is_using_reverb_bus() && area->get_reverb_uniformity() > 0) {
			area_sound_pos = space_state->get_closest_point_to_object_volume(area->get_rid(), listener_node->get_global_transform().origin);
			listener_area_pos = listener_node->get_global_transform().affine_inverse().xform(area_sound_pos);
		}
#endif // PHYSICS_3D_DISABLED

		if (max_distance > 0) {
			float total_max = max_distance;

#ifndef PHYSICS_3D_DISABLED
			if (area && area->is_using_reverb_bus() && area->get_reverb_uniformity() > 0) {
				total_max = MAX(total_max, listener_area_pos.length());
			}
#endif // PHYSICS_3D_DISABLED
			if (dist > total_max || total_max > max_distance) {
				continue; //can't hear this sound in this listener
			}
		}
		has_any_listener_in_range = true;

		AudioSpeakerInternal::ListenerVolumes listener_volume_vector;
		linear_attenuation = MAX(linear_attenuation, AudioSpeakerInternal::calculate_volumes_3d(place, listener_node->get_global_transform().origin, local_pos, listener_volume_vector));

		AudioSpeakerInternal::apply_max_volumes(output_volume_vector.ptrw(), listener_volume_vector);

#ifndef PHYSICS_3D_DISABLED

		if (area && area->is_using_reverb_bus()) {
			FixedVector<AudioFrame, VOLUME_VECTOR_SIZE> listener_reverb_vector;
			_calc_reverb_vol(area, listener_area_pos, listener_volume_vector, listener_reverb_vector);
			AudioSpeakerInternal::apply_max_volumes(output_reverb_vector.ptrw(), listener_reverb_vector);
		}
#endif

		if (doppler_tracking != DOPPLER_TRACKING_DISABLED) {
			Vector3 listener_velocity;

			AudioListener3D *listener = Object::cast_to<AudioListener3D>(listener_node);
			if (listener) {
				listener_velocity = listener->get_doppler_tracked_velocity();
			} else {
				listener_velocity = camera->get_doppler_tracked_velocity();
			}

			const Vector3 local_velocity = listener_node->get_global_transform().orthonormalized().basis.xform_inv(linear_velocity - listener_velocity);
			if (local_velocity != Vector3()) {
				const float approaching = local_pos.normalized().dot(local_velocity.normalized());
				const float velocity = local_velocity.length();
				static constexpr float speed_of_sound = 343.0F;

				float doppler_pitch_scale = internal->pitch_scale * speed_of_sound / (speed_of_sound + velocity * approaching);

				// limit the pitch scale, so we do not get execeedingly extreme pitch effects in edge cases
				doppler_pitch_scale = CLAMP(doppler_pitch_scale, (1.0F / 8.0F), 8.0F);

				// just use the maximum volume of the current volume vector as weight
				// so the pitch effect fades out with lower volumes
				float weight = _get_max_volume(listener_volume_vector);
				pitch_scale_sum += weight * doppler_pitch_scale;
				pitch_scale_weight += weight;
			}
		}
	}

	if (pitch_scale_weight > 0.0F) {
		actual_pitch_scale = pitch_scale_sum / pitch_scale_weight;
	}

	for (Ref<AudioStreamPlayback> &playback : internal->stream_playbacks) {
		AudioServer::get_singleton()->set_playback_highshelf_params(playback, linear_attenuation, attenuation_filter_cutoff_hz);
	}
	internal->update_place_of_fading_out(linear_attenuation, attenuation_filter_cutoff_hz, actual_pitch_scale / internal->pitch_scale);

	bus_volumes.clear();
	if (has_any_listener_in_range) {
#ifndef PHYSICS_3D_DISABLED
		if (area) {
			if (area->is_overriding_audio_bus()) {
				//override audio bus
				bus_volumes[area->get_audio_bus_name()] = output_volume_vector;
			}

			if (area->is_using_reverb_bus()) {
				StringName reverb_bus_name = area->get_reverb_bus_name();
				bus_volumes[reverb_bus_name] = output_reverb_vector;
			}
		} else
#endif // PHYSICS_3D_DISABLED
		{
			bus_volumes[internal->bus] = output_volume_vector;
		}
	}

	// If no listeners are in range and this was the case last frame, then we can skip setting any audio.
	const bool skip_setting_volumes = !has_any_listener_in_range && was_further_than_max_distance_last_frame;
	was_further_than_max_distance_last_frame = !has_any_listener_in_range;

	if (!skip_setting_volumes) {
		internal->apply_bus_volumes(bus_volumes);

		for (Ref<AudioStreamPlayback> &playback : internal->stream_playbacks) {
			AudioServer::get_singleton()->set_playback_pitch_scale(playback, actual_pitch_scale);
			if (playback->get_is_sample()) {
				Ref<AudioSamplePlayback> sample_playback = playback->get_sample_playback();
				if (sample_playback.is_valid()) {
					AudioServer::get_singleton()->update_sample_playback_pitch_scale(sample_playback, actual_pitch_scale);
				}
			}
		}
	}
	return output_volume_vector;
}

void AudioStreamPlayer3D::set_stream(Ref<AudioStream> p_stream) {
	internal->set_stream(p_stream);
}

bool AudioStreamPlayer3D::set_cached_audio_stream(const String &p_path) {
	return internal->set_cached_stream(p_path);
}

Ref<AudioStream> AudioStreamPlayer3D::get_stream() const {
	return internal->stream;
}

void AudioStreamPlayer3D::set_transitions(const Ref<AudioStreamTransitions> &p_transitions) {
	internal->transitions = p_transitions;
}

Ref<AudioStreamTransitions> AudioStreamPlayer3D::get_transitions() const {
	return internal->transitions;
}

void AudioStreamPlayer3D::set_subtitle_path(const String &p_subtitle_path) {
	internal->subtitle_path = p_subtitle_path;
}

String AudioStreamPlayer3D::get_subtitle_path() const {
	return internal->subtitle_path;
}

void AudioStreamPlayer3D::set_volume_db(float p_volume) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_volume), "Volume can't be set to NaN.");
	internal->set_volume_db(p_volume);
}

float AudioStreamPlayer3D::get_volume_db() const {
	return internal->volume_db;
}

void AudioStreamPlayer3D::set_volume_linear(float p_volume) {
	set_volume_db(Math::linear_to_db(p_volume));
}

float AudioStreamPlayer3D::get_volume_linear() const {
	return Math::db_to_linear(get_volume_db());
}

void AudioStreamPlayer3D::set_unit_size(float p_volume) {
	unit_size = p_volume;
	update_gizmos();
}

float AudioStreamPlayer3D::get_unit_size() const {
	return unit_size;
}

void AudioStreamPlayer3D::set_max_db(float p_boost) {
	max_db = p_boost;
}

float AudioStreamPlayer3D::get_max_db() const {
	return max_db;
}

void AudioStreamPlayer3D::set_pitch_scale(float p_pitch_scale) {
	internal->set_pitch_scale(p_pitch_scale);
}

float AudioStreamPlayer3D::get_pitch_scale() const {
	return internal->pitch_scale;
}

void AudioStreamPlayer3D::play(float p_from_pos) {
	Ref<AudioStreamPlayback> stream_playback = internal->play_basic();
	if (stream_playback.is_null()) {
		return;
	}
	setplayback = stream_playback;
	setplay.set(p_from_pos);
	if (p_from_pos >= 0.0f) {
		internal->set_starting(stream_playback);
	}

	// Sample handling.
	if (stream_playback->get_is_sample() && stream_playback->get_sample_playback().is_valid()) {
		Ref<AudioSamplePlayback> sample_playback = stream_playback->get_sample_playback();
		sample_playback->offset = p_from_pos;
		sample_playback->bus = _get_actual_bus();

		AudioServer::get_singleton()->start_sample_playback(sample_playback, !can_process() || internal->fades_paused);
	}
	internal->update_playing_state(); // After the start, so is_playing() is true in handlers.
}

void AudioStreamPlayer3D::seek(float p_seconds) {
	internal->seek(p_seconds);
}

void AudioStreamPlayer3D::stop() {
	setplay.set(-1);
	internal->stop_basic();
}

bool AudioStreamPlayer3D::is_playing() const {
	return internal->is_playing(); // Also if play() has been called this frame, but no playback exists just yet.
}

float AudioStreamPlayer3D::get_playback_position() {
	if (setplay.get() >= 0) {
		return setplay.get(); // play() has been called this frame, but no playback exists just yet.
	}
	return internal->get_playback_position();
}

void AudioStreamPlayer3D::set_bus(const StringName &p_bus) {
	internal->bus = p_bus; // This will be pushed to the audio server during the next physics timestep, which is fast enough.
}

StringName AudioStreamPlayer3D::get_bus() const {
	return internal->get_bus();
}

void AudioStreamPlayer3D::set_autoplay(bool p_enable) {
	internal->autoplay = p_enable;
}

bool AudioStreamPlayer3D::is_autoplay_enabled() const {
	return internal->autoplay;
}

void AudioStreamPlayer3D::_set_playing(bool p_enable) {
	internal->set_playing(p_enable);
}

void AudioStreamPlayer3D::set_max_distance(float p_metres) {
	ERR_FAIL_COND(p_metres < 0.0);
	max_distance = p_metres;
	update_gizmos();
}

float AudioStreamPlayer3D::get_max_distance() const {
	return max_distance;
}

void AudioStreamPlayer3D::set_area_mask(uint32_t p_mask) {
	area_mask = p_mask;
}

uint32_t AudioStreamPlayer3D::get_area_mask() const {
	return area_mask;
}

void AudioStreamPlayer3D::set_emission_angle_enabled(bool p_enable) {
	emission_angle_enabled = p_enable;
	update_gizmos();
}

bool AudioStreamPlayer3D::is_emission_angle_enabled() const {
	return emission_angle_enabled;
}

void AudioStreamPlayer3D::set_emission_angle(float p_angle) {
	ERR_FAIL_COND(p_angle < 0 || p_angle > 90);
	emission_angle = p_angle;
	update_gizmos();
}

float AudioStreamPlayer3D::get_emission_angle() const {
	return emission_angle;
}

void AudioStreamPlayer3D::set_emission_angle_filter_attenuation_db(float p_angle_attenuation_db) {
	emission_angle_filter_attenuation_db = p_angle_attenuation_db;
}

float AudioStreamPlayer3D::get_emission_angle_filter_attenuation_db() const {
	return emission_angle_filter_attenuation_db;
}

void AudioStreamPlayer3D::set_attenuation_filter_cutoff_hz(float p_hz) {
	attenuation_filter_cutoff_hz = p_hz;
}

float AudioStreamPlayer3D::get_attenuation_filter_cutoff_hz() const {
	return attenuation_filter_cutoff_hz;
}

void AudioStreamPlayer3D::set_attenuation_filter_db(float p_db) {
	attenuation_filter_db = p_db;
}

float AudioStreamPlayer3D::get_attenuation_filter_db() const {
	return attenuation_filter_db;
}

void AudioStreamPlayer3D::set_attenuation_model(AttenuationModel p_model) {
	ERR_FAIL_INDEX((int)p_model, 4);
	attenuation_model = p_model;
	update_gizmos();
}

AudioStreamPlayer3D::AttenuationModel AudioStreamPlayer3D::get_attenuation_model() const {
	return attenuation_model;
}

void AudioStreamPlayer3D::set_doppler_tracking(DopplerTracking p_tracking) {
	if (doppler_tracking == p_tracking) {
		return;
	}

	doppler_tracking = p_tracking;

	if (doppler_tracking != DOPPLER_TRACKING_DISABLED) {
		set_notify_transform(true);
		velocity_tracker->set_track_physics_step(doppler_tracking == DOPPLER_TRACKING_PHYSICS_STEP);
		if (is_inside_tree()) {
			velocity_tracker->reset(get_global_transform().origin);
		}
	} else {
		set_notify_transform(false);
	}
}

AudioStreamPlayer3D::DopplerTracking AudioStreamPlayer3D::get_doppler_tracking() const {
	return doppler_tracking;
}

void AudioStreamPlayer3D::set_stream_paused(bool p_pause) {
	internal->set_stream_paused(p_pause);
}

bool AudioStreamPlayer3D::get_stream_paused() const {
	return internal->get_stream_paused();
}

bool AudioStreamPlayer3D::has_stream_playback() {
	return internal->has_stream_playback();
}

Ref<AudioStreamPlayback> AudioStreamPlayer3D::get_stream_playback() {
	return internal->get_stream_playback();
}

void AudioStreamPlayer3D::set_max_polyphony(int p_max_polyphony) {
	internal->set_max_polyphony(p_max_polyphony);
}

int AudioStreamPlayer3D::get_max_polyphony() const {
	return internal->max_polyphony;
}

void AudioStreamPlayer3D::set_panning_strength(float p_panning_strength) {
	ERR_FAIL_COND_MSG(p_panning_strength < 0, "Panning strength must be a positive number.");
	panning_strength = p_panning_strength;
}

float AudioStreamPlayer3D::get_panning_strength() const {
	return panning_strength;
}

AuSE::PlaybackType AudioStreamPlayer3D::get_playback_type() const {
	return internal->get_playback_type();
}

void AudioStreamPlayer3D::set_playback_type(AuSE::PlaybackType p_playback_type) {
	internal->set_playback_type(p_playback_type);
}

bool AudioStreamPlayer3D::_set(const StringName &p_name, const Variant &p_value) {
	return internal->set(p_name, p_value);
}

bool AudioStreamPlayer3D::_get(const StringName &p_name, Variant &r_ret) const {
	return internal->get(p_name, r_ret);
}

void AudioStreamPlayer3D::_get_property_list(List<PropertyInfo> *p_list) const {
	internal->get_property_list(p_list);
}

void AudioStreamPlayer3D::fade_in(float p_duration, AudioMixerServer::FadeCurve p_curve) {
	internal->fade_in(p_duration, p_curve);
}

void AudioStreamPlayer3D::fade_out(float p_duration, AudioMixerServer::FadeCurve p_curve, bool p_stop_at_end) {
	internal->fade_out(p_duration, p_curve, p_stop_at_end);
}

void AudioStreamPlayer3D::crossfade_to(const Ref<AudioStream> &p_stream, float p_duration, AudioMixerServer::FadeCurve p_curve) {
	internal->crossfade_to(p_stream, p_duration, p_curve);
}

void AudioStreamPlayer3D::transition_to(const Ref<AudioStream> &p_stream, const Ref<AudioStreamTransition> &p_transition) {
	internal->transition_to(p_stream, p_transition);
}

bool AudioStreamPlayer3D::is_fading() const {
	return internal->is_fading();
}

float AudioStreamPlayer3D::get_fade_gain() const {
	return internal->fade_gain;
}

int AudioStreamPlayer3D::get_current_track_index() {
	return internal->get_current_track_index();
}

Ref<AudioStream> AudioStreamPlayer3D::get_current_track_stream() {
	return internal->get_current_track_stream();
}

double AudioStreamPlayer3D::get_track_position() {
	return internal->get_track_position();
}

double AudioStreamPlayer3D::get_position_in_playlist() {
	return internal->get_position_in_playlist();
}

void AudioStreamPlayer3D::restart_track() {
	internal->move_track(AudioStreamPlayback::TRACK_MOVE_RESTART);
}

void AudioStreamPlayer3D::play_previous_track(int p_amount) {
	internal->step_tracks(p_amount, false);
}

void AudioStreamPlayer3D::play_next_track(int p_amount) {
	internal->step_tracks(p_amount, true);
}

void AudioStreamPlayer3D::finish_track() {
	internal->move_track(AudioStreamPlayback::TRACK_MOVE_FINISH);
}

void AudioStreamPlayer3D::play_track(int p_index) {
	internal->move_track(AudioStreamPlayback::TRACK_MOVE_TO, p_index);
}

Error AudioStreamPlayer3D::execute(const Ref<AudioCommand> &p_command) {
	return internal->execute(p_command);
}

Error AudioStreamPlayer3D::execute_commands(const Ref<AudioCommands> &p_commands) {
	return internal->execute_commands(p_commands);
}

void AudioStreamPlayer3D::set_position_signal_interval(float p_interval) {
	internal->position_signal_interval = MAX(p_interval, 0.0f);
}

float AudioStreamPlayer3D::get_position_signal_interval() const {
	return internal->position_signal_interval;
}

void AudioStreamPlayer3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_stream", "stream"), &AudioStreamPlayer3D::set_stream);
	ClassDB::bind_method(D_METHOD("set_cached_audio_stream", "path"), &AudioStreamPlayer3D::set_cached_audio_stream);
	ClassDB::bind_method(D_METHOD("get_stream"), &AudioStreamPlayer3D::get_stream);
	ClassDB::bind_method(D_METHOD("set_transitions", "value"), &AudioStreamPlayer3D::set_transitions);
	ClassDB::bind_method(D_METHOD("get_transitions"), &AudioStreamPlayer3D::get_transitions);
	ClassDB::bind_method(D_METHOD("set_subtitle_path", "subtitle_path"), &AudioStreamPlayer3D::set_subtitle_path);
	ClassDB::bind_method(D_METHOD("get_subtitle_path"), &AudioStreamPlayer3D::get_subtitle_path);

	ClassDB::bind_method(D_METHOD("set_volume_db", "volume_db"), &AudioStreamPlayer3D::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &AudioStreamPlayer3D::get_volume_db);

	ClassDB::bind_method(D_METHOD("set_volume_linear", "volume_linear"), &AudioStreamPlayer3D::set_volume_linear);
	ClassDB::bind_method(D_METHOD("get_volume_linear"), &AudioStreamPlayer3D::get_volume_linear);

	ClassDB::bind_method(D_METHOD("set_unit_size", "unit_size"), &AudioStreamPlayer3D::set_unit_size);
	ClassDB::bind_method(D_METHOD("get_unit_size"), &AudioStreamPlayer3D::get_unit_size);

	ClassDB::bind_method(D_METHOD("set_max_db", "max_db"), &AudioStreamPlayer3D::set_max_db);
	ClassDB::bind_method(D_METHOD("get_max_db"), &AudioStreamPlayer3D::get_max_db);

	ClassDB::bind_method(D_METHOD("set_pitch_scale", "pitch_scale"), &AudioStreamPlayer3D::set_pitch_scale);
	ClassDB::bind_method(D_METHOD("get_pitch_scale"), &AudioStreamPlayer3D::get_pitch_scale);

	ClassDB::bind_method(D_METHOD("play", "from_position"), &AudioStreamPlayer3D::play, DEFVAL(0.0));
	ClassDB::bind_method(D_METHOD("seek", "to_position"), &AudioStreamPlayer3D::seek);
	ClassDB::bind_method(D_METHOD("stop"), &AudioStreamPlayer3D::stop);

	ClassDB::bind_method(D_METHOD("is_playing"), &AudioStreamPlayer3D::is_playing);
	ClassDB::bind_method(D_METHOD("get_playback_position"), &AudioStreamPlayer3D::get_playback_position);

	ClassDB::bind_method(D_METHOD("set_bus", "bus"), &AudioStreamPlayer3D::set_bus);
	ClassDB::bind_method(D_METHOD("get_bus"), &AudioStreamPlayer3D::get_bus);

	ClassDB::bind_method(D_METHOD("set_autoplay", "enable"), &AudioStreamPlayer3D::set_autoplay);
	ClassDB::bind_method(D_METHOD("is_autoplay_enabled"), &AudioStreamPlayer3D::is_autoplay_enabled);

	ClassDB::bind_method(D_METHOD("set_playing", "enable"), &AudioStreamPlayer3D::_set_playing);

	ClassDB::bind_method(D_METHOD("set_max_distance", "meters"), &AudioStreamPlayer3D::set_max_distance);
	ClassDB::bind_method(D_METHOD("get_max_distance"), &AudioStreamPlayer3D::get_max_distance);

	ClassDB::bind_method(D_METHOD("set_area_mask", "mask"), &AudioStreamPlayer3D::set_area_mask);
	ClassDB::bind_method(D_METHOD("get_area_mask"), &AudioStreamPlayer3D::get_area_mask);

	ClassDB::bind_method(D_METHOD("set_emission_angle", "degrees"), &AudioStreamPlayer3D::set_emission_angle);
	ClassDB::bind_method(D_METHOD("get_emission_angle"), &AudioStreamPlayer3D::get_emission_angle);

	ClassDB::bind_method(D_METHOD("set_emission_angle_enabled", "enabled"), &AudioStreamPlayer3D::set_emission_angle_enabled);
	ClassDB::bind_method(D_METHOD("is_emission_angle_enabled"), &AudioStreamPlayer3D::is_emission_angle_enabled);

	ClassDB::bind_method(D_METHOD("set_emission_angle_filter_attenuation_db", "db"), &AudioStreamPlayer3D::set_emission_angle_filter_attenuation_db);
	ClassDB::bind_method(D_METHOD("get_emission_angle_filter_attenuation_db"), &AudioStreamPlayer3D::get_emission_angle_filter_attenuation_db);

	ClassDB::bind_method(D_METHOD("set_attenuation_filter_cutoff_hz", "degrees"), &AudioStreamPlayer3D::set_attenuation_filter_cutoff_hz);
	ClassDB::bind_method(D_METHOD("get_attenuation_filter_cutoff_hz"), &AudioStreamPlayer3D::get_attenuation_filter_cutoff_hz);

	ClassDB::bind_method(D_METHOD("set_attenuation_filter_db", "db"), &AudioStreamPlayer3D::set_attenuation_filter_db);
	ClassDB::bind_method(D_METHOD("get_attenuation_filter_db"), &AudioStreamPlayer3D::get_attenuation_filter_db);

	ClassDB::bind_method(D_METHOD("set_attenuation_model", "model"), &AudioStreamPlayer3D::set_attenuation_model);
	ClassDB::bind_method(D_METHOD("get_attenuation_model"), &AudioStreamPlayer3D::get_attenuation_model);

	ClassDB::bind_method(D_METHOD("set_doppler_tracking", "mode"), &AudioStreamPlayer3D::set_doppler_tracking);
	ClassDB::bind_method(D_METHOD("get_doppler_tracking"), &AudioStreamPlayer3D::get_doppler_tracking);

	ClassDB::bind_method(D_METHOD("set_stream_paused", "pause"), &AudioStreamPlayer3D::set_stream_paused);
	ClassDB::bind_method(D_METHOD("get_stream_paused"), &AudioStreamPlayer3D::get_stream_paused);

	ClassDB::bind_method(D_METHOD("set_max_polyphony", "max_polyphony"), &AudioStreamPlayer3D::set_max_polyphony);
	ClassDB::bind_method(D_METHOD("get_max_polyphony"), &AudioStreamPlayer3D::get_max_polyphony);

	ClassDB::bind_method(D_METHOD("set_panning_strength", "panning_strength"), &AudioStreamPlayer3D::set_panning_strength);
	ClassDB::bind_method(D_METHOD("get_panning_strength"), &AudioStreamPlayer3D::get_panning_strength);

	ClassDB::bind_method(D_METHOD("has_stream_playback"), &AudioStreamPlayer3D::has_stream_playback);
	ClassDB::bind_method(D_METHOD("get_stream_playback"), &AudioStreamPlayer3D::get_stream_playback);

	ClassDB::bind_method(D_METHOD("set_playback_type", "playback_type"), &AudioStreamPlayer3D::set_playback_type);
	ClassDB::bind_method(D_METHOD("get_playback_type"), &AudioStreamPlayer3D::get_playback_type);

	ClassDB::bind_method(D_METHOD("fade_in", "duration", "curve"), &AudioStreamPlayer3D::fade_in, DEFVAL(AudioMixerServer::FADE_CURVE_LINEAR));
	ClassDB::bind_method(D_METHOD("fade_out", "duration", "curve", "stop_at_end"), &AudioStreamPlayer3D::fade_out, DEFVAL(AudioMixerServer::FADE_CURVE_LINEAR), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("crossfade_to", "stream", "duration", "curve"), &AudioStreamPlayer3D::crossfade_to, DEFVAL(AudioMixerServer::FADE_CURVE_EQUAL_POWER));
	ClassDB::bind_method(D_METHOD("transition_to", "stream", "transition"), &AudioStreamPlayer3D::transition_to, DEFVAL(Ref<AudioStreamTransition>()));
	ClassDB::bind_method(D_METHOD("is_fading"), &AudioStreamPlayer3D::is_fading);
	ClassDB::bind_method(D_METHOD("get_fade_gain"), &AudioStreamPlayer3D::get_fade_gain);
	ClassDB::bind_method(D_METHOD("get_current_track_index"), &AudioStreamPlayer3D::get_current_track_index);
	ClassDB::bind_method(D_METHOD("get_current_track_stream"), &AudioStreamPlayer3D::get_current_track_stream);
	ClassDB::bind_method(D_METHOD("get_track_position"), &AudioStreamPlayer3D::get_track_position);
	ClassDB::bind_method(D_METHOD("get_position_in_playlist"), &AudioStreamPlayer3D::get_position_in_playlist);
	ClassDB::bind_method(D_METHOD("restart_track"), &AudioStreamPlayer3D::restart_track);
	ClassDB::bind_method(D_METHOD("play_previous_track", "amount"), &AudioStreamPlayer3D::play_previous_track, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("play_next_track", "amount"), &AudioStreamPlayer3D::play_next_track, DEFVAL(1));
	ClassDB::bind_method(D_METHOD("finish_track"), &AudioStreamPlayer3D::finish_track);
	ClassDB::bind_method(D_METHOD("play_track", "index"), &AudioStreamPlayer3D::play_track);
	ClassDB::bind_method(D_METHOD("execute", "command"), &AudioStreamPlayer3D::execute);
	ClassDB::bind_method(D_METHOD("execute_commands", "commands"), &AudioStreamPlayer3D::execute_commands);
	ClassDB::bind_method(D_METHOD("set_position_signal_interval", "interval"), &AudioStreamPlayer3D::set_position_signal_interval);
	ClassDB::bind_method(D_METHOD("get_position_signal_interval"), &AudioStreamPlayer3D::get_position_signal_interval);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, AudioStream::get_class_static()), "set_stream", "get_stream");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "transitions", PROPERTY_HINT_RESOURCE_TYPE, AudioStreamTransitions::get_class_static()), "set_transitions", "get_transitions");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "subtitle_path", PROPERTY_HINT_FILE, SUBTITLE_PATH_HINT), "set_subtitle_path", "get_subtitle_path");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "attenuation_model", PROPERTY_HINT_ENUM, "Inverse,Inverse Square,Logarithmic,Disabled"), "set_attenuation_model", "get_attenuation_model");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,or_greater,suffix:dB"), "set_volume_db", "get_volume_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_linear", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_volume_linear", "get_volume_linear");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "unit_size", PROPERTY_HINT_RANGE, "0.1,100,0.01,or_greater"), "set_unit_size", "get_unit_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_db", PROPERTY_HINT_RANGE, "-24,6,suffix:dB"), "set_max_db", "get_max_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pitch_scale", PROPERTY_HINT_RANGE, "0.01,4,0.01,or_greater"), "set_pitch_scale", "get_pitch_scale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "playing", PROPERTY_HINT_ONESHOT, "", PROPERTY_USAGE_EDITOR), "set_playing", "is_playing");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "autoplay"), "set_autoplay", "is_autoplay_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "stream_paused", PROPERTY_HINT_NONE, ""), "set_stream_paused", "get_stream_paused");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_distance", PROPERTY_HINT_RANGE, "0,4096,0.01,or_greater,suffix:m"), "set_max_distance", "get_max_distance");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_polyphony", PROPERTY_HINT_NONE, ""), "set_max_polyphony", "get_max_polyphony");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "panning_strength", PROPERTY_HINT_RANGE, "0,3,0.01,or_greater"), "set_panning_strength", "get_panning_strength");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus", PROPERTY_HINT_AUDIO_BUS), "set_bus", "get_bus");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "area_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_area_mask", "get_area_mask");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "playback_type", PROPERTY_HINT_ENUM, "Default,Stream,Sample"), "set_playback_type", "get_playback_type");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "position_signal_interval", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:s"), "set_position_signal_interval", "get_position_signal_interval");
	ADD_GROUP("Emission Angle", "emission_angle");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "emission_angle_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_emission_angle_enabled", "is_emission_angle_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_angle_degrees", PROPERTY_HINT_RANGE, "0.1,90,0.1,degrees"), "set_emission_angle", "get_emission_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_angle_filter_attenuation_db", PROPERTY_HINT_RANGE, "-80,0,0.1,suffix:dB"), "set_emission_angle_filter_attenuation_db", "get_emission_angle_filter_attenuation_db");
	ADD_GROUP("Attenuation Filter", "attenuation_filter_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "attenuation_filter_cutoff_hz", PROPERTY_HINT_RANGE, "1,20500,1,suffix:Hz"), "set_attenuation_filter_cutoff_hz", "get_attenuation_filter_cutoff_hz");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "attenuation_filter_db", PROPERTY_HINT_RANGE, "-80,0,0.1,suffix:dB"), "set_attenuation_filter_db", "get_attenuation_filter_db");
	ADD_GROUP("Doppler", "doppler_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "doppler_tracking", PROPERTY_HINT_ENUM, "Disabled,Idle,Physics"), "set_doppler_tracking", "get_doppler_tracking");

	BIND_ENUM_CONSTANT(ATTENUATION_INVERSE_DISTANCE);
	BIND_ENUM_CONSTANT(ATTENUATION_INVERSE_SQUARE_DISTANCE);
	BIND_ENUM_CONSTANT(ATTENUATION_LOGARITHMIC);
	BIND_ENUM_CONSTANT(ATTENUATION_DISABLED);

	BIND_ENUM_CONSTANT(DOPPLER_TRACKING_DISABLED);
	BIND_ENUM_CONSTANT(DOPPLER_TRACKING_IDLE_STEP);
	BIND_ENUM_CONSTANT(DOPPLER_TRACKING_PHYSICS_STEP);

	ADD_SIGNAL(MethodInfo("finished"));
	ADD_SIGNAL(MethodInfo("playing_changed", PropertyInfo(Variant::BOOL, "playing")));
	ADD_SIGNAL(MethodInfo("stream_changed", PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, AudioStream::get_class_static())));
	ADD_SIGNAL(MethodInfo("track_changed", PropertyInfo(Variant::INT, "index"), PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, AudioStream::get_class_static())));
	ADD_SIGNAL(MethodInfo("fade_finished"));
	ADD_SIGNAL(MethodInfo("position_changed", PropertyInfo(Variant::FLOAT, "position")));
}

AudioStreamPlayer3D::AudioStreamPlayer3D() {
	internal = memnew(AudioStreamPlayerInternal(this, callable_mp(this, &AudioStreamPlayer3D::play), callable_mp(this, &AudioStreamPlayer3D::stop), true));
	velocity_tracker.instantiate();
	set_disable_scale(true);
	cached_global_panning_strength = GLOBAL_GET_CACHED(float, "audio/general/3d_panning_strength");
}

AudioStreamPlayer3D::~AudioStreamPlayer3D() {
	memdelete(internal);
}
