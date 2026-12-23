/**************************************************************************/
/*  clip_writer.cpp                                                       */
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

#include "clip_writer.h"

#include "core/io/dir_access.h"

ClipWriter::FormatInfo ClipWriter::formats[ClipWriter::FORMAT_MAX];

void ClipWriter::add_format(Format p_format, const char *p_extension, CreateFunc p_create) {
	ERR_FAIL_INDEX(p_format, FORMAT_MAX);
	ERR_FAIL_NULL(p_extension);
	ERR_FAIL_NULL(p_create);
	formats[p_format].extension = p_extension;
	formats[p_format].create = p_create;
}

bool ClipWriter::has_format(Format p_format) {
	ERR_FAIL_INDEX_V(p_format, FORMAT_MAX, false);
	return formats[p_format].create != nullptr;
}

String ClipWriter::get_format_extension(Format p_format) {
	return has_format(p_format) ? String(formats[p_format].extension) : String();
}

ClipWriter::Format ClipWriter::find_format_for_file(const String &p_path) {
	const String extension = p_path.get_extension().to_lower();
	for (int i = 0; i < FORMAT_MAX; i++) {
		if (formats[i].create && extension == formats[i].extension) {
			return Format(i);
		}
	}
	return FORMAT_MAX;
}

ClipWriter *ClipWriter::create(Format p_format) {
	return has_format(p_format) ? formats[p_format].create() : nullptr;
}

void ClipWriter::_remove_part() {
	if (file.is_valid()) {
		file.unref(); // Windows removes only closed files.
		DirAccess::remove_absolute(path + PART_SUFFIX);
	}
}

// Ends the clip if a step failed.
Error ClipWriter::_check(Error p_error) {
	if (p_error != OK) {
		error = p_error;
		state = STATE_ENDED;
		_remove_part();
	}
	return p_error;
}

Error ClipWriter::store_data(const uint8_t *p_data, uint64_t p_size) {
	if (file->store_buffer(p_data, p_size)) {
		return OK;
	}
	const Error write_error = file->get_write_error(ERR_FILE_CANT_WRITE);
	return write_error != OK ? write_error : ERR_FILE_CANT_WRITE;
}

Error ClipWriter::open(const String &p_path, const Settings &p_settings) {
	ERR_FAIL_COND_V_MSG(state != STATE_NEW, ERR_ALREADY_IN_USE, "A clip writer writes only one file.");
	ERR_FAIL_COND_V(p_path.is_empty(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_settings.size.width <= 0 || p_settings.size.height <= 0, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_settings.mix_rate < 0, ERR_INVALID_PARAMETER);

	path = p_path;
	settings = p_settings;
	state = STATE_OPEN;
	Error open_error = OK;
	// Not `WRITE`: in the editor that writes to a second temporary file.
	file = FileAccess::open(path + PART_SUFFIX, FileAccess::WRITE_READ, &open_error);
	if (file.is_null()) {
		return _check(open_error != OK ? open_error : ERR_FILE_CANT_OPEN);
	}
	return _check(write_begin());
}

Error ClipWriter::add_picture(const ClipPicture &p_picture) {
	if (error != OK) {
		return error;
	}
	ERR_FAIL_COND_V(state != STATE_OPEN, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V(p_picture.image.is_null() || p_picture.image->is_compressed(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(p_picture.image->get_size() != settings.size, ERR_INVALID_PARAMETER, "Every picture of a clip needs the size of the clip.");
	ERR_FAIL_COND_V_MSG(p_picture.time_usec < last_time_usec, ERR_INVALID_PARAMETER, "A picture of a clip cannot be earlier than the one before.");

	last_time_usec = p_picture.time_usec;
	picture_count++;
	return _check(write_picture(p_picture));
}

Error ClipWriter::add_audio(const AudioFrame *p_frames, int p_frame_count) {
	if (error != OK) {
		return error;
	}
	ERR_FAIL_COND_V(state != STATE_OPEN, ERR_UNCONFIGURED);
	ERR_FAIL_COND_V(p_frame_count < 0 || (p_frame_count > 0 && !p_frames), ERR_INVALID_PARAMETER);
	if (p_frame_count == 0 || settings.mix_rate == 0) {
		return OK;
	}
	return _check(write_audio(p_frames, p_frame_count));
}

Error ClipWriter::close(uint64_t p_end_usec) {
	if (error != OK) {
		return error;
	}
	ERR_FAIL_COND_V(state != STATE_OPEN, ERR_UNCONFIGURED);
	if (picture_count == 0) {
		return _check(ERR_INVALID_DATA); // A clip without a picture is no clip.
	}
	if (_check(write_end(MAX(p_end_usec, last_time_usec))) != OK) {
		return error;
	}

	// The last bytes are still in memory, and `flush()` does not tell whether they were written. Writing nothing does.
	const uint8_t nothing = 0;
	file->flush();
	file->store_buffer(&nothing, 0);
	if (_check(file->get_write_error(ERR_FILE_CANT_WRITE)) != OK) {
		return error;
	}

	file.unref();
	const String part = path + PART_SUFFIX;
	Ref<DirAccess> dir = DirAccess::create_for_path(path);
	const Error replace_error = dir.is_valid() ? dir->replace_file(part, path) : ERR_CANT_CREATE;
	if (replace_error != OK) {
		DirAccess::remove_absolute(part);
		return _check(FileAccess::get_replace_error(path, replace_error));
	}
	state = STATE_ENDED;
	return OK;
}

void ClipWriter::cancel() {
	if (state == STATE_OPEN) {
		state = STATE_ENDED;
		_remove_part();
	}
}

ClipWriter::~ClipWriter() {
	cancel();
}
