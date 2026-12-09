/**************************************************************************/
/*  audio_waveform_texture.cpp                                            */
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

#include "audio_waveform_texture.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

AudioWaveformTexture::AudioWaveformTexture() {
	_queue_update();
}

AudioWaveformTexture::~AudioWaveformTexture() {
	ERR_FAIL_NULL(RenderingServer::get_singleton());
	if (texture.is_valid()) {
		RS::get_singleton()->free_rid(texture);
	}
}

void AudioWaveformTexture::_reset_data() {
	if (data.is_valid()) {
		data->disconnect(SNAME("generated"), callable_mp(this, &AudioWaveformTexture::_data_generated));
		data.unref();
	}
	if (stream.is_valid()) {
		// Decodes in a WorkerThreadPool task; without threads (Web) in slices per frame.
		data = AudioWaveformData::create(stream);
		if (data.is_valid()) {
			data->connect(SNAME("generated"), callable_mp(this, &AudioWaveformTexture::_data_generated));
		}
	}
	_queue_update();
}

void AudioWaveformTexture::_queue_update() {
	if (update_queued) {
		return;
	}
	update_queued = true;
	callable_mp(this, &AudioWaveformTexture::_update_texture).call_deferred();
}

void AudioWaveformTexture::_data_generated() {
	// Draws only if an update waited for the data, so `changed` is emitted once.
	if (waiting_for_data) {
		_queue_update();
	}
}

void AudioWaveformTexture::_update_texture() {
	update_queued = false;
	waiting_for_data = data.is_valid() && !data->is_ready();
	if (waiting_for_data) {
		// The placeholder (or the last image) stays until the peaks are ready.
		return;
	}
	_set_texture_image(_draw_image());
}

static void _color_bytes(const Color &p_color, uint8_t *r_bytes) {
	const uint32_t rgba = p_color.to_rgba32();
	r_bytes[0] = uint8_t((rgba >> 24) & 0xFF);
	r_bytes[1] = uint8_t((rgba >> 16) & 0xFF);
	r_bytes[2] = uint8_t((rgba >> 8) & 0xFF);
	r_bytes[3] = uint8_t(rgba & 0xFF);
}

Ref<Image> AudioWaveformTexture::_draw_image() const {
	uint8_t back[4];
	uint8_t fill[4];
	_color_bytes(background_color, back);
	_color_bytes(background_color.blend(color), fill);

	PackedByteArray pixels;
	pixels.resize(int64_t(width) * height * 4);
	uint8_t *w = pixels.ptrw();
	for (int64_t i = 0; i < int64_t(width) * height; i++) {
		memcpy(w + i * 4, back, 4);
	}

	const float length = data.is_valid() ? data->get_length() : 0.0f;
	const float from = CLAMP(begin_time, 0.0f, length);
	const float to = end_time > 0.0f ? MIN(end_time, length) : length;
	if (data.is_valid() && to > from) {
		const int bands = channels == CHANNELS_SEPARATE ? 2 : 1;
		for (int band = 0; band < bands; band++) {
			const int band_top = height * band / bands;
			const int last = height * (band + 1) / bands - band_top - 1;
			if (last < 0) {
				continue;
			}
			// Mixed: both channels (-1); separate: left on top, right below.
			const int channel = bands == 1 ? -1 : band;
			for (int x = 0; x < width; x++) {
				const float column_from = from + (to - from) * x / width;
				const float column_to = from + (to - from) * (x + 1) / width;
				int y_top = 0;
				int y_bottom = last;
				if (mode == MODE_VOLUME) {
					const float rms = data->get_rms(channel, column_from, column_to);
					y_top = int(Math::round((1.0f - rms) * last));
				} else {
					const float max_value = data->get_channel_max(channel, column_from, column_to);
					const float min_value = data->get_channel_min(channel, column_from, column_to);
					y_top = int(Math::round((1.0f - max_value) * 0.5f * last));
					y_bottom = int(Math::round((1.0f - min_value) * 0.5f * last));
				}
				y_top = CLAMP(y_top, 0, last);
				y_bottom = CLAMP(y_bottom, y_top, last);
				for (int y = y_top; y <= y_bottom; y++) {
					memcpy(w + (int64_t(band_top + y) * width + x) * 4, fill, 4);
				}
			}
		}
	}
	return Image::create_from_data(width, height, false, Image::FORMAT_RGBA8, pixels);
}

void AudioWaveformTexture::_set_texture_image(const Ref<Image> &p_image) {
	image = p_image;
	if (image.is_valid()) {
		if (texture.is_valid()) {
			RID new_texture = RS::get_singleton()->texture_2d_create(image);
			RS::get_singleton()->texture_replace(texture, new_texture);
		} else {
			texture = RS::get_singleton()->texture_2d_create(image);
		}
		RS::get_singleton()->texture_set_path(texture, get_path());
	}
	emit_changed();
}

void AudioWaveformTexture::set_stream(const Ref<AudioStream> &p_stream) {
	if (stream == p_stream) {
		return;
	}
	if (stream.is_valid()) {
		stream->disconnect_changed(callable_mp(this, &AudioWaveformTexture::_reset_data));
	}
	stream = p_stream;
	if (stream.is_valid()) {
		stream->connect_changed(callable_mp(this, &AudioWaveformTexture::_reset_data));
	}
	_reset_data();
}

Ref<AudioStream> AudioWaveformTexture::get_stream() const {
	return stream;
}

void AudioWaveformTexture::set_width(int p_width) {
	ERR_FAIL_COND_MSG(p_width <= 0, "The width must be 1 or more.");
	if (width == p_width) {
		return;
	}
	width = p_width;
	_queue_update();
}

