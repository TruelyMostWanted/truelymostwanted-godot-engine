/**************************************************************************/
/*  test_audio_command.cpp                                                */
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

TEST_FORCE_LINK(test_audio_command)

#include "core/config/engine.h"
#include "core/io/data_mapper.h"
#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_tree_mapper.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/audio/audio_command.h"
#include "scene/audio/audio_mixer_server.h"
#include "scene/resources/audio/audio_mixer_channel.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"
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

namespace TestAudioCommand {

// Removes all channels and registered commands at the end of a test case, also when a REQUIRE fails.
struct MixerReset {
	~MixerReset() {
		if (AudioMixerServer::get_singleton()) {
			AudioMixerServer::get_singleton()->reset();
		}
		// Stopped playbacks are removed by the audio thread on its next mix step.
		OS::get_singleton()->delay_usec(100000);
	}
};

// Saves a silent 16-bit mono WAV of p_seconds as a .wav file and returns its path (#752).
static String save_wav(const String &p_file, double p_seconds) {
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_mix_rate(44100);
	wav->set_stereo(false);
	Vector<uint8_t> data;
	data.resize(MAX(2, int(p_seconds * 44100.0) * 2));
	memset(data.ptrw(), 0, data.size());
	wav->set_data(data);
	const String path = TestUtils::get_temp_path(p_file);
	CHECK(ResourceSaver::save(wav, path) == OK);
	return path;
}

static Ref<AudioMixerChannel> make_channel(const StringName &p_name) {
	Ref<AudioMixerChannel> channel;
	channel.instantiate();
	channel->set_channel_name(p_name);
	return channel;
}

static Ref<AudioCommand> make_command(const StringName &p_name, AudioCommand::Command p_type, const StringName &p_channel, const String &p_stream_path = String()) {
	Ref<AudioCommand> command;
	command.instantiate();
	command->set_command_name(p_name);
	command->set_command(p_type);
	command->set_channel(p_channel);
	command->set_stream_path(p_stream_path);
	return command;
}

static Ref<AudioCommands> make_mixed_list() {
	Ref<AudioCommands> list;
	list.instantiate();
	Ref<AudioCommand> toggle = make_command("pad_1", AudioCommand::COMMAND_TOGGLE, "board", "res://sounds/horn.wav");
	toggle->set_group("board");
	list->add_command(toggle);
	Ref<AudioCommand> fade = make_command("forest_in", AudioCommand::COMMAND_FADE_IN, "ambience", "res://ambience/forest.ogg");
	fade->set_group("forest");
	fade->set_fade_time(2.5f);
	fade->set_fade_curve(AudioMixerServer::FADE_CURVE_EQUAL_POWER);
	fade->set_loop_mode(AudioCommand::LOOP_MODE_ON);
	list->add_command(fade);
	Ref<AudioCommand> volume = make_command("quiet", AudioCommand::COMMAND_SET_VOLUME, "music");
	volume->set_volume_db(-12.5f);
	volume->set_fade_time(0.0f);
	list->add_command(volume);
	Ref<AudioCommand> jump = make_command("track_3", AudioCommand::COMMAND_SET_QUEUE_INDEX, "music");
	jump->set_queue_index(3);
	jump->set_loop_mode(AudioCommand::LOOP_MODE_OFF);
	list->add_command(jump);
	Ref<AudioCommand> clip = make_command("battle", AudioCommand::COMMAND_SWITCH_TO_CLIP, "music");
	clip->set_clip_name("Battle");
	clip->set_position(1.25f);
	clip->set_pitch_scale(1.5f);
	list->add_command(clip);
	list->add_command(make_command(StringName(), AudioCommand::COMMAND_STOP_ALL, StringName()));
	return list;
}

TEST_CASE("[AudioCommand] Defaults and labels") {
	Ref<AudioCommand> command;
	command.instantiate();
	CHECK(command->get_command_name() == StringName());
	CHECK(command->get_group() == StringName());
	CHECK(command->get_channel() == StringName());
	CHECK(command->get_command() == AudioCommand::COMMAND_PLAY);
	CHECK(command->get_stream_path().is_empty());
	CHECK(command->get_transition_path().is_empty());
	CHECK(command->get_volume_db() == doctest::Approx(0.0));
	CHECK(command->get_pitch_scale() == doctest::Approx(1.0));
	CHECK(command->get_fade_time() == doctest::Approx(-1.0));
	CHECK(command->get_fade_curve() == AudioMixerServer::FADE_CURVE_LINEAR);
	CHECK(command->get_queue_index() == -1);
	CHECK(command->get_position() == doctest::Approx(0.0));
	CHECK(command->get_loop_mode() == AudioCommand::LOOP_MODE_CHANNEL);
	CHECK(command->get_clip_name() == StringName());

	command->set_fade_time(-5.0f);
	CHECK(command->get_fade_time() == doctest::Approx(-1.0));
	command->set_queue_index(-7);
	CHECK(command->get_queue_index() == -1);
	command->set_position(-2.0f);
	CHECK(command->get_position() == doctest::Approx(0.0));

	CHECK(AudioCommand::get_command_label(AudioCommand::COMMAND_PLAY) == "Play");
	CHECK(AudioCommand::get_command_label(AudioCommand::COMMAND_FADE_IN) == "Fade In");
	CHECK(AudioCommand::get_command_label(AudioCommand::COMMAND_STOP_ALL) == "Stop All");
	CHECK(int(AudioCommand::COMMAND_STOP_ALL) == 19); // Saved files keep their numbers.
	CHECK(int(AudioCommand::COMMAND_RESTART_TRACK) == 20);
	CHECK(int(AudioCommand::COMMAND_FINISH_TRACK) == 21);
	CHECK(AudioCommand::get_command_label(AudioCommand::COMMAND_RESTART_TRACK) == "Restart Track");
	CHECK(AudioCommand::get_command_label(AudioCommand::COMMAND_FINISH_TRACK) == "Finish Track");
	CHECK(int(AudioCommand::COMMAND_USE_TRANSITION) == 22);
	CHECK(AudioCommand::get_command_label(AudioCommand::COMMAND_USE_TRANSITION) == "Use Transition");
	CHECK(AudioCommand::get_command_label(AudioCommand::Command(23)) == "23");

	Ref<AudioCommands> list = make_mixed_list();
	CHECK(list->get_commands().size() == 6);
	CHECK(list->find_command("quiet").is_valid());
	CHECK(list->find_command("missing").is_null());
}

#ifdef TOOLS_ENABLED
class EditorHint {
	const bool before = Engine::get_singleton()->is_editor_hint();

public:
	EditorHint() { Engine::get_singleton()->set_editor_hint(true); }
	~EditorHint() { Engine::get_singleton()->set_editor_hint(before); }
};

// The optional fields that the Inspector shows, in the order of the properties.
static String get_shown_fields(const Ref<AudioCommand> &p_command) {
	static const char *fields[] = { "stream_path", "transition_path", "volume_db", "pitch_scale", "fade_duration", "fade_curve", "queue_index", "position", "loop_mode", "clip_name" };
	List<PropertyInfo> properties;
	p_command->get_property_list(&properties);
	PackedStringArray shown;
	int always_shown = 0;
	int stored = 0;
	bool is_older_name_saved = false;
	for (const PropertyInfo &property : properties) {
		if (property.name == "fade_time") { // The older name of `fade_duration`: only for files.
			is_older_name_saved = (property.usage & PROPERTY_USAGE_STORAGE) != 0;
			CHECK_FALSE((property.usage & PROPERTY_USAGE_EDITOR));
		}
		if (property.name == "command_name" || property.name == "group" || property.name == "channel" || property.name == "command") {
			always_shown += (property.usage & PROPERTY_USAGE_EDITOR) ? 1 : 0;
		}
		for (const char *field : fields) {
			if (property.name == field) {
				stored += (property.usage & PROPERTY_USAGE_STORAGE) ? 1 : 0;
				if (property.usage & PROPERTY_USAGE_EDITOR) {
					shown.push_back(field);
				}
			}
		}
	}
	CHECK(always_shown == 4);
	CHECK(stored == 9);
	CHECK(is_older_name_saved);
	return String(" ").join(shown);
}

TEST_CASE("[AudioCommand] REQ-20, REQ-37: The Inspector shows only the fields that the command uses") {
	// The table "Properties per command" of the class reference.
	static const char *expected[] = {
		"stream_path position loop_mode", // Play.
		"fade_duration", // Stop.
		"", // Pause.
		"", // Resume.
		"stream_path fade_duration position loop_mode", // Toggle.
		"stream_path queue_index", // Enqueue.
		"queue_index", // Dequeue.
		"", // Clear.
		"fade_duration queue_index loop_mode", // Set Queue Index.
		"fade_duration loop_mode", // Play Next.
		"fade_duration loop_mode", // Play Previous.
		"stream_path fade_duration fade_curve loop_mode", // Fade In.
		"fade_duration fade_curve", // Fade Out.
		"stream_path fade_duration fade_curve loop_mode", // Cross Fade.
		"volume_db fade_duration", // Set Volume.
		"pitch_scale", // Set Pitch.
		"position", // Seek.
		"stream_path volume_db pitch_scale", // Play One Shot.
		"clip_name", // Switch To Clip.
		"fade_duration", // Stop All.
		"loop_mode", // Restart Track.
		"fade_duration loop_mode", // Finish Track.
		"stream_path transition_path", // Use Transition.
	};
	const EditorHint hint;
	Ref<AudioCommand> command;
	command.instantiate();
	for (int i = 0; i < (int)std_size(expected); i++) {
		command->set_command(AudioCommand::Command(i));
		CHECK_MESSAGE(get_shown_fields(command) == expected[i], AudioCommand::get_command_label(AudioCommand::Command(i)));
	}
	// A command of a newer engine hides nothing.
	command->set_command(AudioCommand::Command(99));
	CHECK(get_shown_fields(command) == "stream_path transition_path volume_db pitch_scale fade_duration fade_curve queue_index position loop_mode clip_name");
}

TEST_CASE("[AudioCommand] REQ-20: The Inspector updates only for another command, and hidden values stay saved") {
	const EditorHint hint;
	Ref<AudioCommand> command = make_command("down", AudioCommand::COMMAND_SET_VOLUME, "Radio");
	command->set_volume_db(-12.5f);

	SIGNAL_WATCH(command.ptr(), "property_list_changed");
	command->set_command(AudioCommand::COMMAND_SET_VOLUME);
	SIGNAL_CHECK_FALSE("property_list_changed");
	command->set_command(AudioCommand::COMMAND_PAUSE);
	Array once;
	once.push_back(Array());
	SIGNAL_CHECK("property_list_changed", once);
	SIGNAL_UNWATCH(command.ptr(), "property_list_changed");
	CHECK(get_shown_fields(command).is_empty());

	const String path = TestUtils::get_temp_path("audio_command_hidden.tres");
	REQUIRE(ResourceSaver::save(command, path) == OK);
	const Ref<AudioCommand> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_command() == AudioCommand::COMMAND_PAUSE);
	CHECK(loaded->get_volume_db() == doctest::Approx(-12.5));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[AudioCommand] REQ-37: A hidden transition path stays saved") {
	const EditorHint hint;
	const Ref<AudioCommand> command = make_command("rock", AudioCommand::COMMAND_USE_TRANSITION, "Radio", "res://rock.ogg");
	command->set_transition_path("res://change.tres");
	command->set_command(AudioCommand::COMMAND_PAUSE);
	CHECK(get_shown_fields(command).is_empty());
	const String path = TestUtils::get_temp_path("audio_command_hidden_transition.tres");
	REQUIRE(ResourceSaver::save(command, path) == OK);
	const Ref<AudioCommand> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	DirAccess::remove_absolute(path);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_transition_path() == "res://change.tres");
}

