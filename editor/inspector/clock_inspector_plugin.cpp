/**************************************************************************/
/*  clock_inspector_plugin.cpp                                            */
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

#include "clock_inspector_plugin.h"

#include "core/object/callable_mp.h"
#include "core/os/time.h"
#include "editor/editor_string_names.h"
#include "editor/inspector/editor_properties.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/spin_box.h"
#include "scene/main/clock_alarm.h"
#include "scene/main/clock_cycle.h"
#include "scene/main/clock_schedule.h"
#include "scene/main/time_server.h"
#include "scene/resources/clock.h"
#include "scene/resources/clock_calendar.h"
#include "scene/scene_string_names.h"

#ifndef ADVANCED_GUI_DISABLED
#include "scene/gui/clock_label.h"
#endif

/* EditorPropertyClock */

String EditorPropertyClock::get_builtin_hint(const String &p_clock) {
	if (p_clock == "real") {
		return TTR("the date and time of the system, never paused");
	}
	// The name is built from parts: physics_ (per physics frame), always_ (runs in pause), _unscaled (ignores slow motion).
	const bool always = p_clock.contains("always");
	const bool unscaled = p_clock.ends_with("unscaled");
	String hint;
	if (always) {
		hint = unscaled ? TTR("keeps running in pause, ignores slow motion") : TTR("keeps running in pause, follows slow motion");
	} else {
		hint = unscaled ? TTR("stops in pause, ignores slow motion") : TTR("stops in pause, follows slow motion");
	}
	if (p_clock.begins_with("physics")) {
		hint += TTR(", counted in physics frames");
	}
	return hint;
}

void EditorPropertyClock::_commit() {
	const String clock = line_edit->get_text().strip_edges();
	if (clock != String(get_edited_property_value())) {
		emit_changed(get_edited_property(), StringName(clock));
	}
}

void EditorPropertyClock::_text_submitted(const String &p_text) {
	_commit();
}

void EditorPropertyClock::_open_menu() {
	menu->clear();
	const Vector<String> names = TimeServer::get_clock_suggestions().split(",", false);
	const String current = line_edit->get_text().strip_edges();
	// The first nine are the clocks of the engine, then come the clocks of the project.
	const int builtin_count = 9;
	for (int idx = 0; idx < names.size() && idx < builtin_count; idx++) {
		menu->add_radio_check_item(vformat("%s - %s", names[idx], get_builtin_hint(names[idx])));
		menu->set_item_metadata(-1, names[idx]);
		menu->set_item_checked(-1, names[idx] == current);
	}
	menu->add_separator(TTR("Project clocks"));
	if (names.size() <= builtin_count) {
		menu->add_item(TTR("No clocks in the project setting time/clocks"));
		menu->set_item_disabled(-1, true);
	}
	for (int idx = builtin_count; idx < names.size(); idx++) {
		menu->add_radio_check_item(names[idx]);
		menu->set_item_metadata(-1, names[idx]);
		menu->set_item_checked(-1, names[idx] == current);
	}
	menu->popup(Rect2i(button->get_screen_position() + Vector2(0, button->get_size().height), Size2()));
}

void EditorPropertyClock::_clock_picked(int p_idx) {
	line_edit->set_text(menu->get_item_metadata(p_idx));
	_commit();
}

void EditorPropertyClock::update_property() {
	const String clock = get_edited_property_value();
	if (line_edit->get_text() != clock) {
		line_edit->set_text(clock);
	}
	line_edit->set_editable(!is_read_only());
	button->set_disabled(is_read_only());
}

void EditorPropertyClock::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		button->set_button_icon(get_editor_theme_icon(SNAME("GuiDropdown")));
	}
}

EditorPropertyClock::EditorPropertyClock() {
	HBoxContainer *box = memnew(HBoxContainer);
	add_child(box);
	line_edit = memnew(LineEdit);
	line_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	line_edit->set_placeholder("game");
	line_edit->connect(SceneStringName(text_submitted), callable_mp(this, &EditorPropertyClock::_text_submitted));
	line_edit->connect(SceneStringName(focus_exited), callable_mp(this, &EditorPropertyClock::_commit));
	box->add_child(line_edit);
	add_focusable(line_edit);
	button = memnew(Button);
	button->set_flat(true);
	button->set_tooltip_text(TTR("Pick a clock"));
	button->connect(SceneStringName(pressed), callable_mp(this, &EditorPropertyClock::_open_menu));
	box->add_child(button);
	menu = memnew(PopupMenu);
	menu->connect(SceneStringName(id_pressed), callable_mp(this, &EditorPropertyClock::_clock_picked));
	add_child(menu);
}

