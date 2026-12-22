/**************************************************************************/
/*  events_debugger_plugin.cpp                                            */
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

#include "events_debugger_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/event_server.h"
#include "core/os/os.h"
#include "core/string/char_utils.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "editor/themes/editor_theme_manager.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/scroll_bar.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "scene/resources/dpi_texture.h"
#include "scene/resources/style_box.h"
#include "scene/scene_string_names.h"

// A white dot in the middle of a square, to be colored with modulate. No icon of the editor has these sizes, and the
// icons change their color with the theme.
static Ref<Texture2D> _make_dot(int p_size, int p_diameter) {
	return DPITexture::create_from_string(vformat("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\"><circle cx=\"%s\" cy=\"%s\" r=\"%s\" fill=\"#fff\"/></svg>", p_size, p_size, p_size * 0.5, p_size * 0.5, p_diameter * 0.5), EDSCALE);
}

// A row has one line.
static String _to_one_line(const String &p_text) {
	String text = p_text.replace("\r\n", " ");
	for (int i = 0; i < text.length(); i++) {
		if (is_linebreak(text[i])) {
			text[i] = U' ';
		}
	}
	return text;
}

static String _format_time(uint64_t p_time_usec) {
	const uint64_t msec = p_time_usec / 1000;
	return vformat("%d:%02d:%02d:%03d", msec / 3600000, msec / 60000 % 60, msec / 1000 % 60, msec % 1000);
}

String EventsDebuggerPanel::_get_sender_text(const EventRecord &p_record) {
	return p_record.sender_id.is_null() ? TTR("no sender") : p_record.sender_text;
}

bool EventsDebuggerPanel::_is_shown(const EventRecord &p_record) const {
	const String filter = filter_edit->get_text();
	return filter.is_empty() || String(p_record.event).containsn(filter) || _get_sender_text(p_record).containsn(filter);
}

uint64_t EventsDebuggerPanel::_get_oldest() const {
	return record_count - records.size();
}

// The first row, if its event is no longer kept.
TreeItem *EventsDebuggerPanel::_get_outdated_row() const {
	TreeItem *row = list->get_root()->get_first_child();
	return row && uint64_t(row->get_metadata(COLUMN_TIME)) < _get_oldest() ? row : nullptr;
}

// The height of all rows whose events are no longer kept, or 0 if no other row is left.
double EventsDebuggerPanel::_get_outdated_height() const {
	TreeItem *first = list->get_root()->get_first_child();
	TreeItem *kept = first;
	while (kept && uint64_t(kept->get_metadata(COLUMN_TIME)) < _get_oldest()) {
		kept = kept->get_next();
	}
	return kept ? list->get_item_rect(kept).position.y - list->get_item_rect(first).position.y : 0.0;
}

void EventsDebuggerPanel::_add_row(uint64_t p_number) {
	const EventRecord &record = records[p_number % MAX_RECORDS];
	const String texts[COLUMN_MAX] = {
		_format_time(record.time_usec),
		record.event,
		_get_sender_text(record),
		record.payload_text,
		itos(record.listener_count),
	};
	// An outdated row is used again: a flood of events replaces all rows, and most of their texts stay the same.
	TreeItem *row = _get_outdated_row();
	if (row && row != list->get_selected()) {
		row->move_after(list->get_last_item());
	} else {
		row = list->create_item();
		row_count++;
	}
	row->set_metadata(COLUMN_TIME, p_number);
	for (int column = 0; column < COLUMN_MAX; column++) {
		const String line = _to_one_line(texts[column]);
		row->set_text(column, line);
		row->set_tooltip_text(column, line != texts[column] ? texts[column] : String());
	}
	_update_row_look(row);
}

