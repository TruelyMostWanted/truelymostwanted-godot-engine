/**************************************************************************/
/*  clip_recording_options.cpp                                            */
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

#include "clip_recording_options.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

static constexpr int MAX_FRAMES_PER_SECOND = 60;
static constexpr int MIN_CLIP_HEIGHT = 16;
static constexpr int MAX_CLIP_HEIGHT = 4320;
static constexpr float MIN_CLIP_LENGTH = 1.0f;
static constexpr float MAX_CLIP_LENGTH = 3600.0f;
static constexpr float MIN_CLIP_QUALITY = 0.01f;
static constexpr float MAX_CLIP_QUALITY = 1.0f;

static constexpr const char *HINT_FORMAT = "WebM,GIF";
static constexpr const char *HINT_FRAMES_PER_SECOND = "0,60,1";
static constexpr const char *HINT_MAX_HEIGHT = "0,4320,1,suffix:px";
static constexpr const char *HINT_MAX_LENGTH = "1,3600,0.1,hide_control,suffix:s";
static constexpr const char *HINT_QUALITY = "0.01,1,0.01";

Ref<ClipRecordingOptions> ClipRecordingOptions::create_from_project_settings() {
	Ref<ClipRecordingOptions> options;
	options.instantiate();
	const int saved_format = GLOBAL_GET("display/clips/format");
	options->set_format(saved_format >= 0 && saved_format < FORMAT_MAX ? Format(saved_format) : FORMAT_MAX);
	options->set_frames_per_second(GLOBAL_GET("display/clips/frames_per_second"));
	options->set_max_height(GLOBAL_GET("display/clips/max_height"));
	options->set_max_length(GLOBAL_GET("display/clips/max_length"));
	options->set_quality(GLOBAL_GET("display/clips/quality"));
	options->set_record_audio(GLOBAL_GET("display/clips/record_audio"));
	return options;
}

void ClipRecordingOptions::set_format(Format p_value) {
	ERR_FAIL_INDEX_MSG(int(p_value), int(FORMAT_MAX), "The format of a clip must be FORMAT_WEBM or FORMAT_GIF.");
	if (format == p_value) {
		return;
	}
	format = uint8_t(p_value);
	notify_property_list_changed(); // A GIF hides the quality and the sound.
	emit_changed();
}

ClipRecordingOptions::Format ClipRecordingOptions::get_format() const {
	return Format(format);
}

void ClipRecordingOptions::set_frames_per_second(int p_value) {
	ERR_FAIL_COND_MSG(p_value < 0 || p_value > MAX_FRAMES_PER_SECOND, vformat("The pictures per second of a clip must be from 1 to %d, or 0 to fit the format, not %d.", MAX_FRAMES_PER_SECOND, p_value));
	if (frames_per_second == p_value) {
		return;
	}
	frames_per_second = p_value;
	emit_changed();
}

int ClipRecordingOptions::get_frames_per_second() const {
	return frames_per_second;
}

void ClipRecordingOptions::set_max_height(int p_value) {
	ERR_FAIL_COND_MSG(p_value != 0 && (p_value < MIN_CLIP_HEIGHT || p_value > MAX_CLIP_HEIGHT), vformat("The height of a clip must be from %d to %d pixels, or 0 to fit the format, not %d.", MIN_CLIP_HEIGHT, MAX_CLIP_HEIGHT, p_value));
	if (max_height == p_value) {
		return;
	}
	max_height = p_value;
	emit_changed();
}

int ClipRecordingOptions::get_max_height() const {
	return max_height;
}

void ClipRecordingOptions::set_max_length(float p_value) {
	// Written so that NaN is refused, too.
	ERR_FAIL_COND_MSG(!(p_value >= MIN_CLIP_LENGTH && p_value <= MAX_CLIP_LENGTH), vformat("The longest time of a clip must be from 1 to 3600 seconds, not %f.", p_value));
	if (max_length == p_value) {
		return;
	}
	max_length = p_value;
	emit_changed();
}

float ClipRecordingOptions::get_max_length() const {
	return max_length;
}

void ClipRecordingOptions::set_quality(float p_value) {
	// Written so that NaN is refused, too.
	ERR_FAIL_COND_MSG(!(p_value >= MIN_CLIP_QUALITY && p_value <= MAX_CLIP_QUALITY), vformat("The quality of a clip must be from 0.01 to 1, not %f.", p_value));
	if (quality == p_value) {
		return;
	}
	quality = p_value;
	emit_changed();
}

