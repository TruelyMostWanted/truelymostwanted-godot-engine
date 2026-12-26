/**************************************************************************/
/*  audio_players_debugger_plugin.cpp                                     */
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

#include "audio_players_debugger_plugin.h"

#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "scene/resources/style_box.h"
#include "scene/scene_string_names.h"

// "1,240".
static String _format_count(int p_count) {
	String text = itos(p_count);
	for (int i = text.length() - 3; i > 0; i -= 3) {
		text = text.insert(i, ",");
	}
	return text;
}

// "2:10", or empty if it is no time.
static String _format_seconds(double p_seconds) {
	if (!Math::is_finite(p_seconds) || p_seconds < 0.0 || p_seconds >= double(INT32_MAX)) {
		return String();
	}
	const int seconds = int(p_seconds);
	return vformat("%d:%02d", seconds / 60, seconds % 60);
}

void AudioPlayersDebuggerPanel::_refresh() {
	if (!is_visible_in_tree()) {
		refresh_timer->stop(); // A closed dock leaves the tree without NOTIFICATION_VISIBILITY_CHANGED.
		return;
	}
	if (session.is_valid() && session->is_active() && begin_request(OS::get_singleton()->get_ticks_msec())) {
		session->send_message("audio_players:request");
	}
}

bool AudioPlayersDebuggerPanel::begin_request(uint64_t p_now_msec) {
	if (waiting && p_now_msec - request_msec < RETRY_MSEC) {
		return false;
	}
	waiting = true;
	request_msec = p_now_msec;
	return true;
}

// Asks only while the tab is visible and a game runs.
void AudioPlayersDebuggerPanel::_update_running() {
	if (is_inside_tree() && !refresh_timer->is_inside_tree()) {
		// Told while entering the tree, before the timer is in it.
		callable_mp(this, &AudioPlayersDebuggerPanel::_update_running).call_deferred();
		return;
	}
	const bool run = is_visible_in_tree() && session.is_valid() && session->is_active();
	if (run && refresh_timer->is_stopped()) {
		refresh_timer->start();
		_refresh();
	} else if (!run && !refresh_timer->is_stopped()) {
		refresh_timer->stop();
	}
}

void AudioPlayersDebuggerPanel::_session_stopped() {
	refresh_timer->stop();
	clear();
}

void AudioPlayersDebuggerPanel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (refresh_timer) {
				_update_running();
			}
		} break;

		case NOTIFICATION_THEME_CHANGED:
		case NOTIFICATION_LAYOUT_DIRECTION_CHANGED: {
			_update_theme();
			_update_list();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update_list();
		} break;
	}
}

void AudioPlayersDebuggerPanel::_update_theme() {
	class_icons[AudioStreamPlayerServer::ROW_PLAYER] = get_editor_theme_icon(SNAME("AudioStreamPlayer"));
	class_icons[AudioStreamPlayerServer::ROW_PLAYER_2D] = get_editor_theme_icon(SNAME("AudioStreamPlayer2D"));
	class_icons[AudioStreamPlayerServer::ROW_PLAYER_3D] = get_editor_theme_icon(SNAME("AudioStreamPlayer3D"));
	gray_color = get_theme_color(SNAME("font_unselected_color"), SNAME("TabContainer")); // As the tabs that are not open.
	warning_color = get_theme_color(SNAME("warning_color"), EditorStringName(Editor));

	filter_icon->set_texture(get_editor_theme_icon(SNAME("Search")));
	count_icon->set_texture(get_editor_theme_icon(SNAME("Warning")));
	empty_label->add_theme_color_override(SceneStringName(font_color), gray_color);

	// LineEdit shows an icon only at its end, so the text makes room for one at the start.
	Ref<StyleBox> filter_style = get_theme_stylebox(CoreStringName(normal), SNAME("LineEdit"))->duplicate();
	filter_style->set_content_margin(is_layout_rtl() ? SIDE_RIGHT : SIDE_LEFT, 30 * EDSCALE);
	filter_edit->add_theme_style_override(CoreStringName(normal), filter_style);
}

