/**************************************************************************/
/*  video_stream_transition_editor_plugin.cpp                             */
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

#include "video_stream_transition_editor_plugin.h"

#include "core/core_string_names.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/inspector/audio_stream_transition_editor_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/texture_rect.h"
#include "scene/resources/drawable_texture_2d.h"
#include "scene/resources/font.h"

// A material tells about a new shader and about new code of its shader only by its list of properties.
static void _watch_material(Ref<ShaderMaterial> &r_watched, const Ref<ShaderMaterial> &p_material, const Callable &p_changed) {
	if (r_watched == p_material) {
		return;
	}
	if (r_watched.is_valid()) {
		r_watched->disconnect(CoreStringName(property_list_changed), p_changed);
	}
	r_watched = p_material;
	if (r_watched.is_valid()) {
		r_watched->connect(CoreStringName(property_list_changed), p_changed);
	}
}

void VideoStreamTransitionPreview::_transition_changed() {
	_watch_material(watched_material, transition->get_material(), callable_mp(this, &VideoStreamTransitionPreview::_transition_changed));
	is_dirty = true;
	queue_redraw();
}

void VideoStreamTransitionPreview::_history_changed() {
	// A material emits nothing when a value of its shader changes, but the Inspector changes it in an undo step.
	if (transition->get_mode() == VideoStreamTransition::MODE_SHADER && transition->is_material_usable()) {
		is_dirty = true;
		queue_redraw();
	}
}

void VideoStreamTransitionPreview::_mix_pictures() {
	const Ref<Texture2D> old_picture = get_editor_theme_icon(SNAME("VideoTransitionPreviewOld"));
	const Ref<Texture2D> new_picture = get_editor_theme_icon(SNAME("VideoTransitionPreviewNew"));
	VideoStreamTransition::Mode mode = transition->get_mode();
	if (mode == VideoStreamTransition::MODE_SHADER && !transition->is_material_usable()) {
		mode = VideoStreamTransition::MODE_CROSSFADE; // As the player does it.
	}
	mixer.setup(mode, transition->get_color(), transition->get_material());
	for (int i = 0; i < PICTURE_COUNT; i++) {
		mixer.mix(old_picture, new_picture, (float)i / (PICTURE_COUNT - 1), old_picture->get_size(), pictures[i]);
	}
	is_dirty = false;
}

void VideoStreamTransitionPreview::_draw_pictures() {
	const Size2 size = get_size();
	draw_rect(Rect2(Point2(), size), get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor)));
	if (is_dirty) {
		_mix_pictures();
	}

	const float side = 6.0f * EDSCALE;
	const float gap = 4.0f * EDSCALE;
	const float top = 9.0f * EDSCALE;
	const Size2 full_size = pictures[0]->get_size();
	// A narrow Inspector makes the pictures smaller.
	const float width = MIN(full_size.x, Math::floor((size.x - side * 2.0f - gap * (PICTURE_COUNT - 1)) / PICTURE_COUNT));
	if (width <= 0.0f) {
		return;
	}
	const float height = Math::round(width * full_size.y / full_size.x);
	const float step = width + gap;
	const float left = Math::floor((size.x - step * (PICTURE_COUNT - 1) - width) * 0.5f);
	for (int i = 0; i < PICTURE_COUNT; i++) {
		draw_texture_rect(pictures[i], Rect2(left + step * i, top, width, height), false);
	}

	// The times of the first, the middle and the last picture. The middle one is always the moment between the films.
	const VideoStreamTransition::Mode mode = transition->get_mode();
	float middle = 0.0f;
	float total = 0.0f;
	if (mode == VideoStreamTransition::MODE_FADE_OUT_IN) {
		middle = transition->get_fade_out_duration();
		total = middle + transition->get_fade_in_duration();
	} else if (mode != VideoStreamTransition::MODE_CUT) {
		total = transition->get_duration();
		middle = total * 0.5f;
	}
	const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const Color font_color = get_theme_color(SceneStringName(font_color), SNAME("Label"));
	const float baseline = top + height + 3.0f * EDSCALE + font->get_ascent(font_size);
	const float times[3] = { 0.0f, middle, total };
	for (int i = 0; i < 3; i++) {
		if (mode == VideoStreamTransition::MODE_CUT && i != 1) {
			continue; // A cut has only one moment.
		}
		const String text = AudioStreamTransitionPreview::get_time_text(times[i]);
		const float text_width = font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
		const float center = left + step * i * 2 + width * 0.5f;
		draw_string(font, Point2(Math::round(center - text_width * 0.5f), baseline), text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(font_color, font_color.a * 0.75f));
	}
}

