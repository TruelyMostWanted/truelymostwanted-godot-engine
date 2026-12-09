/**************************************************************************/
/*  test_resource_own_formats.cpp                                         */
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

TEST_FORCE_LINK(test_resource_own_formats)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "tests/test_utils.h"

namespace TestResourceOwnFormats {

static Ref<Resource> _make(const String &p_class) {
	if (!ClassDB::class_exists(p_class)) {
		return Ref<Resource>();
	}
	return Ref<Resource>(Object::cast_to<Resource>(ClassDB::instantiate(p_class)));
}

static List<String> _extensions(const Ref<Resource> &p_resource) {
	List<String> extensions;
	ResourceSaver::get_recognized_extensions(p_resource, &extensions);
	return extensions;
}

// The class offers exactly the given extensions, never .tres or .res, and a .tres path is refused (#752).
static void _check_class(const String &p_class, const Vector<String> &p_expected) {
	Ref<Resource> resource = _make(p_class);
	if (resource.is_null()) {
		return; // Module not compiled in.
	}
	const List<String> extensions = _extensions(resource);
	INFO(p_class);
	CHECK(extensions.size() == p_expected.size());
	for (const String &expected : p_expected) {
		CHECK(extensions.find(expected) != nullptr);
	}
	CHECK(extensions.find("tres") == nullptr);
	CHECK(extensions.find("res") == nullptr);

	for (const String &ext : { String("tres"), String("res") }) {
		const String path = TestUtils::get_temp_path("own_formats_refused_" + p_class + "." + ext);
		CHECK(ResourceSaver::save(resource, path) != OK);
		CHECK_FALSE(FileAccess::exists(path));
		DirAccess::remove_absolute(path);
	}
}

TEST_CASE("[ResourceOwnFormats] File-based audio streams offer only their own extensions") {
	// MP3, Ogg Vorbis and Opus have no saver: the list is empty and the editor says so.
	_check_class("AudioStreamMP3", Vector<String>());
	_check_class("AudioStreamOggVorbis", Vector<String>());
	_check_class("AudioStreamOpus", Vector<String>());
}

TEST_CASE("[ResourceOwnFormats] AudioStreamWAV offers only .wav") {
	Ref<Resource> wav = _make("AudioStreamWAV");
	REQUIRE(wav.is_valid());
	wav->set("format", 1); // FORMAT_16_BITS, the only formats with a saver are 8 and 16 bits.
	const List<String> extensions = _extensions(wav);
	CHECK(extensions.size() == 1);
	CHECK(extensions.find("wav") != nullptr);
	CHECK(extensions.find("tres") == nullptr);
	CHECK(extensions.find("res") == nullptr);

	const String path = TestUtils::get_temp_path("own_formats_wav_refused.tres");
	CHECK(ResourceSaver::save(wav, path) != OK);
	CHECK_FALSE(FileAccess::exists(path));
}

TEST_CASE("[ResourceOwnFormats] Video streams offer no .tres or .res") {
	_check_class("VideoStreamTheora", Vector<String>());
	_check_class("VideoStreamWebm", Vector<String>());
}

TEST_CASE("[ResourceOwnFormats] Subtitle and SQLiteDatabase offer only their formats") {
	for (const String &class_name : { String("Subtitle"), String("SQLiteDatabase") }) {
		Ref<Resource> resource = _make(class_name);
		if (resource.is_null()) {
			continue;
		}
		const List<String> extensions = _extensions(resource);
		INFO(class_name);
		CHECK(extensions.size() > 0);
		CHECK(extensions.find("tres") == nullptr);
		CHECK(extensions.find("res") == nullptr);
	}
	Ref<Resource> subtitle = _make("Subtitle");
	REQUIRE(subtitle.is_valid());
	const List<String> subtitle_extensions = _extensions(subtitle);
	CHECK(subtitle_extensions.find("srt") != nullptr);
	CHECK(subtitle_extensions.find("vtt") != nullptr);
	Ref<Resource> database = _make("SQLiteDatabase");
	if (database.is_valid()) {
		const List<String> database_extensions = _extensions(database);
		CHECK(database_extensions.find("db") != nullptr);
		CHECK(database_extensions.find("sqlite") != nullptr);
		CHECK(database_extensions.find("sqlite3") != nullptr);
		CHECK(database_extensions.find("db3") != nullptr);
	}
}

TEST_CASE("[ResourceOwnFormats] Certificates and keys offer only their formats") {
	for (const String &class_name : { String("X509Certificate"), String("CryptoKey") }) {
		Ref<Resource> resource = _make(class_name);
		if (resource.is_null()) {
			continue;
		}
		const List<String> extensions = _extensions(resource);
		INFO(class_name);
		CHECK(extensions.size() > 0);
		CHECK(extensions.find("tres") == nullptr);
		CHECK(extensions.find("res") == nullptr);
	}
}

TEST_CASE("[ResourceOwnFormats] Generated audio streams keep .tres and .res") {
	for (const String &class_name : { String("AudioStreamGenerator"), String("AudioStreamPlaylist"), String("AudioStreamRandomizer"), String("AudioStreamSynchronized"), String("AudioStreamInteractive"), String("AudioStreamMicrophone") }) {
		Ref<Resource> resource = _make(class_name);
		if (resource.is_null()) {
			continue;
		}
		const List<String> extensions = _extensions(resource);
		INFO(class_name);
		CHECK(extensions.find("tres") != nullptr);
		CHECK(extensions.find("res") != nullptr);
	}
}

TEST_CASE("[ResourceOwnFormats] The importer path of a stream class stays writable") {
	// The importers write .sample, .mp3str, .oggvorbisstr and .oggopusstr through the generic binary saver.
	for (const String &class_name : { String("AudioStreamWAV"), String("AudioStreamMP3"), String("AudioStreamOggVorbis"), String("AudioStreamOpus") }) {
		Ref<Resource> resource = _make(class_name);
		if (resource.is_null()) {
			continue;
		}
		const String path = TestUtils::get_temp_path("own_formats_import_path." + resource->get_base_extension());
		INFO(class_name);
		CHECK(ResourceSaver::save(resource, path) == OK);
		CHECK(FileAccess::exists(path));
		DirAccess::remove_absolute(path);
	}
}

} // namespace TestResourceOwnFormats
