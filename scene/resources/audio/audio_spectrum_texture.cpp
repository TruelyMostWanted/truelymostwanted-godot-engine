/**************************************************************************/
/*  audio_spectrum_texture.cpp                                            */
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

#include "audio_spectrum_texture.h"

#include "core/config/engine.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/scene_string_names.h"
#include "servers/audio/audio_server.h"
#include "servers/rendering/rendering_server.h"

AudioSpectrumTexture::AudioSpectrumTexture() {
	bus = SceneStringName(Master);
	_clear_levels();

	if (Engine::get_singleton()->is_editor_hint() && AudioServer::get_singleton()) {
		// The inspector lists the buses.
		AudioServer::get_singleton()->connect("bus_layout_changed", callable_mp((Object *)this, &Object::notify_property_list_changed));
		AudioServer::get_singleton()->connect("bus_renamed", callable_mp((Object *)this, &Object::notify_property_list_changed).unbind(3));
	}
}

AudioSpectrumTexture::~AudioSpectrumTexture() {
	if (texture.is_valid()) {
		ERR_FAIL_NULL(RenderingServer::get_singleton());
		RS::get_singleton()->free_rid(texture);
	}
}

void AudioSpectrumTexture::_clear_levels() {
	const uint16_t silence = Math::make_half_float(mode == MODE_WAVEFORM ? 0.5f : 0.0f);
	const uint16_t opaque = Math::make_half_float(1.0f);
	levels.resize(width);
	for (AudioSpectrumPixel &pixel : levels) {
		pixel.both = silence;
		pixel.left = silence;
		pixel.right = silence;
		pixel.alpha = opaque;
	}

	if (texture.is_valid()) {
		RID new_texture = RS::get_singleton()->texture_2d_create(get_image());
		RS::get_singleton()->texture_replace(texture, new_texture);
		RS::get_singleton()->texture_set_path(texture, get_path());
	}
}

void AudioSpectrumTexture::set_bus(const StringName &p_bus) {
	if (bus == p_bus) {
		return;
	}
	bus = p_bus;
	emit_changed();
}

StringName AudioSpectrumTexture::get_bus() const {
	return bus;
}

void AudioSpectrumTexture::set_mode(DataMode p_mode) {
	ERR_FAIL_COND_MSG(p_mode != MODE_SPECTRUM && p_mode != MODE_WAVEFORM, "The mode must be MODE_SPECTRUM or MODE_WAVEFORM.");
	if (mode == p_mode) {
		return;
	}
	mode = p_mode;
	_clear_levels();
	notify_property_list_changed();
	emit_changed();
}

AudioSpectrumTexture::DataMode AudioSpectrumTexture::get_mode() const {
	return mode;
}

void AudioSpectrumTexture::set_width(int p_width) {
	ERR_FAIL_COND_MSG(p_width < 1 || p_width > 4096, "The width must be between 1 and 4096.");
	if (width == p_width) {
		return;
	}
	width = p_width;
	_clear_levels();
	emit_changed();
}

int AudioSpectrumTexture::get_width() const {
	return width;
}

void AudioSpectrumTexture::set_fft_size(AudioEffectSpectrumAnalyzer::FFTSize p_fft_size) {
	ERR_FAIL_INDEX_MSG(int(p_fft_size), int(AudioEffectSpectrumAnalyzer::FFT_SIZE_MAX), "The FFT size must be a value from FFT_SIZE_256 to FFT_SIZE_4096.");
	if (fft_size == p_fft_size) {
		return;
	}
	fft_size = p_fft_size;
	emit_changed();
}

AudioEffectSpectrumAnalyzer::FFTSize AudioSpectrumTexture::get_fft_size() const {
	return fft_size;
}

void AudioSpectrumTexture::set_min_frequency(float p_frequency) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_frequency) || p_frequency < 1.0f, "The minimum frequency must be 1 or more.");
	if (min_frequency == p_frequency) {
		return;
	}
	min_frequency = p_frequency;
	emit_changed();
}

