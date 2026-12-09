/**************************************************************************/
/*  flow_graph_player.cpp                                                 */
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

#include "flow_graph_player.h"

#include "dialogue/dialogue_nodes.h"
#include "flow_scene_nodes.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/animation/animation_player.h"
#include "scene/main/cutscene_player.h"
#include "scene/main/subtitle_player.h"
#include "scene/scene_string_names.h"
#include "servers/tts/tts_server.h"

void FlowGraphPlayer::_voice_line(const DialogueLineNode *p_line) {
	_stop_voice();
	if (p_line == nullptr || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (p_line->get_voice_source() != DialogueLineNode::VOICE_SOURCE_STREAM && !p_line->get_subtitle_path().is_empty()) {
		const Ref<Subtitle> subtitle = ResourceLoader::load(p_line->get_subtitle_path(), "Subtitle");
		if (subtitle.is_valid()) {
			_play_line_subtitle(p_line, subtitle);
			return;
		}
		// An unloadable file is skipped: the line is voiced as if it had none.
		ERR_PRINT(vformat("FlowGraphPlayer: can't load the subtitle \"%s\", the line is voiced without it.", p_line->get_subtitle_path()));
	}
	switch (p_line->get_voice_source()) {
		case DialogueLineNode::VOICE_SOURCE_STREAM: {
			if (voice_player.is_empty()) {
				return; // Recorded voices need a player; the game plays them itself.
			}
			// AudioStreamPlayer, 2D and 3D share these members; no dependency on 3D.
			Node *node = get_node_or_null(voice_player);
			ERR_FAIL_COND_MSG(node == nullptr || !node->has_signal(SNAME("finished")), vformat("FlowGraphPlayer: voice_player \"%s\" is not an audio stream player.", voice_player));
			const Ref<AudioStream> stream = p_line->load_voice();
			ERR_FAIL_COND_MSG(stream.is_null(), vformat("FlowGraphPlayer: can't load the voice \"%s\".", p_line->get_voice_path()));
			node->set(SNAME("stream"), stream);
			voice_stream = stream;
			node->connect(SNAME("finished"), callable_mp(this, &FlowGraphPlayer::_voice_finished), CONNECT_ONE_SHOT);
			voice_node = node->get_instance_id();
			voicing = true;
			node->call(SNAME("play"));
		} break;
		case DialogueLineNode::VOICE_SOURCE_TTS: {
			// Without a speech engine the line stays text only.
			TTSServer *tts = TTSServer::get_singleton();
			// Placeholder values are spoken as they are (no BBCode escaping).
			const String spoken = DialogueLineNode::translate_text(p_line->get_text(), p_line->get_translation_context(), SNAME(DialogueLineNode::TEXT_CHANNEL), playback->get_blackboard(), p_line->get_count_variable(), true);
			if (tts == nullptr || !tts->is_available() || spoken.is_empty()) {
				return;
			}
			_connect_tts(tts);
			voice_utterance = tts->speak_with_persona(spoken, p_line->find_speaker()->get_id());
			voicing = voice_utterance >= 0;
		} break;
		default: {
		} break;
	}
}

void FlowGraphPlayer::_release_stream(Node *p_node) {
	// The voice is loaded per line: release it once it is over, if the player still holds it.
	if (p_node != nullptr && voice_stream.is_valid() && Ref<AudioStream>(p_node->get(SNAME("stream"))) == voice_stream) {
		p_node->set(SNAME("stream"), Ref<AudioStream>());
	}
	voice_stream.unref();
}

void FlowGraphPlayer::_voice_finished() {
	voicing = false;
	_release_stream(ObjectDB::get_instance<Node>(voice_node));
	voice_node = ObjectID();
}

void FlowGraphPlayer::_connect_tts(TTSServer *p_tts) {
	const Callable ended = callable_mp(this, &FlowGraphPlayer::_utterance_ended);
	if (!p_tts->is_connected(SNAME("utterance_ended"), ended)) {
		p_tts->connect(SNAME("utterance_ended"), ended);
		p_tts->connect(SNAME("utterance_canceled"), ended);
	}
}

void FlowGraphPlayer::_play_line_subtitle(const DialogueLineNode *p_line, const Ref<Subtitle> &p_subtitle) {
	// The SubtitlePlayer shows the segments; this node keeps the clock, so it can wait for a spoken segment.
	SubtitlePlayer *player = subtitle_player.is_empty() ? nullptr : Object::cast_to<SubtitlePlayer>(get_node_or_null(subtitle_player));
	ERR_FAIL_COND_MSG(!subtitle_player.is_empty() && player == nullptr, vformat("FlowGraphPlayer: subtitle_player \"%s\" is not a SubtitlePlayer.", subtitle_player));
	if (player != nullptr && player->get_sync_node().is_empty()) {
		player->set_subtitle(p_subtitle);
		line_playback = player->get_playback();
	} else {
		if (player != nullptr) {
			WARN_PRINT_ONCE(vformat("FlowGraphPlayer: subtitle_player \"%s\" follows a sync_node, so subtitle_path lines are not shown on it. Clear its sync_node.", subtitle_player));
		}
		line_playback.instantiate();
		line_playback->set_subtitle(p_subtitle);
	}
	line_playback->reset();
	line_starts.clear();
	for (int i = 0; i < p_subtitle->get_segment_count(); i++) {
		line_starts.push_back(p_subtitle->get_segment(i)->get_start_time());
	}
	line_starts.sort();
	line_offset = p_subtitle->get_time_offset();
	line_end = p_subtitle->get_end_time();
	line_translate = p_subtitle->is_auto_translate();
	line_speaker = p_line->get_speaker();
	line_time = 0.0;
	line_hold = 0.0;
	line_utterance = -1;
	line_active = true;
	voicing = true;
	TTSServer *tts = TTSServer::get_singleton();
	if (tts != nullptr) {
		_connect_tts(tts);
	}
	line_playback->connect(SNAME("segment_started"), callable_mp(this, &FlowGraphPlayer::_line_segment_started));
	line_playback->update(line_offset);
	if (line_utterance < 0 && line_time >= line_end) {
		_stop_line(); // An empty subtitle.
	}
}

void FlowGraphPlayer::_line_segment_started(const Ref<SubtitleSegment> &p_segment) {
	// Without a speech engine or a persona of the speaker, the segment stays text only.
	TTSServer *tts = TTSServer::get_singleton();
	const StringName speaker = p_segment->get_speaker() != StringName() ? p_segment->get_speaker() : line_speaker;
	if (tts == nullptr || !tts->is_available() || speaker == StringName() || !tts->has_persona(speaker)) {
		return;
	}
	const String spoken = line_translate ? DialogueLineNode::translate_text(p_segment->get_text(), p_segment->get_translation_context(), SNAME(DialogueLineNode::TEXT_CHANNEL), playback->get_blackboard(), StringName(), true) : p_segment->get_text();
	if (spoken.is_empty()) {
		return;
	}
	const int64_t id = tts->speak_with_persona(spoken, speaker);
	if (id < 0) {
		return;
	}
	line_utterance = id;
	// The next segment starts when the file says, but not before this one is spoken.
	line_hold = line_end;
	const double start = p_segment->get_start_time();
	for (const double next : line_starts) {
		if (next > start) {
			line_hold = next;
			break;
		}
	}
}

double FlowGraphPlayer::_advance_line(double p_delta) {
	double time = line_time + p_delta;
	if (line_utterance >= 0 && time >= line_hold) {
		line_time = MAX(line_time, line_hold);
		return 0.0; // Wait for utterance_ended; the playback is not updated, so the next segment does not start.
	}
	line_time = time;
	line_playback->update(time + line_offset);
	if (line_utterance < 0 && time >= line_end) {
		_stop_line();
		return time - line_end; // Only the time after the end counts toward advance_delay.
	}
	return 0.0;
}

void FlowGraphPlayer::_stop_line() {
	if (!line_active) {
		return;
	}
	line_active = false;
	voicing = false;
	if (line_playback.is_valid()) {
		line_playback->disconnect(SNAME("segment_started"), callable_mp(this, &FlowGraphPlayer::_line_segment_started));
		line_playback->reset();
		line_playback.unref();
	}
	if (line_utterance >= 0) {
		line_utterance = -1;
		TTSServer *tts = TTSServer::get_singleton();
		if (tts != nullptr) {
			tts->stop();
		}
	}
}

void FlowGraphPlayer::_utterance_ended(int64_t p_id) {
	if (line_active && p_id == line_utterance) {
		line_utterance = -1;
	}
	if (voicing && p_id == voice_utterance) {
		voicing = false;
		voice_utterance = -1;
	}
}

void FlowGraphPlayer::_stop_voice() {
	if (!voicing) {
		return;
	}
	_stop_line();
	voicing = false;
	if (voice_utterance >= 0) {
		voice_utterance = -1;
		// TTSServer has no stop per utterance: this also ends other queued speech.
		TTSServer *tts = TTSServer::get_singleton();
		if (tts != nullptr) {
			tts->stop();
		}
	}
	Node *node = ObjectDB::get_instance<Node>(voice_node);
	voice_node = ObjectID();
	if (node != nullptr) {
		const Callable finished = callable_mp(this, &FlowGraphPlayer::_voice_finished);
		if (node->is_connected(SNAME("finished"), finished)) {
			node->disconnect(SNAME("finished"), finished);
		}
		node->call(SNAME("stop"));
	}
	_release_stream(node);
}

void FlowGraphPlayer::_play_media(const FlowNode *p_node, bool p_waiting) {
	_stop_media();
	if (p_node == nullptr || Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	const ObjectID flow_node = p_node->get_instance_id();
	const FlowAnimationNode *animation_node = Object::cast_to<FlowAnimationNode>(p_node);
	if (animation_node != nullptr && !animation_player.is_empty()) {
		AnimationPlayer *player = Object::cast_to<AnimationPlayer>(get_node_or_null(animation_player));
		const StringName anim_name = animation_node->get_animation();
		if (player == nullptr || !player->has_animation(anim_name)) {
			ERR_PRINT(vformat("FlowGraphPlayer: animation_player \"%s\" has no animation \"%s\"; the graph goes on.", animation_player, anim_name));
			if (p_waiting) {
				callable_mp(this, &FlowGraphPlayer::_advance_from).call_deferred(flow_node);
			}
			return;
		}
		if (p_waiting) {
			media_node = player->get_instance_id();
			media_flow_node = flow_node;
			media_animation = anim_name;
			player->connect(SceneStringName(animation_finished), callable_mp(this, &FlowGraphPlayer::_media_animation_finished));
		}
		player->play(anim_name);
		return;
	}
	const FlowCutsceneNode *cutscene_node = Object::cast_to<FlowCutsceneNode>(p_node);
	if (cutscene_node != nullptr && !cutscene_player.is_empty() && p_waiting) {
		CutscenePlayer *player = Object::cast_to<CutscenePlayer>(get_node_or_null(cutscene_player));
		const Ref<Cutscene> cutscene = cutscene_node->get_cutscene();
		if (player == nullptr || cutscene.is_null() || cutscene->get_source() == Cutscene::SOURCE_NONE) {
			ERR_PRINT(vformat("FlowGraphPlayer: can't play the cutscene of the node on cutscene_player \"%s\"; the graph goes on.", cutscene_player));
			callable_mp(this, &FlowGraphPlayer::_advance_from).call_deferred(flow_node);
			return;
		}
		media_node = player->get_instance_id();
		media_flow_node = flow_node;
		player->connect(SceneStringName(finished), callable_mp(this, &FlowGraphPlayer::_media_finished));
		player->set_cutscene(cutscene);
		media_starting = true;
		player->play();
		media_starting = false;
	}
}

void FlowGraphPlayer::_media_animation_finished(const StringName &p_name) {
	if (p_name == media_animation) {
		_media_finished();
	}
}

void FlowGraphPlayer::_media_finished() {
	const ObjectID flow_node = media_flow_node;
	_stop_media();
	if (media_starting) {
		callable_mp(this, &FlowGraphPlayer::_advance_from).call_deferred(flow_node); // Not inside `node_waiting`.
	} else {
		_advance_from(flow_node);
	}
}

void FlowGraphPlayer::_advance_from(ObjectID p_flow_node) {
	const Ref<FlowNode> current = playback->get_current_node();
	if (playback->is_waiting() && current.is_valid() && current->get_instance_id() == p_flow_node) {
		playback->advance();
	}
}

void FlowGraphPlayer::_stop_media() {
	Object *node = ObjectDB::get_instance(media_node);
	media_node = ObjectID();
	media_flow_node = ObjectID();
	media_animation = StringName();
	AnimationPlayer *animation = Object::cast_to<AnimationPlayer>(node);
	if (animation != nullptr) {
		// A plain animation runs on when the graph leaves the node early.
		animation->disconnect(SceneStringName(animation_finished), callable_mp(this, &FlowGraphPlayer::_media_animation_finished));
	}
	CutscenePlayer *cutscene = Object::cast_to<CutscenePlayer>(node);
	if (cutscene != nullptr) {
		cutscene->disconnect(SceneStringName(finished), callable_mp(this, &FlowGraphPlayer::_media_finished));
		cutscene->stop(); // A cutscene takes over the screen: it ends with its node.
	}
}

void FlowGraphPlayer::_update_processing() {
	const bool needed = playback->is_processing_needed() && !Engine::get_singleton()->is_editor_hint();
	set_process_internal(needed && callback_mode_process == CALLBACK_MODE_PROCESS_IDLE);
	set_physics_process_internal(needed && callback_mode_process == CALLBACK_MODE_PROCESS_PHYSICS);
}

void FlowGraphPlayer::_forward_0(const StringName &p_signal) {
	_stop_voice();
	_stop_media();
	_update_processing();
	emit_signal(p_signal);
}

void FlowGraphPlayer::_forward_1(const Variant &p_arg1, const StringName &p_signal) {
	_update_processing();
	emit_signal(p_signal, p_arg1);
}

void FlowGraphPlayer::_forward_2(const Variant &p_arg1, const Variant &p_arg2, const StringName &p_signal) {
	// Voiced before the game hears of the line, so a game that advances at once also stops the voice.
	const FlowNode *node = Object::cast_to<FlowNode>(p_arg2.get_validated_object());
	if (p_signal == SNAME("node_waiting")) {
		_voice_line(Object::cast_to<DialogueLineNode>(node));
		_play_media(node, true);
	} else if (p_signal == SNAME("node_entered") || p_signal == SNAME("node_exited")) {
		_stop_voice();
		_stop_media();
		const FlowAnimationNode *animation_node = Object::cast_to<FlowAnimationNode>(node);
		if (p_signal == SNAME("node_entered") && animation_node != nullptr && !animation_node->is_wait_until_finished()) {
			_play_media(node, false); // Started, and the graph goes on at once.
		}
	}
	_update_processing();
	emit_signal(p_signal, p_arg1, p_arg2);
}

void FlowGraphPlayer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (autostart && graph.is_valid() && !Engine::get_singleton()->is_editor_hint()) {
				play();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_stop_voice();
			_stop_media();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			process(get_process_delta_time());
		} break;
		case NOTIFICATION_INTERNAL_PHYSICS_PROCESS: {
			process(get_physics_process_delta_time());
		} break;
	}
}

