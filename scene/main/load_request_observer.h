/**************************************************************************/
/*  load_request_observer.h                                               */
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

#include "core/variant/binder_common.h"
#include "scene/main/load_request.h"
#include "scene/main/node.h"

// Shows a `LoadRequest` on a stock node: the value of a `Range`, the text of a label, the `progress_ratio` of a path
// follower, the first part of a `Line2D` or the visibility of any node. It writes to the target only when the request
// changes, and processes only while `smoothing` moves the shown ratio.
class LoadRequestObserver : public Node {
	GDCLASS(LoadRequestObserver, Node);

public:
	enum Source {
		SOURCE_PROPERTY,
		SOURCE_RUNNING_TRANSITION,
		SOURCE_MAX,
	};

	enum Display {
		DISPLAY_AUTO,
		DISPLAY_RATIO,
		DISPLAY_TEXT,
		DISPLAY_VISIBLE_WHILE_RUNNING,
		DISPLAY_MAX,
	};

private:
	Source source = SOURCE_PROPERTY;
	Ref<LoadRequest> progress;
	StringName step;
	NodePath target;
	Display display = DISPLAY_AUTO;
	String text_format = "{completed} / {total}";
	double smoothing = 0.0;
	float preview_ratio = 0.6f;
	String preview_status_text = "Loading";

	ObjectID transition_screen; // With `SOURCE_RUNNING_TRANSITION`.
	float shown_ratio = 0.0f; // The ratio the target shows; moves to `goal_ratio` within `smoothing` seconds.
	float from_ratio = 0.0f;
	float goal_ratio = 0.0f;
	double smoothing_time = 0.0;
	bool jump = true; // The next ratio is shown at once (new request, step or target).
	// A target property that gets its own value back: written in the editor preview, or the points of a `Line2D`.
	ObjectID kept_node;
	StringName kept_property;
	Variant kept_value;
	Variant written_value; // The value written last; anything else was set by someone else and is kept instead.

	void _set_request(const Ref<LoadRequest> &p_request);
	void _resolve_transition();
	void _transition_progress_changed(float);
	void _request_changed();
	void _update();
	void _show_ratio(Node *p_target, bool p_preview);
	Variant _keep(Node *p_target, const StringName &p_property);
	void _write(Node *p_target, const StringName &p_property, const Variant &p_value, bool p_keep);
	void _restore();
	Display _get_display(const Node *p_target) const;
	bool _is_preview() const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_source(Source p_source);
	Source get_source() const;
	void set_progress(const Ref<LoadRequest> &p_progress);
	Ref<LoadRequest> get_progress() const;
	void set_step(const StringName &p_step);
	StringName get_step() const;
	void set_target(const NodePath &p_target);
	NodePath get_target() const;
	void set_display(Display p_display);
	Display get_display() const;
	void set_text_format(const String &p_format);
	String get_text_format() const;
	void set_smoothing(double p_seconds);
	double get_smoothing() const;
	void set_preview_ratio(float p_ratio);
	float get_preview_ratio() const;
	void set_preview_status_text(const String &p_text);
	String get_preview_status_text() const;

	// The request the target shows: the step `step` of `progress`, or `progress` itself.
	Ref<LoadRequest> get_shown_request() const;
	// `target`, or the parent when `target` is empty.
	Node *get_target_node() const;

	PackedStringArray get_configuration_warnings() const override;
};

VARIANT_ENUM_CAST(LoadRequestObserver::Source);
VARIANT_ENUM_CAST(LoadRequestObserver::Display);