TEST_CASE("[AudioCommand] REQ-37: Each file dialog offers only the endings of its type") {
	const EditorHint hint;
	Ref<AudioCommand> command;
	command.instantiate();
	List<PropertyInfo> properties;
	command->get_property_list(&properties);
	PackedStringArray stream_filters;
	PackedStringArray transition_filters;
	for (const PropertyInfo &property : properties) {
		if (property.name == "stream_path") {
			CHECK(property.hint == PROPERTY_HINT_FILE);
			stream_filters = property.hint_string.split(",");
		} else if (property.name == "transition_path") {
			CHECK(property.hint == PROPERTY_HINT_FILE);
			transition_filters = property.hint_string.split(",");
		}
	}
	// The endings of ogg, wav and mp3 come from the importers of the editor, which a unit test does not start.
	for (const char *ending : { "*.tres", "*.res", "*.sample" }) {
		CHECK_MESSAGE(stream_filters.has(ending), ending);
	}
	CHECK_FALSE(stream_filters.has("*.tscn"));
	CHECK_FALSE(stream_filters.has("*.png"));
	CHECK(transition_filters.size() == 2);
	CHECK(transition_filters.has("*.tres"));
	CHECK(transition_filters.has("*.res"));
}
#endif // TOOLS_ENABLED

