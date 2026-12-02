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
	completion_list.clear();
	completion_index = -1;
	completion_text = String();
}

void CommandLine::_set_line(const String &p_text) {
	set_text(p_text);
	set_caret_column(p_text.length());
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
		_set_line(history[history_index]);
	} else if (history_index != -1) {
		history_index++;
		if (history_index >= count) {
			history_index = -1;
			_set_line(draft);
		} else {
			_set_line(history[history_index]);
		}
	}
}

void CommandLine::_complete() {
	CommandServer *server = CommandServer::get_singleton();
	if (!server) {
		return;
	}
	const String text = get_text();
	if (!completion_list.is_empty() && text == completion_text) {
		completion_index = (completion_index + 1) % completion_list.size();
		completion_text = completion_list[completion_index];
		_set_line(completion_text);
		return;
	}
	completion_list = server->complete(text);
	completion_index = -1;
	completion_text = String();
	const int count = completion_list.size();
	if (count == 0) {
		return;
	}
	if (count == 1) {
		_set_line(completion_list[0] + " ");
		completion_list.clear();
		return;
	}
	String common = completion_list[0];
	for (const String &candidate : completion_list) {
		int length = 0;
		while (length < common.length() && length < candidate.length() && common[length] == candidate[length]) {
			length++;
		}
		common = common.substr(0, length);
	}
	if (common.length() > text.length()) {
		_set_line(common);
	}
	completion_text = get_text();
	emit_signal(SNAME("completions_listed"), completion_list);
}

void CommandLine::_text_submitted(const String &p_text) {
	submit(p_text);
}

void CommandLine::_text_changed(const String &p_text) {
	// Typing leaves the history; our own set_text() calls do not emit text_changed.
	history_index = -1;
}

Ref<CommandResult> CommandLine::submit(const String &p_line) {
	if (Engine::get_singleton()->is_editor_hint() || !CommandServer::get_singleton()) {
		return CommandResult::create(ERR_UNAVAILABLE, "The command line does not run commands in the editor.");
	}
	clear();
	_reset_navigation();
	Ref<CommandResult> result = CommandServer::get_singleton()->execute(p_line);
	emit_signal(SNAME("executed"), result);
	return result;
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

	ADD_SIGNAL(MethodInfo("executed", PropertyInfo(Variant::OBJECT, "result", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT, "CommandResult")));
	ADD_SIGNAL(MethodInfo("completions_listed", PropertyInfo(Variant::PACKED_STRING_ARRAY, "candidates")));
}

CommandLine::CommandLine() {
	set_keep_editing_on_text_submit(true);
	connect(SNAME("text_submitted"), callable_mp(this, &CommandLine::_text_submitted));
	connect(SNAME("text_changed"), callable_mp(this, &CommandLine::_text_changed));
}
