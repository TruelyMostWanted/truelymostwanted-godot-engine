/**************************************************************************/
/*  transition_screen.cpp                                                 */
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

#include "transition_screen.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/animation/animation_player.h"
#include "scene/gui/color_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/animation.h"
#include "servers/rendering/rendering_server.h"

// TransitionScreen

void TransitionScreen::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (Engine::get_singleton()->is_editor_hint()) {
				return; // Shown fully visible and idle, so it can be designed like any scene.
			}
			_set_fade(0.0f);
			set_process_internal(true);
			set_process_input(true);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			_process_transition(get_process_delta_time());
		} break;
		case NOTIFICATION_PREDELETE: {
			if (load_request->get_state() != LoadRequest::STATE_IDLE) {
				load_request->cancel(); // Files that already load finish in the background.
			}
			_free_unused_scene();
			if (running_screen == get_instance_id()) {
				running_screen = ObjectID();
			}
		} break;
	}
}

void TransitionScreen::input(const Ref<InputEvent> &p_event) {
	if (state == STATE_IDLE || state >= STATE_FADING_OUT || p_event.is_null()) {
		return;
	}
	// The covered scene gets no input while the screen hides it.
	Node::get_viewport()->set_input_as_handled();
	if (!skippable || finish_requested || !p_event->is_pressed() || p_event->is_echo()) {
		return;
	}
	const Ref<InputEventMouseButton> mouse_button = p_event;
	if (mouse_button.is_valid() && mouse_button->get_button_index() >= MouseButton::WHEEL_UP && mouse_button->get_button_index() <= MouseButton::WHEEL_RIGHT) {
		return; // Scrolling is not a skip.
	}
	emit_signal(SNAME("skipped"));
	finish();
}

TransitionScreen *TransitionScreen::_get_running_screen() {
	TransitionScreen *screen = Object::cast_to<TransitionScreen>(ObjectDB::get_instance(running_screen));
	return screen && screen->state < STATE_COMPLETED ? screen : nullptr;
}

String TransitionScreen::_get_next_scene_path() const {
	return next_scene.is_empty() ? String() : ResourceUID::ensure_path(next_scene);
}

void TransitionScreen::_start() {
	const TransitionScreen *running = _get_running_screen();
	if (running && running != this) {
		ERR_PRINT("TransitionScreen: Another scene transition is running; this one is ignored.");
		set_process_internal(false);
		queue_free();
		return;
	}
	running_screen = get_instance_id();
	Node *current = get_tree()->get_current_scene();
	if (current && current != this && current->is_ancestor_of(this)) {
		// Inside the current scene it would be removed with it: run from the root (starts on the next frame).
		call_deferred(SNAME("reparent"), Variant(get_tree()->get_root().ptr()), false);
		return;
	}
	state = STATE_FADING_IN;
	phase_time = 0.0;
	loading_path = keep_scene ? String() : _get_next_scene_path();
	if (!loading_path.is_empty() && loading_path == get_scene_file_path()) {
		loading_path = String(); // Never load the screen's own scene again (a splash set as main scene).
	}
	if (loading_path.is_empty() && current == this && !Object::cast_to<SplashScreen>(this)) {
		WARN_PRINT("TransitionScreen: The current scene is a transition screen without a next scene; no scene follows it.");
	}
	animation_length = _play_animation(intro_animation);
	emit_signal(SNAME("started"));
#ifdef THREADS_ENABLED
	if (!free_current_scene_before_loading) {
		_request_loading(); // Loads on worker threads while the screen fades in.
		return;
	}
#endif
	// Without threads the files load on the main thread, one per frame: loading waits for the opaque screen.
	request_pending = true;
}

