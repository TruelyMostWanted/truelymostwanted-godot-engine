/**************************************************************************/
/*  command_server.cpp                                                    */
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

#include "command_server.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/data_table_column.h"
#include "core/io/file_access.h"
#include "core/io/logger.h"
#include "core/object/callable_mp.h"
#include "core/object/callable_server.h"
#include "core/object/class_db.h"
#include "core/object/command.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/string/text_insertion_server.h"

// Queues engine output for the console; CommandServer::flush_output() emits it on the main thread.
// Owned by the OS loggers, so it outlives the server: queue_output() checks the singleton under the static queue lock.
class CommandLogger : public Logger {
	static String _strip_ansi(const String &p_text) {
		if (p_text.find_char(0x1b) == -1) {
			return p_text;
		}
		String result;
		for (int i = 0; i < p_text.length(); i++) {
			if (p_text[i] == 0x1b && i + 1 < p_text.length() && p_text[i + 1] == '[') {
				i += 2;
				while (i < p_text.length() && !is_ascii_alphabet_char(p_text[i])) {
					i++;
				}
				continue;
			}
			result += p_text[i];
		}
		return result;
	}

	static void _push(const String &p_text, CommandServer::OutputLevel p_level) {
		String text = _strip_ansi(p_text);
		while (text.ends_with("\n")) {
			text = text.substr(0, text.length() - 1);
		}
		CommandServer::queue_output(text, p_level);
	}

	static bool _active() {
		// A listener that prints while output_added is emitted would feed its own line back every frame.
		// The flag only skips the formatting early; queue_output() checks the singleton under the lock.
		return !CommandServer::emitting && CommandServer::logging_enabled.load(std::memory_order_relaxed);
	}

public:
	virtual void logv(const char *p_format, va_list p_list, bool p_err) override _PRINTF_FORMAT_ATTRIBUTE_2_0 {
		if (!_active() || !should_log(p_err)) {
			return;
		}
		char buffer[1024];
		va_list list_copy;
		va_copy(list_copy, p_list);
		const int length = vsnprintf(buffer, sizeof(buffer), p_format, list_copy);
		va_end(list_copy);
		if (length < 0) {
			return;
		}
		const CommandServer::OutputLevel level = p_err ? CommandServer::OUTPUT_ERROR : CommandServer::OUTPUT_INFO;
		if (length < (int)sizeof(buffer)) {
			_push(String::utf8(buffer, length), level);
			return;
		}
		char *large = (char *)memalloc(length + 1);
		vsnprintf(large, length + 1, p_format, p_list);
		_push(String::utf8(large, length), level);
		memfree(large);
	}

	virtual void log_error(const char *p_function, const char *p_file, int p_line, const char *p_code, const char *p_rationale, bool p_editor_notify, ErrorType p_type, const Vector<Ref<ScriptBacktrace>> &p_script_backtraces) override {
		if (!_active() || !should_log(true)) {
			return;
		}
		const char *text = (p_rationale && p_rationale[0]) ? p_rationale : p_code;
		_push(String::utf8(text), p_type == ERR_WARNING ? CommandServer::OUTPUT_WARNING : CommandServer::OUTPUT_ERROR);
	}
};

// CommandResult

Ref<CommandResult> CommandResult::create(Error p_error, const String &p_message, const Variant &p_value) {
	Ref<CommandResult> result;
	result.instantiate();
	result->error = p_error;
	result->message = p_message;
	result->value = p_value;
	return result;
}

void CommandResult::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_ok"), &CommandResult::is_ok);
	ClassDB::bind_method(D_METHOD("get_error"), &CommandResult::get_error);
	ClassDB::bind_method(D_METHOD("get_message"), &CommandResult::get_message);
	ClassDB::bind_method(D_METHOD("get_value"), &CommandResult::get_value);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ok"), "", "is_ok");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "error", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "Error"), "", "get_error");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "message"), "", "get_message");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "value", PROPERTY_HINT_NONE, String(), PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT), "", "get_value");
}

// CommandServer

CommandServer *CommandServer::singleton = nullptr;
Mutex CommandServer::queue_mutex;
std::atomic<bool> CommandServer::logging_enabled = false;
thread_local bool CommandServer::emitting = false;

