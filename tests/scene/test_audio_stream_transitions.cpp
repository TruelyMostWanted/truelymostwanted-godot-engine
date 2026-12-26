/**************************************************************************/
/*  test_audio_stream_transitions.cpp                                     */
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

TEST_FORCE_LINK(test_audio_stream_transitions)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_uid.h"
#include "core/object/class_db.h"
#include "scene/resources/audio/audio_stream_generator.h"
#include "scene/resources/audio/audio_stream_transitions.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "editor/inspector/audio_stream_transition_editor_plugin.h"
#include "scene/gui/label.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/style_box.h"
#include "scene/resources/theme.h"
#endif // TOOLS_ENABLED

namespace TestAudioStreamTransitions {

// Counts the errors and warnings while it lives and keeps the text of the last one. The
// console stays quiet. An error without a message has an empty text: only the count sees it.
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

// Paths of streams that only exist in these tests.
static const char *CALM = "res://audio_stream_transitions/calm.ogg";
static const char *FIGHT = "res://audio_stream_transitions/fight.ogg";
static const char *BOSS = "res://audio_stream_transitions/boss.ogg";

static Ref<AudioStream> make_stream(const String &p_path = String()) {
	Ref<AudioStreamGenerator> stream;
	stream.instantiate();
	if (!p_path.is_empty()) {
		stream->set_path(p_path);
	}
	return stream;
}

static Ref<AudioStreamTransitionRule> make_rule(const String &p_from, const String &p_to, bool p_with_transition = true) {
	Ref<AudioStreamTransitionRule> rule;
	rule.instantiate();
	rule->set_from_path(p_from);
	rule->set_to_path(p_to);
	if (p_with_transition) {
		Ref<AudioStreamTransition> transition;
		transition.instantiate();
		rule->set_transition(transition);
	}
	return rule;
}

TEST_CASE("[AudioStreamTransitions] A new list is empty and finds nothing") {
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	CHECK(list->get_rules().is_empty());
	CHECK(list->get_default_transition().is_null());
	CHECK(list->find_rule(make_stream(CALM), make_stream(FIGHT)).is_null());
}

TEST_CASE("[AudioStreamTransitions] add_rule() adds at the end, remove_rule() removes one") {
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	const Ref<AudioStreamTransitionRule> first = make_rule(CALM, "");
	const Ref<AudioStreamTransitionRule> second = make_rule(FIGHT, "");
	const Ref<AudioStreamTransitionRule> third = make_rule(BOSS, "");
	list->add_rule(first);
	list->add_rule(second);
	list->add_rule(third);
	TypedArray<AudioStreamTransitionRule> rules = list->get_rules();
	REQUIRE(rules.size() == 3);
	CHECK(Ref<AudioStreamTransitionRule>(rules[0]) == first);
	CHECK(Ref<AudioStreamTransitionRule>(rules[1]) == second);
	CHECK(Ref<AudioStreamTransitionRule>(rules[2]) == third);

	list->remove_rule(1);
	rules = list->get_rules();
	REQUIRE(rules.size() == 2);
	CHECK(Ref<AudioStreamTransitionRule>(rules[0]) == first);
	CHECK(Ref<AudioStreamTransitionRule>(rules[1]) == third);
}

TEST_CASE("[AudioStreamTransitions] rules is a copy in both directions") {
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	TypedArray<AudioStreamTransitionRule> given;
	given.push_back(make_rule(CALM, FIGHT));
	list->set_rules(given);
	given.clear();
	CHECK(list->get_rules().size() == 1);

	TypedArray<AudioStreamTransitionRule> taken = list->get_rules();
	taken.push_back(make_rule(FIGHT, CALM));
	CHECK(list->get_rules().size() == 1);
}

TEST_CASE("[AudioStreamTransitions] Methods and properties work by name, as in a script") {
	Object *created = ClassDB::instantiate("AudioStreamTransitions");
	Ref<AudioStreamTransitions> list = Object::cast_to<AudioStreamTransitions>(created);
	REQUIRE(list.is_valid());
	const Ref<AudioStreamTransitionRule> rule = make_rule(CALM, FIGHT);
	const Ref<AudioStream> calm = make_stream(CALM);
	const Ref<AudioStream> fight = make_stream(FIGHT);

	list->call("add_rule", rule);
	CHECK(Array(list->get("rules")).size() == 1);
	CHECK(Ref<AudioStreamTransitionRule>(list->call("find_rule", calm, fight)) == rule);
	list->call("remove_rule", 0);
	CHECK(Array(list->get("rules")).is_empty());
	list->set("default_transition", rule->get_transition());
	CHECK(list->get_default_transition() == rule->get_transition());
	CHECK_FALSE(list->has_method("find_closest_rule"));
}

TEST_CASE("[AudioStreamTransitions] Wrong values give an error and change nothing") {
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	const Ref<AudioStreamTransitionRule> rule = make_rule(CALM, FIGHT);
	list->add_rule(rule);

	SIGNAL_WATCH(*list, "changed");
	{
		ErrorText error;
		list->add_rule(Ref<AudioStreamTransitionRule>());
		CHECK(error.take() == "The rule is null. Nothing changed.");
		list->remove_rule(1);
		CHECK(error.take() == "There is no rule at index 1. Nothing changed.");
		list->remove_rule(-1);
		CHECK(error.take() == "There is no rule at index -1. Nothing changed.");
	}
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(*list, "changed");
	const TypedArray<AudioStreamTransitionRule> rules = list->get_rules();
	REQUIRE(rules.size() == 1);
	CHECK(Ref<AudioStreamTransitionRule>(rules[0]) == rule);
}

TEST_CASE("[AudioStreamTransitions] Each change emits changed") {
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	const Ref<AudioStreamTransitionRule> rule = make_rule(CALM, FIGHT);
	TypedArray<AudioStreamTransitionRule> rules;
	rules.push_back(rule);
	Array emissions;
	emissions.push_back(Array());

	SIGNAL_WATCH(*list, "changed");
	list->set_rules(rules);
	SIGNAL_CHECK("changed", emissions);
	list->add_rule(rule);
	SIGNAL_CHECK("changed", emissions);
	list->remove_rule(0);
	SIGNAL_CHECK("changed", emissions);
	list->set_default_transition(rule->get_transition());
	SIGNAL_CHECK("changed", emissions);
	SIGNAL_UNWATCH(*list, "changed");
}

TEST_CASE("[AudioStreamTransitions] The closest rule counts, wherever it stands (REQ-29)") {
	const Ref<AudioStream> calm = make_stream(CALM);
	const Ref<AudioStream> fight = make_stream(FIGHT);
	const Ref<AudioStream> boss = make_stream(BOSS);
	const Ref<AudioStreamTransitionRule> only_new = make_rule("", FIGHT);
	const Ref<AudioStreamTransitionRule> only_old = make_rule(CALM, "");
	const Ref<AudioStreamTransitionRule> both = make_rule(CALM, FIGHT);

	// The rules stand once from the least close to the closest one, and once the other way.
	for (const bool closest_first : { false, true }) {
		CAPTURE(closest_first);
		Ref<AudioStreamTransitions> list;
		list.instantiate();
		list->add_rule(closest_first ? both : only_new);
		list->add_rule(only_old);
		list->add_rule(closest_first ? only_new : both);

		int closeness = -1;
		CHECK(list->find_closest_rule(calm, fight, closeness) == both);
		CHECK(closeness == 3);
		CHECK(list->find_closest_rule(calm, boss, closeness) == only_old);
		CHECK(closeness == 2);
		CHECK(list->find_closest_rule(boss, fight, closeness) == only_new);
		CHECK(closeness == 1);
		CHECK(list->find_closest_rule(fight, calm, closeness).is_null());
		CHECK(closeness == 0);

		CHECK(list->find_rule(calm, fight) == both);
		CHECK(list->find_rule(calm, boss) == only_old);
		CHECK(list->find_rule(boss, fight) == only_new);
		CHECK(list->find_rule(fight, calm).is_null());

		// Without the rule for both streams, the old one wins over the new one.
		list->remove_rule(closest_first ? 0 : 2);
		CHECK(list->find_rule(calm, fight) == only_old);
	}
}

TEST_CASE("[AudioStreamTransitions] If two rules fit equally, the upper one counts (REQ-29)") {
	const Ref<AudioStream> calm = make_stream(CALM);
	const Ref<AudioStream> fight = make_stream(FIGHT);
	const String sides[3][2] = { { CALM, FIGHT }, { CALM, "" }, { "", FIGHT } };
	for (const String(&side)[2] : sides) {
		CAPTURE(side[0]);
		CAPTURE(side[1]);
		Ref<AudioStreamTransitions> list;
		list.instantiate();
		const Ref<AudioStreamTransitionRule> upper = make_rule(side[0], side[1]);
		const Ref<AudioStreamTransitionRule> lower = make_rule(side[0], side[1]);
		list->add_rule(upper);
		list->add_rule(lower);
		CHECK(list->find_rule(calm, fight) == upper);
		list->remove_rule(0);
		CHECK(list->find_rule(calm, fight) == lower);
	}
}

TEST_CASE("[AudioStreamTransitions] An empty side fits any stream, also none and one without a file (REQ-30)") {
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	const Ref<AudioStreamTransitionRule> to_fight = make_rule("", FIGHT);
	const Ref<AudioStreamTransitionRule> from_calm = make_rule(CALM, "");
	list->add_rule(to_fight);
	list->add_rule(from_calm);
	const Ref<AudioStream> calm = make_stream(CALM);
	const Ref<AudioStream> fight = make_stream(FIGHT);
	const Ref<AudioStream> without_file = make_stream();

	CHECK(list->find_rule(make_stream(BOSS), fight) == to_fight);
	CHECK(list->find_rule(without_file, fight) == to_fight);
	CHECK(list->find_rule(Ref<AudioStream>(), fight) == to_fight);
	CHECK(list->find_rule(calm, without_file) == from_calm);
	CHECK(list->find_rule(calm, Ref<AudioStream>()) == from_calm);

	CHECK(list->find_rule(without_file, without_file).is_null());
	CHECK(list->find_rule(Ref<AudioStream>(), Ref<AudioStream>()).is_null());
}

TEST_CASE("[AudioStreamTransitions] A rule that is edited after add_rule() counts as it is now") {
	const Ref<AudioStream> calm = make_stream(CALM);
	const Ref<AudioStream> fight = make_stream(FIGHT);
	const Ref<AudioStream> boss = make_stream(BOSS);
	const Ref<AudioStreamTransitionRule> rule = make_rule(CALM, FIGHT);
	const Ref<AudioStreamTransition> transition = rule->get_transition();
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	list->add_rule(rule);
	CHECK(list->find_rule(calm, fight) == rule);

	rule->set_to_path(BOSS);
	CHECK(list->find_rule(calm, fight).is_null());
	CHECK(list->find_rule(calm, boss) == rule);

	rule->set_from_path("");
	int closeness = -1;
	CHECK(list->find_closest_rule(fight, boss, closeness) == rule);
	CHECK(closeness == 1);

	rule->set_transition(Ref<AudioStreamTransition>());
	CHECK(list->find_rule(fight, boss).is_null());
	rule->set_transition(transition);
	CHECK(list->find_rule(fight, boss) == rule);
}

TEST_CASE("[AudioStreamTransitions] Rules that say nothing are skipped (REQ-30)") {
	const Ref<AudioStream> calm = make_stream(CALM);
	const Ref<AudioStream> fight = make_stream(FIGHT);
	const Ref<AudioStreamTransitionRule> only_new = make_rule("", FIGHT);
	TypedArray<AudioStreamTransitionRule> rules;
	rules.push_back(Ref<AudioStreamTransitionRule>());
	rules.push_back(make_rule("", ""));
	rules.push_back(make_rule(CALM, FIGHT, false));

	Ref<AudioStreamTransitions> list;
	list.instantiate();
	Ref<AudioStreamTransition> general;
	general.instantiate();
	list->set_default_transition(general);
	list->set_rules(rules);
	REQUIRE(list->get_rules().size() == 3);
	CHECK(Ref<AudioStreamTransitionRule>(list->get_rules()[0]).is_null());

	int errors = 0;
	{
		ErrorText error;
		int closeness = -1;
		CHECK(list->find_closest_rule(calm, fight, closeness).is_null());
		CHECK(closeness == 0);
		list->add_rule(only_new);
		CHECK(list->find_rule(calm, fight) == only_new);
		errors = error.count;
	}
	CHECK(errors == 0);
}

TEST_CASE("[AudioStreamTransitions] A rule from a stream to itself is never used, the next closest one counts") {
	const Ref<AudioStream> calm = make_stream(CALM);
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	list->add_rule(make_rule(CALM, CALM));
	CHECK(list->find_rule(calm, calm).is_null());
	const Ref<AudioStreamTransitionRule> any_to_calm = make_rule("", CALM);
	list->add_rule(any_to_calm);
	CHECK(list->find_rule(calm, calm) == any_to_calm);
}

TEST_CASE("[AudioStreamTransitions] All pairs of tracks at once give the same rules as one pair (REQ-33)") {
	const Ref<AudioStream> calm = make_stream(CALM);
	const Ref<AudioStream> fight = make_stream(FIGHT);
	const Ref<AudioStream> boss = make_stream(BOSS);
	const Vector<Ref<AudioStream>> tracks = { calm, fight, boss, calm, make_stream(), Ref<AudioStream>() };
	const uint32_t count = tracks.size();

	Ref<AudioStreamTransitions> list;
	list.instantiate();
	list->add_rule(make_rule("", FIGHT));
	list->add_rule(make_rule(CALM, ""));
	list->add_rule(make_rule(CALM, "")); // Fits equally, so the upper one counts.
	list->add_rule(make_rule(CALM, FIGHT, false)); // Skipped.
	list->add_rule(make_rule(CALM, FIGHT));
	list->add_rule(make_rule(CALM, CALM)); // Never used.
	list->add_rule(make_rule("", "")); // Skipped.
	list->add_rule(make_rule("uid://bq2c4calm0x1", BOSS)); // Nobody knows this file.

	LocalVector<const AudioStreamTransition *> found;
	found.resize_initialized(count * count);
	list->find_track_transitions(tracks, found);
	int different = 0;
	int filled = 0;
	for (uint32_t from = 0; from < count; from++) {
		for (uint32_t to = 0; to < count; to++) {
			const Ref<AudioStreamTransitionRule> rule = list->find_rule(tracks[from], tracks[to]);
			const AudioStreamTransition *expected = rule.is_valid() ? rule->get_transition().ptr() : nullptr;
			different += found[from * count + to] == expected ? 0 : 1;
			filled += expected ? 1 : 0;
		}
	}
	CHECK(different == 0);
	CHECK(filled > 10);

	// A pair that has a transition already keeps it.
	const Ref<AudioStreamTransitionRule> other = make_rule("", BOSS);
	Ref<AudioStreamTransitions> second;
	second.instantiate();
	second->add_rule(other);
	const AudioStreamTransition *calm_to_boss = found[2];
	REQUIRE(calm_to_boss != nullptr);
	CHECK(found[1 * count + 2] == nullptr);
	second->find_track_transitions(tracks, found);
	CHECK(found[2] == calm_to_boss);
	CHECK(found[1 * count + 2] == other->get_transition().ptr());
}

TEST_CASE("[AudioStreamTransitions] A stream that was moved is still found by its uid (REQ-31)") {
	ResourceUID *uids = ResourceUID::get_singleton();
	const ResourceUID::ID id = uids->create_id();
	uids->add_id(id, CALM);
	const Ref<AudioStream> stream = make_stream(CALM);
	const Ref<AudioStreamTransitionRule> by_uid = make_rule(uids->id_to_text(id), "");
	const Ref<AudioStreamTransitionRule> by_path = make_rule("", CALM);
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	list->add_rule(by_uid);
	list->add_rule(by_path);
	CHECK(list->find_rule(stream, Ref<AudioStream>()) == by_uid);
	CHECK(list->find_rule(Ref<AudioStream>(), stream) == by_path);

	const String moved = "res://audio_stream_transitions/moved/calm.ogg";
	uids->set_id(id, moved);
	stream->set_path(moved);
	CHECK(list->find_rule(stream, Ref<AudioStream>()) == by_uid);
	// A path does not move along.
	CHECK(list->find_rule(Ref<AudioStream>(), stream).is_null());

	uids->remove_id(id);
}

TEST_CASE("[AudioStreamTransitions] An unknown uid fits nothing and prints nothing (REQ-31)") {
	ResourceUID *uids = ResourceUID::get_singleton();
	const String unknown = uids->id_to_text(uids->create_id());
	const Ref<AudioStream> calm = make_stream(CALM);
	const Ref<AudioStream> without_file = make_stream();
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	list->add_rule(make_rule(unknown, ""));
	list->add_rule(make_rule("", unknown));
	list->add_rule(make_rule("uid://<invalid>", ""));

	int errors = 0;
	{
		ErrorText error;
		CHECK(list->find_rule(calm, calm).is_null());
		CHECK(list->find_rule(without_file, without_file).is_null());
		CHECK(list->find_rule(Ref<AudioStream>(), Ref<AudioStream>()).is_null());
		errors = error.count;
	}
	CHECK(errors == 0);
}

TEST_CASE("[AudioStreamTransitions] A list with 200 songs loads no stream (REQ-31)") {
	const int song_count = 200;
	const Ref<AudioStream> song = make_stream();
	Vector<String> songs;
	for (int i = 0; i < song_count; i++) {
		songs.push_back(TestUtils::get_temp_path(vformat("audio_stream_transitions_song_%d.tres", i)));
		REQUIRE(ResourceSaver::save(song, songs[i]) == OK);
	}
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	for (int i = 0; i < song_count; i += 2) {
		list->add_rule(make_rule(songs[i], songs[i + 1]));
	}
	const String path = TestUtils::get_temp_path("audio_stream_transitions_200.tres");
	REQUIRE(ResourceSaver::save(list, path) == OK);

	// This test loads the last two songs. Then no song has a file any more, so each try to load
	// another one gives an error, also if the song would be freed again at once.
	const Ref<AudioStream> from = ResourceLoader::load(songs[song_count - 2]);
	const Ref<AudioStream> to = ResourceLoader::load(songs[song_count - 1]);
	REQUIRE(from.is_valid());
	REQUIRE(to.is_valid());
	for (const String &song_path : songs) {
		REQUIRE(DirAccess::remove_absolute(song_path) == OK);
	}

	Ref<AudioStreamTransitions> loaded;
	Ref<AudioStreamTransitionRule> found;
	int errors = 0;
	{
		ErrorText error;
		loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
		if (loaded.is_valid()) {
			found = loaded->find_rule(from, to);
		}
		errors = error.count;
	}
	CHECK(errors == 0);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_rules().size() == song_count / 2);
	REQUIRE(found.is_valid());
	CHECK(found->get_from_path() == songs[song_count - 2]);
	CHECK(found->get_to_path() == songs[song_count - 1]);