void TransitionScreen::_process_transition(double p_delta) {
	if (state == STATE_IDLE) {
		_start();
		p_delta = 0.0;
	}

	if (state == STATE_FADING_IN) {
		phase_time += p_delta;
		const double duration = animation_length >= 0.0 ? animation_length : fade_in_duration;
		_set_fade(float(_get_phase_ratio(duration)));
		if (fade < 1.0f) {
			return;
		}
		intro_animated = animation_length >= 0.0;
		animation_length = -1.0;
		state = STATE_LOADING;
		phase_time = 0.0;
		p_delta = 0.0;
		if (free_current_scene_before_loading && !keep_scene) {
			Node *current = get_tree()->get_current_scene();
			if (current && current != this) {
				// Removing clears `SceneTree.current_scene`; the node is freed at the end of the frame.
				current->get_parent()->remove_child(current);
				current->queue_free();
			}
		}
		if (keep_scene && covered_callback.is_null() && preload_assets.is_null() && load_request->get_steps().is_empty()) {
			WARN_PRINT("Nothing happens behind the transition screen. Pass the path of a scene, or set a covered callback.");
		}
		// Without a next scene there is nothing to wait for. With one, the callback runs right before the change.
		const bool callback_called = loading_path.is_empty() && _call_covered_callback();
		if (request_pending) {
			return; // This fully visible frame is drawn before loading starts.
		}
		_check_loading(); // Loading may have ended during the fade-in; later changes arrive with `changed`.
		if (callback_called) {
			return; // The frame of the callback is drawn covered, so a jump of the camera is never visible.
		}
	}

	if (state == STATE_LOADING || state == STATE_LOADED) {
		phase_time += p_delta;
		if (state == STATE_LOADING) {
			if (request_pending) {
				request_pending = false;
				_request_loading();
				_check_loading();
			}
		}
		if (state == STATE_LOADING) {
			return;
		}
		if (state == STATE_LOADED) {
			if (!finish_requested && !(auto_finish && phase_time >= min_duration)) {
				return;
			}
			const bool callback_called = _call_covered_callback();
			_change_scene();
			state = STATE_FADING_OUT;
			if (callback_called) {
				phase_time = 0.0;
				return; // The picture comes back in the next frame.
			}
		}
		phase_time = 0.0; // Fading out: after the change, or after a failed load.
		p_delta = 0.0;
	}

	if (state == STATE_FADING_OUT) {
		if (!outro_started) {
			outro_started = true;
			animation_length = _play_animation(outro_animation);
			if (animation_length < 0.0 && intro_animated) {
				_set_fade(1.0f); // The intro left the canvas untouched: the built-in fade starts opaque.
			}
		}
		phase_time += p_delta;
		const double duration = animation_length >= 0.0 ? animation_length : fade_out_duration;
		_set_fade(float(1.0 - _get_phase_ratio(duration)));
		if (fade > 0.0f) {
			return;
		}
		state = STATE_COMPLETED;
		set_process_internal(false);
		set_process_input(false);
		emit_signal(SNAME("finished"));
		queue_free();
	}
}

void TransitionScreen::_set_fade(float p_fade) {
	fade = p_fade;
	if (animation_length >= 0.0) {
		return; // The animation drives the visuals; the canvas stays opaque.
	}
	if (!GDVIRTUAL_CALL(_update_fade, fade)) {
		// The layer's own canvas: every child fades together, their own `modulate` stays untouched.
		RenderingServer::get_singleton()->canvas_set_modulate(get_canvas(), Color(1, 1, 1, fade));
	}
}

double TransitionScreen::_play_animation(const StringName &p_animation) {
	if (p_animation == StringName()) {
		return -1.0;
	}
	AnimationPlayer *player = Object::cast_to<AnimationPlayer>(get_node_or_null(animation_player));
	if (!player || !player->has_animation(p_animation)) {
		WARN_PRINT(vformat("TransitionScreen: The animation '%s' is not found in the animation player; the built-in fade runs instead.", String(p_animation)));
		return -1.0;
	}
	// An animation that cannot report its end in time runs as the built-in fade instead of stalling the phase.
	const Ref<Animation> animation = player->get_animation(p_animation);
	if (animation->get_length() <= 0.001 || animation->get_loop_mode() != Animation::LOOP_NONE || Math::abs(double(player->get_speed_scale())) <= CMP_EPSILON ||
			!player->can_process() || player->get_callback_mode_process() == AnimationMixer::ANIMATION_CALLBACK_MODE_PROCESS_MANUAL) {
		WARN_PRINT(vformat("TransitionScreen: The animation '%s' has no length, loops, or its player does not run (paused, disabled, manual or speed 0); the built-in fade runs instead.", String(p_animation)));
		return -1.0;
	}
	// The animation covers the screen itself: no canvas fade.
	RenderingServer::get_singleton()->canvas_set_modulate(get_canvas(), Color(1, 1, 1, 1));
	animation_done = false;
	const Callable on_finished = callable_mp(this, &TransitionScreen::_animation_finished);
	if (!player->is_connected(SNAME("animation_finished"), on_finished)) {
		player->connect(SNAME("animation_finished"), on_finished);
	}
	player->play(p_animation);
	player->advance(0.0); // The first frame is applied before the screen is drawn.
	return animation->get_length() / Math::abs(double(player->get_speed_scale()));
}

