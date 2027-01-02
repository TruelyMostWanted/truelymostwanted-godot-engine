/**************************************************************************/
/*  audio_waveform.h                                                      */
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

#include "scene/audio/audio_waveform_data.h"
#include "scene/gui/control.h"

class StyleBox;

// Draws the waveform of an AudioStream or of the stream of an AudioStreamPlayer (2D, 3D).
// The player wins when both are set (#749).
class AudioWaveform : public Control {
	GDCLASS(AudioWaveform, Control);

	Ref<AudioStream> stream;
	NodePath player;
	float start_time = 0.0;
	float end_time = 0.0;
	int frames_per_peak = 20;
	bool show_playhead = true;
	bool seek_on_click = true;
	bool mirror = false;

	Ref<AudioWaveformData> waveform_data;
	float drawn_position = -1.0;
	// Smallest and largest peak of each column. Valid for this window of time and number of finished peaks.
	LocalVector<int8_t> column_peaks;
	float column_from = 0.0;
	float column_to = 0.0;
	uint32_t column_published = 0;

	struct ThemeCache {
		Color waveform_color;
		Color played_color;
		Color playhead_color;
		Ref<StyleBox> background_style;
	} theme_cache;

	Node *_get_player_node() const;
	Ref<AudioStream> _get_source_stream() const;
	float _get_player_position() const;
	void _seek_player(float p_time) const;
	void _update_data();
	void _data_generated();
	void _get_time_window(float &r_from, float &r_to) const;
	Rect2 _get_waveform_rect() const;
	void _draw_waveform();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	PackedStringArray get_configuration_warnings() const override;

	void set_stream(const Ref<AudioStream> &p_stream);
	Ref<AudioStream> get_stream() const;

	void set_player(const NodePath &p_player);
	NodePath get_player() const;

	void set_start_time(float p_time);
	float get_start_time() const;

	void set_end_time(float p_time);
	float get_end_time() const;

	void set_frames_per_peak(int p_frames);
	int get_frames_per_peak() const;

	void set_show_playhead(bool p_show);
	bool is_playhead_shown() const;

	void set_seek_on_click(bool p_seek);
	bool is_seek_on_click() const;

	void set_mirror(bool p_mirror);
	bool is_mirror() const;

	// C++ only (tests, editor code).
	Ref<AudioWaveformData> get_data() const;
	float get_time_at_position(float p_x) const;
};
