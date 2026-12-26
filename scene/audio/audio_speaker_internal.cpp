/**************************************************************************/
/*  audio_speaker_internal.cpp                                            */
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

#include "audio_speaker_internal.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_fade.h"
#include "scene/main/node.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"

#ifndef _2D_DISABLED
#include "scene/2d/audio_listener_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_listener_3d.h"
#include "scene/3d/camera_3d.h"
#endif // _3D_DISABLED

void AudioSpeakerInternal::_start() {
	// In the editor speakers are silent, so previews sound as always.
	if (bus_speaker || !enabled || !node->is_inside_tree() || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	volumes = volumes_callback(node);
	bus_speaker = AudioServer::get_singleton()->add_bus_speaker(bus, positioned, volumes, stereo_side);
	last_mix_count = AudioServer::get_singleton()->get_mix_count();
	if (positioned) {
		node->set_physics_process_internal(true);
	}
	_warn_missing_bus();
}

void AudioSpeakerInternal::_stop() {
	if (!bus_speaker) {
		return;
	}
	AudioServer::get_singleton()->remove_bus_speaker(bus_speaker);
	bus_speaker = nullptr;
	if (positioned) {
		node->set_physics_process_internal(false);
	}
}

void AudioSpeakerInternal::_warn_missing_bus() {
	if (!bus_speaker || missing_buses.has(bus) || AudioServer::get_singleton()->get_bus_index(bus) >= 0) {
		return;
	}
	missing_buses.insert(bus);
	WARN_PRINT(vformat(R"(%s: The bus "%s" does not exist. The speaker "%s" is silent.)", node->get_class(), bus, node->get_path()));
}

void AudioSpeakerInternal::_buses_changed() {
	_warn_missing_bus();
	node->notify_property_list_changed(); // The list of buses.
	node->update_configuration_warnings();
}

void AudioSpeakerInternal::_bus_output_mode_changed(int p_bus, AuSE::BusOutputMode p_mode) {
	// The warning for `Master` depends on it.
	if (positioned && p_bus == AudioServer::get_singleton()->get_bus_index(bus)) {
		node->update_configuration_warnings();
	}
}

void AudioSpeakerInternal::notification(int p_what) {
	switch (p_what) {
		case Node::NOTIFICATION_ENTER_TREE: {
			_start();
		} break;

		case Node::NOTIFICATION_EXIT_TREE: {
			_end_volume_move();
			_stop();
		} break;

		case Node::NOTIFICATION_INTERNAL_PROCESS: {
			_advance_volume_move(node->get_process_delta_time());
		} break;

		case Node::NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			const uint64_t mix_count = AudioServer::get_singleton()->get_mix_count();
			if (last_mix_count != mix_count) {
				last_mix_count = mix_count;
				update_volumes();
			}
		} break;
	}
}

void AudioSpeakerInternal::update_volumes() {
	if (!bus_speaker) {
		return;
	}
	const AudioServer::SpeakerVolumes new_volumes = volumes_callback(node);
	bool changed = new_volumes.highshelf_gain != volumes.highshelf_gain || new_volumes.attenuation_filter_cutoff_hz != volumes.attenuation_filter_cutoff_hz;
	for (int i = 0; i < AuSC::MAX_CHANNELS_PER_BUS; i++) {
		changed = changed || new_volumes.volume[i].left != volumes.volume[i].left || new_volumes.volume[i].right != volumes.volume[i].right;
	}
	if (changed) {
		volumes = new_volumes;
		AudioServer::get_singleton()->set_bus_speaker_volumes(bus_speaker, volumes);
	}
}

void AudioSpeakerInternal::get_configuration_warnings(PackedStringArray &r_warnings) const {
	const int index = AudioServer::get_singleton()->get_bus_index(bus);
	if (index < 0) {
		r_warnings.push_back(vformat(RTR("The bus \"%s\" does not exist. This speaker is silent."), bus));
	} else if (positioned && bus == SceneStringName(Master) && AudioServer::get_singleton()->get_bus_output_mode(index) == AuSE::BUS_OUTPUT_MODE_AUTO) {
		r_warnings.push_back(RTR("This speaker plays the bus \"Master\", so all sounds of the game come from this place. Choose another bus, or set an output mode for \"Master\" in the Audio panel."));
	}
}