// A token that is exactly `{name}`.
static bool _is_placeholder(const String &p_text) {
	return p_text.length() > 2 && p_text.begins_with("{") && p_text.ends_with("}") && p_text.count("{") == 1 && p_text.count("}") == 1;
}

struct CommandNameComparator {
	bool operator()(const Ref<Command> &p_a, const Ref<Command> &p_b) const {
		return p_a->get_full_name() < p_b->get_full_name();
	}
};

void CommandServer::_emit(const String &p_text, OutputLevel p_level) {
	const bool was_emitting = emitting;
	emitting = true;
	emit_signal(SNAME("output_added"), p_text, p_level);
	emitting = was_emitting;
}

void CommandServer::register_settings() {
	GLOBAL_DEF_BASIC(SETTING_CONSOLE, false);
}

bool CommandServer::is_console_available() const {
#ifdef DEBUG_ENABLED
	return true;
#else
	return GLOBAL_GET_CACHED(bool, SETTING_CONSOLE);
#endif
}

Error CommandServer::tokenize(const String &p_line, LocalVector<Token> &r_tokens, String &r_error) {
	r_tokens.clear();
	Token current;
	bool in_token = false;
	bool in_quotes = false;
	const int length = p_line.length();
	for (int i = 0; i < length; i++) {
		const char32_t c = p_line[i];
		if (in_quotes) {
			if (c == '\\' && i + 1 < length && (p_line[i + 1] == '"' || p_line[i + 1] == '\\')) {
				i++;
				current.text += p_line[i];
			} else if (c == '"') {
				in_quotes = false;
			} else {
				current.text += c;
			}
		} else if (c == ' ' || c == '\t') {
			if (in_token) {
				r_tokens.push_back(current);
				current = Token();
				in_token = false;
			}
		} else {
			if (c == '"') {
				in_quotes = true;
				current.quoted = true;
			} else {
				current.text += c;
			}
			in_token = true;
		}
	}
	if (in_quotes) {
		r_error = "Missing closing quote.";
		return ERR_PARSE_ERROR;
	}
	if (in_token) {
		r_tokens.push_back(current);
	}
	return OK;
}

// Registry and index.

void CommandServer::_mark_dirty() {
	MutexLock lock(mutex);
	index_dirty = true;
}

void CommandServer::_update_index() {
	PackedStringArray warnings;
	LocalVector<Ref<Resource>> old_watched;
	LocalVector<Ref<Resource>> new_watched;
	{
		MutexLock lock(mutex);
		if (!index_dirty) {
			return;
		}
		index_dirty = false;
		domains.clear();
		short_values.clear();
		HashSet<String> paths;
		LocalVector<Ref<Command>> short_commands;
		for (const Ref<Commands> &group : registered) {
			new_watched.push_back(group);
			const TypedArray<Command> commands = group->get_entries();
			for (int i = 0; i < commands.size(); i++) {
				const Ref<Command> command = commands[i];
				if (command.is_null()) {
					continue;
				}
				new_watched.push_back(command);
				const String domain = command->get_domain();
				if (domain.is_empty() || domain == HELP) {
					warnings.push_back(vformat("CommandServer: The command \"/%s\" is skipped: its domain must not be empty or \"%s\".", command->get_full_name(), HELP));
					continue;
				}
				if (paths.has(command->get_full_name())) {
					warnings.push_back(vformat("CommandServer: \"/%s\" is registered twice; the first one is used.", command->get_full_name()));
					continue;
				}
				paths.insert(command->get_full_name());
				domains[domain].push_back(command);
				if (command->get_flags().has_flag(Command::FLAG_SHORT_VALUES)) {
					short_commands.push_back(command);
				}
			}
		}
		// Short values after all domains: a domain and the built-in help always win.
		for (const Ref<Command> &command : short_commands) {
			const int column_index = command->get_enum_column();
			if (column_index < 0) {
				warnings.push_back(vformat("CommandServer: \"/%s\" has FLAG_SHORT_VALUES but no enum parameter.", command->get_full_name()));
				continue;
			}
			const Ref<DataTableColumn> column = command->get_parameters()->get_columns()[column_index];
			PackedStringArray names;
			Vector<int64_t> values;
			Command::get_enum_items(column.ptr(), names, values);
			for (const String &value : names) {
				const String key = value.to_lower();
				if (key == HELP || domains.has(key)) {
					continue;
				}
				const ShortValue *existing = short_values.getptr(key);
				if (existing) {
					warnings.push_back(vformat("CommandServer: The short value \"/%s\" of \"/%s\" is already used by \"/%s\"; the first one is used.", key, command->get_full_name(), existing->command->get_full_name()));
					continue;
				}
				ShortValue short_value;
				short_value.command = command;
				short_value.value = value;
				short_values[key] = short_value;
			}
		}
		old_watched = watched;
		watched = new_watched;
	}
	// Connections and prints outside the lock.
	const Callable dirty = callable_mp(this, &CommandServer::_mark_dirty);
	for (const Ref<Resource> &resource : old_watched) {
		if (resource->is_connected(CoreStringName(changed), dirty)) {
			resource->disconnect(CoreStringName(changed), dirty);
		}
	}
	for (const Ref<Resource> &resource : new_watched) {
		if (!resource->is_connected(CoreStringName(changed), dirty)) {
			resource->connect(CoreStringName(changed), dirty);
		}
	}
	// Each warning once: a rebuild repeats the ones of an earlier rebuild only after they went away.
	HashSet<String> current;
	for (const String &warning : warnings) {
		current.insert(warning);
		if (!warned.has(warning)) {
			WARN_PRINT(warning);
		}
	}
	warned = current;
}