void TransitionScreen::_animation_finished(const StringName &p_animation) {
	animation_done = true;
}

// How far the phase is (0 to 1). An animated phase ends when the animation player reports the end of the animation
// (its computed length is only the pace). Players that cannot report it are refused in `_play_animation()`; a player
// that stops reporting anyway ends the phase one second late, only as a safety.
double TransitionScreen::_get_phase_ratio(double p_duration) const {
	const double ratio = p_duration > 0.0 ? MIN(phase_time / p_duration, 1.0) : 1.0;
	if (animation_length >= 0.0 && ratio >= 1.0 && !animation_done && phase_time < p_duration + 1.0) {
		return 0.999;
	}
	return ratio;
}

void TransitionScreen::_request_loading() {
	if (!loading_path.is_empty()) {
		scene_step = load_request->add_scene(loading_path, nullptr, SNAME("scene")); // Built without a parent.
	}
	if (preload_assets.is_valid()) {
		load_request->add_preloads(preload_assets, SNAME("assets"));
	}
	if (load_request->get_state() == LoadRequest::STATE_IDLE && !load_request->get_steps().is_empty()) {
		load_request->start(); // Also starts the custom steps a script added; a request a script canceled stays canceled.
	}
}

void TransitionScreen::_load_request_changed() {
	if (state == STATE_LOADING && !request_pending) {
		_check_loading();
	}
}

// Runs when the request changes (and once when the screen becomes fully visible), not every frame. Only the scene
// decides whether the transition fails. A failed file of the assets or a failed custom step is reported by its own
// step; the scene changes when no step runs any more.
void TransitionScreen::_check_loading() {
	const LoadRequest::State request_state = load_request->get_state();
	if (scene_step.is_valid()) {
		const LoadRequest::State scene_state = scene_step->get_state();
		if (scene_state == LoadRequest::STATE_FAILED || scene_state == LoadRequest::STATE_CANCELED || (scene_state == LoadRequest::STATE_IDLE && request_state != LoadRequest::STATE_RUNNING)) {
			Error err = scene_step->get_error();
			if (err == OK) {
				const bool canceled = scene_state == LoadRequest::STATE_CANCELED || request_state == LoadRequest::STATE_CANCELED;
				err = pick_specific_error(canceled ? ERR_CANCELED : ERR_NOT_STARTED, ERR_SKIP);
			}
			_fail_loading(err);
			return;
		}
	}
	if (request_state == LoadRequest::STATE_RUNNING) {
		return;
	}
	// A failed group reports its first error at once; the other steps may still run.
	const TypedArray<LoadRequest> steps = load_request->get_steps();
	for (const Variant &step : steps) {
		if (Ref<LoadRequest>(step)->is_running()) {
			return;
		}
	}
	state = STATE_LOADED;
	emit_signal(SNAME("loaded"));
}

// Frees a built scene that never became the current scene (no parent), then drops the step.
void TransitionScreen::_free_unused_scene() {
	Node *unused_scene = scene_step.is_valid() ? scene_step->get_node() : nullptr;
	if (unused_scene && !unused_scene->get_parent()) {
		memdelete(unused_scene);
	}
	scene_step.unref();
}

void TransitionScreen::_fail_loading(Error p_error) {
	ERR_PRINT(vformat("TransitionScreen: Can't load the next scene '%s' (error %d). The scene does not change.", loading_path, int(p_error)));
	load_error = p_error;
	loading_path = String();
	_free_unused_scene(); // The step may have been canceled after it built the scene.
	state = STATE_FADING_OUT;
	phase_time = 0.0; // Also when the request reports the failure between two frames.
	emit_signal(SNAME("load_failed"), int(p_error));
}

