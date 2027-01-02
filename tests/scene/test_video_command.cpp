/**************************************************************************/
/*  test_video_command.cpp                                                */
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

TEST_FORCE_LINK(test_video_command)

#include "core/config/engine.h"
#include "core/io/dir_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "scene/resources/video_command.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, ini, json.

#ifdef MODULE_CSV_ENABLED
#include "modules/csv/csv_deserializer.h"
#include "modules/csv/csv_serializer.h"
#endif // MODULE_CSV_ENABLED
#ifdef MODULE_INI_ENABLED
#include "modules/ini/ini_serializer.h"
#endif // MODULE_INI_ENABLED
#ifdef MODULE_JSON_ENABLED
#include "modules/json/json_deserializer.h"
#include "modules/json/json_serializer.h"
#endif // MODULE_JSON_ENABLED

namespace TestVideoCommand {

static Ref<VideoCommand> make_command(const StringName &p_name, VideoCommand::Command p_command) {
	Ref<VideoCommand> command;
	command.instantiate();
	command->set_command_name(p_name);
	command->set_command(p_command);
	return command;
}

// Every property differs from its default in one of the commands.
static Ref<VideoCommands> make_list() {
	Ref<VideoCommands> list;
	list.instantiate();
	list->add_command(make_command("skip", VideoCommand::COMMAND_PLAY_NEXT));

	Ref<VideoCommand> credits = make_command("to_credits", VideoCommand::COMMAND_TRANSITION_TO);
	credits->set_stream_path("res://films/credits.webm");
	credits->set_transition_path("res://films/fade_black.tres");
	list->add_command(credits);

	Ref<VideoCommand> voice = make_command("voice_down", VideoCommand::COMMAND_SET_VOLUME);
	voice->set_volume_db(-12.5f);
	voice->set_fade_time(0.5f);
	list->add_command(voice);

	Ref<VideoCommand> other = make_command(StringName(), VideoCommand::COMMAND_PLAY);
	other->set_track_index(2);
	other->set_speed_scale(0.25f);
	other->set_position(7.5f);
	list->add_command(other);
	return list;
}

static void check_same(const TypedArray<VideoCommand> &p_loaded) {
	const TypedArray<VideoCommand> expected = make_list()->get_commands();
	REQUIRE(p_loaded.size() == expected.size());
	for (int i = 0; i < expected.size(); i++) {
		const Ref<VideoCommand> a = expected[i];
		const Ref<VideoCommand> b = p_loaded[i];
		REQUIRE(b.is_valid());
		CHECK(b->get_command_name() == a->get_command_name());
		CHECK(b->get_command() == a->get_command());
		CHECK(b->get_stream_path() == a->get_stream_path());
		CHECK(b->get_transition_path() == a->get_transition_path());
		CHECK(b->get_track_index() == a->get_track_index());
		CHECK(b->get_volume_db() == a->get_volume_db());
		CHECK(b->get_fade_time() == a->get_fade_time());
		CHECK(b->get_speed_scale() == a->get_speed_scale());
		CHECK(b->get_position() == a->get_position());
	}
}

TEST_CASE("[VideoCommand] The defaults and names are those of the class reference") {
	Ref<VideoCommand> command;
	command.instantiate();
	CHECK(command->get_command_name() == StringName());
	CHECK(command->get_command() == VideoCommand::COMMAND_PLAY);
	CHECK(command->get_stream_path().is_empty());
	CHECK(command->get_transition_path().is_empty());
	CHECK(command->get_track_index() == 0);
	CHECK(command->get_volume_db() == 0.0f);
	CHECK(command->get_fade_time() == -1.0f);
	CHECK(command->get_speed_scale() == 1.0f);
	CHECK(command->get_position() == 0.0f);

	// Text files find the names in this hint, saved files hold the numbers.
	PropertyInfo info;
	REQUIRE(ClassDB::get_property_info("VideoCommand", "command", &info));
	const PackedStringArray names = info.hint_string.split(",");
	REQUIRE(names.size() == 14);
	for (int i = 0; i < names.size(); i++) {
		CHECK(VideoCommand::get_command_label(VideoCommand::Command(i)) == names[i]);
	}
	CHECK(VideoCommand::COMMAND_TRANSITION_TO == 13);
	CHECK(VideoCommand::get_command_label(VideoCommand::Command(14)) == "14");

	// A value of a hand-edited file is kept.
	command->set_command(VideoCommand::Command(99));
	CHECK((int)command->get_command() == 99);
}

TEST_CASE("[VideoCommand] REQ-17: A list saves and loads as .tres") {
	const String path = TestUtils::get_temp_path("video_commands.tres");
	REQUIRE(ResourceSaver::save(make_list(), path) == OK);
	const Ref<VideoCommands> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	check_same(loaded->get_commands());
	DirAccess::remove_absolute(path);
}

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[VideoCommand] REQ-17, REQ-18: A list saves and loads as JSON, with the names of the commands") {
	const String path = TestUtils::get_temp_path("video_commands.json");
	REQUIRE(JSONSerializer::serialize_to_file(path, make_list()->get_commands()) == OK);
	TypedArray<VideoCommand> loaded;
	REQUIRE(JSONDeserializer::deserialize_from_file_into(path, loaded) == OK);
	check_same(loaded);
	DirAccess::remove_absolute(path);

