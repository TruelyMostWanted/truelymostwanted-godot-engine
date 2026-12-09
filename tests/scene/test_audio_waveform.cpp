/**************************************************************************/
/*  test_audio_waveform.cpp                                               */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_audio_waveform)

#include "core/input/input_event.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/audio/audio_waveform_data.h"
#include "scene/gui/audio_waveform.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_generator.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/audio/audio_waveform_texture.h"
#include "scene/resources/style_box.h"
#include "servers/audio/audio_server.h"
#include "tests/signal_watcher.h"

namespace TestAudioWaveform {

// Mono PCM16 at the mix rate: the first half is silent, the second half a constant 0.5.
Ref<AudioStreamWAV> make_half_loud_stream(float p_seconds) {
	const int rate = int(AudioServer::get_singleton()->get_mix_rate());
	const int frames = int(rate * p_seconds);
	PackedByteArray bytes;
	bytes.resize(frames * 2);
	for (int i = 0; i < frames; i++) {
		const int16_t sample = i < frames / 2 ? 0 : 16384;
		bytes.write[i * 2 + 0] = uint8_t(sample & 0xFF);
		bytes.write[i * 2 + 1] = uint8_t((sample >> 8) & 0xFF);
	}
	Ref<AudioStreamWAV> stream;
	stream.instantiate();
	stream->set_format(AudioStreamWAV::FORMAT_16_BITS);
	stream->set_mix_rate(rate);
	stream->set_stereo(false);
	stream->set_data(bytes);
	return stream;
}

// Waits for the worker task (at most 10 s), then runs the deferred `generated` emission.
bool wait_until_ready(const Ref<AudioWaveformData> &p_data) {
	const uint64_t until = OS::get_singleton()->get_ticks_msec() + 10000;
	while (!p_data->is_ready() && OS::get_singleton()->get_ticks_msec() < until) {
		OS::get_singleton()->delay_usec(1000);
	}
	MessageQueue::get_singleton()->flush();
	return p_data->is_ready();
}

TEST_CASE("[Audio][AudioWaveformData] Invalid arguments give null") {
	ERR_PRINT_OFF;
	CHECK(AudioWaveformData::create(Ref<AudioStream>()).is_null());
	CHECK(AudioWaveformData::create(make_half_loud_stream(0.1), 0).is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[Audio][AudioWaveformData] A stream without a length is ready at once with no peaks") {
	Ref<AudioStreamGenerator> generator;
	generator.instantiate();
	const Ref<AudioWaveformData> data = AudioWaveformData::create(generator);
	REQUIRE(data.is_valid());
	CHECK(data->is_ready());
	CHECK(data->get_length() == 0.0);
	CHECK(data->get_min(0.0, 1.0) == 0.0);
	CHECK(data->get_max(0.0, 1.0) == 0.0);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[Audio][AudioWaveformData] Peaks follow the samples and generated is emitted") {
	const Ref<AudioStreamWAV> stream = make_half_loud_stream(1.0);
	const Ref<AudioWaveformData> data = AudioWaveformData::create(stream, 20);
	REQUIRE(data.is_valid());
	SIGNAL_WATCH(data.ptr(), "generated");
	REQUIRE(wait_until_ready(data));
	Array no_args;
	no_args.push_back(Array());
	SIGNAL_CHECK("generated", no_args);
	SIGNAL_UNWATCH(data.ptr(), "generated");

	CHECK(data->get_length() == doctest::Approx(1.0));
	CHECK(data->get_max(0.05, 0.4) == doctest::Approx(0.0).epsilon(0.02));
	CHECK(data->get_min(0.05, 0.4) == doctest::Approx(0.0).epsilon(0.02));
	CHECK(data->get_max(0.6, 0.95) == doctest::Approx(0.5).epsilon(0.02));
	CHECK(data->get_min(0.6, 0.95) == doctest::Approx(0.5).epsilon(0.02));
	CHECK(data->get_max(0.0, 1.0) == doctest::Approx(0.5).epsilon(0.02));
}

TEST_CASE("[Audio][AudioWaveformData] Dropping the data while it generates stops cleanly") {
	Ref<AudioWaveformData> data = AudioWaveformData::create(make_half_loud_stream(5.0), 1);
	REQUIRE(data.is_valid());
	data.unref();
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][Audio][AudioWaveform] The player wins over the stream") {
	AudioWaveform *waveform = memnew(AudioWaveform);
	AudioStreamPlayer *player = memnew(AudioStreamPlayer);
	Window *root = SceneTree::get_singleton()->get_root();
	root->add_child(player);
	root->add_child(waveform);

	const Ref<AudioStreamWAV> own_stream = make_half_loud_stream(0.2);
	const Ref<AudioStreamWAV> player_stream = make_half_loud_stream(0.3);
	waveform->set_stream(own_stream);
	REQUIRE(waveform->get_data().is_valid());
	CHECK(waveform->get_data()->get_stream() == own_stream);

	player->set_stream(player_stream);
	waveform->set_player(waveform->get_path_to(player));
	REQUIRE(waveform->get_data().is_valid());
	CHECK(waveform->get_data()->get_stream() == player_stream);

	// A player without a stream still wins: nothing to draw.
	player->set_stream(Ref<AudioStream>());
	SceneTree::get_singleton()->process(0.016);
	CHECK(waveform->get_data().is_null());

	waveform->set_player(NodePath());
	CHECK(waveform->get_data()->get_stream() == own_stream);

	memdelete(waveform);
	memdelete(player);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][Audio][AudioWaveform] A click emits position_clicked with the time in the window") {
	AudioWaveform *waveform = memnew(AudioWaveform);
	SceneTree::get_singleton()->get_root()->add_child(waveform);
	waveform->add_theme_style_override("background", memnew(StyleBoxEmpty));
	waveform->set_size(Size2(200, 50));
	waveform->set_stream(make_half_loud_stream(2.0));
	REQUIRE(waveform->get_data().is_valid());
	REQUIRE(wait_until_ready(waveform->get_data()));

