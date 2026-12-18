/**************************************************************************/
/*  cutscene_player.cpp                                                   */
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

#include "cutscene_player.h"

#include "core/config/engine.h"
#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/animation/animation_player.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/subtitle_player.h"
#include "scene/main/viewport.h"
#include "scene/resources/video_stream.h"
#include "scene/scene_string_names.h"

void CutscenePlayer::_drop_request() {
	if (request.is_valid()) {
		request->disconnect(SceneStringName(finished), callable_mp(this, &CutscenePlayer::_request_done));
		request->disconnect(SNAME("failed"), callable_mp(this, &CutscenePlayer::_request_failed));
		if (request->is_running()) {
			request->cancel(); // Also frees a scene that is being built.
		}
	}
	// A scene built ahead but never played stays outside the tree.
	Node *root = scene_step.is_valid() ? scene_step->get_node() : nullptr;
	if (root != nullptr && root->get_parent() == nullptr && root->get_instance_id() != scene_root) {
		memdelete(root);
	}
	request.unref();
	scene_step.unref();
	prepared.unref();
	prepared_path = String();
	play_queued = false;
	skip_queued = false;
}

String CutscenePlayer::_get_load_path(const Ref<Cutscene> &p_cutscene) {
	switch (p_cutscene->get_source()) {
		case Cutscene::SOURCE_SCENE:
			return p_cutscene->get_scene_path();
		case Cutscene::SOURCE_VIDEO:
			return p_cutscene->get_video_path();
		default:
			return String();
	}
}

void CutscenePlayer::prepare() {
	ERR_FAIL_COND_MSG(cutscene.is_null(), "CutscenePlayer: no cutscene to prepare.");
	if (prepared == cutscene && prepared_path == _get_load_path(cutscene)) {
		return; // Prepared already (and its path was not edited since).
	}
	_drop_request();
	prepared = cutscene;
	prepared_path = _get_load_path(cutscene);
	const Cutscene::Source source = cutscene->get_source();
	if (source != Cutscene::SOURCE_SCENE && source != Cutscene::SOURCE_VIDEO) {
		return; // Nothing to load: the animation is in the current scene.
	}
	request.instantiate();
	if (source == Cutscene::SOURCE_SCENE) {
		// Built outside the tree; play() adds it to the scene parent.
		scene_step = request->add_scene(cutscene->get_scene_path());
	} else {
		request->add_resource(cutscene->get_video_path(), "VideoStream");
	}
	request->connect(SceneStringName(finished), callable_mp(this, &CutscenePlayer::_request_done));
	request->connect(SNAME("failed"), callable_mp(this, &CutscenePlayer::_request_failed));
	request->start();
}

void CutscenePlayer::_request_done() {
	const Ref<LoadRequest> keep = request; // _start() may drop the request while it emits.
	if (play_queued) {
		play_queued = false;
		_start();
	}
}

void CutscenePlayer::_request_failed(int p_error) {
	_request_done(); // _start() reports what could not be loaded.
}

void CutscenePlayer::play() {
	ERR_FAIL_COND_MSG(cutscene.is_null(), "CutscenePlayer: no cutscene to play.");
	ERR_FAIL_COND_MSG(cutscene->get_source() == Cutscene::SOURCE_NONE, "CutscenePlayer: the cutscene has no animation, scene or video.");
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	stop();
	prepare();
	if (request.is_valid() && request->is_running()) {
		// Waits for the load; the skip action already counts (a skip is remembered).
		play_queued = true;
		set_process_unhandled_input(prepared->is_skippable());
		return;
	}
	_start();
}

void CutscenePlayer::_fail(const String &p_message) {
	// Ends like a finished cutscene, so a flow graph that waits for it goes on.
	_release();
	_drop_request();
	ERR_PRINT(p_message);
	emit_signal(SceneStringName(finished));
}