void TransitionScreen::_change_scene() {
	Node *scene = scene_step.is_valid() ? scene_step->get_node() : nullptr;
	if (!scene) {
		return;
	}
	SceneTree *tree = get_tree();
	if (tree->get_current_scene() == this) {
		// Opened as the current scene (boot splash, `change_scene_to_file()`): stay in the tree for the fade-out.
		tree->set_current_scene(nullptr);
	}
	const Error err = tree->change_scene_to_node(scene);
	if (err == OK) {
		scene_step.unref(); // The tree owns the scene now.
	} else {
		_free_unused_scene(); // Only a scene without a parent is still ours.
		load_error = err;
		emit_signal(SNAME("load_failed"), int(err));
	}
}

// Returns true when a callback was set, also when it could not be called.
bool TransitionScreen::_call_covered_callback() {
	if (covered_callback.is_null()) {
		return false;
	}
	const Callable callback = covered_callback;
	const Ref<RefCounted> callback_ref = covered_callback_ref;
	covered_callback = Callable(); // Only once.
	covered_callback_ref.unref();
	if (!callback.is_valid() && !callback.get_object()) { // A static function has no object, but is valid.
		ERR_PRINT("The object of the covered callback no longer exists. The callback is skipped.");
		return true;
	}
	Variant result;
	Callable::CallError ce;
	callback.callp(nullptr, 0, result, ce);
	if (ce.error != Callable::CallError::CALL_OK) {
		ERR_PRINT(vformat("Error calling the covered callback: %s.", Variant::get_callable_error_text(callback, nullptr, 0, ce)));
	}
	return true;
}

TransitionScreen *TransitionScreen::start_transition(SceneTree *p_tree, const String &p_path, const Ref<PackedScene> &p_transition_scene, const Callable &p_covered_callback, bool p_tween_step, Error &r_error) {
	const String consequence = p_tween_step ? " This step is skipped." : "";
	r_error = ERR_UNCONFIGURED;
	ERR_FAIL_NULL_V(p_tree, nullptr);
	r_error = ERR_BUSY;
	ERR_FAIL_COND_V_MSG(_get_running_screen(), nullptr, "A scene transition is already running." + consequence);
	r_error = ERR_CANT_OPEN;
	ERR_FAIL_COND_V_MSG(!p_path.is_empty() && !ResourceLoader::exists(ResourceUID::ensure_path(p_path)), nullptr, vformat(p_tween_step ? "The next scene \"%s\" does not exist." : "The next scene '%s' does not exist.", p_path) + consequence);

	TransitionScreen *screen = nullptr;
	if (p_transition_scene.is_valid()) {
		Node *node = p_transition_scene->instantiate();
		r_error = ERR_CANT_CREATE;
		ERR_FAIL_NULL_V_MSG(node, nullptr, "The transition scene can't be instantiated." + consequence);
		screen = Object::cast_to<TransitionScreen>(node);
		if (!screen) {
			memdelete(node);
			r_error = ERR_INVALID_PARAMETER;
			ERR_FAIL_V_MSG(nullptr, "The root node of the transition scene must be a TransitionScreen, LoadingScreen or SplashScreen." + consequence);
		}
	} else {
		// Built-in black fade.
		screen = memnew(TransitionScreen);
		ColorRect *background = memnew(ColorRect);
		background->set_color(Color(0, 0, 0));
		background->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		screen->add_child(background);
	}
	screen->set_next_scene(p_path);
	screen->keep_scene = p_path.is_empty();
	screen->covered_callback = p_covered_callback;
	screen->covered_callback_ref = Ref<RefCounted>(Object::cast_to<RefCounted>(p_covered_callback.get_object()));
	running_screen = screen->get_instance_id(); // Busy from now on, also before the screen enters the tree.
	// Deferred: also works when called from `_ready()` while the root is busy adding children.
	p_tree->get_root()->call_deferred(SNAME("add_child"), screen);
	r_error = OK;
	return screen;
}

