/**************************************************************************/
/*  load_request_observer.cpp                                             */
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

#include "load_request_observer.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/text_insertion_server.h"
#include "scene/gui/progress_bar.h"
#include "scene/main/transition_screen.h"

#ifndef _2D_DISABLED
#include "scene/2d/line_2d.h"
#include "scene/2d/path_2d.h"
#endif
#ifndef _3D_DISABLED
#include "scene/3d/path_3d.h"
#endif

void LoadRequestObserver::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE:
		case NOTIFICATION_READY: {
			if (p_what == NOTIFICATION_ENTER_TREE && !is_ready()) {
				break; // The first update runs when the whole scene is in the tree.
			}
			_resolve_transition();
			_update();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			set_process_internal(false);
			jump = true; // Back in the tree, the ratio is shown at once instead of staying where the smoothing stopped.
			_restore();
		} break;
		case NOTIFICATION_EDITOR_PRE_SAVE: {
			_restore(); // The preview is never saved into the scene.
		} break;
		case NOTIFICATION_EDITOR_POST_SAVE: {
			_update();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			smoothing_time += get_process_delta_time();
			const float weight = smoothing > 0.0 ? float(MIN(smoothing_time / smoothing, 1.0)) : 1.0f;
			shown_ratio = Math::lerp(from_ratio, goal_ratio, weight);
			if (weight >= 1.0f) {
				set_process_internal(false);
			}
			Node *node = get_target_node();
			if (node) {
				_show_ratio(node, false);
			}
		} break;
	}
}

bool LoadRequestObserver::_is_preview() const {
	return Engine::get_singleton()->is_editor_hint() && is_part_of_edited_scene();
}

Node *LoadRequestObserver::get_target_node() const {
	if (!is_inside_tree()) {
		return nullptr;
	}
	return target.is_empty() ? get_parent() : get_node_or_null(target);
}

Ref<LoadRequest> LoadRequestObserver::get_shown_request() const {
	if (progress.is_null() || step == StringName()) {
		return progress;
	}
	return progress->get_step(step);
}

void LoadRequestObserver::_set_request(const Ref<LoadRequest> &p_request) {
	if (progress == p_request) {
		return;
	}
	const Callable on_changed = callable_mp(this, &LoadRequestObserver::_request_changed);
	if (progress.is_valid()) {
		progress->disconnect(SNAME("changed"), on_changed);
		progress->disconnect(SNAME("started"), on_changed);
	}
	progress = p_request;
	if (progress.is_valid()) {
		// The root changes with each of its steps, so `step` is found again on every change.
		progress->connect(SNAME("changed"), on_changed);
		progress->connect(SNAME("started"), on_changed);
	}
}

void LoadRequestObserver::_resolve_transition() {
	if (source != SOURCE_RUNNING_TRANSITION || !is_inside_tree() || _is_preview()) {
		return;
	}
	TransitionScreen *screen = TransitionScreen::_get_running_screen();
	for (Node *node = get_parent(); node && !screen; node = node->get_parent()) {
		screen = Object::cast_to<TransitionScreen>(node);
	}
	const ObjectID id = screen ? screen->get_instance_id() : ObjectID();
	if (id != transition_screen) {
		const Callable on_progress = callable_mp(this, &LoadRequestObserver::_transition_progress_changed);
		TransitionScreen *old_screen = ObjectDB::get_instance<TransitionScreen>(transition_screen);
		if (old_screen) {
			old_screen->disconnect(SNAME("progress_changed"), on_progress);
		}
		transition_screen = id;
		if (screen) {
			screen->connect(SNAME("progress_changed"), on_progress);
		}
	}
	_set_request(screen ? screen->get_load_progress() : Ref<LoadRequest>());
}

void LoadRequestObserver::_transition_progress_changed(float) {
	// `get_load_progress()` is a snapshot until the screen keeps a live request (#491): take the new one.
	_resolve_transition();
	_request_changed();
}

