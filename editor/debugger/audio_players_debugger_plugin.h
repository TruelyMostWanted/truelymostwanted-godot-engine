/**************************************************************************/
/*  audio_players_debugger_plugin.h                                       */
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
#include "core/templates/local_vector.h"
#include "editor/debugger/editor_debugger_plugin.h"
#include "scene/audio/audio_stream_player_server.h"
#include "scene/gui/box_container.h"

class CheckBox;
class Label;
class LineEdit;
class Texture2D;
class TextureRect;
class Timer;
class Tree;
class TreeItem;

// "Audio Players" tab of the debugger (#927): the players of the AudioStreamPlayerServer of the running game (path,
// state, stream, bus, position, volume), filtered by a part of the path or stream. Read-only. Asks the game four times
// a second, only while the tab is visible. Waits for the answer first; without one it asks again after two seconds.
class AudioPlayersDebuggerPanel : public VBoxContainer {
	GDCLASS(AudioPlayersDebuggerPanel, VBoxContainer);

	static constexpr double REFRESH_SECONDS = 0.25;
	static constexpr uint64_t RETRY_MSEC = 2000; // Without an answer, so a game that hangs does not collect requests.

	enum Column {
		COLUMN_PLAYER,
		COLUMN_STATE,
		COLUMN_STREAM,
		COLUMN_BUS,
		COLUMN_POSITION,
		COLUMN_VOLUME,
		COLUMN_MAX,
	};

	Ref<EditorDebuggerSession> session;
	LineEdit *filter_edit = nullptr;
	TextureRect *filter_icon = nullptr;
	CheckBox *playing_only = nullptr;
	TextureRect *count_icon = nullptr; // Only if players are left out.
	Label *count_label = nullptr;
	Tree *tree = nullptr;
	Label *empty_label = nullptr; // Over the empty tree.
	Timer *refresh_timer = nullptr;

	// The last answer of the game, so the filter works without a new one.
	LocalVector<AudioStreamPlayerServer::PlayerRow> rows;
	int total = 0;
	bool has_answer = false;

	bool waiting = false; // For the answer to the request of `request_msec`.
	uint64_t request_msec = 0;

	Ref<Texture2D> class_icons[3]; // By AudioStreamPlayerServer::RowClass.
	Color gray_color;
	Color warning_color;

	void _refresh();
	void _update_running();
	void _session_stopped();
	void _update_theme();
	void _update_list();
	void _update_item(TreeItem *p_item, const AudioStreamPlayerServer::PlayerRow &p_row);
	void _update_count(int p_shown);

protected:
	void _notification(int p_what);

public:
	// The two values of AudioStreamPlayerServer::DEBUGGER_MESSAGE_STATE.
	void set_state(const Array &p_rows, int p_total);
	void clear();

	// Whether to ask the game at this time (in ms). If so, the panel waits for `set_state()`.
	bool begin_request(uint64_t p_now_msec);

	AudioPlayersDebuggerPanel(const Ref<EditorDebuggerSession> &p_session);
};

class AudioPlayersDebuggerPlugin : public EditorDebuggerPlugin {
	GDCLASS(AudioPlayersDebuggerPlugin, EditorDebuggerPlugin);

	HashMap<int, ObjectID> panels; // Session index -> tab.

public:
	virtual void setup_session(int p_session) override;
	virtual bool capture(const String &p_message, const Array &p_data, int p_session) override;
	virtual bool has_capture(const String &p_capture) const override;
};
