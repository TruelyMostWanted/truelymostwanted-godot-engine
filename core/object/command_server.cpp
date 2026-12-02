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
#include "core/io/logger.h"
#include "core/object/callable_server.h"
#include "core/object/class_db.h"
#include "core/object/command.h"
#include "core/os/os.h"
#include "core/os/thread.h"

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

void CommandServer::_emit(const String &p_text, OutputLevel p_level) {
	const bool was_emitting = emitting;
	emitting = true;
	emit_signal(SNAME("output_added"), p_text, p_level);
	emitting = was_emitting;
}

void CommandServer::register_settings() {
	GLOBAL_DEF_BASIC(PropertyInfo(Variant::INT, SETTING_AVAILABILITY, PROPERTY_HINT_ENUM, "Debug Only,Always,Never"), AVAILABILITY_DEBUG_ONLY);
}

bool CommandServer::is_available() const {
	switch (GLOBAL_GET_CACHED(int, SETTING_AVAILABILITY)) {
		case AVAILABILITY_ALWAYS:
			return true;
		case AVAILABILITY_NEVER:
			return false;
		default:
#ifdef DEBUG_ENABLED
			return true;
#else
			return false;
#endif
	}
}

Error CommandServer::tokenize(const String &p_line, Vector<String> &r_tokens, String &r_error) {
	r_tokens.clear();
	String current;
	bool in_token = false;
	bool in_quotes = false;
	const int length = p_line.length();
	for (int i = 0; i < length; i++) {
		const char32_t c = p_line[i];
		if (in_quotes) {
			if (c == '\\' && i + 1 < length && (p_line[i + 1] == '"' || p_line[i + 1] == '\\')) {
				i++;
				current += p_line[i];
			} else if (c == '"') {
				in_quotes = false;
			} else {
				current += c;
			}
		} else if (c == ' ' || c == '\t') {
			if (in_token) {
				r_tokens.push_back(current);
				current = String();
				in_token = false;
			}
		} else {
			if (c == '"') {
				in_quotes = true;
			} else {
				current += c;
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

bool CommandServer::_parse_int(const String &p_token, int64_t p_min, int64_t p_max, int64_t &r_value) {
	if (!p_token.is_valid_int()) {
		return false;
	}
	// to_int() saturates silently: a number with 19 or more digits is compared with the text of the limit.
	const bool negative = p_token.begins_with("-");
	String digits = p_token.trim_prefix("+").trim_prefix("-");
	while (digits.length() > 1 && digits[0] == '0') {
		digits = digits.substr(1);
	}
	const String limit = negative ? String("9223372036854775808") : String("9223372036854775807");
	if (digits.length() > limit.length() || (digits.length() == limit.length() && limit < digits)) {
		return false;
	}
	r_value = p_token.to_int();
	return r_value >= p_min && r_value <= p_max;
}

bool CommandServer::convert_token(const String &p_token, Variant::Type p_type, Variant &r_value) {
	switch (p_type) {
		case Variant::NIL:
		case Variant::STRING:
			r_value = p_token;
			return true;
		case Variant::STRING_NAME:
			r_value = StringName(p_token);
			return true;
		case Variant::NODE_PATH:
			r_value = NodePath(p_token);
			return true;
		case Variant::INT: {
			int64_t integer = 0;
			if (!_parse_int(p_token, INT64_MIN, INT64_MAX, integer)) {
				return false;
			}
			r_value = integer;
			return true;
		}
		case Variant::FLOAT:
			if (!p_token.is_valid_float()) {
				return false;
			}
			r_value = p_token.to_float();
			return true;
		case Variant::BOOL: {
			const String lower = p_token.to_lower();
			if (lower == "true" || lower == "1" || lower == "on") {
				r_value = true;
				return true;
			}
			if (lower == "false" || lower == "0" || lower == "off") {
				r_value = false;
				return true;
			}
			return false;
		}
		case Variant::VECTOR2:
		case Variant::VECTOR2I:
		case Variant::VECTOR3:
		case Variant::VECTOR3I: {
			const bool integer = p_type == Variant::VECTOR2I || p_type == Variant::VECTOR3I;
			const int count = (p_type == Variant::VECTOR2 || p_type == Variant::VECTOR2I) ? 2 : 3;
			const Vector<String> parts = p_token.split(",");
			if (parts.size() != count) {
				return false;
			}
			double values[3] = {};
			int64_t integers[3] = {};
			for (int i = 0; i < count; i++) {
				const String part = parts[i].strip_edges();
				if (integer) {
					if (!_parse_int(part, INT32_MIN, INT32_MAX, integers[i])) {
						return false;
					}
				} else {
					if (!part.is_valid_float()) {
						return false;
					}
					values[i] = part.to_float();
				}
			}
			if (p_type == Variant::VECTOR2) {
				r_value = Vector2(values[0], values[1]);
			} else if (p_type == Variant::VECTOR2I) {
				r_value = Vector2i(integers[0], integers[1]);
			} else if (p_type == Variant::VECTOR3) {
				r_value = Vector3(values[0], values[1], values[2]);
			} else {
				r_value = Vector3i(integers[0], integers[1], integers[2]);
			}
			return true;
		}
		default:
			return false;
	}
}

void CommandServer::_parameters_from_method(const Callable &p_callable, Command &r_command) {
	// Only an object method (also with bound arguments) has a method info; asking a custom callable for its method prints an error.
	const Callable *base = p_callable.get_base_comparator();
	const Object *object = base->is_standard() ? base->get_object() : nullptr;
	if (object && p_callable.get_unbound_arguments_count() == 0) {
		const StringName method = base->get_method();
		List<MethodInfo> methods;
		object->get_method_list(&methods);
		for (const MethodInfo &info : methods) {
			if (info.name != method) {
				continue;
			}
			if (info.flags & METHOD_FLAG_VARARG) {
				break;
			}
			const int total = info.arguments.size();
			const int first_default = total - info.default_arguments.size();
			// Bound arguments fill the last parameters.
			const int count = MAX(0, total - p_callable.get_bound_arguments_count());
			for (int i = 0; i < count; i++) {
				const PropertyInfo &argument = info.arguments[i];
				Command::Parameter parameter;
				parameter.name = argument.name;
				parameter.type = argument.type;
				if (i >= first_default) {
					parameter.has_default = true;
					parameter.default_value = info.default_arguments[i - first_default];
				}
				r_command.parameters.push_back(parameter);
			}
			return;
		}
	}
	// A lambda, a callable_mp or a variadic method: every token is a String.
	bool valid = false;
	const int count = p_callable.get_argument_count(&valid);
	r_command.untyped = true;
	r_command.untyped_count = valid ? count : -1;
}

Error CommandServer::_parameters_from_array(const Array &p_parameters, LocalVector<Command::Parameter> &r_parameters, String &r_error) {
	for (int i = 0; i < p_parameters.size(); i++) {
		if (p_parameters[i].get_type() != Variant::DICTIONARY) {
			r_error = vformat("Parameter %d is not a Dictionary.", i);
			return ERR_INVALID_PARAMETER;
		}
		const Dictionary info = p_parameters[i];
		Command::Parameter parameter;
		parameter.name = info.get("name", String());
		if (parameter.name.is_empty()) {
			r_error = vformat("Parameter %d has no \"name\".", i);
			return ERR_INVALID_PARAMETER;
		}
		const int type = info.get("type", Variant::NIL);
		if (type < 0 || type >= Variant::VARIANT_MAX) {
			r_error = vformat("Parameter \"%s\" has an invalid \"type\".", parameter.name);
			return ERR_INVALID_PARAMETER;
		}
		parameter.type = Variant::Type(type);
		parameter.has_default = info.has("default");
		parameter.default_value = info.get("default", Variant());
		parameter.hint = info.get("hint", String());
		r_parameters.push_back(parameter);
	}
	return OK;
}

Ref<Command> CommandServer::add_command(const String &p_name, const Callable &p_callable, const String &p_description, BitField<Command::Flags> p_flags, const Array &p_parameters) {
	ERR_FAIL_COND_V_MSG(p_name.is_empty() || p_name.contains_char(' ') || p_name.contains_char('\t') || p_name.contains_char('"'), Ref<Command>(), vformat("CommandServer: The command name \"%s\" must not be empty or contain spaces or quotes.", p_name));
	ERR_FAIL_COND_V_MSG(p_callable.is_null(), Ref<Command>(), vformat("CommandServer: Cannot add the command \"%s\" with a null callable.", p_name));
	Ref<Command> command;
	command.instantiate();
	command->name = p_name;
	command->callable = p_callable;
	command->description = p_description;
	command->flags = p_flags;
	if (p_parameters.is_empty()) {
		_parameters_from_method(p_callable, **command);
	} else {
		String error;
		ERR_FAIL_COND_V_MSG(_parameters_from_array(p_parameters, command->parameters, error) != OK, Ref<Command>(), vformat("CommandServer: Cannot add the command \"%s\": %s", p_name, error));
	}
	bool exists = false;
	{
		MutexLock lock(mutex);
		const Ref<Command> *existing = commands.getptr(p_name);
		exists = existing && !CallableServer::is_dead((*existing)->callable);
		if (!exists) {
			commands[p_name] = command;
		}
	}
	ERR_FAIL_COND_V_MSG(exists, Ref<Command>(), vformat("CommandServer: A command named \"%s\" already exists.", p_name));
	return command;
}

bool CommandServer::remove_command(const String &p_name) {
	MutexLock lock(mutex);
	return commands.erase(p_name);
}

bool CommandServer::_find_command(const String &p_name, Ref<Command> &r_command) {
	MutexLock lock(mutex);
	const Ref<Command> *command = commands.getptr(p_name);
	if (!command) {
		return false;
	}
	if (CallableServer::is_dead((*command)->callable)) {
		commands.erase(p_name);
		return false;
	}
	r_command = *command;
	return true;
}

bool CommandServer::has_command(const String &p_name) {
	Ref<Command> command;
	return _find_command(p_name, command);
}

TypedArray<Command> CommandServer::get_commands(bool p_include_hidden) {
	Vector<Ref<Command>> found;
	{
		MutexLock lock(mutex);
		LocalVector<String> dead;
		for (const KeyValue<String, Ref<Command>> &kv : commands) {
			if (CallableServer::is_dead(kv.value->callable)) {
				dead.push_back(kv.key);
			} else if (p_include_hidden || !kv.value->flags.has_flag(Command::COMMAND_HIDDEN)) {
				found.push_back(kv.value);
			}
		}
		for (const String &dead_name : dead) {
			commands.erase(dead_name);
		}
	}
	struct NameLess {
		bool operator()(const Ref<Command> &p_a, const Ref<Command> &p_b) const { return p_a->name < p_b->name; }
	};
	found.sort_custom<NameLess>();
	TypedArray<Command> result;
	for (const Ref<Command> &command : found) {
		result.push_back(command);
	}
	return result;
}

Ref<Command> CommandServer::get_command(const String &p_name) {
	Ref<Command> command;
	_find_command(p_name, command);
	return command;
}

Ref<CommandResult> CommandServer::_result(Error p_error, const String &p_message, const Variant &p_value) {
	if (p_error != OK) {
		_emit(p_message, OUTPUT_ERROR);
	} else if (p_value.get_type() != Variant::NIL) {
		_emit(String(p_value), OUTPUT_INFO);
	}
	return CommandResult::create(p_error, p_message, p_value);
}

Ref<CommandResult> CommandServer::execute(const String &p_line) {
	ERR_FAIL_COND_V_MSG(!Thread::is_main_thread(), CommandResult::create(ERR_UNAVAILABLE, "execute() runs on the main thread only."), "CommandServer: execute() must be called on the main thread.");
	if (!is_available()) {
		return CommandResult::create(ERR_UNAVAILABLE, vformat("The console is not available in this build (project setting \"%s\").", SETTING_AVAILABILITY));
	}
	Vector<String> tokens;
	String parse_error;
	const Error parse_result = tokenize(p_line, tokens, parse_error);
	if (parse_result == OK && tokens.is_empty()) {
		return CommandResult::create(OK, String());
	}

	{
		MutexLock lock(mutex);
		if (history_size > 0 && (history.is_empty() || history[history.size() - 1] != p_line)) {
			history.push_back(p_line);
			while ((int)history.size() > history_size) {
				history.remove_at(0);
			}
		}
	}
	flush_output();
	_emit(p_line, OUTPUT_COMMAND);
	if (parse_result != OK) {
		return _result(parse_result, parse_error);
	}

	const String &command_name = tokens[0];
	Ref<Command> command;
	if (!_find_command(command_name, command)) {
		return _result(ERR_DOES_NOT_EXIST, vformat("Unknown command \"%s\".", command_name));
	}
	if (command->flags.has_flag(Command::COMMAND_CHEAT) && !cheats_enabled) {
		return _result(ERR_UNAUTHORIZED, vformat("\"%s\" is a cheat and cheats are disabled.", command_name));
	}

	const int token_count = tokens.size() - 1;
	Array arguments;
	if (command->untyped) {
		if (command->untyped_count >= 0 && token_count != command->untyped_count) {
			return _result(ERR_INVALID_PARAMETER, vformat("\"%s\" takes %d parameters, got %d. Usage: %s", command_name, command->untyped_count, token_count, command->get_usage()));
		}
		for (int i = 1; i < tokens.size(); i++) {
			arguments.push_back(tokens[i]);
		}
	} else {
		const int parameter_count = command->parameters.size();
		if (token_count > parameter_count) {
			return _result(ERR_INVALID_PARAMETER, vformat("\"%s\" takes at most %d parameters, got %d. Usage: %s", command_name, parameter_count, token_count, command->get_usage()));
		}
		for (int i = 0; i < parameter_count; i++) {
			const Command::Parameter &parameter = command->parameters[i];
			if (i >= token_count) {
				if (!parameter.has_default) {
					return _result(ERR_INVALID_PARAMETER, vformat("Missing parameter \"%s\" (%s). Usage: %s", parameter.name, Command::type_name(parameter.type), command->get_usage()));
				}
				arguments.push_back(parameter.default_value);
				continue;
			}
			Variant converted;
			if (!convert_token(tokens[i + 1], parameter.type, converted)) {
				return _result(ERR_INVALID_PARAMETER, vformat("Parameter \"%s\" expects %s, got \"%s\". Usage: %s", parameter.name, Command::type_name(parameter.type), tokens[i + 1], command->get_usage()));
			}
			arguments.push_back(converted);
		}
	}

	const int argc = arguments.size();
	LocalVector<const Variant *> argptrs;
	argptrs.resize(argc);
	for (int i = 0; i < argc; i++) {
		argptrs[i] = &arguments[i];
	}
	Variant return_value;
	Callable::CallError call_error;
	command->callable.callp(argptrs.ptr(), argc, return_value, call_error);
	flush_output();
	if (call_error.error != Callable::CallError::CALL_OK) {
		return _result(ERR_SCRIPT_FAILED, Variant::get_callable_error_text(command->callable, argptrs.ptr(), argc, call_error));
	}
	return _result(OK, String(), return_value);
}

PackedStringArray CommandServer::complete(const String &p_prefix) {
	PackedStringArray result;
	if (p_prefix.contains_char(' ') || p_prefix.contains_char('\t')) {
		return result;
	}
	{
		MutexLock lock(mutex);
		for (const KeyValue<String, Ref<Command>> &kv : commands) {
			const Ref<Command> &command = kv.value;
			if (!kv.key.begins_with(p_prefix) || command->flags.has_flag(Command::COMMAND_HIDDEN) || (command->flags.has_flag(Command::COMMAND_CHEAT) && !cheats_enabled) || CallableServer::is_dead(command->callable)) {
				continue;
			}
			result.push_back(kv.key);
		}
	}
	result.sort();
	return result;
}

PackedStringArray CommandServer::get_history() const {
	PackedStringArray result;
	MutexLock lock(mutex);
	for (const String &line : history) {
		result.push_back(line);
	}
	return result;
}

void CommandServer::clear_history() {
	MutexLock lock(mutex);
	history.clear();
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

void CommandServer::set_cheats_enabled(bool p_enabled) {
	cheats_enabled.store(p_enabled);
}

bool CommandServer::is_cheats_enabled() const {
	return cheats_enabled.load();
}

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
	logging_enabled.store(is_available() && !Engine::get_singleton()->is_editor_hint() && has_connections(SNAME("output_added")), std::memory_order_relaxed);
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
		commands.clear();
	}
	MutexLock lock(queue_mutex);
	queue.clear();
}

void CommandServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_command", "name", "callable", "description", "flags", "parameters"), &CommandServer::add_command, DEFVAL(String()), DEFVAL(0), DEFVAL(Array()));
	ClassDB::bind_method(D_METHOD("remove_command", "name"), &CommandServer::remove_command);
	ClassDB::bind_method(D_METHOD("has_command", "name"), &CommandServer::has_command);
	ClassDB::bind_method(D_METHOD("get_commands", "include_hidden"), &CommandServer::get_commands, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_command", "name"), &CommandServer::get_command);
	ClassDB::bind_method(D_METHOD("execute", "line"), &CommandServer::execute);
	ClassDB::bind_method(D_METHOD("complete", "prefix"), &CommandServer::complete);
	ClassDB::bind_method(D_METHOD("is_available"), &CommandServer::is_available);
	ClassDB::bind_method(D_METHOD("get_history"), &CommandServer::get_history);
	ClassDB::bind_method(D_METHOD("clear_history"), &CommandServer::clear_history);
	ClassDB::bind_method(D_METHOD("set_history_size", "size"), &CommandServer::set_history_size);
	ClassDB::bind_method(D_METHOD("get_history_size"), &CommandServer::get_history_size);
	ClassDB::bind_method(D_METHOD("set_cheats_enabled", "enabled"), &CommandServer::set_cheats_enabled);
	ClassDB::bind_method(D_METHOD("is_cheats_enabled"), &CommandServer::is_cheats_enabled);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cheats_enabled"), "set_cheats_enabled", "is_cheats_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "history_size", PROPERTY_HINT_RANGE, "0,1000,1,or_greater"), "set_history_size", "get_history_size");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "history"), "", "get_history");

	ADD_SIGNAL(MethodInfo("output_added", PropertyInfo(Variant::STRING, "text"), PropertyInfo(Variant::INT, "level", PROPERTY_HINT_ENUM, "", PROPERTY_USAGE_CLASS_IS_ENUM, "CommandServer.OutputLevel")));

	BIND_ENUM_CONSTANT(OUTPUT_INFO);
	BIND_ENUM_CONSTANT(OUTPUT_WARNING);
	BIND_ENUM_CONSTANT(OUTPUT_ERROR);
	BIND_ENUM_CONSTANT(OUTPUT_COMMAND);

	BIND_ENUM_CONSTANT(AVAILABILITY_DEBUG_ONLY);
	BIND_ENUM_CONSTANT(AVAILABILITY_ALWAYS);
	BIND_ENUM_CONSTANT(AVAILABILITY_NEVER);
}

CommandServer::CommandServer() {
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