	int loaded_songs = 0;
	for (const String &song_path : songs) {
		loaded_songs += ResourceCache::has(song_path) ? 1 : 0;
	}
	CHECK(loaded_songs == 2);
	List<String> dependencies;
	ResourceLoader::get_dependencies(path, &dependencies);
	CHECK(dependencies.is_empty());

	// The counter does see a try to load a song.
	{
		ErrorText error;
		CHECK(ResourceLoader::load(songs[0]).is_null());
		errors = error.count;
	}
	CHECK(errors > 0);

	DirAccess::remove_absolute(path);
}

TEST_CASE("[AudioStreamTransitions] The list is saved with its rules in order (REQ-26)") {
	Ref<AudioStreamTransition> general;
	general.instantiate();
	general->set_mode(AudioStreamTransition::MODE_FADE_OUT_IN);
	Ref<AudioStreamTransitions> list;
	list.instantiate();
	list->add_rule(make_rule(CALM, FIGHT));
	list->add_rule(make_rule("", BOSS));
	list->set_default_transition(general);

	const String path = TestUtils::get_temp_path("audio_stream_transitions.tres");
	REQUIRE(ResourceSaver::save(list, path) == OK);
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.begins_with("[gd_resource type=\"AudioStreamTransitions\""));
	CHECK(text.contains("rules = Array[AudioStreamTransitionRule]([SubResource("));

	Ref<AudioStreamTransitions> loaded = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	const TypedArray<AudioStreamTransitionRule> rules = loaded->get_rules();
	REQUIRE(rules.size() == 2);
	const Ref<AudioStreamTransitionRule> first = rules[0];
	const Ref<AudioStreamTransitionRule> second = rules[1];
	CHECK(first->get_from_path() == CALM);
	CHECK(first->get_to_path() == FIGHT);
	CHECK(second->get_from_path() == "");
	CHECK(second->get_to_path() == BOSS);
	REQUIRE(loaded->get_default_transition().is_valid());
	CHECK(loaded->get_default_transition()->get_mode() == AudioStreamTransition::MODE_FADE_OUT_IN);
}