/* EditorPropertyClockStart */

// A simulation clock without calendar shows the Gregorian date of the Unix epoch, with a calendar year 1 is the start.
static void clock_start_to_fields(const Ref<ClockCalendar> &p_calendar, double p_time, int64_t r_fields[5], int &r_second) {
	const int64_t whole = (int64_t)Math::floor(p_time);
	if (p_calendar.is_null()) {
		const Dictionary date = Time::get_singleton()->get_datetime_dict_from_unix_time(whole);
		r_fields[0] = date["year"];
		r_fields[1] = date["month"];
		r_fields[2] = date["day"];
		r_fields[3] = date["hour"];
		r_fields[4] = date["minute"];
		r_second = date["second"];
		return;
	}
	const int64_t day_span = p_calendar->get_seconds_per_day();
	const int64_t days = ClockCalendar::floor_div(whole, day_span);
	const int64_t second_of_day = whole - days * day_span;
	int month, day, weekday;
	p_calendar->split_days(days, r_fields[0], month, day, weekday);
	r_fields[1] = month;
	r_fields[2] = day;
	r_fields[3] = second_of_day / p_calendar->get_seconds_per_hour();
	r_fields[4] = (second_of_day % p_calendar->get_seconds_per_hour()) / 60;
	r_second = (int)(second_of_day % 60);
}

static double clock_start_from_fields(const Ref<ClockCalendar> &p_calendar, const int64_t p_fields[5], int p_second) {
	if (p_calendar.is_null()) {
		Dictionary date;
		date["year"] = p_fields[0];
		date["month"] = p_fields[1];
		date["day"] = p_fields[2];
		date["hour"] = p_fields[3];
		date["minute"] = p_fields[4];
		date["second"] = p_second;
		return (double)Time::get_singleton()->get_unix_time_from_datetime_dict(date);
	}
	const int64_t days = p_calendar->days_from_date(p_fields[0], (int)p_fields[1], (int)p_fields[2]);
	return (double)(days * p_calendar->get_seconds_per_day() + p_fields[3] * p_calendar->get_seconds_per_hour() + p_fields[4] * 60 + p_second);
}

/* ClockDateEditor */

void ClockDateEditor::_field_changed() {
	if (!updating) {
		emit_signal(SNAME("time_changed"));
	}
}

void ClockDateEditor::_bind_methods() {
	ADD_SIGNAL(MethodInfo("time_changed"));
}

void ClockDateEditor::set_time(const Ref<ClockCalendar> &p_calendar, double p_time, bool p_keep_seconds) {
	int64_t values[5];
	clock_start_to_fields(p_calendar, p_time, values, second);
	if (!p_keep_seconds) {
		second = 0;
	}
	updating = true;
	// The limits follow the calendar: months of the year, days of the month, hours of the day, minutes of the hour.
	const int months = p_calendar.is_valid() ? p_calendar->get_month_count() : 12;
	const PackedInt32Array month_days = p_calendar.is_valid() ? p_calendar->get_days_per_month() : PackedInt32Array();
	const int days = p_calendar.is_valid() && values[1] >= 1 && values[1] <= month_days.size() ? month_days[values[1] - 1] : 31;
	fields[1]->set_max(months);
	fields[2]->set_max(days);
	fields[3]->set_max(p_calendar.is_valid() ? p_calendar->get_hours_per_day() - 1 : 23);
	fields[4]->set_max(p_calendar.is_valid() ? p_calendar->get_minutes_per_hour() - 1 : 59);
	for (int idx = 0; idx < 5; idx++) {
		fields[idx]->set_value((double)values[idx]);
	}
	updating = false;
}

double ClockDateEditor::get_time(const Ref<ClockCalendar> &p_calendar) const {
	int64_t values[5];
	for (int idx = 0; idx < 5; idx++) {
		values[idx] = (int64_t)fields[idx]->get_value();
	}
	return clock_start_from_fields(p_calendar, values, second);
}

void ClockDateEditor::set_editable(bool p_editable) {
	for (int idx = 0; idx < 5; idx++) {
		fields[idx]->set_editable(p_editable);
	}
}