void CommandServer::add_commands(const Ref<Commands> &p_commands) {
	ERR_FAIL_COND_MSG(p_commands.is_null(), "CommandServer: Cannot add null Commands.");
	{
		MutexLock lock(mutex);
		if (registered.has(p_commands)) {
			return;
		}
		registered.push_back(p_commands);
		index_dirty = true;
	}
	_update_index();
}

void CommandServer::remove_commands(const Ref<Commands> &p_commands) {
	{
		MutexLock lock(mutex);
		if (!registered.has(p_commands)) {
			return;
		}
		registered.erase(p_commands);
		index_dirty = true;
	}
	_update_index();
}

TypedArray<Command> CommandServer::get_commands() {
	_update_index();
	TypedArray<Command> result;
	LocalVector<Ref<Command>> commands;
	MutexLock lock(mutex);
	for (const KeyValue<String, LocalVector<Ref<Command>>> &kv : domains) {
		for (const Ref<Command> &command : kv.value) {
			commands.push_back(command);
		}
	}
	// HashMap order is not stable: sort by the full name.
	commands.sort_custom<CommandNameComparator>();
	for (const Ref<Command> &command : commands) {
		result.push_back(command);
	}
	return result;
}

// Kinds.

void CommandServer::set_enabled_kinds(BitField<Command::CommandKind> p_kinds) {
#ifndef DEBUG_ENABLED
	// DEBUG commands never run in release builds.
	p_kinds.clear_flag(Command::KIND_DEBUG);
#endif
	MutexLock lock(mutex);
	enabled_kinds = p_kinds;
}

BitField<Command::CommandKind> CommandServer::get_enabled_kinds() const {
	MutexLock lock(mutex);
	return enabled_kinds;
}

bool CommandServer::_is_allowed(const Command *p_command, bool p_typed) const {
	const Command::CommandKind kind = p_command->get_kind();
#ifndef DEBUG_ENABLED
	if (kind == Command::KIND_DEBUG) {
		return false;
	}
#endif
	if (kind == Command::KIND_API && !p_typed) {
		return true;
	}
	MutexLock lock(mutex);
	return enabled_kinds.has_flag(kind);
}

// Running.