void CutscenePlayer::_start() {
	active = prepared;
	const Cutscene::Source source = active->get_source();
	Node *clock_node = nullptr;
	if (source == Cutscene::SOURCE_VIDEO) {
		VideoStreamPlayer *video = Object::cast_to<VideoStreamPlayer>(get_node_or_null(video_player));
		const Ref<VideoStream> stream = ResourceLoader::load(active->get_video_path(), "VideoStream"); // From the cache after prepare().
		if (video == nullptr || stream.is_null()) {
			_fail(vformat("CutscenePlayer: can't play the cutscene \"%s\": %s.", active->get_path(), video == nullptr ? vformat("no VideoStreamPlayer at video_player \"%s\"", video_player) : vformat("the video \"%s\" does not load", active->get_video_path())));
			return;
		}
		video->set_stream(stream);
		video->set_audio_track(MAX(active->get_video_audio_track(), 0)); // Not the track of the previous cutscene.
		video->connect(SceneStringName(finished), callable_mp(this, &CutscenePlayer::_video_finished), CONNECT_ONE_SHOT);
		clock_node = video;
	} else {
		AnimationPlayer *player = nullptr;
		StringName autoplay_name;
		if (source == Cutscene::SOURCE_SCENE) {
			Node *root = scene_step.is_valid() ? scene_step->get_node() : nullptr;
			if (root == nullptr) {
				_fail(vformat("CutscenePlayer: can't play the cutscene \"%s\": the scene \"%s\" does not load.", active->get_path(), active->get_scene_path()));
				return;
			}
			Node *parent = scene_parent.is_empty() ? this : get_node_or_null(scene_parent);
			if (parent == nullptr) {
				_fail(vformat("CutscenePlayer: can't play the cutscene \"%s\": scene_parent \"%s\" not found.", active->get_path(), scene_parent));
				return;
			}
			player = Object::cast_to<AnimationPlayer>(root);
			if (player == nullptr) {
				const TypedArray<Node> players = root->find_children("*", "AnimationPlayer", true, false);
				player = players.is_empty() ? nullptr : Object::cast_to<AnimationPlayer>(players.front().get_validated_object());
			}
			// The scene is still outside the tree: its autoplay must not start before the subtitles follow it.
			autoplay_name = player != nullptr ? player->get_autoplay() : StringName();
			if (player != nullptr) {
				player->set_autoplay(StringName());
			}
			scene_root = root->get_instance_id();
			parent->add_child(root);
		} else {
			player = Object::cast_to<AnimationPlayer>(get_node_or_null(animation_player));
			autoplay_name = player != nullptr ? player->get_autoplay() : StringName();
		}
		const StringName anim_name = active->get_animation() == StringName() ? autoplay_name : active->get_animation();
		if (player == nullptr || !player->has_animation(anim_name)) {
			_fail(vformat("CutscenePlayer: can't play the cutscene \"%s\": no AnimationPlayer with the animation \"%s\".", active->get_path(), anim_name));
			return;
		}
		player->connect(SceneStringName(animation_finished), callable_mp(this, &CutscenePlayer::_animation_finished));
		clock_animation = anim_name;
		clock_node = player;
	}
	clock = clock_node->get_instance_id();

	// The subtitles follow the clock: audio keys of the animation, or the subtitle path of the video.
	SubtitlePlayer *subtitles = Object::cast_to<SubtitlePlayer>(get_node_or_null(subtitle_player));
	if (subtitles != nullptr) {
		subtitle_node = subtitles->get_instance_id();
		previous_sync = subtitles->get_sync_node();
		subtitles->set_sync_node(subtitles->get_path_to(clock_node));
	}
	playing = true;
	const bool skip_now = skip_queued;
	skip_queued = false;
	set_process_unhandled_input(active->is_skippable());
	// The clock runs before `started`, so a handler can already skip or stop it.
	const Ref<Cutscene> started = active;
	if (source == Cutscene::SOURCE_VIDEO) {
		Object::cast_to<VideoStreamPlayer>(clock_node)->play();
	} else {
		Object::cast_to<AnimationPlayer>(clock_node)->play(clock_animation);
	}
	emit_signal(SNAME("started"));
	if (skip_now && playing && active == started) {
		skip(); // Skipped while loading: the end state at once, in the same frame (nothing is drawn in between).
	}
}

void CutscenePlayer::_animation_finished(const StringName &p_name) {
	if (p_name == clock_animation) {
		_end(false);
	}
}

void CutscenePlayer::_video_finished() {
	_end(false);
}

