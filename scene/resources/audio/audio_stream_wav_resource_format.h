/**************************************************************************/
/*  audio_stream_wav_resource_format.h                                    */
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

#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"

// Loads WAV files that have no import (for example from `user://`, a mod folder or an absolute path) as
// `AudioStreamWAV` at runtime, with the default options of `AudioStreamWAV::load_from_buffer()`. Paths that the
// importer handles (a `.import` file whose importer is not `keep` or `skip`) are left to `ResourceFormatImporter`.
class ResourceFormatLoaderAudioStreamWAV : public ResourceFormatLoader {
	GDSOFTCLASS(ResourceFormatLoaderAudioStreamWAV, ResourceFormatLoader);

public:
	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override;
	// Narrows the extension list: imported paths are not recognized, so the importer keeps precedence.
	// The loader still recognizes paths by extension only, so it stays in ResourceLoader's extension index.
	virtual bool recognize_path(const String &p_path, const String &p_for_type = String()) const override;
	virtual bool handles_type(const String &p_type) const override;
	virtual String get_resource_type(const String &p_path) const override;
};

// The same for AIFF files (`.aif`, `.aiff`, `.aifc`). They give an `AudioStreamWAV` too; there is no saver for them.
class ResourceFormatLoaderAudioStreamAIFF : public ResourceFormatLoader {
	GDSOFTCLASS(ResourceFormatLoaderAudioStreamAIFF, ResourceFormatLoader);

public:
	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override;
	virtual bool recognize_path(const String &p_path, const String &p_for_type = String()) const override;
	virtual bool handles_type(const String &p_type) const override;
	virtual String get_resource_type(const String &p_path) const override;
};

// Writes an `AudioStreamWAV` to a `.wav` file through `AudioStreamWAV::save_to_wav()`: 8-bit and 16-bit PCM as they are,
// IMA ADPCM and QOA decoded to 16-bit PCM, the loop in a `smpl` chunk and the tags in a `LIST/INFO` chunk (#752).
class ResourceFormatSaverAudioStreamWAV : public ResourceFormatSaver {
	GDSOFTCLASS(ResourceFormatSaverAudioStreamWAV, ResourceFormatSaver);

public:
	virtual Error save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags = 0) override;
	// `wav` for every AudioStreamWAV, for save dialogs.
	virtual void get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const override;
	virtual bool recognize(const Ref<Resource> &p_resource) const override;
	// Every `.wav` path, so that `save()` can explain why a stream cannot be written (an empty stream).
	virtual bool recognize_path(const Ref<Resource> &p_resource, const String &p_path) const override;
};

namespace AudioStreamWAVResourceFormat {

// True if `p_path` has a `.import` file whose importer imports it (anything but `keep` and `skip`).
// Such paths are loaded by `ResourceFormatImporter`.
bool is_imported_path(const String &p_path);

} // namespace AudioStreamWAVResourceFormat