#ifdef TOOLS_ENABLED
// Files that exist: only then a rule has no missing stream.
struct SongFiles {
	String calm = TestUtils::get_temp_path("audio_stream_transitions_calm.ogg");
	String fight = TestUtils::get_temp_path("audio_stream_transitions_fight.ogg");
	const String missing = TestUtils::get_temp_path("audio_stream_transitions_missing.ogg");

	SongFiles() {
		for (const String &path : { calm, fight }) {
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_8(0);
		}
	}

	~SongFiles() {
		DirAccess::remove_absolute(calm);
		DirAccess::remove_absolute(fight);
	}
};

static Vector<String> get_warnings(const Vector<Ref<AudioStreamTransitionRule>> &p_rules) {
	TypedArray<AudioStreamTransitionRule> rules;
	for (const Ref<AudioStreamTransitionRule> &rule : p_rules) {
		rules.push_back(rule);
	}
	return EditorPropertyAudioStreamTransitionRules::get_warnings(rules);
}

TEST_CASE("[AudioStreamTransitions] Inspector: a rule that is used has no yellow line (REQ-39)") {
	const SongFiles songs;
	const Vector<String> warnings = get_warnings({ make_rule(songs.calm, songs.fight), make_rule(songs.fight, ""), make_rule("", songs.fight), make_rule(songs.fight, songs.calm) });
	CHECK(warnings == Vector<String>({ "", "", "", "" }));
	CHECK(get_warnings({}).is_empty());
}

