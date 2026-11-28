/**************************************************************************/
/*  subtitle_segment_panel.cpp                                            */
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

#include "subtitle_segment_panel.h"

#include "core/core_string_names.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/inspector/dialogue_speaker_editor_plugin.h"
#include "editor/inspector/editor_speaker_picker.h"
#include "editor/inspector/subtitle_editor_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/text_edit.h"
#include "scene/scene_string_names.h"
#include "servers/subtitle/dialogue_speaker.h"
#include "servers/subtitle/subtitle_server.h"

void SubtitleSegmentPanel::commit_segment_property(const Ref<Subtitle> &p_subtitle, const Ref<SubtitleSegment> &p_segment, const StringName &p_property, const Variant &p_value, const String &p_action) {
	Dictionary properties;
	properties[p_property] = p_value;
	commit_segment_properties(p_subtitle, p_segment, properties, p_action);
}

void SubtitleSegmentPanel::commit_segment_properties(const Ref<Subtitle> &p_subtitle, const Ref<SubtitleSegment> &p_segment, const Dictionary &p_properties, const String &p_action, UndoRedo::MergeMode p_merge) {
	ERR_FAIL_COND(p_subtitle.is_null() || p_segment.is_null());
	Dictionary changed_properties;
	for (const KeyValue<Variant, Variant> &property : p_properties) {
		if (p_segment->get(StringName(property.key)) != property.value) {
			changed_properties[property.key] = property.value;
		}
	}
	if (changed_properties.is_empty()) {
		return; // No empty undo steps.
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (undo_redo == nullptr) {
		for (const KeyValue<Variant, Variant> &property : changed_properties) {
			p_segment->set(StringName(property.key), property.value);
		}
		return;
	}
	undo_redo->create_action(p_action, p_merge, p_subtitle.ptr());
	undo_redo->force_fixed_history(); // The segment, without a path, would count as built into the edited scene.
	for (const KeyValue<Variant, Variant> &property : changed_properties) {
		undo_redo->add_do_property(p_segment.ptr(), StringName(property.key), property.value);
		undo_redo->add_undo_property(p_segment.ptr(), StringName(property.key), p_segment->get(StringName(property.key)));
	}
	// Marks the subtitle as edited, so Godot's Save writes it too.
	undo_redo->add_do_method(p_subtitle.ptr(), "emit_changed");
	undo_redo->add_undo_method(p_subtitle.ptr(), "emit_changed");
	undo_redo->commit_action();
}

void SubtitleSegmentPanel::edit(const Ref<Subtitle> &p_subtitle, int p_index) {
	const Ref<SubtitleSegment> new_segment = p_subtitle.is_valid() && p_index >= 0 && p_index < p_subtitle->get_segment_count() ? p_subtitle->get_segment(p_index) : Ref<SubtitleSegment>();
	if (new_segment != segment) {
		commit_pending(); // Typed for the segment shown before.
	}
	_show(p_subtitle, p_index);
}

void SubtitleSegmentPanel::_show(const Ref<Subtitle> &p_subtitle, int p_index) {
	const Ref<SubtitleSegment> new_segment = p_subtitle.is_valid() && p_index >= 0 && p_index < p_subtitle->get_segment_count() ? p_subtitle->get_segment(p_index) : Ref<SubtitleSegment>();
	if (p_subtitle != subtitle) {
		const Callable callback = callable_mp(this, &SubtitleSegmentPanel::_subtitle_changed);
		if (subtitle.is_valid() && subtitle->is_connected(CoreStringName(changed), callback)) {
			subtitle->disconnect_changed(callback);
		}
		subtitle = p_subtitle;
		if (subtitle.is_valid()) {
			subtitle->connect_changed(callback);
		}
	}
	segment = new_segment;
	segment_index = segment.is_valid() ? p_index : -1;
	update_fields();
}

void SubtitleSegmentPanel::_subtitle_changed() {
	if (subtitle.is_null() || segment.is_null()) {
		return;
	}
	// The segments may have been replaced (undo, split, reload): find the shown one, else show the one at its index.
	// Nothing is applied here: this runs inside undo and redo.
	const int64_t found = subtitle->get_segment_list().find(segment);
	_show(subtitle, found >= 0 ? int(found) : segment_index);
}

void SubtitleSegmentPanel::set_problems(const PackedStringArray &p_problems) {
	problem_label->set_text(String("\n").join(p_problems));
	problem_label->set_visible(!p_problems.is_empty());
}

void SubtitleSegmentPanel::update_fields() {
	const bool has_segment = segment.is_valid();
	empty_label->set_visible(!has_segment);
	fields->set_visible(has_segment);
	if (!has_segment) {
		set_problems(PackedStringArray());
		return;
	}
	updating = true;
	speaker_edit->set_text(segment->get_speaker());
	kind_option->select(kind_option->get_item_index(segment->get_kind()));
	const double offset = subtitle->get_time_offset();
	start_edit->set_text(SubtitleEditorHelper::format_short_time(segment->get_start_time() + offset));
	end_edit->set_text(SubtitleEditorHelper::format_short_time(segment->get_end_time() + offset));
	if (text_edit->get_text() != segment->get_text()) {
		text_edit->set_text(segment->get_text());
	}
	off_screen_check->set_pressed_no_signal(segment->is_off_screen());
	placement_option->select(placement_option->get_item_index(segment->get_placement()));
	updating = false;
	_update_speaker();
}

void SubtitleSegmentPanel::_update_speaker() {
	if (segment.is_null()) {
		return;
	}
	const StringName id = segment->get_speaker();
	Ref<DialogueSpeaker> speaker;
	const SubtitleServer *server = SubtitleServer::get_singleton();
	if (server != nullptr && id != StringName() && server->get_speakers().is_valid()) {
		speaker = server->get_speakers()->get_speaker(id);
	}
	// A known speaker: portrait, name in the theme's font color, color swatch, id and persona.
	speaker_preview->set_resource(speaker);
	speaker_preview->set_visible(speaker.is_valid());
	speaker_note->set_visible(speaker.is_null());
	if (id == StringName()) {
		speaker_note->set_text(TTR("No speaker."));
		speaker_note->remove_theme_color_override(SceneStringName(font_color));
	} else if (speaker.is_null()) {
		speaker_note->set_text(vformat(TTR("\"%s\" is not one of the project's speakers (audio/subtitles/speakers)."), id));
		if (is_inside_tree()) {
			speaker_note->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
		}
	}
}

void SubtitleSegmentPanel::_commit(const StringName &p_property, const Variant &p_value, const String &p_action, UndoRedo::MergeMode p_merge) {
	if (updating || subtitle.is_null() || segment.is_null()) {
		return;
	}
	Dictionary properties;
	properties[p_property] = p_value;
	commit_segment_properties(subtitle, segment, properties, p_action, p_merge);
}

void SubtitleSegmentPanel::commit_pending() {
	if (updating || subtitle.is_null() || segment.is_null()) {
		return;
	}
	// Only fields whose text differs from what they show for the segment: re-reading a shown time would round it
	// to milliseconds.
	Dictionary properties;
	const String speaker_text = speaker_edit->get_text().strip_edges();
	if (speaker_text != String(segment->get_speaker())) {
		properties[SNAME("speaker")] = StringName(speaker_text);
	}
	const double offset = subtitle->get_time_offset();
	double start = segment->get_start_time();
	double end = segment->get_end_time();
	bool times_valid = true;
	for (int edge = 0; edge < 2; edge++) {
		const LineEdit *time_edit = edge == 0 ? start_edit : end_edit;
		double &time = edge == 0 ? start : end;
		if (time_edit->get_text() == SubtitleEditorHelper::format_short_time(time + offset)) {
			continue;
		}
		double typed = 0.0;
		if (SubtitleEditorHelper::parse_short_time(time_edit->get_text(), typed)) {
			time = MAX(0.0, typed - offset); // The field shows stream time; the segment stores it without the offset.
		} else {
			times_valid = false;
		}
	}
	if (times_valid && end > start) {
		properties[SNAME("start_time")] = start;
		properties[SNAME("end_time")] = end;
	}
	commit_segment_properties(subtitle, segment, properties, TTR("Edit Subtitle Segment"));
	update_fields(); // Normalized times, or the stored ones again.
}

void SubtitleSegmentPanel::_kind_selected(int p_item) {
	_commit(SNAME("kind"), kind_option->get_item_id(p_item), TTR("Set Subtitle Segment Kind"));
}

void SubtitleSegmentPanel::_placement_selected(int p_item) {
	_commit(SNAME("placement"), placement_option->get_item_id(p_item), TTR("Set Subtitle Segment Placement"));
}

void SubtitleSegmentPanel::_off_screen_toggled(bool p_pressed) {
	_commit(SNAME("off_screen"), p_pressed, TTR("Set Subtitle Segment Off-Screen"));
}

void SubtitleSegmentPanel::_text_changed() {
	// Applied while typing, so Save and the dock's tools always see it; one undo step per typing run.
	_commit(SNAME("text"), text_edit->get_text(), TTR("Edit Subtitle Segment Text"), UndoRedo::MERGE_ENDS);
}

void SubtitleSegmentPanel::_open_picker() {
	if (segment.is_null()) {
		return;
	}
	if (speaker_picker == nullptr) {
		speaker_picker = memnew(EditorSpeakerPicker);
		speaker_picker->connect(SNAME("speaker_picked"), callable_mp(this, &SubtitleSegmentPanel::_speaker_picked));
		add_child(speaker_picker);
	}
	speaker_picker->popup_picker(segment->get_speaker());
}

void SubtitleSegmentPanel::_speaker_picked(const StringName &p_id) {
	// The id, the stable key; the shown name follows from it.
	_commit(SNAME("speaker"), p_id, TTR("Set Subtitle Segment Speaker"));
}

void SubtitleSegmentPanel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (SubtitleServer::get_singleton()) {
				SubtitleServer::get_singleton()->connect(SNAME("speakers_changed"), callable_mp(this, &SubtitleSegmentPanel::_update_speaker).unbind(1));
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (SubtitleServer::get_singleton()) {
				SubtitleServer::get_singleton()->disconnect(SNAME("speakers_changed"), callable_mp(this, &SubtitleSegmentPanel::_update_speaker).unbind(1));
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			speaker_button->set_button_icon(get_editor_theme_icon(SNAME("Search")));
			problem_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
			_update_speaker();
		} break;
	}
}

