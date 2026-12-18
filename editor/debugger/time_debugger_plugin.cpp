/**************************************************************************/
/*  time_debugger_plugin.cpp                                              */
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

#include "time_debugger_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/editor_string_names.h"
#include "editor/inspector/clock_inspector_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tree.h"
#include "scene/main/time_server_debugger.h"
#include "scene/main/timer.h"
#include "scene/resources/clock.h"
#include "scene/resources/clock_calendar.h"
#include "scene/scene_string_names.h"

void TimeDebuggerPanel::_refresh() {
	if (session.is_valid() && session->is_active()) {
		Array args;
		args.push_back(selected);
		session->send_message("time:request", args);
	}
}

// Asks only while the tab is visible and a game runs.
void TimeDebuggerPanel::_update_running() {
	const bool run = is_visible_in_tree() && session.is_valid() && session->is_active();
	if (run && refresh_timer->is_stopped()) {
		refresh_timer->start();
		_refresh();
	} else if (!run && !refresh_timer->is_stopped()) {
		refresh_timer->stop();
	}
}

void TimeDebuggerPanel::_session_stopped() {
	refresh_timer->stop();
	clear();
}

void TimeDebuggerPanel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (refresh_timer) {
				_update_running();
			}
		} break;
	}
}

void TimeDebuggerPanel::clear() {
	clocks->clear();
	timers->clear();
	selected_label->set_text(TTR("Run the game to see its clocks."));
	selected_builtin = true;
	_update_controls();
}

static String time_debugger_kind_name(int p_kind) {
	switch (p_kind) {
		case Clock::CLOCK_KIND_REAL:
			return TTR("Real");
		case Clock::CLOCK_KIND_SESSION:
			return TTR("Session");
		case Clock::CLOCK_KIND_PLAY:
			return TTR("Play");
		case Clock::CLOCK_KIND_SIMULATION:
			return TTR("Simulation");
	}
	return String();
}

void TimeDebuggerPanel::_update_controls() {
	const bool editable = !selected_builtin && session.is_valid() && session->is_active();
	pause_button->set_disabled(!editable || selected_kind == Clock::CLOCK_KIND_REAL);
	speed_box->set_editable(editable && selected_kind != Clock::CLOCK_KIND_REAL && selected_kind != Clock::CLOCK_KIND_PLAY);
	set_time_button->set_disabled(!editable || selected_kind == Clock::CLOCK_KIND_REAL);
}