void LoadRequestObserver::_request_changed() {
	_update();
	emit_signal(SNAME("updated"), get_shown_request());
}

LoadRequestObserver::Display LoadRequestObserver::_get_display(const Node *p_target) const {
	if (display != DISPLAY_AUTO) {
		return display;
	}
	if (Object::cast_to<Range>(p_target)) {
		return DISPLAY_RATIO;
	}
#ifndef _2D_DISABLED
	if (Object::cast_to<PathFollow2D>(p_target) || Object::cast_to<Line2D>(p_target)) {
		return DISPLAY_RATIO;
	}
#endif
#ifndef _3D_DISABLED
	if (Object::cast_to<PathFollow3D>(p_target)) {
		return DISPLAY_RATIO;
	}
#endif
	bool has_text = false;
	p_target->get(SNAME("text"), &has_text);
	return has_text ? DISPLAY_TEXT : DISPLAY_VISIBLE_WHILE_RUNNING;
}

void LoadRequestObserver::_update() {
	Node *node = get_target_node();
	if (kept_node.is_valid() && (!node || node->get_instance_id() != kept_node)) {
		_restore();
	}
	if (!node) {
		return;
	}
	const bool preview = _is_preview();
	const Ref<LoadRequest> shown = preview ? Ref<LoadRequest>() : get_shown_request();
	float ratio = 0.0f;
	int completed = 0;
	int total = 0;
	String status;
	bool running = false;
	bool indeterminate = false;
	if (preview) {
		ratio = CLAMP(preview_ratio, 0.0f, 1.0f);
		total = 10;
		completed = int(Math::round(ratio * 10.0f));
		status = preview_status_text;
		running = true;
	} else if (shown.is_valid()) {
		ratio = shown->get_ratio();
		completed = shown->get_completed_count();
		total = shown->get_total_count();
		status = shown->get_current_status_text();
		running = shown->is_running();
		for (Ref<LoadRequest> current = shown; current.is_valid() && !indeterminate; current = current->get_current_step()) {
			indeterminate = current->is_indeterminate();
		}
	}

	switch (_get_display(node)) {
		case DISPLAY_RATIO: {
			ProgressBar *bar = Object::cast_to<ProgressBar>(node);
			if (bar && !preview) {
				bar->set_indeterminate(indeterminate);
			}
#ifndef _2D_DISABLED
			if (preview && Object::cast_to<Line2D>(node)) {
				break; // Cutting the points in the editor would cut the line the user draws.
			}
#endif
			if (preview || jump || smoothing <= 0.0 || ratio <= shown_ratio) {
				// A lower ratio (a new run) is shown at once: the bar does not crawl back.
				shown_ratio = ratio;
				goal_ratio = ratio;
				set_process_internal(false);
			} else if (ratio != goal_ratio) {
				from_ratio = shown_ratio;
				goal_ratio = ratio;
				smoothing_time = 0.0;
				set_process_internal(true);
			}
			jump = false;
			_show_ratio(node, preview);
		} break;
		case DISPLAY_TEXT: {
			String text;
			const bool uses_counts = text_format.contains("{completed") || text_format.contains("{total") || text_format.contains("{percent");
			if (total > 0 || !uses_counts) { // No "0 / 0" while the total is not known.
				Dictionary args;
				args["completed"] = completed;
				args["total"] = total;
				args["percent"] = int(Math::floor(double(ratio) * 100.0 + 0.0001)); // 100 only when finished.
				args["status"] = status;
				TextInsertionServer *insertion = TextInsertionServer::get_singleton();
				text = insertion ? insertion->insert(text_format, args) : text_format.format(args);
			}
			_write(node, SNAME("text"), text, preview);
		} break;
		case DISPLAY_VISIBLE_WHILE_RUNNING: {
			if (!preview) { // The editor shows the node as the user left it, hidden or not.
				node->set(SNAME("visible"), running);
			}
		} break;
		default:
			break;
	}
}