TEST_CASE("[AudioStreamTransitions] Inspector: yellow line for a missing file (REQ-39)") {
	const SongFiles songs;
	const String text = "The file is missing: " + songs.missing;
	CHECK(get_warnings({ make_rule(songs.missing, songs.fight) })[0] == text);
	CHECK(get_warnings({ make_rule("", songs.missing) })[0] == text);

	// By uid://, the line names the file. An unknown uid has only itself.
	ResourceUID *uids = ResourceUID::get_singleton();
	const ResourceUID::ID id = uids->create_id();
	const String uid = uids->id_to_text(id);
	CHECK(get_warnings({ make_rule(uid, songs.fight) })[0] == "The file is missing: " + uid);
	uids->add_id(id, songs.missing);
	CHECK(get_warnings({ make_rule(uid, songs.fight) })[0] == text);
	uids->set_id(id, songs.calm);
	CHECK(get_warnings({ make_rule(uid, songs.fight) })[0] == "");
	uids->remove_id(id);
}

TEST_CASE("[AudioStreamTransitions] Inspector: yellow line for two empty sides (REQ-39)") {
	const String text = "Choose a stream, or use Default Transition.";
	CHECK(get_warnings({ make_rule("", "") })[0] == text);
	CHECK(get_warnings({ Ref<AudioStreamTransitionRule>() })[0] == text);
}

