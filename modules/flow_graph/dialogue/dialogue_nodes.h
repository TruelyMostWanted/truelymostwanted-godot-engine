/**************************************************************************/
/*  dialogue_nodes.h                                                      */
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

#include "../flow_nodes.h"

#include "core/variant/binder_common.h"
#include "scene/resources/audio/audio_stream.h"
#include "servers/subtitle/dialogue_speaker.h"
#include "servers/subtitle/subtitle.h"

// Dialogue node types. They wait for the game's dialogue UI, which reacts to FlowGraphPlayback.node_waiting and
// continues with advance() (lines) or choose() (choices). The waiting state lives in the playback, so a restored
// FlowGraphState shows the same line or choice again without reconnecting anything.

// One answer of a DialogueChoiceNode: text, flow output and an optional condition.
class DialogueOption : public Resource {
	GDCLASS(DialogueOption, Resource);

	StringName port;
	String text;
	String condition;
	bool once = false;

	// Parsed once per set of blackboard variable names, dropped when the condition changes.
	mutable Ref<Expression> parsed;
	mutable PackedStringArray parsed_names;

protected:
	static void _bind_methods();

public:
	void set_port(const StringName &p_port);
	StringName get_port() const { return port; }
	void set_text(const String &p_text);
	String get_text() const { return text; }
	void set_condition(const String &p_condition);
	String get_condition() const { return condition; }
	void set_once(bool p_once);
	bool is_once() const { return once; }

	// True if the condition is empty or evaluates to true. Every variable of the blackboard is an input by its name.
	bool is_condition_met(const Ref<FlowBlackboard> &p_blackboard) const;
};

// A line of dialogue: who speaks and what. Waits until the UI calls FlowGraphPlayback.advance(), or continues by
// itself after the voice (ADVANCE_MODE_AFTER_VOICE). The voice is a path, loaded when the line is shown.
class DialogueLineNode : public FlowNode {
	GDCLASS(DialogueLineNode, FlowNode);

public:
	enum VoiceSource {
		VOICE_SOURCE_NONE,
		VOICE_SOURCE_STREAM,
		VOICE_SOURCE_TTS,
		VOICE_SOURCE_MAX,
	};

	enum AdvanceMode {
		ADVANCE_MODE_INPUT,
		ADVANCE_MODE_AFTER_VOICE,
		ADVANCE_MODE_MAX,
	};

	// The translation domain of line texts, speaker names and subtitles.
	static constexpr const char *TEXT_CHANNEL = "subtitles";

private:
	StringName speaker;
	String text;
	StringName translation_context;
	String voice_path;
	String subtitle_path;
	String portrait_path;
	AdvanceMode advance_mode = ADVANCE_MODE_INPUT;
	double advance_delay = 0.0;
	StringName count_variable;

protected:
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();
	TypedArray<FlowPort> _create_input_ports() const override;
	TypedArray<FlowPort> _create_output_ports() const override;
	String _get_default_category() const override { return "Dialogue"; }
	PackedStringArray _get_default_inline_properties() const override;
	PackedStringArray _get_default_configuration_warnings() const override;
	TypedArray<PackedStringArray> _get_default_translatable_strings() const override;
	FlowGraphPlayback::EnterResult _default_enter(FlowGraphPlayback *p_playback) const override;
	bool _default_process_waiting(FlowGraphPlayback *p_playback, double p_delta) const override;
	bool _has_default_process_waiting() const override { return advance_mode == ADVANCE_MODE_AFTER_VOICE; }

public:
	// Translates `p_text` in the domain `p_channel` (plural form from `p_count_variable`) and fills its `{name}`
	// placeholders from the blackboard variables first, then from TextInsertionServer. A message the channel does
	// not know is looked up in the main domain (project translations) for the channel's locale. Also used for
	// options. `p_spoken`: placeholder values are not escaped (text to speech).
	static String translate_text(const String &p_text, const StringName &p_context, const StringName &p_channel, const Ref<FlowBlackboard> &p_blackboard, const StringName &p_count_variable = StringName(), bool p_spoken = false);

	void set_speaker(const StringName &p_speaker);
	StringName get_speaker() const { return speaker; }
	void set_text(const String &p_text);
	String get_text() const { return text; }
	void set_translation_context(const StringName &p_context);
	StringName get_translation_context() const { return translation_context; }
	void set_voice_path(const String &p_path);
	String get_voice_path() const { return voice_path; }
	void set_subtitle_path(const String &p_path);
	String get_subtitle_path() const { return subtitle_path; }
	void set_portrait_path(const String &p_path);
	String get_portrait_path() const { return portrait_path; }
	void set_advance_mode(AdvanceMode p_mode);
	AdvanceMode get_advance_mode() const { return advance_mode; }
	void set_advance_delay(double p_seconds);
	double get_advance_delay() const { return advance_delay; }
	void set_count_variable(const StringName &p_variable);
	StringName get_count_variable() const { return count_variable; }

	// The speaker with the id `speaker` in SubtitleServer.speakers, or null (C++ only, for FlowGraphPlayer).
	Ref<DialogueSpeaker> find_speaker() const;
	VoiceSource get_voice_source() const;
	Ref<AudioStream> load_voice() const;
	String get_translated_text(const Ref<FlowBlackboard> &p_blackboard = Ref<FlowBlackboard>()) const;
	String get_translated_speaker_name() const;
	Ref<Subtitle> to_subtitle(double p_duration = -1.0) const;
	// The subtitle of the line: the voice's subtitle (its `subtitle_path` or a sidecar file), else `subtitle_path`,
	// else to_subtitle(). A file that can't be loaded is skipped.
	Ref<Subtitle> load_subtitle() const;
};

// A choice between options. One flow output per option; waits until the UI calls FlowGraphPlayback.choose().
class DialogueChoiceNode : public FlowNode {
	GDCLASS(DialogueChoiceNode, FlowNode);

	Vector<Ref<DialogueOption>> options;
	StringName translation_context;

	void _options_changed();
	int _find_option(const StringName &p_port) const;

protected:
	static void _bind_methods();
	TypedArray<FlowPort> _create_input_ports() const override;
	TypedArray<FlowPort> _create_output_ports() const override;
	String _get_default_category() const override { return "Dialogue"; }
	PackedStringArray _get_default_configuration_warnings() const override;
	TypedArray<PackedStringArray> _get_default_translatable_strings() const override;
	FlowGraphPlayback::EnterResult _default_enter(FlowGraphPlayback *p_playback) const override { return FlowGraphPlayback::ENTER_RESULT_WAIT; }
	StringName _default_choose_exit(FlowGraphPlayback *p_playback) const override;
	TypedArray<FlowExit> _default_get_available_exits(FlowGraphPlayback *p_playback) const override;
	void _default_exit(FlowGraphPlayback *p_playback, const StringName &p_port) const override;

public:
	void set_options(const TypedArray<DialogueOption> &p_options);
	TypedArray<DialogueOption> get_options() const;
	void set_translation_context(const StringName &p_context);
	StringName get_translation_context() const { return translation_context; }

	StringName get_option_port(int p_index) const;
};

VARIANT_ENUM_CAST(DialogueLineNode::VoiceSource);
VARIANT_ENUM_CAST(DialogueLineNode::AdvanceMode);
