/**************************************************************************/
/*  video_command.cpp                                                     */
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

#include "video_command.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/object/second_property_name.h"
#include "scene/resources/video_stream.h"
#include "scene/resources/video_stream_transition.h"

struct VideoCommandInfo {
	const char *label;
	const char *fields; // The properties that the command reads.
};

// In the order of VideoCommand::Command.
static constexpr VideoCommandInfo VIDEO_COMMANDS[] = {
	{ "Play", "stream_path,position" },
	{ "Stop", "" },
	{ "Pause", "" },
	{ "Resume", "" },
	{ "Toggle", "" },
	{ "Play Track", "track_index" },
	{ "Play Next", "" },
	{ "Play Previous", "" },
	{ "Set Volume", "volume_db,fade_time" },
	{ "Set Speed", "speed_scale" },
	{ "Seek", "position" },
	{ "Restart Track", "" },
	{ "Finish Track", "" },
	{ "Transition To", "stream_path,transition_path" },
};

static_assert(int(std_size(VIDEO_COMMANDS)) == int(VideoCommand::COMMAND_TRANSITION_TO) + 1, "Every VideoCommand::Command needs its label and fields.");

static bool _is_known(VideoCommand::Command p_command) {
	return (int)p_command >= 0 && (int)p_command < (int)std_size(VIDEO_COMMANDS);
}

// The files that a path can name. An extension can bring formats of its own, so the loaders are asked.
static String _get_file_filter(const StringName &p_type) {
	List<String> extensions;
	ResourceLoader::get_recognized_extensions_for_type(p_type, &extensions);
	PackedStringArray filters;
	for (const String &extension : extensions) {
		const String filter = "*." + extension;
		if (!filters.has(filter)) { // Two loaders can know the same extension.
			filters.push_back(filter);
		}
	}
	return String(",").join(filters);
}

/////////////////////////////////////////////////////////////////////////////
// VideoCommand.

String VideoCommand::get_command_label(Command p_command) {
	return _is_known(p_command) ? String(VIDEO_COMMANDS[p_command].label) : itos((int)p_command);
}

PackedStringArray VideoCommand::get_command_fields(Command p_command) {
	return _is_known(p_command) ? String(VIDEO_COMMANDS[p_command].fields).split(",", false) : PackedStringArray();
}