Error CommandServer::_resolve(const LocalVector<Token> &p_tokens, Resolved &r_resolved, String &r_message) {
	const Token &first = p_tokens[0];
	MutexLock lock(mutex);
	const LocalVector<Ref<Command>> *commands = first.quoted ? nullptr : domains.getptr(first.text);
	if (!commands) {
		const ShortValue *short_value = first.quoted ? nullptr : short_values.getptr(first.text.to_lower());
		if (!short_value) {
			r_message = vformat("Unknown command \"/%s\".", first.text);
			return ERR_DOES_NOT_EXIST;
		}
		r_resolved.command = short_value->command;
		r_resolved.short_value = short_value->value;
		r_resolved.is_short = true;
		r_resolved.next = 1;
		return OK;
	}

	// The longest name that matches the next unquoted words; an empty name matches none.
	const int count = p_tokens.size();
	int best = -1;
	for (const Ref<Command> &command : *commands) {
		const Vector<String> &words = command->get_name_words();
		if (words.size() <= best || 1 + words.size() > count) {
			continue;
		}
		bool matches = true;
		for (int i = 0; i < words.size() && matches; i++) {
			const Token &token = p_tokens[1 + i];
			matches = !token.quoted && token.text == words[i];
		}
		if (matches) {
			best = words.size();
		}
	}
	if (best < 0) {
		PackedStringArray names;
		for (const Ref<Command> &command : *commands) {
			if (!names.has(command->get_command_name())) {
				names.push_back(command->get_command_name());
			}
		}
		r_message = vformat("Unknown command \"/%s %s\". Possible: %s.", first.text, count > 1 ? p_tokens[1].text : String(), String(", ").join(names));
		return ERR_DOES_NOT_EXIST;
	}

	// A subcommand only if the next unquoted word is one, else the default variant.
	const int next = 1 + best;
	const String subcommand = (next < count && !p_tokens[next].quoted) ? p_tokens[next].text : String();
	Ref<Command> default_variant;
	PackedStringArray subcommands;
	for (const Ref<Command> &command : *commands) {
		const Vector<String> &words = command->get_name_words();
		if (words.size() != best) {
			continue;
		}
		bool same_name = true;
		for (int i = 0; i < best && same_name; i++) {
			same_name = p_tokens[1 + i].text == words[i];
		}
		if (!same_name) {
			continue;
		}
		if (command->get_subcommand().is_empty()) {
			default_variant = command;
		} else if (command->get_subcommand() == subcommand) {
			r_resolved.command = command;
			r_resolved.next = next + 1;
			return OK;
		} else {
			subcommands.push_back(command->get_subcommand());
		}
	}
	if (default_variant.is_null()) {
		String path = first.text;
		for (int i = 0; i < best; i++) {
			path += " " + p_tokens[1 + i].text;
		}
		r_message = vformat("\"/%s\" needs a subcommand: %s.", path, String(", ").join(subcommands));
		return ERR_DOES_NOT_EXIST;
	}
	r_resolved.command = default_variant;
	r_resolved.next = next;
	return OK;
}

Error CommandServer::_convert(const Resolved &p_resolved, const LocalVector<Token> &p_tokens, Dictionary &r_arguments, String &r_message) const {
	const Ref<Command> &command = p_resolved.command;
	const TypedArray<DataTableColumn> columns = command->get_parameters().is_valid() ? command->get_parameters()->get_columns() : TypedArray<DataTableColumn>();
	const int short_column = p_resolved.is_short ? command->get_enum_column() : -1;
	int token_index = p_resolved.next;
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataTableColumn> column = columns[i];
		if (column.is_null()) {
			continue;
		}
		const String column_name = column->get_column_name();
		const Variant::Type type = column->get_value_type();
		String text;
		bool quoted = false;
		bool has_text = true;
		if (i == short_column) {
			text = p_resolved.short_value;
		} else if (token_index < (int)p_tokens.size()) {
			quoted = p_tokens[token_index].quoted;
			text = p_tokens[token_index++].text;
		} else {
			has_text = false;
		}

		Variant value;
		if (!has_text) {
			if (column->is_required()) {
				r_message = vformat("Missing %s (%s). Usage: %s", column_name, Variant::get_type_name(type), command->get_usage());
				return ERR_INVALID_PARAMETER;
			}
			value = column->get_default_value();
			if (value.get_type() == Variant::NIL && type != Variant::NIL) {
				Callable::CallError call_error;
				Variant::construct(type, value, nullptr, 0, call_error);
			}
			r_arguments[column_name] = value;
			continue;
		}

		if (!quoted && _is_placeholder(text)) {
			// `{self}` keeps the type of its value.
			const String placeholder = text.substr(1, text.length() - 2);
			Variant resolved;
			if (!TextInsertionServer::get_singleton() || !TextInsertionServer::get_singleton()->resolve_value(placeholder, Dictionary(), resolved)) {
				r_message = vformat("Unknown placeholder \"%s\" for %s.", text, column_name);
				return ERR_CANT_RESOLVE;
			}
			// A number for a text column becomes its text.
			if (!DataTableColumn::coerce(type, resolved, value) && !DataTableColumn::text_to_type(type, DataTableColumn::value_to_text(resolved), value)) {
				r_message = vformat("%s expects %s, \"%s\" is %s.", column_name, Variant::get_type_name(type), text, Variant::get_type_name(resolved.get_type()));
				return ERR_INVALID_DATA;
			}
		} else {
			// A quoted word that is exactly `{name}` stays literal text.
			if (text.contains_char('{') && !(quoted && _is_placeholder(text)) && TextInsertionServer::get_singleton()) {
				text = TextInsertionServer::get_singleton()->insert(text, Dictionary(), TextInsertionServer::ESCAPE_NONE);
			}
			// Enum values also by name, case-insensitive.
			PackedStringArray names;
			Vector<int64_t> values;
			Command::get_enum_items(column.ptr(), names, values);
			bool is_enum_value = false;
			for (int j = 0; j < names.size() && !is_enum_value; j++) {
				if (names[j].nocasecmp_to(text) == 0) {
					is_enum_value = true;
					if (type == Variant::INT) {
						value = values[j];
					} else {
						text = names[j];
					}
				}
			}
			if (!(is_enum_value && type == Variant::INT) && !DataTableColumn::text_to_type(type, text, value)) {
				r_message = vformat("%s expects %s, got \"%s\".", column_name, Variant::get_type_name(type), text);
				return ERR_INVALID_DATA;
			}
		}
		String hint_message;
		if (column->check_hint(value, hint_message) != DataTableValidation::ISSUE_KIND_MAX) {
			r_message = vformat("%s: %s", column_name, hint_message);
			return ERR_PARAMETER_RANGE_ERROR;
		}
		r_arguments[column_name] = value;
	}
	if (token_index < (int)p_tokens.size()) {
		r_message = vformat("Too many parameters. Usage: %s", command->get_usage());
		return ERR_INVALID_PARAMETER;
	}
	return OK;
}