void TimeDebuggerPanel::set_state(const Array &p_clocks, const StringName &p_selected, const Array &p_timers) {
	updating = true;
	clocks->clear();
	TreeItem *root = clocks->create_item();
	TreeItem *to_select = nullptr;
	TreeItem *first_clock = nullptr;
	// The clocks of the project first, they are the ones to look at; the built-in clocks follow.
	Array ordered;
	for (int pass = 0; pass < 2; pass++) {
		for (int idx = 0; idx < p_clocks.size(); idx++) {
			if (bool(Dictionary(p_clocks[idx])["builtin"]) == (pass == 1)) {
				ordered.push_back(p_clocks[idx]);
			}
		}
	}
	const Color gray = clocks->get_theme_color(SNAME("font_readonly_color"), EditorStringName(Editor));
	if (ordered.is_empty() || bool(Dictionary(ordered[0])["builtin"])) {
		TreeItem *hint = clocks->create_item(root);
		hint->set_text(0, TTR("No clocks in the project setting time/clocks"));
		for (int column = 0; column < clocks->get_columns(); column++) {
			hint->set_selectable(column, false);
			hint->set_custom_color(column, gray);
		}
	}
	for (int idx = 0; idx < ordered.size(); idx++) {
		const Dictionary entry = ordered[idx];
		TreeItem *item = clocks->create_item(root);
		if (!first_clock) {
			first_clock = item;
		}
		const StringName name = entry["name"];
		const bool builtin = entry["builtin"];
		item->set_text(0, name);
		item->set_metadata(0, entry);
		item->set_text(1, builtin ? TTR("Built-in") + ", " + time_debugger_kind_name(entry["kind"]) : time_debugger_kind_name(entry["kind"]));
		item->set_text(2, entry["text"]);
		for (int column = 0; column < clocks->get_columns(); column++) {
			item->set_tooltip_text(column, item->get_text(column));
		}
		item->set_text(3, vformat("x%s", String::num(double(entry["scale"]))));
		item->set_text(4, bool(entry["paused"]) ? TTR("Paused") : String());
		for (int column = 1; column < clocks->get_columns(); column++) {
			item->set_text_overrun_behavior(column, TextServer::OVERRUN_NO_TRIMMING);
		}
		if (builtin) {
			item->set_custom_color(0, gray);
		}
		if (name == selected) {
			to_select = item;
		}
	}
	if (!to_select) {
		to_select = first_clock;
	}
	if (to_select) {
		to_select->select(0);
		const Dictionary entry = to_select->get_metadata(0);
		selected = entry["name"];
		selected_kind = entry["kind"];
		selected_builtin = entry["builtin"];
		selected_label->set_text(vformat(selected_builtin ? TTR("Clock %s (built-in, read-only)") : TTR("Clock %s"), selected));
		pause_button->set_pressed_no_signal(entry["paused"]);
		if (!speed_box->get_line_edit()->has_focus()) {
			speed_box->set_value_no_signal(entry["scale"]);
		}
	}

	timers->clear();
	TreeItem *timer_root = timers->create_item();
	if (p_timers.is_empty()) {
		TreeItem *hint = timers->create_item(timer_root);
		hint->set_text(0, TTR("No timers on this clock"));
		for (int column = 0; column < timers->get_columns(); column++) {
			hint->set_selectable(column, false);
			hint->set_custom_color(column, gray);
		}
	}
	for (int idx = 0; idx < p_timers.size(); idx++) {
		const Dictionary entry = p_timers[idx];
		TreeItem *item = timers->create_item(timer_root);
		const String name = entry["name"];
		item->set_text(0, name.is_empty() ? TTR("(unnamed)") : name);
		item->set_text(1, vformat("%s s", String::num(double(entry["left"]), 2)));
		item->set_text(2, !bool(entry["running"]) ? TTR("Stopped") : (bool(entry["paused"]) ? TTR("Paused") : TTR("Running")));
		// A tree column only grows with its text when the cell does not trim it ("10300.95 s" must stay whole).
		item->set_text_overrun_behavior(1, TextServer::OVERRUN_NO_TRIMMING);
		item->set_text_overrun_behavior(2, TextServer::OVERRUN_NO_TRIMMING);
		for (int column = 0; column < timers->get_columns(); column++) {
			item->set_tooltip_text(column, item->get_text(column));
		}
	}
	updating = false;
	_update_controls();
}

void TimeDebuggerPanel::_clock_selected() {
	TreeItem *item = clocks->get_selected();
	if (!item || updating) {
		return;
	}
	const Dictionary entry = item->get_metadata(0);
	selected = entry["name"];
	selected_kind = entry["kind"];
	selected_builtin = entry["builtin"];
	timers->clear();
	_update_controls();
	_refresh();
}

void TimeDebuggerPanel::_pause_toggled(bool p_paused) {
	if (updating || selected_builtin) {
		return;
	}
	Array args;
	args.push_back(selected);
	args.push_back(p_paused);
	session->send_message("time:set_paused", args);
	_refresh();
}

void TimeDebuggerPanel::_speed_changed(double p_speed) {
	if (updating || selected_builtin) {
		return;
	}
	Array args;
	args.push_back(selected);
	args.push_back(p_speed);
	session->send_message("time:set_speed", args);
	_refresh();
}

void TimeDebuggerPanel::_set_time_pressed() {
	TreeItem *item = clocks->get_selected();
	if (!item) {
		return;
	}
	const Dictionary entry = item->get_metadata(0);
	set_time_dialog->set_title(vformat(TTR("Set time of clock %s"), selected));
	set_time_simulation = int(entry["kind"]) == Clock::CLOCK_KIND_SIMULATION;
	set_time_edit->set_visible(!set_time_simulation);
	set_time_date->set_visible(set_time_simulation);
	set_time_calendar.unref();
	if (set_time_simulation) {
		// The date fields follow the calendar of the clock in the game (none: Gregorian).
		if (entry.has("calendar")) {
			const Dictionary calendar_data = entry["calendar"];
			set_time_calendar.instantiate();
			set_time_calendar->set_days_per_month(calendar_data["days_per_month"]);
			set_time_calendar->set_hours_per_day(calendar_data["hours_per_day"]);
			set_time_calendar->set_minutes_per_hour(calendar_data["minutes_per_hour"]);
		}
		set_time_label->set_text(TTR("New date of the clock (a new time starts at second 0)."));
		set_time_date->set_time(set_time_calendar, entry["time"], false);
		set_time_dialog->popup_centered(Size2(420, 0) * EDSCALE);
		set_time_date->get_field(0)->get_line_edit()->grab_focus();
		return;
	}
	set_time_label->set_text(TTR("New time of the clock in seconds (a session clock counts from the start of the game)."));
	set_time_edit->set_text(String::num(double(entry["time"]), 3));
	set_time_dialog->popup_centered(Size2(360, 0) * EDSCALE);
	set_time_edit->grab_focus();
	set_time_edit->select_all();
}