TEST_CASE("[AudioCommand] Registering, collisions and unregistering") {
	MixerReset reset;
	AudioMixerServer *mixer = AudioMixerServer::get_singleton();
	REQUIRE(mixer != nullptr);

	Ref<AudioCommands> base;
	base.instantiate();
	Ref<AudioCommand> base_stop = make_command("stop_music", AudioCommand::COMMAND_STOP, "music");
	base->add_command(base_stop);
	base->add_command(make_command("next_track", AudioCommand::COMMAND_PLAY_NEXT, "music"));
	base->add_command(make_command(StringName(), AudioCommand::COMMAND_STOP, "ambience"));
	CHECK(mixer->register_commands(base) == OK);
	CHECK(mixer->has_command("stop_music"));
	CHECK(mixer->has_command("next_track"));
	PackedStringArray names = mixer->get_command_names();
	REQUIRE(names.size() == 2);
	CHECK(names[0] == "stop_music");
	CHECK(names[1] == "next_track");

	// Registering the same list again changes nothing.
	CHECK(mixer->register_commands(base) == OK);
	CHECK(mixer->get_command_names().size() == 2);

	// The last registered command with a name wins.
	Ref<AudioCommands> mod;
	mod.instantiate();
	Ref<AudioCommand> mod_stop = make_command("stop_music", AudioCommand::COMMAND_FADE_OUT, "music");
	mod->add_command(mod_stop);
	ERR_PRINT_OFF;
	CHECK(mixer->register_commands(mod) == OK);
	ERR_PRINT_ON;
	CHECK(mixer->get_command_names().size() == 2);

	mixer->unregister_commands(mod);
	CHECK_FALSE(mixer->has_command("stop_music"));
	CHECK(mixer->has_command("next_track"));
	mixer->unregister_commands(base);
	CHECK(mixer->get_command_names().is_empty());

	ERR_PRINT_OFF;
	CHECK(mixer->execute_named("stop_music") == ERR_DOES_NOT_EXIST);
	CHECK(mixer->execute_group("nothing") == ERR_DOES_NOT_EXIST);
	CHECK(mixer->register_commands(Ref<AudioCommands>()) == ERR_INVALID_PARAMETER);
	CHECK(mixer->execute(Ref<AudioCommand>()) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}

TEST_CASE("[Audio][AudioCommand] Queue commands without playback") {
	MixerReset reset;
	AudioMixerServer *mixer = AudioMixerServer::get_singleton();
	REQUIRE(mixer != nullptr);
	mixer->add_channel(make_channel("music"));
	const String track_a = save_wav("audio_command_track_a.wav", 1.0);
	const String track_b = save_wav("audio_command_track_b.wav", 1.0);

	Ref<AudioCommand> enqueue = make_command("add", AudioCommand::COMMAND_ENQUEUE, "music", track_a);
	CHECK(mixer->execute(enqueue) == OK);
	enqueue->set_stream_path(track_b);
	enqueue->set_queue_index(0);
	CHECK(mixer->execute(enqueue) == OK);
	PackedStringArray queue = mixer->get_queue("music");
	REQUIRE(queue.size() == 2);
	CHECK(queue[0] == track_b);
	CHECK(queue[1] == track_a);

	Ref<AudioCommand> dequeue = make_command("remove", AudioCommand::COMMAND_DEQUEUE, "music");
	dequeue->set_queue_index(5);
	ERR_PRINT_OFF;
	CHECK(mixer->execute(dequeue) == ERR_PARAMETER_RANGE_ERROR);
	enqueue->set_stream_path(TestUtils::get_temp_path("audio_command_missing.tres"));
	CHECK(mixer->execute(enqueue) == ERR_FILE_NOT_FOUND);
	enqueue->set_stream_path(String());
	CHECK(mixer->execute(enqueue) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(mixer->get_queue("music").size() == 2);
	dequeue->set_queue_index(-1); // The last entry.
	CHECK(mixer->execute(dequeue) == OK);
	CHECK(mixer->get_queue("music").size() == 1);

	CHECK(mixer->execute(make_command("clear", AudioCommand::COMMAND_CLEAR, "music")) == OK);
	CHECK(mixer->get_queue("music").is_empty());
	ERR_PRINT_OFF;
	CHECK(mixer->execute(make_command("next", AudioCommand::COMMAND_PLAY_NEXT, "music")) == ERR_DOES_NOT_EXIST);
	ERR_PRINT_ON;

	DirAccess::remove_absolute(track_a);
	DirAccess::remove_absolute(track_b);
}

TEST_CASE("[Audio][AudioCommand] A failed Set Queue Index keeps the loop of the channel") {
	MixerReset reset;
	AudioMixerServer *mixer = AudioMixerServer::get_singleton();
	REQUIRE(mixer != nullptr);
	const Ref<AudioMixerChannel> channel = make_channel("music");
	mixer->add_channel(channel);
	const String track = save_wav("audio_command_keeps_loop.wav", 1.0);
	mixer->enqueue("music", track);
	mixer->enqueue("music", track);

	const Ref<AudioCommand> jump = make_command("jump", AudioCommand::COMMAND_SET_QUEUE_INDEX, "music");
	for (const bool loops : { false, true }) {
		channel->set_loop_current_entry(loops);
		jump->set_loop_mode(loops ? AudioCommand::LOOP_MODE_OFF : AudioCommand::LOOP_MODE_ON);
		for (const int index : { -1, 2 }) {
			jump->set_queue_index(index);
			ERR_PRINT_OFF;
			CHECK(mixer->execute(jump) == ERR_PARAMETER_RANGE_ERROR);
			ERR_PRINT_ON;
			CHECK(channel->is_loop_current_entry() == loops);
		}
		jump->set_queue_index(1);
		CHECK(mixer->execute(jump) == OK);
		CHECK(channel->is_loop_current_entry() != loops);
	}
	DirAccess::remove_absolute(track);
}

// The 20 commands that existed before 0.4.0, one of each.
static Ref<AudioCommands> make_old_list() {
	Ref<AudioCommands> list;
	list.instantiate();
	for (int i = 0; i <= (int)AudioCommand::COMMAND_STOP_ALL; i++) {
		const Ref<AudioCommand> command = make_command(vformat("c%d", i), AudioCommand::Command(i), "music");
		command->set_queue_index(i);
		command->set_fade_time(0.5f);
		list->add_command(command);
	}
	return list;
}

static void check_old_list(const TypedArray<AudioCommand> &p_loaded, const String &p_format) {
	REQUIRE_MESSAGE(p_loaded.size() == 20, p_format);
	for (int i = 0; i < 20; i++) {
		const Ref<AudioCommand> command = p_loaded[i];
		REQUIRE_MESSAGE(command.is_valid(), p_format);
		CHECK_MESSAGE((int)command->get_command() == i, p_format);
		CHECK_MESSAGE(command->get_command_name() == StringName(vformat("c%d", i)), p_format);
		CHECK_MESSAGE(command->get_channel() == StringName("music"), p_format);
		CHECK_MESSAGE(command->get_queue_index() == i, p_format);
		CHECK_MESSAGE(command->get_fade_time() == doctest::Approx(0.5), p_format);
	}
}

#if defined(MODULE_CSV_ENABLED) || defined(MODULE_INI_ENABLED) || defined(MODULE_JSON_ENABLED)
// A list written by hand: "Play Next" once by the name of the inspector and once by its number.
static void check_old_text(const TypedArray<AudioCommand> &p_loaded, const String &p_format) {
	REQUIRE_MESSAGE(p_loaded.size() == 2, p_format);
	for (int i = 0; i < 2; i++) {
		const Ref<AudioCommand> command = p_loaded[i];
		REQUIRE_MESSAGE(command.is_valid(), p_format);
		CHECK_MESSAGE(command->get_command() == AudioCommand::COMMAND_PLAY_NEXT, p_format);
		CHECK_MESSAGE(command->get_command_name() == StringName(i == 0 ? "by_name" : "by_number"), p_format);
		CHECK_MESSAGE(command->get_channel() == StringName("music"), p_format);
	}
}
#endif // defined(MODULE_CSV_ENABLED) || defined(MODULE_INI_ENABLED) || defined(MODULE_JSON_ENABLED)

TEST_CASE("[AudioCommand] REQ-9: Command lists of older versions load in every format") {
	const Ref<AudioCommands> list = make_old_list();
	{
		const String path = TestUtils::get_temp_path("audio_command_old.tres");
		REQUIRE(ResourceSaver::save(list, path) == OK);
		const Ref<AudioCommands> loaded = ResourceLoader::load(path, "AudioCommands", ResourceFormatLoader::CACHE_MODE_IGNORE);
		DirAccess::remove_absolute(path);
		REQUIRE(loaded.is_valid());
		check_old_list(loaded->get_commands(), "tres");
	}
#ifdef MODULE_JSON_ENABLED
	{
		const String path = TestUtils::get_temp_path("audio_command_old.json");
		REQUIRE(JSONSerializer::serialize_to_file(path, list) == OK);
		const Ref<AudioCommands> loaded = JSONDeserializer::deserialize_from_file(path, "AudioCommands");
		DirAccess::remove_absolute(path);
		REQUIRE(loaded.is_valid());
		check_old_list(loaded->get_commands(), "json");

		const Ref<AudioCommands> old = JSONDeserializer::deserialize(R"({"commands": [{"command_name": "by_name", "channel": "music", "command": "Play Next"}, {"command_name": "by_number", "channel": "music", "command": 9}]})", "AudioCommands");
		REQUIRE(old.is_valid());
		check_old_text(old->get_commands(), "json");
	}
#endif // MODULE_JSON_ENABLED
#ifdef MODULE_INI_ENABLED
	{
		const String path = TestUtils::get_temp_path("audio_command_old.ini");
		REQUIRE(INISerializer::serialize_to_file(path, list) == OK);
		const Ref<AudioCommands> loaded = INIDeserializer::deserialize_from_file(path, "AudioCommands");
		DirAccess::remove_absolute(path);
		REQUIRE(loaded.is_valid());
		check_old_list(loaded->get_commands(), "ini");

		TypedArray<AudioCommand> old;
		REQUIRE(INIDeserializer::deserialize_into("[0]\ncommand_name=by_name\nchannel=music\ncommand=Play Next\n\n[1]\ncommand_name=by_number\nchannel=music\ncommand=9\n", old) == OK);
		check_old_text(old, "ini");
	}
#endif // MODULE_INI_ENABLED
#ifdef MODULE_CSV_ENABLED
	{
		// One row per command, so the file holds the commands and not the list around them.
		const String path = TestUtils::get_temp_path("audio_command_old.csv");
		REQUIRE(CSVSerializer::serialize_to_file(path, list->get_commands()) == OK);
		TypedArray<AudioCommand> loaded;
		REQUIRE(CSVDeserializer::deserialize_from_file_into(path, loaded) == OK);
		DirAccess::remove_absolute(path);
		check_old_list(loaded, "csv");

		TypedArray<AudioCommand> old;
		REQUIRE(CSVDeserializer::deserialize_into("command_name,channel,command\nby_name,music,Play Next\nby_number,music,9\n", old) == OK);
		check_old_text(old, "csv");
	}
#endif // MODULE_CSV_ENABLED

	// A file as 0.3 wrote it, with a number.
	const String path = TestUtils::get_temp_path("audio_command_old_numbers.tres");
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("[gd_resource type=\"AudioCommands\" format=3]\n\n[sub_resource type=\"AudioCommand\" id=\"1\"]\ncommand_name = &\"next\"\nchannel = &\"music\"\ncommand = 9\n\n[resource]\ncommands = [SubResource(\"1\")]\n");
	file.unref();
	const Ref<AudioCommands> old = ResourceLoader::load(path, "AudioCommands", ResourceFormatLoader::CACHE_MODE_IGNORE);
	DirAccess::remove_absolute(path);
	REQUIRE(old.is_valid());
	REQUIRE(old->find_command("next").is_valid());
	CHECK(old->find_command("next")->get_command() == AudioCommand::COMMAND_PLAY_NEXT);
}

#if defined(MODULE_CSV_ENABLED) || defined(MODULE_INI_ENABLED) || defined(MODULE_JSON_ENABLED)
// The new commands as REQ-10 wants them: written by name, and read by that name, by the name of the inspector and by number.
static void check_track_commands(const TypedArray<AudioCommand> &p_loaded, const String &p_text) {
	REQUIRE_MESSAGE(p_loaded.size() == 2, p_text);
	const Ref<AudioCommand> restart = p_loaded[0];
	const Ref<AudioCommand> finish = p_loaded[1];
	REQUIRE_MESSAGE(restart.is_valid(), p_text);
	REQUIRE_MESSAGE(finish.is_valid(), p_text);
	CHECK_MESSAGE(restart->get_command_name() == StringName("restart"), p_text);
	CHECK_MESSAGE(restart->get_command() == AudioCommand::COMMAND_RESTART_TRACK, p_text);
	CHECK_MESSAGE(finish->get_command_name() == StringName("finish"), p_text);
	CHECK_MESSAGE(finish->get_command() == AudioCommand::COMMAND_FINISH_TRACK, p_text);
}

static Ref<AudioCommands> make_track_list() {
	Ref<AudioCommands> list;
	list.instantiate();
	list->add_command(make_command("restart", AudioCommand::COMMAND_RESTART_TRACK, "Radio"));
	list->add_command(make_command("finish", AudioCommand::COMMAND_FINISH_TRACK, "Radio"));
	return list;
}
#endif // defined(MODULE_CSV_ENABLED) || defined(MODULE_INI_ENABLED) || defined(MODULE_JSON_ENABLED)

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[AudioCommand] REQ-10: JSON writes the track commands by their names and reads names and numbers") {
	const String text = JSONSerializer::serialize(make_track_list());
	REQUIRE(text.contains("\"restart_track\""));
	REQUIRE(text.contains("\"finish_track\""));
	for (const String &saved : { text, text.replace("\"restart_track\"", "\"Restart Track\"").replace("\"finish_track\"", "\"Finish Track\""), text.replace("\"restart_track\"", "20").replace("\"finish_track\"", "21") }) {
		const Ref<AudioCommands> loaded = JSONDeserializer::deserialize(saved, "AudioCommands");
		REQUIRE_MESSAGE(loaded.is_valid(), saved);
		check_track_commands(loaded->get_commands(), saved);
	}
}
#endif // MODULE_JSON_ENABLED

#ifdef MODULE_INI_ENABLED
TEST_CASE("[AudioCommand] REQ-10: INI writes the track commands by their names and reads names and numbers") {
	const String text = INISerializer::serialize(make_track_list());
	REQUIRE(text.contains("command=restart_track\n"));
	REQUIRE(text.contains("command=finish_track\n"));
	for (const String &saved : { text, text.replace("restart_track", "Restart Track").replace("finish_track", "Finish Track"), text.replace("restart_track", "20").replace("finish_track", "21") }) {
		const Ref<AudioCommands> loaded = INIDeserializer::deserialize(saved, "AudioCommands");
		REQUIRE_MESSAGE(loaded.is_valid(), saved);
		check_track_commands(loaded->get_commands(), saved);
	}
}
#endif // MODULE_INI_ENABLED

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[AudioCommand] REQ-10: Text files write the track commands by their names and read names and numbers") {
	const String path = TestUtils::get_temp_path("audio_command_tracks.csv");
	REQUIRE(CSVSerializer::serialize_to_file(path, make_track_list()->get_commands()) == OK);
	const String text = FileAccess::get_file_as_string(path);
	REQUIRE(text.contains("restart_track"));
	REQUIRE(text.contains("finish_track"));
	for (const String &saved : { text, text.replace("restart_track", "Restart Track").replace("finish_track", "Finish Track"), text.replace("restart_track", "20").replace("finish_track", "21") }) {
		{
			Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(file.is_valid());
			file->store_string(saved);
		}
		TypedArray<AudioCommand> loaded;
		REQUIRE(CSVDeserializer::deserialize_from_file_into(path, loaded) == OK);
		check_track_commands(loaded, saved);
	}
	DirAccess::remove_absolute(path);
}
#endif // MODULE_CSV_ENABLED

