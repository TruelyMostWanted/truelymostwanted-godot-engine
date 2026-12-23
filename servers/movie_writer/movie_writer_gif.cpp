/**************************************************************************/
/*  movie_writer_gif.cpp                                                  */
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

#include "movie_writer_gif.h"

#include "core/config/project_settings.h"

// Movie Maker mixes the sound for every format, a GIF just does not use it.
uint32_t MovieWriterGIF::get_audio_mix_rate() const {
	return GLOBAL_GET("editor/movie_writer/mix_rate");
}

AuSE::SpeakerMode MovieWriterGIF::get_audio_speaker_mode() const {
	return AuSE::SPEAKER_MODE_STEREO;
}

void MovieWriterGIF::get_supported_extensions(List<String> *r_extensions) const {
	r_extensions->push_back("gif");
}

bool MovieWriterGIF::handles_file(const String &p_path) const {
	return p_path.has_extension("gif");
}

Error MovieWriterGIF::write_begin(const Size2i &p_movie_size, uint32_t p_fps, const String &p_base_path) {
	path = p_base_path.is_relative_path() ? "res://" + p_base_path : p_base_path;
	movie_fps = p_fps;
	gif_fps = CLAMP(int(GLOBAL_GET("editor/movie_writer/gif/fps")), 1, 50);

	size = p_movie_size;
	const int max_height = CLAMP(int(GLOBAL_GET("editor/movie_writer/gif/max_height")), 16, 4320);
	if (size.height > max_height) {
		size.width = MAX(1, int(Math::round(double(size.width) * max_height / size.height)));
		size.height = max_height;
	}

	ClipWriter::Settings settings;
	settings.size = size;
	settings.realtime = false;
	const Error err = writer.open(path, settings);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Movie Maker cannot write \"%s\": %s.", path, error_names[err]));
	return OK;
}

Error MovieWriterGIF::write_frame(const Ref<Image> &p_image, const int32_t *p_audio_data) {
	if (!writer.is_open()) {
		return ERR_UNCONFIGURED; // The error that ended the file is printed already.
	}

	Error err = OK;
	const uint64_t picture = frame_count * gif_fps / movie_fps;
	if (picture >= next_picture) {
		next_picture = picture + 1;
		Ref<Image> image = p_image;
		if (image->get_size() != size) {
			image = image->duplicate();
			image->resize(size.width, size.height, Image::INTERPOLATE_LANCZOS);
		}
		err = writer.add_picture({ image, _get_time_usec() });
	}
	frame_count++;
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Movie Maker cannot write \"%s\": %s.", path, error_names[err]));
	return OK;
}

void MovieWriterGIF::write_end() {
	if (writer.is_open()) {
		const Error err = writer.close(_get_time_usec());
		ERR_FAIL_COND_MSG(err != OK, vformat("Movie Maker cannot write \"%s\": %s.", path, error_names[err]));
	}
}
