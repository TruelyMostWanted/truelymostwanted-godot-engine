/**************************************************************************/
/*  audio_stream_transition_editor_plugin.cpp                             */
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

#include "audio_stream_transition_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/audio/audio_fade.h"
#include "scene/resources/font.h"

// Adds the points of one fade that starts at p_x and is p_width wide. Volume 0 is at p_bottom, volume 1 at p_top.
static void _add_fade(PackedVector2Array &r_points, float p_from, float p_to, int p_curve, float p_x, float p_width, float p_top, float p_bottom) {
	const int steps = CLAMP((int)(p_width / (3.0f * EDSCALE)), 1, 128);
	AudioFade fade;
	fade.start(p_from, p_to, 1.0, p_curve);
	for (int i = 0; i <= steps; i++) {
		fade.elapsed = (double)i / steps;
		r_points.push_back(Vector2(p_x + p_width * i / steps, Math::lerp(p_bottom, p_top, fade.get_value())));
	}
}

void AudioStreamTransitionPreview::_draw_volume(const PackedVector2Array &p_points, float p_bottom, const Color &p_color, bool p_dashed) {
	// The area below the line, one piece per step: a polygon of the whole area cannot be triangulated in every case.
	const Color area(p_color, p_color.a * (p_dashed ? 0.1f : 0.2f));
	for (int i = 1; i < p_points.size(); i++) {
		const Vector2 &a = p_points[i - 1];
		const Vector2 &b = p_points[i];
		if (b.x > a.x) {
			draw_primitive({ a, b, Vector2(b.x, p_bottom), Vector2(a.x, p_bottom) }, { area, area, area, area }, PackedVector2Array());
		}
	}
	const float width = Math::round(2.0f * EDSCALE);
	if (!p_dashed) {
		draw_polyline(p_points, p_color, width, true);
		return;
	}
	// `draw_dashed_line()` starts a new dash at every call, so the dashes of a curve are measured along all its points.
	const float dash = 5.0f * EDSCALE;
	const float period = 9.0f * EDSCALE;
	PackedVector2Array dashes;
	float phase = 0.0f;
	for (int i = 1; i < p_points.size(); i++) {
		const Vector2 &a = p_points[i - 1];
		const float length = a.distance_to(p_points[i]);
		const Vector2 direction = a.direction_to(p_points[i]);
		for (float done = 0.0f; done < length;) {
			const bool visible_part = phase < dash;
			const float step = (visible_part ? dash : period) - phase;
			const float next = MIN(done + step, length);
			if (visible_part) {
				dashes.push_back(a + direction * done);
				dashes.push_back(a + direction * next);
			}
			if (done + step > length) {
				phase += length - done;
			} else {
				phase = visible_part ? dash : 0.0f;
			}
			done = next;
		}
	}
	draw_multiline(dashes, p_color, width, true);
}