ClockDateEditor::ClockDateEditor() {
	// Three columns: the date in the first row, the time in the second, so the fields line up.
	set_columns(3);
	static const char *formats[5] = { TTRC("Year %s"), TTRC("Month %s"), TTRC("Day %s"), TTRC("Hour %s"), TTRC("Min %s") }; // "Minute" is clipped in a narrow Inspector.
	static const char *tooltips[5] = { TTRC("Year"), TTRC("Month"), TTRC("Day"), TTRC("Hour"), TTRC("Minute") };
	static const double minimums[5] = { -9999, 1, 1, 0, 0 };
	for (int idx = 0; idx < 5; idx++) {
		fields[idx] = memnew(SpinBox);
		fields[idx]->set_h_size_flags(SIZE_EXPAND_FILL);
		fields[idx]->set_step(1);
		fields[idx]->set_min(minimums[idx]);
		fields[idx]->set_max(idx == 0 ? 99999 : 99);
		fields[idx]->set_format(TTR(formats[idx]));
		fields[idx]->set_tooltip_text(TTR(tooltips[idx]));
		fields[idx]->set_select_all_on_focus(true);
		fields[idx]->connect(SceneStringName(value_changed), callable_mp(this, &ClockDateEditor::_field_changed).unbind(1));
		add_child(fields[idx]);
	}
}

/* EditorPropertyClockStart */

void EditorPropertyClockStart::_changed() {
	const Clock *clock = Object::cast_to<Clock>(get_edited_object());
	if (!clock || updating) {
		return;
	}
	emit_changed(get_edited_property(), date->get_time(clock->get_calendar()));
}

void EditorPropertyClockStart::update_property() {
	const Clock *clock = Object::cast_to<Clock>(get_edited_object());
	if (!clock) {
		return;
	}
	updating = true;
	date->set_time(clock->get_calendar(), get_edited_property_value());
	date->set_editable(!is_read_only());
	updating = false;
}

EditorPropertyClockStart::EditorPropertyClockStart() {
	date = memnew(ClockDateEditor);
	add_child(date);
	date->connect("time_changed", callable_mp(this, &EditorPropertyClockStart::_changed));
	for (int idx = 0; idx < 5; idx++) {
		add_focusable(date->get_field(idx));
	}
	set_bottom_editor(date);
}

/* ClockPreview */

static String clock_number(double p_value) {
	String text = String::num(p_value, 3);
	if (text.contains(".")) {
		text = text.rstrip("0").rstrip("."); // 60.000 -> 60, 0.500 -> 0.5
	}
	return text;
}

// A span of real seconds in the largest unit that keeps the number readable.
static String clock_span(double p_seconds) {
	if (p_seconds >= 86400.0 * 2) {
		return vformat(TTR("%s real days"), clock_number(p_seconds / 86400.0));
	}
	if (p_seconds >= 3600.0 * 2) {
		return vformat(TTR("%s real h"), clock_number(p_seconds / 3600.0));
	}
	if (p_seconds >= 120.0) {
		return vformat(TTR("%s real min"), clock_number(p_seconds / 60.0));
	}
	return vformat(TTR("%s real s"), clock_number(p_seconds));
}

String ClockPreview::describe_speed(const Clock *p_clock) {
	const Clock::ClockKind kind = p_clock->get_kind();
	if (kind == Clock::CLOCK_KIND_REAL || kind == Clock::CLOCK_KIND_PLAY) {
		return String();
	}
	const double scale = p_clock->get_time_scale();
	if (scale <= 0.0) {
		return TTR("Speed: stopped (time scale 0)");
	}
	String text = vformat(TTR("Speed: 1 real s = %s game s"), clock_number(scale));
	if (kind == Clock::CLOCK_KIND_SIMULATION) {
		const Ref<ClockCalendar> calendar = p_clock->get_calendar();
		const double day = calendar.is_valid() ? (double)calendar->get_seconds_per_day() : 86400.0;
		text += "\n" + vformat(TTR("1 game day = %s"), clock_span(day / scale));
	}
	return text;
}