	const String text = JSONSerializer::serialize(make_list());
	CHECK(text.contains("\"play_next\""));
	CHECK(text.contains("\"transition_to\""));
	const Ref<VideoCommands> list = JSONDeserializer::deserialize(text, "VideoCommands");
	REQUIRE(list.is_valid());
	check_same(list->get_commands());

	TypedArray<VideoCommand> by_hand;
	REQUIRE(JSONDeserializer::deserialize_into(R"([{"command": "Play Next"}, {"command": 6}])", by_hand) == OK);
	REQUIRE(by_hand.size() == 2);
	CHECK(Ref<VideoCommand>(by_hand[0])->get_command() == VideoCommand::COMMAND_PLAY_NEXT);
	CHECK(Ref<VideoCommand>(by_hand[1])->get_command() == VideoCommand::COMMAND_PLAY_NEXT);
}
#endif // MODULE_JSON_ENABLED

#ifdef MODULE_INI_ENABLED
TEST_CASE("[VideoCommand] REQ-17, REQ-18: A list saves and loads as INI, with the names of the commands") {
	const String text = INISerializer::serialize(make_list());
	CHECK(text.contains("command=play_next\n"));
	const Ref<VideoCommands> list = INIDeserializer::deserialize(text, "VideoCommands");
	REQUIRE(list.is_valid());
	check_same(list->get_commands());

	TypedArray<VideoCommand> by_hand;
	REQUIRE(INIDeserializer::deserialize_into("[0]\ncommand=Play Next\n\n[1]\ncommand=6\n", by_hand) == OK);
	REQUIRE(by_hand.size() == 2);
	CHECK(Ref<VideoCommand>(by_hand[0])->get_command() == VideoCommand::COMMAND_PLAY_NEXT);
	CHECK(Ref<VideoCommand>(by_hand[1])->get_command() == VideoCommand::COMMAND_PLAY_NEXT);
}
#endif // MODULE_INI_ENABLED

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[VideoCommand] REQ-17, REQ-18: A list saves and loads as CSV, one row per command, with the names of the commands") {
	const String path = TestUtils::get_temp_path("video_commands.csv");
	REQUIRE(CSVSerializer::serialize_to_file(path, make_list()->get_commands()) == OK);
	TypedArray<VideoCommand> loaded;
	REQUIRE(CSVDeserializer::deserialize_from_file_into(path, loaded) == OK);
	check_same(loaded);
	DirAccess::remove_absolute(path);

	const String text = CSVSerializer::serialize(make_list()->get_commands());
	CHECK(text.begins_with("command_name,command,"));
	CHECK(text.contains("\nskip,play_next,"));

	// The file of the class reference, with a number and an empty cell.
	TypedArray<VideoCommand> remote;
	REQUIRE(CSVDeserializer::deserialize_into("command_name,command,volume_db\nrestart,Restart Track,\nback,Play Previous,\nskip,6,-3\nend,Finish Track,\n", remote) == OK);
	Ref<VideoCommands> list;
	list.instantiate();
	list->set_commands(remote);
	REQUIRE(list->get_commands().size() == 4);
	CHECK(list->find_command("restart")->get_command() == VideoCommand::COMMAND_RESTART_TRACK);
	CHECK(list->find_command("back")->get_command() == VideoCommand::COMMAND_PLAY_PREVIOUS);
	CHECK(list->find_command("skip")->get_command() == VideoCommand::COMMAND_PLAY_NEXT);
	CHECK(list->find_command("skip")->get_volume_db() == -3.0f);
	CHECK(list->find_command("end")->get_command() == VideoCommand::COMMAND_FINISH_TRACK);
	CHECK(list->find_command("end")->get_volume_db() == 0.0f);
}
#endif // MODULE_CSV_ENABLED