void VideoCommand::_validate_property(PropertyInfo &p_property) const {
	if (!Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (p_property.name == "stream_path") {
		p_property.hint_string = _get_file_filter(VideoStream::get_class_static());
	} else if (p_property.name == "transition_path") {
		p_property.hint_string = _get_file_filter(VideoStreamTransition::get_class_static());
	}
	// The inspector shows only what the command reads; a hidden value is still saved.
	static const char *fields[] = { "stream_path", "transition_path", "track_index", "volume_db", "fade_time", "speed_scale", "position" };
	const StringName stored = SecondPropertyName::get_stored(get_class_static(), p_property.name);
	for (const char *field : fields) {
		if (stored == field && _is_known(command) && !get_command_fields(command).has(field)) {
			p_property.usage &= ~PROPERTY_USAGE_EDITOR;
		}
	}
}

void VideoCommand::set_command_name(const StringName &p_value) {
	command_name = p_value;
	emit_changed();
}

StringName VideoCommand::get_command_name() const {
	return command_name;
}

void VideoCommand::set_command(Command p_value) {
	const bool is_other = command != p_value;
	command = p_value;
	if (is_other) {
		notify_property_list_changed(); // Another command reads other fields.
	}
	emit_changed();
}

VideoCommand::Command VideoCommand::get_command() const {
	return command;
}

void VideoCommand::set_stream_path(const String &p_value) {
	stream_path = p_value;
	emit_changed();
}

String VideoCommand::get_stream_path() const {
	return stream_path;
}

void VideoCommand::set_transition_path(const String &p_value) {
	transition_path = p_value;
	emit_changed();
}

String VideoCommand::get_transition_path() const {
	return transition_path;
}

void VideoCommand::set_track_index(int p_value) {
	track_index = p_value;
	emit_changed();
}

int VideoCommand::get_track_index() const {
	return track_index;
}

void VideoCommand::set_volume_db(float p_value) {
	volume_db = p_value;
	emit_changed();
}

float VideoCommand::get_volume_db() const {
	return volume_db;
}

void VideoCommand::set_fade_time(float p_value) {
	fade_time = p_value;
	emit_changed();
}

float VideoCommand::get_fade_time() const {
	return fade_time;
}

void VideoCommand::set_speed_scale(float p_value) {
	speed_scale = p_value;
	emit_changed();
}

float VideoCommand::get_speed_scale() const {
	return speed_scale;
}

void VideoCommand::set_position(float p_value) {
	position = p_value;
	emit_changed();
}

float VideoCommand::get_position() const {
	return position;
}

void VideoCommand::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_command_name", "value"), &VideoCommand::set_command_name);
	ClassDB::bind_method(D_METHOD("get_command_name"), &VideoCommand::get_command_name);
	ClassDB::bind_method(D_METHOD("set_command", "value"), &VideoCommand::set_command);
	ClassDB::bind_method(D_METHOD("get_command"), &VideoCommand::get_command);
	ClassDB::bind_method(D_METHOD("set_stream_path", "value"), &VideoCommand::set_stream_path);
	ClassDB::bind_method(D_METHOD("get_stream_path"), &VideoCommand::get_stream_path);
	ClassDB::bind_method(D_METHOD("set_transition_path", "value"), &VideoCommand::set_transition_path);
	ClassDB::bind_method(D_METHOD("get_transition_path"), &VideoCommand::get_transition_path);
	ClassDB::bind_method(D_METHOD("set_track_index", "value"), &VideoCommand::set_track_index);
	ClassDB::bind_method(D_METHOD("get_track_index"), &VideoCommand::get_track_index);
	ClassDB::bind_method(D_METHOD("set_volume_db", "value"), &VideoCommand::set_volume_db);
	ClassDB::bind_method(D_METHOD("get_volume_db"), &VideoCommand::get_volume_db);
	ClassDB::bind_method(D_METHOD("set_fade_time", "value"), &VideoCommand::set_fade_time);
	ClassDB::bind_method(D_METHOD("set_fade_duration", "value"), &VideoCommand::set_fade_time);
	ClassDB::bind_method(D_METHOD("get_fade_time"), &VideoCommand::get_fade_time);
	ClassDB::bind_method(D_METHOD("get_fade_duration"), &VideoCommand::get_fade_time);
	ClassDB::bind_method(D_METHOD("set_speed_scale", "value"), &VideoCommand::set_speed_scale);
	ClassDB::bind_method(D_METHOD("get_speed_scale"), &VideoCommand::get_speed_scale);
	ClassDB::bind_method(D_METHOD("set_position", "value"), &VideoCommand::set_position);
	ClassDB::bind_method(D_METHOD("get_position"), &VideoCommand::get_position);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "command_name"), "set_command_name", "get_command_name");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "command", PROPERTY_HINT_ENUM, "Play,Stop,Pause,Resume,Toggle,Play Track,Play Next,Play Previous,Set Volume,Set Speed,Seek,Restart Track,Finish Track,Transition To"), "set_command", "get_command");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "stream_path", PROPERTY_HINT_FILE), "set_stream_path", "get_stream_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "transition_path", PROPERTY_HINT_FILE), "set_transition_path", "get_transition_path");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "track_index", PROPERTY_HINT_RANGE, "0,100,1,or_greater"), "set_track_index", "get_track_index");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volume_db", PROPERTY_HINT_RANGE, "-80,24,0.01,suffix:dB"), "set_volume_db", "get_volume_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_duration", PROPERTY_HINT_RANGE, "-1,10,0.01,or_greater,suffix:s", PROPERTY_USAGE_EDITOR), "set_fade_duration", "get_fade_duration");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_time", PROPERTY_HINT_RANGE, "-1,10,0.01,or_greater,suffix:s", PROPERTY_USAGE_NO_EDITOR), "set_fade_time", "get_fade_time"); // The older name, which files hold.
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_scale", PROPERTY_HINT_RANGE, "0.01,4,0.01,or_greater"), "set_speed_scale", "get_speed_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "position", PROPERTY_HINT_RANGE, "0,600,0.01,or_greater,suffix:s"), "set_position", "get_position");

	BIND_ENUM_CONSTANT(COMMAND_PLAY);
	BIND_ENUM_CONSTANT(COMMAND_STOP);
	BIND_ENUM_CONSTANT(COMMAND_PAUSE);
	BIND_ENUM_CONSTANT(COMMAND_RESUME);
	BIND_ENUM_CONSTANT(COMMAND_TOGGLE);
	BIND_ENUM_CONSTANT(COMMAND_PLAY_TRACK);
	BIND_ENUM_CONSTANT(COMMAND_PLAY_NEXT);
	BIND_ENUM_CONSTANT(COMMAND_PLAY_PREVIOUS);
	BIND_ENUM_CONSTANT(COMMAND_SET_VOLUME);
	BIND_ENUM_CONSTANT(COMMAND_SET_SPEED);
	BIND_ENUM_CONSTANT(COMMAND_SEEK);
	BIND_ENUM_CONSTANT(COMMAND_RESTART_TRACK);
	BIND_ENUM_CONSTANT(COMMAND_FINISH_TRACK);
	BIND_ENUM_CONSTANT(COMMAND_TRANSITION_TO);
}

/////////////////////////////////////////////////////////////////////////////
// VideoCommands.

void VideoCommands::set_commands(const TypedArray<VideoCommand> &p_value) {
	commands = p_value;
	emit_changed();
}

TypedArray<VideoCommand> VideoCommands::get_commands() const {
	return commands;
}

void VideoCommands::add_command(const Ref<VideoCommand> &p_command) {
	ERR_FAIL_COND_MSG(p_command.is_null(), "The video command is null.");
	commands.push_back(p_command);
	emit_changed();
}

Ref<VideoCommand> VideoCommands::find_command(const StringName &p_name) const {
	if (p_name == StringName()) {
		return Ref<VideoCommand>(); // A command without a name is found only by its place.
	}
	for (int i = 0; i < commands.size(); i++) {
		const Ref<VideoCommand> entry = commands[i];
		if (entry.is_valid() && entry->get_command_name() == p_name) {
			return entry;
		}
	}
	return Ref<VideoCommand>();
}

void VideoCommands::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_commands", "value"), &VideoCommands::set_commands);
	ClassDB::bind_method(D_METHOD("get_commands"), &VideoCommands::get_commands);
	ClassDB::bind_method(D_METHOD("add_command", "command"), &VideoCommands::add_command);
	ClassDB::bind_method(D_METHOD("find_command", "name"), &VideoCommands::find_command);

	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "commands", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("VideoCommand")), "set_commands", "get_commands");
}
