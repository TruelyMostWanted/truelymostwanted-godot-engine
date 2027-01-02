/**************************************************************************/
/*  command.h                                                             */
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

#include "core/io/data_layout.h"
#include "core/io/resource.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"

// One command of the CommandServer: `/domain [name] [subcommand] parameters...`. The parameters are the columns of a
// DataLayout; the server converts the words to a Dictionary and calls `call_name` through the CallableServer.
class Command : public Resource {
	GDCLASS(Command, Resource);

public:
	// One value per command; CommandServer.enabled_kinds is a mask of these bits.
	enum CommandKind {
		KIND_CHAT = 1,
		KIND_GAMEPLAY = 2,
		KIND_DEBUG = 4,
		KIND_API = 8,
		KIND_CHEAT = 16,
	};

	enum CommandFlag {
		FLAG_HIDDEN = 1,
		FLAG_SHORT_VALUES = 2,
	};

private:
	String domain;
	String command_name;
	Vector<String> name_words;
	String subcommand;
	CommandKind kind = KIND_GAMEPLAY;
	BitField<CommandFlag> flags = {};
	StringName call_name;
	Ref<DataLayout> parameters;
	Array default_values;
	String description;

protected:
	static void _bind_methods();

public:
	static String kind_name(CommandKind p_kind);
	// The values of an enum column (`enum_names` "laugh,cry" or "laugh:4,cry:7"); the numbers count up like a PropertyInfo enum.
	static void get_enum_items(const DataLayoutColumn *p_column, PackedStringArray &r_names, Vector<int64_t> &r_values);
	// The item that a typed word names, case-insensitive, or -1. If one of the names is a number (`2` for LEVEL_2), a name with its
	// prefix (`level_2`, `level_boss`) is found too, because files hold `level_2` (#3417).
	static int find_enum_item(const PackedStringArray &p_names, const String &p_text);

	void set_domain(const String &p_domain);
	String get_domain() const { return domain; }
	void set_command_name(const String &p_name);
	String get_command_name() const { return command_name; }
	// The words of `name`; an empty name has none.
	const Vector<String> &get_name_words() const { return name_words; }
	void set_subcommand(const String &p_subcommand);
	String get_subcommand() const { return subcommand; }
	void set_kind(CommandKind p_kind);
	CommandKind get_kind() const { return kind; }
	void set_flags(BitField<CommandFlag> p_flags);
	BitField<CommandFlag> get_flags() const { return flags; }
	void set_call_name(const StringName &p_call_name);
	StringName get_call_name() const { return call_name; }
	void set_parameters(const Ref<DataLayout> &p_parameters);
	Ref<DataLayout> get_parameters() const { return parameters; }
	// The values of the last parameters, like MethodInfo.default_arguments; a parameter without one is required.
	void set_default_values(const Array &p_values);
	Array get_default_values() const { return default_values; }
	// The index of the first parameter that has a default value (the parameter count if none has).
	int get_first_optional() const;
	void set_description(const String &p_description);
	String get_description() const { return description; }

	// `domain name subcommand`, words separated by one space.
	String get_full_name() const;
	// The path and its parameters: `<Name: type>` required, `[Name: type = default]` optional, enums as `a|b|c`.
	String get_usage() const;
	// Index of the first column with KIND_ENUM, or -1 (the column of FLAG_SHORT_VALUES).
	int get_enum_column() const;
};

// The commands of one part of a game, registered together with CommandServer.add_commands().
class Commands : public Resource {
	GDCLASS(Commands, Resource);

	TypedArray<Command> entries;

protected:
	static void _bind_methods();

public:
	void set_entries(const TypedArray<Command> &p_entries);
	TypedArray<Command> get_entries() const { return entries; }
};

VARIANT_BITFIELD_CAST(Command::CommandKind);
VARIANT_BITFIELD_CAST(Command::CommandFlag);
