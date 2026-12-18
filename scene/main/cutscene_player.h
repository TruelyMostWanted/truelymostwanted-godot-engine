/**************************************************************************/
/*  cutscene_player.h                                                     */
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

#include "scene/main/load_request.h"
#include "scene/main/node.h"
#include "scene/resources/cutscene.h"

class InputEvent;

// Plays a Cutscene: prepares (loads) it, plays it on the AnimationPlayer of the current scene, of an instanced
// scene or on a VideoStreamPlayer, skips it and points the SubtitlePlayer at the clock. Thin like SubtitlePlayer:
// the clock and state belong to the player that is driven. Set up once per game in the cutscene layer.
// Processes only while the skip action is held.
class CutscenePlayer : public Node {
	GDCLASS(CutscenePlayer, Node);

	Ref<Cutscene> cutscene;
	NodePath animation_player;
	NodePath video_player;
	NodePath subtitle_player;
	NodePath scene_parent;
	StringName skip_action = StringName("ui_cancel");

	// prepare(): the load of a scene or video, for `prepared`.
	Ref<LoadRequest> request;
	Ref<LoadRequest> scene_step;
	Ref<Cutscene> prepared;
	String prepared_path; // The scene or video path of `prepared` when it was prepared.
	bool play_queued = false; // play() waits for the request.
	bool skip_queued = false; // Skipped while loading: jumps to the end once loaded.

	// While playing.
	Ref<Cutscene> active;
	bool playing = false;
	ObjectID clock; // The AnimationPlayer or VideoStreamPlayer.
	StringName clock_animation;
	ObjectID scene_root; // The instanced scene of SOURCE_SCENE.
	ObjectID subtitle_node;
	NodePath previous_sync;

	bool holding = false;
	double hold_time = 0.0;

	void _drop_request();
	void _request_done();
	void _request_failed(int p_error);
	void _start();
	void _fail(const String &p_message);
	void _animation_finished(const StringName &p_name);
	void _video_finished();
	void _release(); // Disconnects the clock, restores the subtitle player, frees the scene.
	void _end(bool p_skipped);
	void _set_holding(bool p_holding);
	Ref<Cutscene> _get_current() const { return playing ? active : prepared; }
	static String _get_load_path(const Ref<Cutscene> &p_cutscene);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void unhandled_input(const Ref<InputEvent> &p_event) override;

public:
	void set_cutscene(const Ref<Cutscene> &p_cutscene);
	Ref<Cutscene> get_cutscene() const { return cutscene; }
	void set_animation_player(const NodePath &p_path) { animation_player = p_path; }
	NodePath get_animation_player() const { return animation_player; }
	void set_video_player(const NodePath &p_path) { video_player = p_path; }
	NodePath get_video_player() const { return video_player; }
	void set_subtitle_player(const NodePath &p_path) { subtitle_player = p_path; }
	NodePath get_subtitle_player() const { return subtitle_player; }
	void set_scene_parent(const NodePath &p_path) { scene_parent = p_path; }
	NodePath get_scene_parent() const { return scene_parent; }
	void set_skip_action(const StringName &p_action);
	StringName get_skip_action() const { return skip_action; }
	virtual PackedStringArray get_configuration_warnings() const override;

	void prepare();
	void play();
	void skip();
	void stop();
	bool is_playing() const { return playing || play_queued; }

	~CutscenePlayer();
};
