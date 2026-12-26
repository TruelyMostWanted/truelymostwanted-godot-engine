/**************************************************************************/
/*  audio_speaker_3d.cpp                                                  */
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

#include "audio_speaker_3d.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "scene/3d/camera_3d.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_speaker_internal.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/world_3d.h"

AudioServer::SpeakerVolumes AudioSpeaker3D::_get_volumes(const Node *p_node) {
	const AudioSpeaker3D *speaker = static_cast<const AudioSpeaker3D *>(p_node);
	AudioServer::SpeakerVolumes volumes;
	volumes.attenuation_filter_cutoff_hz = speaker->attenuation_filter_cutoff_hz;

	const Ref<World3D> world = speaker->get_world_3d();
	ERR_FAIL_COND_V(world.is_null(), volumes);

	AudioPlace3D place;
	place.transform = speaker->get_global_transform();
	place.volume_db = speaker->get_volume_db();
	place.unit_size = speaker->unit_size;
	place.max_db = speaker->max_db;
	place.max_distance = speaker->max_distance;
	place.panning_strength = speaker->cached_global_panning_strength * speaker->panning_strength;
	place.attenuation_model = speaker->attenuation_model;
	place.attenuation_filter_db = speaker->attenuation_filter_db;
	place.emission_angle_enabled = speaker->emission_angle_enabled;
	place.emission_angle = speaker->emission_angle;
	place.emission_angle_filter_attenuation_db = speaker->emission_angle_filter_attenuation_db;

	HashSet<Camera3D *> cameras(world->get_cameras());
	cameras.insert(speaker->get_viewport()->get_camera_3d());

	for (Camera3D *camera : cameras) {
		const Node3D *listener = AudioSpeakerInternal::get_listener_3d(camera);
		if (!listener) {
			continue;
		}
		const Transform3D listener_transform = listener->get_global_transform();
		const Vector3 local_position = listener_transform.orthonormalized().affine_inverse().xform(place.transform.origin);
		if (place.max_distance > 0 && local_position.length() > place.max_distance) {
			continue; // Out of range for this listener.
		}

		AudioSpeakerInternal::ListenerVolumes listener_volumes;
		const float filter_gain = AudioSpeakerInternal::calculate_volumes_3d(place, listener_transform.origin, local_position, listener_volumes);
		volumes.highshelf_gain = MAX(volumes.highshelf_gain, filter_gain);
		AudioSpeakerInternal::apply_max_volumes(volumes.volume, listener_volumes);
	}
	return volumes;
}

void AudioSpeaker3D::_notification(int p_what) {
	internal->notification(p_what);
}

PackedStringArray AudioSpeaker3D::get_configuration_warnings() const {
	PackedStringArray warnings = Node3D::get_configuration_warnings();
	internal->get_configuration_warnings(warnings);
	return warnings;
}

void AudioSpeaker3D::set_bus(const StringName &p_bus) {
	internal->set_bus(p_bus);
}

StringName AudioSpeaker3D::get_bus() const {
	return internal->get_bus();
}

void AudioSpeaker3D::set_enabled(bool p_enabled) {
	internal->set_enabled(p_enabled);
}

bool AudioSpeaker3D::is_enabled() const {
	return internal->is_enabled();
}

void AudioSpeaker3D::set_volume_db(float p_volume_db) {
	internal->set_volume_db(p_volume_db);
}

float AudioSpeaker3D::get_volume_db() const {
	return internal->get_volume_db();
}

void AudioSpeaker3D::set_volume_linear(float p_volume_linear) {
	internal->set_volume_linear(p_volume_linear);
}

float AudioSpeaker3D::get_volume_linear() const {
	return internal->get_volume_linear();
}

void AudioSpeaker3D::set_stereo_side(AuSE::StereoSide p_stereo_side) {
	internal->set_stereo_side(p_stereo_side);
}

AuSE::StereoSide AudioSpeaker3D::get_stereo_side() const {
	return internal->get_stereo_side();
}

void AudioSpeaker3D::set_attenuation_model(AudioStreamPlayer3D::AttenuationModel p_model) {
	ERR_FAIL_INDEX_MSG(int(p_model), AudioStreamPlayer3D::ATTENUATION_DISABLED + 1, "\"Attenuation Model\" must be Inverse, Inverse Square, Logarithmic or Disabled. Nothing was changed.");
	attenuation_model = p_model;
	update_gizmos();
}

AudioStreamPlayer3D::AttenuationModel AudioSpeaker3D::get_attenuation_model() const {
	return attenuation_model;
}

void AudioSpeaker3D::set_emission_angle_enabled(bool p_enabled) {
	emission_angle_enabled = p_enabled;
	update_gizmos();
}

bool AudioSpeaker3D::is_emission_angle_enabled() const {
	return emission_angle_enabled;
}