void VideoStreamTransitionPreview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
			const int font_size = get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
			// The pictures, the times and the space around them.
			set_custom_minimum_size(Size2(0, (9 + 36 + 3 + 6) * EDSCALE + font->get_height(font_size)));
			is_dirty = true;
			queue_redraw();
		} break;
		case NOTIFICATION_DRAW: {
			_draw_pictures();
		} break;
	}
}

VideoStreamTransitionPreview::VideoStreamTransitionPreview(const Ref<VideoStreamTransition> &p_transition) {
	transition = p_transition;
	set_mouse_filter(MOUSE_FILTER_IGNORE);
	set_focus_mode(FOCUS_NONE);
	set_clip_contents(true);
	// Every setter emits `changed`, also when an undo calls it.
	transition->connect_changed(callable_mp(this, &VideoStreamTransitionPreview::_transition_changed));
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->connect("history_changed", callable_mp(this, &VideoStreamTransitionPreview::_history_changed)); // A new step.
	undo_redo->connect("version_changed", callable_mp(this, &VideoStreamTransitionPreview::_history_changed)); // Undo and redo.
	_transition_changed();
}

String VideoStreamTransitionWarning::get_warning(const Ref<VideoStreamTransition> &p_transition) {
	if (p_transition->get_mode() != VideoStreamTransition::MODE_SHADER || p_transition->is_material_usable()) {
		return String();
	}
	if (p_transition->get_material().is_null()) {
		return TTR("Choose a material. A crossfade is used.");
	}
	return TTR("This shader is no texture_blit shader. A crossfade is used.");
}

void VideoStreamTransitionWarning::_transition_changed() {
	_watch_material(watched_material, transition->get_material(), callable_mp(this, &VideoStreamTransitionWarning::_transition_changed));
	const String warning = get_warning(transition);
	label->set_text(warning);
	set_visible(!warning.is_empty());
}

void VideoStreamTransitionWarning::_center_icon() {
	// The container has placed both at the top. A line is higher than the sign, and the label has a margin above it.
	const float middle = label->get_theme_stylebox(CoreStringName(normal))->get_offset().y + label->get_line_height(0) * 0.5f;
	icon->set_position(Point2(icon->get_position().x, Math::round(label->get_position().y + middle - icon->get_size().y * 0.5f)));
}

void VideoStreamTransitionWarning::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		icon->set_texture(get_editor_theme_icon(SNAME("NodeWarning")));
		label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
	}
}

VideoStreamTransitionWarning::VideoStreamTransitionWarning(const Ref<VideoStreamTransition> &p_transition) {
	transition = p_transition;
	// In line with the names of the rows. Not in NOTIFICATION_THEME_CHANGED: an override sends it again, without an end.
	add_theme_constant_override("margin_left", 8 * EDSCALE);
	add_theme_constant_override("margin_right", 8 * EDSCALE);
	HBoxContainer *line = memnew(HBoxContainer);
	add_child(line);
	icon = memnew(TextureRect);
	icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	icon->set_v_size_flags(SIZE_SHRINK_BEGIN);
	line->add_child(icon);
	label = memnew(Label);
	label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	label->set_h_size_flags(SIZE_EXPAND_FILL);
	line->add_child(label);
	line->connect(SceneStringName(sort_children), callable_mp(this, &VideoStreamTransitionWarning::_center_icon));
	transition->connect_changed(callable_mp(this, &VideoStreamTransitionWarning::_transition_changed));
	_transition_changed();
}

bool EditorInspectorPluginVideoStreamTransition::can_handle(Object *p_object) {
	return Object::cast_to<VideoStreamTransition>(p_object) != nullptr;
}

void EditorInspectorPluginVideoStreamTransition::parse_category(Object *p_object, const String &p_category) {
	// Below the class header, above the first row.
	if (p_category == "VideoStreamTransition") {
		add_custom_control(memnew(VideoStreamTransitionPreview(Ref<VideoStreamTransition>(Object::cast_to<VideoStreamTransition>(p_object)))));
	}
}

bool EditorInspectorPluginVideoStreamTransition::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path == "material") {
		// At the end: below the usual row, which stays.
		add_property_editor(p_path, memnew(VideoStreamTransitionWarning(Ref<VideoStreamTransition>(Object::cast_to<VideoStreamTransition>(p_object)))), true);
	}
	return false;
}

VideoStreamTransitionEditorPlugin::VideoStreamTransitionEditorPlugin() {
	Ref<EditorInspectorPluginVideoStreamTransition> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
