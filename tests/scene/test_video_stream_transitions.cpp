/**************************************************************************/
/*  test_video_stream_transitions.cpp                                     */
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

TEST_FORCE_LINK(test_video_stream_transitions)

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_uid.h"
#include "core/object/class_db.h"
#include "scene/resources/video_stream_transitions.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestVideoStreamTransitions {

// Counts the errors and warnings while it lives and keeps the text of the last one. The console stays quiet.
struct ErrorText {
	ErrorHandlerList handler;
	String text;
	int count = 0;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		ErrorText *self = static_cast<ErrorText *>(p_self);
		self->text = String::utf8(p_message);
		self->count++;
	}

	String take() {
		const String taken = text;
		text = String();
		return taken;
	}

	ErrorText() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}

	~ErrorText() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

// Paths of films that only exist in these tests.
static const char *NEWS = "res://video_stream_transitions/news.webm";
static const char *SPORT = "res://video_stream_transitions/sport.webm";
static const char *STORY = "res://video_stream_transitions/story.ogv";

static Ref<VideoStream> make_film(const String &p_path = String(), const String &p_file = String()) {
	Ref<VideoStream> film;
	film.instantiate();
	if (!p_path.is_empty()) {
		film->set_path(p_path);
	}
	film->set_file(p_file);
	return film;
}

static Ref<VideoStreamTransitionRule> make_rule(const String &p_from, const String &p_to, bool p_with_transition = true) {
	Ref<VideoStreamTransitionRule> rule;
	rule.instantiate();
	rule->set_from_path(p_from);
	rule->set_to_path(p_to);
	if (p_with_transition) {
		Ref<VideoStreamTransition> transition;
		transition.instantiate();
		rule->set_transition(transition);
	}
	return rule;
}

TEST_CASE("[VideoStreamTransitions] Rules are added, removed and copied") {
	Ref<VideoStreamTransitions> list;
	list.instantiate();
	CHECK(list->get_rules().is_empty());
	CHECK(list->get_default_transition().is_null());
	const Ref<VideoStreamTransitionRule> first = make_rule(NEWS, "");
	const Ref<VideoStreamTransitionRule> second = make_rule(SPORT, "");
	Array emissions;
	emissions.push_back(Array());

	SIGNAL_WATCH(*list, "changed");
	list->add_rule(first);
	SIGNAL_CHECK("changed", emissions);
	list->add_rule(second);
	SIGNAL_CHECK("changed", emissions);
	TypedArray<VideoStreamTransitionRule> taken = list->get_rules();
	REQUIRE(taken.size() == 2);
	CHECK(Ref<VideoStreamTransitionRule>(taken[0]) == first);
	CHECK(Ref<VideoStreamTransitionRule>(taken[1]) == second);
	taken.clear();
	CHECK(list->get_rules().size() == 2);

	list->remove_rule(0);
	SIGNAL_CHECK("changed", emissions);
	REQUIRE(list->get_rules().size() == 1);
	CHECK(Ref<VideoStreamTransitionRule>(list->get_rules()[0]) == second);
	{
		ErrorText error;
		list->add_rule(Ref<VideoStreamTransitionRule>());
		CHECK(error.take() == "The rule is null. Nothing changed.");
		list->remove_rule(1);
		CHECK(error.take() == "There is no rule at index 1. Nothing changed.");
		list->remove_rule(-1);
		CHECK(error.take() == "There is no rule at index -1. Nothing changed.");
	}
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(*list, "changed");
	CHECK(list->get_rules().size() == 1);
}

TEST_CASE("[VideoStreamTransitions] Methods and properties work by name, as in a script") {
	const Ref<VideoStreamTransitions> list = Object::cast_to<VideoStreamTransitions>(ClassDB::instantiate("VideoStreamTransitions"));
	REQUIRE(list.is_valid());
	const Ref<VideoStreamTransitionRule> rule = Object::cast_to<VideoStreamTransitionRule>(ClassDB::instantiate("VideoStreamTransitionRule"));
	REQUIRE(rule.is_valid());
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	rule->set("from_path", NEWS);
	rule->set("to_path", SPORT);
	rule->set("transition", transition);
	const Ref<VideoStream> news = make_film(NEWS);
	const Ref<VideoStream> sport = make_film(SPORT);

	list->call("add_rule", rule);
	CHECK(Array(list->get("rules")).size() == 1);
	CHECK(Ref<VideoStreamTransitionRule>(list->call("find_rule", news, sport)) == rule);
	list->call("remove_rule", 0);
	CHECK(Array(list->get("rules")).is_empty());
	list->set("default_transition", transition);
	CHECK(list->get_default_transition() == transition);
}

