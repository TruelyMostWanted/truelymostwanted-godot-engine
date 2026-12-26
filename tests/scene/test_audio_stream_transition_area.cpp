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

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/audio/audio_stream_player_server.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "scene/resources/audio/audio_stream_transitions.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/packed_scene.h"
#include "tests/test_utils.h"

#ifndef _2D_DISABLED
#include "scene/2d/audio_stream_player_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

#ifndef PHYSICS_2D_DISABLED
#include "scene/2d/physics/collision_polygon_2d.h"
#include "scene/2d/physics/collision_shape_2d.h"
#include "scene/resources/2d/concave_polygon_shape_2d.h"
#include "scene/resources/2d/rectangle_shape_2d.h"
#include "servers/physics_2d/physics_server_2d.h"
#include "servers/physics_2d/physics_server_2d_dummy.h"
#endif // PHYSICS_2D_DISABLED

#ifndef PHYSICS_3D_DISABLED
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/concave_polygon_shape_3d.h"
#include "servers/physics_3d/physics_server_3d.h"
#include "servers/physics_3d/physics_server_3d_dummy.h"
#endif // PHYSICS_3D_DISABLED

#include "modules/modules_enabled.gen.h" // For tilemap.

#if defined(MODULE_TILEMAP_ENABLED) && !defined(PHYSICS_2D_DISABLED)
#include "core/io/image.h"
#include "scene/resources/image_texture.h"

#include "modules/tilemap/tile_map_layer.h"
#include "modules/tilemap/tile_set.h"
#endif

namespace TestAudioStreamTransitionArea {

enum Action {
	CHANGE_STREAM,
	FADE_OUT,
	RUN_COMMAND,
};

enum BodyKind {
	BODY_CHARACTER,
	BODY_RIGID,
	BODY_STATIC,
	BODY_ANIMATABLE,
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

// The scene "City" with three players. A position is a number in meters on one axis, 100 pixels each in 2D.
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
		SceneTree::get_singleton()->set_pause(false);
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

	void add_box(Node *p_object, double p_from, double p_to) const {
#ifndef PHYSICS_2D_DISABLED
		if (is_2d) {
			Ref<RectangleShape2D> rectangle;
			rectangle.instantiate();
			rectangle->set_size(Vector2(p_to - p_from, 4) * 100);
			CollisionShape2D *shape_node = memnew(CollisionShape2D);
			shape_node->set_shape(rectangle);
			shape_node->set_position(Vector2((p_from + p_to) * 50, 0));
			p_object->add_child(shape_node);
		}
#endif // PHYSICS_2D_DISABLED
#ifndef PHYSICS_3D_DISABLED
		if (!is_2d) {
			Ref<BoxShape3D> box;
			box.instantiate();
			box->set_size(Vector3(p_to - p_from, 4, 4));
			CollisionShape3D *shape_node = memnew(CollisionShape3D);
			shape_node->set_shape(box);
			shape_node->set_position(Vector3((p_from + p_to) * 0.5, 0, 0));
			p_object->add_child(shape_node);
		}
#endif // PHYSICS_3D_DISABLED
	}

	Node *add_area(const String &p_name, double p_from, double p_to) const {
		Node *area = add_empty_area(p_name);
		add_box(area, p_from, p_to);
		return area;
	}

	// From 0 to 10. In: music in 1 s, no rain after 2 s. Out: no music after 5 s, rain in 8 s.
	Node *add_city_area() const {
		Node *area = add_area("CityArea", 0, 10);
		area->call("set_enter_change", NodePath("../Music"), city, _make_transition(1.0));
		area->call("set_enter_fade_out", NodePath("../Rain"), _make_transition(2.0));
		area->call("set_exit_fade_out", NodePath("../Music"), _make_transition(5.0));
		area->call("set_exit_change", NodePath("../Rain"), rain_song, _make_transition(8.0));
		return area;
	}

	Node *add_body(double p_position, BodyKind p_kind = BODY_CHARACTER) const {
		const char *kinds[] = { "CharacterBody", "RigidBody", "StaticBody", "AnimatableBody" };
		Node *body = Object::cast_to<Node>(ClassDB::instantiate(String(kinds[p_kind]) + (is_2d ? "2D" : "3D")));
		if (p_kind == BODY_RIGID) {
			body->set("gravity_scale", 0.0);
		}
		add_box(body, -0.4, 0.4);
		move(body, p_position);
		scene->add_child(body);
		return body;
	}

	void move(Node *p_body, double p_position) const {
		if (is_2d) {
			p_body->set("position", Vector2(p_position * 100, 0));
		} else {
			p_body->set("position", Vector3(p_position, 0, 0));
		}
	}