void AudioPlayersDebuggerPanel::clear() {
	rows.clear();
	total = 0;
	has_answer = false;
	waiting = false;
	_update_list();
}

void AudioPlayersDebuggerPanel::set_state(const Array &p_rows, int p_total) {
	rows.clear();
	const int row_count = MIN(p_rows.size(), int(AudioStreamPlayerServer::MAX_DEBUGGER_ROWS));
	for (int i = 0; i < row_count; i++) {
		ERR_CONTINUE(p_rows[i].get_type() != Variant::ARRAY);
		const Array values = p_rows[i];
		ERR_CONTINUE(values.size() != 9);
		AudioStreamPlayerServer::PlayerRow row;
		row.player_id = ObjectID(uint64_t(values[0]));
		row.path = values[1];
		row.stream = values[2];
		row.bus = values[3];
		row.position = values[4];
		row.length = values[5];
		row.volume_db = values[6];
		row.state = values[7];
		row.player_class = values[8];
		rows.push_back(row);
	}
	total = p_total;
	has_answer = true;
	waiting = false;
	_update_list();
}

void AudioPlayersDebuggerPanel::_update_item(TreeItem *p_item, const AudioStreamPlayerServer::PlayerRow &p_row) {
	const bool stopped = p_row.state == AudioStreamPlayerServer::ROW_STOPPED;
	String state = TTR("Playing");
	if (stopped) {
		state = TTR("Stopped");
	} else if (p_row.state == AudioStreamPlayerServer::ROW_PAUSED) {
		state = TTR("Paused");
	}
	String position;
	if (!p_row.stream.is_empty()) {
		position = _format_seconds(p_row.position);
		const String length = _format_seconds(p_row.length);
		if (p_row.length > 0.0 && !position.is_empty() && !length.is_empty()) {
			position += " / " + length;
		}
	}

	p_item->set_metadata(COLUMN_PLAYER, p_row.player_id);
	p_item->set_icon(COLUMN_PLAYER, p_row.player_class < 3 ? class_icons[p_row.player_class] : Ref<Texture2D>());
	p_item->set_text(COLUMN_PLAYER, p_row.path);
	p_item->set_text(COLUMN_STATE, state);
	p_item->set_text(COLUMN_STREAM, p_row.stream.is_empty() ? TTR("no stream") : p_row.stream);
	p_item->set_text(COLUMN_BUS, p_row.bus);
	p_item->set_text(COLUMN_POSITION, position);
	p_item->set_text(COLUMN_VOLUME, vformat("%.1f dB", p_row.volume_db));
	for (int column = 0; column < COLUMN_MAX; column++) {
		if (stopped) {
			p_item->set_custom_color(column, gray_color);
		} else {
			p_item->clear_custom_color(column);
		}
	}
}

// Changes the rows in place: clearing the tree four times a second would lose the scroll position and the marked row.
void AudioPlayersDebuggerPanel::_update_list() {
	const String filter = filter_edit->get_text();
	const TreeItem *marked = tree->get_selected();
	const ObjectID marked_id = marked ? ObjectID(uint64_t(marked->get_metadata(COLUMN_PLAYER))) : ObjectID();

	TreeItem *root = tree->get_root();
	TreeItem *item = root->get_first_child();
	TreeItem *to_mark = nullptr;
	int shown = 0;
	for (const AudioStreamPlayerServer::PlayerRow &row : rows) {
		if (playing_only->is_pressed() && row.state == AudioStreamPlayerServer::ROW_STOPPED) {
			continue;
		}
		if (!filter.is_empty() && !row.path.containsn(filter) && !row.stream.containsn(filter)) {
			continue;
		}
		if (!item) {
			item = tree->create_item(root);
			for (int column = 0; column < COLUMN_MAX; column++) {
				item->set_auto_translate_mode(column, AUTO_TRANSLATE_MODE_DISABLED); // Names of the project.
				if (!tree->is_column_clipping_content(column)) {
					item->set_text_overrun_behavior(column, TextServer::OVERRUN_NO_TRIMMING); // The column grows with it.
				}
			}
		}
		_update_item(item, row);
		if (marked_id.is_valid() && row.player_id == marked_id) {
			to_mark = item;
		}
		item = item->get_next();
		shown++;
	}
	while (item) {
		TreeItem *next = item->get_next();
		memdelete(item);
		item = next;
	}
	if (tree->get_selected() != to_mark) {
		tree->deselect_all();
		if (to_mark) {
			to_mark->select(COLUMN_PLAYER);
		}
	}

	if (!has_answer) {
		empty_label->set_text(TTR("Run the game to see its audio players."));
	} else if (!filter.is_empty()) {
		const String text = playing_only->is_pressed() ? TTR("No playing player or stream contains %s.") : TTR("No player or stream contains %s.");
		empty_label->set_text(vformat(text, String(U"\u201C") + filter + String(U"\u201D")));
	} else {
		empty_label->set_text(TTR("No player is playing. Sounds of AudioMixerServer are not listed here."));
	}
	empty_label->set_visible(shown == 0);
	_update_count(shown);
}

