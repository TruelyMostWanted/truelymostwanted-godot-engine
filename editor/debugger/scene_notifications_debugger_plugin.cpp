/**************************************************************************/
/*  scene_notifications_debugger_plugin.cpp                               */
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

#include "scene_notifications_debugger_plugin.h"

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/string/char_utils.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "editor/themes/editor_theme_manager.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/scroll_bar.h"
#include "scene/gui/split_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "scene/resources/dpi_texture.h"
#include "scene/resources/style_box.h"
#include "scene/scene_string_names.h"

// A white dot in the middle of a square, to be colored with modulate. No icon of the editor has these sizes, and the
// icons change their color with the theme.
Ref<Texture2D> SceneNotificationsDebuggerPanel::_make_dot(int p_size, int p_diameter) {
	return DPITexture::create_from_string(vformat("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\"><circle cx=\"%s\" cy=\"%s\" r=\"%s\" fill=\"#fff\"/></svg>", p_size, p_size, p_size * 0.5, p_size * 0.5, p_diameter * 0.5), EDSCALE);
}

// A row has one line.
String SceneNotificationsDebuggerPanel::_to_one_line(const String &p_text) {
	String text = p_text.replace("\r\n", " ");
	for (int i = 0; i < text.length(); i++) {
		if (is_linebreak(text[i])) {
			text[i] = U' ';
		}
	}
	return text;
}

String SceneNotificationsDebuggerPanel::_format_time(uint64_t p_time_usec) {
	const uint64_t msec = p_time_usec / 1000;
	return vformat("%d:%02d:%02d:%03d", msec / 3600000, msec / 60000 % 60, msec / 1000 % 60, msec % 1000);
}

// "312", or "200 of 312" as long as not all of them were told.
String SceneNotificationsDebuggerPanel::_format_nodes(const SceneNotificationRecord &p_record) {
	const String reached_text = DataTableGrid::format_count(p_record.reached_count);
	return p_record.reached_count < p_record.chosen_count ? vformat(TTR("%s of %s"), reached_text, DataTableGrid::format_count(p_record.chosen_count)) : reached_text;
}

// [time_usec, id, name, target_text, node_texts, node_classes, chosen_count, reached_count, frame_count]
bool SceneNotificationsDebuggerPanel::_is_record(const Array &p_values) {
	if (p_values.size() != 9 || !p_values[2].is_string() || !p_values[3].is_string() || p_values[4].get_type() != Variant::PACKED_STRING_ARRAY || p_values[5].get_type() != Variant::PACKED_STRING_ARRAY) {
		return false;
	}
	for (int i : { 0, 1, 6, 7, 8 }) {
		if (p_values[i].get_type() != Variant::INT || int64_t(p_values[i]) < 0 || (i >= 6 && int64_t(p_values[i]) > INT32_MAX)) {
			return false;
		}
	}
	return int64_t(p_values[1]) > 0 && PackedStringArray(p_values[4]).size() == PackedStringArray(p_values[5]).size();
}

bool SceneNotificationsDebuggerPanel::_is_shown(const SceneNotificationRecord &p_record) const {
	const String filter = filter_edit->get_text();
	return filter.is_empty() || String(p_record.name).containsn(filter) || p_record.target_text.containsn(filter);
}

// Left out by the game, or dropped here. A sending that did not end yet may count for a moment: the ones it caused arrive first.
uint64_t SceneNotificationsDebuggerPanel::_get_left_out() const {
	return earlier_count + (first_id > 0 ? last_id - first_id + 1 : 0) - records.size();
}

// The first row in view whose sending is still kept and shown, or null.
TreeItem *SceneNotificationsDebuggerPanel::_get_first_kept_row_in_view() const {
	TreeItem *row = list->get_root() ? list->get_root()->get_first_child() : nullptr;
	if (row) {
		row = list->get_item_at_position(Point2(list->get_size().x * 0.5, list->get_item_rect(row).position.y + list->get_vscroll_bar()->get_value() + 1.0));
	}
	while (row) {
		const RBMap<uint64_t, SceneNotificationRecord>::Element *record = records.find(uint64_t(row->get_metadata(COLUMN_TIME)));
		if (record && _is_shown(record->get())) {
			break;
		}
		row = row->get_next();
	}
	return row;
}