void AudioSpeakerInternal::set_bus(const StringName &p_bus) {
	if (bus == p_bus) {
		return;
	}
	// The mixer fades the old bus out and the new one in.
	_stop();
	bus = p_bus;
	_start();
	node->update_configuration_warnings();
}

void AudioSpeakerInternal::set_enabled(bool p_enabled) {
	enabled = p_enabled;
	if (enabled) {
		_start();
	} else {
		_stop();
	}
}

void AudioSpeakerInternal::set_volume_db(float p_volume_db) {
	ERR_FAIL_COND_MSG(Math::is_nan(p_volume_db), "\"Volume dB\" must be a number. Nothing was changed.");
	_end_volume_move(); // The last call wins.
	_apply_volume_db(p_volume_db);
}

void AudioSpeakerInternal::_apply_volume_db(float p_volume_db) {
	volume_db = p_volume_db;
	if (!positioned) { // With a place, the next physics frame does it.
		update_volumes();
	}
}

void AudioSpeakerInternal::_start_volume_move(float p_volume_db, float p_duration) {
	volume_move.from_db = volume_db;
	volume_move.to_db = p_volume_db;
	volume_move.duration = p_duration;
	volume_move.elapsed = 0.0f;
	node->set_process_internal(true);
}

void AudioSpeakerInternal::_advance_volume_move(float p_delta) {
	volume_move.elapsed += p_delta;
	if (volume_move.elapsed >= volume_move.duration) {
		_end_volume_move();
		_apply_volume_db(volume_move.to_db);
		return;
	}
	const float from_db = Math::is_inf(volume_move.from_db) ? AudioFade::SILENT_DB : volume_move.from_db;
	const float to_db = Math::is_inf(volume_move.to_db) ? AudioFade::SILENT_DB : volume_move.to_db;
	_apply_volume_db(Math::lerp(from_db, to_db, volume_move.elapsed / volume_move.duration));
}

void AudioSpeakerInternal::_end_volume_move() {
	if (node->is_processing_internal()) {
		node->set_process_internal(false);
	}
}

Error AudioSpeakerInternal::execute(const Ref<AudioCommand> &p_command) {
	ERR_FAIL_COND_V_MSG(p_command.is_null(), ERR_INVALID_PARAMETER, "The audio command is null.");
	ERR_FAIL_COND_V_MSG(!node->is_inside_tree(), ERR_UNCONFIGURED, vformat("The speaker '%s' is not in the scene tree. Nothing was changed.", node->get_name()));
	ERR_FAIL_COND_V_MSG(p_command->get_command() != AudioCommand::COMMAND_SET_VOLUME, ERR_UNAVAILABLE, vformat("'%s' does not work on a speaker. Play the player of the bus '%s'.", AudioCommand::get_command_label(p_command->get_command()), bus));
	const String volume_error = p_command->get_volume_error();
	ERR_FAIL_COND_V_MSG(!volume_error.is_empty(), ERR_INVALID_PARAMETER, vformat("'Set Volume' failed on the speaker '%s': %s Nothing was changed.", node->get_name(), volume_error));
	const float target_db = p_command->get_volume_db();

	const float duration = p_command->get_fade_time();
	if (duration > 0.0f) {
		_start_volume_move(target_db, duration);
	} else {
		set_volume_db(target_db);
	}
	return OK;
}

Error AudioSpeakerInternal::execute_commands(const Ref<AudioCommands> &p_commands) {
	ERR_FAIL_COND_V_MSG(p_commands.is_null(), ERR_INVALID_PARAMETER, "The AudioCommands resource is null.");
	const TypedArray<AudioCommand> commands = p_commands->get_commands();
	Error first_error = OK;
	for (int i = 0; i < commands.size(); i++) {
		const Error err = execute(commands[i]);
		if (first_error == OK) {
			first_error = err;
		}
	}
	return first_error;
}

void AudioSpeakerInternal::set_volume_linear(float p_volume_linear) {
	ERR_FAIL_COND_MSG(!(p_volume_linear >= 0), "\"Volume Linear\" must be 0 or more. Nothing was changed.");
	set_volume_db(Math::linear_to_db(p_volume_linear));
}

float AudioSpeakerInternal::get_volume_linear() const {
	return Math::db_to_linear(volume_db);
}

