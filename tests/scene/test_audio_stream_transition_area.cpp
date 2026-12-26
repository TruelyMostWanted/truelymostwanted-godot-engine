/**************************************************************************/
/*  test_audio_stream_transition_area.cpp                                 */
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

TEST_FORCE_LINK(test_audio_stream_transition_area)

#if !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)

#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/packed_scene.h"
#include "tests/test_utils.h"

#ifndef PHYSICS_2D_DISABLED
#include "servers/physics_2d/physics_server_2d.h"
#include "servers/physics_2d/physics_server_2d_dummy.h"
#endif // PHYSICS_2D_DISABLED

#ifndef PHYSICS_3D_DISABLED
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/physics_3d/physics_server_3d_dummy.h"
#endif // PHYSICS_3D_DISABLED

namespace TestAudioStreamTransitionArea {

enum Action {
	CHANGE_STREAM,
	FADE_OUT,
	RUN_COMMAND,
};

// Keeps the texts of all errors while it lives. The console stays quiet.
struct ErrorRecorder {
	ErrorHandlerList handler;
	Vector<String> texts;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorRecorder *>(p_self)->texts.push_back(String::utf8(p_message && p_message[0] ? p_message : p_error));
	}

	// True if one error came since the last call, and it holds this text.
	bool take(const String &p_part) {
		const bool same = texts.size() == 1 && texts[0].contains(p_part);
		if (!same) {
			MESSAGE("Printed: ", String(" | ").join(texts));
		}
		texts.clear();
		return same;
	}

	ErrorRecorder() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

// Ten silent seconds; the tests check what plays, not its sound.
static Ref<AudioStreamWAV> _make_song() {
	Ref<AudioStreamWAV> song;
	song.instantiate();
	song->set_format(AudioStreamWAV::FORMAT_8_BITS);
	song->set_mix_rate(8000);
	Vector<uint8_t> data;
	data.resize_initialized(10 * 8000);
	song->set_data(data);
	return song;
}

static Ref<AudioStreamTransition> _make_transition(float p_seconds) {
	Ref<AudioStreamTransition> transition;
	transition.instantiate();
	transition->set_curve(AudioMixerServer::FADE_CURVE_LINEAR);
	transition->set_fade_in_duration(p_seconds);
	transition->set_fade_out_duration(p_seconds);
	return transition;
}

static Ref<AudioCommand> _make_volume(float p_volume_db, float p_fade_time = -1.0f) {
	Ref<AudioCommand> command;
	command.instantiate();
	command->set_command(AudioCommand::COMMAND_SET_VOLUME);
	command->set_volume_db(p_volume_db);
	command->set_fade_time(p_fade_time);
	return command;
}

// The dimensions with a physics server: true is 2D.
static LocalVector<bool> _get_dimensions() {
	LocalVector<bool> dimensions;
#ifndef PHYSICS_3D_DISABLED
	if (!Object::cast_to<PhysicsServer3DDummy>(PhysicsServer3D::get_singleton())) {
		dimensions.push_back(false);
	}
#endif // PHYSICS_3D_DISABLED
#ifndef PHYSICS_2D_DISABLED
	if (!Object::cast_to<PhysicsServer2DDummy>(PhysicsServer2D::get_singleton())) {
		dimensions.push_back(true);
	}
#endif // PHYSICS_2D_DISABLED
	if (dimensions.is_empty()) {
		MESSAGE("Not tested: this build has no physics server.");
	}
	return dimensions;
}

// The scene "City" with three players.
struct Stage {
	bool is_2d = false;
	Ref<AudioStream> city = _make_song();
	Ref<AudioStream> rain_song = _make_song();
	Node *scene = memnew(Node);
	AudioStreamPlayer *music = nullptr;
	AudioStreamPlayer *rain = nullptr;
	AudioStreamPlayer *crowd = nullptr;

	explicit Stage(bool p_is_2d) :
			is_2d(p_is_2d) {
		scene->set_name("City");
		SceneTree::get_singleton()->get_root()->add_child(scene);
		music = add_player<AudioStreamPlayer>("Music");
		rain = add_player<AudioStreamPlayer>("Rain");
		rain->set_stream(rain_song);
		rain->play();
		crowd = add_player<AudioStreamPlayer>("Crowd");
	}