// The height of all rows above this one.
double SceneNotificationsDebuggerPanel::_get_row_offset(TreeItem *p_row) const {
	return list->get_item_rect(p_row).position.y - list->get_item_rect(list->get_root()->get_first_child()).position.y;
}

void SceneNotificationsDebuggerPanel::_update_row(TreeItem *p_row, const SceneNotificationRecord &p_record) {
	const String texts[COLUMN_MAX] = {
		_format_time(p_record.time_usec),
		p_record.name,
		p_record.target_text,
		_format_nodes(p_record),
		itos(p_record.frame_count),
	};
	const Color color = p_record.chosen_count == 0 ? gray_color : Color(); // Gray: no node was there to tell.
	for (int column = 0; column < COLUMN_MAX; column++) {
		const String line = _to_one_line(texts[column]);
		p_row->set_text(column, line);
		p_row->set_tooltip_text(column, line != texts[column] ? texts[column] : String());
		if (p_row->get_custom_color(column) == color) {
			continue; // The tree would lay out the text again, which is the expensive part of a new row.
		}
		if (color == Color()) {
			p_row->clear_custom_color(column);
		} else {
			p_row->set_custom_color(column, color);
		}
	}
}

// Walks through the records and the rows, both in the order of the IDs, and only changes what differs.
void SceneNotificationsDebuggerPanel::_update_rows() {
	TreeItem *root = list->get_root();
	if (!root) {
		root = list->create_item();
	}
	TreeItem *row = root->get_first_child();
	// Used again: a flood of sendings replaces all rows, and most of their texts stay the same.
	LocalVector<TreeItem *> outdated_rows;
	const auto skip_rows_before = [&](uint64_t p_id) {
		while (row && uint64_t(row->get_metadata(COLUMN_TIME)) < p_id) {
			TreeItem *outdated_row = row;
			row = row->get_next();
			if (outdated_row == list->get_selected()) {
				memdelete(outdated_row);
			} else {
				outdated_rows.push_back(outdated_row);
			}
		}
	};

	row_count = 0;
	for (KeyValue<uint64_t, SceneNotificationRecord> &E : records) {
		skip_rows_before(E.key);
		if (_is_shown(E.value)) {
			row_count++;
			if (row && uint64_t(row->get_metadata(COLUMN_TIME)) == E.key) {
				if (E.value.changed) {
					_update_row(row, E.value);
				}
				row = row->get_next();
			} else {
				TreeItem *new_row = nullptr;
				if (outdated_rows.is_empty()) {
					new_row = list->create_item();
				} else {
					new_row = outdated_rows[outdated_rows.size() - 1];
					outdated_rows.remove_at(outdated_rows.size() - 1);
				}
				if (row) {
					new_row->move_before(row);
				} else {
					new_row->move_after(list->get_last_item());
				}
				new_row->set_metadata(COLUMN_TIME, E.key);
				_update_row(new_row, E.value);
			}
		}
		E.value.changed = false;
	}
	skip_rows_before(UINT64_MAX);
	for (TreeItem *outdated_row : outdated_rows) {
		memdelete(outdated_row);
	}
}

void SceneNotificationsDebuggerPanel::_update_list() {
	const uint64_t start_usec = OS::get_singleton()->get_ticks_usec();
	VScrollBar *scroll = list->get_vscroll_bar();
	const double scroll_value = scroll->get_value();
	const bool at_bottom = !scroll->is_visible() || scroll_value >= scroll->get_max() - scroll->get_page() - 1.0;
	TreeItem *kept_row = at_bottom ? nullptr : _get_first_kept_row_in_view();
	const double kept_offset = kept_row ? _get_row_offset(kept_row) : 0.0;

	_update_rows();

	TreeItem *last = list->get_last_item();
	if (last != list->get_root()) {
		list->scroll_to_item(last); // Lays out the new rows now, so the measured time holds the expensive part too.
		if (!at_bottom) {
			scroll->set_value(scroll_value + (kept_row ? _get_row_offset(kept_row) - kept_offset : 0.0)); // The rows in view stay in their place.
		}
	}
	_update_nodes();
	_update_texts();
	const double cost = (OS::get_singleton()->get_ticks_usec() - start_usec) / 1000000.0;
	update_timer->set_wait_time(MAX(UPDATE_SECONDS, cost * UPDATE_COST_FACTOR));
}