// Gray: nobody listened. Yellow: the name is not in the list of the project.
void EventsDebuggerPanel::_update_row_look(TreeItem *p_row) {
	const EventRecord &record = records[uint64_t(p_row->get_metadata(COLUMN_TIME)) % MAX_RECORDS];
	const bool unknown = !declared_name_set.is_empty() && !declared_name_set.has(record.event);
	for (int column = 0; column < COLUMN_MAX; column++) {
		const Color color = unknown && column == COLUMN_EVENT ? unknown_color : (record.listener_count == 0 ? unheard_color : Color());
		if (p_row->get_custom_color(column) == color) {
			continue; // The tree would lay out the text again, which is the expensive part of a new row.
		}
		if (color == Color()) {
			p_row->clear_custom_color(column);
		} else {
			p_row->set_custom_color(column, color);
		}
	}
	p_row->set_icon(COLUMN_EVENT, unknown ? row_dot : Ref<Texture2D>());
	p_row->set_icon_modulate(COLUMN_EVENT, unknown_color);
}

void EventsDebuggerPanel::_update_look_of_rows() {
	for (TreeItem *row = list->get_root() ? list->get_root()->get_first_child() : nullptr; row; row = row->get_next()) {
		_update_row_look(row);
	}
}

void EventsDebuggerPanel::_update_list() {
	const uint64_t start_usec = OS::get_singleton()->get_ticks_usec();
	VScrollBar *scroll = list->get_vscroll_bar();
	const bool at_bottom = !scroll->is_visible() || scroll->get_value() >= scroll->get_max() - scroll->get_page() - 1.0;

	TreeItem *root = list->get_root();
	if (!root) {
		root = list->create_item();
	}
	const PackedStringArray names = EventServer::get_declared_names();
	if (names != declared_names) {
		declared_names = names;
		declared_name_set.clear();
		for (const String &name : names) {
			declared_name_set.insert(name);
		}
		_update_look_of_rows();
	}
	const double outdated_height = at_bottom ? 0.0 : _get_outdated_height();
	for (uint64_t number = MAX(listed_count, _get_oldest()); number < record_count; number++) {
		if (_is_shown(records[number % MAX_RECORDS])) {
			_add_row(number);
		}
	}
	listed_count = record_count;
	while (TreeItem *row = _get_outdated_row()) {
		memdelete(row);
		row_count--;
	}

	// Both calls lay out the new rows now, so the measured time holds the expensive part too.
	TreeItem *last = list->get_last_item();
	if (last != root) {
		if (at_bottom) {
			list->scroll_to_item(last);
		} else {
			(void)list->get_item_rect(last);
			scroll->set_value(scroll->get_value() - outdated_height); // The rows in view stay in their place.
		}
	}
	_update_texts();
	const double cost = (OS::get_singleton()->get_ticks_usec() - start_usec) / 1000000.0;
	update_timer->set_wait_time(MAX(UPDATE_SECONDS, cost * UPDATE_COST_FACTOR));
}

void EventsDebuggerPanel::_update_texts() {
	const int total = records.size();
	const bool filtered = !filter_edit->get_text().is_empty();
	const String total_text = DataTableGrid::format_count(total);
	const String shown_text = DataTableGrid::format_count(row_count);
	const String left_out_text = DataTableGrid::format_count(MIN(left_out, uint64_t(INT32_MAX)));
	String count_text;
	if (total > 0) {
		if (filtered && left_out > 0) {
			count_text = vformat(TTRN("%s of %s event, %s left out", "%s of %s events, %s left out", total), shown_text, total_text, left_out_text);
		} else if (filtered) {
			count_text = vformat(TTRN("%s of %s event", "%s of %s events", total), shown_text, total_text);
		} else if (left_out > 0) {
			count_text = vformat(TTRN("last %s event, %s left out", "last %s events, %s left out", total), total_text, left_out_text);
		} else {
			count_text = vformat(TTRN("%s event", "%s events", total), total_text);
		}
	}
	count_label->set_text(count_text);
	const bool dot_visible = total > 0 && left_out > 0;
	if (left_out_dot->is_visible() != dot_visible) {
		left_out_dot->set_visible(dot_visible);
		_update_count_margins();
	}
	clear_button->set_disabled(total == 0);

	String hint;
	if (total == 0 && !record_button->is_pressed()) {
		hint = TTR("Press Record to see the events of the running game.");
	} else if (total > 0 && row_count == 0) {
		hint = vformat(TTR(String(U"No event or sender contains \u201C%s\u201D.")), filter_edit->get_text());
	}
	hint_label->set_text(hint);
}