void AudioStreamTransitionPreview::_draw_picture() {
	const Size2 size = get_size();
	draw_rect(Rect2(Point2(), size), get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor)));

	const bool is_cut = transition->get_mode() == AudioStreamTransition::MODE_CUT;
	const float fade_out = is_cut ? 0.0f : transition->get_fade_out_duration();
	const float fade_in = is_cut ? 0.0f : transition->get_fade_in_duration();
	const float in_start = transition->get_mode() == AudioStreamTransition::MODE_FADE_OUT_IN ? fade_out : 0.0f;
	const float total = MAX(fade_out, in_start + fade_in);

	const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const Color old_color = get_theme_color(SceneStringName(font_color), SNAME("Label"));
	const Color new_color = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const String old_name = TTR("Old", "Audio Stream");
	const String new_name = TTR("New", "Audio Stream");
	const float old_width = font->get_string_size(old_name, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
	const float new_width = font->get_string_size(new_name, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;

	const float gap = 5.0f * EDSCALE;
	const float left = 12.0f * EDSCALE;
	const float right = size.x - left;
	const float top = 12.0f * EDSCALE;
	const float bottom = size.y - font->get_height(font_size) - 4.0f * EDSCALE;
	// Room before and after the change, wide enough for the names of both streams.
	const float margin = MAX((right - left) / 7.0f, MAX(old_width, new_width) + gap * 2.0f);
	const float change_width = right - left - margin * 2.0f;
	if (change_width <= 0.0f || bottom <= top || !Math::is_finite(total)) {
		return;
	}
	const float start = total > 0.0f ? left + margin : (left + right) * 0.5f;
	const float second = total > 0.0f ? change_width / total : 0.0f; // Width of one second.

	// Time axis: the start, the end, and in between the end of the first fade if its text has room.
	const Color axis_color(old_color, old_color.a * 0.25f);
	const float line_width = MAX(1.0f, Math::floor(EDSCALE));
	draw_line(Point2(left, bottom), Point2(right, bottom), axis_color, line_width);
	const float first_end = in_start > 0.0f ? in_start : MIN(fade_out, fade_in);
	const float marks[3] = { 0.0f, total, first_end };
	float text_from[3] = {};
	float text_to[3] = {};
	for (int i = 0; i < 3; i++) {
		if (i > 0 && (marks[i] <= 0.0f || (i == 2 && marks[i] >= total))) {
			continue;
		}
		const float x = start + marks[i] * second;
		draw_line(Point2(x, top - gap), Point2(x, bottom), axis_color, line_width);
		const String text = vformat(TTR("%s s", "Seconds"), String::num(marks[i], 2));
		const float text_width = font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
		text_from[i] = x - text_width * 0.5f;
		text_to[i] = x + text_width * 0.5f;
		if (i == 2 && (text_from[2] < text_to[0] + gap || text_to[2] > text_from[1] - gap)) {
			continue;
		}
		draw_string(font, Point2(text_from[i], bottom + 2.0f * EDSCALE + font->get_ascent(font_size)), text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(old_color, old_color.a * 0.75f));
	}

	PackedVector2Array old_line;
	old_line.push_back(Vector2(left, top));
	if (fade_out > 0.0f) {
		_add_fade(old_line, 1.0f, 0.0f, transition->get_curve(), start, fade_out * second, top, bottom);
	} else {
		old_line.push_back(Vector2(start, top));
		old_line.push_back(Vector2(start, bottom));
	}
	_draw_volume(old_line, bottom, old_color, true);

	PackedVector2Array new_line;
	if (fade_in > 0.0f) {
		_add_fade(new_line, 0.0f, 1.0f, transition->get_curve(), start + in_start * second, fade_in * second, top, bottom);
	} else {
		new_line.push_back(Vector2(start + in_start * second, top));
	}
	new_line.push_back(Vector2(right, top));
	_draw_volume(new_line, bottom, new_color, false);

	const float name_y = top + 2.0f * EDSCALE + font->get_ascent(font_size);
	draw_string(font, Point2(left + gap, name_y), old_name, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, old_color);
	draw_string(font, Point2(right - gap - new_width, name_y), new_name, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, new_color);
}

void AudioStreamTransitionPreview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			set_custom_minimum_size(Size2(0, 124 * EDSCALE));
			queue_redraw();
		} break;
		case NOTIFICATION_DRAW: {
			_draw_picture();
		} break;
	}
}

AudioStreamTransitionPreview::AudioStreamTransitionPreview(const Ref<AudioStreamTransition> &p_transition) {
	transition = p_transition;
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	set_focus_mode(FOCUS_NONE);
	set_clip_contents(true);
	// Every setter emits `changed`, also when an undo calls it.
	transition->connect_changed(callable_mp(static_cast<CanvasItem *>(this), &CanvasItem::queue_redraw));
}

bool EditorInspectorPluginAudioStreamTransition::can_handle(Object *p_object) {
	return Object::cast_to<AudioStreamTransition>(p_object) != nullptr;
}

void EditorInspectorPluginAudioStreamTransition::parse_category(Object *p_object, const String &p_category) {
	// Below the class header, above the first row.
	if (p_category == "AudioStreamTransition") {
		add_custom_control(memnew(AudioStreamTransitionPreview(Ref<AudioStreamTransition>(Object::cast_to<AudioStreamTransition>(p_object)))));
	}
}

AudioStreamTransitionEditorPlugin::AudioStreamTransitionEditorPlugin() {
	Ref<EditorInspectorPluginAudioStreamTransition> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