void CutscenePlayer::_release() {
	Object *clock_object = ObjectDB::get_instance(clock);
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(clock_object);
	if (player != nullptr && player->is_connected(SceneStringName(animation_finished), callable_mp(this, &CutscenePlayer::_animation_finished))) {
		player->disconnect(SceneStringName(animation_finished), callable_mp(this, &CutscenePlayer::_animation_finished));
	}
	VideoStreamPlayer *video = Object::cast_to<VideoStreamPlayer>(clock_object);
	if (video != nullptr) {
		if (video->is_connected(SceneStringName(finished), callable_mp(this, &CutscenePlayer::_video_finished))) {
			video->disconnect(SceneStringName(finished), callable_mp(this, &CutscenePlayer::_video_finished));
		}
		video->set_stream(Ref<VideoStream>()); // Releases the decoder and the file (memory on Web and mobile).
	}
	SubtitlePlayer *subtitles = ObjectDB::get_instance<SubtitlePlayer>(subtitle_node);
	if (subtitles != nullptr) {
		subtitles->set_sync_node(previous_sync);
	}
	Node *root = ObjectDB::get_instance<Node>(scene_root);
	if (root != nullptr) {
		root->queue_free();
	}
	clock = ObjectID();
	clock_animation = StringName();
	scene_root = ObjectID();
	subtitle_node = ObjectID();
	previous_sync = NodePath();
	active.unref();
	playing = false;
	set_process_unhandled_input(false);
	_set_holding(false);
}

void CutscenePlayer::_end(bool p_skipped) {
	_release();
	_drop_request(); // The loaded scene or video is released with the request.
	if (p_skipped) {
		emit_signal(SNAME("skipped"));
	}
	emit_signal(SceneStringName(finished));
}

void CutscenePlayer::skip() {
	if (play_queued) {
		if (prepared.is_valid() && prepared->is_skippable()) {
			skip_queued = true; // Remembered: the cutscene jumps to its end once it is loaded.
		}
		return;
	}
	if (!playing || !active->is_skippable()) {
		return;
	}
	Object *clock_object = ObjectDB::get_instance(clock);
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(clock_object);
	if (player != nullptr) {
		player->disconnect(SceneStringName(animation_finished), callable_mp(this, &CutscenePlayer::_animation_finished));
		// An external seek with update: value tracks get their end values, each method track calls its last key
		// at or before the end once, keys in between are not called. stop() then stops the audio keys.
		// The last method keys run before `skipped`/`finished`, so a waiting flow graph sees their effect.
		const AnimationMixer::AnimationCallbackModeMethod method_mode = player->get_callback_mode_method();
		player->set_callback_mode_method(AnimationMixer::ANIMATION_CALLBACK_MODE_METHOD_IMMEDIATE);
		player->seek(player->get_current_animation_length(), true);
		player->set_callback_mode_method(method_mode);
		player->stop(true);
	}
	VideoStreamPlayer *video = Object::cast_to<VideoStreamPlayer>(clock_object);
	if (video != nullptr) {
		video->stop();
	}
	_end(true);
}

void CutscenePlayer::stop() {
	if (play_queued) {
		_drop_request();
		set_process_unhandled_input(false);
		_set_holding(false);
		return;
	}
	if (!playing) {
		return;
	}
	Object *clock_object = ObjectDB::get_instance(clock);
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(clock_object);
	if (player != nullptr) {
		player->stop(true);
	}
	VideoStreamPlayer *video = Object::cast_to<VideoStreamPlayer>(clock_object);
	if (video != nullptr) {
		video->stop();
	}
	_release();
	_drop_request();
}

void CutscenePlayer::_set_holding(bool p_holding) {
	if (holding == p_holding) {
		return;
	}
	holding = p_holding;
	hold_time = 0.0;
	set_process_internal(holding);
	emit_signal(SNAME("skip_progress"), 0.0);
}

void CutscenePlayer::unhandled_input(const Ref<InputEvent> &p_event) {
	if ((!playing && !play_queued) || skip_action == StringName() || !InputMap::get_singleton()->has_action(skip_action)) {
		return;
	}
	if (p_event->is_action_pressed(skip_action)) {
		get_viewport()->set_input_as_handled();
		if (_get_current()->get_skip_hold_time() <= 0.0) {
			skip();
		} else {
			_set_holding(true);
		}
	} else if (p_event->is_action_released(skip_action)) {
		_set_holding(false);
	}
}