	// One physics frame in the order of the main loop. The scene may get a longer one than the physics servers.
	void physics_frame(double p_delta) const {
		const double step = 1.0 / 60.0;
#ifndef PHYSICS_3D_DISABLED
		PhysicsServer3D::get_singleton()->sync();
		PhysicsServer3D::get_singleton()->flush_queries();
#endif // PHYSICS_3D_DISABLED
#ifndef PHYSICS_2D_DISABLED
		PhysicsServer2D::get_singleton()->sync();
		PhysicsServer2D::get_singleton()->flush_queries();
#endif // PHYSICS_2D_DISABLED
		SceneTree::get_singleton()->physics_process(p_delta);
#ifndef PHYSICS_3D_DISABLED
		PhysicsServer3D::get_singleton()->end_sync();
		PhysicsServer3D::get_singleton()->step(step);
#endif // PHYSICS_3D_DISABLED
#ifndef PHYSICS_2D_DISABLED
		PhysicsServer2D::get_singleton()->end_sync();
		PhysicsServer2D::get_singleton()->step(step);
#endif // PHYSICS_2D_DISABLED
	}

	// Five are enough for a body to be reported and for the wait of an area.
	void frames(int p_count = 5) const {
		for (int i = 0; i < p_count; i++) {
			physics_frame(1.0 / 60.0);
		}
	}

	void walk(Node *p_body, double p_position) const {
		move(p_body, p_position);
		frames();
	}

	// The fades of a player without a position run in process frames, those of a 2D or 3D player in physics frames.
	void wait(double p_seconds) const {
		SceneTree::get_singleton()->process(p_seconds);
		physics_frame(p_seconds);
	}

	// Silent players: afterwards On Enter of the city starts the music and On Exit the rain, so both can be told apart.
	void reset() const {
		music->stop();
		rain->stop();
	}
	bool has_entered() const { return music->is_playing(); }
	bool has_exited() const { return rain->is_playing(); }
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

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] enter_starts_change_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_city_area();
#ifndef _2D_DISABLED
		AudioStreamPlayer2D *player_2d = stage.add_player<AudioStreamPlayer2D>("Player2D");
		area->call("set_enter_change", NodePath("../Player2D"), stage.city, _make_transition(1.0));
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
		AudioStreamPlayer3D *player_3d = stage.add_player<AudioStreamPlayer3D>("Player3D");
		area->call("set_enter_change", NodePath("../Player3D"), stage.city, _make_transition(1.0));
#endif // _3D_DISABLED
		Node *body = stage.add_body(-5);
		stage.frames();
		CHECK_FALSE_MESSAGE(stage.has_entered(), "Nothing starts before the walk.");

		stage.move(body, 5);
		for (int i = 0; i < 5 && !stage.has_entered(); i++) {
			stage.frames(1);
		}
		REQUIRE_MESSAGE(stage.music->get_stream() == stage.city, "The music player changes, though nothing played before.");
		CHECK_MESSAGE(stage.rain->is_fading(), "The rain changes in the same frame.");
#ifndef _2D_DISABLED
		CHECK_MESSAGE(player_2d->get_stream() == stage.city, "The 2D player changes in the same frame.");
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
		CHECK_MESSAGE(player_3d->get_stream() == stage.city, "The 3D player changes in the same frame.");
#endif // _3D_DISABLED

