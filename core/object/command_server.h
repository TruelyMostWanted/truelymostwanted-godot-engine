/**************************************************************************/
/*  command_server.h                                                      */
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

#include "core/input/cheat_code.h"
#include "core/object/command.h"
#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"

#include <atomic>

class CommandLogger;

// The outcome of CommandServer.run(): the error code, a readable message when it failed, and the return value.
class CommandResult : public RefCounted {
	GDCLASS(CommandResult, RefCounted);

	Error error = OK;
	String message;
	Variant value;

protected:
	static void _bind_methods();

public:
	static Ref<CommandResult> create(Error p_error, const String &p_message, const Variant &p_value = Variant());

	bool is_ok() const { return error == OK; }
	Error get_error() const { return error; }
	String get_message() const { return message; }
	Variant get_value() const { return value; }
};

// Runs command lines `/domain [name] [subcommand] parameters...` of the registered Commands resources: resolves the
// Command, converts the words to its parameter columns and calls its `call_name` through the CallableServer.
class CommandServer : public Object {
	GDCLASS(CommandServer, Object);

	friend class CommandLogger;

public:
	enum OutputLevel {
		OUTPUT_INFO,
		OUTPUT_WARNING,
		OUTPUT_ERROR,
		OUTPUT_COMMAND,
	};

	struct Token {
		String text;
		bool quoted = false;
	};

	static constexpr const char *SETTING_CONSOLE = "application/commands/console";
	static constexpr const char *HELP = "help";
	static constexpr int MAX_QUEUED_LINES = 1000;

private:
	struct QueuedLine {
		String text;
		OutputLevel level = OUTPUT_INFO;
	};

	struct ShortValue {
		Ref<Command> command;
		String value;
	};

	// The match data of one CheatStep: per kind (0 key, 1 mouse button, 2 joypad button, 3 joypad motion) the event
	// key (0 = not set) and the modifiers.
	struct CheatStepKeys {
		uint64_t keys[4] = {};
		uint32_t modifiers[4] = {};
		KeyLocation location = KeyLocation::UNSPECIFIED; // Of a physical key.
		int kind_mask = 0; // CheatStep::KIND_BIT_*.
	};

	// One input event as the matcher sees it: a key event has up to three keys (keycode, physical, label).
	struct CheatEvent {
		uint64_t keys[3] = {};
		int key_count = 0;
		int kind = 0;
		uint32_t modifiers = 0;
		KeyLocation location = KeyLocation::UNSPECIFIED;
	};

	// One registered CheatCode as the matcher sees it; rebuilt with the cheat index.
	struct CheatState {
		Ref<CheatCode> code;
		LocalVector<CheatStepKeys> steps;
		CheatStepKeys hold;
		int hold_pressed = 0;
		uint32_t hold_modifiers = 0; // Modifiers of a hold key (Ctrl), ignored in the steps.
		uint64_t step_usec = 0; // 0: no limit.
		uint32_t progress = 0;
		uint64_t last_usec = 0;
		bool once = false;
	};

	// One edge of a cheat input: a pressed or released event of one kind; a stick can give two (release, press).
	struct CheatEdge {
		CheatEvent event;
		bool pressed = false;
	};

	struct Resolved {
		Ref<Command> command;
		// The first parameter token.
		int next = 0;
		// FLAG_SHORT_VALUES: the enum value the first word stood for.
		String short_value;
		bool is_short = false;
	};

	static CommandServer *singleton;
	// True while output_added is emitted on this thread: prints of listeners are not queued again.
	static thread_local bool emitting;

	mutable Mutex mutex;
	LocalVector<Ref<Commands>> registered;
	// Rebuilt from `registered` when a Commands or Command changes.
	HashMap<String, LocalVector<Ref<Command>>> domains;
	HashMap<String, ShortValue> short_values;
	LocalVector<Ref<Resource>> watched;
	bool index_dirty = false;
	// The index warnings printed by the last rebuild, so a rebuild does not repeat them.
	HashSet<String> warned;
	BitField<Command::CommandKind> enabled_kinds = {};

	// Cheat codes (#647): `cheat_index` maps an event key (see _cheat_event()) to the codes that use it.
	LocalVector<Ref<CheatCode>> cheat_codes;
	LocalVector<CheatState> cheat_states;
	HashMap<uint64_t, LocalVector<uint32_t>> cheat_index;
	LocalVector<Ref<Resource>> cheat_watched;
	HashSet<ObjectID> cheats_fired; // `once` codes that matched.
	// (device, axis) -> -1, 0, 1: a stick press counts once. Read and written under `mutex`.
	HashMap<uint32_t, int> joypad_directions;
	LocalVector<uint32_t> cheat_visit; // Scratch list of process_cheat_input().
	uint32_t cheats_in_progress = 0;
	// Read without the lock on every event.
	std::atomic<bool> cheat_index_dirty = false;
	std::atomic<bool> project_cheats_loaded = false;
	std::atomic<uint32_t> cheat_code_count = 0;