Ref<StyleBox> EventsDebuggerPanel::_make_toolbar_style(const StringName &p_name, const StringName &p_type) const {
	const int text_height = Math::ceil(get_theme_font(SceneStringName(font), p_type)->get_height(get_theme_font_size(SceneStringName(font_size), p_type)));
	const int free_height = MAX(0, int(28 * EDSCALE) - text_height);
	const Ref<StyleBox> style = get_theme_stylebox(p_name, p_type)->duplicate();
	style->set_content_margin(SIDE_TOP, free_height - free_height / 2);
	style->set_content_margin(SIDE_BOTTOM, free_height / 2);
	return style;
}

// The number is on the same line as the other texts. Beside the dot the mockup has it a pixel higher.
void EventsDebuggerPanel::_update_count_margins() {
	const Ref<StyleBox> toolbar_style = _make_toolbar_style(CoreStringName(normal), SNAME("Label"));
	const bool dot_visible = left_out_dot->is_visible();
	Ref<StyleBoxEmpty> style;
	style.instantiate(); // Up to the edge, without a margin at the sides.
	style->set_content_margin(SIDE_TOP, toolbar_style->get_margin(dot_visible ? SIDE_BOTTOM : SIDE_TOP));
	style->set_content_margin(SIDE_BOTTOM, toolbar_style->get_margin(dot_visible ? SIDE_TOP : SIDE_BOTTOM));
	count_label->add_theme_style_override(CoreStringName(normal), style);
}

void EventsDebuggerPanel::_update_theme() {
	// The colors that the theme does not have come from the mockup (#1072).
	const Color text_color = get_theme_color(SNAME("font_focus_color"), EditorStringName(Editor));
	const bool light_text = EditorThemeManager::is_dark_icon_and_font();
	// The accent of the theme is hard to read on the pressed button.
	const Color record_color = light_text ? Color::hex(0x70bafaff) : get_theme_color(SNAME("accent_color"), EditorStringName(Editor)).darkened(0.5);
	const Color error_color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
	const Color off_color = Color::hex(0x8f8f8fff);
	unheard_color = Color(text_color, 0.5);
	unknown_color = light_text ? Color::hex(0xffdd65ff) : get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
	row_dot = _make_dot(16, 8);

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

	left_out_dot->set_texture(row_dot);
	left_out_dot->set_self_modulate(unknown_color);
	count_label->add_theme_color_override(SceneStringName(font_color), Color(text_color, 0.53));
	_update_count_margins();

	hint_label->add_theme_color_override(SceneStringName(font_color), unheard_color);

	_update_look_of_rows();
	callable_mp(this, &EventsDebuggerPanel::_update_list_theme).call_deferred(); // The list gets the new theme after its parent.
}

// The margins of the mockup: the titles and the texts below them start 8 pixels after the edge of their column.
void EventsDebuggerPanel::_update_list_theme() {
	list->begin_bulk_theme_override();
	for (const StringName &style_name : { SceneStringName(panel), StringName("title_button_normal"), StringName("title_button_hover"), StringName("title_button_pressed") }) {
		list->remove_theme_style_override(style_name);
		const Ref<StyleBox> style = list->get_theme_stylebox(style_name)->duplicate();
		if (style_name == SceneStringName(panel)) {
			style->set_content_margin_all(4 * EDSCALE);
		} else {
			style->set_content_margin(SIDE_LEFT, 8 * EDSCALE);
		}
		list->add_theme_style_override(style_name, style);
	}
	list->add_theme_constant_override("inner_item_margin_left", MAX(0, int(8 * EDSCALE) - list->get_theme_constant(SNAME("h_separation"))));
	list->add_theme_constant_override("icon_h_separation", 5 * EDSCALE);
	list->add_theme_color_override("title_button_color", Color(get_theme_color(SNAME("font_focus_color"), EditorStringName(Editor)), 0.85));
	list->end_bulk_theme_override();

	// The sentence is centered below the titles.
	const int font_height = list->get_theme_font(SNAME("title_button_font"))->get_height(list->get_theme_font_size(SNAME("title_button_font_size")));
	hint_label->set_offset(SIDE_TOP, 4 * EDSCALE + font_height + list->get_theme_stylebox(SNAME("title_button_normal"))->get_minimum_size().height);
	hint_label->set_offset(SIDE_BOTTOM, -4 * EDSCALE);
}

