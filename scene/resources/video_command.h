/**************************************************************************/
/*  video_command.h                                                       */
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

#pragma once

#include "core/io/resource.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"

// One action of a film player. All stored properties are flat values, films and transitions are paths,
// so a list of commands saves as .tres, JSON, INI or CSV (one row per command).
class VideoCommand : public Resource {
	GDCLASS(VideoCommand, Resource);

public:
	// Saved files hold the numbers: new values only at the end.
	enum Command {
		COMMAND_PLAY,
		COMMAND_STOP,
		COMMAND_PAUSE,
		COMMAND_RESUME,
		COMMAND_TOGGLE,
		COMMAND_PLAY_TRACK,
		COMMAND_PLAY_NEXT,
		COMMAND_PLAY_PREVIOUS,
		COMMAND_SET_VOLUME,
		COMMAND_SET_SPEED,
		COMMAND_SEEK,
		COMMAND_RESTART_TRACK,
		COMMAND_FINISH_TRACK,
		COMMAND_TRANSITION_TO,
	};

private:
	StringName command_name;
	Command command = COMMAND_PLAY;
	String stream_path;
	String transition_path;
	int track_index = 0;
	float volume_db = 0.0f;
	float fade_time = -1.0f;
	float speed_scale = 1.0f;
	float position = 0.0f;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	// Not bound. The name of a command in the inspector, for example "Play Next"; the number for an unknown one.
	static String get_command_label(Command p_command);
	// Not bound. The properties that a command reads, besides its name; empty for an unknown one.
	static PackedStringArray get_command_fields(Command p_command);

	void set_command_name(const StringName &p_value);
	StringName get_command_name() const;

	void set_command(Command p_value);
	Command get_command() const;

	void set_stream_path(const String &p_value);
	String get_stream_path() const;

	void set_transition_path(const String &p_value);
	String get_transition_path() const;

	void set_track_index(int p_value);
	int get_track_index() const;

	void set_volume_db(float p_value);
	float get_volume_db() const;

	void set_fade_time(float p_value);
	float get_fade_time() const;

	void set_speed_scale(float p_value);
	float get_speed_scale() const;

	void set_position(float p_value);
	float get_position() const;
};

// Many commands in one resource, in the order in which a player runs them.
class VideoCommands : public Resource {
	GDCLASS(VideoCommands, Resource);

	TypedArray<VideoCommand> commands;

protected:
	static void _bind_methods();

public:
	void set_commands(const TypedArray<VideoCommand> &p_value);
	TypedArray<VideoCommand> get_commands() const;

	void add_command(const Ref<VideoCommand> &p_command);
	Ref<VideoCommand> find_command(const StringName &p_name) const;
};

VARIANT_ENUM_CAST(VideoCommand::Command);