		stage.wait(0.5);
		CHECK_MESSAGE(stage.music->get_fade_gain() == doctest::Approx(0.5), "The music is half in after 0.5 s.");
		CHECK_MESSAGE(stage.rain->get_fade_gain() == doctest::Approx(0.75), "The rain has its own time.");
		stage.wait(0.55);
		CHECK_MESSAGE(stage.music->get_fade_gain() == 1.0f, "The music is in after 1 s.");
#ifndef _2D_DISABLED
		CHECK(player_2d->is_playing());
		CHECK_MESSAGE(player_2d->get_fade_gain() == 1.0f, "The 2D player is in after 1 s.");
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
		CHECK(player_3d->is_playing());
		CHECK_MESSAGE(player_3d->get_fade_gain() == 1.0f, "The 3D player is in after 1 s.");
#endif // _3D_DISABLED
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] exit_starts_change_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_city_area();
		Node *body = stage.add_body(5);
		stage.frames();
		stage.wait(2.1);
		CHECK_FALSE_MESSAGE(stage.rain->is_playing(), "No rain in the city.");

		stage.walk(body, -5);
		stage.wait(2.5);
		CHECK_MESSAGE(stage.music->get_fade_gain() == doctest::Approx(0.5), "The music is half out after 2.5 s.");
		stage.wait(1.5);
		CHECK_MESSAGE(stage.rain->get_fade_gain() == doctest::Approx(0.5), "The rain is half in after 4 s.");
		stage.wait(1.05);
		CHECK_FALSE_MESSAGE(stage.music->is_playing(), "The music is out after 5 s.");
		stage.wait(3.0);
		CHECK_MESSAGE(stage.rain->get_fade_gain() == 1.0f, "The rain is in after 8 s.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] fade_out_action_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area("CityArea", 0, 10);
		area->call("set_enter_fade_out", NodePath("../Rain"), _make_transition(2.0));
		area->call("set_enter_fade_out", NodePath("../Crowd"), _make_transition(2.0));
		Node *body = stage.add_body(-5);
		ErrorRecorder errors;
		stage.walk(body, 5);
		stage.wait(1.0);
		CHECK_MESSAGE(stage.rain->get_fade_gain() == doctest::Approx(0.5), "Half out after 1 s.");
		stage.wait(1.05);
		CHECK_FALSE_MESSAGE(stage.rain->is_playing(), "Silent and stopped after 2 s.");
		CHECK_MESSAGE(errors.texts.is_empty(), "A player that plays nothing gives no error.");

		stage.walk(body, -5);
		stage.rain->play();
		area->call("set_enter_fade_out", NodePath("../Rain"));
		stage.walk(body, 5);
		stage.wait(0.5);
		CHECK_MESSAGE(stage.rain->get_fade_gain() == doctest::Approx(0.5), "Half out after 0.5 s with no transition.");
		stage.wait(0.55);
		CHECK_FALSE_MESSAGE(stage.rain->is_playing(), "Stopped after 1 s with no transition.");

		stage.walk(body, -5);
		stage.rain->play();
		const Ref<AudioStreamTransition> cut = _make_transition(2.0);
		cut->set_mode(AudioStreamTransition::MODE_CUT);
		area->call("set_enter_fade_out", NodePath("../Rain"), cut);
		stage.walk(body, 5);
		stage.wait(0.01);
		CHECK_FALSE_MESSAGE(stage.rain->is_playing(), "Stopped at once with the mode Cut.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] no_transition_default_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area("CityArea", 0, 10);
		area->call("set_enter_change", NodePath("../Rain"), stage.city);
		area->call("set_enter_change", NodePath("../Crowd"), stage.city);
		Ref<AudioStreamTransitions> rule;
		rule.instantiate();
		rule->set_default_transition(_make_transition(4.0));
		stage.crowd->set_transitions(rule);
		stage.add_body(5);
		stage.frames();
		stage.wait(0.5);
		CHECK_MESSAGE(stage.rain->get_stream() == stage.city, "It is a crossfade: the new stream is there at once.");
		CHECK_MESSAGE(stage.rain->is_fading(), "Without a rule it still runs after 0.5 s.");
		stage.wait(0.55);
		CHECK_FALSE_MESSAGE(stage.rain->is_fading(), "Without a rule it ends after 1 s.");
		CHECK(stage.rain->get_fade_gain() == 1.0f);
		stage.wait(0.95);
		CHECK_MESSAGE(stage.crowd->get_fade_gain() == doctest::Approx(0.5), "The rule of the player takes 4 s.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] command_row_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_city_area();
		area->call("set_enter_command", NodePath("../Crowd"), _make_volume(-6.0, 2.0));
		area->set("enter_changes/2/stream", stage.city); // Left over in the row.
		Node *body = stage.add_body(-5);
		for (int i = 0; i < 2; i++) {
			INFO("Enter ", i + 1);
			stage.crowd->set_volume_db(0.0);
			stage.walk(body, 5);
			stage.wait(1.0);
			CHECK_MESSAGE(stage.crowd->get_volume_db() == doctest::Approx(-3.0), "Halfway after 1 s.");
			stage.wait(1.05);
			CHECK_MESSAGE(stage.crowd->get_volume_db() == doctest::Approx(-6.0), "At -6 dB after 2 s.");
			CHECK_FALSE_MESSAGE(stage.crowd->is_playing(), "The stream in the row does not start.");
			CHECK(stage.crowd->get_stream().is_null());
			stage.walk(body, -5);
		}
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] no_entry_no_change_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area("CityArea", 0, 10);
		stage.add_area("EmptyArea", 0, 10);
		area->call("set_enter_change", NodePath("../Music"), stage.city, _make_transition(1.0));
		Node *body = stage.add_body(-5);
		ErrorRecorder errors;
		const Ref<AudioStreamPlayback> rain_playback = stage.rain->get_stream_playback();
		stage.walk(body, 5);
		stage.wait(1.05);
		const Ref<AudioStreamPlayback> music_playback = stage.music->get_stream_playback();
		stage.walk(body, -5);
		stage.wait(1.05);
		CHECK_MESSAGE(stage.music->get_stream_playback() == music_playback, "The music plays on after an exit with no rows.");
		CHECK_MESSAGE(stage.music->get_fade_gain() == 1.0f, "It is as loud as before.");
		CHECK_MESSAGE(stage.rain->get_stream_playback() == rain_playback, "The rain is in no row and plays on.");
		CHECK_FALSE(stage.rain->is_fading());
		CHECK_MESSAGE(errors.texts.is_empty(), "No error is printed.");
	}
}