static Ref<AudioCommands> make_use_list() {
	Ref<AudioCommands> list;
	list.instantiate();
	const Ref<AudioCommand> use = make_command("rock", AudioCommand::COMMAND_USE_TRANSITION, "Radio", "res://rock.tres");
	use->set_transition_path("res://change.tres");
	list->add_command(use);
	return list;
}

static void check_use_list(const TypedArray<AudioCommand> &p_loaded, const String &p_text) {
	REQUIRE_MESSAGE(p_loaded.size() == 1, p_text);
	const Ref<AudioCommand> use = p_loaded[0];
	REQUIRE_MESSAGE(use.is_valid(), p_text);
	CHECK_MESSAGE(use->get_command() == AudioCommand::COMMAND_USE_TRANSITION, p_text);
	CHECK_MESSAGE(use->get_command_name() == StringName("rock"), p_text);
	CHECK_MESSAGE(use->get_stream_path() == "res://rock.tres", p_text);
	CHECK_MESSAGE(use->get_transition_path() == "res://change.tres", p_text);
}

TEST_CASE("[AudioCommand] REQ-34, REQ-35: Every format saves Use Transition with its file, and reads names and the number") {
	const Ref<AudioCommands> list = make_use_list();
	{
		const String path = TestUtils::get_temp_path("audio_command_use.tres");
		REQUIRE(ResourceSaver::save(list, path) == OK);
		const Ref<AudioCommands> loaded = ResourceLoader::load(path, "AudioCommands", ResourceFormatLoader::CACHE_MODE_IGNORE);
		DirAccess::remove_absolute(path);
		REQUIRE(loaded.is_valid());
		check_use_list(loaded->get_commands(), "tres");
	}
#ifdef MODULE_JSON_ENABLED
	{
		const String text = JSONSerializer::serialize(list);
		REQUIRE(text.contains("\"use_transition\""));
		CHECK(text.contains("\"transition_path\""));
		for (const String &saved : { text, text.replace("\"use_transition\"", "\"Use Transition\""), text.replace("\"use_transition\"", "22") }) {
			const Ref<AudioCommands> loaded = JSONDeserializer::deserialize(saved, "AudioCommands");
			REQUIRE_MESSAGE(loaded.is_valid(), saved);
			check_use_list(loaded->get_commands(), saved);
		}
	}
#endif // MODULE_JSON_ENABLED
#ifdef MODULE_INI_ENABLED
	{
		const String text = INISerializer::serialize(list);
		REQUIRE(text.contains("command=use_transition\n"));
		CHECK(text.contains("transition_path="));
		for (const String &saved : { text, text.replace("use_transition", "Use Transition"), text.replace("use_transition", "22") }) {
			const Ref<AudioCommands> loaded = INIDeserializer::deserialize(saved, "AudioCommands");
			REQUIRE_MESSAGE(loaded.is_valid(), saved);
			check_use_list(loaded->get_commands(), saved);
		}
	}
#endif // MODULE_INI_ENABLED
#ifdef MODULE_CSV_ENABLED
	{
		const String path = TestUtils::get_temp_path("audio_command_use.csv");
		REQUIRE(CSVSerializer::serialize_to_file(path, list->get_commands()) == OK);
		const String text = FileAccess::get_file_as_string(path);
		DirAccess::remove_absolute(path);
		REQUIRE(text.contains("use_transition"));
		CHECK(text.contains("transition_path"));
		for (const String &saved : { text, text.replace("use_transition", "Use Transition"), text.replace("use_transition", "22") }) {
			TypedArray<AudioCommand> loaded;
			REQUIRE(CSVDeserializer::deserialize_into(saved, loaded) == OK);
			check_use_list(loaded, saved);
		}
	}
#endif // MODULE_CSV_ENABLED
}