void SceneNotificationsDebuggerPanel::_clear_nodes() {
	node_list->clear();
	node_list->get_vscroll_bar()->set_value(0);
	shown_id = 0;
	node_count = 0;
	more_row = nullptr;
}

// Shows the nodes of the selected sending. While it is spread, only the new ones are added.
void SceneNotificationsDebuggerPanel::_update_nodes() {
	const TreeItem *selected = list->get_selected();
	const RBMap<uint64_t, SceneNotificationRecord>::Element *element = selected ? records.find(uint64_t(selected->get_metadata(COLUMN_TIME))) : nullptr;
	if (!element) {
		_clear_nodes();
		node_list->set_column_title(0, TTR("Nodes"));
		node_hint_label->set_text(records.is_empty() ? String() : TTR("Select a notification to see its nodes."));
		return;
	}
	const SceneNotificationRecord &record = element->get();
	if (shown_id != element->key() || node_count > record.node_texts.size()) {
		_clear_nodes();
		shown_id = element->key();
		node_list->create_item();
	}
	node_list->set_column_title(0, _to_one_line(record.name) + ": " + vformat(TTRN("%s node", "%s nodes", record.chosen_count), _format_nodes(record)));
	node_hint_label->set_text(String());

	for (; node_count < record.node_texts.size(); node_count++) {
		const String &node_class = record.node_classes[node_count];
		TreeItem *row = node_list->create_item();
		row->set_text(0, _to_one_line(record.node_texts[node_count]));
		row->set_text_overrun_behavior(0, TextServer::OVERRUN_NO_TRIMMING); // The name of the node is at the end: a long path gets a scrollbar.
		row->set_icon(0, EditorNode::get_singleton()->get_class_icon(node_class.is_empty() ? String("Node") : node_class, "Node"));
		if (more_row) {
			row->move_before(more_row);
		}
	}
	const int more_count = record.reached_count - node_count;
	if (more_count <= 0) {
		return;
	}
	if (!more_row) {
		more_row = node_list->create_item();
		more_row->set_custom_color(0, gray_color);
		more_row->set_selectable(0, false);
	}
	const String more_text = node_count > 0 ? TTRN("%s more node is not listed.", "%s more nodes are not listed.", more_count) : TTRN("%s node is not listed.", "%s nodes are not listed.", more_count);
	more_row->set_text(0, vformat(more_text, DataTableGrid::format_count(more_count)));
}

void SceneNotificationsDebuggerPanel::_update_texts() {
	const int total = records.size();
	const uint64_t left_out = _get_left_out();
	const bool filtered = !filter_edit->get_text().is_empty();
	const String total_text = DataTableGrid::format_count(total);
	const String shown_text = DataTableGrid::format_count(row_count);
	const String left_out_text = DataTableGrid::format_count(MIN(left_out, uint64_t(INT32_MAX)));
	String count_text;
	if (total > 0) {
		if (filtered && left_out > 0) {
			count_text = vformat(TTRN("%s of %s notification, %s left out", "%s of %s notifications, %s left out", total), shown_text, total_text, left_out_text);
		} else if (filtered) {
			count_text = vformat(TTRN("%s of %s notification", "%s of %s notifications", total), shown_text, total_text);
		} else if (left_out > 0) {
			count_text = vformat(TTRN("last %s notification, %s left out", "last %s notifications, %s left out", total), total_text, left_out_text);
		} else {
			count_text = vformat(TTRN("%s notification", "%s notifications", total), total_text);
		}
	}
	count_label->set_text(count_text);
	const bool dot_visible = total > 0 && left_out > 0;
	if (left_out_dot->is_visible() != dot_visible) {
		left_out_dot->set_visible(dot_visible);
		_update_count_look();
	}
	clear_button->set_disabled(total == 0);

	String hint;
	if (total == 0 && !record_button->is_pressed()) {
		hint = TTR("Press Record to see the scene notifications of the running game.");
	} else if (filtered && total > 0 && row_count == 0) { // Without a filter, the rows of new records only come with the timer.
		hint = vformat(TTR("No name or target contains %s."), String(U"\u201C") + filter_edit->get_text() + String(U"\u201D"));
	}
	hint_label->set_text(hint);
}

