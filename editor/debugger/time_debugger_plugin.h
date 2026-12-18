/**************************************************************************/
/*  time_debugger_plugin.h                                                */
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

#include "core/templates/hash_map.h"
#include "editor/debugger/editor_debugger_plugin.h"
#include "scene/gui/box_container.h"

class Button;
class ClockCalendar;
class ClockDateEditor;
class ConfirmationDialog;
class Label;
class LineEdit;
class SpinBox;
class Timer;
class Tree;

// "Time" tab of the debugger (#790): the clocks of the TimeServer of the running game (name, kind, time, speed,
// paused) and the timers of the selected clock (name, time left, state). Asks the game four times a second, only while
// the tab is visible. Pause, speed and "Set time..." work on project clocks only; the built-in clocks are read-only.
class TimeDebuggerPanel : public VBoxContainer {
	GDCLASS(TimeDebuggerPanel, VBoxContainer);

	static constexpr double REFRESH_SECONDS = 0.25;

	Ref<EditorDebuggerSession> session;
	Tree *clocks = nullptr;
	Tree *timers = nullptr;
	Label *selected_label = nullptr;
	Button *pause_button = nullptr;
	SpinBox *speed_box = nullptr;
	Button *set_time_button = nullptr;
	ConfirmationDialog *set_time_dialog = nullptr;
	LineEdit *set_time_edit = nullptr;
	Label *set_time_label = nullptr;
	ClockDateEditor *set_time_date = nullptr; // Simulation clocks: year, month, day, hour, minute.
	Ref<ClockCalendar> set_time_calendar;
	bool set_time_simulation = false;
	Timer *refresh_timer = nullptr;
	StringName selected;
	int selected_kind = 0;
	bool selected_builtin = true;
	bool updating = false;

	void _refresh();
	void _update_running();
	void _clock_selected();
	void _pause_toggled(bool p_paused);
	void _speed_changed(double p_speed);
	void _set_time_pressed();
	void _set_time_confirmed();
	void _update_controls();
	void _session_stopped();

protected:
	void _notification(int p_what);

public:
	void set_state(const Array &p_clocks, const StringName &p_selected, const Array &p_timers);
	void clear();
	StringName get_selected() const { return selected; }
	Tree *get_clocks_tree() const { return clocks; }
	Tree *get_timers_tree() const { return timers; }

	TimeDebuggerPanel(const Ref<EditorDebuggerSession> &p_session);
};

class TimeDebuggerPlugin : public EditorDebuggerPlugin {
	GDCLASS(TimeDebuggerPlugin, EditorDebuggerPlugin);

	HashMap<int, ObjectID> panels; // Session index -> tab.

public:
	virtual void setup_session(int p_session) override;
	virtual bool capture(const String &p_message, const Array &p_data, int p_session) override;
	virtual bool has_capture(const String &p_capture) const override;
};