Ref<CommandResult> CommandServer::_help(const LocalVector<Token> &p_tokens, bool p_typed) {
	const String domain = p_tokens.size() > 1 ? p_tokens[1].text : String();
	PackedStringArray lines;
	const TypedArray<Command> commands = get_commands();
	for (int i = 0; i < commands.size(); i++) {
		const Ref<Command> command = commands[i];
		if (command->get_flags().has_flag(Command::FLAG_HIDDEN) || !_is_allowed(command.ptr(), p_typed) || (!domain.is_empty() && command->get_domain() != domain)) {
			continue;
		}
		String line = command->get_usage();
		if (!command->get_description().is_empty()) {
			line += " - " + command->get_description();
		}
		if (!domain.is_empty() && command->get_parameters().is_valid()) {
			const TypedArray<DataTableColumn> columns = command->get_parameters()->get_columns();
			for (int j = 0; j < columns.size(); j++) {
				const Ref<DataTableColumn> column = columns[j];
				if (column.is_valid() && !column->get_description().is_empty()) {
					line += "\n    " + String(column->get_column_name()) + ": " + column->get_description();
				}
			}
		}
		lines.push_back(line);
	}
	if (!domain.is_empty() && lines.is_empty()) {
		return _result(ERR_DOES_NOT_EXIST, vformat("Unknown command \"/%s\".", domain));
	}
	lines.sort();
	return _result(OK, String(), String("\n").join(lines));
}

Ref<CommandResult> CommandServer::_result(Error p_error, const String &p_message, const Variant &p_value) {
	if (p_error != OK) {
		_emit(p_message, OUTPUT_ERROR);
	} else if (p_value.get_type() != Variant::NIL) {
		_emit(String(p_value), OUTPUT_INFO);
	}
	return CommandResult::create(p_error, p_message, p_value);
}

Ref<Command> CommandServer::resolve(const String &p_line) {
	LocalVector<Token> tokens;
	String message;
	if (tokenize(p_line.strip_edges().trim_prefix("/"), tokens, message) != OK || tokens.is_empty()) {
		return Ref<Command>();
	}
	_update_index();
	Resolved resolved;
	_resolve(tokens, resolved, message);
	return resolved.command;
}