void EventsDebuggerPanel::_record_toggled(bool p_pressed) {
	if (session->is_active()) {
		session->send_message("event_server:record", Array({ p_pressed }));
	}
	_update_texts();
}

void EventsDebuggerPanel::_filter_changed(const String &p_filter) {
	const TreeItem *selected = list->get_selected();
	const Variant selected_number = selected ? selected->get_metadata(COLUMN_TIME) : Variant();
	list->clear();
	row_count = 0;
	listed_count = 0;
	_update_list();
	if (selected_number.get_type() == Variant::NIL) {
		return;
	}
	for (TreeItem *row = list->get_root()->get_first_child(); row; row = row->get_next()) {
		if (row->get_metadata(COLUMN_TIME) == selected_number) {
			row->select(COLUMN_TIME);
			break;
		}
	}
}

void EventsDebuggerPanel::_clear() {
	records.clear();
	record_count = 0;
	listed_count = 0;
	left_out = 0;
	list->clear();
	row_count = 0;
	_update_texts();
}

// The list of the last game stays until the next one starts.
void EventsDebuggerPanel::_session_started() {
	_clear();
	if (record_button->is_pressed()) {
		_record_toggled(true);
	}
}

void EventsDebuggerPanel::_notification(int p_what) {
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

// A row: [time_usec, sender_id, event, sender_text, payload_text, listener_count].
static bool _is_batch_row(const Variant &p_row) {
	if (p_row.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array row = p_row;
	return row.size() == 6 && row[0].get_type() == Variant::INT && row[1].get_type() == Variant::INT && row[2].is_string() && row[3].is_string() && row[4].is_string() && row[5].get_type() == Variant::INT;
}

void EventsDebuggerPanel::add_batch(const Array &p_rows, uint64_t p_left_out) {
	for (const Variant &row : p_rows) {
		ERR_FAIL_COND_MSG(!_is_batch_row(row), "The game sent an event in a wrong format.");
	}
	left_out += p_left_out;
	for (const Variant &fields : p_rows) {
		const Array row = fields;
		EventRecord record;
		record.time_usec = row[0];
		record.sender_id = ObjectID(uint64_t(row[1]));
		record.event = row[2];
		record.sender_text = row[3];
		record.payload_text = row[4];
		record.listener_count = row[5];
		if (records.size() < MAX_RECORDS) {
			records.push_back(record);
		} else {
			records[record_count % MAX_RECORDS] = record;
			left_out++;
		}
		record_count++;
	}
	if (is_visible_in_tree() && update_timer->is_stopped()) {
		update_timer->start();
	}
}

EventsDebuggerPanel::EventsDebuggerPanel(const Ref<EditorDebuggerSession> &p_session) {
	session = p_session;
	set_name(TTRC("Events"));
	add_theme_constant_override("separation", 8 * EDSCALE);

	HBoxContainer *toolbar = memnew(HBoxContainer);
	toolbar->add_theme_constant_override("separation", 6 * EDSCALE);
	add_child(toolbar);

	record_button = memnew(Button);
	record_button->set_toggle_mode(true);
	record_button->set_text(TTRC("Record"));
	record_button->set_tooltip_text(TTRC("Records the events of the running game. Pressed again, it stops and keeps the list."));
	record_button->set_custom_minimum_size(Size2(88, 0) * EDSCALE);
	record_button->connect(SceneStringName(toggled), callable_mp(this, &EventsDebuggerPanel::_record_toggled));
	toolbar->add_child(record_button);

	clear_button = memnew(Button);
	clear_button->set_text(TTRC("Clear"));
	clear_button->set_tooltip_text(TTRC("Empties the list."));
	clear_button->connect(SceneStringName(pressed), callable_mp(this, &EventsDebuggerPanel::_clear));
	toolbar->add_child(clear_button);

	filter_edit = memnew(LineEdit);
	filter_edit->set_placeholder(TTRC("Filter Events"));
	filter_edit->set_accessibility_name(TTRC("Filter Events"));
	filter_edit->set_tooltip_text(TTRC("Finds a part of the event name or of the sender."));
	filter_edit->set_custom_minimum_size(Size2(280, 0) * EDSCALE);
	filter_edit->connect(SceneStringName(text_changed), callable_mp(this, &EventsDebuggerPanel::_filter_changed));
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

	list = memnew(Tree);
	// An event may have the name of a word that the editor translates.
	list->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	list->set_theme_type_variation("TreeSecondary");
	list->set_columns(COLUMN_MAX);
	list->set_column_titles_visible(true);
	list->set_column_title(COLUMN_TIME, TTR("Time"));
	list->set_column_title(COLUMN_EVENT, TTR("Event"));
	list->set_column_title(COLUMN_SENDER, TTR("Sender"));
	list->set_column_title(COLUMN_PAYLOAD, TTR("Payload"));
	list->set_column_title(COLUMN_LISTENERS, TTR("Listeners"));
	// 110, 210, 384, 240 and 84 as in the mockup. The three in the middle share more or less space in this ratio.
	const int widths[COLUMN_MAX] = { 110, 70, 128, 80, 84 };
	const int ratios[COLUMN_MAX] = { 0, 35, 64, 40, 0 };
	for (int column = 0; column < COLUMN_MAX; column++) {
		list->set_column_title_alignment(column, HORIZONTAL_ALIGNMENT_LEFT);
		list->set_column_custom_minimum_width(column, widths[column] * EDSCALE);
		list->set_column_clip_content(column, true);
		list->set_column_expand(column, ratios[column] > 0);
		if (ratios[column] > 0) {
			list->set_column_expand_ratio(column, ratios[column]);
		}
	}
	list->set_hide_root(true);
	list->set_hide_folding(true);
	list->set_select_mode(Tree::SELECT_ROW);
	list->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(list);

	hint_label = memnew(Label);
	hint_label->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	hint_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	hint_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	hint_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	list->add_child(hint_label);

	update_timer = memnew(Timer);
	update_timer->set_one_shot(true);
	update_timer->set_wait_time(UPDATE_SECONDS);
	update_timer->connect("timeout", callable_mp(this, &EventsDebuggerPanel::_update_list));
	add_child(update_timer);

	session->connect("started", callable_mp(this, &EventsDebuggerPanel::_session_started));
	_update_texts();
}

void EventsDebuggerPlugin::setup_session(int p_session) {
	Ref<EditorDebuggerSession> session = get_session(p_session);
	ERR_FAIL_COND(session.is_null());
	EventsDebuggerPanel *panel = memnew(EventsDebuggerPanel(session));
	session->add_session_tab(panel);
	panels[p_session] = panel->get_instance_id();
}

bool EventsDebuggerPlugin::capture(const String &p_message, const Array &p_data, int p_session) {
	if (p_message != "event_server:batch") {
		return false;
	}
	ERR_FAIL_COND_V(p_data.size() != 2 || p_data[0].get_type() != Variant::ARRAY || p_data[1].get_type() != Variant::INT || int64_t(p_data[1]) < 0, true);
	const ObjectID *panel_id = panels.getptr(p_session);
	ERR_FAIL_NULL_V(panel_id, true);
	EventsDebuggerPanel *panel = ObjectDB::get_instance<EventsDebuggerPanel>(*panel_id);
	if (panel) {
		panel->add_batch(p_data[0], p_data[1]);
	}
	return true;
}

bool EventsDebuggerPlugin::has_capture(const String &p_capture) const {
	return p_capture == "event_server";
}
