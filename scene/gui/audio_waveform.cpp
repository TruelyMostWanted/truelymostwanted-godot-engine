/**************************************************************************/
/*  audio_waveform.cpp                                                    */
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

#include "audio_waveform.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/resources/style_box.h"
#include "scene/theme/theme_db.h"

#ifndef _2D_DISABLED
#include "scene/2d/audio_stream_player_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

Node *AudioWaveform::_get_player_node() const {
	if (player.is_empty() || !is_inside_tree()) {
		return nullptr;
	}
	Node *node = get_node_or_null(player);
	if (Object::cast_to<AudioStreamPlayer>(node)) {
		return node;
	}
#ifndef _2D_DISABLED
	if (Object::cast_to<AudioStreamPlayer2D>(node)) {
		return node;
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	if (Object::cast_to<AudioStreamPlayer3D>(node)) {
		return node;
	}
#endif // _3D_DISABLED
	return nullptr;
}

Ref<AudioStream> AudioWaveform::_get_source_stream() const {
	Node *node = _get_player_node();
	if (!node) {
		return stream;
	}
	// The player wins over `stream`, even while it has no stream.
	if (AudioStreamPlayer *player_node = Object::cast_to<AudioStreamPlayer>(node)) {
		return player_node->get_stream();
	}
#ifndef _2D_DISABLED
	if (AudioStreamPlayer2D *player_2d = Object::cast_to<AudioStreamPlayer2D>(node)) {
		return player_2d->get_stream();
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	if (AudioStreamPlayer3D *player_3d = Object::cast_to<AudioStreamPlayer3D>(node)) {
		return player_3d->get_stream();
	}
#endif // _3D_DISABLED
	return Ref<AudioStream>();
}

float AudioWaveform::_get_player_position() const {
	Node *node = _get_player_node();
	if (AudioStreamPlayer *player_node = Object::cast_to<AudioStreamPlayer>(node)) {
		return player_node->get_playback_position();
	}
#ifndef _2D_DISABLED
	if (AudioStreamPlayer2D *player_2d = Object::cast_to<AudioStreamPlayer2D>(node)) {
		return player_2d->get_playback_position();
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	if (AudioStreamPlayer3D *player_3d = Object::cast_to<AudioStreamPlayer3D>(node)) {
		return player_3d->get_playback_position();
	}
#endif // _3D_DISABLED
	return -1.0;
}

void AudioWaveform::_seek_player(float p_time) const {
	Node *node = _get_player_node();
	if (AudioStreamPlayer *player_node = Object::cast_to<AudioStreamPlayer>(node)) {
		player_node->seek(p_time);
		return;
	}
#ifndef _2D_DISABLED
	if (AudioStreamPlayer2D *player_2d = Object::cast_to<AudioStreamPlayer2D>(node)) {
		player_2d->seek(p_time);
		return;
	}
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	if (AudioStreamPlayer3D *player_3d = Object::cast_to<AudioStreamPlayer3D>(node)) {
		player_3d->seek(p_time);
	}
#endif // _3D_DISABLED
}

void AudioWaveform::_update_data() {
	const Ref<AudioStream> source = _get_source_stream();
	if (source.is_null()) {
		if (waveform_data.is_valid()) {
			waveform_data.unref();
			queue_redraw();
		}
		return;
	}
	if (waveform_data.is_valid() && waveform_data->get_stream() == source && waveform_data->get_frames_per_peak() == frames_per_peak) {
		return;
	}
	column_peaks.clear();
	waveform_data = AudioWaveformData::create(source, frames_per_peak);
	if (waveform_data.is_valid()) {
		waveform_data->connect(SNAME("generated"), callable_mp(this, &AudioWaveform::_data_generated));
	}
	queue_redraw();
}

void AudioWaveform::_data_generated() {
	queue_redraw();
}

void AudioWaveform::_get_time_window(float &r_from, float &r_to) const {
	const float length = waveform_data.is_valid() ? waveform_data->get_length() : 0.0f;
	r_from = CLAMP(start_time, 0.0f, length);
	r_to = end_time > 0.0f ? MIN(end_time, length) : length;
}

Rect2 AudioWaveform::_get_waveform_rect() const {
	if (theme_cache.background_style.is_null()) {
		return Rect2(Point2(), get_size());
	}
	return Rect2(theme_cache.background_style->get_offset(), get_size() - theme_cache.background_style->get_minimum_size());
}

float AudioWaveform::get_time_at_position(float p_x) const {
	float from = 0.0;
	float to = 0.0;
	_get_time_window(from, to);
	const Rect2 rect = _get_waveform_rect();
	if (rect.size.width <= 0.0f || to <= from) {
		return from;
	}
	const float ratio = CLAMP((p_x - rect.position.x) / rect.size.width, 0.0f, 1.0f);
	return from + ratio * (to - from);
}

void AudioWaveform::_draw_waveform() {
	if (theme_cache.background_style.is_valid()) {
		draw_style_box(theme_cache.background_style, Rect2(Point2(), get_size()));
	}
	const Rect2 rect = _get_waveform_rect();
	float from = 0.0;
	float to = 0.0;
	_get_time_window(from, to);

	if (to <= from) {
		// No stream, or a stream without a length: an empty state, no error.
		const Ref<Font> font = get_theme_default_font();
		const int font_size = get_theme_default_font_size();
		if (font.is_valid()) {
			const String text = atr(TTRC("No waveform"));
			const Size2 text_size = font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size);
			const Point2 text_position = rect.get_center() - Vector2(text_size.width * 0.5f, text_size.height * 0.5f - font->get_ascent(font_size));
			draw_string(font, text_position, text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, theme_cache.waveform_color);
		}
		drawn_position = _get_player_position(); // Else INTERNAL_PROCESS redraws every frame.
		return;
	}

	const int columns = int(rect.size.width);
	if (columns <= 0) {
		return;
	}
	const float position = _get_player_position();
	const float half_height = rect.size.height * 0.5f;
	const float center_y = rect.position.y + half_height;
	const float time_per_column = (to - from) / columns;

	// Read before the walk: peaks that arrive during it are in the next picture.
	const uint32_t published = waveform_data->get_published_count();
	if (column_peaks.size() != uint32_t(columns) * 2 || column_from != from || column_to != to || column_published != published) {
		column_peaks.resize(uint32_t(columns) * 2);
		for (int x = 0; x < columns; x++) {
			const float time = from + x * time_per_column;
			waveform_data->get_peak_range_values(time, time + time_per_column, column_peaks[x * 2], column_peaks[x * 2 + 1]);
		}
		column_from = from;
		column_to = to;
		column_published = published;
	}

	int played_columns = 0;
	while (played_columns < columns && from + played_columns * time_per_column < position) {
		played_columns++;
	}
	PackedVector2Array played;
	PackedVector2Array unplayed;
	played.resize(played_columns * 2);
	unplayed.resize((columns - played_columns) * 2);
	Vector2 *played_ptr = played.ptrw();
	Vector2 *unplayed_ptr = unplayed.ptrw();
	for (int x = 0; x < columns; x++) {
		float min_value = column_peaks[x * 2] / 127.0f;
		float max_value = column_peaks[x * 2 + 1] / 127.0f;
		if (mirror) {
			const float amplitude = MAX(Math::abs(min_value), Math::abs(max_value));
			min_value = -amplitude;
			max_value = amplitude;
		}
		const float column_x = rect.position.x + x + 0.5f;
		const float top = center_y - max_value * half_height;
		const float bottom = MAX(center_y - min_value * half_height, top + 1.0f);
		Vector2 *&target = x < played_columns ? played_ptr : unplayed_ptr;
		*target++ = Vector2(column_x, top);
		*target++ = Vector2(column_x, bottom);
	}
	if (!played.is_empty()) {
		draw_multiline(played, theme_cache.played_color);
	}
	if (!unplayed.is_empty()) {
		draw_multiline(unplayed, theme_cache.waveform_color);
	}

	if (show_playhead && position >= from && position <= to) {
		const float playhead_x = rect.position.x + (position - from) / (to - from) * rect.size.width;
		draw_line(Vector2(playhead_x, rect.position.y), Vector2(playhead_x, rect.position.y + rect.size.height), theme_cache.playhead_color);
	}
	drawn_position = position;
}

void AudioWaveform::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process_internal(true);
			_update_data();
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			// The player may change its stream at any time; the source rule is checked each frame.
			_update_data();
			if (waveform_data.is_valid() && !waveform_data->is_ready()) {
				queue_redraw();
			} else if (_get_player_position() != drawn_position) {
				queue_redraw();
			}
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			update_minimum_size();
			queue_redraw();
		} break;

		case NOTIFICATION_DRAW: {
			_draw_waveform();
		} break;
	}
}