TEST_CASE("[AudioStreamTransitions] Inspector: yellow line for the same stream on both sides (REQ-39)") {
	const SongFiles songs;
	const String text = "Never used. The same stream goes on.";
	CHECK(get_warnings({ make_rule(songs.calm, songs.calm) })[0] == text);

	ResourceUID *uids = ResourceUID::get_singleton();
	const ResourceUID::ID id = uids->create_id();
	uids->add_id(id, songs.calm);
	CHECK(get_warnings({ make_rule(uids->id_to_text(id), songs.calm) })[0] == text);
	uids->remove_id(id);
}

TEST_CASE("[AudioStreamTransitions] Inspector: yellow line for a rule without a transition (REQ-39)") {
	const SongFiles songs;
	CHECK(get_warnings({ make_rule(songs.calm, songs.fight, false) })[0] == "No transition. This rule is skipped.");
}

TEST_CASE("[AudioStreamTransitions] Inspector: yellow line for the same streams as an upper rule (REQ-39)") {
	const SongFiles songs;
	const Vector<String> warnings = get_warnings({
			make_rule(songs.calm, songs.fight, false), // Not used itself, so it takes nothing away from the others.
			make_rule("", songs.fight),
			make_rule(songs.calm, songs.fight),
			make_rule(songs.calm, songs.fight),
			make_rule("", songs.fight),
			make_rule(songs.calm, songs.fight),
	});
	CHECK(warnings[1] == "");
	CHECK(warnings[2] == "");
	CHECK(warnings[3] == "Never used. Rule 3 has the same streams.");
	CHECK(warnings[4] == "Never used. Rule 2 has the same streams.");
	CHECK(warnings[5] == "Never used. Rule 3 has the same streams.");
}