Error TransitionScreen::change_scene_with_transition(SceneTree *p_tree, const String &p_path, const Ref<PackedScene> &p_transition_scene) {
	ERR_FAIL_NULL_V(p_tree, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V_MSG(p_path.is_empty(), ERR_INVALID_PARAMETER, "The path of the next scene is empty.");
	Error err = OK;
	start_transition(p_tree, p_path, p_transition_scene, Callable(), false, err);
	return err;
}

void TransitionScreen::set_next_scene(const String &p_path) {
	next_scene = p_path;
}

String TransitionScreen::get_next_scene() const {
	return next_scene;
}

void TransitionScreen::set_min_duration(double p_seconds) {
	min_duration = MAX(p_seconds, 0.0);
}

double TransitionScreen::get_min_duration() const {
	return min_duration;
}

void TransitionScreen::set_fade_in_duration(double p_seconds) {
	fade_in_duration = MAX(p_seconds, 0.0);
}

double TransitionScreen::get_fade_in_duration() const {
	return fade_in_duration;
}

void TransitionScreen::set_fade_out_duration(double p_seconds) {
	fade_out_duration = MAX(p_seconds, 0.0);
}

double TransitionScreen::get_fade_out_duration() const {
	return fade_out_duration;
}

void TransitionScreen::set_skippable(bool p_skippable) {
	skippable = p_skippable;
}

bool TransitionScreen::is_skippable() const {
	return skippable;
}

void TransitionScreen::set_auto_finish(bool p_auto_finish) {
	auto_finish = p_auto_finish;
}

bool TransitionScreen::is_auto_finish() const {
	return auto_finish;
}

void TransitionScreen::set_free_current_scene_before_loading(bool p_free) {
	free_current_scene_before_loading = p_free;
}

bool TransitionScreen::is_free_current_scene_before_loading() const {
	return free_current_scene_before_loading;
}

void TransitionScreen::set_preload_assets(const Ref<Preloads> &p_assets) {
	preload_assets = p_assets;
}

Ref<Preloads> TransitionScreen::get_preload_assets() const {
	return preload_assets;
}

void TransitionScreen::set_animation_player(const NodePath &p_path) {
	animation_player = p_path;
	notify_property_list_changed(); // The animation names offered in the inspector depend on it.
}

NodePath TransitionScreen::get_animation_player() const {
	return animation_player;
}

void TransitionScreen::set_intro_animation(const StringName &p_animation) {
	intro_animation = p_animation;
}

StringName TransitionScreen::get_intro_animation() const {
	return intro_animation;
}

void TransitionScreen::set_outro_animation(const StringName &p_animation) {
	outro_animation = p_animation;
}

StringName TransitionScreen::get_outro_animation() const {
	return outro_animation;
}

void TransitionScreen::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name != "intro_animation" && p_property.name != "outro_animation") {
		return;
	}
	// Offer the animations of the player as suggestions.
	const AnimationPlayer *player = Object::cast_to<AnimationPlayer>(get_node_or_null(animation_player));
	if (!player) {
		return;
	}
	LocalVector<StringName> names;
	player->get_animation_list(&names);
	String hint;
	for (const StringName &animation_name : names) {
		hint += (hint.is_empty() ? "" : ",") + String(animation_name);
	}
	p_property.hint = PROPERTY_HINT_ENUM_SUGGESTION;
	p_property.hint_string = hint;
}

void TransitionScreen::finish() {
	finish_requested = true;
}

TransitionScreen::State TransitionScreen::get_state() const {
	return state;
}

Ref<LoadRequest> TransitionScreen::get_load_progress() const {
	return load_request;
}

float TransitionScreen::get_fade() const {
	return fade;
}

Error TransitionScreen::get_load_error() const {
	return load_error;
}

