/**************************************************************************/
/*  clock_inspector_plugin.h                                              */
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

#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/grid_container.h"

class Button;
class Clock;
class ClockCalendar;
class Label;
class LineEdit;
class PopupMenu;
class SpinBox;

// Inspector parts of the clock layer (#790): the drop-down of every `clock` property, read-only previews of `Clock` and
// `ClockCalendar`, and the start time of a simulation clock edited as year, month, day, hour and minute.

// A text field that takes any clock name, and a button that opens the built-in clocks with a plain hint, a separator
// and the clocks of `time/clocks`.
class EditorPropertyClock : public EditorProperty {
	GDCLASS(EditorPropertyClock, EditorProperty);

	LineEdit *line_edit = nullptr;
	Button *button = nullptr;
	PopupMenu *menu = nullptr;

	void _commit();
	void _text_submitted(const String &p_text);
	void _open_menu();
	void _clock_picked(int p_idx);

protected:
	void _notification(int p_what);

public:
	// The hint of a built-in clock ("keeps running in pause, ignores slow motion").
	static String get_builtin_hint(const String &p_clock);

	virtual void update_property() override;

	EditorPropertyClock();
};

// Year, month, day, hour and minute fields of a date of a calendar (null: Gregorian), in a grid of three columns. The
// limits follow the calendar. Used for `Clock.start_time` and for "Set time..." of the debugger.
class ClockDateEditor : public GridContainer {
	GDCLASS(ClockDateEditor, GridContainer);

	SpinBox *fields[5] = {}; // Year, month, day, hour, minute.
	int second = 0; // Kept when a field changes.
	bool updating = false;

	void _field_changed();

protected:
	static void _bind_methods();

public:
	// Without p_keep_seconds the seconds of the time are dropped (a new time starts at second 0).
	void set_time(const Ref<ClockCalendar> &p_calendar, double p_time, bool p_keep_seconds = true);
	double get_time(const Ref<ClockCalendar> &p_calendar) const;
	void set_editable(bool p_editable);
	SpinBox *get_field(int p_index) const { return fields[p_index]; }

	ClockDateEditor();
};

// `Clock.start_time` of a simulation clock as a date of its calendar.
class EditorPropertyClockStart : public EditorProperty {
	GDCLASS(EditorPropertyClockStart, EditorProperty);

	ClockDateEditor *date = nullptr;
	bool updating = false;

	void _changed();

public:
	virtual void update_property() override;

	EditorPropertyClockStart();
};

// Read-only text of a `Clock` or a `ClockCalendar`, rebuilt when the resource changes.
class ClockPreview : public VBoxContainer {
	GDCLASS(ClockPreview, VBoxContainer);

	Ref<Resource> resource;
	Ref<ClockCalendar> watched_calendar; // The calendar of the clock the preview listens to.
	Label *summary = nullptr;
	GridContainer *table = nullptr;

	void _rebuild();
	void _watch_calendar();
	void _style_table();
	void _rebuild_clock(const Clock *p_clock);
	void _rebuild_calendar(const ClockCalendar *p_calendar);
	void _add_row(const String &p_a, const String &p_b, const String &p_c);

protected:
	void _notification(int p_what);

public:
	static String describe_clock(const Clock *p_clock);
	static String describe_calendar(const ClockCalendar *p_calendar);
	// "1 real s = 60 game s" and "1 game day = 24 real min", one line each.
	static String describe_speed(const Clock *p_clock);

	void setup(const Ref<Resource> &p_resource);

	ClockPreview();
};

class EditorInspectorPluginClock : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginClock, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class ClockEditorPlugin : public EditorPlugin {
	GDCLASS(ClockEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "Clock"; }

	ClockEditorPlugin();
};