void LoadRequestObserver::_show_ratio(Node *p_target, bool p_preview) {
	Range *range = Object::cast_to<Range>(p_target);
	if (range) {
		_write(range, SNAME("value"), range->get_min() + (range->get_max() - range->get_min()) * double(shown_ratio), p_preview);
		return;
	}
#ifndef _2D_DISABLED
	PathFollow2D *follow_2d = Object::cast_to<PathFollow2D>(p_target);
	if (follow_2d) {
		const Path2D *path = Object::cast_to<Path2D>(follow_2d->get_parent());
		if (path && path->get_curve().is_valid() && path->get_curve()->get_baked_length() > 0.0) { // Else it reports an error.
			// `progress` is the stored property; a looping follower keeps the whole length at the end (no wrap to the start).
			_write(follow_2d, SNAME("progress"), path->get_curve()->get_baked_length() * shown_ratio, p_preview);
		}
		return;
	}
	Line2D *line_2d = Object::cast_to<Line2D>(p_target);
	if (line_2d) {
		// The first `shown_ratio` part of the full polyline by length; the last point is interpolated.
		const Vector<Vector2> line_points = _keep(line_2d, SNAME("points"));
		real_t length = 0.0;
		for (int idx = 1; idx < line_points.size(); idx++) {
			length += line_points[idx - 1].distance_to(line_points[idx]);
		}
		if (shown_ratio >= 1.0f || length <= 0.0) {
			_write(line_2d, SNAME("points"), line_points, true);
			return;
		}
		const real_t cut = length * real_t(shown_ratio);
		Vector<Vector2> points;
		points.push_back(line_points[0]);
		real_t walked = 0.0;
		for (int idx = 1; idx < line_points.size(); idx++) {
			const real_t segment = line_points[idx - 1].distance_to(line_points[idx]);
			if (walked + segment >= cut) {
				if (cut > walked) {
					points.push_back(line_points[idx - 1].lerp(line_points[idx], (cut - walked) / segment));
				}
				break;
			}
			points.push_back(line_points[idx]);
			walked += segment;
		}
		_write(line_2d, SNAME("points"), points, true);
		return;
	}
#endif
#ifndef _3D_DISABLED
	PathFollow3D *follow_3d = Object::cast_to<PathFollow3D>(p_target);
	const Path3D *path_3d = follow_3d ? Object::cast_to<Path3D>(follow_3d->get_parent()) : nullptr;
	if (path_3d && path_3d->get_curve().is_valid() && path_3d->get_curve()->get_baked_length() > 0.0) {
		_write(follow_3d, SNAME("progress"), path_3d->get_curve()->get_baked_length() * shown_ratio, p_preview);
	}
#endif
}

Variant LoadRequestObserver::_keep(Node *p_target, const StringName &p_property) {
	const Variant current = p_target->get(p_property);
	if (kept_node != p_target->get_instance_id() || kept_property != p_property) {
		_restore();
		kept_node = p_target->get_instance_id();
		kept_property = p_property;
		kept_value = current;
	} else if (current != written_value) {
		kept_value = current; // Set by the user or a script since the last write: that is the value to give back.
	}
	return kept_value;
}

void LoadRequestObserver::_write(Node *p_target, const StringName &p_property, const Variant &p_value, bool p_keep) {
	if (p_keep) {
		_keep(p_target, p_property);
	}
	p_target->set(p_property, p_value);
	if (p_keep) {
		written_value = p_target->get(p_property); // As the target stores it (a `Range` snaps to its step).
	}
}

void LoadRequestObserver::_restore() {
	Node *node = ObjectDB::get_instance<Node>(kept_node);
	if (node && node->get(kept_property) == written_value) { // A value set by someone else since stays.
		node->set(kept_property, kept_value);
	}
	kept_node = ObjectID();
	kept_property = StringName();
	kept_value = Variant();
	written_value = Variant();
}