String ClockPreview::describe_clock(const Clock *p_clock) {
	const Clock::ClockKind kind = p_clock->get_kind();
	Vector<String> lines;
	switch (kind) {
		case Clock::CLOCK_KIND_REAL: {
			lines.push_back(TTR("Start: the date and time of the system (local time)"));
		} break;
		case Clock::CLOCK_KIND_SESSION:
		case Clock::CLOCK_KIND_PLAY: {
			const double start = p_clock->get_start_time();
			lines.push_back(vformat(kind == Clock::CLOCK_KIND_PLAY ? TTR("Start: %s s of play time (stops while the app is paused or unfocused)") : TTR("Start: %s s since the start of the game"), clock_number(start)));
		} break;
		case Clock::CLOCK_KIND_SIMULATION: {
			const Ref<ClockCalendar> calendar = p_clock->get_calendar();
			int64_t fields[5];
			int second;
			clock_start_to_fields(calendar, p_clock->get_start_time(), fields, second);
			String month = vformat(TTR("month %d"), (int)fields[1]);
			if (calendar.is_valid()) {
				const PackedStringArray names = calendar->get_month_names();
				if (fields[1] >= 1 && fields[1] <= names.size()) {
					month = names[fields[1] - 1];
				}
			} else if (fields[1] >= 1 && fields[1] <= 12) {
				static const char *gregorian[12] = { TTRC("January"), TTRC("February"), TTRC("March"), TTRC("April"), TTRC("May"), TTRC("June"), TTRC("July"), TTRC("August"), TTRC("September"), TTRC("October"), TTRC("November"), TTRC("December") };
				month = TTR(gregorian[fields[1] - 1]);
			}
			lines.push_back(vformat(TTR("Start: %d %s, year %d, %02d:%02d"), (int)fields[2], month, (int)fields[0], (int)fields[3], (int)fields[4]));
		} break;
	}
	const String speed = describe_speed(p_clock);
	if (!speed.is_empty()) {
		lines.push_back(speed);
	}
	if (kind != Clock::CLOCK_KIND_REAL) {
		lines.push_back(p_clock->get_process_mode() == Clock::PROCESS_MODE_ALWAYS ? TTR("Keeps running while the game is paused") : TTR("Stops while the game is paused"));
		lines.push_back(p_clock->is_ignoring_time_scale() ? TTR("Ignores slow motion (Engine.time_scale)") : TTR("Follows slow motion (Engine.time_scale)"));
	}
	static const char *unit_names[Clock::CLOCK_UNIT_MAX] = { TTRC("second"), TTRC("minute"), TTRC("hour"), TTRC("day"), TTRC("month"), TTRC("year") };
	Vector<String> units;
	for (int unit = 0; unit < Clock::CLOCK_UNIT_MAX; unit++) {
		if (p_clock->get_notify_units() & (1 << unit)) {
			units.push_back(TTR(unit_names[unit]));
		}
	}
	lines.push_back(units.is_empty() ? TTR("Signals: none") : vformat(TTR("Signals when the %s changes"), String(", ").join(units)));
	return String("\n").join(lines);
}

String ClockPreview::describe_calendar(const ClockCalendar *p_calendar) {
	Vector<String> lines;
	lines.push_back(vformat(TTR("Year: %d days in %d months"), (int)p_calendar->get_days_per_year(), p_calendar->get_month_count()));
	lines.push_back(vformat(TTR("Day: %d h of %d min (%d min)"), p_calendar->get_hours_per_day(), p_calendar->get_minutes_per_hour(), p_calendar->get_hours_per_day() * p_calendar->get_minutes_per_hour()));
	const PackedStringArray weekdays = p_calendar->get_weekday_names();
	String week = vformat(TTR("Week: %d days"), p_calendar->get_weekday_count());
	if (!weekdays.is_empty()) {
		week += " (" + String(", ").join(weekdays) + ")";
	}
	lines.push_back(week);
	// The two lists are edited apart: a name list of another size shifts the names of the months.
	const int names = p_calendar->get_month_names().size();
	if (names > 0 && names != p_calendar->get_month_count()) {
		lines.push_back(vformat(TTR("Warning: %d month names for %d months (days per month)."), names, p_calendar->get_month_count()));
	}
	return String("\n").join(lines);
}

void ClockPreview::_add_row(const String &p_a, const String &p_b, const String &p_c) {
	for (const String &text : { p_a, p_b, p_c }) {
		Label *label = memnew(Label);
		label->set_text(text);
		label->set_h_size_flags(SIZE_EXPAND_FILL);
		label->set_mouse_filter(MOUSE_FILTER_PASS);
		table->add_child(label);
	}
}

void ClockPreview::_rebuild_clock(const Clock *p_clock) {
	summary->set_text(describe_clock(p_clock));
}

void ClockPreview::_rebuild_calendar(const ClockCalendar *p_calendar) {
	summary->set_text(describe_calendar(p_calendar));
	const PackedInt32Array days = p_calendar->get_days_per_month();
	const PackedStringArray names = p_calendar->get_month_names();
	_add_row(TTR("Month"), TTR("Name"), TTR("Days"));
	for (int idx = 0; idx < days.size(); idx++) {
		_add_row(itos(idx + 1), idx < names.size() ? names[idx] : String("-"), itos(days[idx]));
	}
}

