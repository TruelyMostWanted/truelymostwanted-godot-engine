/**************************************************************************/
/*  audio_speaker_2d.h                                                    */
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

#include "scene/2d/node_2d.h"
#include "servers/audio/audio_server.h"

class AudioCommand;
class AudioCommands;
class AudioSpeakerInternal;

class AudioSpeaker2D : public Node2D {
	GDCLASS(AudioSpeaker2D, Node2D);

private:
	AudioSpeakerInternal *internal = nullptr;

	float max_distance = 2000.0f;
	float attenuation = 1.0f;
	float panning_strength = 1.0f;
	float cached_global_panning_strength = 0.5f;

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

	void set_max_distance(float p_pixels);
	float get_max_distance() const;

	void set_attenuation(float p_attenuation);
	float get_attenuation() const;

	void set_panning_strength(float p_panning_strength);
	float get_panning_strength() const;

	Error execute(const Ref<AudioCommand> &p_command);
	Error execute_commands(const Ref<AudioCommands> &p_commands);

	AudioSpeaker2D();
	~AudioSpeaker2D();
};
