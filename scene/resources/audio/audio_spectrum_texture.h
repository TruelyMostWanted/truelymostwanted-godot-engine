/**************************************************************************/
/*  audio_spectrum_texture.h                                              */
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

#include "core/templates/local_vector.h"
#include "scene/resources/texture.h"
#include "servers/audio/effects/audio_effect_spectrum_analyzer.h"

// One pixel of an AudioSpectrumTexture, as it is uploaded: four half floats (`Image::FORMAT_RGBAH`).
struct AudioSpectrumPixel {
	uint16_t both = 0;
	uint16_t left = 0;
	uint16_t right = 0;
	uint16_t alpha = 0;
};

static_assert(sizeof(AudioSpectrumPixel) == 8);

// The sound that plays right now as a row of pixels: a spectrum or a waveform, for shaders.
// Saved: the settings only, never the picture.
class AudioSpectrumTexture : public Texture2D {
	GDCLASS(AudioSpectrumTexture, Texture2D);

public:
	enum DataMode {
		MODE_SPECTRUM,
		MODE_WAVEFORM,
	};

private:
	StringName bus;
	DataMode mode = MODE_SPECTRUM;
	AudioEffectSpectrumAnalyzer::FFTSize fft_size = AudioEffectSpectrumAnalyzer::FFT_SIZE_1024;
	int width = 64;
	float min_frequency = 20.0f;
	float max_frequency = 16000.0f;
	float min_db = -60.0f;
	float max_db = -6.0f;
	float rise_time = 0.05f;
	float fall_time = 0.3f;
	float waveform_length = 0.02f;

	LocalVector<AudioSpectrumPixel> levels; // The picture, `width` pixels.
	mutable RID texture;

	void _clear_levels();

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_bus(const StringName &p_bus);
	StringName get_bus() const;

	void set_mode(DataMode p_mode);
	DataMode get_mode() const;

	void set_width(int p_width);
	virtual int get_width() const override;

	void set_fft_size(AudioEffectSpectrumAnalyzer::FFTSize p_fft_size);
	AudioEffectSpectrumAnalyzer::FFTSize get_fft_size() const;

	void set_min_frequency(float p_frequency);
	float get_min_frequency() const;
	void set_max_frequency(float p_frequency);
	float get_max_frequency() const;

	void set_min_db(float p_db);
	float get_min_db() const;
	void set_max_db(float p_db);
	float get_max_db() const;

	void set_rise_time(float p_time);
	float get_rise_time() const;
	void set_fall_time(float p_time);
	float get_fall_time() const;

	void set_waveform_length(float p_length);
	float get_waveform_length() const;

	virtual int get_height() const override { return 1; }
	virtual bool has_alpha() const override { return false; }
	virtual RID get_rid() const override;
	virtual Ref<Image> get_image() const override;

	AudioSpectrumTexture();
	~AudioSpectrumTexture();
};

VARIANT_ENUM_CAST(AudioSpectrumTexture::DataMode);