void AudioSpeaker3D::set_unit_size(float p_unit_size) {
	ERR_FAIL_COND_MSG(!(p_unit_size > 0), "\"Unit Size\" must be more than 0. Nothing was changed.");
	unit_size = p_unit_size;
	update_gizmos();
}

float AudioSpeaker3D::get_unit_size() const {
	return unit_size;
}

void AudioSpeaker3D::set_max_db(float p_max_db) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_max_db), "\"Max dB\" must be a number. Nothing was changed.");
	max_db = p_max_db;
}

float AudioSpeaker3D::get_max_db() const {
	return max_db;
}

void AudioSpeaker3D::set_max_distance(float p_meters) {
	ERR_FAIL_COND_MSG(!(p_meters >= 0), "\"Max Distance\" must be 0 or more. Nothing was changed.");
	max_distance = p_meters;
	update_gizmos();
}

float AudioSpeaker3D::get_max_distance() const {
	return max_distance;
}

void AudioSpeaker3D::set_panning_strength(float p_panning_strength) {
	ERR_FAIL_COND_MSG(!(p_panning_strength >= 0), "\"Panning Strength\" must be 0 or more. Nothing was changed.");
	panning_strength = p_panning_strength;
}

float AudioSpeaker3D::get_panning_strength() const {
	return panning_strength;
}

void AudioSpeaker3D::set_emission_angle(float p_degrees) {
	ERR_FAIL_COND_MSG(!(p_degrees >= 0 && p_degrees <= 90), "\"Emission Angle Degrees\" must be from 0 to 90. Nothing was changed.");
	emission_angle = p_degrees;
	update_gizmos();
}

float AudioSpeaker3D::get_emission_angle() const {
	return emission_angle;
}

void AudioSpeaker3D::set_emission_angle_filter_attenuation_db(float p_db) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_db), "\"Emission Angle Filter Attenuation dB\" must be a number. Nothing was changed.");
	emission_angle_filter_attenuation_db = p_db;
}

float AudioSpeaker3D::get_emission_angle_filter_attenuation_db() const {
	return emission_angle_filter_attenuation_db;
}

void AudioSpeaker3D::set_attenuation_filter_cutoff_hz(float p_hz) {
	ERR_FAIL_COND_MSG(!(p_hz > 0), "\"Attenuation Filter Cutoff Hz\" must be more than 0. Nothing was changed.");
	attenuation_filter_cutoff_hz = p_hz;
}

float AudioSpeaker3D::get_attenuation_filter_cutoff_hz() const {
	return attenuation_filter_cutoff_hz;
}

void AudioSpeaker3D::set_attenuation_filter_db(float p_db) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_db), "\"Attenuation Filter dB\" must be a number. Nothing was changed.");
	attenuation_filter_db = p_db;
}

float AudioSpeaker3D::get_attenuation_filter_db() const {
	return attenuation_filter_db;
}

Error AudioSpeaker3D::execute(const Ref<AudioCommand> &p_command) {
	return internal->execute(p_command);
}

Error AudioSpeaker3D::execute_commands(const Ref<AudioCommands> &p_commands) {
	return internal->execute_commands(p_commands);
}

