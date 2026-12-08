/**************************************************************************/
/*  command_line.h                                                        */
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

#include "core/object/command_server.h"
#include "scene/gui/line_edit.h"

// A LineEdit for chat and console: lines that start with `command_prefix` run through CommandServer.run(line, true),
// other lines emit text_submitted_plain. Up/Down walk the history of CommandServer, Tab completes the word before the caret.
class CommandLine : public LineEdit {
	GDCLASS(CommandLine, LineEdit);

	// History: -1 = not browsing; draft is the line typed before the first Up.
	int history_index = -1;
	String draft;

	String command_prefix = "/";

	// Tab: the candidates for the word being typed; the text before that word and the text after the candidate in use.
	PackedStringArray completions;
	int completion_index = -1;
	String completion_text;
	String completion_head;

	void _reset_navigation();
	void _set_line(const String &p_text);
	String _history_line(const String &p_entry) const;
	void _history_step(int p_direction);
	void _complete();
	bool _is_command(const String &p_text) const;
	void _text_submitted(const String &p_text);
	void _text_changed(const String &p_text);

protected:
	static void _bind_methods();

public:
	// Clears the line and runs it when it starts with the prefix (executed), else emits text_submitted_plain. In the editor nothing runs.
	Ref<CommandResult> submit(const String &p_line);

	void set_command_prefix(const String &p_prefix);
	String get_command_prefix() const;

	void gui_input(const Ref<InputEvent> &p_event) override;

	CommandLine();
};