float AudioSpectrumTexture::get_min_frequency() const {
	return min_frequency;
}

void AudioSpectrumTexture::set_max_frequency(float p_frequency) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_frequency) || p_frequency < 1.0f, "The maximum frequency must be 1 or more.");
	if (max_frequency == p_frequency) {
		return;
	}
	max_frequency = p_frequency;
	emit_changed();
}

float AudioSpectrumTexture::get_max_frequency() const {
	return max_frequency;
}

void AudioSpectrumTexture::set_min_db(float p_db) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_db), "The minimum loudness must be a number.");
	if (min_db == p_db) {
		return;
	}
	min_db = p_db;
	emit_changed();
}

float AudioSpectrumTexture::get_min_db() const {
	return min_db;
}

void AudioSpectrumTexture::set_max_db(float p_db) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_db), "The maximum loudness must be a number.");
	if (max_db == p_db) {
		return;
	}
	max_db = p_db;
	emit_changed();
}

float AudioSpectrumTexture::get_max_db() const {
	return max_db;
}

void AudioSpectrumTexture::set_rise_time(float p_time) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_time) || p_time < 0.0f, "The rise time must be 0 or more.");
	if (rise_time == p_time) {
		return;
	}
	rise_time = p_time;
	emit_changed();
}

float AudioSpectrumTexture::get_rise_time() const {
	return rise_time;
}

void AudioSpectrumTexture::set_fall_time(float p_time) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_time) || p_time < 0.0f, "The fall time must be 0 or more.");
	if (fall_time == p_time) {
		return;
	}
	fall_time = p_time;
	emit_changed();
}

float AudioSpectrumTexture::get_fall_time() const {
	return fall_time;
}

void AudioSpectrumTexture::set_waveform_length(float p_length) {
	ERR_FAIL_COND_MSG(!Math::is_finite(p_length) || p_length < 0.001f || p_length > 0.2f, "The waveform length must be between 0.001 and 0.2.");
	if (waveform_length == p_length) {
		return;
	}
	waveform_length = p_length;
	emit_changed();
}

float AudioSpectrumTexture::get_waveform_length() const {
	return waveform_length;
}

RID AudioSpectrumTexture::get_rid() const {
	if (!texture.is_valid()) {
		texture = RS::get_singleton()->texture_2d_create(get_image());
		RS::get_singleton()->texture_set_path(texture, get_path());
	}
	return texture;
}

Ref<Image> AudioSpectrumTexture::get_image() const {
	Vector<uint8_t> pixels;
	pixels.resize(levels.size() * sizeof(AudioSpectrumPixel));
	memcpy(pixels.ptrw(), levels.ptr(), pixels.size());
	return Image::create_from_data(width, 1, false, Image::FORMAT_RGBAH, pixels);
}

void AudioSpectrumTexture::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "bus") {
		const AudioServer *audio_server = AudioServer::get_singleton();
		String options;
		for (int i = 0; audio_server && i < audio_server->get_bus_count(); i++) {
			if (i > 0) {
				options += ",";
			}
			options += audio_server->get_bus_name(i);
		}
		p_property.hint_string = options;
	} else if (p_property.name == "waveform_length") {
		if (mode != MODE_WAVEFORM) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
	} else if (p_property.name == "fft_size" || p_property.name == "min_frequency" || p_property.name == "max_frequency" || p_property.name == "min_db" || p_property.name == "max_db" || p_property.name == "rise_time" || p_property.name == "fall_time") {
		if (mode != MODE_SPECTRUM) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
	}
}

