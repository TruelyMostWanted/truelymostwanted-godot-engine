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
#include "core/io/resource_loader.h"
#include "core/io/resource_own_formats.h"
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

// The extension list of the editor's save dialog (`EditorNode::save_resource_as()`).
static List<String> _dialog_extensions(const Ref<Resource> &p_resource) {
	List<String> extensions;
	ResourceSaver::get_recognized_extensions(p_resource, &extensions);
	ResourceOwnFormats::filter_dialog_extensions(p_resource, &extensions);
	return extensions;
}

// Godot's class: the save dialog lists exactly the given extensions, ResourceSaver in code keeps .tres and .res (#752).
static void _check_godot_class(const String &p_class, const Vector<String> &p_expected) {
	Ref<Resource> resource = _make(p_class);
	if (resource.is_null()) {
		return; // Module not compiled in.
	}
	INFO(p_class);
	const List<String> extensions = _dialog_extensions(resource);
	CHECK(extensions.size() == p_expected.size());
	for (const String &expected : p_expected) {
		CHECK(extensions.find(expected) != nullptr);
	}
	CHECK(extensions.find("tres") == nullptr);
	CHECK(extensions.find("res") == nullptr);
	CHECK(extensions.find(resource->get_base_extension()) == nullptr);

	List<String> code_extensions;
	ResourceSaver::get_recognized_extensions(resource, &code_extensions);
	CHECK(code_extensions.find("tres") != nullptr);
	CHECK(code_extensions.find("res") != nullptr);
}

TEST_CASE("[ResourceOwnFormats] File-based audio and video streams list no .tres or .res in the save dialog") {
	// MP3, Ogg Vorbis, Opus, Theora and WebM have no saver: the dialog list is empty and "New Resource" hides them.
	HashSet<StringName> uncreatable;
	ResourceOwnFormats::get_uncreatable_classes(&uncreatable);
	for (const String &class_name : { String("AudioStreamMP3"), String("AudioStreamOggVorbis"), String("AudioStreamOpus"), String("VideoStreamTheora"), String("VideoStreamWebm") }) {
		_check_godot_class(class_name, Vector<String>());
		if (ClassDB::class_exists(class_name)) {
			INFO(class_name);
			CHECK(uncreatable.has(class_name));
		}
	}
	CHECK_FALSE(uncreatable.has("AudioStreamWAV"));
	CHECK_FALSE(uncreatable.has("X509Certificate"));
}

TEST_CASE("[ResourceOwnFormats] AudioStreamWAV lists only .wav in the save dialog, in every format") {
	_check_godot_class("AudioStreamWAV", { String("wav") });
	for (int format = 0; format < 4; format++) {
		Ref<Resource> wav = _make("AudioStreamWAV");
		REQUIRE(wav.is_valid());
		wav->set("format", format); // 8 bits, 16 bits, IMA ADPCM and QOA are all written as .wav.
		INFO(format);
		const List<String> extensions = _dialog_extensions(wav);
		CHECK(extensions.size() == 1);
		CHECK(extensions.find("wav") != nullptr);
	}
}

TEST_CASE("[ResourceOwnFormats] Certificates and keys list only their formats in the save dialog") {
	for (const String &class_name : { String("X509Certificate"), String("CryptoKey") }) {
		Ref<Resource> resource = _make(class_name);
		if (resource.is_null()) {
			continue;
		}
		INFO(class_name);
		const List<String> extensions = _dialog_extensions(resource);
		CHECK(extensions.size() > 0);
		CHECK(extensions.find("tres") == nullptr);
		CHECK(extensions.find("res") == nullptr);
	}
}

TEST_CASE("[ResourceOwnFormats] Godot's stream classes still save and load .tres, .res and the importer path in code") {
	// Existing project files of these types stay savable; the importers write .sample, .mp3str, ... (#752).
	for (const String &class_name : { String("AudioStreamWAV"), String("AudioStreamMP3"), String("AudioStreamOggVorbis"), String("AudioStreamOpus") }) {
		Ref<Resource> resource = _make(class_name);
		if (resource.is_null()) {
			continue;
		}
		INFO(class_name);
		for (const String &extension : { String("tres"), String("res"), resource->get_base_extension() }) {
			const String path = TestUtils::get_temp_path("own_formats_code_save." + extension);
			CHECK(ResourceSaver::save(resource, path) == OK);
			Ref<Resource> loaded = ResourceLoader::load(path, class_name, ResourceFormatLoader::CACHE_MODE_IGNORE);
			CHECK(loaded.is_valid());
			if (loaded.is_valid()) {
				CHECK(loaded->is_class(class_name));
			}
			DirAccess::remove_absolute(path);
		}
	}
}

TEST_CASE("[ResourceOwnFormats] Generated audio streams keep .tres and .res") {
	for (const String &class_name : { String("AudioStreamGenerator"), String("AudioStreamPlaylist"), String("AudioStreamRandomizer"), String("AudioStreamSynchronized"), String("AudioStreamInteractive"), String("AudioStreamMicrophone") }) {
		Ref<Resource> resource = _make(class_name);
		if (resource.is_null()) {
			continue;
		}
		INFO(class_name);
		const List<String> extensions = _dialog_extensions(resource);
		CHECK(extensions.find("tres") != nullptr);
		CHECK(extensions.find("res") != nullptr);
	}
}

} // namespace TestResourceOwnFormats
