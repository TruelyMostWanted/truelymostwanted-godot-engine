/**************************************************************************/
/*  audio_stream_wav_resource_format.cpp                                  */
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

#include "audio_stream_wav_resource_format.h"

#include "core/config/engine.h"
#include "core/io/config_file.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "scene/resources/audio/audio_file_reader_aiff.h"
#include "scene/resources/audio/audio_file_reader_wav.h"
#include "scene/resources/audio/audio_stream_wav.h"

namespace AudioStreamWAVResourceFormat {

bool is_imported_path(const String &p_path) {
	const String import_path = p_path + ".import";
	if (!FileAccess::exists(import_path)) {
		// In the editor, a `res://` file without `.import` is about to be imported (or is read by
		// another importer as a dependency): leave it to the import system.
		return p_path.begins_with("res://") && Engine::get_singleton()->is_editor_hint();
	}
	Ref<ConfigFile> config;
	config.instantiate();
	if (config->load(import_path) != OK) {
		return true; // Unreadable `.import` file: leave the path to the importer, which reports the error.
	}
	const String importer = config->get_value("remap", "importer", String());
	return importer != "keep" && importer != "skip";
}

} // namespace AudioStreamWAVResourceFormat

using namespace AudioStreamWAVResourceFormat;

// ResourceFormatLoaderAudioStreamWAV

Ref<Resource> ResourceFormatLoaderAudioStreamWAV::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	if (r_error) {
		*r_error = ERR_FILE_CANT_OPEN;
	}

	Error err = OK;
	const Vector<uint8_t> data = FileAccess::get_file_as_bytes(p_path, &err);
	ERR_FAIL_COND_V_MSG(err != OK || data.is_empty(), Ref<Resource>(), vformat("Cannot read WAV file: %s.", p_path));

	// Default options of the importer: no compression, loop mode from the file, no trim or normalize.
	Ref<AudioStreamWAV> stream = AudioFileReaderWAV::load_from_buffer(data, Dictionary());
	if (stream.is_null()) {
		if (r_error) {
			*r_error = ERR_FILE_CORRUPT;
		}
		ERR_FAIL_V_MSG(Ref<Resource>(), vformat("Cannot load WAV file: %s.", p_path));
	}

	if (r_progress) {
		*r_progress = 1.0f;
	}
	if (r_error) {
		*r_error = OK;
	}
	return stream;
}

void ResourceFormatLoaderAudioStreamWAV::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("wav");
}

bool ResourceFormatLoaderAudioStreamWAV::recognize_path(const String &p_path, const String &p_for_type) const {
	if (!ResourceFormatLoader::recognize_path(p_path, p_for_type)) {
		return false;
	}
	// Imported WAV files are loaded by ResourceFormatImporter (same rule as the other source formats).
	return !is_imported_path(p_path);
}

bool ResourceFormatLoaderAudioStreamWAV::handles_type(const String &p_type) const {
	return ClassDB::is_parent_class("AudioStreamWAV", p_type);
}

String ResourceFormatLoaderAudioStreamWAV::get_resource_type(const String &p_path) const {
	if (p_path.get_extension().to_lower() != "wav" || is_imported_path(p_path)) {
		return String();
	}
	return "AudioStreamWAV";
}

// ResourceFormatLoaderAudioStreamAIFF

Ref<Resource> ResourceFormatLoaderAudioStreamAIFF::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	if (r_error) {
		*r_error = ERR_FILE_CANT_OPEN;
	}

	Error err = OK;
	const Vector<uint8_t> data = FileAccess::get_file_as_bytes(p_path, &err);
	ERR_FAIL_COND_V_MSG(err != OK, Ref<Resource>(), vformat("Cannot read the AIFF file \"%s\": it cannot be opened.", p_path));

	// The reader prints the message. It refuses WAV data: a wrong ending is a mistake somebody should see.
	const Ref<AudioStreamWAV> stream = AudioFileReaderAIFF::load_from_buffer(data, Dictionary(), p_path);
	if (r_error) {
		*r_error = stream.is_valid() ? OK : ERR_FILE_CORRUPT;
	}
	if (r_progress) {
		*r_progress = 1.0f;
	}
	return stream;
}

void ResourceFormatLoaderAudioStreamAIFF::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("aif");
	p_extensions->push_back("aiff");
	p_extensions->push_back("aifc");
}

bool ResourceFormatLoaderAudioStreamAIFF::recognize_path(const String &p_path, const String &p_for_type) const {
	return ResourceFormatLoader::recognize_path(p_path, p_for_type) && !is_imported_path(p_path);
}

bool ResourceFormatLoaderAudioStreamAIFF::handles_type(const String &p_type) const {
	return ClassDB::is_parent_class("AudioStreamWAV", p_type);
}

String ResourceFormatLoaderAudioStreamAIFF::get_resource_type(const String &p_path) const {
	return AudioFileReaderAIFF::is_aiff_extension(p_path) && !is_imported_path(p_path) ? "AudioStreamWAV" : "";
}

// ResourceFormatSaverAudioStreamWAV

Error ResourceFormatSaverAudioStreamWAV::save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags) {
	Ref<AudioStreamWAV> stream = p_resource;
	ERR_FAIL_COND_V(stream.is_null(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(p_path.get_extension().to_lower() != "wav", ERR_FILE_UNRECOGNIZED, vformat("Cannot save AudioStreamWAV to %s: only .wav files are supported.", p_path));
	// A WAV file without samples cannot be loaded again.
	ERR_FAIL_COND_V_MSG(stream->get_data().is_empty(), ERR_INVALID_DATA, vformat("Cannot save an empty AudioStreamWAV to %s.", p_path));

	return stream->save_to_wav(p_path);
}

void ResourceFormatSaverAudioStreamWAV::get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const {
	if (Object::cast_to<AudioStreamWAV>(*p_resource) != nullptr) {
		p_extensions->push_back("wav");
	}
}

bool ResourceFormatSaverAudioStreamWAV::recognize(const Ref<Resource> &p_resource) const {
	return Object::cast_to<AudioStreamWAV>(*p_resource) != nullptr;
}

bool ResourceFormatSaverAudioStreamWAV::recognize_path(const Ref<Resource> &p_resource, const String &p_path) const {
	return p_path.get_extension().to_lower() == "wav";
}