void AudioSpeakerInternal::set_stereo_side(AuSE::StereoSide p_stereo_side) {
	ERR_FAIL_INDEX_MSG(int(p_stereo_side), AuSE::STEREO_SIDE_RIGHT + 1, "\"Stereo Side\" must be Both, Left or Right. Nothing was changed.");
	stereo_side = p_stereo_side;
	if (bus_speaker) {
		AudioServer::get_singleton()->set_bus_speaker_stereo_side(bus_speaker, stereo_side);
	}
}

#ifndef _2D_DISABLED
void AudioSpeakerInternal::add_volume_2d(const AudioPlace2D &p_place, Viewport *p_viewport, AudioFrame &r_volume) {
	if (!p_viewport->is_audio_listener_2d()) {
		return;
	}
	//compute matrix to convert to screen
	Vector2 screen_size = p_viewport->get_visible_rect().size;
	Vector2 listener_in_global;
	Vector2 relative_to_listener;

	//screen in global is used for attenuation
	AudioListener2D *listener = p_viewport->get_audio_listener_2d();
	Transform2D full_canvas_transform = p_viewport->get_global_canvas_transform() * p_viewport->get_canvas_transform();
	if (listener) {
		listener_in_global = listener->get_global_position();
		relative_to_listener = (p_place.position - listener_in_global).rotated(-listener->get_global_rotation());
		relative_to_listener *= full_canvas_transform.get_scale(); // Default listener scales with canvas size, do the same here.
	} else {
		listener_in_global = full_canvas_transform.affine_inverse().xform(screen_size * 0.5);
		relative_to_listener = full_canvas_transform.xform(p_place.position) - screen_size * 0.5;
	}

	float dist = p_place.position.distance_to(listener_in_global); // Distance to listener, or screen if none.

	if (dist > p_place.max_distance) {
		return; // Can't hear this sound in this viewport.
	}

	float multiplier = Math::pow(1.0f - dist / p_place.max_distance, p_place.attenuation);
	multiplier *= Math::db_to_linear(p_place.volume_db); // Also apply player volume!

	float pan = relative_to_listener.x / screen_size.x;
	// Don't let the panning effect extend (too far) beyond the screen.
	pan = CLAMP(pan, -1, 1);

	// Bake in a constant factor here to allow the project setting defaults for 2d and 3d to be normalized to 1.0.
	pan *= p_place.panning_strength * 0.5f;

	pan = CLAMP(pan + 0.5, 0.0, 1.0);

	float l = 1.0 - pan;
	float r = pan;

	const AudioFrame new_sample = AudioFrame(l, r) * multiplier;
	r_volume = AudioFrame(MAX(r_volume.left, new_sample.left), MAX(r_volume.right, new_sample.right));
}
#endif // _2D_DISABLED

#ifndef _3D_DISABLED

// Based on "A Novel Multichannel Panning Method for Standard and Arbitrary Loudspeaker Configurations" by Ramy Sadek and Chris Kyriakakis (2004)
// Speaker-Placement Correction Amplitude Panning (SPCAP)
class Spcap {
private:
	struct Speaker {
		Vector3 direction;
		real_t effective_number_of_speakers = 0; // precalculated
		mutable real_t squared_gain = 0; // temporary
	};

	Vector<Speaker> speakers;

public:
	Spcap(unsigned int speaker_count, const Vector3 *speaker_directions) {
		speakers.resize(speaker_count);
		Speaker *w = speakers.ptrw();
		for (unsigned int speaker_num = 0; speaker_num < speaker_count; speaker_num++) {
			w[speaker_num].direction = speaker_directions[speaker_num];
			w[speaker_num].squared_gain = 0.0;
			w[speaker_num].effective_number_of_speakers = 0.0;
		}
		for (unsigned int speaker_num = 0; speaker_num < speaker_count; speaker_num++) {
			for (unsigned int other_speaker_num = 0; other_speaker_num < speaker_count; other_speaker_num++) {
				w[speaker_num].effective_number_of_speakers += 0.5 * (1.0 + w[speaker_num].direction.dot(w[other_speaker_num].direction));
			}
		}
	}

	unsigned int get_speaker_count() const {
		return (unsigned int)speakers.size();
	}

	Vector3 get_speaker_direction(unsigned int index) const {
		return speakers.ptr()[index].direction;
	}

