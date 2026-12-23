/**************************************************************************/
/*  audio_stream_transitions.cpp                                          */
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

#include "audio_stream_transitions.h"

#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_uid.h"
#include "core/object/class_db.h"

Ref<AudioStreamTransitions> AudioStreamTransitions::project_list;
String AudioStreamTransitions::project_list_path;

// An empty side fits any stream. A file that nobody knows resolves to an empty path. It must
// not fit a stream without a file, whose path is empty too.
static bool _fits(const String &p_rule_path, const String &p_stream_path) {
	if (p_rule_path.is_empty()) {
		return true;
	}
	return !p_stream_path.is_empty() && ResourceUID::ensure_path_nocheck(p_rule_path) == p_stream_path;
}

void AudioStreamTransitions::set_rules(const TypedArray<AudioStreamTransitionRule> &p_rules) {
	Vector<Ref<AudioStreamTransitionRule>> new_rules;
	new_rules.resize(p_rules.size());
	Ref<AudioStreamTransitionRule> *new_rules_ptr = new_rules.ptrw();
	for (int i = 0; i < p_rules.size(); i++) {
		new_rules_ptr[i] = p_rules[i];
	}
	rules = new_rules;
	emit_changed();
}

TypedArray<AudioStreamTransitionRule> AudioStreamTransitions::get_rules() const {
	TypedArray<AudioStreamTransitionRule> copy;
	copy.resize(rules.size());
	for (int i = 0; i < rules.size(); i++) {
		copy[i] = rules[i];
	}
	return copy;
}

void AudioStreamTransitions::set_default_transition(const Ref<AudioStreamTransition> &p_transition) {
	default_transition = p_transition;
	emit_changed();
}

Ref<AudioStreamTransition> AudioStreamTransitions::get_default_transition() const {
	return default_transition;
}

void AudioStreamTransitions::add_rule(const Ref<AudioStreamTransitionRule> &p_rule) {
	ERR_FAIL_COND_MSG(p_rule.is_null(), "The rule is null. Nothing changed.");
	rules.push_back(p_rule);
	emit_changed();
}

void AudioStreamTransitions::remove_rule(int p_index) {
	ERR_FAIL_INDEX_MSG(p_index, rules.size(), vformat("There is no rule at index %d. Nothing changed.", p_index));
	rules.remove_at(p_index);
	emit_changed();
}

Ref<AudioStreamTransitionRule> AudioStreamTransitions::find_rule(const Ref<AudioStream> &p_from, const Ref<AudioStream> &p_to) const {
	int closeness = 0;
	return find_closest_rule(p_from, p_to, closeness);
}

Ref<AudioStreamTransitionRule> AudioStreamTransitions::find_closest_rule(const Ref<AudioStream> &p_from, const Ref<AudioStream> &p_to, int &r_closeness) const {
	const String from = p_from.is_valid() ? p_from->get_path() : String();
	const String to = p_to.is_valid() ? p_to->get_path() : String();

	r_closeness = 0;
	Ref<AudioStreamTransitionRule> closest;
	for (const Ref<AudioStreamTransitionRule> &rule : rules) {
		if (rule.is_null() || rule->get_transition().is_null()) {
			continue;
		}
		const String from_path = rule->get_from_path();
		const String to_path = rule->get_to_path();
		const int closeness = (from_path.is_empty() ? 0 : 2) + (to_path.is_empty() ? 0 : 1);
		if (closeness == 3 && from == to) {
			continue; // From a stream to itself: never used, so that the next closest rule counts.
		}
		// Two empty sides have closeness 0 and are skipped. If two fit equally, the upper one stays.
		if (closeness > r_closeness && _fits(from_path, from) && _fits(to_path, to)) {
			closest = rule;
			r_closeness = closeness;
		}
	}
	return closest;
}