Ref<StyleBox> SceneNotificationsDebuggerPanel::_make_toolbar_style(const StringName &p_name, const StringName &p_type) const {
	const int text_height = Math::ceil(get_theme_font(SceneStringName(font), p_type)->get_height(get_theme_font_size(SceneStringName(font_size), p_type)));
	const int free_height = MAX(0, int(28 * EDSCALE) - text_height);
	const Ref<StyleBox> style = get_theme_stylebox(p_name, p_type)->duplicate();
	style->set_content_margin(SIDE_TOP, free_height - free_height / 2);
	style->set_content_margin(SIDE_BOTTOM, free_height / 2);
	return style;
}

// The number is on the same line as the other texts. Beside the dot the mockup has it a pixel higher and yellow.
void SceneNotificationsDebuggerPanel::_update_count_look() {
	const Ref<StyleBox> toolbar_style = _make_toolbar_style(CoreStringName(normal), SNAME("Label"));
	const bool dot_visible = left_out_dot->is_visible();
	Ref<StyleBoxEmpty> style;
	style.instantiate(); // Up to the edge, without a margin at the sides.
	style->set_content_margin(SIDE_TOP, toolbar_style->get_margin(dot_visible ? SIDE_BOTTOM : SIDE_TOP));
	style->set_content_margin(SIDE_BOTTOM, toolbar_style->get_margin(dot_visible ? SIDE_TOP : SIDE_BOTTOM));
	count_label->add_theme_style_override(CoreStringName(normal), style);
	count_label->add_theme_color_override(SceneStringName(font_color), dot_visible ? left_out_color : count_color);
}

void SceneNotificationsDebuggerPanel::_update_theme() {
	// The colors that the theme does not have come from the mockup (#1437).
	const Color text_color = get_theme_color(SNAME("font_focus_color"), EditorStringName(Editor));
	const bool light_text = EditorThemeManager::is_dark_icon_and_font();
	// The accent of the theme is hard to read on the pressed button.
	const Color record_color = light_text ? Color::hex(0x70bafaff) : get_theme_color(SNAME("accent_color"), EditorStringName(Editor)).darkened(0.5);
	const Color error_color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
	const Color off_color = Color::hex(0x8f8f8fff);
	gray_color = Color(text_color, 0.5);
	left_out_color = light_text ? Color::hex(0xffdd65ff) : get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
	count_color = Color(text_color, 0.53);

	record_button->set_button_icon(_make_dot(10, 10));
	record_button->add_theme_color_override("font_pressed_color", record_color);
	record_button->add_theme_color_override("font_hover_pressed_color", record_color);
	record_button->add_theme_color_override("icon_normal_color", off_color);
	record_button->add_theme_color_override("icon_hover_color", off_color);
	record_button->add_theme_color_override("icon_focus_color", off_color);
	record_button->add_theme_color_override("icon_pressed_color", error_color);
	record_button->add_theme_color_override("icon_hover_pressed_color", error_color);

	record_button->add_theme_constant_override("h_separation", 7 * EDSCALE);

	// The styles keep the look of the theme and get the margins of the mockup, for a height of 28 pixels. They come from
	// this panel: the ones of the controls are already the changed copies.
	for (const StringName &style_name : { CoreStringName(normal), SceneStringName(hover), SceneStringName(pressed), StringName("hover_pressed"), StringName("disabled") }) {
		const Ref<StyleBox> style = _make_toolbar_style(style_name, SNAME("Button"));
		style->set_content_margin(SIDE_LEFT, 12 * EDSCALE);
		style->set_content_margin(SIDE_RIGHT, 11 * EDSCALE); // The width of the text is rounded up.
		record_button->add_theme_style_override(style_name, style);
		clear_button->add_theme_style_override(style_name, style);
	}
	const Ref<StyleBox> filter_style = _make_toolbar_style(CoreStringName(normal), SNAME("LineEdit"));
	filter_style->set_content_margin(is_layout_rtl() ? SIDE_RIGHT : SIDE_LEFT, 30 * EDSCALE);
	filter_edit->add_theme_style_override(CoreStringName(normal), filter_style);
	filter_edit->add_theme_style_override("read_only", filter_style); // Never seen, but the height is the one of the taller style.
	filter_icon->set_texture(get_editor_theme_icon(SNAME("Search")));

	left_out_dot->set_texture(_make_dot(16, 8));
	left_out_dot->set_self_modulate(left_out_color);
	_update_count_look();

	hint_label->add_theme_color_override(SceneStringName(font_color), gray_color);
	node_hint_label->add_theme_color_override(SceneStringName(font_color), gray_color);

	for (KeyValue<uint64_t, SceneNotificationRecord> &E : records) {
		E.value.changed = true; // Its row may have the old gray.
	}
	callable_mp(this, &SceneNotificationsDebuggerPanel::_update_list_theme).call_deferred(); // The lists get the new theme after their parent.
}