float ClipRecordingOptions::get_quality() const {
	return quality;
}

void ClipRecordingOptions::set_record_audio(bool p_value) {
	if (record_audio == p_value) {
		return;
	}
	record_audio = p_value;
	emit_changed();
}

bool ClipRecordingOptions::is_record_audio() const {
	return record_audio;
}

void ClipRecordingOptions::_validate_property(PropertyInfo &p_property) const {
	if (format == FORMAT_GIF && (p_property.name == "quality" || p_property.name == "record_audio")) {
		p_property.usage &= ~PROPERTY_USAGE_EDITOR; // Hidden values stay saved.
	}
}

void ClipRecordingOptions::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_format", "value"), &ClipRecordingOptions::set_format);
	ClassDB::bind_method(D_METHOD("get_format"), &ClipRecordingOptions::get_format);
	ClassDB::bind_method(D_METHOD("set_frames_per_second", "value"), &ClipRecordingOptions::set_frames_per_second);
	ClassDB::bind_method(D_METHOD("get_frames_per_second"), &ClipRecordingOptions::get_frames_per_second);
	ClassDB::bind_method(D_METHOD("set_max_height", "value"), &ClipRecordingOptions::set_max_height);
	ClassDB::bind_method(D_METHOD("get_max_height"), &ClipRecordingOptions::get_max_height);
	ClassDB::bind_method(D_METHOD("set_max_length", "value"), &ClipRecordingOptions::set_max_length);
	ClassDB::bind_method(D_METHOD("set_max_duration", "value"), &ClipRecordingOptions::set_max_length);
	ClassDB::bind_method(D_METHOD("get_max_length"), &ClipRecordingOptions::get_max_length);
	ClassDB::bind_method(D_METHOD("get_max_duration"), &ClipRecordingOptions::get_max_length);
	ClassDB::bind_method(D_METHOD("set_quality", "value"), &ClipRecordingOptions::set_quality);
	ClassDB::bind_method(D_METHOD("get_quality"), &ClipRecordingOptions::get_quality);
	ClassDB::bind_method(D_METHOD("set_record_audio", "value"), &ClipRecordingOptions::set_record_audio);
	ClassDB::bind_method(D_METHOD("is_record_audio"), &ClipRecordingOptions::is_record_audio);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "format", PROPERTY_HINT_ENUM, HINT_FORMAT), "set_format", "get_format");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "frames_per_second", PROPERTY_HINT_RANGE, HINT_FRAMES_PER_SECOND), "set_frames_per_second", "get_frames_per_second");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_height", PROPERTY_HINT_RANGE, HINT_MAX_HEIGHT), "set_max_height", "get_max_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_duration", PROPERTY_HINT_RANGE, HINT_MAX_LENGTH, PROPERTY_USAGE_EDITOR), "set_max_duration", "get_max_duration");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_length", PROPERTY_HINT_RANGE, HINT_MAX_LENGTH, PROPERTY_USAGE_NO_EDITOR), "set_max_length", "get_max_length"); // The older name, which files hold.
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "quality", PROPERTY_HINT_RANGE, HINT_QUALITY), "set_quality", "get_quality");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "record_audio"), "set_record_audio", "is_record_audio");

	BIND_ENUM_CONSTANT(FORMAT_WEBM);
	BIND_ENUM_CONSTANT(FORMAT_GIF);
	BIND_ENUM_CONSTANT(FORMAT_MAX);

	GLOBAL_DEF(PropertyInfo(Variant::STRING, "display/clips/file_name"), "Clip {year}-{month}-{day} {hour}-{minute}-{second}");
	GLOBAL_DEF(PropertyInfo(Variant::INT, "display/clips/format", PROPERTY_HINT_ENUM, HINT_FORMAT), 0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "display/clips/frames_per_second", PROPERTY_HINT_RANGE, HINT_FRAMES_PER_SECOND), 0);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "display/clips/max_height", PROPERTY_HINT_RANGE, HINT_MAX_HEIGHT), 0);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "display/clips/max_length", PROPERTY_HINT_RANGE, HINT_MAX_LENGTH), 60.0);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "display/clips/quality", PROPERTY_HINT_RANGE, HINT_QUALITY), 0.75);
	GLOBAL_DEF("display/clips/record_audio", true);
}