static void _free_player(Node *p_player, bool p_playing) {
	memdelete(p_player);
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] missing_player_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area("CityArea", 0, 10);
		area->call("set_enter_change", NodePath("../Music"), stage.city, _make_transition(1.0));
		area->call("set_enter_change", NodePath("../Crowd"), stage.city, _make_transition(1.0));
		area->call("set_enter_fade_out", NodePath("../Rain"), _make_transition(2.0));
		memdelete(stage.crowd);
		Node *body = stage.add_body(-5);
		ErrorRecorder errors;
		stage.walk(body, 5);
		CHECK_MESSAGE(errors.take("/City/CityArea', On Enter, row 2: there is no audio player at '../Crowd'."), "One error names the area and the row.");
		CHECK_MESSAGE(stage.music->get_stream() == stage.city, "The row above starts.");
		CHECK_MESSAGE(stage.rain->is_fading(), "The row below starts.");

		// A script frees the music player as soon as it plays.
		area->call("remove_enter_change", NodePath("../Crowd"));
		stage.walk(body, -5);
		stage.reset();
		stage.rain->play();
		AudioStreamPlayerServer::get_singleton()->connect("playing_changed", callable_mp_static(&_free_player), Object::CONNECT_ONE_SHOT);
		stage.walk(body, 5);
		CHECK_FALSE_MESSAGE(stage.scene->has_node(NodePath("Music")), "The player was freed in its own change.");
		CHECK_MESSAGE(stage.rain->is_fading(), "The row below still starts.");
		CHECK(errors.texts.is_empty());
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] missing_command_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area("CityArea", 0, 10);
		area->set("enter_change_count", 1);
		area->set("enter_changes/0/player", NodePath("../Crowd"));
		area->set("enter_changes/0/action", RUN_COMMAND);
		area->call("set_enter_change", NodePath("../Music"), stage.city, _make_transition(1.0));
		area->call("set_enter_fade_out", NodePath("../Rain"), _make_transition(2.0));
		Node *body = stage.add_body(-5);
		ErrorRecorder errors;
		stage.walk(body, 5);
		CHECK_MESSAGE(errors.take("/City/CityArea', On Enter, row 1: no command is set."), "One error names the area and the row.");
		CHECK_MESSAGE(stage.music->get_stream() == stage.city, "The music still changes.");
		CHECK_MESSAGE(stage.rain->is_fading(), "The rain still changes.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] command_failed_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area("CityArea", 0, 10);
		Ref<AudioCommand> fade_out;
		fade_out.instantiate();
		fade_out->set_command(AudioCommand::COMMAND_FADE_OUT);
		area->call("set_enter_command", NodePath("../Crowd"), fade_out);
		area->call("set_enter_change", NodePath("../Music"), stage.city, _make_transition(1.0));
		area->call("set_enter_fade_out", NodePath("../Rain"), _make_transition(2.0));
		Node *body = stage.add_body(-5);
		ErrorRecorder errors;
		stage.walk(body, 5);
		CHECK_MESSAGE(errors.take("'Fade Out' needs a player that"), "Only the command prints its error.");
		CHECK_MESSAGE(stage.music->get_stream() == stage.city, "The music still changes.");
		CHECK_MESSAGE(stage.rain->is_fading(), "The rain still changes.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] reenter_keeps_stream_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_city_area();
		Node *body = stage.add_body(5);
		stage.frames();
		stage.wait(1.05);
		const Ref<AudioStreamPlayback> playback = stage.music->get_stream_playback();
		stage.walk(body, -5);
		stage.wait(2.0);
		stage.walk(body, 5);
		CHECK_MESSAGE(stage.music->get_fade_gain() == doctest::Approx(0.6), "It starts from the volume it has.");
		CHECK_MESSAGE(stage.music->get_stream_playback() == playback, "The song goes on, it is not started again.");
		stage.wait(0.5);
		CHECK_MESSAGE(stage.music->get_fade_gain() == doctest::Approx(0.8), "It gets loud again.");
		stage.wait(0.55);
		CHECK(stage.music->get_fade_gain() == 1.0f);
		CHECK(stage.music->get_stream_playback() == playback);
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] fast_border_crossing_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_city_area();
		Node *body = stage.add_body(5);
		stage.frames();
		stage.wait(1.05);
		const Ref<AudioStreamPlayback> playback = stage.music->get_stream_playback();
		for (int i = 0; i < 10; i++) {
			stage.walk(body, i % 2 == 0 ? -5 : 5);
			stage.wait(0.1);
			CHECK_MESSAGE(stage.music->get_stream_playback() == playback, "The same song after crossing ", i + 1, ".");
		}
		stage.walk(body, -5);
		stage.wait(4.9);
		CHECK_MESSAGE(stage.music->is_playing(), "The last exit takes its own 5 s.");
		stage.wait(0.2);
		CHECK_FALSE_MESSAGE(stage.music->is_playing(), "The last event decides: no music.");
		CHECK_MESSAGE(stage.rain->is_playing(), "The last event decides: rain.");

		stage.reset();
		stage.move(body, 5);
		stage.move(body, -5);
		stage.frames();
		CHECK_FALSE_MESSAGE(stage.has_entered(), "In and out within one frame starts no enter.");
		CHECK_FALSE_MESSAGE(stage.has_exited(), "In and out within one frame starts no exit.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] required_bodies_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_city_area();
		area->set("required_bodies", 2);
		stage.reset();
		Node *first = stage.add_body(3);
		stage.frames();
		CHECK_FALSE_MESSAGE(stage.has_entered(), "The first of two bodies starts nothing.");
		stage.add_body(6, BODY_RIGID);
		stage.frames();
		CHECK_MESSAGE(stage.has_entered(), "The second body starts the enter.");
		stage.reset();
		stage.frames();
		CHECK_FALSE_MESSAGE(stage.has_entered(), "It starts only once.");
		stage.walk(first, -5);
		CHECK_MESSAGE(stage.has_exited(), "The exit starts when one of them leaves.");

		area->set("required_bodies", 1);
		stage.reset();
		stage.walk(first, 3);
		CHECK_FALSE_MESSAGE(stage.has_entered(), "With 1, a second body starts nothing.");
		stage.walk(first, -5);
		CHECK_FALSE_MESSAGE(stage.has_exited(), "With 1, one body left is enough.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] required_bodies_changed_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_city_area();
		area->set("required_bodies", 2);
		stage.add_body(5);
		stage.frames();
		stage.reset();
		area->set("required_bodies", 1);
		CHECK_MESSAGE(stage.has_entered(), "From 2 to 1 with one body inside starts the enter at once.");
		stage.reset();
		area->set("required_bodies", 2);
		CHECK_MESSAGE(stage.has_exited(), "From 1 to 2 starts the exit at once.");
	}
}

// A tile or a grid cell with a solid box, inside the city.
static void _add_map(const Stage &p_stage) {
#if defined(MODULE_TILEMAP_ENABLED) && !defined(PHYSICS_2D_DISABLED)
	if (p_stage.is_2d) {
		Ref<TileSetAtlasSource> source;
		source.instantiate();
		source->set_texture(ImageTexture::create_from_image(Image::create_empty(100, 100, false, Image::FORMAT_L8)));
		source->set_texture_region_size(Size2i(100, 100));
		source->create_tile(Vector2i());
		Ref<TileSet> tiles;
		tiles.instantiate();
		tiles->set_tile_size(Size2i(100, 100));
		tiles->add_physics_layer();
		const int source_id = tiles->add_source(source);
		TileData *tile = source->get_tile_data(Vector2i(), 0);
		tile->add_collision_polygon(0);
		tile->set_collision_polygon_points(0, 0, { Vector2(-50, -50), Vector2(50, -50), Vector2(50, 50), Vector2(-50, 50) });
		TileMapLayer *map = memnew(TileMapLayer);
		map->set_tile_set(tiles);
		map->set_cell(Vector2i(7, 0), source_id, Vector2i());
		p_stage.scene->add_child(map);
	}
#endif
#ifndef PHYSICS_3D_DISABLED
	if (!p_stage.is_2d && ClassDB::can_instantiate("GridMap")) { // A module.
		Ref<BoxShape3D> box;
		box.instantiate();
		const Ref<Resource> library(Object::cast_to<Resource>(ClassDB::instantiate("MeshLibrary")));
		library->call("create_item", 0);
		library->call("set_item_shapes", 0, Array({ box, Transform3D() }));
		Node *map = Object::cast_to<Node>(ClassDB::instantiate("GridMap"));
		map->set("mesh_library", library);
		map->call("set_cell_item", Vector3i(3, 0, 0), 0);
		p_stage.scene->add_child(map);
	}
#endif // PHYSICS_3D_DISABLED
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] only_moving_bodies_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_city_area();
		stage.reset();
		stage.add_box(stage.add_body(5, BODY_STATIC), -5, 5); // The floor.
		for (int i = 0; i < 10; i++) {
			stage.add_body(i + 0.5, BODY_STATIC);
		}
		stage.add_body(4, BODY_ANIMATABLE);
		_add_map(stage);
		stage.frames();
		CHECK_FALSE_MESSAGE(stage.has_entered(), "A floor, houses, a moving platform and a map start nothing.");

		for (const BodyKind kind : { BODY_CHARACTER, BODY_RIGID }) {
			INFO("Kind: ", int(kind));
			Node *body = stage.add_body(5, kind);
			stage.frames();
			CHECK_MESSAGE(stage.has_entered(), "This body starts the enter.");
			stage.reset();
			stage.frames();
			CHECK_FALSE_MESSAGE(stage.has_entered(), "It starts only once.");
			memdelete(body);
			stage.frames();
			stage.reset();
		}
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] start_inside_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_city_area();
		stage.add_body(5);
		stage.frames();
		CHECK_MESSAGE(stage.has_entered(), "A start inside is an enter.");
		CHECK_MESSAGE(stage.music->get_fade_gain() == 0.0f, "It is no cut.");
		stage.wait(0.5);
		CHECK_MESSAGE(stage.music->get_fade_gain() == doctest::Approx(0.5), "It has its fade in of 1 s.");
		stage.reset();
		stage.frames();
		CHECK_FALSE_MESSAGE(stage.has_entered(), "It starts only once.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] body_freed_inside_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_city_area();
		for (int i = 0; i < 3; i++) {
			const char *cases[] = { "in the running game", "in a pause", "in a level that is switched off" };
			INFO("Freed ", cases[i]);
			Node *body = stage.add_body(5);
			stage.frames();
			stage.reset();
			SceneTree::get_singleton()->set_pause(i == 1);
			area->set_process_mode(i == 2 ? Node::PROCESS_MODE_DISABLED : Node::PROCESS_MODE_INHERIT);
			memdelete(body);
			stage.frames();
			CHECK_MESSAGE(stage.has_exited() == (i == 0), "A freed body starts the exit, but not while the area is off.");
			SceneTree::get_singleton()->set_pause(false);
			area->set_process_mode(Node::PROCESS_MODE_INHERIT);
			stage.frames();
			CHECK_MESSAGE(stage.has_exited(), "The exit starts.");
			stage.reset();
			stage.frames();
			CHECK_FALSE_MESSAGE(stage.has_exited(), "It starts only once.");
		}
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] area_removed_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_city_area();
		Node *level = memnew(Node);
		stage.scene->add_child(level);
		stage.add_body(5);
		stage.frames();
		stage.wait(2.1);
		const Ref<AudioStreamPlayback> playback = stage.music->get_stream_playback();
		ErrorRecorder errors;
		stage.scene->remove_child(area);
		stage.frames();
		CHECK_FALSE_MESSAGE(stage.has_exited(), "A removed area starts no exit.");
		CHECK_FALSE_MESSAGE(stage.music->is_fading(), "The music plays on.");
		stage.scene->add_child(area);
		stage.frames();
		CHECK_MESSAGE(stage.music->get_stream_playback() == playback, "Back in the tree the song goes on.");
		CHECK_MESSAGE(errors.texts.is_empty(), "No error is printed.");

		stage.reset();
		stage.scene->remove_child(area);
		stage.scene->add_child(area);
		stage.frames();
		CHECK_MESSAGE(stage.has_entered(), "Back in the tree it starts at zero and enters anew.");
		stage.reset();
		area->call("set_enter_change", NodePath("../../Music"), stage.city);
		area->call("remove_enter_change", NodePath("../Music"));
		area->call("remove_enter_change", NodePath("../Rain"));
		area->reparent(level);
		stage.frames();
		CHECK_MESSAGE(stage.has_entered(), "Moved to another parent it enters anew.");
		memdelete(area);
		stage.frames();
		CHECK_MESSAGE(stage.music->is_playing(), "The music plays on without the area.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] pause_fires_nothing_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_city_area();
		stage.add_body(5);
		stage.frames();
		for (const bool is_pause : { true, false }) {
			INFO("Pause: ", is_pause);
			stage.reset();
			if (is_pause) {
				SceneTree::get_singleton()->set_pause(true);
			} else {
				area->set_process_mode(Node::PROCESS_MODE_DISABLED);
			}
			stage.frames();
			CHECK_FALSE_MESSAGE(stage.has_exited(), "Switching off starts no exit.");
			SceneTree::get_singleton()->set_pause(false);
			area->set_process_mode(Node::PROCESS_MODE_INHERIT);
			stage.frames();
			CHECK_FALSE_MESSAGE(stage.has_exited(), "Going on starts no exit.");
			CHECK_FALSE_MESSAGE(stage.has_entered(), "Going on starts no enter.");
		}

		// An area that also processes in the pause is switched off and on again during it.
		for (Node *node : { area, (Node *)stage.music, (Node *)stage.rain }) {
			node->set_process_mode(Node::PROCESS_MODE_ALWAYS);
		}
		stage.frames();
		stage.reset();
		SceneTree::get_singleton()->set_pause(true);
		area->set_process_mode(Node::PROCESS_MODE_DISABLED);
		stage.frames();
		area->set_process_mode(Node::PROCESS_MODE_ALWAYS);
		for (const bool is_paused : { true, false }) {
			INFO("Still paused: ", is_paused);
			SceneTree::get_singleton()->set_pause(is_paused);
			stage.frames();
			CHECK_FALSE_MESSAGE(stage.has_exited(), "Switched on again in the pause it starts no exit.");
			CHECK_FALSE_MESSAGE(stage.has_entered(), "Switched on again in the pause it starts no enter.");
		}
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] moved_out_while_paused_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_city_area();
		Node *body = stage.add_body(5);
		for (const bool is_pause : { true, false }) {
			INFO("Pause: ", is_pause);
			stage.walk(body, 5);
			stage.reset();
			if (is_pause) {
				SceneTree::get_singleton()->set_pause(true);
			} else {
				area->set_process_mode(Node::PROCESS_MODE_DISABLED);
			}
			stage.walk(body, -5);
			CHECK_FALSE_MESSAGE(stage.has_exited(), "The exit waits.");
			SceneTree::get_singleton()->set_pause(false);
			area->set_process_mode(Node::PROCESS_MODE_INHERIT);
			stage.frames();
			CHECK_MESSAGE(stage.has_exited(), "The exit starts afterwards.");
			stage.reset();
			stage.frames();
			CHECK_FALSE_MESSAGE(stage.has_exited(), "It starts only once.");
		}
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] monitoring_off_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_city_area();
		Node *body = stage.add_body(5);
		stage.frames();
		stage.reset();
		area->set("monitoring", false);
		stage.frames();
		CHECK_MESSAGE(stage.has_exited(), "Switched off is an exit.");
		stage.reset();
		area->set("monitoring", true);
		stage.frames();
		CHECK_MESSAGE(stage.has_entered(), "Switched on is an enter.");
		CHECK_FALSE(stage.has_exited());

		area->set("monitoring", false);
		stage.walk(body, -5);
		stage.reset();
		area->set("monitoring", true);
		stage.frames();
		CHECK_FALSE_MESSAGE(stage.has_entered(), "Switched on with nobody inside starts no enter.");
		CHECK_FALSE_MESSAGE(stage.has_exited(), "Switched on with nobody inside starts no exit.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] overlapping_shapes_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_box(stage.add_city_area(), 8, 20);
		Node *body = stage.add_body(-5);
		stage.reset();
		stage.walk(body, 3);
		CHECK_MESSAGE(stage.has_entered(), "The first box starts the enter.");
		stage.reset();
		for (const double position : { 9.0, 15.0, 3.0, 15.0 }) {
			stage.walk(body, position);
			CHECK_FALSE_MESSAGE(stage.has_entered(), "No enter at ", position, ".");
			CHECK_FALSE_MESSAGE(stage.has_exited(), "No exit at ", position, ".");
		}
		stage.walk(body, 25);
		CHECK_MESSAGE(stage.has_exited(), "The exit starts after the last box.");
		stage.reset();
		stage.frames();
		CHECK_FALSE_MESSAGE(stage.has_exited(), "It starts only once.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] overlapping_areas_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_city_area();
		Node *forest_area = stage.add_area("ForestArea", 6, 16);
		const Ref<AudioStream> forest = _make_song();
		forest_area->call("set_enter_change", NodePath("../Music"), forest, _make_transition(1.0));
		Node *body = stage.add_body(3);
		stage.frames();
		stage.wait(0.5);
		stage.walk(body, 8);
		CHECK_MESSAGE(stage.music->get_stream() == forest, "The event that came last wins.");
		stage.wait(1.05);
		CHECK_MESSAGE(stage.music->get_stream() == forest, "It stays so.");
		CHECK_MESSAGE(stage.music->get_fade_gain() == 1.0f, "The last change takes its own 1 s.");
		CHECK_FALSE_MESSAGE(stage.music->is_fading(), "No other fade is left.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] same_frame_order_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.add_city_area();
		const Ref<AudioStream> tavern = _make_song();
		const Ref<AudioStream> forest = _make_song();
		Node *tavern_area = stage.add_area("TavernArea", 4, 6);
		tavern_area->call("set_enter_change", NodePath("../Music"), tavern, _make_transition(1.0));
		tavern_area->call("set_exit_change", NodePath("../Music"), stage.city, _make_transition(1.0));
		stage.add_area("ForestArea", 20, 30)->call("set_enter_change", NodePath("../Music"), forest, _make_transition(6.0));
		Node *body = stage.add_body(5);
		stage.frames();
		CHECK_MESSAGE(stage.music->get_stream() == tavern, "A start in the tavern plays the tavern song.");
		stage.wait(1.05);
		stage.walk(body, 25);
		CHECK_MESSAGE(stage.music->get_stream() == forest, "A teleport into the forest plays the forest song.");
		stage.wait(6.05);
		CHECK_MESSAGE(stage.music->is_playing(), "It plays 6 s later.");
		CHECK_MESSAGE(stage.music->get_fade_gain() == 1.0f, "It is at full volume 6 s later.");
		stage.walk(body, 5);
		CHECK_MESSAGE(stage.music->get_stream() == tavern, "A teleport back plays the tavern song.");
	}
}

#ifdef TOOLS_ENABLED
TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] editor_stays_silent_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		stage.reset();
		Engine::get_singleton()->set_editor_hint(true);
		stage.add_city_area();
		Node *body = stage.add_body(5);
		stage.frames();
		CHECK_FALSE_MESSAGE(stage.has_entered(), "Nothing starts in the editor on the way in.");
		stage.walk(body, -5);
		CHECK_FALSE_MESSAGE(stage.has_exited(), "Nothing starts in the editor on the way out.");
		Engine::get_singleton()->set_editor_hint(false);
	}
}
#endif // TOOLS_ENABLED

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] missing_setup_warning_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area("CityArea", 0, 10);
		CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ "On Enter and On Exit have no rows, so this area changes nothing. Add a player to one of them." }), "No rows.");

		area->set("enter_change_count", 3);
		area->set("enter_changes/0/stream", stage.city);
		area->set("enter_changes/1/player", NodePath("../Rain"));
		area->set("enter_changes/1/action", FADE_OUT);
		area->set("enter_changes/2/player", NodePath("../Crowd"));
		area->set("enter_changes/2/action", RUN_COMMAND);
		area->call("set_exit_fade_out", NodePath("../Music"));
		area->set("exit_change_count", 2);
		area->set("exit_changes/1/player", NodePath("../Rain"));
		area->set("exit_changes/1/action", CHANGE_STREAM);
		CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ "On Enter, row 1: no player is set.", "On Enter, row 3: no command is set.", "On Exit, row 2: no stream is set." }), "Every incomplete row has its line.");

		Ref<AudioCommand> command;
		command.instantiate();
		command->set_command(AudioCommand::COMMAND_ENQUEUE);
		area->set("enter_changes/0/player", NodePath("../Music"));
		area->set("enter_changes/2/command", command);
		area->set("exit_changes/1/stream", stage.rain_song);
		CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ "On Enter, row 3: the command \"Enqueue\" does not work on an audio player. Choose another command." }), "A command that no player runs.");
		command->set_command(AudioCommand::COMMAND_SET_VOLUME);
		CHECK_MESSAGE(area->get_configuration_warnings().is_empty(), "A complete area has no warning.");
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] hollow_shape_warning_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area("CityArea", 0, 10);
		area->call("set_enter_change", NodePath("../Music"), stage.city);
		CHECK_MESSAGE(area->get_configuration_warnings().is_empty(), "A box is solid.");