// The margins of the mockup: the titles and the texts below them start 8 pixels after the edge of their column.
void SceneNotificationsDebuggerPanel::_update_list_theme() {
	for (Tree *tree : { list, node_list }) {
		tree->begin_bulk_theme_override();
		for (const StringName &style_name : { SceneStringName(panel), StringName("title_button_normal"), StringName("title_button_hover"), StringName("title_button_pressed") }) {
			tree->remove_theme_style_override(style_name);
			const Ref<StyleBox> style = tree->get_theme_stylebox(style_name)->duplicate();
			if (style_name == SceneStringName(panel)) {
				style->set_content_margin_all(4 * EDSCALE);
			} else {
				style->set_content_margin(SIDE_LEFT, 8 * EDSCALE);
			}
			tree->add_theme_style_override(style_name, style);
		}
		tree->add_theme_constant_override("inner_item_margin_left", MAX(0, int(8 * EDSCALE) - tree->get_theme_constant(SNAME("h_separation"))));
		tree->add_theme_constant_override("icon_h_separation", 5 * EDSCALE);
		tree->add_theme_color_override("title_button_color", Color(get_theme_color(SNAME("font_focus_color"), EditorStringName(Editor)), 0.85));
		tree->end_bulk_theme_override();
	}

	// One sentence is centered below the titles, the other one starts below its title.
	const int font_height = list->get_theme_font(SNAME("title_button_font"))->get_height(list->get_theme_font_size(SNAME("title_button_font_size")));
	const float title_bottom = 4 * EDSCALE + font_height + list->get_theme_stylebox(SNAME("title_button_normal"))->get_minimum_size().height;
	hint_label->set_offset(SIDE_TOP, title_bottom);
	hint_label->set_offset(SIDE_BOTTOM, -4 * EDSCALE);
	node_hint_label->set_offset(SIDE_LEFT, 12 * EDSCALE);
	node_hint_label->set_offset(SIDE_TOP, title_bottom);
	node_hint_label->set_offset(SIDE_RIGHT, -12 * EDSCALE);
	node_hint_label->set_offset(SIDE_BOTTOM, -4 * EDSCALE);

	_clear_nodes(); // The icons and the gray are the ones of the old theme.
	if (is_visible_in_tree()) {
		_update_list();
	}
}

void SceneNotificationsDebuggerPanel::_record_toggled(bool p_pressed) {
	if (p_pressed && first_id > 0) {
		// What the game sent in between was not recorded, but it is not left out either.
		earlier_count += last_id - first_id + 1;
		earlier_id = last_id;
		first_id = 0;
	}
	if (session->is_active()) {
		session->send_message("scene_notification_server:record", Array({ p_pressed }));
	}
	_update_texts();
}

void SceneNotificationsDebuggerPanel::_filter_changed(const String &p_filter) {
	_update_list();
}

void SceneNotificationsDebuggerPanel::_clear() {
	records.clear();
	first_id = 0;
	earlier_count = 0;
	cleared_id = last_id; // A sending that is still spread must not come back.
	list->clear();
	row_count = 0;
	_update_nodes();
	_update_texts();
}

// The list of the last game stays until the next one starts, which counts its sendings from 1 again.
void SceneNotificationsDebuggerPanel::_session_started() {
	_clear();
	last_id = 0;
	earlier_id = 0;
	cleared_id = 0;
	if (record_button->is_pressed()) {
		_record_toggled(true);
	}
}

