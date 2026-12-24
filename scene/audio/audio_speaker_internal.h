/**************************************************************************/
/*  audio_speaker_internal.h                                              */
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

#include "core/math/vector2.h"
#include "core/templates/fixed_vector.h"
#include "core/templates/hash_set.h"
#include "servers/audio/audio_frame.h"
#include "servers/audio/audio_server.h"
#include "servers/audio/audio_server_constants.h"

#ifndef _3D_DISABLED
#include "core/math/transform_3d.h"
#include "scene/3d/audio_stream_player_3d.h"

class Camera3D;
#endif // _3D_DISABLED

class AudioCommand;
class AudioCommands;
class Node;

#ifndef _2D_DISABLED
class Viewport;

// What the volumes of an audio player or speaker in 2D depend on, besides the listener.
struct AudioPlace2D {
	Vector2 position; // Global.
	float volume_db = 0.0f;
	float max_distance = 2000.0f;
	float attenuation = 1.0f;
	float panning_strength = 0.5f; // Already multiplied with the project setting.
};
#endif // _2D_DISABLED

#ifndef _3D_DISABLED

// What the volumes of an audio player or speaker in 3D depend on, besides the listener.
struct AudioPlace3D {
	Transform3D transform; // Global.
	float volume_db = 0.0f;
	float unit_size = 10.0f;
	float max_db = 3.0f;
	float max_distance = 0.0f;
	float panning_strength = 0.5f; // Already multiplied with the project setting.
	AudioStreamPlayer3D::AttenuationModel attenuation_model = AudioStreamPlayer3D::ATTENUATION_INVERSE_DISTANCE;
	float attenuation_filter_db = -24.0f;
	bool emission_angle_enabled = false;
	float emission_angle = 45.0f;
	float emission_angle_filter_attenuation_db = -12.0f;
};
#endif // _3D_DISABLED

// The part that all speaker nodes share: which bus they play, and their entry in the mixer while they are in the tree and switched on.
// Its static functions turn a place into volumes, the same way for audio players and speakers.
class AudioSpeakerInternal : public Object {
	GDCLASS(AudioSpeakerInternal, Object);

public:
	// How loud the node plays its bus now.
	typedef AudioServer::SpeakerVolumes (*VolumesCallback)(const Node *p_node);

private:
	Node *node = nullptr;
	VolumesCallback volumes_callback = nullptr;
	bool positioned = false;

	StringName bus;
	bool enabled = true;
	float volume_db = 0.0f;
	AuSE::StereoSide stereo_side = AuSE::STEREO_SIDE_BOTH;

	AudioServer::BusSpeaker *bus_speaker = nullptr; // Belongs to the mixer.
	AudioServer::SpeakerVolumes volumes;
	uint64_t last_mix_count = 0;
	HashSet<StringName> missing_buses; // One message for each of them.

	// "Set Volume" of an audio command on its way. Runs while the node has its internal process step.
	struct SpeakerVolumeMove {
		float from_db = 0.0f;
		float to_db = 0.0f;
		float duration = 0.0f; // In seconds.
		float elapsed = 0.0f;
	};
	SpeakerVolumeMove volume_move;

	void _apply_volume_db(float p_volume_db);
	void _start_volume_move(float p_volume_db, float p_duration);
	void _advance_volume_move(float p_delta);
	void _end_volume_move();

	void _start();
	void _stop();
	void _warn_missing_bus();
	void _buses_changed();
	void _bus_output_mode_changed(int p_bus, AuSE::BusOutputMode p_mode);

public:
	using ListenerVolumes = FixedVector<AudioFrame, AuSC::MAX_CHANNELS_PER_BUS>;

	void notification(int p_what);
	void update_volumes();
	void get_configuration_warnings(PackedStringArray &r_warnings) const;

	void set_bus(const StringName &p_bus);
	StringName get_bus() const { return bus; }

	void set_enabled(bool p_enabled);
	bool is_enabled() const { return enabled; }

	void set_volume_db(float p_volume_db);
	float get_volume_db() const { return volume_db; }

	void set_volume_linear(float p_volume_linear);
	float get_volume_linear() const;

	// Runs "Set Volume". Every other command belongs to the player of the bus.
	Error execute(const Ref<AudioCommand> &p_command);
	Error execute_commands(const Ref<AudioCommands> &p_commands);

	void set_stereo_side(AuSE::StereoSide p_stereo_side);
	AuSE::StereoSide get_stereo_side() const { return stereo_side; }

#ifndef _2D_DISABLED
	// Raises the volume to what the listener of the viewport hears: its `AudioListener2D`, else the center of its screen.
	// Nothing changes if the viewport does not listen, or the place is out of range.
	static void add_volume_2d(const AudioPlace2D &p_place, Viewport *p_viewport, AudioFrame &r_volume);
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
	// What hears the 3D sound in the viewport of the camera: its `AudioListener3D`, else the camera. `nullptr` if this viewport does not listen.
	static Node3D *get_listener_3d(Camera3D *p_camera);
	static float get_attenuation_db(const AudioPlace3D &p_place, float p_distance);
	// The volumes for one listener. Does not check the range. Returns the gain of the filter for distance and emission angle.
	static float calculate_volumes_3d(const AudioPlace3D &p_place, const Vector3 &p_listener_position, const Vector3 &p_local_position, ListenerVolumes &r_volumes);
	// Several listeners: the loudest one counts.
	static void apply_max_volumes(AudioFrame *r_volumes, const ListenerVolumes &p_listener_volumes);
#endif // _3D_DISABLED

	AudioSpeakerInternal(Node *p_node, VolumesCallback p_volumes_callback, bool p_positioned);
};
