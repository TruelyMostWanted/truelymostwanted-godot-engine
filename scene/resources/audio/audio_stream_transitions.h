/**************************************************************************/
/*  audio_stream_transitions.h                                            */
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
#include "core/variant/typed_array.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/audio/audio_stream_transition_rule.h"

// All transitions of a game or of one audio player: rules for two streams and a general
// transition for streams without a rule.
class AudioStreamTransitions : public Resource {
	GDCLASS(AudioStreamTransitions, Resource);

	Vector<Ref<AudioStreamTransitionRule>> rules;
	Ref<AudioStreamTransition> default_transition;

	static Ref<AudioStreamTransitions> project_list;
	static String project_list_path; // The setting that `project_list` was loaded for, also if that failed.

protected:
	static void _bind_methods();

public:
	void set_rules(const TypedArray<AudioStreamTransitionRule> &p_rules);
	TypedArray<AudioStreamTransitionRule> get_rules() const;

	void set_default_transition(const Ref<AudioStreamTransition> &p_transition);
	Ref<AudioStreamTransition> get_default_transition() const;

	void add_rule(const Ref<AudioStreamTransitionRule> &p_rule);
	void remove_rule(int p_index);

	Ref<AudioStreamTransitionRule> find_rule(const Ref<AudioStream> &p_from, const Ref<AudioStream> &p_to) const;
	// Not bound. Closeness: 3 both streams, 2 only the old one, 1 only the new one, 0 no rule.
	Ref<AudioStreamTransitionRule> find_closest_rule(const Ref<AudioStream> &p_from, const Ref<AudioStream> &p_to, int &r_closeness) const;

	// Not bound. The same for all pairs of tracks at once: old track * number of tracks + new track. Only fills
	// pairs without a transition. Looks up each path once, so that a long playlist starts without a delay.
	void find_track_transitions(const Vector<Ref<AudioStream>> &p_tracks, LocalVector<const AudioStreamTransition *> &r_transitions) const;

	// Not bound. The list of the project setting "audio/transitions/default_list", or null. It is loaded
	// at the first call and again for another file. A file that cannot be loaded gives one error.
	static Ref<AudioStreamTransitions> get_project_list();
	static void clear_project_list();
};
