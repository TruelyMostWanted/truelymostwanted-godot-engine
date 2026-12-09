/**************************************************************************/
/*  audio_waveform_texture.h                                              */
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
#include "scene/resources/texture.h"

// Draws the waveform of an AudioStream into a texture, like NoiseTexture2D.
// The stream decodes once in the background (AudioWaveformData); size, mode,
// colors and the time range only draw the image again. Saved: the settings only.
class AudioWaveformTexture : public Texture2D {
	GDCLASS(AudioWaveformTexture, Texture2D);

public:
	enum DrawMode {
		MODE_WAVEFORM,
		MODE_VOLUME,
	};

	enum ChannelLayout {
		CHANNELS_MIXED,
		CHANNELS_SEPARATE,
	};

private:
	Ref<AudioStream> stream;
	Ref<AudioWaveformData> data;
	Ref<Image> image;
	mutable RID texture;
	bool update_queued = false;
	bool waiting_for_data = false;

	int width = 512;
	int height = 128;
	DrawMode mode = MODE_WAVEFORM;
	ChannelLayout channels = CHANNELS_MIXED;
	Color color = Color(1, 1, 1);
	Color background_color = Color(0, 0, 0, 0);
	float start_time = 0.0;
	float end_time = 0.0;

	void _reset_data();
	void _queue_update();
	void _data_generated();
	void _update_texture();
	Ref<Image> _draw_image() const;
	void _set_texture_image(const Ref<Image> &p_image);

protected:
	static void _bind_methods();

public:
	void set_stream(const Ref<AudioStream> &p_stream);
	Ref<AudioStream> get_stream() const;

	void set_width(int p_width);
	virtual int get_width() const override;
	void set_height(int p_height);
	virtual int get_height() const override;

	void set_mode(DrawMode p_mode);
	DrawMode get_mode() const;
	void set_channels(ChannelLayout p_channels);
	ChannelLayout get_channels() const;

	void set_color(const Color &p_color);
	Color get_color() const;
	void set_background_color(const Color &p_color);
	Color get_background_color() const;

	void set_start_time(float p_time);
	float get_start_time() const;
	void set_end_time(float p_time);
	float get_end_time() const;

	virtual RID get_rid() const override;
	virtual bool has_alpha() const override { return true; }
	virtual Ref<Image> get_image() const override;

	AudioWaveformTexture();
	~AudioWaveformTexture();
};

VARIANT_ENUM_CAST(AudioWaveformTexture::DrawMode);
VARIANT_ENUM_CAST(AudioWaveformTexture::ChannelLayout);
