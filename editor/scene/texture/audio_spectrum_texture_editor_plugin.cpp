/**************************************************************************/
/*  audio_spectrum_texture_editor_plugin.cpp                              */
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

#include "audio_spectrum_texture_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/resources/style_box_flat.h"

Color AudioSpectrumTexturePreview::_get_still_color() const {
	return get_theme_color(SceneStringName(font_color), SNAME("Label")) * Color(1, 1, 1, 0.5);
}

String AudioSpectrumTexturePreview::_get_source_text(AudioSpectrumTexture::SourceState p_state) const {
	switch (p_state) {
		case AudioSpectrumTexture::SOURCE_LIVE: {
			const Node *player = texture->get_player();
			return player ? vformat(TTR("Live: player %s"), player->get_name()) : vformat(TTR("Live: bus %s"), texture->get_bus());
		}
		case AudioSpectrumTexture::SOURCE_EXAMPLE:
			return TTR("Example picture, nothing plays");
		case AudioSpectrumTexture::SOURCE_UNKNOWN_BUS:
			return vformat(TTR("No bus with the name \"%s\""), texture->get_bus());
		case AudioSpectrumTexture::SOURCE_WRONG_NODE:
			return vformat(TTR("No audio player at \"%s\""), texture->get_player_path());
	}
	return String();
}

void AudioSpectrumTexturePreview::_update_preview() {
	const AudioSpectrumTexture::SourceState new_state = texture->get_source_state();
	const Ref<Image> new_picture = texture->get_image();

	if (new_state != state) {
		state = new_state;
		mark->queue_redraw();
		picture_display->queue_redraw();
	}
	source_label->set_text(_get_source_text(state));

	// The texture gets a new picture only when the editor draws a frame, so live sound asks for the next one.
	// Everything else draws only what is new.
	if (state == AudioSpectrumTexture::SOURCE_LIVE || picture.is_null() || picture->get_data() != new_picture->get_data()) {
		picture = new_picture;
		picture_display->queue_redraw();
	}
}

void AudioSpectrumTexturePreview::_draw_picture() {
	if (picture.is_null()) {
		return;
	}

	const Size2 size = picture_display->get_size();
	const bool live = state == AudioSpectrumTexture::SOURCE_LIVE;
	const bool wrong_source = state == AudioSpectrumTexture::SOURCE_UNKNOWN_BUS || state == AudioSpectrumTexture::SOURCE_WRONG_NODE;
	const bool waveform = texture->get_mode() == AudioSpectrumTexture::MODE_WAVEFORM;
	const Color color = live ? get_theme_color(SNAME("accent_color"), EditorStringName(Editor)) : _get_still_color();
	const float line_width = Math::round(2 * EDSCALE);

	if (wrong_source) {
		const float y = waveform ? size.height * 0.5f : size.height - line_width * 0.5f;
		picture_display->draw_line(Point2(0, y), Point2(size.width, y), color, line_width);
		return;
	}

	const int pixels = picture->get_width();
	if (waveform) {
		if (pixels < 2) {
			return;
		}
		PackedVector2Array points;
		points.resize(pixels);
		Vector2 *points_write = points.ptrw();
		for (int i = 0; i < pixels; i++) {
			points_write[i] = Point2(size.width * i / (pixels - 1), size.height * (1.0f - picture->get_pixel(i, 0).r));
		}
		picture_display->draw_polyline(points, color, line_width, true);
		return;
	}

	// One bar per pixel. When they do not fit next to each other, a bar shows the loudest of its pixels.
	const int bars = MIN(pixels, int(size.width));
	const float gap = size.width >= bars * 3 * EDSCALE ? Math::round(EDSCALE) : 0.0f;
	for (int i = 0; i < bars; i++) {
		const int first = int64_t(pixels) * i / bars;
		const int end = int64_t(pixels) * (i + 1) / bars;
		float level = 0.0f;
		for (int j = first; j < end; j++) {
			level = MAX(level, picture->get_pixel(j, 0).r);
		}
		const float from = Math::round(size.width * i / bars);
		const float to = Math::round(size.width * (i + 1) / bars);
		const float height = size.height * level;
		picture_display->draw_rect(Rect2(from, size.height - height, to - from - gap, height), color);
	}
}

