/**************************************************************************/
/*  test_resource_saver_errors.cpp                                        */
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

TEST_FORCE_LINK(test_resource_saver_errors)

#include "core/crypto/crypto.h"
#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/pck_package.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/string/localization_catalog.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/shader.h"
#include "scene/resources/shader_include.h"
#include "servers/subtitle/subtitle.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For dds, gltf, jpg, sqlite, tinyexr, webp.

namespace TestResourceSaverErrors {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

static Error get_save_error(const Ref<Resource> &p_resource, const String &p_path) {
	ERR_PRINT_OFF;
	const Error err = ResourceSaver::save(p_resource, p_path);
	ERR_PRINT_ON;
	return err;
}

// `p_before`: what the saver returns for a folder without specific errors.
static void check_folder(const Ref<Resource> &p_resource, const String &p_extension, Error p_before) {
	INFO(p_extension);
	REQUIRE(p_resource.is_valid());
	const String path = TestUtils::get_temp_path("saver_errors_folder." + p_extension);
	REQUIRE(DirAccess::make_dir_recursive_absolute(path) == OK);
	{
		SpecificErrors specific_errors(true);
		CHECK(get_save_error(p_resource, path) == ERR_FILE_IS_DIRECTORY);
	}
	{
		SpecificErrors specific_errors(false);
		CHECK(get_save_error(p_resource, path) == p_before);
	}
	CHECK_MESSAGE(DirAccess::dir_exists_absolute(path), "A failed save leaves the folder.");
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);
}

// Checking the last write does not turn a good save into an error.
static void check_file(const Ref<Resource> &p_resource, const String &p_extension) {
	INFO(p_extension);
	const String path = TestUtils::get_temp_path("saver_errors_file." + p_extension);
	for (const bool enabled : { true, false }) {
		SpecificErrors specific_errors(enabled);
		CHECK(get_save_error(p_resource, path) == OK);
		CHECK(FileAccess::get_size(path) > 0);
		DirAccess::remove_absolute(path);
	}
}

static void check_saver(const Ref<Resource> &p_resource, const String &p_extension, Error p_before) {
	check_folder(p_resource, p_extension, p_before);
	check_file(p_resource, p_extension);
}

TEST_CASE("[ResourceSaver] Data formats name the cause of a failed save") {
	Ref<JSON> json;
	json.instantiate();
	json->set_data(Dictionary{ { "a", 1 } });
	check_saver(json, "json", ERR_FILE_CANT_OPEN);

	// Writes a temporary file and renames it: the open succeeds.
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("n", Variant::INT);
	table->add_row(Dictionary{ { "n", 1 } });
	check_saver(table, "gdtable", ERR_FILE_CANT_WRITE);

	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	Ref<SubtitleSegment> segment;
	segment.instantiate();
	segment->set_start_time(1.0);
	segment->set_end_time(2.0);
	segment->set_text("One");
	subtitle->add_segment(segment);
	check_saver(subtitle, "srt", ERR_FILE_CANT_OPEN);

	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	check_folder(catalog, "lcat", ERR_FILE_CANT_OPEN);

	Ref<PCKPackage> package;
	package.instantiate();
	check_saver(package, "pck", ERR_CANT_CREATE);
}

#ifdef MODULE_SQLITE_ENABLED
TEST_CASE("[ResourceSaver] A copied database names the cause of a failed save") {
	// Saving a database to another path copies its file. The copy does not read the content.
	const String source = TestUtils::get_temp_path("saver_errors_source.db");
	{
		Ref<FileAccess> file = FileAccess::open(source, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("Content");
	}
	Ref<Resource> database = ResourceLoader::load(source);
	REQUIRE(database.is_valid());
	REQUIRE(database->get_path() == source);
	check_saver(database, "db", ERR_FILE_CANT_OPEN);
	DirAccess::remove_absolute(source);
}
#endif

TEST_CASE("[ResourceSaver] Keys and certificates name the cause of a failed save") {
	const Ref<CryptoKey> key(CryptoKey::create());
	const Ref<X509Certificate> certificate(X509Certificate::create());
	if (key.is_null() || certificate.is_null()) {
		return; // Module not compiled in.
	}
	check_folder(key, "pub", ERR_FILE_CANT_OPEN);
	check_folder(certificate, "crt", ERR_FILE_CANT_OPEN);
}

TEST_CASE("[ResourceSaver] Images name the cause of a failed save") {
	const Ref<Image> image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	check_saver(image, "png", ERR_FILE_CANT_OPEN);
#ifdef MODULE_JPG_ENABLED
	check_saver(image, "jpg", ERR_FILE_CANT_OPEN);
#endif
#ifdef MODULE_WEBP_ENABLED
	check_saver(image, "webp", ERR_FILE_CANT_OPEN);
#endif
#ifdef MODULE_TINYEXR_ENABLED
	check_saver(image, "exr", ERR_FILE_CANT_WRITE);
#endif
#ifdef MODULE_DDS_ENABLED
	check_saver(image, "dds", ERR_CANT_CREATE);
#endif
}

TEST_CASE("[Audio][ResourceSaver] A WAV file names the cause of a failed save") {
	Ref<AudioStreamWAV> stream;
	stream.instantiate();
	stream->set_format(AudioStreamWAV::FORMAT_16_BITS);
	Vector<uint8_t> data;
	data.resize_initialized(64);
	stream->set_data(data);
	check_saver(stream, "wav", ERR_FILE_CANT_WRITE);
}

TEST_CASE("[SceneTree][ResourceSaver] Shaders and scenes name the cause of a failed save") {
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code("shader_type spatial;\n");
	check_saver(shader, "gdshader", ERR_FILE_CANT_OPEN);

	Ref<ShaderInclude> include;
	include.instantiate();
	include->set_code("// Empty.\n");
	check_saver(include, "gdshaderinc", ERR_FILE_CANT_OPEN);

#ifdef MODULE_GLTF_ENABLED
	Node3D *root = memnew(Node3D);
	root->set_name("Root");
	Ref<PackedScene> scene;
	scene.instantiate();
	const Error err = scene->pack(root);
	memdelete(root);
	REQUIRE(err == OK);
	check_saver(scene, "gltf", FAILED);
	check_saver(scene, "glb", FAILED);
#endif
}

} // namespace TestResourceSaverErrors