#if defined(MODULE_CSV_ENABLED) || defined(MODULE_INI_ENABLED) || defined(MODULE_JSON_ENABLED)
// The names of the commands 0 to 21, as files from before "Use Transition" know them.
static void check_old_numbers(const TypedArray<AudioCommand> &p_loaded, const String &p_format) {
	static const char *names[] = { "Play", "Stop", "Pause", "Resume", "Toggle", "Enqueue", "Dequeue", "Clear", "Set Queue Index", "Play Next", "Play Previous", "Fade In", "Fade Out", "Cross Fade", "Set Volume", "Set Pitch", "Seek", "Play One Shot", "Switch To Clip", "Stop All", "Restart Track", "Finish Track" };
	REQUIRE_MESSAGE(p_loaded.size() == (int)std_size(names), p_format);
	for (int i = 0; i < p_loaded.size(); i++) {
		const Ref<AudioCommand> command = p_loaded[i];
		REQUIRE_MESSAGE(command.is_valid(), p_format);
		CHECK_MESSAGE(AudioCommand::get_command_label(command->get_command()) == names[i], p_format);
		CHECK_MESSAGE(command->get_channel() == StringName("music"), p_format);
		CHECK_MESSAGE(command->get_transition_path().is_empty(), p_format);
	}
}