TEST_CASE("[VideoStreamTransitions] REQ-29 The closest rule counts, wherever it stands") {
	const Ref<VideoStream> news = make_film(NEWS);
	const Ref<VideoStream> sport = make_film(SPORT);
	const Ref<VideoStream> story = make_film(STORY);
	const Ref<VideoStreamTransitionRule> only_new = make_rule("", SPORT);
	const Ref<VideoStreamTransitionRule> only_old = make_rule(NEWS, "");
	const Ref<VideoStreamTransitionRule> both = make_rule(NEWS, SPORT);

	for (const bool closest_first : { false, true }) {
		CAPTURE(closest_first);
		Ref<VideoStreamTransitions> list;
		list.instantiate();
		list->add_rule(closest_first ? both : only_new);
		list->add_rule(only_old);
		list->add_rule(closest_first ? only_new : both);
		CHECK(list->find_rule(news, sport) == both);
		CHECK(list->find_rule(news, story) == only_old);
		CHECK(list->find_rule(story, sport) == only_new);
		CHECK(list->find_rule(sport, news).is_null());

		// Without the rule for both films, the old one wins over the new one.
		list->remove_rule(closest_first ? 0 : 2);
		CHECK(list->find_rule(news, sport) == only_old);
	}
}

TEST_CASE("[VideoStreamTransitions] REQ-29 If two rules fit equally, the upper one counts") {
	const Ref<VideoStream> news = make_film(NEWS);
	const Ref<VideoStream> sport = make_film(SPORT);
	const String sides[3][2] = { { NEWS, SPORT }, { NEWS, "" }, { "", SPORT } };
	for (const String(&side)[2] : sides) {
		CAPTURE(side[0]);
		CAPTURE(side[1]);
		Ref<VideoStreamTransitions> list;
		list.instantiate();
		const Ref<VideoStreamTransitionRule> upper = make_rule(side[0], side[1]);
		const Ref<VideoStreamTransitionRule> lower = make_rule(side[0], side[1]);
		list->add_rule(upper);
		list->add_rule(lower);
		CHECK(list->find_rule(news, sport) == upper);
		list->remove_rule(0);
		CHECK(list->find_rule(news, sport) == lower);
	}
}

TEST_CASE("[VideoStreamTransitions] REQ-30 An empty side fits any film, rules that say nothing are skipped") {
	const Ref<VideoStream> news = make_film(NEWS);
	const Ref<VideoStream> sport = make_film(SPORT);
	const Ref<VideoStream> without_file = make_film();
	const Ref<VideoStreamTransitionRule> to_sport = make_rule("", SPORT);
	const Ref<VideoStreamTransitionRule> from_news = make_rule(NEWS, "");
	TypedArray<VideoStreamTransitionRule> rules;
	rules.push_back(Ref<VideoStreamTransitionRule>());
	rules.push_back(make_rule("", ""));
	rules.push_back(make_rule(NEWS, SPORT, false));
	rules.push_back(make_rule(NEWS, NEWS)); // From a film to itself.
	Ref<VideoStreamTransitions> list;
	list.instantiate();
	list->set_rules(rules);
	REQUIRE(list->get_rules().size() == 4);

	int errors = 0;
	{
		ErrorText error;
		CHECK(list->find_rule(news, sport).is_null());
		CHECK(list->find_rule(news, news).is_null());
		CHECK(list->find_rule(without_file, without_file).is_null());

		list->add_rule(to_sport);
		list->add_rule(from_news);
		CHECK(list->find_rule(without_file, sport) == to_sport);
		CHECK(list->find_rule(Ref<VideoStream>(), sport) == to_sport);
		CHECK(list->find_rule(news, without_file) == from_news);
		CHECK(list->find_rule(news, Ref<VideoStream>()) == from_news);
		CHECK(list->find_rule(Ref<VideoStream>(), Ref<VideoStream>()).is_null());
		errors = error.count;
	}
	CHECK(errors == 0);
}

TEST_CASE("[VideoStreamTransitions] REQ-31 A film that was moved is still found by its uid") {
	ResourceUID *uids = ResourceUID::get_singleton();
	const ResourceUID::ID id = uids->create_id();
	uids->add_id(id, NEWS);
	const Ref<VideoStream> film = make_film(NEWS);
	const Ref<VideoStreamTransitionRule> by_uid = make_rule(uids->id_to_text(id), "");
	const Ref<VideoStreamTransitionRule> by_path = make_rule("", NEWS);
	Ref<VideoStreamTransitions> list;
	list.instantiate();
	list->add_rule(by_uid);
	list->add_rule(by_path);
	CHECK(list->find_rule(film, Ref<VideoStream>()) == by_uid);
	CHECK(list->find_rule(Ref<VideoStream>(), film) == by_path);

	const String moved = "res://video_stream_transitions/moved/news.webm";
	uids->set_id(id, moved);
	film->set_path(moved);
	CHECK(list->find_rule(film, Ref<VideoStream>()) == by_uid);
	CHECK(list->find_rule(Ref<VideoStream>(), film).is_null()); // A path does not move along.
	uids->remove_id(id);
}