	CHECK(waveform->get_time_at_position(100) == doctest::Approx(1.0));
	waveform->set_start_time(1.0);
	waveform->set_end_time(1.5);
	CHECK(waveform->get_time_at_position(0) == doctest::Approx(1.0));
	CHECK(waveform->get_time_at_position(200) == doctest::Approx(1.5));

	Ref<InputEventMouseButton> click;
	click.instantiate();
	click->set_button_index(MouseButton::LEFT);
	click->set_pressed(true);
	click->set_position(Vector2(100, 25));
	SIGNAL_WATCH(waveform, "position_clicked");
	waveform->gui_input(click);
	SIGNAL_CHECK("position_clicked", { { 1.25 } });
	SIGNAL_UNWATCH(waveform, "position_clicked");

	memdelete(waveform);
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[SceneTree][Audio][AudioWaveform] No stream: no click signal and no error") {
	AudioWaveform *waveform = memnew(AudioWaveform);
	SceneTree::get_singleton()->get_root()->add_child(waveform);
	waveform->set_size(Size2(200, 50));

	Ref<InputEventMouseButton> click;
	click.instantiate();
	click->set_button_index(MouseButton::LEFT);
	click->set_pressed(true);
	click->set_position(Vector2(10, 10));
	SIGNAL_WATCH(waveform, "position_clicked");
	waveform->gui_input(click);
	SIGNAL_CHECK_FALSE("position_clicked");
	SIGNAL_UNWATCH(waveform, "position_clicked");

	memdelete(waveform);
}

// Runs deferred calls until the texture has an image (at most 10 s).
bool wait_for_image(const Ref<AudioWaveformTexture> &p_texture) {
	const uint64_t until = OS::get_singleton()->get_ticks_msec() + 10000;
	while (OS::get_singleton()->get_ticks_msec() < until) {
		MessageQueue::get_singleton()->flush();
		if (p_texture->get_image().is_valid()) {
			return true;
		}
		OS::get_singleton()->delay_usec(1000);
	}
	return false;
}

// 100 x 101 px, red on opaque black, over the 1 s half-loud stream.
Ref<AudioWaveformTexture> make_texture() {
	Ref<AudioWaveformTexture> texture;
	texture.instantiate();
	texture->set_stream(make_half_loud_stream(1.0));
	texture->set_width(100);
	texture->set_height(101);
	texture->set_color(Color(1, 0, 0));
	texture->set_background_color(Color(0, 0, 0));
	return texture;
}

TEST_CASE("[SceneTree][Audio][AudioWaveformTexture] Size, placeholder and changed when ready") {
	const Ref<AudioWaveformTexture> texture = make_texture();
	SIGNAL_WATCH(texture.ptr(), "changed");
	CHECK(texture->get_image().is_null());
	CHECK(texture->get_rid().is_valid());
	CHECK(texture->get_size() == Size2(100, 101));
	REQUIRE(wait_for_image(texture));
	Array no_args;
	no_args.push_back(Array());
	SIGNAL_CHECK("changed", no_args);
	SIGNAL_UNWATCH(texture.ptr(), "changed");
	CHECK(texture->get_image()->get_size() == Size2i(100, 101));

	ERR_PRINT_OFF;
	texture->set_width(0);
	texture->set_height(-1);
	texture->set_start_time(-1.0);
	ERR_PRINT_ON;
	CHECK(texture->get_size() == Size2(100, 101));
	CHECK(texture->get_start_time() == 0.0);
}