void SceneNotificationsDebuggerPanel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_update_theme();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				_update_list();
			}
		} break;
	}
}

void SceneNotificationsDebuggerPanel::add_batch(const Array &p_records) {
	for (const Variant &values : p_records) {
		ERR_FAIL_COND_MSG(values.get_type() != Variant::ARRAY || !_is_record(values), "The game sent a scene notification in a wrong format.");
	}
	for (const Variant &values : p_records) {
		_add_record(values);
	}
	if (is_visible_in_tree() && update_timer->is_stopped()) {
		update_timer->start();
	}
}

void SceneNotificationsDebuggerPanel::_add_record(const Array &p_values) {
	const uint64_t id = p_values[1];
	if (id <= cleared_id || (id <= earlier_id && !records.has(id))) {
		return;
	}
	if (id > earlier_id) {
		first_id = first_id == 0 ? id : MIN(first_id, id);
		last_id = MAX(last_id, id);
	}
	SceneNotificationRecord record;
	record.time_usec = p_values[0];
	record.name = p_values[2];
	record.target_text = p_values[3];
	record.node_texts = p_values[4];
	record.node_classes = p_values[5];
	record.chosen_count = p_values[6];
	record.reached_count = p_values[7];
	record.frame_count = p_values[8];
	records.insert(id, record);
	if (records.size() > MAX_RECORDS) {
		records.erase(records.front());
	}
}