void AudioPlayersDebuggerPanel::_update_count(int p_shown) {
	const int left_out = total - int(rows.size());
	String text;
	if (left_out > 0) {
		text = vformat(TTR("%s of %s players, %s left out"), _format_count(p_shown), _format_count(total), _format_count(left_out));
	} else if (has_answer && p_shown == total) {
		text = vformat(TTRN("%s player", "%s players", total), _format_count(total));
	} else if (has_answer) {
		text = vformat(TTRN("%s of %s player", "%s of %s players", total), _format_count(p_shown), _format_count(total));
	}
	count_label->set_text(text);
	count_icon->set_visible(left_out > 0);
	const Color color = left_out > 0 ? warning_color : gray_color;
	if (count_label->get_theme_color(SceneStringName(font_color)) != color) {
		count_label->add_theme_color_override(SceneStringName(font_color), color);
	}
}

AudioPlayersDebuggerPanel::AudioPlayersDebuggerPanel(const Ref<EditorDebuggerSession> &p_session) {
	session = p_session;
	set_name(TTRC("Audio Players"));
	add_theme_constant_override("separation", 8 * EDSCALE);

	HBoxContainer *toolbar = memnew(HBoxContainer);
	toolbar->add_theme_constant_override("separation", 8 * EDSCALE);
	add_child(toolbar);

	filter_edit = memnew(LineEdit);
	filter_edit->set_name("Filter Players");
	filter_edit->set_placeholder(TTRC("Filter Players"));
	filter_edit->set_tooltip_text(TTRC("Shows the players whose path or stream contains this text."));
	filter_edit->set_custom_minimum_size(Size2(280, 0) * EDSCALE);
	filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &AudioPlayersDebuggerPanel::_update_list).unbind(1));
	toolbar->add_child(filter_edit);
	filter_icon = memnew(TextureRect);
	filter_icon->set_mouse_filter(MOUSE_FILTER_IGNORE);
	filter_icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	filter_icon->set_anchors_preset(PRESET_LEFT_WIDE);
	filter_icon->set_offset(SIDE_LEFT, 8 * EDSCALE);
	filter_icon->set_offset(SIDE_RIGHT, 24 * EDSCALE);
	filter_edit->add_child(filter_icon);

	playing_only = memnew(CheckBox);
	playing_only->set_name("Playing Only");
	playing_only->set_text(TTRC("Playing Only"));
	playing_only->set_tooltip_text(TTRC("Hides the stopped players. Paused players stay in the list."));
	playing_only->set_pressed_no_signal(true);
	playing_only->connect(SceneStringName(toggled), callable_mp(this, &AudioPlayersDebuggerPanel::_update_list).unbind(1));
	toolbar->add_child(playing_only);

	toolbar->add_spacer();
	HBoxContainer *count_box = memnew(HBoxContainer);
	count_box->add_theme_constant_override("separation", 6 * EDSCALE);
	toolbar->add_child(count_box);
	count_icon = memnew(TextureRect);
	count_icon->set_name("Left Out");
	count_icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	count_box->add_child(count_icon);
	count_label = memnew(Label);
	count_label->set_name("Count");
	count_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	count_box->add_child(count_label);

	tree = memnew(Tree);
	tree->set_name("Tree");
	tree->set_columns(COLUMN_MAX);
	tree->set_column_titles_visible(true);
	tree->set_column_title(COLUMN_PLAYER, TTRC("Player"));
	tree->set_column_title(COLUMN_STATE, TTRC("State"));
	tree->set_column_title(COLUMN_STREAM, TTRC("Stream"));
	tree->set_column_title(COLUMN_BUS, TTRC("Bus"));
	tree->set_column_title(COLUMN_POSITION, TTRC("Position"));
	tree->set_column_title(COLUMN_VOLUME, TTRC("Volume"));
	// Wide enough for a path such as `/root/Level/House/Fridge`. A tab that is too narrow for all columns scrolls sideways.
	const int widths[COLUMN_MAX] = { 250, 96, 210, 80, 130, 90 };
	for (int column = 0; column < COLUMN_MAX; column++) {
		tree->set_column_title_alignment(column, HORIZONTAL_ALIGNMENT_LEFT);
		tree->set_column_custom_minimum_width(column, widths[column] * EDSCALE);
		tree->set_column_expand(column, column == COLUMN_PLAYER);
		// Long names are cut and stand in the tooltip, the other columns grow with their text.
		tree->set_column_clip_content(column, column == COLUMN_PLAYER || column == COLUMN_STREAM || column == COLUMN_BUS);
	}
	tree->set_hide_root(true);
	tree->set_select_mode(Tree::SELECT_ROW);
	tree->set_v_size_flags(SIZE_EXPAND_FILL);
	tree->create_item();
	add_child(tree);

	empty_label = memnew(Label);
	empty_label->set_name("Empty");
	empty_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	empty_label->set_mouse_filter(MOUSE_FILTER_IGNORE);
	empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	empty_label->set_anchors_preset(PRESET_FULL_RECT);
	empty_label->set_offset(SIDE_TOP, 30 * EDSCALE); // Below the column titles.
	tree->add_child(empty_label);

	refresh_timer = memnew(Timer);
	refresh_timer->set_wait_time(REFRESH_SECONDS);
	refresh_timer->set_one_shot(false);
	refresh_timer->connect("timeout", callable_mp(this, &AudioPlayersDebuggerPanel::_refresh));
	add_child(refresh_timer);

	if (session.is_valid()) {
		session->connect("started", callable_mp(this, &AudioPlayersDebuggerPanel::_update_running));
		session->connect("stopped", callable_mp(this, &AudioPlayersDebuggerPanel::_session_stopped));
	}
	clear();
}