TEST_CASE("[AudioStreamTransitions] Inspector: of several mistakes in one rule the first one counts (REQ-39)") {
	const SongFiles songs;
	CHECK(get_warnings({ make_rule(songs.missing, songs.missing, false) })[0] == "The file is missing: " + songs.missing);
	CHECK(get_warnings({ make_rule("", "", false) })[0] == "Choose a stream, or use Default Transition.");
	CHECK(get_warnings({ make_rule(songs.calm, songs.calm, false) })[0] == "Never used. The same stream goes on.");
	CHECK(get_warnings({ make_rule(songs.calm, songs.fight), make_rule(songs.calm, songs.fight, false) })[1] == "No transition. This rule is skipped.");
}

TEST_CASE("[SceneTree][AudioStreamTransitions] Inspector: the warning sign stands in the middle of the first line (REQ-39)") {
	const String message = "No transition. This rule is skipped.";
	for (const int scale : { 1, 2 }) {
		CAPTURE(scale);
		// Sizes and margins as in the editor, at 100 % and 200 %.
		Ref<Theme> theme;
		theme.instantiate();
		theme->set_icon("NodeWarning", "EditorIcons", ImageTexture::create_from_image(Image::create_empty(16 * scale, 16 * scale, false, Image::FORMAT_RGBA8)));
		Ref<StyleBoxEmpty> margins;
		margins.instantiate();
		margins->set_content_margin_individual(8 * scale, 4 * scale, 8 * scale, 4 * scale);
		theme->set_stylebox("normal", "Label", margins);
		theme->set_font_size("font_size", "Label", 14 * scale);

		AudioStreamTransitionWarning *warning = memnew(AudioStreamTransitionWarning(message));
		warning->set_theme(theme);
		SceneTree::get_singleton()->get_root()->add_child(warning);
		const TextureRect *icon = Object::cast_to<TextureRect>(warning->get_child(0));
		const Label *text = Object::cast_to<Label>(warning->get_child(1));
		REQUIRE(icon);
		REQUIRE(text);
		const float text_width = text->get_theme_font("font")->get_string_size(message, HORIZONTAL_ALIGNMENT_LEFT, -1, 14 * scale).x;

		for (const int line_count : { 1, 2, 1 }) { // The inspector gets narrower and wider again.
			CAPTURE(line_count);
			warning->set_size(Size2((line_count == 1 ? 1.2f : 0.7f) * text_width + 40 * scale, 0));
			SceneTree::get_singleton()->process(0);
			SceneTree::get_singleton()->process(0); // The height of the text follows its width.
			REQUIRE(text->get_line_count() == line_count);

			const Rect2 first_letter = text->get_character_bounds(0);
			REQUIRE(first_letter.has_area());
			const float text_middle = text->get_position().y + first_letter.get_center().y;
			const float icon_middle = icon->get_position().y + icon->get_size().y * 0.5f;
			CHECK(Math::abs(icon_middle - text_middle) <= 1.0f); // Whole pixels.
		}
		memdelete(warning);
	}
}