	~Stage() {
		memdelete(scene);
	}

	template <typename T>
	T *add_player(const String &p_name) const {
		T *player = memnew(T);
		player->set_name(p_name);
		scene->add_child(player);
		player->set_owner(scene);
		return player;
	}

	Node *add_empty_area(const String &p_name = "CityArea") const {
		Node *area = Object::cast_to<Node>(ClassDB::instantiate(is_2d ? "AudioStreamTransitionArea2D" : "AudioStreamTransitionArea3D"));
		area->set_name(p_name);
		scene->add_child(area);
		area->set_owner(scene);
		return area;
	}
};

static Ref<PackedScene> _save_and_load(Node *p_scene) {
	const String path = TestUtils::get_temp_path("transition_area_city.tscn");
	Ref<PackedScene> packed;
	packed.instantiate();
	REQUIRE(packed->pack(p_scene) == OK);
	REQUIRE(ResourceSaver::save(packed, path) == OK);
	const Ref<PackedScene> loaded = ResourceLoader::load(path, "PackedScene", ResourceFormatLoader::CACHE_MODE_IGNORE);
	DirAccess::remove_absolute(path);
	REQUIRE(loaded.is_valid());
	return loaded;
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] new_row_action_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_empty_area();
		area->set("enter_change_count", 1);
		area->set("exit_change_count", 2);
		CHECK_MESSAGE(int(area->get("enter_changes/0/action")) == CHANGE_STREAM, "A new row of On Enter changes the stream.");
		CHECK_MESSAGE(int(area->get("exit_changes/0/action")) == FADE_OUT, "A new row of On Exit fades out.");

		area->set("exit_changes/1/action", CHANGE_STREAM);
		Node *copy = _save_and_load(stage.scene)->instantiate();
		CHECK_MESSAGE(int(copy->get_node(NodePath("CityArea"))->get("exit_changes/0/action")) == FADE_OUT, "The first row of On Exit is saved.");
		CHECK_MESSAGE(int(copy->get_node(NodePath("CityArea"))->get("exit_changes/1/action")) == CHANGE_STREAM, "Change Stream in On Exit is saved.");
		memdelete(copy);

		ErrorRecorder errors;
		area->set("enter_change_count", -1);
		CHECK(errors.take("-1"));
		area->set("enter_changes/0/action", 3);
		CHECK(errors.take("3 is not an action"));
		CHECK_MESSAGE(int(area->get("enter_change_count")) == 1, "A negative number changes nothing.");
		CHECK_MESSAGE(int(area->get("enter_changes/0/action")) == CHANGE_STREAM, "An unknown action changes nothing.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] inspector_rows_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_empty_area();
		area->set("enter_change_count", 3);
		area->set("enter_changes/1/action", FADE_OUT);
		area->set("enter_changes/2/action", RUN_COMMAND);
		area->set("exit_change_count", 1);

		List<PropertyInfo> properties;
		area->get_property_list(&properties);
		PackedStringArray shown;
		for (const PropertyInfo &property : properties) {
			const bool is_ours = property.name.begins_with("enter_") || property.name.begins_with("exit_") || property.name == "required_bodies" || property.name == "Trigger";
			if (is_ours && (property.usage & (PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_GROUP))) {
				shown.push_back(property.name);
			}
			if (property.name == "enter_change_count" || property.name == "exit_change_count") {
				const PackedStringArray options = String(property.class_name).split(",");
				CHECK_MESSAGE(options[0] == (property.name == "enter_change_count" ? "On Enter" : "On Exit"), "The title of the list.");
				CHECK_MESSAGE(options.has("unfoldable"), "The list is always open.");
				CHECK_MESSAGE(options.has("add_button_text=Add Player"), "The button of the list.");
			}
		}
		const PackedStringArray expected = { "enter_change_count", "exit_change_count", "Trigger", "required_bodies",
			"enter_changes/0/player", "enter_changes/0/action", "enter_changes/0/stream", "enter_changes/0/transition",
			"enter_changes/1/player", "enter_changes/1/action", "enter_changes/1/transition",
			"enter_changes/2/player", "enter_changes/2/action", "enter_changes/2/command",
			"exit_changes/0/player", "exit_changes/0/action", "exit_changes/0/transition" };
		CHECK_MESSAGE(shown == expected, "Shown: ", String(" ").join(shown));

#ifdef TOOLS_ENABLED
		// How the Inspector moves a row.
		area->set("enter_changes/0/player", NodePath("../Music"));
		area->call("_swap_enter_changes", 0, 2);
		CHECK_MESSAGE(area->get("enter_changes/2/player") == Variant(NodePath("../Music")), "The row moved with its player.");
		CHECK_MESSAGE(int(area->get("enter_changes/0/action")) == RUN_COMMAND, "The other row took its place.");
#endif // TOOLS_ENABLED
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] scene_save_load_check") {
	const char *fields[] = { "player", "action", "stream", "transition", "command" };
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_empty_area();
		area->call("set_enter_change", NodePath("../Music"), stage.city, _make_transition(1.0));
		area->call("set_enter_fade_out", NodePath("../Rain"));
		area->call("set_enter_command", NodePath("../Crowd"), _make_volume(-6.0, 2.0));
		area->call("set_exit_change", NodePath("../Rain"), stage.rain_song, _make_transition(8.0));

