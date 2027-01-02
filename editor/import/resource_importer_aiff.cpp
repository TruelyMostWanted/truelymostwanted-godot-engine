/**************************************************************************/
/*  resource_importer_aiff.cpp                                            */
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

#include "resource_importer_aiff.h"

#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "editor/import/resource_importer_wav.h"
#include "scene/resources/audio/audio_file_reader_aiff.h"
#include "scene/resources/audio/audio_stream_tags.h"
#include "scene/resources/audio/audio_stream_wav.h"

String ResourceImporterAIFF::get_importer_name() const {
	return "aiff";
}

String ResourceImporterAIFF::get_visible_name() const {
	return "AIFF";
}

void ResourceImporterAIFF::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("aif");
	p_extensions->push_back("aiff");
	p_extensions->push_back("aifc");
}

String ResourceImporterAIFF::get_save_extension() const {
	return "sample";
}

String ResourceImporterAIFF::get_resource_type() const {
	return "AudioStreamWAV";
}

bool ResourceImporterAIFF::get_option_visibility(const String &p_path, const String &p_option, const HashMap<StringName, Variant> &p_options) const {
	return wav_importer->get_option_visibility(p_path, p_option, p_options);
}

int ResourceImporterAIFF::get_preset_count() const {
	return 0;
}

String ResourceImporterAIFF::get_preset_name(int p_idx) const {
	return String();
}

void ResourceImporterAIFF::get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset) const {
	wav_importer->get_import_options(p_path, r_options, p_preset);
	for (ImportOption &option : *r_options) {
		if (option.option.name == "edit/loop_mode") {
			option.option.hint_string = option.option.hint_string.replace("WAV", "AIFF"); // "Detect From AIFF".
		}
	}
}

Error ResourceImporterAIFF::import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files, Variant *r_metadata) {
	Dictionary options;
	for (const KeyValue<StringName, Variant> &pair : p_options) {
		options[pair.key] = pair.value;
	}

	Error err = OK;
	const Vector<uint8_t> data = FileAccess::get_file_as_bytes(p_source_file, &err);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("Cannot read the AIFF file \"%s\": it cannot be opened.", p_source_file));

	// The reader prints the message. Unlike AudioStreamWAV::load_from_file() it refuses WAV data in an AIFF file.
	Ref<AudioStreamWAV> sample = AudioFileReaderAIFF::load_from_buffer(data, options, p_source_file);
	if (sample.is_null()) {
		return ERR_FILE_CORRUPT;
	}
	AudioStreamTags::apply_import_options(sample.ptr(), p_source_file, p_options);
	return ResourceSaver::save(sample, p_save_path + "." + get_save_extension());
}

ResourceImporterAIFF::ResourceImporterAIFF() {
	wav_importer.instantiate();
}

ResourceImporterAIFF::~ResourceImporterAIFF() {
}