static void _segment_panel_add_row(GridContainer *p_grid, const String &p_name, Control *p_control) {
	p_grid->add_child(memnew(Label(p_name)));
	p_control->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	p_grid->add_child(p_control);
}

SubtitleSegmentPanel::SubtitleSegmentPanel() {
	empty_label = memnew(Label(TTR("Select a segment in the timeline or the table to edit it here.")));
	empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	empty_label->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(empty_label);

	ScrollContainer *scroll = memnew(ScrollContainer);
	scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	scroll->set_v_size_flags(SIZE_EXPAND_FILL);
	scroll->hide();
	add_child(scroll);
	fields = scroll;
	VBoxContainer *vbox = memnew(VBoxContainer);
	vbox->set_h_size_flags(SIZE_EXPAND_FILL);
	vbox->set_v_size_flags(SIZE_EXPAND_FILL);
	scroll->add_child(vbox);

	// The Inspector's speaker preview, reused: portrait, name with color swatch, id and persona.
	speaker_preview = memnew(DialogueSpeakerPreview);
	speaker_preview->hide();
	vbox->add_child(speaker_preview);
	speaker_note = memnew(Label);
	speaker_note->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	vbox->add_child(speaker_note);

	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	vbox->add_child(grid);

	HBoxContainer *speaker_row = memnew(HBoxContainer);
	speaker_edit = memnew(LineEdit);
	speaker_edit->set_name("Speaker");
	speaker_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	speaker_edit->set_accessibility_name(TTRC("Speaker"));
	speaker_edit->set_tooltip_text(TTR("The id of the speaker. Any id can be typed; the project's speakers give it a name, portrait and color."));
	speaker_edit->connect(SceneStringName(text_submitted), callable_mp(this, &SubtitleSegmentPanel::commit_pending).unbind(1));
	speaker_edit->connect(SceneStringName(focus_exited), callable_mp(this, &SubtitleSegmentPanel::commit_pending));
	speaker_row->add_child(speaker_edit);
	speaker_button = memnew(Button);
	speaker_button->set_name("PickSpeaker");
	speaker_button->set_theme_type_variation(SceneStringName(FlatButton));
	speaker_button->set_tooltip_text(TTR("Pick a speaker"));
	speaker_button->set_accessibility_name(TTRC("Pick a speaker"));
	speaker_button->connect(SceneStringName(pressed), callable_mp(this, &SubtitleSegmentPanel::_open_picker));
	speaker_row->add_child(speaker_button);
	_segment_panel_add_row(grid, TTR("Speaker"), speaker_row);

	kind_option = memnew(OptionButton);
	kind_option->set_name("Kind");
	kind_option->set_accessibility_name(TTRC("Kind"));
	for (int kind = 0; kind < SubtitleSegment::KIND_MAX; kind++) {
		kind_option->add_item(SubtitleEditorHelper::get_kind_name(SubtitleSegment::Kind(kind)), kind);
	}
	kind_option->connect(SceneStringName(item_selected), callable_mp(this, &SubtitleSegmentPanel::_kind_selected));
	_segment_panel_add_row(grid, TTR("Kind"), kind_option);

	HBoxContainer *time_row = memnew(HBoxContainer);
	start_edit = memnew(LineEdit);
	start_edit->set_name("Start");
	start_edit->set_accessibility_name(TTRC("Start"));
	end_edit = memnew(LineEdit);
	end_edit->set_name("End");
	end_edit->set_accessibility_name(TTRC("End"));
	for (LineEdit *time_edit : { start_edit, end_edit }) {
		time_edit->set_h_size_flags(SIZE_EXPAND_FILL);
		time_edit->set_select_all_on_focus(true);
		time_edit->set_tooltip_text(TTR("Seconds (5.5), minutes:seconds (0:05.500) or hours:minutes:seconds, as on the timeline (with the time offset). The end must be after the start."));
		time_edit->connect(SceneStringName(text_submitted), callable_mp(this, &SubtitleSegmentPanel::commit_pending).unbind(1));
		time_edit->connect(SceneStringName(focus_exited), callable_mp(this, &SubtitleSegmentPanel::commit_pending));
	}
	time_row->add_child(start_edit);
	time_row->add_child(memnew(Label(String::utf8("\xE2\x80\x93"))));
	time_row->add_child(end_edit);
	_segment_panel_add_row(grid, TTR("Time"), time_row);

	HBoxContainer *placement_row = memnew(HBoxContainer);
	placement_option = memnew(OptionButton);
	placement_option->set_name("Placement");
	placement_option->set_accessibility_name(TTRC("Placement"));
	placement_option->set_h_size_flags(SIZE_EXPAND_FILL);
	placement_option->add_item(TTR("Auto"), SubtitleSegment::PLACEMENT_AUTO);
	placement_option->add_item(TTR("Bottom"), SubtitleSegment::PLACEMENT_BOTTOM);
	placement_option->add_item(TTR("Top"), SubtitleSegment::PLACEMENT_TOP);
	placement_option->connect(SceneStringName(item_selected), callable_mp(this, &SubtitleSegmentPanel::_placement_selected));
	placement_row->add_child(placement_option);
	off_screen_check = memnew(CheckBox(TTR("Off-Screen")));
	off_screen_check->set_name("OffScreen");
	off_screen_check->set_tooltip_text(TTR("The speaker is not on screen, for example a voice from a radio."));
	off_screen_check->connect(SceneStringName(toggled), callable_mp(this, &SubtitleSegmentPanel::_off_screen_toggled));
	placement_row->add_child(off_screen_check);
	_segment_panel_add_row(grid, TTR("Placement"), placement_row);

	vbox->add_child(memnew(Label(TTR("Text"))));
	text_edit = memnew(TextEdit);
	text_edit->set_name("Text");
	text_edit->set_accessibility_name(TTRC("Text"));
	text_edit->set_line_wrapping_mode(TextEdit::LINE_WRAPPING_BOUNDARY);
	text_edit->set_custom_minimum_size(Size2(0, 60) * EDSCALE);
	text_edit->set_v_size_flags(SIZE_EXPAND_FILL);
	text_edit->set_tooltip_text(TTR("The text of the segment; a new line is a line break."));
	text_edit->connect(SceneStringName(text_changed), callable_mp(this, &SubtitleSegmentPanel::_text_changed));
	vbox->add_child(text_edit);

	problem_label = memnew(Label);
	problem_label->set_name("Problems");
	problem_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	problem_label->hide();
	vbox->add_child(problem_label);
}

SubtitleSegmentPanel::~SubtitleSegmentPanel() {
	const Callable callback = callable_mp(this, &SubtitleSegmentPanel::_subtitle_changed);
	if (subtitle.is_valid() && subtitle->is_connected(CoreStringName(changed), callback)) {
		subtitle->disconnect_changed(callback);
	}
}