Ref<CommandResult> CommandServer::run(const String &p_line, bool p_typed) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), CommandResult::create(ERR_UNAVAILABLE, "run() runs on the main thread only."), "CommandServer: run() must be called on the main thread.");
	const String line = p_line.strip_edges();
	LocalVector<Token> tokens;
	String message;
	const Error parse_error = tokenize(line.trim_prefix("/"), tokens, message);
	if (parse_error == OK && tokens.is_empty()) {
		return CommandResult::create(OK, String());
	}
	if (p_typed) {
		_load_history();
		bool changed = false;
		{
			MutexLock lock(mutex);
			if (history_size > 0 && (history.is_empty() || history[history.size() - 1] != line)) {
				history.push_back(line);
				while ((int)history.size() > history_size) {
					history.remove_at(0);
				}
				changed = true;
			}
		}
		if (changed) {
			_save_history();
		}
	}
	flush_output();
	_emit(line, OUTPUT_COMMAND);
	if (parse_error != OK) {
		return _result(parse_error, message);
	}
	if (!tokens[0].quoted && tokens[0].text == HELP) {
		return _help(tokens, p_typed);
	}

	_update_index();
	Resolved resolved;
	Error error = _resolve(tokens, resolved, message);
	if (error != OK) {
		return _result(error, message);
	}
	const Ref<Command> &command = resolved.command;
	if (!_is_allowed(command.ptr(), p_typed)) {
		const String kind = Command::kind_name(command->get_kind());
		return _result(ERR_UNAUTHORIZED, vformat("\"/%s\" is a %s command and %s commands are not enabled.", command->get_full_name(), kind, kind));
	}
	Dictionary arguments;
	error = _convert(resolved, tokens, arguments, message);
	if (error != OK) {
		return _result(error, message);
	}
	CallableServer *callables = CallableServer::get_singleton();
	if (!callables || command->get_call_name() == StringName() || !callables->has(command->get_call_name())) {
		return _result(ERR_UNCONFIGURED, vformat("\"/%s\": no callable is registered under \"%s\".", command->get_full_name(), command->get_call_name()));
	}
	Array results;
	error = callables->call_checked(command->get_call_name(), Array({ arguments }), false, results);
	flush_output();
	if (error != OK) {
		return _result(ERR_SCRIPT_FAILED, vformat("\"/%s\" failed: %s.", command->get_full_name(), error_names[error]));
	}
	return _result(OK, String(), results.is_empty() ? Variant() : results[0]);
}

PackedStringArray CommandServer::complete(const String &p_line) {
	PackedStringArray result;
	LocalVector<Token> tokens;
	String message;
	const String line = p_line.trim_prefix("/");
	if (tokenize(line, tokens, message) != OK) {
		return result;
	}
	// The word being typed; a line ending with a space starts a new one.
	String prefix;
	if (!line.is_empty() && line[line.length() - 1] != ' ' && line[line.length() - 1] != '\t' && !tokens.is_empty()) {
		prefix = tokens[tokens.size() - 1].text;
		tokens.resize(tokens.size() - 1);
	}
	HashSet<String> found;
	if (prefix.begins_with("{")) {
		if (TextInsertionServer::get_singleton()) {
			for (const String &name : TextInsertionServer::get_singleton()->get_names()) {
				found.insert("{" + name + "}");
			}
		}
	} else {
		const int count = tokens.size();
		if (count == 0) {
			found.insert(HELP);
		}
		const TypedArray<Command> commands = get_commands();
		if (count == 1 && !tokens[0].quoted && tokens[0].text == HELP) {
			// `/help <domain>`: the domains a typed line may use.
			for (int i = 0; i < commands.size(); i++) {
				const Ref<Command> command = commands[i];
				if (!command->get_flags().has_flag(Command::FLAG_HIDDEN) && _is_allowed(command.ptr(), true)) {
					found.insert(command->get_domain());
				}
			}
		}
		for (int i = 0; i < commands.size(); i++) {
			const Ref<Command> command = commands[i];
			if (command->get_flags().has_flag(Command::FLAG_HIDDEN) || !_is_allowed(command.ptr(), true)) {
				continue;
			}
			const TypedArray<DataTableColumn> columns = command->get_parameters().is_valid() ? command->get_parameters()->get_columns() : TypedArray<DataTableColumn>();
			PackedStringArray names;
			Vector<int64_t> values;
			if (count == 0) {
				found.insert(command->get_domain());
				const int enum_column = command->get_enum_column();
				if (command->get_flags().has_flag(Command::FLAG_SHORT_VALUES) && enum_column >= 0) {
					Command::get_enum_items(Object::cast_to<DataTableColumn>(columns[enum_column]), names, values);
					for (const String &name : names) {
						found.insert(name.to_lower());
					}
				}
				continue;
			}
			if (tokens[0].text != command->get_domain()) {
				continue;
			}
			// The name words, then the subcommand, then the enum values of the parameter at that position.
			const Vector<String> &words = command->get_name_words();
			int index = 1;
			bool matches = true;
			for (; index - 1 < words.size() && index < count && matches; index++) {
				matches = tokens[index].text == words[index - 1];
			}
			if (!matches) {
				continue;
			}
			if (index - 1 < words.size()) {
				found.insert(words[index - 1]);
				continue;
			}
			if (!command->get_subcommand().is_empty()) {
				if (index == count) {
					found.insert(command->get_subcommand());
					continue;
				}
				if (tokens[index].text != command->get_subcommand()) {
					continue;
				}
				index++;
			}
			const int column_index = count - index;
			if (column_index >= 0 && column_index < columns.size()) {
				Command::get_enum_items(Object::cast_to<DataTableColumn>(columns[column_index]), names, values);
				for (const String &name : names) {
					found.insert(name);
				}
			}
		}
	}
	for (const String &candidate : found) {
		if (candidate.begins_with(prefix)) {
			result.push_back(candidate);
		}
	}
	result.sort();
	return result;
}