#ifndef PHYSICS_3D_DISABLED
		if (!is_2d) {
			CollisionShape3D *walls = memnew(CollisionShape3D);
			walls->set_name("Walls");
			walls->set_shape(memnew(ConcavePolygonShape3D));
			area->add_child(walls);
			CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ "The shape of \"Walls\" is a ConcavePolygonShape3D. It is hollow: only its surface is found, not a body in the middle. Use a CollisionPolygon3D or a BoxShape3D instead." }), "The 3D shape is hollow.");
		}
#endif // PHYSICS_3D_DISABLED
#ifndef PHYSICS_2D_DISABLED
		if (is_2d) {
			CollisionShape2D *walls = memnew(CollisionShape2D);
			walls->set_name("Walls");
			walls->set_shape(memnew(ConcavePolygonShape2D));
			area->add_child(walls);
			CollisionPolygon2D *outline = memnew(CollisionPolygon2D);
			outline->set_name("Outline");
			outline->set_polygon({ Vector2(), Vector2(100, 0), Vector2(0, 100) });
			area->add_child(outline);
			const String hollow_shape = "The shape of \"Walls\" is a ConcavePolygonShape2D. It is hollow: only its edges are found, not a body in the middle. Use a CollisionPolygon2D in the build mode Solids or a RectangleShape2D instead.";
			CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ hollow_shape }), "The 2D shape is hollow, a solid polygon is not.");
			outline->set_build_mode(CollisionPolygon2D::BUILD_SEGMENTS);
			CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ hollow_shape, "\"Outline\" is a CollisionPolygon2D in the build mode Segments. It is hollow: only its edges are found, not a body in the middle. Set Build Mode to Solids." }), "The 2D polygon is hollow.");
		}