TEST_CASE("[VideoStreamTransitions] REQ-31 For a film made in a script, its file counts") {
	const Ref<VideoStreamTransitionRule> rule = make_rule(NEWS, SPORT);
	Ref<VideoStreamTransitions> list;
	list.instantiate();
	list->add_rule(rule);
	CHECK(list->find_rule(make_film("", NEWS), make_film("", SPORT)) == rule);
	CHECK(list->find_rule(make_film("", SPORT), make_film("", NEWS)).is_null());
	// A film that was loaded counts with its own file.
	CHECK(list->find_rule(make_film(STORY, NEWS), make_film("", SPORT)).is_null());
}

TEST_CASE("[VideoStreamTransitions] REQ-31 Missing films are kept, a list opens no film") {
	const String unknown = ResourceUID::get_singleton()->id_to_text(ResourceUID::get_singleton()->create_id());
	Ref<VideoStreamTransitions> list;
	list.instantiate();
	list->add_rule(make_rule(NEWS, SPORT));
	list->add_rule(make_rule(unknown, "uid://<invalid>"));
	list->set_default_transition(make_rule(NEWS, "")->get_transition());
	const String path = TestUtils::get_temp_path("video_stream_transitions.tres");
	REQUIRE(ResourceSaver::save(list, path) == OK);
	CHECK(FileAccess::get_file_as_string(path).contains("rules = Array[VideoStreamTransitionRule]("));

	Ref<VideoStreamTransitions> loaded;
	Ref<VideoStreamTransitionRule> found;
	bool found_unknown = true;
	int errors = 0;
	{
		// Neither film exists, so a try to open one gives an error.
		ErrorText error;
		loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
		if (loaded.is_valid()) {
			found = loaded->find_rule(make_film(NEWS), make_film(SPORT));
			found_unknown = loaded->find_rule(make_film(), make_film()).is_valid();
		}
		errors = error.count;
	}
	CHECK(errors == 0);
	REQUIRE(loaded.is_valid());
	REQUIRE(loaded->get_rules().size() == 2);
	CHECK(loaded->get_default_transition().is_valid());
	REQUIRE(found.is_valid());
	CHECK(found->get_from_path() == NEWS);
	CHECK(found->get_to_path() == SPORT);
	CHECK_FALSE(found_unknown);
	CHECK(Ref<VideoStreamTransitionRule>(loaded->get_rules()[1])->get_from_path() == unknown);
	List<String> dependencies;
	ResourceLoader::get_dependencies(path, &dependencies);
	CHECK(dependencies.is_empty());
}

TEST_CASE("[VideoStreamTransitions] REQ-9 Many rules share one transition file") {
	Ref<VideoStreamTransition> transition;
	transition.instantiate();
	transition->set_duration(0.5f);
	const String transition_path = TestUtils::get_temp_path("video_stream_transitions_shared.tres");
	REQUIRE(ResourceSaver::save(transition, transition_path) == OK);
	const Ref<VideoStreamTransition> shared = ResourceLoader::load(transition_path);
	REQUIRE(shared.is_valid());
	Ref<VideoStreamTransitions> list;
	list.instantiate();
	for (const char *film : { NEWS, SPORT, STORY }) {
		const Ref<VideoStreamTransitionRule> rule = make_rule("", film, false);
		rule->set_transition(shared);
		list->add_rule(rule);
	}
	const String path = TestUtils::get_temp_path("video_stream_transitions_sharing.tres");
	REQUIRE(ResourceSaver::save(list, path) == OK);
	const Ref<VideoStreamTransitions> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	REQUIRE(loaded->get_rules().size() == 3);
	for (int i = 0; i < 3; i++) {
		const Ref<VideoStreamTransitionRule> rule = loaded->get_rules()[i];
		REQUIRE(rule->get_transition().is_valid());
		CHECK(rule->get_transition()->get_duration() == 0.5f);
		CHECK(rule->get_transition()->get_path() == transition_path);
	}
}

TEST_CASE("[VideoStreamTransitions] The project setting is empty at first and chooses a file") {
	bool found = false;
	List<PropertyInfo> settings;
	ProjectSettings::get_singleton()->get_property_list(&settings);
	for (const PropertyInfo &setting : settings) {
		if (setting.name == "video/transitions/default_list") {
			found = true;
			CHECK(setting.type == Variant::STRING);
			CHECK(setting.hint == PROPERTY_HINT_FILE);
			CHECK(setting.hint_string == "*.tres,*.res");
		}
	}
	CHECK(found);
	CHECK(ProjectSettings::get_singleton()->property_get_revert("video/transitions/default_list") == Variant(""));
}

} // namespace TestVideoStreamTransitions
