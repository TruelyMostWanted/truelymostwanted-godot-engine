/**************************************************************************/
/*  video_stream_transitions.cpp                                          */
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

#include "video_stream_transitions.h"

#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_uid.h"
#include "core/object/class_db.h"

Ref<VideoStreamTransitions> VideoStreamTransitions::project_list;
String VideoStreamTransitions::project_list_path;

// An empty side fits any film. A file that nobody knows resolves to an empty path. It must
// not fit a film without a file, whose path is empty too.
static bool _fits(const String &p_rule_path, const String &p_film_path) {
	if (p_rule_path.is_empty()) {
		return true;
	}
	return !p_film_path.is_empty() && ResourceUID::ensure_path_nocheck(p_rule_path) == p_film_path;
}

void VideoStreamTransitions::set_rules(const TypedArray<VideoStreamTransitionRule> &p_rules) {
	Vector<Ref<VideoStreamTransitionRule>> new_rules;
	new_rules.resize(p_rules.size());
	Ref<VideoStreamTransitionRule> *new_rules_ptr = new_rules.ptrw();
	for (int i = 0; i < p_rules.size(); i++) {
		new_rules_ptr[i] = p_rules[i];
	}
	rules = new_rules;
	emit_changed();
}

TypedArray<VideoStreamTransitionRule> VideoStreamTransitions::get_rules() const {
	TypedArray<VideoStreamTransitionRule> copy;
	copy.resize(rules.size());
	for (int i = 0; i < rules.size(); i++) {
		copy[i] = rules[i];
	}
	return copy;
}

void VideoStreamTransitions::set_default_transition(const Ref<VideoStreamTransition> &p_transition) {
	default_transition = p_transition;
	emit_changed();
}

Ref<VideoStreamTransition> VideoStreamTransitions::get_default_transition() const {
	return default_transition;
}

void VideoStreamTransitions::add_rule(const Ref<VideoStreamTransitionRule> &p_rule) {
	ERR_FAIL_COND_MSG(p_rule.is_null(), "The rule is null. Nothing changed.");
	rules.push_back(p_rule);
	emit_changed();
}

void VideoStreamTransitions::remove_rule(int p_index) {
	ERR_FAIL_INDEX_MSG(p_index, rules.size(), vformat("There is no rule at index %d. Nothing changed.", p_index));
	rules.remove_at(p_index);
	emit_changed();
}

Ref<VideoStreamTransitionRule> VideoStreamTransitions::find_rule(const Ref<VideoStream> &p_from, const Ref<VideoStream> &p_to) const {
	int closeness = 0;
	return find_closest_rule(p_from, p_to, closeness);
}

Ref<VideoStreamTransitionRule> VideoStreamTransitions::find_closest_rule(const Ref<VideoStream> &p_from, const Ref<VideoStream> &p_to, int &r_closeness) const {
	const String from = get_film_path(p_from);
	const String to = get_film_path(p_to);

	r_closeness = 0;
	Ref<VideoStreamTransitionRule> closest;
	for (const Ref<VideoStreamTransitionRule> &rule : rules) {
		if (rule.is_null() || rule->get_transition().is_null()) {
			continue;
		}
		const String from_path = rule->get_from_path();
		const String to_path = rule->get_to_path();
		const int closeness = (from_path.is_empty() ? 0 : 2) + (to_path.is_empty() ? 0 : 1);
		if (closeness == 3 && from == to) {
			continue; // From a film to itself: never used, so that the next closest rule counts.
		}
		// Two empty sides have closeness 0 and are skipped. If two fit equally, the upper one stays.
		if (closeness > r_closeness && _fits(from_path, from) && _fits(to_path, to)) {
			closest = rule;
			r_closeness = closeness;
		}
	}
	return closest;
}

String VideoStreamTransitions::get_film_path(const Ref<VideoStream> &p_stream) {
	if (p_stream.is_null()) {
		return String();
	}
	const String path = p_stream->get_path();
	const String file = Ref<VideoStream>(p_stream)->get_file();
	if ((path.is_empty() || p_stream->is_built_in()) && !file.is_empty()) {
		return ResourceUID::ensure_path_nocheck(file);
	}
	return path;
}

Ref<VideoStreamTransitions> VideoStreamTransitions::get_project_list() {
	const String path = GLOBAL_GET("video/transitions/default_list");
	if (path == project_list_path) {
		return project_list;
	}
	project_list_path = path;
	project_list.unref();
	if (path.is_empty()) {
		return project_list;
	}
	// Checked first: the loader has an error of its own for a missing file.
	const String file = ResourceUID::ensure_path_nocheck(path);
	if (!file.is_empty() && ResourceLoader::exists(file)) {
		project_list = ResourceLoader::load(file);
	}
	ERR_FAIL_COND_V_MSG(project_list.is_null(), project_list, vformat("Cannot load the video stream transitions \"%s\" (project setting \"video/transitions/default_list\").", path));
	return project_list;
}

void VideoStreamTransitions::clear_project_list() {
	project_list.unref();
	project_list_path = String();
}

void VideoStreamTransitions::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_rules", "value"), &VideoStreamTransitions::set_rules);
	ClassDB::bind_method(D_METHOD("get_rules"), &VideoStreamTransitions::get_rules);
	ClassDB::bind_method(D_METHOD("set_default_transition", "value"), &VideoStreamTransitions::set_default_transition);
	ClassDB::bind_method(D_METHOD("get_default_transition"), &VideoStreamTransitions::get_default_transition);
	ClassDB::bind_method(D_METHOD("add_rule", "rule"), &VideoStreamTransitions::add_rule);
	ClassDB::bind_method(D_METHOD("remove_rule", "index"), &VideoStreamTransitions::remove_rule);
	ClassDB::bind_method(D_METHOD("find_rule", "from", "to"), &VideoStreamTransitions::find_rule);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "rules", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VideoStreamTransitionRule")), "set_rules", "get_rules");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "default_transition", PROPERTY_HINT_RESOURCE_TYPE, VideoStreamTransition::get_class_static()), "set_default_transition", "get_default_transition");
}