TEST_CASE("[AudioCommand] REQ-36: Lists without transition_path load, and the numbers 0 to 21 keep their commands") {
	PackedStringArray json;
	String ini;
	String csv = "channel,command\n";
	for (int i = 0; i < 22; i++) {
		json.push_back(vformat("{\"channel\": \"music\", \"command\": %d}", i));
		ini += vformat("[%d]\nchannel=music\ncommand=%d\n\n", i, i);
		csv += vformat("music,%d\n", i);
	}
#ifdef MODULE_JSON_ENABLED
	{
		const Ref<AudioCommands> loaded = JSONDeserializer::deserialize("{\"commands\": [" + String(", ").join(json) + "]}", "AudioCommands");
		REQUIRE(loaded.is_valid());
		check_old_numbers(loaded->get_commands(), "json");
	}
#endif // MODULE_JSON_ENABLED
#ifdef MODULE_INI_ENABLED
	{
		TypedArray<AudioCommand> loaded;
		REQUIRE(INIDeserializer::deserialize_into(ini, loaded) == OK);
		check_old_numbers(loaded, "ini");
	}
#endif // MODULE_INI_ENABLED
#ifdef MODULE_CSV_ENABLED
	{
		TypedArray<AudioCommand> loaded;
		REQUIRE(CSVDeserializer::deserialize_into(csv, loaded) == OK);
		check_old_numbers(loaded, "csv");
	}
#endif // MODULE_CSV_ENABLED
}
#endif // defined(MODULE_CSV_ENABLED) || defined(MODULE_INI_ENABLED) || defined(MODULE_JSON_ENABLED)

