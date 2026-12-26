/**************************************************************************/
/*  clip_recording_options.h                                              */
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

#include "core/io/resource.h"
#include "core/variant/binder_common.h"

// The choices for one clip of `ClipRecorderServer`. The project settings `display/clips/*` hold the same choices for
// clips without options of their own.
class ClipRecordingOptions : public Resource {
	GDCLASS(ClipRecordingOptions, Resource);

public:
	enum Format { // Not `uint8_t`: a script passes any number, and 256 would become 0.
		FORMAT_WEBM,
		FORMAT_GIF,
		FORMAT_MAX,
	};

private:
	float quality = 0.75f;
	float max_length = 60.0f;
	int32_t frames_per_second = 0; // 0: fits the format.
	int32_t max_height = 0; // 0: fits the format.
	uint8_t format = FORMAT_WEBM;
	bool record_audio = true;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	// New options with the values of the project settings. A wrong value there gives an error and keeps its start value.
	static Ref<ClipRecordingOptions> create_from_project_settings();

	void set_format(Format p_value);
	Format get_format() const;
	void set_frames_per_second(int p_value);
	int get_frames_per_second() const;
	void set_max_height(int p_value);
	int get_max_height() const;
	void set_max_length(float p_value);
	float get_max_length() const;
	void set_quality(float p_value);
	float get_quality() const;
	void set_record_audio(bool p_value);
	bool is_record_audio() const;
};

VARIANT_ENUM_CAST(ClipRecordingOptions::Format);