static Array get_shown_state(const Vector<Ref<AudioStreamTransitionRule>> &p_rules, bool p_read_only = false) {
	TypedArray<AudioStreamTransitionRule> rules;
	for (const Ref<AudioStreamTransitionRule> &rule : p_rules) {
		rules.push_back(rule);
	}
	return EditorPropertyAudioStreamTransitionRules::get_shown_state(rules, get_warnings(p_rules), p_read_only);
}

// The editor of the rules needs a running editor. This tests how it decides; the playtest `pt_952_quick` clicks.
TEST_CASE("[AudioStreamTransitions] Inspector: the rows stay while they show the same (REQ-38)") {
	const SongFiles songs;
	const Ref<AudioStreamTransitionRule> first = make_rule(songs.calm, songs.fight);
	const Ref<AudioStreamTransitionRule> second = make_rule("", songs.fight);
	const Array before = get_shown_state({ first, second });
	CHECK(get_shown_state({ first, second }) == before); // The inspector asks again after each click.
	CHECK_FALSE(get_shown_state({}).is_empty()); // Empty means that no rows were built yet.

	CHECK(get_shown_state({ second, first }) != before);
	CHECK(get_shown_state({ first }) != before);
	CHECK(get_shown_state({ first, second }, true) != before);
	CHECK(get_shown_state({ first, second, Ref<AudioStreamTransitionRule>() }) != before);
}