TEST_CASE("[Audio][AudioCommand] A soundboard of five toggles") {
	MixerReset reset;
	AudioMixerServer *mixer = AudioMixerServer::get_singleton();
	REQUIRE(mixer != nullptr);

	Ref<AudioCommands> board;
	board.instantiate();
	LocalVector<String> paths;
	for (int i = 0; i < 5; i++) {
		const StringName pad = vformat("pad_%d", i + 1);
		mixer->add_channel(make_channel(pad));
		paths.push_back(save_wav(vformat("audio_command_pad_%d.wav", i + 1), 10.0));
		board->add_command(make_command(pad, AudioCommand::COMMAND_TOGGLE, pad, paths[i]));
	}
	CHECK(board->preload_streams() == OK);
	CHECK(board->get_preloaded_stream_count() == 5);
	CHECK(mixer->register_commands(board) == OK);
	CHECK(mixer->get_command_names().size() == 5);

	SIGNAL_WATCH(mixer, "command_executed");
	CHECK(mixer->execute_named("pad_2") == OK);
	CHECK(mixer->is_playing("pad_2"));
	CHECK_FALSE(mixer->is_playing("pad_1"));
	Array executed;
	Array args;
	args.push_back(StringName("pad_2"));
	args.push_back(board->find_command("pad_2"));
	executed.push_back(args);
	SIGNAL_CHECK("command_executed", executed);
	SIGNAL_UNWATCH(mixer, "command_executed");

	CHECK(mixer->execute_named("pad_4") == OK);
	CHECK(mixer->is_playing("pad_4"));
	CHECK(mixer->is_playing("pad_2"));

	// The second press stops the pad; fade_time -1 uses the channel default (0).
	CHECK(mixer->execute_named("pad_2") == OK);
	CHECK_FALSE(mixer->is_playing("pad_2"));
	CHECK(mixer->is_playing("pad_4"));
	CHECK(mixer->execute_named("pad_2") == OK);
	CHECK(mixer->is_playing("pad_2"));

	board->clear_preloaded_streams();
	CHECK(board->get_preloaded_stream_count() == 0);
	mixer->stop_all();
	for (const String &path : paths) {
		DirAccess::remove_absolute(path);
	}
}

TEST_CASE("[Audio][AudioCommand] A group starts all ambience commands") {
	MixerReset reset;
	AudioMixerServer *mixer = AudioMixerServer::get_singleton();
	REQUIRE(mixer != nullptr);
	const String birds_path = save_wav("audio_command_birds.wav", 10.0);
	const String wind_path = save_wav("audio_command_wind.wav", 10.0);

	Ref<AudioCommands> ambience;
	ambience.instantiate();
	const char *forest_channels[] = { "birds", "wind", "river" };
	for (const char *channel_name : forest_channels) {
		mixer->add_channel(make_channel(channel_name));
		Ref<AudioCommand> command = make_command(StringName(), AudioCommand::COMMAND_PLAY, channel_name, String(channel_name) == "birds" ? birds_path : wind_path);
		command->set_group("forest");
		command->set_loop_mode(AudioCommand::LOOP_MODE_ON);
		ambience->add_command(command);
	}
	mixer->add_channel(make_channel("traffic"));
	Ref<AudioCommand> city = make_command("city", AudioCommand::COMMAND_PLAY, "traffic", wind_path);
	city->set_group("city");
	ambience->add_command(city);
	CHECK(mixer->register_commands(ambience) == OK);

	CHECK(mixer->execute_group("forest") == OK);
	CHECK(mixer->is_playing("birds"));
	CHECK(mixer->is_playing("wind"));
	CHECK(mixer->is_playing("river"));
	CHECK_FALSE(mixer->is_playing("traffic"));
	CHECK(mixer->get_channel("birds")->is_loop_current_entry());

	// The whole list at once.
	Ref<AudioCommands> stop_all;
	stop_all.instantiate();
	Ref<AudioCommand> stop = make_command(StringName(), AudioCommand::COMMAND_STOP_ALL, StringName());
	stop->set_fade_time(0.0f);
	stop_all->add_command(stop);
	CHECK(mixer->execute_commands(stop_all) == OK);
	CHECK_FALSE(mixer->is_playing("birds"));

	DirAccess::remove_absolute(birds_path);
	DirAccess::remove_absolute(wind_path);
}

static void clear_list_of_command(const StringName &p_name, const Ref<AudioCommand> &p_command, const Ref<AudioCommands> &p_list) {
	p_list->get_commands().clear();
}

TEST_CASE("[Audio][AudioCommand] A handler that changes the list does not change the run") {
	MixerReset reset;
	AudioMixerServer *mixer = AudioMixerServer::get_singleton();
	REQUIRE(mixer != nullptr);
	mixer->add_channel(make_channel("music"));
	mixer->add_channel(make_channel("sfx"));
	Ref<AudioCommands> list;
	list.instantiate();
	for (const char *channel_name : { "music", "sfx" }) {
		const Ref<AudioCommand> volume = make_command(StringName(), AudioCommand::COMMAND_SET_VOLUME, channel_name);
		volume->set_volume_db(-6.0f);
		list->add_command(volume);
	}
	mixer->connect("command_executed", callable_mp_static(&clear_list_of_command).bind(list), Object::CONNECT_ONE_SHOT);
	CHECK(mixer->execute_commands(list) == OK);
	CHECK(list->get_commands().is_empty());
	CHECK(mixer->get_channel_volume_db("sfx") == doctest::Approx(-6.0));
}