void TransitionScreen::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_next_scene", "path"), &TransitionScreen::set_next_scene);
	ClassDB::bind_method(D_METHOD("get_next_scene"), &TransitionScreen::get_next_scene);
	ClassDB::bind_method(D_METHOD("set_min_duration", "seconds"), &TransitionScreen::set_min_duration);
	ClassDB::bind_method(D_METHOD("get_min_duration"), &TransitionScreen::get_min_duration);
	ClassDB::bind_method(D_METHOD("set_fade_in_duration", "seconds"), &TransitionScreen::set_fade_in_duration);
	ClassDB::bind_method(D_METHOD("get_fade_in_duration"), &TransitionScreen::get_fade_in_duration);
	ClassDB::bind_method(D_METHOD("set_fade_out_duration", "seconds"), &TransitionScreen::set_fade_out_duration);
	ClassDB::bind_method(D_METHOD("get_fade_out_duration"), &TransitionScreen::get_fade_out_duration);
	ClassDB::bind_method(D_METHOD("set_skippable", "skippable"), &TransitionScreen::set_skippable);
	ClassDB::bind_method(D_METHOD("is_skippable"), &TransitionScreen::is_skippable);
	ClassDB::bind_method(D_METHOD("set_auto_finish", "auto_finish"), &TransitionScreen::set_auto_finish);
	ClassDB::bind_method(D_METHOD("is_auto_finish"), &TransitionScreen::is_auto_finish);
	ClassDB::bind_method(D_METHOD("set_free_current_scene_before_loading", "enabled"), &TransitionScreen::set_free_current_scene_before_loading);
	ClassDB::bind_method(D_METHOD("is_free_current_scene_before_loading"), &TransitionScreen::is_free_current_scene_before_loading);
	ClassDB::bind_method(D_METHOD("set_preload_assets", "assets"), &TransitionScreen::set_preload_assets);
	ClassDB::bind_method(D_METHOD("get_preload_assets"), &TransitionScreen::get_preload_assets);
	ClassDB::bind_method(D_METHOD("set_animation_player", "path"), &TransitionScreen::set_animation_player);
	ClassDB::bind_method(D_METHOD("get_animation_player"), &TransitionScreen::get_animation_player);
	ClassDB::bind_method(D_METHOD("set_intro_animation", "animation"), &TransitionScreen::set_intro_animation);
	ClassDB::bind_method(D_METHOD("get_intro_animation"), &TransitionScreen::get_intro_animation);
	ClassDB::bind_method(D_METHOD("set_outro_animation", "animation"), &TransitionScreen::set_outro_animation);
	ClassDB::bind_method(D_METHOD("get_outro_animation"), &TransitionScreen::get_outro_animation);

	ClassDB::bind_method(D_METHOD("finish"), &TransitionScreen::finish);
	ClassDB::bind_method(D_METHOD("get_state"), &TransitionScreen::get_state);
	ClassDB::bind_method(D_METHOD("get_load_progress"), &TransitionScreen::get_load_progress);
	ClassDB::bind_method(D_METHOD("get_fade"), &TransitionScreen::get_fade);
	ClassDB::bind_method(D_METHOD("get_load_error"), &TransitionScreen::get_load_error);
	ClassDB::bind_static_method("TransitionScreen", D_METHOD("create_template", "template"), &TransitionScreen::create_template);

	GDVIRTUAL_BIND(_update_fade, "fade");

	ADD_GROUP("Transition", "");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "next_scene", PROPERTY_HINT_FILE, "*.tscn,*.scn,*.res"), "set_next_scene", "get_next_scene");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_duration", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:s"), "set_min_duration", "get_min_duration");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_in_duration", PROPERTY_HINT_RANGE, "0,5,0.01,or_greater,suffix:s"), "set_fade_in_duration", "get_fade_in_duration");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fade_out_duration", PROPERTY_HINT_RANGE, "0,5,0.01,or_greater,suffix:s"), "set_fade_out_duration", "get_fade_out_duration");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "skippable"), "set_skippable", "is_skippable");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_finish"), "set_auto_finish", "is_auto_finish");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "free_current_scene_before_loading"), "set_free_current_scene_before_loading", "is_free_current_scene_before_loading");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "preload_assets", PROPERTY_HINT_RESOURCE_TYPE, "Preloads"), "set_preload_assets", "get_preload_assets");

	ADD_GROUP("Animation", "");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "animation_player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AnimationPlayer"), "set_animation_player", "get_animation_player");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "intro_animation"), "set_intro_animation", "get_intro_animation");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "outro_animation"), "set_outro_animation", "get_outro_animation");

	ADD_SIGNAL(MethodInfo("started"));
	ADD_SIGNAL(MethodInfo("loaded"));
	ADD_SIGNAL(MethodInfo("load_failed", PropertyInfo(Variant::INT, "error", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_CLASS_IS_ENUM, "Error")));
	ADD_SIGNAL(MethodInfo("skipped"));
	ADD_SIGNAL(MethodInfo("finished"));

	BIND_ENUM_CONSTANT(STATE_IDLE);
	BIND_ENUM_CONSTANT(STATE_FADING_IN);
	BIND_ENUM_CONSTANT(STATE_LOADING);
	BIND_ENUM_CONSTANT(STATE_LOADED);
	BIND_ENUM_CONSTANT(STATE_FADING_OUT);
	BIND_ENUM_CONSTANT(STATE_COMPLETED);

	BIND_ENUM_CONSTANT(TEMPLATE_SPLASH);
	BIND_ENUM_CONSTANT(TEMPLATE_LOADING);
	BIND_ENUM_CONSTANT(TEMPLATE_MAX);
}