	LocalVector<String> history;
	int history_size = 100;
	String history_path = "user://command_history.txt";
	bool history_loaded = false;

	// Static: the logger outlives the server and reads the singleton under this lock, so destruction waits for a running log call.
	static Mutex queue_mutex;
	LocalVector<QueuedLine> queue;
	int dropped_lines = 0;
	// Set once per frame by flush_output(): the logger only formats lines while it is true.
	static std::atomic<bool> logging_enabled;

	void _emit(const String &p_text, OutputLevel p_level);
	void _mark_dirty();
	void _update_index();
	bool _is_allowed(const Command *p_command, bool p_typed) const;
	Error _resolve(const LocalVector<Token> &p_tokens, Resolved &r_resolved, String &r_message);
	Error _convert(const Resolved &p_resolved, const LocalVector<Token> &p_tokens, Dictionary &r_arguments, String &r_message) const;
	Ref<CommandResult> _help(const LocalVector<Token> &p_tokens, bool p_typed);
	Ref<CommandResult> _result(Error p_error, const String &p_message, const Variant &p_value = Variant());
	void _mark_cheats_dirty();
	void _load_project_cheat_codes();
	void _update_cheat_index();
	void _reset_cheat(CheatState &r_state);
	void _process_cheat_edge(const CheatEdge &p_edge, bool p_modifier_only, uint64_t p_now_usec, bool p_skip, LocalVector<Ref<CheatCode>> &r_matched);
	static bool _same_cheat_keys(const CheatStepKeys &p_a, const CheatStepKeys &p_b);
	static CheatStepKeys _cheat_step_keys(const Ref<CheatStep> &p_step);
	static bool _cheat_event(const Ref<InputEvent> &p_event, int p_motion_direction, CheatEvent &r_event);
	static bool _cheat_step_matches(const CheatStepKeys &p_step, const CheatEvent &p_event, uint32_t p_ignored_modifiers);
	void _load_history();
	void _save_history() const;

protected:
	static void _bind_methods();

public:
	static CommandServer *get_singleton() { return singleton; }
	static void register_settings();

	// Splits a line on spaces; "..." groups words (and marks the token as quoted), \" and \ escape inside quotes.
	static Error tokenize(const String &p_line, LocalVector<Token> &r_tokens, String &r_error);

	void add_commands(const Ref<Commands> &p_commands);
	void remove_commands(const Ref<Commands> &p_commands);
	TypedArray<Command> get_commands();

	Ref<Command> resolve(const String &p_line);
	Ref<CommandResult> run(const String &p_line, bool p_typed = false);
	PackedStringArray complete(const String &p_line);

	// Cheat codes (#647). The codes of the `cheat_codes/<name>` settings are added on first use; a code with the name
	// of a registered one replaces it.
	void add_cheat_code(const Ref<CheatCode> &p_code);
	void remove_cheat_code(const Ref<CheatCode> &p_code);
	TypedArray<CheatCode> get_cheat_codes();
	// Feeds one input event to the cheat matcher; `Window` calls it for every event of a native window. Runs the
	// command lines of the codes it completes and returns true if one matched. p_now_usec 0 reads the clock;
	// p_skip ignores the event (text focus).
	bool process_cheat_input(const Ref<InputEvent> &p_event, uint64_t p_now_usec, bool p_skip = false);
	// True if any cheat code is registered (loads the project codes on first use). `Window` skips the matcher and the
	// text focus check while it is false. Reads two atomics.
	bool has_cheat_codes();
	// Releases all holds and forgets all progress; `Window` calls it when the window or the application loses focus.
	void reset_cheat_input();

	void set_enabled_kinds(BitField<Command::CommandKind> p_kinds);
	BitField<Command::CommandKind> get_enabled_kinds() const;
	bool is_console_available() const;

	PackedStringArray get_history();
	void clear_history();
	void set_history_size(int p_size);
	int get_history_size() const;
	void set_history_path(const String &p_path);
	String get_history_path() const;

	// Queues a line for output_added from any thread; flush_output() emits it. Drops lines beyond MAX_QUEUED_LINES.
	static void queue_output(const String &p_text, OutputLevel p_level);
	// Emits the queued log lines on the main thread; Main::iteration() calls it once per frame.
	void flush_output();
	// Releases the registered resources before the script languages finish.
	void finish();

	CommandServer();
	~CommandServer();
};

VARIANT_ENUM_CAST(CommandServer::OutputLevel);
