/**************************************************************************/
/*  transition_screen.h                                                   */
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

#include "core/io/preloads.h"
#include "core/variant/binder_common.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/load_request.h"
#include "scene/resources/packed_scene.h"

class SceneTree;
class Texture2D;

// Scene transitions (#399). A transition screen is the root of a scene that covers the screen while the next
// scene loads: it fades in over the current scene, loads `next_scene` (and `preload_assets`) with its own `LoadRequest`,
// waits for loading and `min_duration`, changes the scene while it is fully visible, fades out over the new scene
// and frees itself. One transition runs at a time; it lives under the tree root. Main thread only.
class TransitionScreen : public CanvasLayer {
	GDCLASS(TransitionScreen, CanvasLayer);

public:
	enum State {
		STATE_IDLE,
		STATE_FADING_IN,
		STATE_LOADING,
		STATE_LOADED,
		STATE_FADING_OUT,
		STATE_COMPLETED,
	};

	enum Template {
		TEMPLATE_SPLASH,
		TEMPLATE_LOADING,
		TEMPLATE_MAX,
	};

private:
	String next_scene;
	double min_duration = 0.0;
	double fade_in_duration = 0.3;
	double fade_out_duration = 0.3;
	bool skippable = false;
	bool auto_finish = true;
	bool free_current_scene_before_loading = false;
	Ref<Preloads> preload_assets;
	NodePath animation_player;
	StringName intro_animation;
	StringName outro_animation;

	State state = STATE_IDLE;
	String loading_path; // Resolved `next_scene`; empty when no scene change happens.
	Ref<LoadRequest> load_request; // Live from the start: a script on the screen can add custom steps in `_ready()`.
	Ref<LoadRequest> scene_step; // The `scene` step until the scene changes.
	bool animation_done = false; // The animation player reported the end of the animation of the current phase.
	double animation_length = -1.0; // Seconds of the animation that drives the current fade; negative: built-in fade.
	bool intro_animated = false;
	bool outro_started = false;
	bool request_pending = false; // Loading starts on the frame after the screen became fully visible.
	Error load_error = OK;
	bool finish_requested = false;
	bool keep_scene = false; // Started without a path (`Tween::tween_transition_screen()`): nothing is loaded or left.
	Callable covered_callback; // Called once while nothing of the scene can be seen. Held here, so no tween is needed.
	Ref<RefCounted> covered_callback_ref; // Makes sure that a RefCounted object of the callback is not freed too early.
	double phase_time = 0.0; // Time in the current fade, or time fully visible.
	float fade = 0.0f;

	void _start();
	void _process_transition(double p_delta);
	void _set_fade(float p_fade);
	double _play_animation(const StringName &p_animation);
	void _animation_finished(const StringName &p_animation);
	double _get_phase_ratio(double p_duration) const;
	void _request_loading();
	void _load_request_changed();
	void _check_loading();
	void _free_unused_scene();
	void _fail_loading(Error p_error);
	void _change_scene();
	bool _call_covered_callback();

	static inline ObjectID running_screen; // The transition in progress (one at a time).
	// Godot's embedded boot logo (PNG data owned by `main/`), handed over by `Main` at startup.
	static inline const uint8_t *default_boot_logo_png = nullptr;
	static inline int default_boot_logo_png_size = 0;
	static Ref<Texture2D> _get_splash_logo_texture();
	static TransitionScreen *_get_running_screen();
	friend class LoadRequestObserver; // Shows the request of the running screen.

protected:
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;
	static void _bind_methods();
	virtual void input(const Ref<InputEvent> &p_event) override;

	// The scene to change to; `SplashScreen` falls back to the project main scene.
	virtual String _get_next_scene_path() const;

	GDVIRTUAL1(_update_fade, float)

public:
	void set_next_scene(const String &p_path);
	String get_next_scene() const;
	void set_min_duration(double p_seconds);
	double get_min_duration() const;
	void set_fade_in_duration(double p_seconds);
	double get_fade_in_duration() const;
	void set_fade_out_duration(double p_seconds);
	double get_fade_out_duration() const;
	void set_skippable(bool p_skippable);
	bool is_skippable() const;
	void set_auto_finish(bool p_auto_finish);
	bool is_auto_finish() const;
	void set_free_current_scene_before_loading(bool p_free);
	bool is_free_current_scene_before_loading() const;
	void set_preload_assets(const Ref<Preloads> &p_assets);
	Ref<Preloads> get_preload_assets() const;
	void set_animation_player(const NodePath &p_path);
	NodePath get_animation_player() const;
	void set_intro_animation(const StringName &p_animation);
	StringName get_intro_animation() const;
	void set_outro_animation(const StringName &p_animation);
	StringName get_outro_animation() const;

	void finish();
	State get_state() const;
	Ref<LoadRequest> get_load_progress() const;
	float get_fade() const;
	Error get_load_error() const;

	// A ready-made splash or loading screen scene (#440), built from the project settings (logo, background color).
	static Ref<PackedScene> create_template(Template p_template);
	// Called by `Main` after the scene types are registered, so `scene/` never includes `main/splash.gen.h`.
	static void set_default_boot_logo_png(const uint8_t *p_png, int p_size);

	// Starts a transition and returns its screen, or null and the reason in `r_error`. An empty path keeps the scene.
	// `p_tween_step`: started by `TransitionScreenTweener`, the messages say that the step is skipped.
	static TransitionScreen *start_transition(SceneTree *p_tree, const String &p_path, const Ref<PackedScene> &p_transition_scene, const Callable &p_covered_callback, bool p_tween_step, Error &r_error);
	// Backs `SceneTree::change_scene_with_transition()`.
	static Error change_scene_with_transition(SceneTree *p_tree, const String &p_path, const Ref<PackedScene> &p_transition_scene);

	TransitionScreen();
};

// A transition screen that rotates tips in a node with a `text` property (`Label`, `RichTextLabel`, `Button`). Its
// bars and counts are `LoadRequestObserver` nodes (#491).
class LoadingScreen : public TransitionScreen {
	GDCLASS(LoadingScreen, TransitionScreen);

	NodePath tip_label;
	PackedStringArray tips;
	double tip_interval = 5.0;

	int tip_index = -1;
	double tip_time = 0.0;

	void _show_tip(int p_index);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_tip_label(const NodePath &p_path);
	NodePath get_tip_label() const;
	void set_tips(const PackedStringArray &p_tips);
	PackedStringArray get_tips() const;
	void set_tip_interval(double p_seconds);
	double get_tip_interval() const;

	String get_current_tip() const;
};

// The root of the boot splash scene (`application/boot_splash/scene`). An empty `next_scene` is the project main
// scene. Skippable and fully visible for at least two seconds by default.
class SplashScreen : public TransitionScreen {
	GDCLASS(SplashScreen, TransitionScreen);

protected:
	static void _bind_methods() {}
	virtual String _get_next_scene_path() const override;

public:
	SplashScreen();
};

VARIANT_ENUM_CAST(TransitionScreen::State);
VARIANT_ENUM_CAST(TransitionScreen::Template);
