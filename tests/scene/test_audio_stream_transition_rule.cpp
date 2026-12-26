/**************************************************************************/
/*  test_audio_stream_transition_rule.cpp                                 */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_audio_stream_transition_rule)

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "scene/resources/audio/audio_stream_transition_rule.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestAudioStreamTransitionRule {

// Counts the errors and warnings while it lives. The console stays quiet.
struct ErrorCounter {
	ErrorHandlerList handler;
	int count = 0;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorCounter *>(p_self)->count++;
	}

	ErrorCounter() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}

	~ErrorCounter() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

TEST_CASE("[AudioStreamTransitionRule] A new rule is empty") {
	Ref<AudioStreamTransitionRule> rule;
	rule.instantiate();
	CHECK(rule->get_from_path() == "");
	CHECK(rule->get_to_path() == "");
	CHECK(rule->get_transition().is_null());
}

TEST_CASE("[AudioStreamTransitionRule] The properties work by name, as in a script") {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	Object *created = ClassDB::instantiate("AudioStreamTransitionRule");
	Ref<AudioStreamTransitionRule> rule = Object::cast_to<AudioStreamTransitionRule>(created);
	REQUIRE(rule.is_valid());

	rule->set("from_path", "res://music/calm.ogg");
	rule->set("to_path", "res://music/fight.ogg");
	rule->set("transition", transition);
	CHECK(rule->get_from_path() == "res://music/calm.ogg");
	CHECK(rule->get_to_path() == "res://music/fight.ogg");
	CHECK(rule->get_transition() == transition);
	CHECK(String(rule->get("from_path")) == "res://music/calm.ogg");
	CHECK(String(rule->get("to_path")) == "res://music/fight.ogg");
	CHECK(Ref<AudioStreamTransition>(rule->get("transition")) == transition);

	rule->set_transition(Ref<AudioStreamTransition>());
	CHECK(rule->get_transition().is_null());
}

TEST_CASE("[AudioStreamTransitionRule] A file that does not exist is kept without an error (REQ-31)") {
	const String missing_path = "res://music/audio_stream_transition_rule_missing.ogg";
	const String missing_uid = "uid://bq2c4calm0x1";
	REQUIRE_FALSE(ResourceUID::get_singleton()->has_id(ResourceUID::get_singleton()->text_to_id(missing_uid)));
	Ref<AudioStreamTransitionRule> rule;
	rule.instantiate();

	int errors = 0;
	{
		ErrorCounter counter;
		rule->set_from_path(missing_path);
		rule->set_to_path(missing_uid);
		errors = counter.count;
	}
	CHECK(errors == 0);
	CHECK(rule->get_from_path() == missing_path);
	CHECK(rule->get_to_path() == missing_uid);
}

TEST_CASE("[AudioStreamTransitionRule] Both sides and the transition are saved") {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	transition->set_mode(AudioStreamTransition::MODE_CUT);
	Ref<AudioStreamTransitionRule> rule;
	rule.instantiate();
	rule->set_from_path("uid://bq2c4calm0x1");
	rule->set_to_path("res://music/fight.ogg");
	rule->set_transition(transition);

	const String path = TestUtils::get_temp_path("audio_stream_transition_rule.tres");
	REQUIRE(ResourceSaver::save(rule, path) == OK);
	Ref<AudioStreamTransitionRule> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_from_path() == "uid://bq2c4calm0x1");
	CHECK(loaded->get_to_path() == "res://music/fight.ogg");
	REQUIRE(loaded->get_transition().is_valid());
	CHECK(loaded->get_transition()->get_mode() == AudioStreamTransition::MODE_CUT);
}

TEST_CASE("[AudioStreamTransitionRule] Each change emits changed") {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	Ref<AudioStreamTransitionRule> rule;
	rule.instantiate();
	Array emissions;
	emissions.push_back(Array());

	SIGNAL_WATCH(*rule, "changed");
	rule->set_from_path("res://music/calm.ogg");
	SIGNAL_CHECK("changed", emissions);
	rule->set_to_path("res://music/fight.ogg");
	SIGNAL_CHECK("changed", emissions);
	rule->set_transition(transition);
	SIGNAL_CHECK("changed", emissions);
	SIGNAL_UNWATCH(*rule, "changed");
}

} // namespace TestAudioStreamTransitionRule