#endif // PHYSICS_2D_DISABLED
	}
}

TEST_CASE("[SceneTree][Audio][AudioStreamTransitionArea] autoload_player_typed_check") {
	for (const bool is_2d : _get_dimensions()) {
		INFO("Dimension: ", (is_2d ? "2D" : "3D"));
		Stage stage(is_2d);
		Node *area = stage.add_area("CityArea", 0, 10);
		area->call("set_enter_change", NodePath("/root/GameMusic/Player"), stage.city);
		ErrorRecorder errors;
		CHECK_MESSAGE(area->get_configuration_warnings() == PackedStringArray({ "On Enter, row 1: no player is set." }), "No autoload has this name.");
		ProjectSettings::AutoloadInfo autoload;
		autoload.name = "GameMusic";
		autoload.path = "res://game_music.tscn";
		ProjectSettings::get_singleton()->add_autoload(autoload);
		CHECK_MESSAGE(area->get_configuration_warnings().is_empty(), "A player below an autoload.");
		area->set("enter_changes/0/player", NodePath("/root/GameMusic"));
		CHECK_MESSAGE(area->get_configuration_warnings().is_empty(), "A player that is the autoload.");
		ProjectSettings::get_singleton()->remove_autoload("GameMusic");
		CHECK_MESSAGE(errors.texts.is_empty(), "The path is not resolved, so nothing is printed.");
	}
}

} // namespace TestAudioStreamTransitionArea

#endif // !defined(PHYSICS_2D_DISABLED) || !defined(PHYSICS_3D_DISABLED)