void FlowGraphPlayer::set_graph(const Ref<FlowGraph> &p_graph) {
	graph = p_graph;
}

Ref<FlowGraph> FlowGraphPlayer::get_graph() const {
	return graph;
}

void FlowGraphPlayer::set_blackboard(const Ref<FlowBlackboard> &p_blackboard) {
	blackboard = p_blackboard;
	playback->set_blackboard(p_blackboard);
}

Ref<FlowBlackboard> FlowGraphPlayer::get_blackboard() const {
	return blackboard;
}

void FlowGraphPlayer::set_callback_mode_process(CallbackModeProcess p_mode) {
	ERR_FAIL_INDEX(p_mode, CALLBACK_MODE_PROCESS_MAX);
	callback_mode_process = p_mode;
	_update_processing();
}

void FlowGraphPlayer::set_voice_player(const NodePath &p_path) {
	voice_player = p_path;
}

Error FlowGraphPlayer::play(int p_from_id) {
	ERR_FAIL_COND_V_MSG(graph.is_null(), ERR_UNCONFIGURED, "FlowGraphPlayer: no graph to play.");
	return playback->start(graph, p_from_id);
}

void FlowGraphPlayer::stop() {
	playback->stop();
}

void FlowGraphPlayer::process(double p_delta) {
	// The time stands still while the line is voiced, so the AFTER_VOICE delay starts at the end of the voice.
	double delta = p_delta;
	if (line_active) {
		delta = _advance_line(p_delta);
	}
	if (!voicing) {
		playback->process(delta);
	}
}