PackedStringArray LoadRequestObserver::get_configuration_warnings() const {
	PackedStringArray warnings = Node::get_configuration_warnings();
	const Node *node = get_target_node();
	if (!node) {
		warnings.push_back(RTR("The target is not found. Set \"target\", or add the observer as a child of the node that shows the request."));
		return warnings;
	}
	if (_get_display(node) == DISPLAY_RATIO) {
		bool supported = Object::cast_to<Range>(node) != nullptr;
#ifndef _2D_DISABLED
		supported = supported || Object::cast_to<PathFollow2D>(node) || Object::cast_to<Line2D>(node);
#endif
#ifndef _3D_DISABLED
		supported = supported || Object::cast_to<PathFollow3D>(node);
#endif
		if (!supported) {
			warnings.push_back(RTR("A ratio needs a Range (ProgressBar, TextureProgressBar), PathFollow2D, PathFollow3D or Line2D target."));
		}
	} else if (_get_display(node) == DISPLAY_TEXT) {
		bool has_text = false;
		node->get(SNAME("text"), &has_text);
		if (!has_text) {
			warnings.push_back(RTR("A text needs a target with a \"text\" property (Label, RichTextLabel, Button, Label3D)."));
		}
	}
	return warnings;
}

// Properties.

void LoadRequestObserver::set_source(Source p_source) {
	ERR_FAIL_INDEX(int(p_source), int(SOURCE_MAX));
	if (source == SOURCE_RUNNING_TRANSITION && p_source == SOURCE_PROPERTY) {
		TransitionScreen *screen = ObjectDB::get_instance<TransitionScreen>(transition_screen);
		if (screen) {
			screen->disconnect(SNAME("progress_changed"), callable_mp(this, &LoadRequestObserver::_transition_progress_changed));
		}
		transition_screen = ObjectID();
		_set_request(Ref<LoadRequest>()); // The request of the screen is not observed any more.
	}
	source = p_source;
	jump = true;
	_resolve_transition();
	_update();
}

LoadRequestObserver::Source LoadRequestObserver::get_source() const {
	return source;
}

void LoadRequestObserver::set_progress(const Ref<LoadRequest> &p_progress) {
	jump = true;
	_set_request(p_progress);
	_request_changed();
}

Ref<LoadRequest> LoadRequestObserver::get_progress() const {
	return progress;
}

void LoadRequestObserver::set_step(const StringName &p_step) {
	step = p_step;
	jump = true;
	_request_changed();
}

StringName LoadRequestObserver::get_step() const {
	return step;
}

void LoadRequestObserver::set_target(const NodePath &p_target) {
	target = p_target;
	jump = true;
	_restore();
	_update();
	update_configuration_warnings();
}

NodePath LoadRequestObserver::get_target() const {
	return target;
}

void LoadRequestObserver::set_display(Display p_display) {
	ERR_FAIL_INDEX(int(p_display), int(DISPLAY_MAX));
	display = p_display;
	jump = true;
	_restore(); // A `Line2D` that does not show the ratio any more gets its points back.
	_update();
	update_configuration_warnings();
}

LoadRequestObserver::Display LoadRequestObserver::get_display() const {
	return display;
}

void LoadRequestObserver::set_text_format(const String &p_format) {
	text_format = p_format;
	_update();
}

String LoadRequestObserver::get_text_format() const {
	return text_format;
}

void LoadRequestObserver::set_smoothing(double p_seconds) {
	smoothing = MAX(p_seconds, 0.0);
}

double LoadRequestObserver::get_smoothing() const {
	return smoothing;
}

void LoadRequestObserver::set_preview_ratio(float p_ratio) {
	preview_ratio = CLAMP(p_ratio, 0.0f, 1.0f);
	_update();
}

float LoadRequestObserver::get_preview_ratio() const {
	return preview_ratio;
}

