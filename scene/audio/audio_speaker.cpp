/**************************************************************************/
/*  audio_speaker.cpp                                                     */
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

#include "audio_speaker.h"

#include "core/object/class_db.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_speaker_internal.h"

AudioServer::SpeakerVolumes AudioSpeaker::_get_volumes(const Node *p_node) {
	const float volume = static_cast<const AudioSpeaker *>(p_node)->get_volume_linear();
	AudioServer::SpeakerVolumes volumes;
	for (AudioFrame &frame : volumes.volume) {
		frame = AudioFrame(volume, volume);
	}
	return volumes;
}

void AudioSpeaker::_notification(int p_what) {
	internal->notification(p_what);
}

PackedStringArray AudioSpeaker::get_configuration_warnings() const {
	PackedStringArray warnings = Node::get_configuration_warnings();
	internal->get_configuration_warnings(warnings);
	return warnings;
}

void AudioSpeaker::set_bus(const StringName &p_bus) {
	internal->set_bus(p_bus);
}

StringName AudioSpeaker::get_bus() const {
	return internal->get_bus();
}

void AudioSpeaker::set_enabled(bool p_enabled) {
	internal->set_enabled(p_enabled);
}

bool AudioSpeaker::is_enabled() const {
	return internal->is_enabled();
}

void AudioSpeaker::set_volume_db(float p_volume_db) {
	internal->set_volume_db(p_volume_db);
}

float AudioSpeaker::get_volume_db() const {
	return internal->get_volume_db();
}

void AudioSpeaker::set_volume_linear(float p_volume_linear) {
	internal->set_volume_linear(p_volume_linear);
}

float AudioSpeaker::get_volume_linear() const {
	return internal->get_volume_linear();
}

Error AudioSpeaker::execute(const Ref<AudioCommand> &p_command) {
	return internal->execute(p_command);
}

Error AudioSpeaker::execute_commands(const Ref<AudioCommands> &p_commands) {
	return internal->execute_commands(p_commands);
}

void AudioSpeaker::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bus", "bus"), &AudioSpeaker::set_bus);
	ClassDB::bind_method(D_METHOD("get_bus"), &AudioSpeaker::get_bus);

	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &AudioSpeaker::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &AudioSpeaker::is_enabled);

	ClassDB::bind_method(D_METHOD("set_volume_db", "volume_db"), &AudioSpeaker::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &AudioSpeaker::get_volume_db);

	ClassDB::bind_method(D_METHOD("set_volume_linear", "volume_linear"), &AudioSpeaker::set_volume_linear);
	ClassDB::bind_method(D_METHOD("get_volume_linear"), &AudioSpeaker::get_volume_linear);

	ClassDB::bind_method(D_METHOD("execute", "command"), &AudioSpeaker::execute);
	ClassDB::bind_method(D_METHOD("execute_commands", "commands"), &AudioSpeaker::execute_commands);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus", PROPERTY_HINT_AUDIO_BUS), "set_bus", "get_bus");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,or_greater,suffix:dB"), "set_volume_db", "get_volume_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_linear", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "set_volume_linear", "get_volume_linear");
}

AudioSpeaker::AudioSpeaker() {
	internal = memnew(AudioSpeakerInternal(this, &AudioSpeaker::_get_volumes, false));
}

AudioSpeaker::~AudioSpeaker() {
	memdelete(internal);
}