void AudioWaveform::gui_input(const Ref<InputEvent> &p_event) {
	ERR_FAIL_COND(p_event.is_null());

	const Ref<InputEventMouseButton> mouse_button = p_event;
	if (mouse_button.is_null() || !mouse_button->is_pressed() || mouse_button->get_button_index() != MouseButton::LEFT) {
		return;
	}
	float from = 0.0;
	float to = 0.0;
	_get_time_window(from, to);
	if (to <= from) {
		return;
	}
	const float time = get_time_at_position(mouse_button->get_position().x);
	emit_signal(SNAME("position_clicked"), time);
	if (seek_on_click) {
		_seek_player(time);
	}
	accept_event();
}

PackedStringArray AudioWaveform::get_configuration_warnings() const {
	PackedStringArray warnings = Control::get_configuration_warnings();
	if (!player.is_empty() && is_inside_tree() && !_get_player_node()) {
		warnings.push_back(RTR("\"player\" must point to an AudioStreamPlayer, AudioStreamPlayer2D or AudioStreamPlayer3D."));
	}
	return warnings;
}

void AudioWaveform::set_stream(const Ref<AudioStream> &p_stream) {
	if (stream == p_stream) {
		return;
	}
	stream = p_stream;
	_update_data();
}

Ref<AudioStream> AudioWaveform::get_stream() const {
	return stream;
}

