/**************************************************************************/
/*  test_clip_recording_options.cpp                                       */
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

TEST_FORCE_LINK(test_clip_recording_options)

#include "core/config/project_settings.h"
#include "scene/resources/clip_recording_options.h"

namespace TestClipRecordingOptions {

// The usage flags of a property as the inspector gets them.
static uint32_t get_usage(const Ref<ClipRecordingOptions> &p_options, const String &p_name) {
	List<PropertyInfo> properties;
	p_options->get_property_list(&properties);
	for (const PropertyInfo &property : properties) {
		if (property.name == p_name) {
			return property.usage;
		}
	}
	return 0;
}

TEST_CASE("[ClipRecording][ClipRecordingOptions] REQ-6: New options have the start values") {
	Ref<ClipRecordingOptions> options;
	options.instantiate();
	CHECK(options->get_format() == ClipRecordingOptions::FORMAT_WEBM);
	CHECK(options->get_frames_per_second() == 0);
	CHECK(options->get_max_height() == 0);
	CHECK(options->get_max_length() == 60.0f);
	CHECK(options->get_quality() == 0.75f);
	CHECK(options->is_record_audio());
}

TEST_CASE("[ClipRecording][ClipRecordingOptions] REQ-6: Every choice can be set, up to its limits") {
	Ref<ClipRecordingOptions> options;
	options.instantiate();
	options->set_format(ClipRecordingOptions::FORMAT_GIF);
	CHECK(options->get_format() == ClipRecordingOptions::FORMAT_GIF);
	for (int value : { 1, 60, 0 }) {
		options->set_frames_per_second(value);
		CHECK(options->get_frames_per_second() == value);
	}
	for (int value : { 16, 4320, 0 }) {
		options->set_max_height(value);
		CHECK(options->get_max_height() == value);
	}
	for (float value : { 1.0f, 3600.0f }) {
		options->set_max_length(value);
		CHECK(options->get_max_length() == value);
	}
	for (float value : { 0.01f, 1.0f }) {
		options->set_quality(value);
		CHECK(options->get_quality() == value);
	}
	options->set_record_audio(false);
	CHECK_FALSE(options->is_record_audio());
}

TEST_CASE("[ClipRecording][ClipRecordingOptions] REQ-6: A GIF hides the quality and the sound, but still saves them") {
	Ref<ClipRecordingOptions> options;
	options.instantiate();
	for (const char *name : { "quality", "record_audio" }) {
		CHECK((get_usage(options, name) & PROPERTY_USAGE_EDITOR) != 0);
	}
	options->set_format(ClipRecordingOptions::FORMAT_GIF);
	for (const char *name : { "quality", "record_audio" }) {
		CHECK((get_usage(options, name) & PROPERTY_USAGE_EDITOR) == 0);
		CHECK((get_usage(options, name) & PROPERTY_USAGE_STORAGE) != 0);
	}
	CHECK((get_usage(options, "max_height") & PROPERTY_USAGE_EDITOR) != 0);
}

TEST_CASE("[ClipRecording][ClipRecordingOptions] REQ-6: Without options the project settings count") {
	CHECK(String(GLOBAL_GET("display/clips/file_name")) == "Clip {year}-{month}-{day} {hour}-{minute}-{second}");

	Ref<ClipRecordingOptions> options = ClipRecordingOptions::create_from_project_settings();
	CHECK(options->get_format() == ClipRecordingOptions::FORMAT_WEBM);
	CHECK(options->get_frames_per_second() == 0);
	CHECK(options->get_max_height() == 0);
	CHECK(options->get_max_length() == 60.0f);
	CHECK(options->get_quality() == 0.75f);
	CHECK(options->is_record_audio());

	ProjectSettings *settings = ProjectSettings::get_singleton();
	settings->set_setting("display/clips/format", 1);
	settings->set_setting("display/clips/frames_per_second", 12);
	settings->set_setting("display/clips/max_height", 270);
	settings->set_setting("display/clips/max_length", 8.0);
	settings->set_setting("display/clips/quality", 0.5);
	settings->set_setting("display/clips/record_audio", false);
	options = ClipRecordingOptions::create_from_project_settings();
	CHECK(options->get_format() == ClipRecordingOptions::FORMAT_GIF);
	CHECK(options->get_frames_per_second() == 12);
	CHECK(options->get_max_height() == 270);
	CHECK(options->get_max_length() == 8.0f);
	CHECK(options->get_quality() == 0.5f);
	CHECK_FALSE(options->is_record_audio());

	settings->set_setting("display/clips/format", 0);
	settings->set_setting("display/clips/frames_per_second", 0);
	settings->set_setting("display/clips/max_height", 0);
	settings->set_setting("display/clips/max_length", 60.0);
	settings->set_setting("display/clips/quality", 0.75);
	settings->set_setting("display/clips/record_audio", true);
}

TEST_CASE("[ClipRecording][ClipRecordingOptions] REQ-19: A wrong value gives an error and changes nothing") {
	Ref<ClipRecordingOptions> options;
	options.instantiate();
	options->set_frames_per_second(12);
	options->set_max_height(270);
	options->set_max_length(8.0f);
	options->set_quality(0.5f);

	ERR_PRINT_OFF;
	for (int value : { 2, -1, 256 }) {
		options->set("format", value);
		CHECK(options->get_format() == ClipRecordingOptions::FORMAT_WEBM);
		options->call("set_format", value);
		CHECK(options->get_format() == ClipRecordingOptions::FORMAT_WEBM);
	}
	for (int value : { -1, 61 }) {
		options->set_frames_per_second(value);
	}
	for (int value : { -1, 1, 15, 4321 }) {
		options->set_max_height(value);
	}
	for (float value : { 0.0f, 0.99f, 3601.0f, float(Math::NaN) }) {
		options->set_max_length(value);
	}
	for (float value : { 0.0f, -1.0f, 1.01f, float(Math::NaN) }) {
		options->set_quality(value);
	}
	ERR_PRINT_ON;

	CHECK(options->get_format() == ClipRecordingOptions::FORMAT_WEBM);
	CHECK(options->get_frames_per_second() == 12);
	CHECK(options->get_max_height() == 270);
	CHECK(options->get_max_length() == 8.0f);
	CHECK(options->get_quality() == 0.5f);
}

} // namespace TestClipRecordingOptions
