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

#include "core/io/resource_uid.h"
#include "core/object/class_db.h"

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
		// Two empty sides have closeness 0 and are skipped. If two fit equally, the upper one stays.
		if (closeness > r_closeness && _fits(from_path, from) && _fits(to_path, to)) {
			closest = rule;
			r_closeness = closeness;
		}
	}
	return closest;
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