void AudioSpectrumTexture::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_bus", "value"), &AudioSpectrumTexture::set_bus);
	ClassDB::bind_method(D_METHOD("get_bus"), &AudioSpectrumTexture::get_bus);
	ClassDB::bind_method(D_METHOD("set_mode", "value"), &AudioSpectrumTexture::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &AudioSpectrumTexture::get_mode);
	ClassDB::bind_method(D_METHOD("set_width", "value"), &AudioSpectrumTexture::set_width);
	// The `get_width()` method is already exposed by the parent class Texture2D.
	ClassDB::bind_method(D_METHOD("set_fft_size", "value"), &AudioSpectrumTexture::set_fft_size);
	ClassDB::bind_method(D_METHOD("get_fft_size"), &AudioSpectrumTexture::get_fft_size);
	ClassDB::bind_method(D_METHOD("set_min_frequency", "value"), &AudioSpectrumTexture::set_min_frequency);
	ClassDB::bind_method(D_METHOD("get_min_frequency"), &AudioSpectrumTexture::get_min_frequency);
	ClassDB::bind_method(D_METHOD("set_max_frequency", "value"), &AudioSpectrumTexture::set_max_frequency);
	ClassDB::bind_method(D_METHOD("get_max_frequency"), &AudioSpectrumTexture::get_max_frequency);
	ClassDB::bind_method(D_METHOD("set_min_db", "value"), &AudioSpectrumTexture::set_min_db);
	ClassDB::bind_method(D_METHOD("get_min_db"), &AudioSpectrumTexture::get_min_db);
	ClassDB::bind_method(D_METHOD("set_max_db", "value"), &AudioSpectrumTexture::set_max_db);
	ClassDB::bind_method(D_METHOD("get_max_db"), &AudioSpectrumTexture::get_max_db);
	ClassDB::bind_method(D_METHOD("set_rise_time", "value"), &AudioSpectrumTexture::set_rise_time);
	ClassDB::bind_method(D_METHOD("get_rise_time"), &AudioSpectrumTexture::get_rise_time);
	ClassDB::bind_method(D_METHOD("set_fall_time", "value"), &AudioSpectrumTexture::set_fall_time);
	ClassDB::bind_method(D_METHOD("get_fall_time"), &AudioSpectrumTexture::get_fall_time);
	ClassDB::bind_method(D_METHOD("set_waveform_length", "value"), &AudioSpectrumTexture::set_waveform_length);
	ClassDB::bind_method(D_METHOD("get_waveform_length"), &AudioSpectrumTexture::get_waveform_length);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "Spectrum,Waveform"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "bus", PROPERTY_HINT_ENUM, ""), "set_bus", "get_bus");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "width", PROPERTY_HINT_RANGE, "1,4096,1,suffix:px"), "set_width", "get_width");

	ADD_GROUP("Spectrum", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "fft_size", PROPERTY_HINT_ENUM, "256,512,1024,2048,4096"), "set_fft_size", "get_fft_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_frequency", PROPERTY_HINT_RANGE, "1,24000,1,or_greater,exp,suffix:Hz"), "set_min_frequency", "get_min_frequency");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_frequency", PROPERTY_HINT_RANGE, "1,24000,1,or_greater,exp,suffix:Hz"), "set_max_frequency", "get_max_frequency");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_db", PROPERTY_HINT_RANGE, "-100,0,0.1,or_less,or_greater,suffix:dB"), "set_min_db", "get_min_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_db", PROPERTY_HINT_RANGE, "-100,0,0.1,or_less,or_greater,suffix:dB"), "set_max_db", "get_max_db");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rise_time", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater,suffix:s"), "set_rise_time", "get_rise_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fall_time", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater,suffix:s"), "set_fall_time", "get_fall_time");

	ADD_GROUP("Waveform", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "waveform_length", PROPERTY_HINT_RANGE, "0.001,0.2,0.001,suffix:s"), "set_waveform_length", "get_waveform_length");

	BIND_ENUM_CONSTANT(MODE_SPECTRUM);
	BIND_ENUM_CONSTANT(MODE_WAVEFORM);
}
