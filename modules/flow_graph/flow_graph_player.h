/**************************************************************************/
/*  flow_graph_player.h                                                   */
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

#include "flow_graph.h"

#include "scene/main/node.h"
#include "scene/resources/audio/audio_stream.h"
#include "servers/subtitle/subtitle_playback.h"

class DialogueLineNode;
class TTSServer;

// Plays a FlowGraph in the scene tree: a thin front end for a FlowGraphPlayback (owner exception like AnimationPlayer).
// Processing is on only while the current node waits through _process_waiting().
// Waiting DialogueLineNodes are voiced by their voice source: streams on voice_player, TTS through TTSServer.
// FlowAnimationNodes play on animation_player, FlowCutsceneNodes on cutscene_player; the graph goes on when they end.
class FlowGraphPlayer : public Node {
	GDCLASS(FlowGraphPlayer, Node);

public:
	enum CallbackModeProcess {
		CALLBACK_MODE_PROCESS_PHYSICS,
		CALLBACK_MODE_PROCESS_IDLE,
		CALLBACK_MODE_PROCESS_MANUAL,
		CALLBACK_MODE_PROCESS_MAX,
	};

private:
	Ref<FlowGraphPlayback> playback;
	Ref<FlowGraph> graph;
	Ref<FlowBlackboard> blackboard;
	bool autostart = false;
	CallbackModeProcess callback_mode_process = CALLBACK_MODE_PROCESS_IDLE;
	NodePath voice_player;

	// The voice of the waiting line. While it plays, process time is not forwarded (AFTER_VOICE delay).
	bool voicing = false;
	ObjectID voice_node;
	int64_t voice_utterance = -1;
	Ref<AudioStream> voice_stream; // The stream set on the voice player, released when the voice is over.

	// A line without a voice stream but with a `subtitle_path`: its segments run on a clock of the player, each one is
	// spoken with the persona of its speaker, and the clock waits for the utterance when it runs longer than the file.
	NodePath subtitle_player;
	bool line_active = false;
	Ref<SubtitlePlayback> line_playback;
	Vector<double> line_starts; // Segment starts in file time.
	double line_time = 0.0;
	double line_offset = 0.0;
	double line_end = 0.0;
	double line_hold = 0.0; // The clock stops here while `line_utterance` is spoken.
	int64_t line_utterance = -1;
	bool line_translate = false;
	StringName line_speaker;

	// FlowAnimationNode on animation_player, FlowCutsceneNode on cutscene_player.
	NodePath animation_player;
	NodePath cutscene_player;
	ObjectID media_node; // The AnimationPlayer or CutscenePlayer the waiting node plays on.
	ObjectID media_flow_node;
	StringName media_animation;
	bool media_starting = false; // A cutscene that fails at once finishes inside play().

	void _voice_line(const DialogueLineNode *p_line);
	void _voice_finished();
	void _release_stream(Node *p_node);
	void _utterance_ended(int64_t p_id);
	void _stop_voice();
	void _connect_tts(TTSServer *p_tts);
	void _play_line_subtitle(const DialogueLineNode *p_line, const Ref<Subtitle> &p_subtitle);
	void _line_segment_started(const Ref<SubtitleSegment> &p_segment);
	double _advance_line(double p_delta); // Returns the part of `p_delta` after the line ended, else 0.
	void _stop_line();

	void _play_media(const FlowNode *p_node, bool p_waiting);
	void _media_finished();
	void _media_animation_finished(const StringName &p_name);
	void _advance_from(ObjectID p_flow_node);
	void _stop_media();

	void _update_processing();
	void _forward_0(const StringName &p_signal);
	void _forward_1(const Variant &p_arg1, const StringName &p_signal);
	void _forward_2(const Variant &p_arg1, const Variant &p_arg2, const StringName &p_signal);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	void set_graph(const Ref<FlowGraph> &p_graph);
	Ref<FlowGraph> get_graph() const;
	void set_blackboard(const Ref<FlowBlackboard> &p_blackboard);
	Ref<FlowBlackboard> get_blackboard() const;
	void set_autostart(bool p_enabled) { autostart = p_enabled; }
	bool is_autostart() const { return autostart; }
	void set_callback_mode_process(CallbackModeProcess p_mode);
	CallbackModeProcess get_callback_mode_process() const { return callback_mode_process; }
	void set_voice_player(const NodePath &p_path);
	NodePath get_voice_player() const { return voice_player; }
	void set_subtitle_player(const NodePath &p_path) { subtitle_player = p_path; }
	NodePath get_subtitle_player() const { return subtitle_player; }
	bool is_voicing() const { return voicing; }
	void set_animation_player(const NodePath &p_path) { animation_player = p_path; }
	NodePath get_animation_player() const { return animation_player; }
	void set_cutscene_player(const NodePath &p_path) { cutscene_player = p_path; }
	NodePath get_cutscene_player() const { return cutscene_player; }
	void process(double p_delta);

	Error play(int p_from_id = FlowGraphPlayback::START_NODE_DEFAULT);
	void stop();
	bool is_playing() const;
	Ref<FlowGraphPlayback> get_playback() const;

	FlowGraphPlayer();
	~FlowGraphPlayer();
};

VARIANT_ENUM_CAST(FlowGraphPlayer::CallbackModeProcess);