TEST_CASE("[Audio][AudioCommand] An invalid command fails alone") {
	MixerReset reset;
	AudioMixerServer *mixer = AudioMixerServer::get_singleton();
	REQUIRE(mixer != nullptr);
	mixer->add_channel(make_channel("music"));
	mixer->add_channel(make_channel("sfx"));
	const String song = save_wav("audio_command_song.wav", 10.0);
	CHECK(mixer->execute(make_command("song", AudioCommand::COMMAND_PLAY, "music", song)) == OK);
	REQUIRE(mixer->is_playing("music"));

	ERR_PRINT_OFF;
	CHECK(mixer->execute(make_command("ghost", AudioCommand::COMMAND_PLAY, "ghost", song)) == ERR_DOES_NOT_EXIST);
	CHECK(mixer->execute(make_command("missing", AudioCommand::COMMAND_PLAY, "sfx", TestUtils::get_temp_path("audio_command_nothing.tres"))) == ERR_FILE_NOT_FOUND);
	CHECK(mixer->execute(make_command("no_channel", AudioCommand::COMMAND_STOP, StringName())) == ERR_INVALID_PARAMETER);
	CHECK(mixer->execute(make_command("one_shot", AudioCommand::COMMAND_PLAY_ONE_SHOT, "sfx")) == ERR_INVALID_PARAMETER);
	CHECK(mixer->execute(make_command("seek", AudioCommand::COMMAND_SEEK, "sfx")) == ERR_UNAVAILABLE);
	CHECK(mixer->execute(make_command("clip", AudioCommand::COMMAND_SWITCH_TO_CLIP, "music")) == ERR_INVALID_PARAMETER);
	Ref<AudioCommand> clip = make_command("clip", AudioCommand::COMMAND_SWITCH_TO_CLIP, "music");
	clip->set_clip_name("Battle");
	CHECK(mixer->execute(clip) == ERR_UNAVAILABLE); // A WAV is not an AudioStreamInteractive.
	Ref<AudioCommand> pitch = make_command("pitch", AudioCommand::COMMAND_SET_PITCH, "music");
	pitch->set_pitch_scale(0.0f);
	CHECK(mixer->execute(pitch) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;

	// Nothing of the failed commands reached the channels.
	CHECK(mixer->is_playing("music"));
	CHECK_FALSE(mixer->is_playing("sfx"));
	CHECK(mixer->get_channel_pitch_scale("music") == doctest::Approx(1.0));

	// Mixing commands on the playing channel.
	Ref<AudioCommand> volume = make_command("volume", AudioCommand::COMMAND_SET_VOLUME, "music");
	volume->set_volume_db(-6.0f);
	CHECK(mixer->execute(volume) == OK);
	CHECK(mixer->get_channel_volume_db("music") == doctest::Approx(-6.0));
	Ref<AudioCommand> fade_out = make_command("out", AudioCommand::COMMAND_FADE_OUT, "music");
	fade_out->set_fade_time(1.0f);
	CHECK(mixer->execute(fade_out) == OK);
	CHECK(mixer->is_fading("music"));
	mixer->process(2.0);
	CHECK_FALSE(mixer->is_playing("music"));

	DirAccess::remove_absolute(song);
}

// The value of `fade_duration`, whose stored name is `fade_time`, after a read of `p_values` (#3394).
static float read_fade(const Dictionary &p_values, int p_warnings) {
	const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values(p_values, "AudioCommand");
	int warnings = 0;
	for (const String &warning : result->get_warnings()) {
		warnings += warning.contains("fade_duration") ? 1 : 0;
	}
	CHECK(warnings == p_warnings);
	const Ref<AudioCommand> command = result->get_value();
	REQUIRE(command.is_valid());
	return command->get_fade_time();
}

TEST_CASE("[AudioCommand] second_names_data: Records are read with either name of a value and written with the older one") {
	Dictionary both;
	both["fade_duration"] = 2.0;
	CHECK(read_fade(both, 0) == 2.0f);
	both["fade_time"] = 3.0;
	CHECK(read_fade(both, 1) == 3.0f); // The older name counts.

	const Dictionary written = DataMapper::get_singleton()->to_values(make_command("fade", AudioCommand::COMMAND_FADE_OUT, "music"));
	CHECK(written.has("fade_time"));
	CHECK_FALSE(written.has("fade_duration"));
}

TEST_CASE("[AudioCommand] second_names_table: A table fills commands with either name of a column") {
	Dictionary row;
	row["fade_duration"] = 2.0;
	TypedArray<AudioCommand> commands;
	CHECK(DataTable::create_from_records({ row })->fill_array(commands) == OK);
	REQUIRE(commands.size() == 1);
	CHECK(Ref<AudioCommand>(commands[0])->get_fade_time() == 2.0f);

	row["fade_time"] = 3.0;
	ERR_PRINT_OFF;
	ErrorDetector warning;
	CHECK(DataTable::create_from_records({ row })->fill_array(commands) == OK);
	ERR_PRINT_ON;
	CHECK(warning.has_error);
	REQUIRE(commands.size() == 1);
	CHECK(Ref<AudioCommand>(commands[0])->get_fade_time() == 3.0f);
}

TEST_CASE("[AudioCommand] second_names_resource: A .tres is read with either name, and saved with the older one") {
	const String path = TestUtils::get_temp_path("audio_command_second_name.tres");
	for (const char *lines : { "fade_duration = 3.0\n", "fade_time = 3.0\nfade_duration = 2.0\n", "fade_duration = 2.0\nfade_time = 3.0\n" }) {
		CAPTURE(lines);
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(String("[gd_resource type=\"AudioCommand\" format=3]\n\n[resource]\n") + lines);
		file.unref();
		ERR_PRINT_OFF;
		const Ref<AudioCommand> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		ERR_PRINT_ON;
		REQUIRE(loaded.is_valid());
		CHECK(loaded->get_fade_time() == 3.0f);
		REQUIRE(ResourceSaver::save(loaded, path) == OK);
		const String saved = FileAccess::get_file_as_string(path);
		CHECK(saved.contains("fade_time = 3.0"));
		CHECK_FALSE(saved.contains("fade_duration"));
	}
	DirAccess::remove_absolute(path);
}

#ifndef DISABLE_DEPRECATED
TEST_CASE("[AudioCommands] A .tres with the old type AudioCommandList loads as AudioCommands") {
	const String path = TestUtils::get_temp_path("old_audio_command_list.tres");
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string("[gd_resource type=\"AudioCommandList\" format=3]\n\n[sub_resource type=\"AudioCommand\" id=\"1\"]\ncommand_name = &\"pad\"\n\n[resource]\ncommands = [SubResource(\"1\")]\n");
	file.unref();

	const Ref<AudioCommands> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_class() == "AudioCommands");
	CHECK(loaded->get_commands().size() == 1);
	CHECK(loaded->find_command("pad").is_valid());
	DirAccess::remove_absolute(path);
}
#endif // DISABLE_DEPRECATED

} // namespace TestAudioCommand