// History.

void CommandServer::_load_history() {
	String path;
	{
		MutexLock lock(mutex);
		if (history_loaded) {
			return;
		}
		history_loaded = true;
		path = history_path;
	}
	if (path.is_empty() || Engine::get_singleton()->is_editor_hint() || !FileAccess::exists(path)) {
		return;
	}
	const PackedStringArray lines = FileAccess::get_file_as_string(path).split("\n", false);
	MutexLock lock(mutex);
	for (const String &saved : lines) {
		history.push_back(saved);
	}
	while ((int)history.size() > history_size) {
		history.remove_at(0);
	}
}

void CommandServer::_save_history() const {
	String path;
	String text;
	{
		MutexLock lock(mutex);
		path = history_path;
		for (const String &line : history) {
			text += line + "\n";
		}
	}
	if (path.is_empty() || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
	if (file.is_valid()) {
		file->store_string(text);
	}
}

PackedStringArray CommandServer::get_history() {
	_load_history();
	PackedStringArray result;
	MutexLock lock(mutex);
	for (const String &line : history) {
		result.push_back(line);
	}
	return result;
}

void CommandServer::clear_history() {
	{
		MutexLock lock(mutex);
		history.clear();
		history_loaded = true;
	}
	_save_history();
}

void CommandServer::set_history_size(int p_size) {
	MutexLock lock(mutex);
	history_size = MAX(0, p_size);
	while ((int)history.size() > history_size) {
		history.remove_at(0);
	}
}

int CommandServer::get_history_size() const {
	MutexLock lock(mutex);
	return history_size;
}

void CommandServer::set_history_path(const String &p_path) {
	MutexLock lock(mutex);
	history_path = p_path;
	history.clear();
	history_loaded = false;
}

String CommandServer::get_history_path() const {
	MutexLock lock(mutex);
	return history_path;
}

// Engine log.

void CommandServer::queue_output(const String &p_text, OutputLevel p_level) {
	MutexLock lock(queue_mutex);
	CommandServer *server = singleton;
	if (!server) {
		return;
	}
	if ((int)server->queue.size() >= MAX_QUEUED_LINES) {
		server->dropped_lines++;
		return;
	}
	QueuedLine line;
	line.text = p_text;
	line.level = p_level;
	server->queue.push_back(line);
}

void CommandServer::flush_output() {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "CommandServer: flush_output() must be called on the main thread.");
	logging_enabled.store(!Engine::get_singleton()->is_editor_hint() && has_connections(SNAME("output_added")), std::memory_order_relaxed);
	LocalVector<QueuedLine> lines;
	int dropped = 0;
	{
		MutexLock lock(queue_mutex);
		if (queue.is_empty() && dropped_lines == 0) {
			return;
		}
		SWAP(lines, queue);
		dropped = dropped_lines;
		dropped_lines = 0;
	}
	for (const QueuedLine &line : lines) {
		_emit(line.text, line.level);
	}
	if (dropped > 0) {
		_emit(vformat("%d output lines were dropped.", dropped), OUTPUT_WARNING);
	}
}

