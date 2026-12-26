/**************************************************************************/
/*  audio_stream_transition.h                                             */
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

#include "core/io/resource.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "scene/audio/audio_mixer_server.h"

// Describes how an audio player changes from one stream to the next. It knows neither the
// streams nor the progress of a change, so many players can share one file.
class AudioStreamTransition : public Resource {
	GDCLASS(AudioStreamTransition, Resource);

public:
	enum Mode {
		MODE_CUT,
		MODE_CROSSFADE,
		MODE_FADE_OUT_IN,
		MODE_MAX,
	};

private:
	Mode mode = MODE_CROSSFADE;
	AudioMixerServer::FadeCurve curve = AudioMixerServer::FADE_CURVE_EQUAL_POWER;
	float fade_out_duration = 1.0f;
	float fade_in_duration = 1.0f;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_mode(Mode p_mode);
	Mode get_mode() const;

	void set_fade_out_duration(float p_duration);
	float get_fade_out_duration() const;

	void set_fade_in_duration(float p_duration);
	float get_fade_in_duration() const;

	void set_curve(AudioMixerServer::FadeCurve p_curve);
	AudioMixerServer::FadeCurve get_curve() const;
};

VARIANT_ENUM_CAST(AudioStreamTransition::Mode);

// The values of a transition between two tracks. They are copied, so the audio thread reads no resource.
struct TrackTransition {
	AudioStreamTransition::Mode mode = AudioStreamTransition::MODE_CUT;
	AudioMixerServer::FadeCurve curve = AudioMixerServer::FADE_CURVE_LINEAR;
	float fade_out_duration = 0.0f; // Both are at most half of the shorter track.
	float fade_in_duration = 0.0f;

	bool operator==(const TrackTransition &p_other) const {
		return mode == p_other.mode && curve == p_other.curve && fade_out_duration == p_other.fade_out_duration && fade_in_duration == p_other.fade_in_duration;
	}
};

// The transitions between all tracks of one playback.
struct TrackTransitions {
	LocalVector<TrackTransition> transitions;
	LocalVector<uint16_t> pairs; // Old track * number of tracks + new track: index in `transitions` + 1, 0 if nothing was found.
};