bool FlowGraphPlayer::is_playing() const {
	return playback->is_playing();
}

Ref<FlowGraphPlayback> FlowGraphPlayer::get_playback() const {
	return playback;
}

void FlowGraphPlayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_graph", "graph"), &FlowGraphPlayer::set_graph);
	ClassDB::bind_method(D_METHOD("get_graph"), &FlowGraphPlayer::get_graph);
	ClassDB::bind_method(D_METHOD("set_blackboard", "blackboard"), &FlowGraphPlayer::set_blackboard);
	ClassDB::bind_method(D_METHOD("get_blackboard"), &FlowGraphPlayer::get_blackboard);
	ClassDB::bind_method(D_METHOD("set_autostart", "enabled"), &FlowGraphPlayer::set_autostart);
	ClassDB::bind_method(D_METHOD("is_autostart"), &FlowGraphPlayer::is_autostart);
	ClassDB::bind_method(D_METHOD("set_callback_mode_process", "mode"), &FlowGraphPlayer::set_callback_mode_process);
	ClassDB::bind_method(D_METHOD("get_callback_mode_process"), &FlowGraphPlayer::get_callback_mode_process);
	ClassDB::bind_method(D_METHOD("set_voice_player", "path"), &FlowGraphPlayer::set_voice_player);
	ClassDB::bind_method(D_METHOD("get_voice_player"), &FlowGraphPlayer::get_voice_player);
	ClassDB::bind_method(D_METHOD("set_subtitle_player", "path"), &FlowGraphPlayer::set_subtitle_player);
	ClassDB::bind_method(D_METHOD("get_subtitle_player"), &FlowGraphPlayer::get_subtitle_player);
	ClassDB::bind_method(D_METHOD("is_voicing"), &FlowGraphPlayer::is_voicing);
	ClassDB::bind_method(D_METHOD("set_animation_player", "path"), &FlowGraphPlayer::set_animation_player);
	ClassDB::bind_method(D_METHOD("get_animation_player"), &FlowGraphPlayer::get_animation_player);
	ClassDB::bind_method(D_METHOD("set_cutscene_player", "path"), &FlowGraphPlayer::set_cutscene_player);
	ClassDB::bind_method(D_METHOD("get_cutscene_player"), &FlowGraphPlayer::get_cutscene_player);

	ClassDB::bind_method(D_METHOD("play", "from_id"), &FlowGraphPlayer::play, DEFVAL(FlowGraphPlayback::START_NODE_DEFAULT));
	ClassDB::bind_method(D_METHOD("stop"), &FlowGraphPlayer::stop);
	ClassDB::bind_method(D_METHOD("process", "delta"), &FlowGraphPlayer::process);
	ClassDB::bind_method(D_METHOD("is_playing"), &FlowGraphPlayer::is_playing);
	ClassDB::bind_method(D_METHOD("get_playback"), &FlowGraphPlayer::get_playback);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "graph", PROPERTY_HINT_RESOURCE_TYPE, "FlowGraph"), "set_graph", "get_graph");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "blackboard", PROPERTY_HINT_RESOURCE_TYPE, "FlowBlackboard"), "set_blackboard", "get_blackboard");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "autostart"), "set_autostart", "is_autostart");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "callback_mode_process", PROPERTY_HINT_ENUM, "Physics,Idle,Manual"), "set_callback_mode_process", "get_callback_mode_process");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "subtitle_player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "SubtitlePlayer"), "set_subtitle_player", "get_subtitle_player");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "voice_player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AudioStreamPlayer,AudioStreamPlayer2D,AudioStreamPlayer3D"), "set_voice_player", "get_voice_player");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "animation_player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AnimationPlayer"), "set_animation_player", "get_animation_player");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "cutscene_player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "CutscenePlayer"), "set_cutscene_player", "get_cutscene_player");

	// Forwarded from the playback.
	ADD_SIGNAL(MethodInfo("started"));
	ADD_SIGNAL(MethodInfo("node_entered", PropertyInfo(Variant::INT, "node_id"), PropertyInfo(Variant::OBJECT, "node", PROPERTY_HINT_RESOURCE_TYPE, "FlowNode")));
	ADD_SIGNAL(MethodInfo("node_exited", PropertyInfo(Variant::INT, "node_id"), PropertyInfo(Variant::OBJECT, "node", PROPERTY_HINT_RESOURCE_TYPE, "FlowNode")));
	ADD_SIGNAL(MethodInfo("node_waiting", PropertyInfo(Variant::INT, "node_id"), PropertyInfo(Variant::OBJECT, "node", PROPERTY_HINT_RESOURCE_TYPE, "FlowNode")));
	ADD_SIGNAL(MethodInfo("event_emitted", PropertyInfo(Variant::STRING_NAME, "name"), PropertyInfo(Variant::ARRAY, "arguments")));
	ADD_SIGNAL(MethodInfo("variable_changed", PropertyInfo(Variant::STRING_NAME, "name"), PropertyInfo(Variant::NIL, "value", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT)));
	ADD_SIGNAL(MethodInfo("finished", PropertyInfo(Variant::INT, "end_node_id")));
	ADD_SIGNAL(MethodInfo("stopped"));

	BIND_ENUM_CONSTANT(CALLBACK_MODE_PROCESS_PHYSICS);
	BIND_ENUM_CONSTANT(CALLBACK_MODE_PROCESS_IDLE);
	BIND_ENUM_CONSTANT(CALLBACK_MODE_PROCESS_MANUAL);
	BIND_ENUM_CONSTANT(CALLBACK_MODE_PROCESS_MAX);
}

FlowGraphPlayer::FlowGraphPlayer() {
	playback.instantiate();
	for (const char *signal_name : { "started", "stopped" }) {
		playback->connect(signal_name, callable_mp(this, &FlowGraphPlayer::_forward_0).bind(StringName(signal_name)));
	}
	playback->connect(SNAME("finished"), callable_mp(this, &FlowGraphPlayer::_forward_1).bind(SNAME("finished")));
	for (const char *signal_name : { "node_entered", "node_exited", "node_waiting", "event_emitted", "variable_changed" }) {
		playback->connect(signal_name, callable_mp(this, &FlowGraphPlayer::_forward_2).bind(StringName(signal_name)));
	}
}

FlowGraphPlayer::~FlowGraphPlayer() {
}
