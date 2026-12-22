/**************************************************************************/
/*  scene_notifications_debugger_plugin.h                                 */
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
#include "core/templates/rb_map.h"
#include "editor/debugger/editor_debugger_plugin.h"
#include "scene/gui/box_container.h"

class Button;
class Label;
class LineEdit;
class TextureRect;
class Timer;
class Tree;
class TreeItem;

// "Scene Notifications" tab of the debugger (#1116, #1830): what the SceneNotificationServer of the running game sends
// while Record is pressed, and the nodes that got the selected one. Keeps the last 1,000 sendings. A message only goes
// into the map; the lists show it a few times a second and only while the tab is visible.
class SceneNotificationsDebuggerPanel : public VBoxContainer {
	GDCLASS(SceneNotificationsDebuggerPanel, VBoxContainer);

	static constexpr int MAX_RECORDS = 1000;
	static constexpr double UPDATE_SECONDS = 0.1;
	// The lists may use a tenth of the time. A flood replaces all rows, then they are updated less often.
	static constexpr double UPDATE_COST_FACTOR = 10.0;

	enum Column {
		COLUMN_TIME,
		COLUMN_NOTIFICATION,
		COLUMN_SENT_TO,
		COLUMN_NODES,
		COLUMN_FRAMES,
		COLUMN_MAX,
	};

	// One sending as the game sent it, see SceneNotificationServer. While it is spread, a newer record replaces it.
	struct SceneNotificationRecord {
		uint64_t time_usec = 0; // Since the game started.
		StringName name;
		String target_text;
		PackedStringArray node_texts; // The first 200 nodes that were told.
		PackedStringArray node_classes;
		int32_t chosen_count = 0;
		int32_t reached_count = 0;
		int32_t frame_count = 0; // 0 while the sending waits for an older one.
		bool changed = true; // Its row does not show it yet.
	};

	Ref<EditorDebuggerSession> session;
	Button *record_button = nullptr;
	Button *clear_button = nullptr;
	LineEdit *filter_edit = nullptr;
	TextureRect *filter_icon = nullptr;
	TextureRect *left_out_dot = nullptr;
	Label *count_label = nullptr;
	Tree *list = nullptr; // Its rows keep the ID of their sending as metadata.
	Label *hint_label = nullptr;
	Tree *node_list = nullptr;
	Label *node_hint_label = nullptr;
	Timer *update_timer = nullptr;

	RBMap<uint64_t, SceneNotificationRecord> records; // By ID: an outer sending may arrive after the ones it caused.
	int row_count = 0;

	// The game counts its sendings, so the IDs tell how many are missing. No ID is 0.
	uint64_t first_id = 0; // The lowest one since Record was pressed or the list was emptied, 0 if there is none yet.
	uint64_t last_id = 0; // The highest one of this game.
	uint64_t earlier_id = 0; // The highest one when Record was pressed again.
	uint64_t earlier_count = 0; // All sendings of the earlier recordings in this list.
	uint64_t cleared_id = 0; // The highest one when the list was emptied.

	uint64_t shown_id = 0; // The sending in the list of nodes, 0 if none is selected.
	int node_count = 0;
	TreeItem *more_row = nullptr;

	Color gray_color;
	Color count_color;
	Color left_out_color;

	static Ref<Texture2D> _make_dot(int p_size, int p_diameter);
	static String _to_one_line(const String &p_text);
	static String _format_time(uint64_t p_time_usec);
	static String _format_nodes(const SceneNotificationRecord &p_record);
	static bool _is_record(const Array &p_values);

	bool _is_shown(const SceneNotificationRecord &p_record) const;
	uint64_t _get_left_out() const;
	TreeItem *_get_first_kept_row_in_view() const;
	double _get_row_offset(TreeItem *p_row) const;
	void _update_row(TreeItem *p_row, const SceneNotificationRecord &p_record);
	void _update_rows();
	void _update_list();
	void _clear_nodes();
	void _update_nodes();
	void _update_texts();
	Ref<StyleBox> _make_toolbar_style(const StringName &p_name, const StringName &p_type) const;
	void _update_count_look();
	void _update_theme();
	void _update_list_theme();

	void _record_toggled(bool p_pressed);
	void _filter_changed(const String &p_filter);
	void _clear();
	void _session_started();
	void _add_record(const Array &p_values);

protected:
	void _notification(int p_what);

public:
	// All records of one frame of the game, see SceneNotificationServer::flush_records().
	void add_batch(const Array &p_records);
	// For tests.
	Button *get_record_button() const { return record_button; }
	LineEdit *get_filter_edit() const { return filter_edit; }
	Label *get_count_label() const { return count_label; }
	Tree *get_list() const { return list; }
	Label *get_hint_label() const { return hint_label; }

	SceneNotificationsDebuggerPanel(const Ref<EditorDebuggerSession> &p_session);
};

class SceneNotificationsDebuggerPlugin : public EditorDebuggerPlugin {
	GDCLASS(SceneNotificationsDebuggerPlugin, EditorDebuggerPlugin);

	HashMap<int, ObjectID> panels; // Session index -> tab.

public:
	virtual void setup_session(int p_session) override;
	virtual bool capture(const String &p_message, const Array &p_data, int p_session) override;
	virtual bool has_capture(const String &p_capture) const override;
};
