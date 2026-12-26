/**************************************************************************/
/*  audio_speaker_3d.h                                                    */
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

#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/node_3d.h"
#include "servers/audio/audio_server.h"

class AudioCommand;
class AudioCommands;
class AudioSpeakerInternal;

class AudioSpeaker3D : public Node3D {
	GDCLASS(AudioSpeaker3D, Node3D);

private:
	AudioSpeakerInternal *internal = nullptr;

	AudioStreamPlayer3D::AttenuationModel attenuation_model = AudioStreamPlayer3D::ATTENUATION_INVERSE_DISTANCE;
	float unit_size = 10.0f;
	float max_db = 3.0f;
	float max_distance = 0.0f;
	float panning_strength = 1.0f;
	float cached_global_panning_strength = 0.5f;
	bool emission_angle_enabled = false;
	float emission_angle = 45.0f;
	float emission_angle_filter_attenuation_db = -12.0f;
	float attenuation_filter_cutoff_hz = 5000.0f;
	float attenuation_filter_db = -24.0f;

	static AudioServer::SpeakerVolumes _get_volumes(const Node *p_node);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual PackedStringArray get_configuration_warnings() const override;

	void set_bus(const StringName &p_bus);
	StringName get_bus() const;

	void set_enabled(bool p_enabled);
	bool is_enabled() const;

	void set_volume_db(float p_volume_db);
	float get_volume_db() const;

	void set_volume_linear(float p_volume_linear);
	float get_volume_linear() const;

	void set_stereo_side(AuSE::StereoSide p_stereo_side);
	AuSE::StereoSide get_stereo_side() const;

	void set_attenuation_model(AudioStreamPlayer3D::AttenuationModel p_model);
	AudioStreamPlayer3D::AttenuationModel get_attenuation_model() const;

	void set_emission_angle_enabled(bool p_enabled);
	bool is_emission_angle_enabled() const;

	void set_unit_size(float p_unit_size);
	float get_unit_size() const;

	void set_max_db(float p_max_db);
	float get_max_db() const;

	void set_max_distance(float p_meters);
	float get_max_distance() const;

	void set_panning_strength(float p_panning_strength);
	float get_panning_strength() const;

	void set_emission_angle(float p_degrees);
	float get_emission_angle() const;

	void set_emission_angle_filter_attenuation_db(float p_db);
	float get_emission_angle_filter_attenuation_db() const;

	void set_attenuation_filter_cutoff_hz(float p_hz);
	float get_attenuation_filter_cutoff_hz() const;

	void set_attenuation_filter_db(float p_db);
	float get_attenuation_filter_db() const;

	Error execute(const Ref<AudioCommand> &p_command);
	Error execute_commands(const Ref<AudioCommands> &p_commands);

	AudioSpeaker3D();
	~AudioSpeaker3D();
};