void CutscenePlayer::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (!holding || (!playing && !play_queued)) {
				return;
			}
			hold_time += get_process_delta_time();
			const double ratio = MIN(hold_time / _get_current()->get_skip_hold_time(), 1.0);
			emit_signal(SNAME("skip_progress"), ratio);
			if (ratio >= 1.0) {
				skip();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			stop();
		} break;
	}
}

void CutscenePlayer::set_skip_action(const StringName &p_action) {
	skip_action = p_action;
	update_configuration_warnings();
}

PackedStringArray CutscenePlayer::get_configuration_warnings() const {
	PackedStringArray warnings = Node::get_configuration_warnings();
	if (skip_action == StringName() || !InputMap::get_singleton()->has_action(skip_action)) {
		warnings.push_back(RTR("skip_action is empty or not in the Input Map: only skip() skips the cutscene."));
	}
	return warnings;
}

void CutscenePlayer::set_cutscene(const Ref<Cutscene> &p_cutscene) {
	cutscene = p_cutscene;
}

void CutscenePlayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_cutscene", "cutscene"), &CutscenePlayer::set_cutscene);
	ClassDB::bind_method(D_METHOD("get_cutscene"), &CutscenePlayer::get_cutscene);
	ClassDB::bind_method(D_METHOD("set_animation_player", "path"), &CutscenePlayer::set_animation_player);
	ClassDB::bind_method(D_METHOD("get_animation_player"), &CutscenePlayer::get_animation_player);
	ClassDB::bind_method(D_METHOD("set_video_player", "path"), &CutscenePlayer::set_video_player);
	ClassDB::bind_method(D_METHOD("get_video_player"), &CutscenePlayer::get_video_player);
	ClassDB::bind_method(D_METHOD("set_subtitle_player", "path"), &CutscenePlayer::set_subtitle_player);
	ClassDB::bind_method(D_METHOD("get_subtitle_player"), &CutscenePlayer::get_subtitle_player);
	ClassDB::bind_method(D_METHOD("set_scene_parent", "path"), &CutscenePlayer::set_scene_parent);
	ClassDB::bind_method(D_METHOD("get_scene_parent"), &CutscenePlayer::get_scene_parent);
	ClassDB::bind_method(D_METHOD("set_skip_action", "action"), &CutscenePlayer::set_skip_action);
	ClassDB::bind_method(D_METHOD("get_skip_action"), &CutscenePlayer::get_skip_action);

	ClassDB::bind_method(D_METHOD("prepare"), &CutscenePlayer::prepare);
	ClassDB::bind_method(D_METHOD("play"), &CutscenePlayer::play);
	ClassDB::bind_method(D_METHOD("skip"), &CutscenePlayer::skip);
	ClassDB::bind_method(D_METHOD("stop"), &CutscenePlayer::stop);
	ClassDB::bind_method(D_METHOD("is_playing"), &CutscenePlayer::is_playing);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "cutscene", PROPERTY_HINT_RESOURCE_TYPE, "Cutscene"), "set_cutscene", "get_cutscene");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "animation_player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AnimationPlayer"), "set_animation_player", "get_animation_player");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "video_player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "VideoStreamPlayer"), "set_video_player", "get_video_player");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "subtitle_player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "SubtitlePlayer"), "set_subtitle_player", "get_subtitle_player");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "scene_parent"), "set_scene_parent", "get_scene_parent");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "skip_action", PROPERTY_HINT_INPUT_NAME, "show_builtin,loose_mode"), "set_skip_action", "get_skip_action");

	ADD_SIGNAL(MethodInfo("started"));
	ADD_SIGNAL(MethodInfo("skip_progress", PropertyInfo(Variant::FLOAT, "ratio")));
	ADD_SIGNAL(MethodInfo("skipped"));
	ADD_SIGNAL(MethodInfo("finished"));
}

CutscenePlayer::~CutscenePlayer() {
	_drop_request();
}