SceneNotificationsDebuggerPanel::SceneNotificationsDebuggerPanel(const Ref<EditorDebuggerSession> &p_session) {
	session = p_session;
	set_name(TTRC("Scene Notifications"));
	add_theme_constant_override("separation", 8 * EDSCALE);

	HBoxContainer *toolbar = memnew(HBoxContainer);
	toolbar->add_theme_constant_override("separation", 6 * EDSCALE);
	add_child(toolbar);

	record_button = memnew(Button);
	record_button->set_toggle_mode(true);
	record_button->set_text(TTRC("Record"));
	record_button->set_tooltip_text(TTRC("Records the scene notifications of the running game. Pressed again, it stops and keeps the list."));
	record_button->set_custom_minimum_size(Size2(88, 0) * EDSCALE);
	record_button->connect(SceneStringName(toggled), callable_mp(this, &SceneNotificationsDebuggerPanel::_record_toggled));
	toolbar->add_child(record_button);

	clear_button = memnew(Button);
	clear_button->set_text(TTRC("Clear"));
	clear_button->set_tooltip_text(TTRC("Empties the list."));
	clear_button->connect(SceneStringName(pressed), callable_mp(this, &SceneNotificationsDebuggerPanel::_clear));
	toolbar->add_child(clear_button);

	filter_edit = memnew(LineEdit);
	filter_edit->set_placeholder(TTRC("Filter Notifications"));
	filter_edit->set_accessibility_name(TTRC("Filter Notifications"));
	filter_edit->set_tooltip_text(TTRC("Finds a part of the name or of the target."));
	filter_edit->set_custom_minimum_size(Size2(280, 0) * EDSCALE);
	filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &SceneNotificationsDebuggerPanel::_filter_changed));
	toolbar->add_child(filter_edit);

	filter_icon = memnew(TextureRect);
	filter_icon->set_mouse_filter(MOUSE_FILTER_IGNORE);
	filter_icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	filter_icon->set_anchors_and_offsets_preset(PRESET_LEFT_WIDE);
	filter_icon->set_offset(SIDE_LEFT, 8 * EDSCALE);
	filter_icon->set_offset(SIDE_RIGHT, 24 * EDSCALE);
	filter_edit->add_child(filter_icon);

	toolbar->add_spacer();

	HBoxContainer *count_box = memnew(HBoxContainer);
	count_box->add_theme_constant_override("separation", 2 * EDSCALE);
	toolbar->add_child(count_box);
	left_out_dot = memnew(TextureRect);
	left_out_dot->set_mouse_filter(MOUSE_FILTER_IGNORE);
	left_out_dot->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	left_out_dot->set_custom_minimum_size(Size2(0, 24) * EDSCALE); // The dot is 2 pixels above the middle of the toolbar, as in the mockup.
	left_out_dot->set_v_size_flags(SIZE_SHRINK_BEGIN);
	left_out_dot->hide();
	count_box->add_child(left_out_dot);
	count_label = memnew(Label);
	count_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	count_box->add_child(count_label);

	HSplitContainer *split = memnew(HSplitContainer);
	split->add_theme_constant_override("separation", 8 * EDSCALE);
	split->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(split);

	list = memnew(Tree);
	list->set_columns(COLUMN_MAX);
	list->set_column_title(COLUMN_TIME, TTR("Time"));
	list->set_column_title(COLUMN_NOTIFICATION, TTR("Notification"));
	list->set_column_title(COLUMN_SENT_TO, TTR("Sent To"));
	list->set_column_title(COLUMN_NODES, TTR("Nodes"));
	list->set_column_title(COLUMN_FRAMES, TTR("Frames"));
	// 100, 130, 288, 110 and 64 as in the mockup. The three in the middle share more or less space in this ratio.
	const int widths[COLUMN_MAX] = { 100, 104, 230, 88, 64 };
	const int ratios[COLUMN_MAX] = { 0, 13, 29, 11, 0 };
	for (int column = 0; column < COLUMN_MAX; column++) {
		list->set_column_custom_minimum_width(column, widths[column] * EDSCALE);
		list->set_column_clip_content(column, true);
		list->set_column_expand(column, ratios[column] > 0);
		if (ratios[column] > 0) {
			list->set_column_expand_ratio(column, ratios[column]);
		}
	}
	list->connect(SceneStringName(item_selected), callable_mp(this, &SceneNotificationsDebuggerPanel::_update_nodes));

	node_list = memnew(Tree);

	// 700 and 428 pixels as in the mockup.
	list->set_stretch_ratio(175);
	node_list->set_stretch_ratio(107);
	for (Tree *tree : { list, node_list }) {
		// A notification may have the name of a word that the editor translates.
		tree->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
		tree->set_theme_type_variation("TreeSecondary");
		tree->set_column_titles_visible(true);
		for (int column = 0; column < tree->get_columns(); column++) {
			tree->set_column_title_alignment(column, HORIZONTAL_ALIGNMENT_LEFT);
		}
		tree->set_hide_root(true);
		tree->set_hide_folding(true);
		tree->set_select_mode(Tree::SELECT_ROW);
		tree->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
		tree->set_h_size_flags(SIZE_EXPAND_FILL);
		split->add_child(tree);
	}

	hint_label = memnew(Label);
	hint_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	hint_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	list->add_child(hint_label);
	node_hint_label = memnew(Label);
	node_hint_label->set_theme_type_variation("LabelNoMargin"); // Its offsets are the ones of the mockup.
	node_list->add_child(node_hint_label);
	for (Label *label : { hint_label, node_hint_label }) {
		label->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
		label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	}

	update_timer = memnew(Timer);
	update_timer->set_one_shot(true);
	update_timer->set_wait_time(UPDATE_SECONDS);
	update_timer->connect("timeout", callable_mp(this, &SceneNotificationsDebuggerPanel::_update_list));
	add_child(update_timer);

	session->connect("started", callable_mp(this, &SceneNotificationsDebuggerPanel::_session_started));
	_update_nodes();
	_update_texts();
}

void SceneNotificationsDebuggerPlugin::setup_session(int p_session) {
	Ref<EditorDebuggerSession> session = get_session(p_session);
	ERR_FAIL_COND(session.is_null());
	SceneNotificationsDebuggerPanel *panel = memnew(SceneNotificationsDebuggerPanel(session));
	session->add_session_tab(panel);
	panels[p_session] = panel->get_instance_id();
}

bool SceneNotificationsDebuggerPlugin::capture(const String &p_message, const Array &p_data, int p_session) {
	if (p_message != "scene_notification_server:batch") {
		return false;
	}
	const ObjectID *panel_id = panels.getptr(p_session);
	ERR_FAIL_NULL_V(panel_id, true);
	SceneNotificationsDebuggerPanel *panel = ObjectDB::get_instance<SceneNotificationsDebuggerPanel>(*panel_id);
	if (panel) {
		panel->add_batch(p_data);
	}
	return true;
}

bool SceneNotificationsDebuggerPlugin::has_capture(const String &p_capture) const {
	return p_capture == "scene_notification_server";
}