		Node *level = memnew(Node);
		stage.scene->add_child(level);
		const Ref<PackedScene> saved = _save_and_load(stage.scene);
		for (int i = 0; i < 2; i++) {
			INFO("Copy ", i);
			Node *copy = saved->instantiate();
			level->add_child(copy);
			Node *copied = copy->get_node(NodePath("CityArea"));
			REQUIRE(int(copied->get("enter_change_count")) == 3);
			REQUIRE(int(copied->get("exit_change_count")) == 1);
			for (const char *row : { "enter_changes/0/", "enter_changes/1/", "enter_changes/2/", "exit_changes/0/" }) {
				for (const char *field : fields) {
					INFO("Field: ", row, field);
					const Variant expected = area->get(String(row) + field);
					bool is_saved = false;
					const Variant value = copied->get(String(row) + field, &is_saved);
					CHECK(is_saved);
					if (expected.get_type() == Variant::OBJECT) {
						CHECK((value.operator Object *() == nullptr) == (expected.operator Object *() == nullptr));
					} else {
						CHECK(value == expected);
					}
				}
			}
			CHECK(Ref<AudioStreamWAV>(copied->get("enter_changes/0/stream"))->get_length() == doctest::Approx(10.0));
			CHECK(Ref<AudioStreamTransition>(copied->get("enter_changes/0/transition"))->get_fade_in_duration() == doctest::Approx(1.0));
			CHECK(Ref<AudioStreamTransition>(copied->get("exit_changes/0/transition"))->get_fade_in_duration() == doctest::Approx(8.0));
			CHECK(Ref<AudioCommand>(copied->get("enter_changes/2/command"))->get_volume_db() == doctest::Approx(-6.0));
			CHECK_MESSAGE(copied->get_node(copied->get("enter_changes/0/player")) == copy->get_node(NodePath("Music")), "The path leads to the player of its own copy.");
		}
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] player_once_per_event_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_empty_area();
		area->call("set_enter_change", NodePath("../Music"), stage.rain_song);
		area->call("set_enter_fade_out", NodePath("../Rain"));
		area->call("set_enter_change", NodePath("../Music"), stage.city, _make_transition(1.0));
		CHECK_MESSAGE(int(area->get("enter_change_count")) == 2, "The music player has one row.");
		CHECK_MESSAGE(area->get("enter_changes/0/player") == Variant(NodePath("../Music")), "It keeps its row.");
		CHECK_MESSAGE(area->get("enter_changes/0/stream") == Variant(stage.city), "The new change counts.");

		area->call("remove_enter_change", NodePath("../Music"));
		CHECK_MESSAGE(int(area->get("enter_change_count")) == 1, "The row is removed.");
		CHECK_MESSAGE(area->get("enter_changes/0/player") == Variant(NodePath("../Rain")), "The row below it moved up.");
		ErrorRecorder errors;
		area->call("remove_enter_change", NodePath("../Music"));
		area->call("remove_exit_change", NodePath("../Music"));
		CHECK_MESSAGE(errors.texts.is_empty(), "Removing nothing is no error.");
		CHECK(int(area->get("enter_change_count")) == 1);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] set_by_script_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_empty_area();
		const Ref<AudioStreamTransition> in_1s = _make_transition(1.0);
		area->call("set_enter_change", NodePath("../Music"), stage.city, in_1s);
		area->call("set_exit_change", NodePath("../Rain"), stage.rain_song);
		CHECK_MESSAGE(area->call("get_enter_change_stream", NodePath("../Music")) == Variant(stage.city), "On Enter reads back its stream.");
		CHECK_MESSAGE(area->call("get_exit_change_stream", NodePath("../Rain")) == Variant(stage.rain_song), "On Exit reads back its stream.");
		CHECK(area->get("enter_changes/0/transition") == Variant(in_1s));
		CHECK_MESSAGE(int(area->get("exit_changes/0/action")) == CHANGE_STREAM, "The method decides the action, not the event.");

		ErrorRecorder errors;
		area->call("set_enter_change", NodePath(), stage.city);
		CHECK(errors.take("path of the player is empty"));
		area->call("set_enter_change", NodePath("../Music"), Ref<AudioStream>());
		CHECK(errors.take("stream is null"));
		area->call("set_exit_fade_out", NodePath());
		CHECK(errors.take("path of the player is empty"));
		CHECK_MESSAGE(area->call("get_enter_change_stream", NodePath("../Music")) == Variant(stage.city), "Invalid input changes nothing.");
		CHECK(int(area->get("enter_change_count")) == 1);
		CHECK(int(area->get("exit_change_count")) == 1);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] command_by_script_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_empty_area();
		const Ref<AudioCommand> louder = _make_volume(-6.0, 2.0);
		area->call("set_enter_change", NodePath("../Crowd"), stage.city, _make_transition(1.0));
		area->call("set_enter_command", NodePath("../Crowd"), louder);
		CHECK_MESSAGE(int(area->get("enter_change_count")) == 1, "The command replaces the change of its player.");
		CHECK(int(area->get("enter_changes/0/action")) == RUN_COMMAND);
		CHECK_MESSAGE(area->get("enter_changes/0/command") == Variant(louder), "The area keeps the command itself.");
		CHECK(area->get("enter_changes/0/stream").operator Object *() == nullptr);
		CHECK(area->get("enter_changes/0/transition").operator Object *() == nullptr);

		ErrorRecorder errors;
		area->call("set_enter_command", NodePath("../Crowd"), Ref<AudioCommand>());
		CHECK(errors.take("command is null"));
		area->call("set_exit_command", NodePath(), louder);
		CHECK(errors.take("path of the player is empty"));
		CHECK_MESSAGE(area->get("enter_changes/0/command") == Variant(louder), "Invalid input changes nothing.");
		CHECK(int(area->get("exit_change_count")) == 0);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] stream_getter_no_change_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_empty_area();
		area->call("set_enter_fade_out", NodePath("../Rain"));
		area->set("enter_changes/0/stream", stage.city); // A hidden field keeps its value.
		ErrorRecorder errors;
		CHECK_MESSAGE(area->call("get_enter_change_stream", NodePath("../Music")).operator Object *() == nullptr, "A player with no change.");
		CHECK_MESSAGE(area->call("get_enter_change_stream", NodePath("../Rain")).operator Object *() == nullptr, "A player with a fade out.");
		CHECK_MESSAGE(errors.texts.is_empty(), "Asking is no error.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] required_bodies_minimum_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_empty_area();
		CHECK_MESSAGE(int(area->get("required_bodies")) == 1, "The default.");
		for (const int count : { 0, -3 }) {
			area->set("required_bodies", 2);
			area->set("required_bodies", count);
			CHECK_MESSAGE(int(area->get("required_bodies")) == 1, count, " is stored as 1.");
		}
	}
}

} // namespace TestAudioStreamTransitionArea

#endif // !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