TEST_CASE("[VideoCommand] REQ-19: A command is found by its name") {
	Ref<VideoCommands> list;
	list.instantiate();
	const Ref<VideoCommand> first = make_command("skip", VideoCommand::COMMAND_PLAY_NEXT);
	list->set_commands(TypedArray<VideoCommand>({ Ref<VideoCommand>(), make_command(StringName(), VideoCommand::COMMAND_STOP), first }));
	list->add_command(make_command("skip", VideoCommand::COMMAND_STOP));

	CHECK(list->find_command("skip") == first);
	CHECK(list->find_command("missing").is_null());
	CHECK(list->find_command(StringName()).is_null());

	ERR_PRINT_OFF;
	list->add_command(Ref<VideoCommand>());
	ERR_PRINT_ON;
	CHECK(list->get_commands().size() == 4);
}

#ifdef TOOLS_ENABLED
class EditorHint {
	const bool before = Engine::get_singleton()->is_editor_hint();

public:
	EditorHint() { Engine::get_singleton()->set_editor_hint(true); }
	~EditorHint() { Engine::get_singleton()->set_editor_hint(before); }
};

// The fields that the inspector shows below `command`, in their order. All of them are always saved.
static String get_shown_fields(const Ref<VideoCommand> &p_command) {
	List<PropertyInfo> properties;
	p_command->get_property_list(&properties);
	PackedStringArray shown;
	int count = 0;
	for (const PropertyInfo &property : properties) {
		if (!ClassDB::has_property("VideoCommand", property.name, true)) {
			continue;
		}
		count++;
		const bool is_saved = (property.usage & PROPERTY_USAGE_STORAGE) != 0;
		const bool is_shown_name = property.name == "fade_duration"; // Saved as `fade_time`.
		CHECK_MESSAGE(is_saved == !is_shown_name, property.name);
		if (property.usage & PROPERTY_USAGE_EDITOR) {
			shown.push_back(property.name);
		}
	}
	CHECK(count == 10);
	return String(" ").join(shown);
}

TEST_CASE("[VideoCommand] REQ-20: The inspector shows only the fields that the command uses") {
	// The table of the class reference.
	static const char *expected[] = {
		" stream_path position", // Play.
		"", // Stop.
		"", // Pause.
		"", // Resume.
		"", // Toggle.
		" track_index", // Play Track.
		"", // Play Next.
		"", // Play Previous.
		" volume_db fade_duration", // Set Volume.
		" speed_scale", // Set Speed.
		" position", // Seek.
		"", // Restart Track.
		"", // Finish Track.
		" stream_path transition_path", // Transition To.
	};
	const EditorHint hint;
	Ref<VideoCommand> command;
	command.instantiate();
	for (int i = 0; i < (int)std_size(expected); i++) {
		command->set_command(VideoCommand::Command(i));
		CHECK_MESSAGE(get_shown_fields(command) == String("command_name command") + expected[i], VideoCommand::get_command_label(VideoCommand::Command(i)));
	}
	// A command of a newer engine hides nothing.
	command->set_command(VideoCommand::Command(99));
	CHECK(get_shown_fields(command) == "command_name command stream_path transition_path track_index volume_db fade_duration speed_scale position");
}

TEST_CASE("[VideoCommand] REQ-20: Another command updates the inspector, and hidden values stay saved") {
	const EditorHint hint;
	Ref<VideoCommand> command = make_command("voice_down", VideoCommand::COMMAND_SET_VOLUME);
	command->set_volume_db(-12.5f);

	SIGNAL_WATCH(command.ptr(), "property_list_changed");
	command->set_command(VideoCommand::COMMAND_SET_VOLUME);
	SIGNAL_CHECK_FALSE("property_list_changed");
	command->set_command(VideoCommand::COMMAND_PAUSE);
	Array once;
	once.push_back(Array());
	SIGNAL_CHECK("property_list_changed", once);
	SIGNAL_UNWATCH(command.ptr(), "property_list_changed");
	CHECK(get_shown_fields(command) == "command_name command");

	const String path = TestUtils::get_temp_path("video_command_hidden.tres");
	REQUIRE(ResourceSaver::save(command, path) == OK);
	const Ref<VideoCommand> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_command() == VideoCommand::COMMAND_PAUSE);
	CHECK(loaded->get_volume_db() == -12.5f);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[VideoCommand] The file fields offer films and transitions") {
	const EditorHint hint;
	Ref<VideoCommand> command;
	command.instantiate();
	List<PropertyInfo> properties;
	command->get_property_list(&properties);
	int found = 0;
	for (const PropertyInfo &property : properties) {
		if (property.name == "stream_path" || property.name == "transition_path") {
			CHECK(property.hint == PROPERTY_HINT_FILE);
			CHECK(property.hint_string.split(",").has("*.tres"));
			found++;
		}
	}
	CHECK(found == 2);
}
#endif // TOOLS_ENABLED

} // namespace TestVideoCommand