void AudioSpectrumTexturePreview::_draw_mark() {
	const Point2 center = mark->get_size() * 0.5f;
	if (state == AudioSpectrumTexture::SOURCE_UNKNOWN_BUS || state == AudioSpectrumTexture::SOURCE_WRONG_NODE) {
		const Ref<Texture2D> icon = get_editor_theme_icon(SNAME("StatusWarning"));
		mark->draw_texture(icon, (center - icon->get_size() * 0.5f).round());
		return;
	}
	const Color color = state == AudioSpectrumTexture::SOURCE_LIVE ? get_theme_color(SNAME("success_color"), EditorStringName(Editor)) : _get_still_color();
	mark->draw_circle(center, 4 * EDSCALE, color, true, -1.0f, true);
}

void AudioSpectrumTexturePreview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE:
		case NOTIFICATION_VISIBILITY_CHANGED: {
			const bool shown = is_visible_in_tree();
			set_process_internal(shown);
			if (shown) {
				_update_preview();
			}
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			_update_preview();
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			if (!is_inside_tree()) {
				break; // Also sent while the inspector deletes the preview.
			}
			Ref<StyleBoxFlat> style;
			style.instantiate();
			style->set_bg_color(get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor)));
			style->set_corner_radius_all(Math::round(3 * EDSCALE));
			style->set_content_margin_individual(14 * EDSCALE, 14 * EDSCALE, 14 * EDSCALE, 6 * EDSCALE);
			background->add_theme_style_override(SceneStringName(panel), style);
			source_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SceneStringName(font_color), SNAME("Label")) * Color(1, 1, 1, 0.7));
			picture_display->queue_redraw();
			mark->queue_redraw();
		} break;
	}
}

AudioSpectrumTexturePreview::AudioSpectrumTexturePreview(const Ref<AudioSpectrumTexture> &p_texture) {
	texture = p_texture;
	set_mouse_filter(MOUSE_FILTER_IGNORE);

	background = memnew(PanelContainer);
	background->set_mouse_filter(MOUSE_FILTER_IGNORE);
	add_child(background);

	VBoxContainer *content = memnew(VBoxContainer);
	content->set_mouse_filter(MOUSE_FILTER_IGNORE);
	background->add_child(content);

	picture_display = memnew(Control);
	picture_display->set_custom_minimum_size(Size2(0, 116 * EDSCALE));
	picture_display->set_mouse_filter(MOUSE_FILTER_IGNORE);
	picture_display->connect(SceneStringName(draw), callable_mp(this, &AudioSpectrumTexturePreview::_draw_picture));
	content->add_child(picture_display);

	HBoxContainer *source_line = memnew(HBoxContainer);
	source_line->set_mouse_filter(MOUSE_FILTER_IGNORE);
	content->add_child(source_line);

	mark = memnew(Control);
	mark->set_custom_minimum_size(Size2(16, 16) * EDSCALE);
	mark->set_mouse_filter(MOUSE_FILTER_IGNORE);
	mark->connect(SceneStringName(draw), callable_mp(this, &AudioSpectrumTexturePreview::_draw_mark));
	source_line->add_child(mark);

	source_label = memnew(Label);
	source_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // Names of buses and nodes stay as they are.
	source_label->set_focus_mode(FOCUS_ACCESSIBILITY);
	source_label->set_mouse_filter(MOUSE_FILTER_IGNORE);
	source_label->set_h_size_flags(SIZE_EXPAND_FILL);
	source_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	source_line->add_child(source_label);
}

bool EditorInspectorPluginAudioSpectrumTexture::can_handle(Object *p_object) {
	return Object::cast_to<AudioSpectrumTexture>(p_object) != nullptr;
}

void EditorInspectorPluginAudioSpectrumTexture::parse_begin(Object *p_object) {
	const Ref<AudioSpectrumTexture> texture(Object::cast_to<AudioSpectrumTexture>(p_object));
	if (texture.is_valid()) {
		add_custom_control(memnew(AudioSpectrumTexturePreview(texture)));
	}
}

AudioSpectrumTextureEditorPlugin::AudioSpectrumTextureEditorPlugin() {
	Ref<EditorInspectorPluginAudioSpectrumTexture> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