TEST_CASE("[AudioStreamTransitions] Inspector: a change from outside builds new rows, an undo too (REQ-38)") {
	const SongFiles songs;
	const Ref<AudioStreamTransitionRule> rule = make_rule(songs.calm, songs.fight);
	const Array before = get_shown_state({ rule });

	rule->set_to_path("");
	CHECK(get_shown_state({ rule }) != before);
	rule->set_to_path(songs.fight);
	CHECK(get_shown_state({ rule }) == before);

	const Ref<AudioStreamTransition> transition = rule->get_transition();
	Ref<AudioStreamTransition> other;
	other.instantiate();
	rule->set_transition(other);
	CHECK(get_shown_state({ rule }) != before);
	rule->set_transition(transition);
	CHECK(get_shown_state({ rule }) == before);
	transition->set_name("Gentle");
	CHECK(get_shown_state({ rule }) != before);
}

TEST_CASE("[AudioStreamTransitions] Inspector: a deleted or moved file builds new rows (REQ-38)") {
	const SongFiles songs;
	ResourceUID *uids = ResourceUID::get_singleton();
	const ResourceUID::ID id = uids->create_id();
	uids->add_id(id, songs.calm);
	const Ref<AudioStreamTransitionRule> rule = make_rule(uids->id_to_text(id), songs.missing);
	const Array before = get_shown_state({ rule });
	uids->set_id(id, songs.fight); // Moved: the rule and its yellow line stay, the shown name is new.
	CHECK(get_shown_state({ rule }) != before);
	uids->set_id(id, songs.calm);
	CHECK(get_shown_state({ rule }) == before);
	DirAccess::remove_absolute(songs.calm);
	CHECK(get_shown_state({ rule }) != before);
	uids->remove_id(id);
}

TEST_CASE("[AudioStreamTransitions] Inspector: Default Transition stands above Rules (REQ-38)") {
	List<PropertyInfo> properties;
	ClassDB::get_property_list(AudioStreamTransitions::get_class_static(), &properties, true);
	Vector<String> names;
	for (const PropertyInfo &property : properties) {
		names.push_back(property.name);
	}
	REQUIRE(names.has("rules"));
	REQUIRE(names.has("default_transition"));
	CHECK(names.find("default_transition") < names.find("rules"));
}

TEST_CASE("[AudioStreamTransitions] Inspector: times without a needless zero (REQ-18)") {
	CHECK(AudioStreamTransitionPreview::get_time_text(0.0f) == "0 s");
	CHECK(AudioStreamTransitionPreview::get_time_text(2.0f) == "2 s");
	CHECK(AudioStreamTransitionPreview::get_time_text(10.0f) == "10 s");
	CHECK(AudioStreamTransitionPreview::get_time_text(1.5f) == "1.5 s");
	CHECK(AudioStreamTransitionPreview::get_time_text(0.05f) == "0.05 s");
}
#endif // TOOLS_ENABLED

} // namespace TestAudioStreamTransitions