void TimeDebuggerPanel::_set_time_confirmed() {
	if (selected_builtin) {
		return;
	}
	double time = 0.0;
	if (set_time_simulation) {
		time = set_time_date->get_time(set_time_calendar);
	} else {
		const String text = set_time_edit->get_text().strip_edges();
		if (!text.is_valid_float()) {
			return;
		}
		time = text.to_float();
	}
	Array args;
	args.push_back(selected);
	args.push_back(time);
	session->send_message("time:set_time", args);
	_refresh();
}

TimeDebuggerPanel::TimeDebuggerPanel(const Ref<EditorDebuggerSession> &p_session) {
	session = p_session;
	set_name(TTRC("Time"));
	// No clock selected yet: the first answer selects the first clock of the project.

	HBoxContainer *toolbar = memnew(HBoxContainer);
	add_child(toolbar);
	selected_label = memnew(Label);
	selected_label->set_h_size_flags(SIZE_EXPAND_FILL);
	toolbar->add_child(selected_label);
	pause_button = memnew(Button);
	pause_button->set_toggle_mode(true);
	pause_button->set_text(TTR("Pause"));
	pause_button->set_tooltip_text(TTR("Pauses or resumes the selected clock. Not for the built-in clocks."));
	pause_button->connect(SceneStringName(toggled), callable_mp(this, &TimeDebuggerPanel::_pause_toggled));
	toolbar->add_child(pause_button);
	Label *speed_label = memnew(Label);
	speed_label->set_text(TTR("Time Scale"));
	toolbar->add_child(speed_label);
	speed_box = memnew(SpinBox);
	speed_box->set_min(0);
	speed_box->set_max(100000);
	speed_box->set_step(0.01);
	speed_box->set_custom_arrow_step(1);
	speed_box->set_tooltip_text(TTR("Time scale of the selected clock: game seconds per real second."));
	speed_box->connect(SceneStringName(value_changed), callable_mp(this, &TimeDebuggerPanel::_speed_changed));
	toolbar->add_child(speed_box);
	set_time_button = memnew(Button);
	set_time_button->set_text(TTR("Set time..."));
	set_time_button->set_tooltip_text(TTR("Jumps the selected clock to a new time. Not for the built-in clocks and the real clock."));
	set_time_button->connect(SceneStringName(pressed), callable_mp(this, &TimeDebuggerPanel::_set_time_pressed));
	toolbar->add_child(set_time_button);

	// The clocks above, the timers of the selected clock below: both trees get the full width.
	VSplitContainer *split = memnew(VSplitContainer);
	split->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(split);

	clocks = memnew(Tree);
	clocks->set_columns(5);
	clocks->set_column_titles_visible(true);
	clocks->set_column_title(0, TTR("Clock"));
	clocks->set_column_title(1, TTR("Kind"));
	clocks->set_column_title(2, TTR("Time"));
	clocks->set_column_title(3, TTR("Time Scale"));
	clocks->set_column_title(4, TTR("State"));
	clocks->set_column_expand(0, true);
	clocks->set_column_expand(1, false);
	clocks->set_column_expand(3, false);
	clocks->set_column_expand(4, false);
	clocks->set_column_custom_minimum_width(0, 100 * EDSCALE);
	clocks->set_column_custom_minimum_width(1, 150 * EDSCALE);
	clocks->set_column_custom_minimum_width(2, 220 * EDSCALE);
	clocks->set_column_custom_minimum_width(3, 90 * EDSCALE);
	clocks->set_column_custom_minimum_width(4, 70 * EDSCALE);
	for (int column = 0; column < clocks->get_columns(); column++) {
		clocks->set_column_clip_content(column, column == 0);
	}
	clocks->set_hide_root(true);
	clocks->set_select_mode(Tree::SELECT_ROW);
	clocks->set_h_size_flags(SIZE_EXPAND_FILL);
	clocks->set_v_size_flags(SIZE_EXPAND_FILL);
	clocks->connect(SceneStringName(item_selected), callable_mp(this, &TimeDebuggerPanel::_clock_selected));
	split->add_child(clocks);

	timers = memnew(Tree);
	timers->set_columns(3);
	timers->set_column_titles_visible(true);
	timers->set_column_title(0, TTR("Timer"));
	timers->set_column_title(1, TTR("Left"));
	timers->set_column_title(2, TTR("State"));
	timers->set_column_expand(1, false);
	timers->set_column_expand(2, false);
	timers->set_column_custom_minimum_width(1, 90 * EDSCALE);
	timers->set_column_custom_minimum_width(2, 80 * EDSCALE);
	timers->set_hide_root(true);
	timers->set_select_mode(Tree::SELECT_ROW);
	timers->set_h_size_flags(SIZE_EXPAND_FILL);
	timers->set_v_size_flags(SIZE_EXPAND_FILL);
	for (int column = 0; column < timers->get_columns(); column++) {
		timers->set_column_clip_content(column, column == 0);
	}
	timers->set_column_custom_minimum_width(0, 100 * EDSCALE);
	split->add_child(timers);

	set_time_dialog = memnew(ConfirmationDialog);
	set_time_dialog->set_ok_button_text(TTR("Set"));
	VBoxContainer *dialog_box = memnew(VBoxContainer);
	set_time_dialog->add_child(dialog_box);
	set_time_label = memnew(Label);
	set_time_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	set_time_label->set_custom_minimum_size(Size2(340, 0) * EDSCALE);
	dialog_box->add_child(set_time_label);
	set_time_edit = memnew(LineEdit);
	dialog_box->add_child(set_time_edit);
	set_time_date = memnew(ClockDateEditor);
	dialog_box->add_child(set_time_date);
	set_time_dialog->register_text_enter(set_time_edit);
	set_time_dialog->connect(SceneStringName(confirmed), callable_mp(this, &TimeDebuggerPanel::_set_time_confirmed));
	add_child(set_time_dialog);

	refresh_timer = memnew(Timer);
	refresh_timer->set_wait_time(REFRESH_SECONDS);
	refresh_timer->set_one_shot(false);
	refresh_timer->connect("timeout", callable_mp(this, &TimeDebuggerPanel::_refresh));
	add_child(refresh_timer);

	if (session.is_valid()) {
		session->connect("started", callable_mp(this, &TimeDebuggerPanel::_update_running));
		session->connect("stopped", callable_mp(this, &TimeDebuggerPanel::_session_stopped));
	}
	clear();
}