// The tracks that one side of a rule fits, with the same answer as _fits().
static void _find_fitting_tracks(const String &p_rule_path, const LocalVector<String> &p_track_paths, LocalVector<uint32_t> &r_tracks) {
	r_tracks.clear();
	const String path = ResourceUID::ensure_path_nocheck(p_rule_path);
	for (uint32_t i = 0; i < p_track_paths.size(); i++) {
		if (p_rule_path.is_empty() || (!path.is_empty() && path == p_track_paths[i])) {
			r_tracks.push_back(i);
		}
	}
}

void AudioStreamTransitions::find_track_transitions(const Vector<Ref<AudioStream>> &p_tracks, LocalVector<const AudioStreamTransition *> &r_transitions) const {
	const uint32_t count = p_tracks.size();
	ERR_FAIL_COND(r_transitions.size() != count * count);

	LocalVector<String> paths;
	for (const Ref<AudioStream> &track : p_tracks) {
		paths.push_back(track.is_valid() ? track->get_path() : String());
	}

	LocalVector<const AudioStreamTransition *> closest;
	closest.resize_initialized(count * count);
	LocalVector<int> closest_closeness;
	closest_closeness.resize_initialized(count * count);
	LocalVector<uint32_t> from_tracks;
	LocalVector<uint32_t> to_tracks;
	for (const Ref<AudioStreamTransitionRule> &rule : rules) {
		if (rule.is_null() || rule->get_transition().is_null()) {
			continue;
		}
		const String from_path = rule->get_from_path();
		const String to_path = rule->get_to_path();
		const int closeness = (from_path.is_empty() ? 0 : 2) + (to_path.is_empty() ? 0 : 1);
		if (closeness == 0) {
			continue;
		}
		_find_fitting_tracks(from_path, paths, from_tracks);
		if (from_tracks.is_empty()) {
			continue;
		}
		_find_fitting_tracks(to_path, paths, to_tracks);
		for (const uint32_t from : from_tracks) {
			for (const uint32_t to : to_tracks) {
				if (closeness == 3 && paths[from] == paths[to]) {
					continue; // As in find_closest_rule().
				}
				const uint32_t pair = from * count + to;
				if (closeness > closest_closeness[pair]) {
					closest_closeness[pair] = closeness;
					closest[pair] = rule->get_transition().ptr();
				}
			}
		}
	}

	for (uint32_t i = 0; i < closest.size(); i++) {
		if (!r_transitions[i]) {
			r_transitions[i] = closest[i];
		}
	}
}

Ref<AudioStreamTransitions> AudioStreamTransitions::get_project_list() {
	const String path = GLOBAL_GET("audio/transitions/default_list");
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
	ERR_FAIL_COND_V_MSG(project_list.is_null(), project_list, vformat("Cannot load the audio stream transitions \"%s\" (project setting \"audio/transitions/default_list\").", path));
	return project_list;
}

void AudioStreamTransitions::clear_project_list() {
	project_list.unref();
	project_list_path = String();
}

void AudioStreamTransitions::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_rules", "value"), &AudioStreamTransitions::set_rules);
	ClassDB::bind_method(D_METHOD("get_rules"), &AudioStreamTransitions::get_rules);
	ClassDB::bind_method(D_METHOD("set_default_transition", "value"), &AudioStreamTransitions::set_default_transition);
	ClassDB::bind_method(D_METHOD("get_default_transition"), &AudioStreamTransitions::get_default_transition);
	ClassDB::bind_method(D_METHOD("add_rule", "rule"), &AudioStreamTransitions::add_rule);
	ClassDB::bind_method(D_METHOD("remove_rule", "index"), &AudioStreamTransitions::remove_rule);
	ClassDB::bind_method(D_METHOD("find_rule", "from", "to"), &AudioStreamTransitions::find_rule);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "rules", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("AudioStreamTransitionRule")), "set_rules", "get_rules");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "default_transition", PROPERTY_HINT_RESOURCE_TYPE, AudioStreamTransition::get_class_static()), "set_default_transition", "get_default_transition");
}
