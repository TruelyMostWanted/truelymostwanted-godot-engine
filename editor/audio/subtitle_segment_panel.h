/**************************************************************************/
/*  subtitle_segment_panel.h                                              */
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

#include "core/object/undo_redo.h"
#include "scene/gui/box_container.h"
#include "servers/subtitle/subtitle.h"

class Button;
class CheckBox;
class DialogueSpeakerPreview;
class EditorSpeakerPicker;
class Label;
class LineEdit;
class OptionButton;
class TextEdit;

// All fields of one segment of a `Subtitle`: the speaker with portrait, name and color, a speaker field with the
// speaker picker, kind, start and end, a multi-line text, off-screen and placement, and the segment's problems.
// Every edit is one undo step in the history of the subtitle (typing in the text field: one step per run). Follows `changed` of the subtitle, so edits made
// elsewhere (table, timeline, Inspector, undo) show at once. Used beside the timeline of the Subtitles dock.
class SubtitleSegmentPanel : public VBoxContainer {
	GDCLASS(SubtitleSegmentPanel, VBoxContainer);

	Ref<Subtitle> subtitle;
	Ref<SubtitleSegment> segment;
	int segment_index = -1;
	bool updating = false;

	Label *empty_label = nullptr;
	Control *fields = nullptr;
	DialogueSpeakerPreview *speaker_preview = nullptr;
	Label *speaker_note = nullptr;
	LineEdit *speaker_edit = nullptr;
	Button *speaker_button = nullptr;
	EditorSpeakerPicker *speaker_picker = nullptr;
	OptionButton *kind_option = nullptr;
	LineEdit *start_edit = nullptr;
	LineEdit *end_edit = nullptr;
	TextEdit *text_edit = nullptr;
	CheckBox *off_screen_check = nullptr;
	OptionButton *placement_option = nullptr;
	Label *problem_label = nullptr;

	void _update_speaker();
	void _show(const Ref<Subtitle> &p_subtitle, int p_index);
	void _commit(const StringName &p_property, const Variant &p_value, const String &p_action, UndoRedo::MergeMode p_merge = UndoRedo::MERGE_DISABLE);
	void _kind_selected(int p_item);
	void _placement_selected(int p_item);
	void _off_screen_toggled(bool p_pressed);
	void _text_changed();
	void _open_picker();
	void _speaker_picked(const StringName &p_id);
	void _subtitle_changed();

protected:
	void _notification(int p_what);

public:
	// Sets `p_property` of `p_segment` to `p_value` as one undo step in the history of `p_subtitle`, which is
	// marked as edited.
	static void commit_segment_property(const Ref<Subtitle> &p_subtitle, const Ref<SubtitleSegment> &p_segment, const StringName &p_property, const Variant &p_value, const String &p_action);
	// The same for several properties (name -> value) in one step; properties that keep their value are left out,
	// and nothing changes when all do. Without the editor's undo history (unit tests) the values are set directly.
	static void commit_segment_properties(const Ref<Subtitle> &p_subtitle, const Ref<SubtitleSegment> &p_segment, const Dictionary &p_properties, const String &p_action, UndoRedo::MergeMode p_merge = UndoRedo::MERGE_DISABLE);

	// Shows segment `p_index` of `p_subtitle`; an index out of range shows a hint instead. Speaker and times typed
	// into the panel and not applied yet go to the segment shown before.
	void edit(const Ref<Subtitle> &p_subtitle, int p_index);
	// Applies the speaker and times typed but not submitted yet (Enter or focus loss apply them too); called before
	// saving and before the dock's own edits. Times that are no times, or an end not after the start (as on the
	// timeline), are not applied: the fields show the stored values again.
	void commit_pending();
	int get_segment_index() const { return segment_index; }
	Ref<SubtitleSegment> get_segment() const { return segment; }
	// The validation messages of the shown segment, listed at the bottom of the panel.
	void set_problems(const PackedStringArray &p_problems);
	// Fills the fields from the segment again.
	void update_fields();

	SubtitleSegmentPanel();
	~SubtitleSegmentPanel();
};