void AudioSpeaker3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bus", "bus"), &AudioSpeaker3D::set_bus);
	ClassDB::bind_method(D_METHOD("get_bus"), &AudioSpeaker3D::get_bus);

	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &AudioSpeaker3D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &AudioSpeaker3D::is_enabled);

	ClassDB::bind_method(D_METHOD("set_volume_db", "volume_db"), &AudioSpeaker3D::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &AudioSpeaker3D::get_volume_db);

	ClassDB::bind_method(D_METHOD("set_volume_linear", "volume_linear"), &AudioSpeaker3D::set_volume_linear);
	ClassDB::bind_method(D_METHOD("get_volume_linear"), &AudioSpeaker3D::get_volume_linear);

	ClassDB::bind_method(D_METHOD("set_stereo_side", "stereo_side"), &AudioSpeaker3D::set_stereo_side);
	ClassDB::bind_method(D_METHOD("get_stereo_side"), &AudioSpeaker3D::get_stereo_side);

	ClassDB::bind_method(D_METHOD("set_attenuation_model", "model"), &AudioSpeaker3D::set_attenuation_model);
	ClassDB::bind_method(D_METHOD("get_attenuation_model"), &AudioSpeaker3D::get_attenuation_model);

	ClassDB::bind_method(D_METHOD("set_emission_angle_enabled", "enabled"), &AudioSpeaker3D::set_emission_angle_enabled);
	ClassDB::bind_method(D_METHOD("is_emission_angle_enabled"), &AudioSpeaker3D::is_emission_angle_enabled);

	ClassDB::bind_method(D_METHOD("set_unit_size", "unit_size"), &AudioSpeaker3D::set_unit_size);
	ClassDB::bind_method(D_METHOD("get_unit_size"), &AudioSpeaker3D::get_unit_size);

	ClassDB::bind_method(D_METHOD("set_max_db", "max_db"), &AudioSpeaker3D::set_max_db);
	ClassDB::bind_method(D_METHOD("get_max_db"), &AudioSpeaker3D::get_max_db);

	ClassDB::bind_method(D_METHOD("set_max_distance", "meters"), &AudioSpeaker3D::set_max_distance);
	ClassDB::bind_method(D_METHOD("get_max_distance"), &AudioSpeaker3D::get_max_distance);

	ClassDB::bind_method(D_METHOD("set_panning_strength", "panning_strength"), &AudioSpeaker3D::set_panning_strength);
	ClassDB::bind_method(D_METHOD("get_panning_strength"), &AudioSpeaker3D::get_panning_strength);

	ClassDB::bind_method(D_METHOD("set_emission_angle", "degrees"), &AudioSpeaker3D::set_emission_angle);
	ClassDB::bind_method(D_METHOD("get_emission_angle"), &AudioSpeaker3D::get_emission_angle);

	ClassDB::bind_method(D_METHOD("set_emission_angle_filter_attenuation_db", "db"), &AudioSpeaker3D::set_emission_angle_filter_attenuation_db);
	ClassDB::bind_method(D_METHOD("get_emission_angle_filter_attenuation_db"), &AudioSpeaker3D::get_emission_angle_filter_attenuation_db);

	ClassDB::bind_method(D_METHOD("set_attenuation_filter_cutoff_hz", "hz"), &AudioSpeaker3D::set_attenuation_filter_cutoff_hz);
	ClassDB::bind_method(D_METHOD("get_attenuation_filter_cutoff_hz"), &AudioSpeaker3D::get_attenuation_filter_cutoff_hz);

	ClassDB::bind_method(D_METHOD("set_attenuation_filter_db", "db"), &AudioSpeaker3D::set_attenuation_filter_db);
	ClassDB::bind_method(D_METHOD("get_attenuation_filter_db"), &AudioSpeaker3D::get_attenuation_filter_db);

	ClassDB::bind_method(D_METHOD("execute", "command"), &AudioSpeaker3D::execute);
	ClassDB::bind_method(D_METHOD("execute_commands", "commands"), &AudioSpeaker3D::execute_commands);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus", PROPERTY_HINT_AUDIO_BUS), "set_bus", "get_bus");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,or_greater,suffix:dB"), "set_volume_db", "get_volume_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_linear", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_volume_linear", "get_volume_linear");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "stereo_side", PROPERTY_HINT_ENUM, "Both,Left,Right"), "set_stereo_side", "get_stereo_side");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "attenuation_model", PROPERTY_HINT_ENUM, "Inverse,Inverse Square,Logarithmic,Disabled"), "set_attenuation_model", "get_attenuation_model");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "unit_size", PROPERTY_HINT_RANGE, "0.1,100,0.01,or_greater"), "set_unit_size", "get_unit_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_db", PROPERTY_HINT_RANGE, "-24,6,suffix:dB"), "set_max_db", "get_max_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_distance", PROPERTY_HINT_RANGE, "0,4096,0.01,or_greater,suffix:m"), "set_max_distance", "get_max_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "panning_strength", PROPERTY_HINT_RANGE, "0,3,0.01,or_greater"), "set_panning_strength", "get_panning_strength");

	ADD_GROUP("Emission Angle", "emission_angle");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "emission_angle_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_emission_angle_enabled", "is_emission_angle_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_angle_degrees", PROPERTY_HINT_RANGE, "0.1,90,0.1,degrees"), "set_emission_angle", "get_emission_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_angle_filter_attenuation_db", PROPERTY_HINT_RANGE, "-80,0,0.1,suffix:dB"), "set_emission_angle_filter_attenuation_db", "get_emission_angle_filter_attenuation_db");
	ADD_GROUP("Attenuation Filter", "attenuation_filter_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "attenuation_filter_cutoff_hz", PROPERTY_HINT_RANGE, "1,20500,1,suffix:Hz"), "set_attenuation_filter_cutoff_hz", "get_attenuation_filter_cutoff_hz");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "attenuation_filter_db", PROPERTY_HINT_RANGE, "-80,0,0.1,suffix:dB"), "set_attenuation_filter_db", "get_attenuation_filter_db");
}

AudioSpeaker3D::AudioSpeaker3D() {
	internal = memnew(AudioSpeakerInternal(this, &AudioSpeaker3D::_get_volumes, true));
	set_disable_scale(true);
	cached_global_panning_strength = GLOBAL_GET_CACHED(float, "audio/general/3d_panning_strength");
}

AudioSpeaker3D::~AudioSpeaker3D() {
	memdelete(internal);
}