TEST_CASE("[SceneTree][Audio][AudioWaveformTexture] Waveform mode draws the peaks") {
	const Ref<AudioWaveformTexture> texture = make_texture();
	REQUIRE(wait_for_image(texture));
	const Ref<Image> image = texture->get_image();
	// Silent first half: the center line only.
	CHECK(image->get_pixel(10, 50) == Color(1, 0, 0));
	CHECK(image->get_pixel(10, 25) == Color(0, 0, 0));
	// Constant 0.5 in the second half: the row at 0.5, not the center.
	CHECK(image->get_pixel(90, 25) == Color(1, 0, 0));
	CHECK(image->get_pixel(90, 50) == Color(0, 0, 0));
}

TEST_CASE("[SceneTree][Audio][AudioWaveformTexture] Volume mode fills up to the RMS") {
	const Ref<AudioWaveformTexture> texture = make_texture();
	texture->set_mode(AudioWaveformTexture::MODE_VOLUME);
	CHECK(texture->get_mode() == AudioWaveformTexture::MODE_VOLUME);
	REQUIRE(wait_for_image(texture));
	const Ref<Image> image = texture->get_image();
	CHECK(image->get_pixel(10, 75) == Color(0, 0, 0));
	CHECK(image->get_pixel(10, 100) == Color(1, 0, 0));
	CHECK(image->get_pixel(90, 75) == Color(1, 0, 0));
	CHECK(image->get_pixel(90, 25) == Color(0, 0, 0));
}

TEST_CASE("[SceneTree][Audio][AudioWaveformTexture] Separate channels draw one band each") {
	const Ref<AudioWaveformTexture> texture = make_texture();
	texture->set_channels(AudioWaveformTexture::CHANNELS_SEPARATE);
	CHECK(texture->get_channels() == AudioWaveformTexture::CHANNELS_SEPARATE);
	REQUIRE(wait_for_image(texture));
	const Ref<Image> image = texture->get_image();
	// Rows 0..49 left, 50..100 right; each band has its own center line.
	CHECK(image->get_pixel(10, 25) == Color(1, 0, 0));
	CHECK(image->get_pixel(10, 75) == Color(1, 0, 0));
	CHECK(image->get_pixel(10, 50) == Color(0, 0, 0));
}

TEST_CASE("[SceneTree][Audio][AudioWaveformTexture] start_time and end_time choose the part") {
	const Ref<AudioWaveformTexture> texture = make_texture();
	texture->set_start_time(0.5);
	texture->set_end_time(1.0);
	REQUIRE(wait_for_image(texture));
	// Only the loud half: the first column shows 0.5 as well.
	CHECK(texture->get_image()->get_pixel(10, 25) == Color(1, 0, 0));
	CHECK(texture->get_image()->get_pixel(10, 50) == Color(0, 0, 0));

	// The range only draws again: the decoded peaks stay.
	texture->set_start_time(0.0);
	texture->set_end_time(0.5);
	MessageQueue::get_singleton()->flush();
	CHECK(texture->get_image()->get_pixel(90, 50) == Color(1, 0, 0));
	CHECK(texture->get_image()->get_pixel(90, 25) == Color(0, 0, 0));
}

TEST_CASE("[SceneTree][Audio][AudioWaveformTexture] No stream or no length: background only, no error") {
	Ref<AudioWaveformTexture> texture;
	texture.instantiate();
	texture->set_width(8);
	texture->set_height(9);
	texture->set_background_color(Color(0, 0, 1));
	REQUIRE(wait_for_image(texture));
	CHECK(texture->get_image()->get_pixel(4, 4) == Color(0, 0, 1));

	Ref<AudioStreamGenerator> generator;
	generator.instantiate();
	texture->set_stream(generator);
	texture->set_mode(AudioWaveformTexture::MODE_VOLUME);
	MessageQueue::get_singleton()->flush();
	MessageQueue::get_singleton()->flush();
	CHECK(texture->get_image()->get_pixel(4, 4) == Color(0, 0, 1));

	texture->set_stream(Ref<AudioStream>());
	CHECK(texture->get_stream().is_null());
	MessageQueue::get_singleton()->flush();
	CHECK(texture->get_image()->get_size() == Size2i(8, 9));
}

TEST_CASE("[SceneTree][Audio][AudioWaveformTexture] Only the settings are stored") {
	Ref<AudioWaveformTexture> texture;
	texture.instantiate();
	List<PropertyInfo> properties;
	texture->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.usage & PROPERTY_USAGE_STORAGE) {
			CHECK_MESSAGE(property.name != "image", "The image must not be saved.");
			CHECK_MESSAGE(property.type != Variant::PACKED_BYTE_ARRAY, "No pixel data may be saved.");
		}
	}
	texture.unref();
	MessageQueue::get_singleton()->flush();
}

} // namespace TestAudioWaveform