void TimeDebuggerPlugin::setup_session(int p_session) {
	Ref<EditorDebuggerSession> session = get_session(p_session);
	ERR_FAIL_COND(session.is_null());
	TimeDebuggerPanel *panel = memnew(TimeDebuggerPanel(session));
	session->add_session_tab(panel);
	panels[p_session] = panel->get_instance_id();
}

bool TimeDebuggerPlugin::capture(const String &p_message, const Array &p_data, int p_session) {
	if (p_message != TimeServerDebugger::MESSAGE_STATE) {
		return false;
	}
	ERR_FAIL_COND_V(p_data.size() != 3 || p_data[0].get_type() != Variant::ARRAY || p_data[2].get_type() != Variant::ARRAY, true);
	const ObjectID *panel_id = panels.getptr(p_session);
	ERR_FAIL_NULL_V(panel_id, true);
	TimeDebuggerPanel *panel = ObjectDB::get_instance<TimeDebuggerPanel>(*panel_id);
	if (panel) {
		// A late answer for a clock that is no longer selected is dropped.
		if (StringName(p_data[1]) == panel->get_selected()) {
			panel->set_state(p_data[0], p_data[1], p_data[2]);
		}
	}
	return true;
}

bool TimeDebuggerPlugin::has_capture(const String &p_capture) const {
	return p_capture == TimeServerDebugger::CAPTURE;
}
