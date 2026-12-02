/**************************************************************************/
/*  console_server.h                                                      */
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

#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"

#include <atomic>

class ConsoleLogger;

// The outcome of ConsoleServer.execute(): the error code, a readable message when it failed, and the return value.
class ConsoleResult : public RefCounted {
	GDCLASS(ConsoleResult, RefCounted);

	Error error = OK;
	String message;
	Variant value;

protected:
	static void _bind_methods();

public:
	static Ref<ConsoleResult> create(Error p_error, const String &p_message, const Variant &p_value = Variant());

	bool is_ok() const { return error == OK; }
	Error get_error() const { return error; }
	String get_message() const { return message; }
	Variant get_value() const { return value; }
};

// Runs typed command lines: commands are registered callables, their parameters come from the method info or an override.
class ConsoleServer : public Object {
	GDCLASS(ConsoleServer, Object);

	friend class ConsoleLogger;

public:
	enum CommandFlags {
		COMMAND_CHEAT = 1,
		COMMAND_HIDDEN = 2,
	};

	enum OutputLevel {
		OUTPUT_INFO,
		OUTPUT_WARNING,
		OUTPUT_ERROR,
		OUTPUT_COMMAND,
	};

	enum Availability {
		AVAILABILITY_DEBUG_ONLY,
		AVAILABILITY_ALWAYS,
		AVAILABILITY_NEVER,
	};

	struct Parameter {
		String name;
		Variant::Type type = Variant::NIL;
		bool has_default = false;
		Variant default_value;
		String hint;
	};

	static constexpr const char *SETTING_AVAILABILITY = "application/console/availability";
	static constexpr int MAX_QUEUED_LINES = 1000;

private:
	struct Command {
		Callable callable;
		String description;
		BitField<CommandFlags> flags = {};
		LocalVector<Parameter> parameters;
		// No parameter info (lambda, callable_mp): every token is passed as a String; -1 accepts any count.
		bool untyped = false;
		int untyped_count = -1;
	};

	struct QueuedLine {
		String text;
		OutputLevel level = OUTPUT_INFO;
	};

	static ConsoleServer *singleton;
	// True while output_added is emitted on this thread: prints of listeners are not queued again.
	static thread_local bool emitting;

	mutable Mutex mutex;
	HashMap<String, Command> commands;
	LocalVector<String> history;
	int history_size = 100;
	std::atomic<bool> cheats_enabled = false;

	// Static: the logger outlives the server and reads the singleton under this lock, so destruction waits for a running log call.
	static Mutex queue_mutex;
	LocalVector<QueuedLine> queue;
	int dropped_lines = 0;
	// Set once per frame by flush_output(): the logger only formats lines while it is true.
	static std::atomic<bool> logging_enabled;

	void _emit(const String &p_text, OutputLevel p_level);
	bool _find_command(const String &p_name, Command &r_command);
	static void _parameters_from_method(const Callable &p_callable, Command &r_command);
	static Error _parameters_from_array(const Array &p_parameters, LocalVector<Parameter> &r_parameters, String &r_error);
	static String _usage(const String &p_name, const Command &p_command);
	static String _type_name(Variant::Type p_type);
	static bool _parse_int(const String &p_token, int64_t p_min, int64_t p_max, int64_t &r_value);
	Ref<ConsoleResult> _result(Error p_error, const String &p_message, const Variant &p_value = Variant());

protected:
	static void _bind_methods();

public:
	static ConsoleServer *get_singleton() { return singleton; }
	static void register_settings();

	// Splits a line on spaces; "..." groups words, \" and \ escape inside quotes.
	static Error tokenize(const String &p_line, Vector<String> &r_tokens, String &r_error);
	// Converts one token to the parameter type; false for a token that does not fit or an unsupported type.
	static bool convert_token(const String &p_token, Variant::Type p_type, Variant &r_value);

	bool is_available() const;

	Error add_command(const String &p_name, const Callable &p_callable, const String &p_description = String(), BitField<CommandFlags> p_flags = 0, const Array &p_parameters = Array());
	bool remove_command(const String &p_name);
	bool has_command(const String &p_name);
	PackedStringArray get_commands(bool p_include_hidden = false);
	Dictionary get_command_info(const String &p_name);

	Ref<ConsoleResult> execute(const String &p_line);
	PackedStringArray complete(const String &p_prefix);

	PackedStringArray get_history() const;
	void clear_history();
	void set_history_size(int p_size);
	int get_history_size() const;

	void set_cheats_enabled(bool p_enabled);
	bool is_cheats_enabled() const;

	// Queues a line for output_added from any thread; flush_output() emits it. Drops lines beyond MAX_QUEUED_LINES.
	static void queue_output(const String &p_text, OutputLevel p_level);
	// Emits the queued log lines on the main thread; Main::iteration() calls it once per frame.
	void flush_output();
	// Releases every callable before the script languages finish.
	void finish();

	ConsoleServer();
	~ConsoleServer();
};

VARIANT_BITFIELD_CAST(ConsoleServer::CommandFlags);
VARIANT_ENUM_CAST(ConsoleServer::OutputLevel);
VARIANT_ENUM_CAST(ConsoleServer::Availability);
