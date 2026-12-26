/**************************************************************************/
/*  audio_stream_transition_editor_plugin.h                               */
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
#include "editor/inspector/editor_resource_picker.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/resources/audio/audio_stream_transition.h"
#include "scene/resources/audio/audio_stream_transitions.h"

class EditorFileDialog;
class HFlowContainer;
class Label;
class PopupMenu;
class StyleBoxFlat;
class TextureRect;
class VBoxContainer;

// The picture of an `AudioStreamTransition` in the Inspector (#1871): the volume of the old stream (dashed) and of the
// new stream (solid) over time. It only shows; the rows below change the values.
class AudioStreamTransitionPreview : public Control {
	GDCLASS(AudioStreamTransitionPreview, Control);

	Ref<AudioStreamTransition> transition;

	void _draw_volume(const PackedVector2Array &p_points, float p_bottom, const Color &p_color, bool p_dashed);
	void _draw_picture();

protected:
	void _notification(int p_what);

public:
	static String get_time_text(float p_seconds); // Full seconds without a point: "2 s", but "1.5 s".

	AudioStreamTransitionPreview(const Ref<AudioStreamTransition> &p_transition);
};

// One side of a rule (#1875): the file of a stream or "Any stream", drawn like a resource row. It never loads the stream.
class StreamTransitionSide : public HBoxContainer {
	GDCLASS(StreamTransitionSide, HBoxContainer);

	StringName stream_type; // Class of the streams.

	Button *file_button = nullptr;
	Button *arrow_button = nullptr;
	String path; // As in the rule, `uid://` or `res://`.

protected:
	void _notification(int p_what);

public:
	StreamTransitionSide(const String &p_path, const StringName &p_stream_type, const String &p_any_tooltip, bool p_read_only, const Callable &p_pressed, const Callable &p_can_drop, const Callable &p_drop);
};

// The transition of a rule: with the dark box that the inspector draws only behind its own rows (#2990).
class AudioStreamTransitionPicker : public EditorResourcePicker {
	GDCLASS(AudioStreamTransitionPicker, EditorResourcePicker);

protected:
	void _notification(int p_what);

public:
	AudioStreamTransitionPicker();
};

// As wide as the rules, with the icon beside the text. A plain button puts the icon at its edge.
class AudioStreamTransitionAddButton : public Button {
	GDCLASS(AudioStreamTransitionAddButton, Button);

protected:
	void _notification(int p_what);
};

// The yellow line of a rule: what is wrong with it. The sign stands in the middle of the first line of the text (#2992).
class AudioStreamTransitionWarning : public HBoxContainer {
	GDCLASS(AudioStreamTransitionWarning, HBoxContainer);

	TextureRect *icon = nullptr;
	Label *text = nullptr;

protected:
	void _notification(int p_what);

public:
	AudioStreamTransitionWarning(const String &p_text);
};

// Edits the `rules` of a list of transitions (#1875), for sounds and for films (#2578): one box per rule with both streams,
// the transition and what is wrong with it, built like the list of a playlist. Every change is one undo step.
class EditorPropertyStreamTransitionRules : public EditorProperty {
	GDCLASS(EditorPropertyStreamTransitionRules, EditorProperty);

	enum {
		MENU_ANY_STREAM,
		MENU_LOAD,
	};

	// Classes of the streams, the transitions and the rules. A rule has `from_path`, `to_path` and `transition`.
	StringName stream_type;
	StringName transition_type;
	StringName rule_type;
	String any_tooltip; // For an empty side.

	VBoxContainer *rows = nullptr;
	Button *add_button = nullptr;
	Ref<StyleBoxFlat> row_style;
	Array shown_state; // Of the rows that stand there now. Empty: build them in any case.

	// Created when they are needed first. They change one side of the rule at `menu_index`.
	PopupMenu *side_menu = nullptr;
	EditorFileDialog *dialog = nullptr;
	int menu_index = -1;
	bool menu_is_to = false;

	Ref<Resource> _create_rule() const;
	void _set_rules(const String &p_action, const Array &p_rules);
	void _set_rule_property(int p_index, const StringName &p_property, const Variant &p_value, const String &p_action);
	void _set_stream(int p_index, bool p_is_to, const String &p_file);
	void _transition_changed(const Ref<Resource> &p_transition, int p_index);
	void _transition_selected(const Ref<Resource> &p_transition, bool p_inspect);
	bool _can_drop_stream(const Point2 &p_point, const Variant &p_data, int p_index, bool p_is_to) const;
	void _drop_stream(const Point2 &p_point, const Variant &p_data, int p_index, bool p_is_to);
	void _open_menu(Control *p_side, int p_index, bool p_is_to); // Binds of a bind come last, so the side is the first one.
	void _menu_pressed(int p_id);
	void _file_selected(const String &p_file);
	void _move(int p_index, int p_offset);
	void _remove(int p_index);
	void _add();
	void _add_row(const Ref<Resource> &p_rule, int p_index, int p_count, const String &p_warning);

protected:
	void _notification(int p_what);
	virtual void _set_read_only(bool p_read_only) override;

public:
	// One text per rule: why it is never used, or empty. Of several mistakes the first one counts.
	static Vector<String> get_warnings(const Array &p_rules);
	// Everything that the rows show, except the theme. Never empty. The same state needs no new rows.
	static Array get_shown_state(const Array &p_rules, const Vector<String> &p_warnings, bool p_read_only);
	// The line "with" of a rule: the transition and the buttons of the rule. Where the line is too narrow for both, the
	// buttons go to a line of their own, so that the name of the transition stays readable (#3110).
	static HFlowContainer *create_with_line(Control *p_label, Control *p_picker, Control *p_buttons);

	virtual void update_property() override;

	EditorPropertyStreamTransitionRules(const StringName &p_stream_type, const StringName &p_transition_type, const StringName &p_rule_type, const String &p_any_tooltip);
};

class EditorPropertyAudioStreamTransitionRules : public EditorPropertyStreamTransitionRules {
	GDCLASS(EditorPropertyAudioStreamTransitionRules, EditorPropertyStreamTransitionRules);

public:
	EditorPropertyAudioStreamTransitionRules();
};

class EditorInspectorPluginAudioStreamTransition : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginAudioStreamTransition, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_category(Object *p_object, const String &p_category) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class AudioStreamTransitionEditorPlugin : public EditorPlugin {
	GDCLASS(AudioStreamTransitionEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "AudioStreamTransition"; }

	AudioStreamTransitionEditorPlugin();
};