int AudioWaveformTexture::get_width() const {
	return width;
}

void AudioWaveformTexture::set_height(int p_height) {
	ERR_FAIL_COND_MSG(p_height <= 0, "The height must be 1 or more.");
	if (height == p_height) {
		return;
	}
	height = p_height;
	_queue_update();
}

int AudioWaveformTexture::get_height() const {
	return height;
}

void AudioWaveformTexture::set_mode(DrawMode p_mode) {
	ERR_FAIL_INDEX(int(p_mode), 2);
	if (mode == p_mode) {
		return;
	}
	mode = p_mode;
	_queue_update();
}

AudioWaveformTexture::DrawMode AudioWaveformTexture::get_mode() const {
	return mode;
}

void AudioWaveformTexture::set_channels(ChannelLayout p_channels) {
	ERR_FAIL_INDEX(int(p_channels), 2);
	if (channels == p_channels) {
		return;
	}
	channels = p_channels;
	_queue_update();
}

AudioWaveformTexture::ChannelLayout AudioWaveformTexture::get_channels() const {
	return channels;
}

void AudioWaveformTexture::set_color(const Color &p_color) {
	if (color == p_color) {
		return;
	}
	color = p_color;
	_queue_update();
}

Color AudioWaveformTexture::get_color() const {
	return color;
}

void AudioWaveformTexture::set_background_color(const Color &p_color) {
	if (background_color == p_color) {
		return;
	}
	background_color = p_color;
	_queue_update();
}

Color AudioWaveformTexture::get_background_color() const {
	return background_color;
}

void AudioWaveformTexture::set_begin_time(float p_time) {
	ERR_FAIL_COND_MSG(p_time < 0.0f, "begin_time must be 0 or more.");
	if (begin_time == p_time) {
		return;
	}
	begin_time = p_time;
	_queue_update();
}

float AudioWaveformTexture::get_begin_time() const {
	return begin_time;
}

void AudioWaveformTexture::set_end_time(float p_time) {
	ERR_FAIL_COND_MSG(p_time < 0.0f, "end_time must be 0 or more.");
	if (end_time == p_time) {
		return;
	}
	end_time = p_time;
	_queue_update();
}

float AudioWaveformTexture::get_end_time() const {
	return end_time;
}

RID AudioWaveformTexture::get_rid() const {
	if (!texture.is_valid()) {
		texture = RS::get_singleton()->texture_2d_placeholder_create();
	}
	return texture;
}

Ref<Image> AudioWaveformTexture::get_image() const {
	return image;
}

void AudioWaveformTexture::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_stream", "stream"), &AudioWaveformTexture::set_stream);
	ClassDB::bind_method(D_METHOD("get_stream"), &AudioWaveformTexture::get_stream);
	ClassDB::bind_method(D_METHOD("set_width", "width"), &AudioWaveformTexture::set_width);
	ClassDB::bind_method(D_METHOD("set_height", "height"), &AudioWaveformTexture::set_height);
	ClassDB::bind_method(D_METHOD("set_mode", "mode"), &AudioWaveformTexture::set_mode);
	ClassDB::bind_method(D_METHOD("get_mode"), &AudioWaveformTexture::get_mode);
	ClassDB::bind_method(D_METHOD("set_channels", "channels"), &AudioWaveformTexture::set_channels);
	ClassDB::bind_method(D_METHOD("get_channels"), &AudioWaveformTexture::get_channels);
	ClassDB::bind_method(D_METHOD("set_color", "color"), &AudioWaveformTexture::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &AudioWaveformTexture::get_color);
	ClassDB::bind_method(D_METHOD("set_background_color", "color"), &AudioWaveformTexture::set_background_color);
	ClassDB::bind_method(D_METHOD("get_background_color"), &AudioWaveformTexture::get_background_color);
	ClassDB::bind_method(D_METHOD("set_begin_time", "time"), &AudioWaveformTexture::set_begin_time);
	ClassDB::bind_method(D_METHOD("get_begin_time"), &AudioWaveformTexture::get_begin_time);
	ClassDB::bind_method(D_METHOD("set_end_time", "time"), &AudioWaveformTexture::set_end_time);
	ClassDB::bind_method(D_METHOD("get_end_time"), &AudioWaveformTexture::get_end_time);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "stream", PROPERTY_HINT_RESOURCE_TYPE, AudioStream::get_class_static()), "set_stream", "get_stream");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "width", PROPERTY_HINT_RANGE, "1,4096,1,or_greater,suffix:px"), "set_width", "get_width");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "height", PROPERTY_HINT_RANGE, "1,4096,1,or_greater,suffix:px"), "set_height", "get_height");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "mode", PROPERTY_HINT_ENUM, "Waveform,Volume"), "set_mode", "get_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "channels", PROPERTY_HINT_ENUM, "Mixed,Separate"), "set_channels", "get_channels");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "background_color"), "set_background_color", "get_background_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "begin_time", PROPERTY_HINT_RANGE, "0,3600,0.01,or_greater,suffix:s"), "set_begin_time", "get_begin_time");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "end_time", PROPERTY_HINT_RANGE, "0,3600,0.01,or_greater,suffix:s"), "set_end_time", "get_end_time");

	BIND_ENUM_CONSTANT(MODE_WAVEFORM);
	BIND_ENUM_CONSTANT(MODE_VOLUME);
	BIND_ENUM_CONSTANT(CHANNELS_MIXED);
	BIND_ENUM_CONSTANT(CHANNELS_SEPARATE);
}
