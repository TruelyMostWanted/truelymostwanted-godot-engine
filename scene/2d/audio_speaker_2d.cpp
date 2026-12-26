/**************************************************************************/
/*  audio_speaker_2d.cpp                                                  */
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

#include "audio_speaker_2d.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_speaker_internal.h"
#include "scene/main/viewport.h"
#include "scene/resources/world_2d.h"

AudioServer::SpeakerVolumes AudioSpeaker2D::_get_volumes(const Node *p_node) {
	const AudioSpeaker2D *speaker = static_cast<const AudioSpeaker2D *>(p_node);
	AudioServer::SpeakerVolumes volumes;

	const Ref<World2D> world = speaker->get_world_2d();
	ERR_FAIL_COND_V(world.is_null(), volumes);

	AudioPlace2D place;
	place.position = speaker->get_global_position();
	place.volume_db = speaker->get_volume_db();
	place.max_distance = speaker->max_distance;
	place.attenuation = speaker->attenuation;
	place.panning_strength = speaker->panning_strength * speaker->cached_global_panning_strength;

	for (Viewport *viewport : world->get_viewports()) {
		AudioSpeakerInternal::add_volume_2d(place, viewport, volumes.volume[0]);
	}
	return volumes;
}

void AudioSpeaker2D::_notification(int p_what) {
	internal->notification(p_what);
}

PackedStringArray AudioSpeaker2D::get_configuration_warnings() const {
	PackedStringArray warnings = Node2D::get_configuration_warnings();
	internal->get_configuration_warnings(warnings);
	return warnings;
}

void AudioSpeaker2D::set_bus(const StringName &p_bus) {
	internal->set_bus(p_bus);
}

StringName AudioSpeaker2D::get_bus() const {
	return internal->get_bus();
}

void AudioSpeaker2D::set_enabled(bool p_enabled) {
	internal->set_enabled(p_enabled);
}

bool AudioSpeaker2D::is_enabled() const {
	return internal->is_enabled();
}

void AudioSpeaker2D::set_volume_db(float p_volume_db) {
	internal->set_volume_db(p_volume_db);
}

float AudioSpeaker2D::get_volume_db() const {
	return internal->get_volume_db();
}

void AudioSpeaker2D::set_volume_linear(float p_volume_linear) {
	internal->set_volume_linear(p_volume_linear);
}

float AudioSpeaker2D::get_volume_linear() const {
	return internal->get_volume_linear();
}

void AudioSpeaker2D::set_stereo_side(AuSE::StereoSide p_stereo_side) {
	internal->set_stereo_side(p_stereo_side);
}

AuSE::StereoSide AudioSpeaker2D::get_stereo_side() const {
	return internal->get_stereo_side();
}

void AudioSpeaker2D::set_max_distance(float p_pixels) {
	ERR_FAIL_COND_MSG(!(p_pixels > 0), "\"Max Distance\" must be more than 0. Nothing was changed.");
	max_distance = p_pixels;
}

float AudioSpeaker2D::get_max_distance() const {
	return max_distance;
}

void AudioSpeaker2D::set_attenuation(float p_attenuation) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_attenuation), "\"Attenuation\" must be a number. Nothing was changed.");
	attenuation = p_attenuation;
}

float AudioSpeaker2D::get_attenuation() const {
	return attenuation;
}

void AudioSpeaker2D::set_panning_strength(float p_panning_strength) {
	ERR_FAIL_COND_MSG(!(p_panning_strength >= 0), "\"Panning Strength\" must be 0 or more. Nothing was changed.");
	panning_strength = p_panning_strength;
}

float AudioSpeaker2D::get_panning_strength() const {
	return panning_strength;
}

Error AudioSpeaker2D::execute(const Ref<AudioCommand> &p_command) {
	return internal->execute(p_command);
}

Error AudioSpeaker2D::execute_commands(const Ref<AudioCommands> &p_commands) {
	return internal->execute_commands(p_commands);
}

void AudioSpeaker2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bus", "bus"), &AudioSpeaker2D::set_bus);
	ClassDB::bind_method(D_METHOD("get_bus"), &AudioSpeaker2D::get_bus);

	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &AudioSpeaker2D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &AudioSpeaker2D::is_enabled);

	ClassDB::bind_method(D_METHOD("set_volume_db", "volume_db"), &AudioSpeaker2D::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &AudioSpeaker2D::get_volume_db);

	ClassDB::bind_method(D_METHOD("set_volume_linear", "volume_linear"), &AudioSpeaker2D::set_volume_linear);
	ClassDB::bind_method(D_METHOD("get_volume_linear"), &AudioSpeaker2D::get_volume_linear);

	ClassDB::bind_method(D_METHOD("set_stereo_side", "stereo_side"), &AudioSpeaker2D::set_stereo_side);
	ClassDB::bind_method(D_METHOD("get_stereo_side"), &AudioSpeaker2D::get_stereo_side);

	ClassDB::bind_method(D_METHOD("set_max_distance", "pixels"), &AudioSpeaker2D::set_max_distance);
	ClassDB::bind_method(D_METHOD("get_max_distance"), &AudioSpeaker2D::get_max_distance);

	ClassDB::bind_method(D_METHOD("set_attenuation", "attenuation"), &AudioSpeaker2D::set_attenuation);
	ClassDB::bind_method(D_METHOD("get_attenuation"), &AudioSpeaker2D::get_attenuation);

	ClassDB::bind_method(D_METHOD("set_panning_strength", "panning_strength"), &AudioSpeaker2D::set_panning_strength);
	ClassDB::bind_method(D_METHOD("get_panning_strength"), &AudioSpeaker2D::get_panning_strength);

	ClassDB::bind_method(D_METHOD("execute", "command"), &AudioSpeaker2D::execute);
	ClassDB::bind_method(D_METHOD("execute_commands", "commands"), &AudioSpeaker2D::execute_commands);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus", PROPERTY_HINT_AUDIO_BUS), "set_bus", "get_bus");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,or_greater,suffix:dB"), "set_volume_db", "get_volume_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_linear", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_volume_linear", "get_volume_linear");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "stereo_side", PROPERTY_HINT_ENUM, "Both,Left,Right"), "set_stereo_side", "get_stereo_side");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_distance", PROPERTY_HINT_RANGE, "1,4096,1,or_greater,exp,suffix:px"), "set_max_distance", "get_max_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "attenuation", PROPERTY_HINT_EXP_EASING, "attenuation"), "set_attenuation", "get_attenuation");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "panning_strength", PROPERTY_HINT_RANGE, "0,3,0.01,or_greater"), "set_panning_strength", "get_panning_strength");
}

AudioSpeaker2D::AudioSpeaker2D() {
	internal = memnew(AudioSpeakerInternal(this, &AudioSpeaker2D::_get_volumes, true));
	cached_global_panning_strength = GLOBAL_GET_CACHED(float, "audio/general/2d_panning_strength");
	set_hide_clip_children(true);
}

AudioSpeaker2D::~AudioSpeaker2D() {
	memdelete(internal);
}
