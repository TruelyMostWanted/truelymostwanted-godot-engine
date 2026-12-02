/**************************************************************************/
/*  command_line.cpp                                                      */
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

#include "command_line.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

void CommandLine::_reset_navigation() {
	history_index = -1;
	draft = String();
	completions.clear();
	completion_index = -1;
	completion_text = String();
	completion_head = String();
}

void CommandLine::_set_line(const String &p_text) {
	set_text(p_text);
	set_caret_column(p_text.length());
}

String CommandLine::_history_line(const String &p_entry) const {
	// The server stores lines with `/`; a custom prefix is swapped back so the entry runs again.
	if (command_prefix == "/" || command_prefix.is_empty() || !p_entry.begins_with("/")) {
		return p_entry;
	}
	return command_prefix + p_entry.substr(1);
}

void CommandLine::_history_step(int p_direction) {
	CommandServer *server = CommandServer::get_singleton();
	if (!server) {
		return;
	}
	const PackedStringArray history = server->get_history();
	const int count = history.size();
	if (p_direction < 0) {
		if (count == 0) {
			return;
		}
		if (history_index == -1) {
			draft = get_text();
			history_index = count - 1;
		} else {
			history_index = MAX(history_index - 1, 0);
		}
		_set_line(_history_line(history[history_index]));
	} else if (history_index != -1) {
		history_index++;
		if (history_index >= count) {
			history_index = -1;
			_set_line(draft);
		} else {
			_set_line(_history_line(history[history_index]));
		}
	}
}

bool CommandLine::_is_command(const String &p_text) const {
	return command_prefix.is_empty() || p_text.begins_with(command_prefix);
}

void CommandLine::_complete() {
	CommandServer *server = CommandServer::get_singleton();
	const String line_text = get_text();
	if (!server || !_is_command(line_text)) {
		return;
	}
	if (!completions.is_empty() && line_text == completion_text) {
		completion_index = (completion_index + 1) % completions.size();
		completion_text = completion_head + completions[completion_index];
		_set_line(completion_text);
		return;
	}
	// The server completes the last word (never the prefix); a line ending with a space starts a new one.
	const int word_start = MAX(line_text.rfind_char(' ') + 1, command_prefix.length());
	completion_head = line_text.substr(0, word_start);
	completions = server->complete(command_prefix.is_empty() ? "/" + line_text : "/" + line_text.substr(command_prefix.length()));
	completion_index = -1;
	completion_text = String();
	const int count = completions.size();
	if (count == 0) {
		return;
	}
	if (count == 1) {
		_set_line(completion_head + completions[0] + " ");
		completions.clear();
		return;
	}
	String common = completions[0];
	for (const String &candidate : completions) {
		int length = 0;
		while (length < common.length() && length < candidate.length() && common[length] == candidate[length]) {
			length++;
		}
		common = common.substr(0, length);
	}
	if (completion_head.length() + common.length() > line_text.length()) {
		_set_line(completion_head + common);
	}
	completion_text = get_text();
	emit_signal(SNAME("completions_listed"), completions);
}

void CommandLine::_text_submitted(const String &p_text) {
	submit(p_text);
}

void CommandLine::_text_changed(const String &p_text) {
	// Typing leaves the history; our own set_text() calls do not emit text_changed.
	history_index = -1;
}

Ref<CommandResult> CommandLine::submit(const String &p_line) {
	if (Engine::get_singleton()->is_editor_hint()) {
		return CommandResult::create(ERR_UNAVAILABLE, "The command line does not run commands in the editor.");
	}
	clear();
	_reset_navigation();
	if (p_line.strip_edges().is_empty()) {
		return Ref<CommandResult>();
	}
	if (!_is_command(p_line)) {
		emit_signal(SNAME("text_submitted_plain"), p_line);
		return Ref<CommandResult>();
	}
	CommandServer *server = CommandServer::get_singleton();
	if (!server) {
		return CommandResult::create(ERR_UNAVAILABLE, "CommandServer is not available.");
	}
	// The server knows `/`: a custom prefix is swapped for it, and the history swaps it back on recall.
	const String line = command_prefix == "/" || command_prefix.is_empty() ? p_line : "/" + p_line.substr(command_prefix.length());
	Ref<CommandResult> result = server->run(line, true);
	emit_signal(SNAME("executed"), result);
	return result;
}

void CommandLine::set_command_prefix(const String &p_prefix) {
	command_prefix = p_prefix;
	_reset_navigation();
}

String CommandLine::get_command_prefix() const {
	return command_prefix;
}

void CommandLine::gui_input(const Ref<InputEvent> &p_event) {
	Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed()) {
		switch (key->get_keycode()) {
			case Key::UP: {
				_history_step(-1);
				accept_event();
				return;
			}
			case Key::DOWN: {
				_history_step(1);
				accept_event();
				return;
			}
			case Key::TAB: {
				_complete();
				accept_event();
				return;
			}
			default: {
			} break;
		}
	}
	LineEdit::gui_input(p_event);
}

void CommandLine::_bind_methods() {
	ClassDB::bind_method(D_METHOD("submit", "line"), &CommandLine::submit);

	ClassDB::bind_method(D_METHOD("set_command_prefix", "prefix"), &CommandLine::set_command_prefix);
	ClassDB::bind_method(D_METHOD("get_command_prefix"), &CommandLine::get_command_prefix);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "command_prefix"), "set_command_prefix", "get_command_prefix");

	ADD_SIGNAL(MethodInfo("text_submitted_plain", PropertyInfo(Variant::STRING, "text")));
	ADD_SIGNAL(MethodInfo("executed", PropertyInfo(Variant::OBJECT, "result", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, "CommandResult")));
	ADD_SIGNAL(MethodInfo("completions_listed", PropertyInfo(Variant::PACKED_STRING_ARRAY, "candidates")));
}

CommandLine::CommandLine() {
	set_keep_editing_on_text_submit(true);
	connect(SNAME("text_submitted"), callable_mp(this, &CommandLine::_text_submitted));
	connect(SNAME("text_changed"), callable_mp(this, &CommandLine::_text_changed));
}
