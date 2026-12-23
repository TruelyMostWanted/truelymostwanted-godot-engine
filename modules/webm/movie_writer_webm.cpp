/**************************************************************************/
/*  movie_writer_webm.cpp                                                 */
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

#include "movie_writer_webm.h"

#ifdef WEBM_ENCODER_ENABLED

#include "core/config/project_settings.h"

uint32_t MovieWriterWebM::get_audio_mix_rate() const {
	return GLOBAL_GET("editor/movie_writer/mix_rate");
}

AuSE::SpeakerMode MovieWriterWebM::get_audio_speaker_mode() const {
	return AuSE::SPEAKER_MODE_STEREO; // The clip writer has two channels, whatever the project setting says.
}

void MovieWriterWebM::get_supported_extensions(List<String> *r_extensions) const {
	r_extensions->push_back("webm");
}

bool MovieWriterWebM::handles_file(const String &p_path) const {
	return p_path.has_extension("webm");
}

Error MovieWriterWebM::write_begin(const Size2i &p_movie_size, uint32_t p_fps, const String &p_base_path) {
	path = p_base_path.is_relative_path() ? "res://" + p_base_path : p_base_path;
	fps = p_fps;

	ClipWriter::Settings settings;
	settings.size = p_movie_size;
	settings.quality = GLOBAL_GET("editor/movie_writer/video_quality");
	settings.mix_rate = get_audio_mix_rate();
	settings.realtime = false;
	sound.resize(settings.mix_rate / fps); // As many as `MovieWriter` mixes for one picture.
	const Error err = writer.open(path, settings);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Movie Maker cannot write \"%s\": %s.", path, error_names[err]));
	return OK;
}

Error MovieWriterWebM::write_frame(const Ref<Image> &p_image, const int32_t *p_audio_data) {
	if (!writer.is_open()) {
		return ERR_UNCONFIGURED; // The error that ended the file is printed already.
	}

	for (uint32_t i = 0; i < sound.size(); i++) {
		sound[i] = AudioFrame(p_audio_data[i * 2] / 2147483648.0f, p_audio_data[i * 2 + 1] / 2147483648.0f);
	}
	Error err = writer.add_audio(sound.ptr(), sound.size());
	if (err == OK) {
		err = writer.add_picture({ p_image, _get_time_usec() });
	}
	frame_count++;
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Movie Maker cannot write \"%s\": %s.", path, error_names[err]));
	return OK;
}

void MovieWriterWebM::write_end() {
	if (writer.is_open()) {
		const Error err = writer.close(_get_time_usec());
		ERR_FAIL_COND_MSG(err != OK, vformat("Movie Maker cannot write \"%s\": %s.", path, error_names[err]));
	}
}

#endif // WEBM_ENCODER_ENABLED