void LoadRequestObserver::set_preview_status_text(const String &p_text) {
	preview_status_text = p_text;
	_update();
}

String LoadRequestObserver::get_preview_status_text() const {
	return preview_status_text;
}

void LoadRequestObserver::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_source", "source"), &LoadRequestObserver::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &LoadRequestObserver::get_source);
	ClassDB::bind_method(D_METHOD("set_progress", "progress"), &LoadRequestObserver::set_progress);
	ClassDB::bind_method(D_METHOD("get_progress"), &LoadRequestObserver::get_progress);
	ClassDB::bind_method(D_METHOD("set_step", "step"), &LoadRequestObserver::set_step);
	ClassDB::bind_method(D_METHOD("get_step"), &LoadRequestObserver::get_step);
	ClassDB::bind_method(D_METHOD("set_target", "target"), &LoadRequestObserver::set_target);
	ClassDB::bind_method(D_METHOD("get_target"), &LoadRequestObserver::get_target);
	ClassDB::bind_method(D_METHOD("set_display", "display"), &LoadRequestObserver::set_display);
	ClassDB::bind_method(D_METHOD("get_display"), &LoadRequestObserver::get_display);
	ClassDB::bind_method(D_METHOD("set_text_format", "format"), &LoadRequestObserver::set_text_format);
	ClassDB::bind_method(D_METHOD("get_text_format"), &LoadRequestObserver::get_text_format);
	ClassDB::bind_method(D_METHOD("set_smoothing", "seconds"), &LoadRequestObserver::set_smoothing);
	ClassDB::bind_method(D_METHOD("get_smoothing"), &LoadRequestObserver::get_smoothing);
	ClassDB::bind_method(D_METHOD("set_preview_ratio", "ratio"), &LoadRequestObserver::set_preview_ratio);
	ClassDB::bind_method(D_METHOD("get_preview_ratio"), &LoadRequestObserver::get_preview_ratio);
	ClassDB::bind_method(D_METHOD("set_preview_status_text", "text"), &LoadRequestObserver::set_preview_status_text);
	ClassDB::bind_method(D_METHOD("get_preview_status_text"), &LoadRequestObserver::get_preview_status_text);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "source", PROPERTY_HINT_ENUM, "Property,Running Transition"), "set_source", "get_source");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "progress", PROPERTY_HINT_RESOURCE_TYPE, LoadRequest::get_class_static(), PROPERTY_USAGE_NONE), "set_progress", "get_progress");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "step"), "set_step", "get_step");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "target"), "set_target", "get_target");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "display", PROPERTY_HINT_ENUM, "Auto,Ratio,Text,Visible While Running"), "set_display", "get_display");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text_format"), "set_text_format", "get_text_format");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "smoothing", PROPERTY_HINT_RANGE, "0,5,0.01,or_greater,suffix:s"), "set_smoothing", "get_smoothing");
	ADD_GROUP("Preview", "preview_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "preview_ratio", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_preview_ratio", "get_preview_ratio");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "preview_status_text"), "set_preview_status_text", "get_preview_status_text");

	ADD_SIGNAL(MethodInfo("updated", PropertyInfo(Variant::OBJECT, "progress", PROPERTY_HINT_RESOURCE_TYPE, LoadRequest::get_class_static())));

	BIND_ENUM_CONSTANT(SOURCE_PROPERTY);
	BIND_ENUM_CONSTANT(SOURCE_RUNNING_TRANSITION);
	BIND_ENUM_CONSTANT(SOURCE_MAX);

	BIND_ENUM_CONSTANT(DISPLAY_AUTO);
	BIND_ENUM_CONSTANT(DISPLAY_RATIO);
	BIND_ENUM_CONSTANT(DISPLAY_TEXT);
	BIND_ENUM_CONSTANT(DISPLAY_VISIBLE_WHILE_RUNNING);
	BIND_ENUM_CONSTANT(DISPLAY_MAX);
}
