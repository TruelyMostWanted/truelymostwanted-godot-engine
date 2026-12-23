/**************************************************************************/
/*  events_debugger_plugin.h                                              */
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
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "editor/debugger/editor_debugger_plugin.h"
#include "scene/gui/box_container.h"

class Button;
class Label;
class LineEdit;
class TextureRect;
class Timer;
class Tree;
class TreeItem;

// "Events" tab of the debugger (#921, #2196): the events that the EventServer of the running game sends while Record is
// pressed. Keeps the last 1,000 of them. New events only go into a buffer; the list shows them a few times a second and
// only while the tab is visible, so a flood of events does not slow down the editor.
class EventsDebuggerPanel : public VBoxContainer {
	GDCLASS(EventsDebuggerPanel, VBoxContainer);

	static constexpr uint32_t MAX_RECORDS = 1000;
	static constexpr double UPDATE_SECONDS = 0.1;
	// The list may use a tenth of the time. A flood replaces all rows, then it is updated less often.
	static constexpr double UPDATE_COST_FACTOR = 10.0;

	enum Column {
		COLUMN_TIME,
		COLUMN_EVENT,
		COLUMN_SENDER,
		COLUMN_PAYLOAD,
		COLUMN_LISTENERS,
		COLUMN_MAX,
	};

	// One event as the game sent it, see EventServer.
	struct EventRecord {
		uint64_t time_usec = 0; // Since the game started.
		ObjectID sender_id; // 0 if there was no sender.
		StringName event;
		String sender_text;
		String payload_text;
		int32_t listener_count = 0;
	};

	Ref<EditorDebuggerSession> session;
	Button *record_button = nullptr;
	Button *clear_button = nullptr;
	LineEdit *filter_edit = nullptr;
	TextureRect *filter_icon = nullptr;
	TextureRect *left_out_dot = nullptr;
	Label *count_label = nullptr;
	Tree *list = nullptr;
	Label *hint_label = nullptr;
	Timer *update_timer = nullptr;

	// Every record since the last Clear has a number. Record n is at n % MAX_RECORDS, its row keeps n as metadata.
	LocalVector<EventRecord> records;
	uint64_t record_count = 0;
	uint64_t listed_count = 0; // The records before this number were already offered to the list.
	uint64_t left_out = 0; // By the game and by the buffer.
	int row_count = 0;
	PackedStringArray declared_names;
	HashSet<StringName> declared_name_set;

	Ref<Texture2D> row_dot;
	Color unheard_color;
	Color unknown_color;

	static String _get_sender_text(const EventRecord &p_record);
	bool _is_shown(const EventRecord &p_record) const;
	uint64_t _get_oldest() const;
	TreeItem *_get_outdated_row() const;
	double _get_outdated_height() const;
	void _add_row(uint64_t p_number);
	void _update_row_look(TreeItem *p_row);
	void _update_look_of_rows();
	void _update_list();
	void _update_texts();
	Ref<StyleBox> _make_toolbar_style(const StringName &p_name, const StringName &p_type) const;
	void _update_count_margins();
	void _update_theme();
	void _update_list_theme();

	void _record_toggled(bool p_pressed);
	void _filter_changed(const String &p_filter);
	void _clear();
	void _session_started();

protected:
	void _notification(int p_what);

public:
	void add_batch(const Array &p_rows, uint64_t p_left_out);
	// For tests.
	Tree *get_list() const { return list; }
	LineEdit *get_filter_edit() const { return filter_edit; }
	Label *get_count_label() const { return count_label; }

	EventsDebuggerPanel(const Ref<EditorDebuggerSession> &p_session);
};

class EventsDebuggerPlugin : public EditorDebuggerPlugin {
	GDCLASS(EventsDebuggerPlugin, EditorDebuggerPlugin);

	HashMap<int, ObjectID> panels; // Session index -> tab.

public:
	virtual void setup_session(int p_session) override;
	virtual bool capture(const String &p_message, const Array &p_data, int p_session) override;
	virtual bool has_capture(const String &p_capture) const override;
};