// A clock shows its calendar in the summary: listen to the calendar that is assigned now.
void ClockPreview::_watch_calendar() {
	const Clock *clock = Object::cast_to<Clock>(resource.ptr());
	const Ref<ClockCalendar> calendar = clock ? clock->get_calendar() : Ref<ClockCalendar>();
	if (calendar == watched_calendar) {
		return;
	}
	if (watched_calendar.is_valid()) {
		watched_calendar->disconnect_changed(callable_mp(this, &ClockPreview::_rebuild));
	}
	watched_calendar = calendar;
	if (watched_calendar.is_valid()) {
		watched_calendar->connect_changed(callable_mp(this, &ClockPreview::_rebuild));
	}
}

// The table reads as read-only like the summary: gray text, the header in bold.
void ClockPreview::_style_table() {
	const Color color = get_theme_color(SNAME("font_readonly_color"), EditorStringName(Editor));
	const Ref<Font> bold = get_theme_font(SNAME("bold"), EditorStringName(EditorFonts));
	for (int idx = 0; idx < table->get_child_count(); idx++) {
		Control *label = Object::cast_to<Control>(table->get_child(idx));
		label->add_theme_color_override(SceneStringName(font_color), color);
		if (idx < table->get_columns()) {
			label->add_theme_font_override(SceneStringName(font), bold);
		}
	}
}

void ClockPreview::_rebuild() {
	_watch_calendar();
	while (table->get_child_count() > 0) {
		Node *child = table->get_child(0);
		table->remove_child(child);
		child->queue_free();
	}
	if (const Clock *clock = Object::cast_to<Clock>(resource.ptr())) {
		_rebuild_clock(clock);
	} else if (const ClockCalendar *calendar = Object::cast_to<ClockCalendar>(resource.ptr())) {
		_rebuild_calendar(calendar);
	}
	if (is_inside_tree()) {
		_style_table();
	}
}

void ClockPreview::setup(const Ref<Resource> &p_resource) {
	resource = p_resource;
	resource->connect_changed(callable_mp(this, &ClockPreview::_rebuild));
	_rebuild();
}

void ClockPreview::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		summary->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("font_readonly_color"), EditorStringName(Editor)));
		_style_table();
	}
}

ClockPreview::ClockPreview() {
	summary = memnew(Label);
	summary->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	summary->set_custom_minimum_size(Size2(100 * EDSCALE, 0));
	summary->set_mouse_filter(MOUSE_FILTER_PASS);
	add_child(summary);
	table = memnew(GridContainer);
	table->set_columns(3);
	add_child(table);
}

/* EditorInspectorPluginClock */

bool EditorInspectorPluginClock::can_handle(Object *p_object) {
	return Object::cast_to<Clock>(p_object) || Object::cast_to<ClockCalendar>(p_object) || Object::cast_to<TimerInfo>(p_object) ||
#ifndef ADVANCED_GUI_DISABLED
			Object::cast_to<ClockLabel>(p_object) ||
#endif
			Object::cast_to<ClockAlarm>(p_object) || Object::cast_to<ClockSchedule>(p_object) || Object::cast_to<ClockCycle>(p_object);
}

void EditorInspectorPluginClock::parse_begin(Object *p_object) {
	Resource *resource = Object::cast_to<Resource>(p_object);
	if (resource && (Object::cast_to<Clock>(resource) || Object::cast_to<ClockCalendar>(resource))) {
		ClockPreview *preview = memnew(ClockPreview);
		preview->setup(Ref<Resource>(resource));
		add_custom_control(preview);
	}
}

bool EditorInspectorPluginClock::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path == "clock" && p_type == Variant::STRING_NAME) {
		add_property_editor(p_path, memnew(EditorPropertyClock));
		return true;
	}
	const Clock *clock = Object::cast_to<Clock>(p_object);
	if (clock && p_path == "name" && p_type == Variant::STRING_NAME) {
		// The name of a clock is a plain word for the person, not a StringName with the "&" marker.
		add_property_editor(p_path, memnew(EditorPropertyText));
		return true;
	}
	if (clock && p_path == "start_time" && clock->get_kind() == Clock::CLOCK_KIND_SIMULATION) {
		add_property_editor(p_path, memnew(EditorPropertyClockStart));
		return true;
	}
	return false;
}

ClockEditorPlugin::ClockEditorPlugin() {
	Ref<EditorInspectorPluginClock> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