void AudioPlayersDebuggerPlugin::setup_session(int p_session) {
	Ref<EditorDebuggerSession> session = get_session(p_session);
	ERR_FAIL_COND(session.is_null());
	AudioPlayersDebuggerPanel *panel = memnew(AudioPlayersDebuggerPanel(session));
	session->add_session_tab(panel);
	panels[p_session] = panel->get_instance_id();
}

bool AudioPlayersDebuggerPlugin::capture(const String &p_message, const Array &p_data, int p_session) {
	if (p_message != AudioStreamPlayerServer::DEBUGGER_MESSAGE_STATE) {
		return false;
	}
	ERR_FAIL_COND_V(p_data.size() != 2 || p_data[0].get_type() != Variant::ARRAY || p_data[1].get_type() != Variant::INT, true);
	const ObjectID *panel_id = panels.getptr(p_session);
	ERR_FAIL_NULL_V(panel_id, true);
	AudioPlayersDebuggerPanel *panel = ObjectDB::get_instance<AudioPlayersDebuggerPanel>(*panel_id);
	if (panel) {
		panel->set_state(p_data[0], p_data[1]);
	}
	return true;
}

bool AudioPlayersDebuggerPlugin::has_capture(const String &p_capture) const {
	return p_capture == AudioStreamPlayerServer::DEBUGGER_CAPTURE;
}