	void calculate(const Vector3 &source_direction, real_t tightness, unsigned int volume_count, real_t *volumes) const {
		const Speaker *r = speakers.ptr();
		real_t sum_squared_gains = 0.0;
		for (unsigned int speaker_num = 0; speaker_num < (unsigned int)speakers.size(); speaker_num++) {
			real_t initial_gain = 0.5 * std::pow(1.0 + r[speaker_num].direction.dot(source_direction), tightness) / r[speaker_num].effective_number_of_speakers;
			r[speaker_num].squared_gain = initial_gain * initial_gain;
			sum_squared_gains += r[speaker_num].squared_gain;
		}

		for (unsigned int speaker_num = 0; speaker_num < MIN(volume_count, (unsigned int)speakers.size()); speaker_num++) {
			volumes[speaker_num] = std::sqrt(r[speaker_num].squared_gain / sum_squared_gains);
		}
	}
};

//TODO: hardcoded main speaker directions for 2, 3.1, 5.1 and 7.1 setups - these are simplified and could also be made configurable
static const Vector3 speaker_directions[7] = {
	Vector3(-1.0, 0.0, -1.0).normalized(), // front-left
	Vector3(1.0, 0.0, -1.0).normalized(), // front-right
	Vector3(0.0, 0.0, -1.0).normalized(), // center
	Vector3(-1.0, 0.0, 1.0).normalized(), // rear-left
	Vector3(1.0, 0.0, 1.0).normalized(), // rear-right
	Vector3(-1.0, 0.0, 0.0).normalized(), // side-left
	Vector3(1.0, 0.0, 0.0).normalized(), // side-right
};

static void _calc_output_vol(const Vector3 &source_dir, real_t tightness, AudioSpeakerInternal::ListenerVolumes &output) {
	unsigned int speaker_count = 0; // only main speakers (no LFE)
	switch (AudioServer::get_singleton()->get_speaker_mode()) {
		case AuSE::SPEAKER_MODE_STEREO:
			speaker_count = 2;
			break;
		case AuSE::SPEAKER_SURROUND_31:
			speaker_count = 3;
			break;
		case AuSE::SPEAKER_SURROUND_51:
			speaker_count = 5;
			break;
		case AuSE::SPEAKER_SURROUND_71:
			speaker_count = 7;
			break;
	}

	Spcap spcap(speaker_count, speaker_directions); //TODO: should only be created/recreated once the speaker mode / speaker positions changes
	real_t volumes[7] = {};
	spcap.calculate(source_dir, tightness, speaker_count, volumes);

	switch (AudioServer::get_singleton()->get_speaker_mode()) {
		case AuSE::SPEAKER_SURROUND_71:
			output[3].left = volumes[5]; // side-left
			output[3].right = volumes[6]; // side-right
			[[fallthrough]];
		case AuSE::SPEAKER_SURROUND_51:
			output[2].left = volumes[3]; // rear-left
			output[2].right = volumes[4]; // rear-right
			[[fallthrough]];
		case AuSE::SPEAKER_SURROUND_31:
			output[1].right = 1.0; // LFE - always full power
			output[1].left = volumes[2]; // center
			[[fallthrough]];
		case AuSE::SPEAKER_MODE_STEREO:
			output[0].right = volumes[1]; // front-right
			output[0].left = volumes[0]; // front-left
			break;
	}
}

// Set the volume to cosine of half horizontal the angle from the source to the left/right speaker direction ignoring elevation.
// Then scale `cosx` so that greatest ratio of the speaker volumes is `1-panning_strength`.
// See https://github.com/godotengine/godot/issues/103989 for evidence that this is the most standard implementation.
static AudioFrame _calc_output_vol_stereo(const Vector3 &source_dir, real_t panning_strength) {
	double flatrad = sqrt(source_dir.x * source_dir.x + source_dir.z * source_dir.z);
	double g = CLAMP((1.0 - panning_strength) * (1.0 - panning_strength), 0.0, 1.0);
	double f = (1.0 - g) / (1.0 + g);
	double cosx = CLAMP(source_dir.x / (flatrad == 0.0 ? 1.0 : flatrad), -1.0, 1.0);
	double fcosx = cosx * f;
	return AudioFrame(sqrt((-fcosx + 1.0) / 2.0), sqrt((fcosx + 1.0) / 2.0));
}