void AudioWaveform::set_player(const NodePath &p_player) {
	if (player == p_player) {
		return;
	}
	player = p_player;
	_update_data();
	update_configuration_warnings();
	queue_redraw();
}

NodePath AudioWaveform::get_player() const {
	return player;
}

void AudioWaveform::set_start_time(float p_time) {
	start_time = MAX(p_time, 0.0f);
	queue_redraw();
}

float AudioWaveform::get_start_time() const {
	return start_time;
}

void AudioWaveform::set_end_time(float p_time) {
	end_time = MAX(p_time, 0.0f);
	queue_redraw();
}

float AudioWaveform::get_end_time() const {
	return end_time;
}

void AudioWaveform::set_frames_per_peak(int p_frames) {
	ERR_FAIL_COND_MSG(p_frames < 1, "frames_per_peak must be 1 or more.");
	if (frames_per_peak == p_frames) {
		return;
	}
	frames_per_peak = p_frames;
	_update_data();
}

int AudioWaveform::get_frames_per_peak() const {
	return frames_per_peak;
}

void AudioWaveform::set_show_playhead(bool p_show) {
	show_playhead = p_show;
	queue_redraw();
}

bool AudioWaveform::is_playhead_shown() const {
	return show_playhead;
}

void AudioWaveform::set_seek_on_click(bool p_seek) {
	seek_on_click = p_seek;
}

bool AudioWaveform::is_seek_on_click() const {
	return seek_on_click;
}

void AudioWaveform::set_mirror(bool p_mirror) {
	mirror = p_mirror;
	queue_redraw();
}

bool AudioWaveform::is_mirror() const {
	return mirror;
}

Ref<AudioWaveformData> AudioWaveform::get_data() const {
	return waveform_data;
}

void AudioWaveform::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_stream", "stream"), &AudioWaveform::set_stream);
	ClassDB::bind_method(D_METHOD("get_stream"), &AudioWaveform::get_stream);
	ClassDB::bind_method(D_METHOD("set_player", "player"), &AudioWaveform::set_player);
	ClassDB::bind_method(D_METHOD("get_player"), &AudioWaveform::get_player);
	ClassDB::bind_method(D_METHOD("set_start_time", "time"), &AudioWaveform::set_start_time);
	ClassDB::bind_method(D_METHOD("get_start_time"), &AudioWaveform::get_start_time);
	ClassDB::bind_method(D_METHOD("set_end_time", "time"), &AudioWaveform::set_end_time);
	ClassDB::bind_method(D_METHOD("get_end_time"), &AudioWaveform::get_end_time);
	ClassDB::bind_method(D_METHOD("set_frames_per_peak", "frames"), &AudioWaveform::set_frames_per_peak);
	ClassDB::bind_method(D_METHOD("get_frames_per_peak"), &AudioWaveform::get_frames_per_peak);
	ClassDB::bind_method(D_METHOD("set_show_playhead", "show"), &AudioWaveform::set_show_playhead);
	ClassDB::bind_method(D_METHOD("is_playhead_shown"), &AudioWaveform::is_playhead_shown);
	ClassDB::bind_method(D_METHOD("set_seek_on_click", "seek"), &AudioWaveform::set_seek_on_click);
	ClassDB::bind_method(D_METHOD("is_seek_on_click"), &AudioWaveform::is_seek_on_click);
	ClassDB::bind_method(D_METHOD("set_mirror", "mirror"), &AudioWaveform::set_mirror);
	ClassDB::bind_method(D_METHOD("is_mirror"), &AudioWaveform::is_mirror);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, AudioStream::get_class_static()), "set_stream", "get_stream");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AudioStreamPlayer,AudioStreamPlayer2D,AudioStreamPlayer3D"), "set_player", "get_player");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "start_time", PROPERTY_HINT_RANGE, "0,3600,0.01,or_greater,suffix:s"), "set_start_time", "get_start_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "end_time", PROPERTY_HINT_RANGE, "0,3600,0.01,or_greater,suffix:s"), "set_end_time", "get_end_time");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "frames_per_peak", PROPERTY_HINT_RANGE, "1,4096,1,or_greater"), "set_frames_per_peak", "get_frames_per_peak");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_playhead"), "set_show_playhead", "is_playhead_shown");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "seek_on_click"), "set_seek_on_click", "is_seek_on_click");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "mirror"), "set_mirror", "is_mirror");

	ADD_SIGNAL(MethodInfo("position_clicked", PropertyInfo(Variant::FLOAT, "time")));

	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, AudioWaveform, waveform_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, AudioWaveform, played_color);
	BIND_THEME_ITEM(Theme::DATA_TYPE_COLOR, AudioWaveform, playhead_color);
	BIND_THEME_ITEM_CUSTOM(Theme::DATA_TYPE_STYLEBOX, AudioWaveform, background_style, "background");
}