TransitionScreen::TransitionScreen() {
	load_request.instantiate();
	// Event-driven: the screen checks its request when it changes, not every frame.
	load_request->connect(SNAME("changed"), callable_mp(this, &TransitionScreen::_load_request_changed));
	set_layer(100); // Above the HUD layers of the scenes it covers.
	set_process_mode(PROCESS_MODE_ALWAYS); // Also while the tree is paused.
}

// LoadingScreen

void LoadingScreen::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (Engine::get_singleton()->is_editor_hint()) {
				return;
			}
			_show_tip(0);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (tips.size() < 2 || tip_interval <= 0.0) {
				return;
			}
			tip_time += get_process_delta_time();
			if (tip_time >= tip_interval) {
				_show_tip((tip_index + 1) % tips.size());
			}
		} break;
	}
}

void LoadingScreen::_show_tip(int p_index) {
	tip_time = 0.0;
	if (tips.is_empty()) {
		return;
	}
	tip_index = p_index;
	Node *label = get_node_or_null(tip_label);
	if (label) {
		label->set(SNAME("text"), tips[tip_index]);
	}
}

void LoadingScreen::set_tip_label(const NodePath &p_path) {
	tip_label = p_path;
}

NodePath LoadingScreen::get_tip_label() const {
	return tip_label;
}

void LoadingScreen::set_tips(const PackedStringArray &p_tips) {
	tips = p_tips;
	tip_index = -1;
	if (is_ready() && !Engine::get_singleton()->is_editor_hint()) {
		_show_tip(0);
	}
}

PackedStringArray LoadingScreen::get_tips() const {
	return tips;
}

void LoadingScreen::set_tip_interval(double p_seconds) {
	tip_interval = MAX(p_seconds, 0.0);
}

double LoadingScreen::get_tip_interval() const {
	return tip_interval;
}

String LoadingScreen::get_current_tip() const {
	return tip_index >= 0 && tip_index < tips.size() ? tips[tip_index] : String();
}

void LoadingScreen::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_tip_label", "path"), &LoadingScreen::set_tip_label);
	ClassDB::bind_method(D_METHOD("get_tip_label"), &LoadingScreen::get_tip_label);
	ClassDB::bind_method(D_METHOD("set_tips", "tips"), &LoadingScreen::set_tips);
	ClassDB::bind_method(D_METHOD("get_tips"), &LoadingScreen::get_tips);
	ClassDB::bind_method(D_METHOD("set_tip_interval", "seconds"), &LoadingScreen::set_tip_interval);
	ClassDB::bind_method(D_METHOD("get_tip_interval"), &LoadingScreen::get_tip_interval);
	ClassDB::bind_method(D_METHOD("get_current_tip"), &LoadingScreen::get_current_tip);

	ADD_GROUP("Loading", "");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "tip_label"), "set_tip_label", "get_tip_label");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tips"), "set_tips", "get_tips");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tip_interval", PROPERTY_HINT_RANGE, "0,30,0.1,or_greater,suffix:s"), "set_tip_interval", "get_tip_interval");
}

// SplashScreen

String SplashScreen::_get_next_scene_path() const {
	const String path = TransitionScreen::_get_next_scene_path();
	if (!path.is_empty()) {
		return path;
	}
	const String main_scene = GLOBAL_GET("application/run/main_scene");
	return main_scene.is_empty() ? String() : ResourceUID::ensure_path(main_scene);
}

SplashScreen::SplashScreen() {
	set_min_duration(2.0);
	set_fade_in_duration(0.0); // Follows the boot image without a black frame.
	set_skippable(true);
}