void CommandServer::finish() {
	logging_enabled.store(false);
	{
		MutexLock lock(mutex);
		registered.clear();
		index_dirty = true;
		cheat_codes.clear();
		cheats_fired.clear();
		project_cheats_loaded.store(true);
		cheat_index_dirty.store(true);
	}
	_update_index();
	_update_cheat_index();
	MutexLock lock(queue_mutex);
	queue.clear();
}

void CommandServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_commands", "commands"), &CommandServer::add_commands);
	ClassDB::bind_method(D_METHOD("remove_commands", "commands"), &CommandServer::remove_commands);
	ClassDB::bind_method(D_METHOD("get_commands"), &CommandServer::get_commands);
	ClassDB::bind_method(D_METHOD("resolve", "line"), &CommandServer::resolve);
	ClassDB::bind_method(D_METHOD("run", "line", "typed"), &CommandServer::run, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("complete", "line"), &CommandServer::complete);
	ClassDB::bind_method(D_METHOD("add_cheat_code", "code"), &CommandServer::add_cheat_code);
	ClassDB::bind_method(D_METHOD("remove_cheat_code", "code"), &CommandServer::remove_cheat_code);
	ClassDB::bind_method(D_METHOD("get_cheat_codes"), &CommandServer::get_cheat_codes);
	ClassDB::bind_method(D_METHOD("set_enabled_kinds", "kinds"), &CommandServer::set_enabled_kinds);
	ClassDB::bind_method(D_METHOD("get_enabled_kinds"), &CommandServer::get_enabled_kinds);
	ClassDB::bind_method(D_METHOD("is_console_available"), &CommandServer::is_console_available);
	ClassDB::bind_method(D_METHOD("get_history"), &CommandServer::get_history);
	ClassDB::bind_method(D_METHOD("clear_history"), &CommandServer::clear_history);
	ClassDB::bind_method(D_METHOD("set_history_size", "size"), &CommandServer::set_history_size);
	ClassDB::bind_method(D_METHOD("get_history_size"), &CommandServer::get_history_size);
	ClassDB::bind_method(D_METHOD("set_history_path", "path"), &CommandServer::set_history_path);
	ClassDB::bind_method(D_METHOD("get_history_path"), &CommandServer::get_history_path);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "enabled_kinds", PROPERTY_HINT_FLAGS, "Chat,Gameplay,Debug,API,Cheat"), "set_enabled_kinds", "get_enabled_kinds");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "history_size", PROPERTY_HINT_RANGE, "0,1000,1,or_greater"), "set_history_size", "get_history_size");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "history_path"), "set_history_path", "get_history_path");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "history"), "", "get_history");

	ADD_SIGNAL(MethodInfo("cheat_code_matched", PropertyInfo(Variant::OBJECT, "code", PROPERTY_HINT_RESOURCE_TYPE, CheatCode::get_class_static()), PropertyInfo(Variant::OBJECT, "result", PROPERTY_HINT_RESOURCE_TYPE, CommandResult::get_class_static())));
	ADD_SIGNAL(MethodInfo("output_added", PropertyInfo(Variant::STRING, "text"), PropertyInfo(Variant::INT, "level", PROPERTY_HINT_ENUM, "", PROPERTY_USAGE_CLASS_IS_ENUM, "CommandServer.OutputLevel")));

	BIND_ENUM_CONSTANT(OUTPUT_INFO);
	BIND_ENUM_CONSTANT(OUTPUT_WARNING);
	BIND_ENUM_CONSTANT(OUTPUT_ERROR);
	BIND_ENUM_CONSTANT(OUTPUT_COMMAND);
}

CommandServer::CommandServer() {
	enabled_kinds.set_flag(Command::KIND_CHAT);
	enabled_kinds.set_flag(Command::KIND_GAMEPLAY);
#ifdef DEBUG_ENABLED
	enabled_kinds.set_flag(Command::KIND_DEBUG);
#endif
	{
		MutexLock lock(queue_mutex);
		singleton = this;
	}
	if (OS::get_singleton()) {
		OS::get_singleton()->add_logger(memnew(CommandLogger));
	}
}

CommandServer::~CommandServer() {
	finish();
	MutexLock lock(queue_mutex);
	singleton = nullptr;
}
