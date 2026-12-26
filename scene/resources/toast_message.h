/**************************************************************************/
/*  toast_message.h                                                       */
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

#include "core/io/resource.h"
#include "core/math/time_span.h"
#include "core/variant/binder_common.h"
#include "scene/resources/texture.h"

// One short message for the player (#2568): text, look, time and priority. ToastServer decides when it shows.
class ToastMessage : public Resource {
	GDCLASS(ToastMessage, Resource);

public:
	enum Kind {
		KIND_INFO,
		KIND_SUCCESS,
		KIND_WARNING,
		KIND_ERROR,
		KIND_MAX,
	};

	enum Priority {
		PRIORITY_LOW,
		PRIORITY_NORMAL,
		PRIORITY_HIGH,
		PRIORITY_MAX,
	};

	// The part of a message that changed, see `part_changed_callback`.
	enum Part {
		PART_LOOK,
		PART_TIME,
		PART_PRIORITY,
	};

	// C++ only, set by ToastServer: called after every change, on the thread of the change and before `changed`. So the
	// server knows what to do without a copy to compare with, and connects to no message.
	typedef void (*PartChangedCallback)(ToastMessage *p_toast, Part p_part);
	static inline PartChangedCallback part_changed_callback = nullptr;

private:
	String title;
	String text;
	Ref<Texture2D> icon;
	TimeSpan duration;
	Color color = Color(0, 0, 0, 0);
	Kind kind = KIND_INFO;
	Priority priority = PRIORITY_NORMAL;
	bool persistent = false;

	void _part_changed(Part p_part);

protected:
	static void _bind_methods();

public:
	void set_title(const String &p_title);
	String get_title() const { return title; }
	void set_text(const String &p_text);
	String get_text() const { return text; }
	void set_kind(Kind p_kind);
	Kind get_kind() const { return kind; }
	void set_icon(const Ref<Texture2D> &p_icon);
	Ref<Texture2D> get_icon() const { return icon; }
	void set_color(const Color &p_color);
	Color get_color() const { return color; }
	void set_priority(Priority p_priority);
	Priority get_priority() const { return priority; }
	void set_duration(const TimeSpan &p_duration);
	TimeSpan get_duration() const { return duration; }
	void set_persistent(bool p_persistent);
	bool is_persistent() const { return persistent; }

	// C++ only. Without text and title there is nothing to show.
	bool is_blank() const { return title.is_empty() && text.is_empty(); }
	// C++ only. The player sees the same message: title, text, kind, icon and color.
	bool looks_equal(const ToastMessage &p_other) const;
};

VARIANT_ENUM_CAST(ToastMessage::Kind);
VARIANT_ENUM_CAST(ToastMessage::Priority);