float AudioSpeakerInternal::get_attenuation_db(const AudioPlace3D &p_place, float p_distance) {
	float att = 0;
	switch (p_place.attenuation_model) {
		case AudioStreamPlayer3D::ATTENUATION_INVERSE_DISTANCE: {
			att = Math::linear_to_db(1.0 / ((p_distance / p_place.unit_size) + CMP_EPSILON));
		} break;
		case AudioStreamPlayer3D::ATTENUATION_INVERSE_SQUARE_DISTANCE: {
			float d = (p_distance / p_place.unit_size);
			d *= d;
			att = Math::linear_to_db(1.0 / (d + CMP_EPSILON));
		} break;
		case AudioStreamPlayer3D::ATTENUATION_LOGARITHMIC: {
			att = -20 * Math::log(p_distance / p_place.unit_size + CMP_EPSILON);
		} break;
		case AudioStreamPlayer3D::ATTENUATION_DISABLED:
			break;
		default: {
			ERR_PRINT("Unknown attenuation type");
			break;
		}
	}

	att += p_place.volume_db;
	if (att > p_place.max_db) {
		att = p_place.max_db;
	}

	return att;
}

Node3D *AudioSpeakerInternal::get_listener_3d(Camera3D *p_camera) {
	if (!p_camera) {
		return nullptr;
	}
	Viewport *viewport = p_camera->get_viewport();
	if (!viewport || !viewport->is_audio_listener_3d()) {
		return nullptr;
	}
	AudioListener3D *listener = viewport->get_audio_listener_3d();
	return listener ? static_cast<Node3D *>(listener) : p_camera;
}

float AudioSpeakerInternal::calculate_volumes_3d(const AudioPlace3D &p_place, const Vector3 &p_listener_position, const Vector3 &p_local_position, ListenerVolumes &r_volumes) {
	const float distance = p_local_position.length();
	float multiplier = Math::db_to_linear(get_attenuation_db(p_place, distance));
	if (p_place.max_distance > 0) {
		multiplier *= MAX(0, 1.0 - (distance / p_place.max_distance));
	}

	float db_att = (1.0 - MIN(1.0, multiplier)) * p_place.attenuation_filter_db;

	if (p_place.emission_angle_enabled) {
		Vector3 listenertopos = p_place.transform.origin - p_listener_position;
		float c = listenertopos.normalized().dot(p_place.transform.basis.get_column(2).normalized()); //it's z negative
		float angle = Math::rad_to_deg(Math::acos(c));
		if (angle > p_place.emission_angle) {
			db_att -= -p_place.emission_angle_filter_attenuation_db;
		}
	}

	r_volumes.resize_uninitialized(AuSC::MAX_CHANNELS_PER_BUS);
	for (AudioFrame &frame : r_volumes) {
		frame = AudioFrame(0, 0);
	}

	if (AudioServer::get_singleton()->get_speaker_mode() == AuSE::SPEAKER_MODE_STEREO) {
		r_volumes[0] = _calc_output_vol_stereo(p_local_position, p_place.panning_strength);
	} else {
		// Bake in a constant factor here to allow the project setting defaults for 2d and 3d to be normalized to 1.0.
		_calc_output_vol(p_local_position.normalized(), p_place.panning_strength * 2.0f, r_volumes);
	}

	for (AudioFrame &frame : r_volumes) {
		frame *= multiplier;
	}

	return Math::db_to_linear(db_att);
}

void AudioSpeakerInternal::apply_max_volumes(AudioFrame *r_volumes, const ListenerVolumes &p_listener_volumes) {
	// note: indexed loops with Vector are slow, so we use raw pointers on purpose here
	const AudioFrame *listener_volumes = p_listener_volumes.ptr();

	for (int i = 0; i < AuSC::MAX_CHANNELS_PER_BUS; i++) {
		r_volumes[i].left = MAX(listener_volumes[i].left, r_volumes[i].left);
		r_volumes[i].right = MAX(listener_volumes[i].right, r_volumes[i].right);
	}
}
#endif // _3D_DISABLED

AudioSpeakerInternal::AudioSpeakerInternal(Node *p_node, VolumesCallback p_volumes_callback, bool p_positioned) {
	node = p_node;
	volumes_callback = p_volumes_callback;
	positioned = p_positioned;
	bus = SceneStringName(Master);

	AudioServer::get_singleton()->connect("bus_layout_changed", callable_mp(this, &AudioSpeakerInternal::_buses_changed));
	AudioServer::get_singleton()->connect("bus_renamed", callable_mp(this, &AudioSpeakerInternal::_buses_changed).unbind(3));
	AudioServer::get_singleton()->connect("bus_output_mode_changed", callable_mp(this, &AudioSpeakerInternal::_bus_output_mode_changed));
}
