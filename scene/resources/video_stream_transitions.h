/**************************************************************************/
/*  video_stream_transitions.h                                            */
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
#include "core/variant/typed_array.h"
#include "scene/resources/video_stream.h"
#include "scene/resources/video_stream_transition_rule.h"

// All transitions of a game or of one video player: rules for two films and a general
// transition for films without a rule.
class VideoStreamTransitions : public Resource {
	GDCLASS(VideoStreamTransitions, Resource);

	Vector<Ref<VideoStreamTransitionRule>> rules;
	Ref<VideoStreamTransition> default_transition;

	static Ref<VideoStreamTransitions> project_list;
	static String project_list_path; // The setting that `project_list` was loaded for, also if that failed.

protected:
	static void _bind_methods();

public:
	void set_rules(const TypedArray<VideoStreamTransitionRule> &p_rules);
	TypedArray<VideoStreamTransitionRule> get_rules() const;

	void set_default_transition(const Ref<VideoStreamTransition> &p_transition);
	Ref<VideoStreamTransition> get_default_transition() const;

	void add_rule(const Ref<VideoStreamTransitionRule> &p_rule);
	void remove_rule(int p_index);

	Ref<VideoStreamTransitionRule> find_rule(const Ref<VideoStream> &p_from, const Ref<VideoStream> &p_to) const;
	// Not bound. Closeness: 3 both films, 2 only the old one, 1 only the new one, 0 no rule.
	Ref<VideoStreamTransitionRule> find_closest_rule(const Ref<VideoStream> &p_from, const Ref<VideoStream> &p_to, int &r_closeness) const;

	// Not bound. The file that a rule names for this film: its own one, or `file` for a film made in a script.
	static String get_film_path(const Ref<VideoStream> &p_stream);

	// Not bound. The list of the project setting "video/transitions/default_list", or null. It is loaded
	// at the first call and again for another file. A file that cannot be loaded gives one error.
	static Ref<VideoStreamTransitions> get_project_list();
	static void clear_project_list();
};
