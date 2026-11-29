/**************************************************************************/
/*  animation_subtitle_strip.cpp                                          */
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

#include "animation_subtitle_strip.h"

#include "core/io/resource_loader.h"
#include "editor/audio/subtitles_dock.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/control.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/text_line.h"
#include "scene/scene_string_names.h"
#include "servers/subtitle/dialogue_speaker.h"
#include "servers/subtitle/subtitle_server.h"

void draw_animation_audio_key_subtitles(Control *p_control, const Ref<AudioStream> &p_stream, double p_start_offset, double p_audible_length, const Rect2 &p_rect, float p_key_x, float p_pixels_sec) {
	// The same path rule as SubtitlePlayer; loaded through the cache, so the Subtitles dock and the strip share it.
	const String path = SubtitlesDock::get_stream_subtitle_path(p_stream.ptr());
	const Ref<Subtitle> subtitle = path.is_empty() ? Ref<Subtitle>() : Ref<Subtitle>(ResourceLoader::load(path, "Subtitle"));
	if (subtitle.is_null()) {
		return;
	}
	const Ref<Font> font = p_control->get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = MAX(1, int(p_control->get_theme_font_size(SceneStringName(font_size), SNAME("Label")) * 0.8));
	const Color accent = p_control->get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const Color font_color = p_control->get_theme_color(SceneStringName(font_color), SNAME("Label"));
	const Ref<DialogueSpeakers> speakers = SubtitleServer::get_singleton() ? SubtitleServer::get_singleton()->get_speakers() : Ref<DialogueSpeakers>();
	const real_t bar_height = MAX(real_t(2), real_t(2 * EDSCALE));
	for (const Ref<SubtitleSegment> &segment : subtitle->get_segment_list()) {
		if (segment.is_null()) {
			continue;
		}
		// Stream time to the key: cut to the audible part of the stream and to the visible part of the key.
		const double start = MAX(segment->get_start_time() + subtitle->get_time_offset() - p_start_offset, 0.0);
		const double end = MIN(segment->get_end_time() + subtitle->get_time_offset() - p_start_offset, p_audible_length);
		const real_t from_x = MAX(p_rect.position.x, real_t(p_key_x + start * p_pixels_sec));
		const real_t to_x = MIN(p_rect.get_end().x, real_t(p_key_x + end * p_pixels_sec));
		if (to_x - from_x < 1) {
			continue;
		}
		const Ref<DialogueSpeaker> speaker = speakers.is_valid() ? speakers->get_speaker(segment->get_speaker()) : Ref<DialogueSpeaker>();
		Color color = speaker.is_valid() ? speaker->get_color() : accent;
		color.a = 0.3;
		const Rect2 box(from_x, p_rect.position.y, to_x - from_x, p_rect.size.y);
		p_control->draw_rect(box.grow_individual(-1, 0, -1, 0), color);
		color.a = 1.0;
		p_control->draw_rect(Rect2(box.position.x + 1, box.get_end().y - bar_height, MAX(real_t(1), box.size.x - 2), bar_height), color);
		const real_t text_width = box.size.x - 4 * EDSCALE;
		if (text_width < font->get_height(font_size)) {
			continue;
		}
		Ref<TextLine> line;
		line.instantiate();
		line->add_string(segment->get_text().replace("\n", " "), font, font_size);
		line->set_width(text_width);
		line->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		line->draw(p_control->get_canvas_item(), Vector2(box.position.x + 2 * EDSCALE, box.position.y + 1), font_color);
	}
}
