/**************************************************************************/
/*  console.h                                                             */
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

#include "core/templates/hash_set.h"
#include "scene/gui/control.h"

class LineEdit;
class RichTextLabel;

// An in-app console: an input line and a log on top of ConsoleServer. It only calls execute(), complete() and get_history() and listens to output_added.
class Console : public Control {
	GDCLASS(Console, Control);

	static constexpr int64_t TAP_MAX_MSEC = 500;
	static constexpr real_t TAP_MAX_MOVE = 40;

	LineEdit *input_edit = nullptr;
	RichTextLabel *log_label = nullptr;

	StringName open_action;
	bool touch_open_enabled = true;
	int max_lines = 500;

	bool open_state = false;
	ObjectID previous_focus;

	// History: -1 = not browsing; draft is the line typed before the first Up.
	int history_index = -1;
	String draft;
	// The text we set ourselves (history or completion), to tell it from typing.
	String own_text;

	PackedStringArray completion_list;
	int completion_index = -1;
	String completion_text;

	// Three-finger tap: touches that are down, and the time the third one went down.
	HashSet<int> touches_down;
	bool tap_candidate = false;
	bool log_empty = true;
	uint64_t tap_start_msec = 0;
	real_t tap_move = 0;

	struct ThemeCache {
		Ref<StyleBox> panel_style;
		Ref<Font> font;
		int font_size = 0;
		Color font_color;
		Color warning_color;
		Color error_color;
		Color command_color;
		int separation = 0;
	} theme_cache;

	bool _is_runtime() const;
	bool _is_available() const;
	void _update_state();
	void _set_input_text(const String &p_text);
	void _reset_navigation();
	void _history_step(int p_direction);
	void _complete();
	void _append(const String &p_text, int p_level);
	void _trim_log();
	void _fit(Control *p_child, const Rect2 &p_rect);
	void _layout();

	void _input_gui_input(const Ref<InputEvent> &p_event);
	void _text_submitted(const String &p_text);
	void _text_changed(const String &p_text);
	void _output_added(const String &p_text, int p_level);
	void _handle_touch(const Ref<InputEvent> &p_event);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	void input(const Ref<InputEvent> &p_event) override;

public:
	void open();
	void close();
	void toggle();
	bool is_open() const;

	void submit(const String &p_line);
	void clear();

	void set_open_action(const StringName &p_action);
	StringName get_open_action() const;
	void set_touch_open_enabled(bool p_enabled);
	bool is_touch_open_enabled() const;
	void set_max_lines(int p_lines);
	int get_max_lines() const;

	// Not bound: the internal children, for tests.
	LineEdit *get_input_edit() const { return input_edit; }
	RichTextLabel *get_log() const { return log_label; }

	Size2 get_minimum_size() const override;

	Console();
};
