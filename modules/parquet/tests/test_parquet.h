/**************************************************************************/
/*  test_parquet.h                                                        */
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

#include "../parquet_format.h"
#include "../parquet_options.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access_memory.h"
#include "core/io/marshalls.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

namespace TestParquet {

TEST_CASE("[Parquet] ParquetOptions: defaults of the object and of ClassDB") {
	Ref<ParquetOptions> options;
	options.instantiate();
	CHECK(options->get_key() == "");
	CHECK(options->get_columns().is_empty());
	CHECK(options->get_compression() == ParquetOptions::COMPRESSION_ZSTD);
	CHECK(options->get_records_per_group() == 65536);
	CHECK(options->get_layout().is_null());
	CHECK(options->get_mapping().is_valid());
	CHECK_FALSE(options->is_build_on_worker());

	const StringName class_name = "ParquetOptions";
	CHECK(ClassDB::class_get_default_property_value(class_name, "key") == Variant(""));
	CHECK(ClassDB::class_get_default_property_value(class_name, "columns") == Variant(PackedStringArray()));
	CHECK(ClassDB::class_get_default_property_value(class_name, "compression") == Variant(1));
	CHECK(ClassDB::class_get_default_property_value(class_name, "records_per_group") == Variant(65536));
	CHECK(ClassDB::class_get_default_property_value(class_name, "layout").is_null());
	CHECK(ClassDB::class_get_default_property_value(class_name, "mapping").get_type() == Variant::NIL);
	CHECK(ClassDB::class_get_default_property_value(class_name, "build_on_worker") == Variant(false));

	CHECK(ClassDB::get_integer_constant(class_name, "COMPRESSION_NONE") == 0);
	CHECK(ClassDB::get_integer_constant(class_name, "COMPRESSION_ZSTD") == 1);
	CHECK(ClassDB::get_integer_constant(class_name, "COMPRESSION_GZIP") == 2);
}

TEST_CASE("[Parquet] ParquetOptions: a number out of range changes nothing") {
	Ref<ParquetOptions> options;
	options.instantiate();
	options->set("compression", 2);
	options->set("records_per_group", 100);
	SIGNAL_WATCH(options.ptr(), "changed");

	ERR_PRINT_OFF;
	options->set("compression", -1);
	options->set("compression", 3);
	options->set("compression", 257);
	options->set("records_per_group", 0);
	options->set("records_per_group", -1);
	options->set("records_per_group", 1048577);
	ERR_PRINT_ON;
	CHECK(options->get_compression() == ParquetOptions::COMPRESSION_GZIP);
	CHECK(options->get_records_per_group() == 100);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(options.ptr(), "changed");

	options->set("compression", 0);
	CHECK(options->get_compression() == ParquetOptions::COMPRESSION_NONE);
	options->set("compression", 2);
	CHECK(options->get_compression() == ParquetOptions::COMPRESSION_GZIP);
	options->set("records_per_group", 1);
	CHECK(options->get_records_per_group() == 1);
	options->set("records_per_group", 1048576);
	CHECK(options->get_records_per_group() == 1048576);
}

TEST_CASE("[Parquet] ParquetOptions: mapping is never null") {
	Ref<ParquetOptions> options;
	options.instantiate();
	const Ref<DataMapperOptions> first = options->get_mapping();
	options->set_mapping(Ref<DataMapperOptions>());
	CHECK(options->get_mapping().is_valid());
	CHECK(options->get_mapping() != first);
}

TEST_CASE("[Parquet] ParquetOptions: Project Settings and the cached default") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant old_setting = settings->get_setting(DataMapperOptions::SETTING_ENUM_FORM);
	// Built before the change, so only the watch can bring the new value into the cache.
	settings->emit_signal("settings_changed");
	CHECK(ParquetOptions::get_default()->get_mapping()->get_enum_form() == DataMapperOptions::create_from_project_settings()->get_enum_form());
	CHECK(ParquetOptions::resolve(Ref<ParquetOptions>()) == ParquetOptions::get_default());

	settings->set_setting(DataMapperOptions::SETTING_ENUM_FORM, int(DataMapperOptions::ENUM_FORM_NUMBER));
	settings->emit_signal("settings_changed");
	CHECK(ParquetOptions::create_from_project_settings()->get_mapping()->get_enum_form() == DataMapperOptions::ENUM_FORM_NUMBER);
	CHECK(ParquetOptions::get_default()->get_mapping()->get_enum_form() == DataMapperOptions::ENUM_FORM_NUMBER);
	Ref<ParquetOptions> engine_defaults;
	engine_defaults.instantiate();
	CHECK(engine_defaults->get_mapping()->get_enum_form() != DataMapperOptions::ENUM_FORM_NUMBER);
	CHECK(ParquetOptions::resolve(engine_defaults) == engine_defaults);

	settings->set_setting(DataMapperOptions::SETTING_ENUM_FORM, old_setting);
	settings->emit_signal("settings_changed");
}

static Ref<ParquetOptions> make_changed_options() {
	Ref<ParquetOptions> options;
	options.instantiate();
	options->set_key("item_name");
	options->set_columns(PackedStringArray({ "item_name", "price" }));
	options->set_compression(ParquetOptions::COMPRESSION_GZIP);
	options->set_records_per_group(100);
	Dictionary record;
	record["item_name"] = "sword";
	record["price"] = 5;
	options->set_layout(DataLayout::create_from_record(record));
	Ref<DataMapperOptions> mapping;
	mapping.instantiate();
	mapping->set_enum_form(DataMapperOptions::ENUM_FORM_NUMBER);
	options->set_mapping(mapping);
	options->set_build_on_worker(true);
	return options;
}

static void check_changed_options(const Ref<ParquetOptions> &p_options) {
	CHECK(p_options->get_key() == "item_name");
	CHECK(p_options->get_columns() == PackedStringArray({ "item_name", "price" }));
	CHECK(p_options->get_compression() == ParquetOptions::COMPRESSION_GZIP);
	CHECK(p_options->get_records_per_group() == 100);
	REQUIRE(p_options->get_layout().is_valid());
	CHECK(p_options->get_layout()->get_columns().size() == 2);
	CHECK(p_options->get_mapping()->get_enum_form() == DataMapperOptions::ENUM_FORM_NUMBER);
	CHECK(p_options->is_build_on_worker());
}

TEST_CASE("[Parquet] ParquetOptions: the copy for a request is its own") {
	const Ref<ParquetOptions> options = make_changed_options();
	const Ref<ParquetOptions> copy = options->duplicate_for_request();
	REQUIRE(copy.is_valid());
	CHECK(copy != options);
	check_changed_options(copy);
	CHECK(copy->get_layout() != options->get_layout());
	CHECK(copy->get_mapping() != options->get_mapping());
}

TEST_CASE("[Parquet] ParquetOptions: all values survive a saved resource") {
	const String path = TestUtils::get_temp_path("test_parquet_options.tres");
	REQUIRE(ResourceSaver::save(make_changed_options(), path) == OK);
	const Ref<ParquetOptions> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	check_changed_options(loaded);
	DirAccess::remove_absolute(path);
}

// The footer this engine writes for `make_own_footer()`. It belongs at 140; pyarrow 27.0.0 reads the same numbers out of it.
// clang-format off
static const uint8_t own_footer[] = {
	0x15, 0x02, 0x19, 0x4c, 0x48, 0x06, 0x73, 0x63, 0x68, 0x65, 0x6d, 0x61, 0x15, 0x06, 0x00, 0x15,
	0x0c, 0x25, 0x02, 0x18, 0x09, 0x69, 0x74, 0x65, 0x6d, 0x5f, 0x6e, 0x61, 0x6d, 0x65, 0x25, 0x00,
	0x4c, 0x1c, 0x00, 0x00, 0x00, 0x15, 0x04, 0x25, 0x02, 0x18, 0x05, 0x6c, 0x65, 0x76, 0x65, 0x6c,
	0x00, 0x15, 0x04, 0x25, 0x02, 0x18, 0x05, 0x70, 0x72, 0x69, 0x63, 0x65, 0x00, 0x16, 0x06, 0x19,
	0x2c, 0x19, 0x3c, 0x26, 0x00, 0x1c, 0x15, 0x0c, 0x19, 0x35, 0x00, 0x06, 0x10, 0x19, 0x18, 0x09,
	0x69, 0x74, 0x65, 0x6d, 0x5f, 0x6e, 0x61, 0x6d, 0x65, 0x15, 0x0c, 0x16, 0x04, 0x16, 0x64, 0x16,
	0x50, 0x26, 0x30, 0x26, 0x08, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15, 0x04, 0x19, 0x25, 0x00, 0x06,
	0x19, 0x18, 0x05, 0x6c, 0x65, 0x76, 0x65, 0x6c, 0x15, 0x0c, 0x16, 0x04, 0x16, 0x3c, 0x16, 0x28,
	0x26, 0x58, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15, 0x04, 0x19, 0x25, 0x00, 0x06, 0x19, 0x18, 0x05,
	0x70, 0x72, 0x69, 0x63, 0x65, 0x15, 0x00, 0x16, 0x04, 0x16, 0x20, 0x16, 0x20, 0x26, 0x80, 0x01,
	0x00, 0x00, 0x16, 0xc0, 0x01, 0x16, 0x04, 0x00, 0x19, 0x3c, 0x26, 0x00, 0x1c, 0x15, 0x0c, 0x19,
	0x25, 0x00, 0x06, 0x19, 0x18, 0x09, 0x69, 0x74, 0x65, 0x6d, 0x5f, 0x6e, 0x61, 0x6d, 0x65, 0x15,
	0x04, 0x16, 0x02, 0x16, 0x32, 0x16, 0x3c, 0x26, 0xa0, 0x01, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15,
	0x04, 0x19, 0x25, 0x00, 0x06, 0x19, 0x18, 0x05, 0x6c, 0x65, 0x76, 0x65, 0x6c, 0x15, 0x0c, 0x16,
	0x02, 0x16, 0x18, 0x16, 0x2c, 0x26, 0xdc, 0x01, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15, 0x04, 0x19,
	0x25, 0x00, 0x06, 0x19, 0x18, 0x05, 0x70, 0x72, 0x69, 0x63, 0x65, 0x15, 0x00, 0x16, 0x02, 0x16,
	0x10, 0x16, 0x10, 0x26, 0x88, 0x02, 0x00, 0x00, 0x16, 0x5a, 0x16, 0x02, 0x00, 0x28, 0x13, 0x74,
	0x72, 0x75, 0x65, 0x6c, 0x79, 0x2d, 0x67, 0x6f, 0x64, 0x6f, 0x74, 0x2d, 0x65, 0x6e, 0x67, 0x69,
	0x6e, 0x65, 0x00,
};
// clang-format on

// The whole file of a table with the same columns and no records.
// clang-format off
static const uint8_t own_empty_file[] = {
	0x50, 0x41, 0x52, 0x31, 0x15, 0x02, 0x19, 0x4c, 0x48, 0x06, 0x73, 0x63, 0x68, 0x65, 0x6d, 0x61,
	0x15, 0x06, 0x00, 0x15, 0x0c, 0x25, 0x02, 0x18, 0x09, 0x69, 0x74, 0x65, 0x6d, 0x5f, 0x6e, 0x61,
	0x6d, 0x65, 0x25, 0x00, 0x4c, 0x1c, 0x00, 0x00, 0x00, 0x15, 0x04, 0x25, 0x02, 0x18, 0x05, 0x6c,
	0x65, 0x76, 0x65, 0x6c, 0x00, 0x15, 0x04, 0x25, 0x02, 0x18, 0x05, 0x70, 0x72, 0x69, 0x63, 0x65,
	0x00, 0x16, 0x00, 0x19, 0x0c, 0x28, 0x13, 0x74, 0x72, 0x75, 0x65, 0x6c, 0x79, 0x2d, 0x67, 0x6f,
	0x64, 0x6f, 0x74, 0x2d, 0x65, 0x6e, 0x67, 0x69, 0x6e, 0x65, 0x00, 0x57, 0x00, 0x00, 0x00, 0x50,
	0x41, 0x52, 0x31,
};
// clang-format on

// The footer pyarrow 27.0.0 wrote for a table of 10 columns, 2 records and one group. It belongs at 436.
// clang-format off
static const uint8_t foreign_footer[] = {
	0x15, 0x04, 0x19, 0xfc, 0x0f, 0x35, 0x00, 0x18, 0x06, 0x73, 0x63, 0x68, 0x65, 0x6d, 0x61, 0x15,
	0x14, 0x00, 0x15, 0x00, 0x25, 0x02, 0x18, 0x02, 0x6f, 0x6e, 0x00, 0x35, 0x02, 0x18, 0x04, 0x74,
	0x61, 0x67, 0x73, 0x15, 0x02, 0x15, 0x06, 0x4c, 0x3c, 0x00, 0x00, 0x00, 0x35, 0x04, 0x18, 0x04,
	0x6c, 0x69, 0x73, 0x74, 0x15, 0x02, 0x00, 0x15, 0x0c, 0x25, 0x02, 0x18, 0x07, 0x65, 0x6c, 0x65,
	0x6d, 0x65, 0x6e, 0x74, 0x25, 0x00, 0x4c, 0x1c, 0x00, 0x00, 0x00, 0x35, 0x02, 0x18, 0x05, 0x70,
	0x6c, 0x61, 0x63, 0x65, 0x15, 0x04, 0x00, 0x15, 0x04, 0x25, 0x02, 0x18, 0x01, 0x78, 0x00, 0x15,
	0x04, 0x25, 0x02, 0x18, 0x01, 0x79, 0x00, 0x15, 0x04, 0x25, 0x00, 0x18, 0x05, 0x70, 0x72, 0x69,
	0x63, 0x65, 0x00, 0x15, 0x02, 0x25, 0x02, 0x18, 0x05, 0x73, 0x6d, 0x61, 0x6c, 0x6c, 0x00, 0x15,
	0x04, 0x25, 0x02, 0x18, 0x04, 0x77, 0x68, 0x65, 0x6e, 0x25, 0x14, 0x4c, 0x8c, 0x12, 0x1c, 0x2c,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x15, 0x0a, 0x25, 0x02, 0x18, 0x06, 0x77, 0x65, 0x69, 0x67, 0x68,
	0x74, 0x00, 0x15, 0x04, 0x25, 0x02, 0x18, 0x06, 0x70, 0x61, 0x63, 0x6b, 0x65, 0x64, 0x00, 0x15,
	0x0c, 0x25, 0x02, 0x18, 0x09, 0x69, 0x74, 0x65, 0x6d, 0x5f, 0x6e, 0x61, 0x6d, 0x65, 0x25, 0x00,
	0x4c, 0x1c, 0x00, 0x00, 0x00, 0x15, 0x0c, 0x25, 0x02, 0x18, 0x03, 0x72, 0x61, 0x77, 0x00, 0x16,
	0x04, 0x19, 0x1c, 0x19, 0xbc, 0x26, 0x00, 0x1c, 0x15, 0x00, 0x19, 0x15, 0x06, 0x19, 0x18, 0x02,
	0x6f, 0x6e, 0x15, 0x0c, 0x16, 0x04, 0x16, 0x40, 0x16, 0x40, 0x26, 0x08, 0x49, 0x1c, 0x15, 0x00,
	0x15, 0x06, 0x15, 0x02, 0x00, 0x3c, 0x29, 0x06, 0x19, 0x26, 0x02, 0x02, 0x00, 0x00, 0x00, 0x26,
	0x00, 0x1c, 0x15, 0x0c, 0x19, 0x25, 0x06, 0x00, 0x19, 0x38, 0x04, 0x74, 0x61, 0x67, 0x73, 0x04,
	0x6c, 0x69, 0x73, 0x74, 0x07, 0x65, 0x6c, 0x65, 0x6d, 0x65, 0x6e, 0x74, 0x15, 0x0c, 0x16, 0x04,
	0x16, 0x44, 0x16, 0x44, 0x26, 0x48, 0x49, 0x1c, 0x15, 0x00, 0x15, 0x00, 0x15, 0x02, 0x00, 0x3c,
	0x16, 0x02, 0x19, 0x26, 0x04, 0x00, 0x19, 0x46, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0x26,
	0x00, 0x1c, 0x15, 0x04, 0x19, 0x25, 0x06, 0x00, 0x19, 0x28, 0x05, 0x70, 0x6c, 0x61, 0x63, 0x65,
	0x01, 0x78, 0x15, 0x0c, 0x16, 0x04, 0x16, 0x46, 0x16, 0x46, 0x26, 0x8c, 0x01, 0x49, 0x1c, 0x15,
	0x00, 0x15, 0x00, 0x15, 0x02, 0x00, 0x3c, 0x29, 0x06, 0x19, 0x36, 0x02, 0x00, 0x02, 0x00, 0x00,
	0x00, 0x26, 0x00, 0x1c, 0x15, 0x04, 0x19, 0x25, 0x06, 0x00, 0x19, 0x28, 0x05, 0x70, 0x6c, 0x61,
	0x63, 0x65, 0x01, 0x79, 0x15, 0x0c, 0x16, 0x04, 0x16, 0x46, 0x16, 0x46, 0x26, 0xd2, 0x01, 0x49,
	0x1c, 0x15, 0x00, 0x15, 0x00, 0x15, 0x02, 0x00, 0x3c, 0x29, 0x06, 0x19, 0x36, 0x02, 0x00, 0x02,
	0x00, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15, 0x04, 0x19, 0x25, 0x06, 0x00, 0x19, 0x18, 0x05, 0x70,
	0x72, 0x69, 0x63, 0x65, 0x15, 0x0c, 0x16, 0x04, 0x16, 0x50, 0x16, 0x50, 0x26, 0x98, 0x02, 0x49,
	0x1c, 0x15, 0x00, 0x15, 0x00, 0x15, 0x02, 0x00, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15, 0x02, 0x19,
	0x25, 0x06, 0x00, 0x19, 0x18, 0x05, 0x73, 0x6d, 0x61, 0x6c, 0x6c, 0x15, 0x0c, 0x16, 0x04, 0x16,
	0x44, 0x16, 0x44, 0x26, 0xe8, 0x02, 0x49, 0x1c, 0x15, 0x00, 0x15, 0x00, 0x15, 0x02, 0x00, 0x3c,
	0x29, 0x06, 0x19, 0x26, 0x00, 0x04, 0x00, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15, 0x04, 0x19, 0x25,
	0x06, 0x00, 0x19, 0x18, 0x04, 0x77, 0x68, 0x65, 0x6e, 0x15, 0x0c, 0x16, 0x04, 0x16, 0x54, 0x16,
	0x54, 0x26, 0xac, 0x03, 0x49, 0x1c, 0x15, 0x00, 0x15, 0x00, 0x15, 0x02, 0x00, 0x3c, 0x29, 0x06,
	0x19, 0x26, 0x00, 0x04, 0x00, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15, 0x0a, 0x19, 0x25, 0x06, 0x00,
	0x19, 0x18, 0x06, 0x77, 0x65, 0x69, 0x67, 0x68, 0x74, 0x15, 0x0c, 0x16, 0x04, 0x16, 0x44, 0x16,
	0x44, 0x26, 0x80, 0x04, 0x49, 0x1c, 0x15, 0x00, 0x15, 0x00, 0x15, 0x02, 0x00, 0x3c, 0x29, 0x06,
	0x19, 0x26, 0x02, 0x02, 0x00, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15, 0x04, 0x19, 0x25, 0x06, 0x00,
	0x19, 0x18, 0x06, 0x70, 0x61, 0x63, 0x6b, 0x65, 0x64, 0x15, 0x02, 0x16, 0x04, 0x16, 0x54, 0x16,
	0x54, 0x26, 0xc4, 0x04, 0x49, 0x1c, 0x15, 0x00, 0x15, 0x00, 0x15, 0x02, 0x00, 0x3c, 0x29, 0x06,
	0x19, 0x26, 0x00, 0x04, 0x00, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15, 0x0c, 0x19, 0x35, 0x00, 0x06,
	0x10, 0x19, 0x18, 0x09, 0x69, 0x74, 0x65, 0x6d, 0x5f, 0x6e, 0x61, 0x6d, 0x65, 0x15, 0x0c, 0x16,
	0x04, 0x16, 0x76, 0x16, 0x88, 0x01, 0x26, 0xe6, 0x05, 0x26, 0x98, 0x05, 0x29, 0x2c, 0x15, 0x04,
	0x15, 0x00, 0x15, 0x02, 0x00, 0x15, 0x00, 0x15, 0x10, 0x15, 0x02, 0x00, 0x3c, 0x16, 0x10, 0x19,
	0x06, 0x19, 0x26, 0x00, 0x04, 0x00, 0x00, 0x00, 0x26, 0x00, 0x1c, 0x15, 0x0c, 0x19, 0x25, 0x06,
	0x00, 0x19, 0x18, 0x03, 0x72, 0x61, 0x77, 0x15, 0x0c, 0x16, 0x04, 0x16, 0x48, 0x16, 0x48, 0x26,
	0xa0, 0x06, 0x49, 0x1c, 0x15, 0x00, 0x15, 0x00, 0x15, 0x02, 0x00, 0x3c, 0x16, 0x04, 0x19, 0x06,
	0x19, 0x26, 0x00, 0x04, 0x00, 0x00, 0x00, 0x16, 0xce, 0x06, 0x16, 0x04, 0x26, 0x08, 0x16, 0xe0,
	0x06, 0x00, 0x28, 0x20, 0x70, 0x61, 0x72, 0x71, 0x75, 0x65, 0x74, 0x2d, 0x63, 0x70, 0x70, 0x2d,
	0x61, 0x72, 0x72, 0x6f, 0x77, 0x20, 0x76, 0x65, 0x72, 0x73, 0x69, 0x6f, 0x6e, 0x20, 0x32, 0x37,
	0x2e, 0x30, 0x2e, 0x30, 0x19, 0xbc, 0x1c, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x1c,
	0x00, 0x00, 0x1c, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x1c, 0x00,
	0x00, 0x1c, 0x00, 0x00, 0x1c, 0x00, 0x00, 0x00,
};
// clang-format on

static constexpr int OWN_PLACE = 140;
static constexpr int FOREIGN_PLACE = 436;

// `PAR1`, zeros as column data up to `p_place`, the footer, its size and `PAR1`.
static LocalVector<uint8_t> make_file(const uint8_t *p_footer, uint32_t p_size, int p_place) {
	LocalVector<uint8_t> file;
	file.resize_initialized(uint32_t(p_place) + p_size + 8);
	memcpy(file.ptr(), "PAR1", 4);
	if (p_size > 0) {
		memcpy(file.ptr() + p_place, p_footer, p_size);
	}
	encode_uint32(p_size, file.ptr() + p_place + p_size);
	memcpy(file.ptr() + p_place + p_size + 4, "PAR1", 4);
	return file;
}

static Error read_bytes(const uint8_t *p_bytes, uint64_t p_size, ParquetFooter &r_footer, String &r_message) {
	Ref<FileAccessMemory> file;
	file.instantiate();
	file->open_custom(p_bytes, p_size);
	return ParquetFormat::read_file_end(file, r_footer, r_message);
}

static Error read_footer(const LocalVector<uint8_t> &p_footer, ParquetFooter &r_footer, String &r_message, int p_place = 4) {
	const LocalVector<uint8_t> file = make_file(p_footer.ptr(), p_footer.size(), p_place);
	return read_bytes(file.ptr(), file.size(), r_footer, r_message);
}

static ParquetColumnPart make_part(int64_t p_values, int64_t p_dictionary, int64_t p_packed, int64_t p_count, ParquetOptions::CompressionKind p_compression) {
	ParquetColumnPart part;
	part.values_offset = p_values;
	part.dictionary_offset = p_dictionary;
	part.packed_size = p_packed;
	part.value_count = p_count;
	part.compression = uint8_t(p_compression);
	return part;
}

static void add_group(ParquetFooter &r_footer, int64_t p_records) {
	ParquetGroup group;
	group.first_record = r_footer.record_count;
	group.record_count = p_records;
	r_footer.record_count += p_records;
	r_footer.groups.push_back(std::move(group));
}

static void add_part(ParquetFooter &r_footer, const ParquetColumnPart &p_part, int64_t p_unpacked) {
	r_footer.groups[r_footer.groups.size() - 1].parts.push_back(p_part);
	r_footer.unpacked_sizes.push_back(p_unpacked);
}

static void make_own_footer(ParquetFooter &r_footer) {
	r_footer.columns.push_back(ParquetFormat::make_column("item_name", Variant::STRING));
	r_footer.columns.push_back(ParquetFormat::make_column("level", Variant::INT));
	r_footer.columns.push_back(ParquetFormat::make_column("price", Variant::INT));
	add_group(r_footer, 2);
	add_part(r_footer, make_part(24, 4, 40, 2, ParquetOptions::COMPRESSION_ZSTD), 50);
	add_part(r_footer, make_part(44, 0, 20, 2, ParquetOptions::COMPRESSION_ZSTD), 30);
	add_part(r_footer, make_part(64, 0, 16, 2, ParquetOptions::COMPRESSION_NONE), 16);
	add_group(r_footer, 1);
	add_part(r_footer, make_part(80, 0, 30, 1, ParquetOptions::COMPRESSION_GZIP), 25);
	add_part(r_footer, make_part(110, 0, 22, 1, ParquetOptions::COMPRESSION_ZSTD), 12);
	add_part(r_footer, make_part(132, 0, 8, 1, ParquetOptions::COMPRESSION_NONE), 8);
}

static void check_same_footer(const ParquetFooter &p_footer, const ParquetFooter &p_expected) {
	REQUIRE(p_footer.columns.size() == p_expected.columns.size());
	REQUIRE(p_footer.unreadable.size() == p_expected.columns.size());
	REQUIRE(p_footer.groups.size() == p_expected.groups.size());
	CHECK(p_footer.record_count == p_expected.record_count);
	for (uint32_t i = 0; i < p_expected.columns.size(); i++) {
		CHECK(p_footer.columns[i].name == p_expected.columns[i].name);
		CHECK(p_footer.columns[i].value_type == p_expected.columns[i].value_type);
		CHECK(p_footer.columns[i].physical_type == p_expected.columns[i].physical_type);
		CHECK(p_footer.columns[i].logical_type == p_expected.columns[i].logical_type);
		CHECK(p_footer.columns[i].can_be_missing == p_expected.columns[i].can_be_missing);
		CHECK(p_footer.unreadable[i] == "");
	}
	for (uint32_t g = 0; g < p_expected.groups.size(); g++) {
		const ParquetGroup &group = p_footer.groups[g];
		const ParquetGroup &expected = p_expected.groups[g];
		CHECK(group.first_record == expected.first_record);
		CHECK(group.record_count == expected.record_count);
		REQUIRE(group.parts.size() == expected.parts.size());
		for (uint32_t i = 0; i < expected.parts.size(); i++) {
			CHECK(group.parts[i].values_offset == expected.parts[i].values_offset);
			CHECK(group.parts[i].dictionary_offset == expected.parts[i].dictionary_offset);
			CHECK(group.parts[i].packed_size == expected.parts[i].packed_size);
			CHECK(group.parts[i].value_count == expected.parts[i].value_count);
			CHECK(group.parts[i].compression == expected.parts[i].compression);
		}
	}
}

TEST_CASE("[Parquet][Format] Our footer has exactly these bytes and is read back") {
	ParquetFooter written;
	make_own_footer(written);
	LocalVector<uint8_t> bytes;
	bytes.push_back(7); // What is there already stays.
	REQUIRE(ParquetFormat::encode_file_end(written, bytes) == OK);
	REQUIRE(bytes.size() == 1 + sizeof(own_footer) + 8);
	CHECK(bytes[0] == 7);
	CHECK(memcmp(bytes.ptr() + 1, own_footer, sizeof(own_footer)) == 0);
	const uint8_t end[] = { 0x23, 0x01, 0x00, 0x00, 'P', 'A', 'R', '1' };
	CHECK(memcmp(bytes.ptr() + 1 + sizeof(own_footer), end, sizeof(end)) == 0);

	const LocalVector<uint8_t> file = make_file(own_footer, sizeof(own_footer), OWN_PLACE);
	ParquetFooter footer;
	String message;
	REQUIRE(read_bytes(file.ptr(), file.size(), footer, message) == OK);
	check_same_footer(footer, written);
	CHECK(message == "");
}

TEST_CASE("[Parquet][Format] The footer of another program: nested columns and unknown types") {
	const LocalVector<uint8_t> file = make_file(foreign_footer, sizeof(foreign_footer), FOREIGN_PLACE);
	ParquetFooter footer;
	String message;
	REQUIRE(read_bytes(file.ptr(), file.size(), footer, message) == OK);

	struct Expected {
		const char *name;
		Variant::Type type;
		const char *reason;
		int64_t values_offset;
		int64_t dictionary_offset;
		int64_t packed_size;
	};
	// `price` stands behind three leaves of nested columns. The part of a nested column and of an unknown compression is empty.
	const Expected expected[] = {
		{ "on", Variant::NIL, "uses the encoding RLE", 4, 0, 32 },
		{ "tags", Variant::NIL, "holds nested values", 0, 0, 0 },
		{ "place", Variant::NIL, "holds nested values", 0, 0, 0 },
		{ "price", Variant::INT, "", 140, 0, 40 },
		{ "small", Variant::NIL, "holds values of the type INT32", 180, 0, 34 },
		{ "when", Variant::NIL, "holds values of the type TIMESTAMP", 214, 0, 42 },
		{ "weight", Variant::FLOAT, "", 256, 0, 34 },
		{ "packed", Variant::NIL, "uses the compression SNAPPY", 0, 0, 0 },
		{ "item_name", Variant::STRING, "", 371, 332, 68 },
		{ "raw", Variant::PACKED_BYTE_ARRAY, "", 400, 0, 36 },
	};
	REQUIRE(footer.columns.size() == std_size(expected));
	REQUIRE(footer.unreadable.size() == std_size(expected));
	CHECK(footer.record_count == 2);
	REQUIRE(footer.groups.size() == 1);
	CHECK(footer.groups[0].first_record == 0);
	CHECK(footer.groups[0].record_count == 2);
	REQUIRE(footer.groups[0].parts.size() == std_size(expected));
	for (uint32_t i = 0; i < std_size(expected); i++) {
		INFO(expected[i].name);
		CHECK(footer.columns[i].name == StringName(expected[i].name));
		CHECK(footer.columns[i].value_type == expected[i].type);
		CHECK(footer.columns[i].can_be_missing == (i != 3));
		CHECK(footer.unreadable[i] == expected[i].reason);
		const ParquetColumnPart &part = footer.groups[0].parts[i];
		CHECK(part.values_offset == expected[i].values_offset);
		CHECK(part.dictionary_offset == expected[i].dictionary_offset);
		CHECK(part.packed_size == expected[i].packed_size);
		CHECK(part.value_count == (expected[i].packed_size > 0 ? 2 : 0));
		CHECK(part.compression == (expected[i].packed_size > 0 ? ParquetOptions::COMPRESSION_ZSTD : 0));
	}
}

TEST_CASE("[Parquet][Format] Write and read back: all types, 20 columns, special names") {
	ParquetFooter written;
	const Variant::Type types[] = { Variant::BOOL, Variant::INT, Variant::FLOAT, Variant::STRING, Variant::PACKED_BYTE_ARRAY };
	for (int i = 0; i < 20; i++) {
		String name = vformat("column_%d", i);
		if (i == 7) {
			name = "reward.gold";
		} else if (i == 8) {
			name = String::utf8("Stärke");
		}
		written.columns.push_back(ParquetFormat::make_column(name, types[i % 5], i % 3 != 0));
	}
	int64_t place = 4;
	for (int64_t records = 1000; records > 0; records -= 999) {
		add_group(written, records);
		for (int i = 0; i < 20; i++) {
			add_part(written, make_part(place, 0, 100000 + i, records, ParquetOptions::CompressionKind(i % 3)), 300000);
			place += 100000 + i;
		}
	}
	LocalVector<uint8_t> bytes;
	REQUIRE(ParquetFormat::encode_file_end(written, bytes) == OK);
	LocalVector<uint8_t> file;
	file.resize_initialized(uint32_t(place) + bytes.size());
	memcpy(file.ptr(), "PAR1", 4);
	memcpy(file.ptr() + place, bytes.ptr(), bytes.size());

	ParquetFooter footer;
	String message;
	REQUIRE(read_bytes(file.ptr(), file.size(), footer, message) == OK);
	check_same_footer(footer, written);
	CHECK(footer.record_count == 1001);
	CHECK(footer.columns[7].name == StringName("reward.gold"));
	CHECK_FALSE(footer.columns[0].can_be_missing);
}

TEST_CASE("[Parquet][Format] A table without records keeps its columns") {
	ParquetFooter written;
	written.columns.push_back(ParquetFormat::make_column("item_name", Variant::STRING));
	written.columns.push_back(ParquetFormat::make_column("level", Variant::INT));
	written.columns.push_back(ParquetFormat::make_column("price", Variant::INT));
	LocalVector<uint8_t> bytes;
	REQUIRE(ParquetFormat::encode_file_end(written, bytes) == OK);
	REQUIRE(bytes.size() == sizeof(own_empty_file) - 4);
	CHECK(memcmp(bytes.ptr(), own_empty_file + 4, bytes.size()) == 0);

	ParquetFooter footer;
	String message;
	REQUIRE(read_bytes(own_empty_file, sizeof(own_empty_file), footer, message) == OK);
	check_same_footer(footer, written);
	CHECK(footer.groups.is_empty());
	CHECK(footer.record_count == 0);
}

TEST_CASE("[Parquet][Format] What cannot be written is refused and appends nothing") {
	LocalVector<uint8_t> bytes;
	ParquetFooter footer;
	make_own_footer(footer);
	footer.columns[1].value_type = Variant::COLOR;
	CHECK(ParquetFormat::encode_file_end(footer, bytes) == ERR_INVALID_PARAMETER);
	CHECK(ParquetFormat::make_column("tint", Variant::COLOR).value_type == 0);
	footer.columns[1].value_type = 0;
	CHECK(ParquetFormat::encode_file_end(footer, bytes) == ERR_INVALID_PARAMETER);
	footer.columns[1].value_type = Variant::INT;
	footer.groups[1].parts[2].compression = 3;
	CHECK(ParquetFormat::encode_file_end(footer, bytes) == ERR_INVALID_PARAMETER);
	footer.groups[1].parts[2].compression = 0;
	footer.unpacked_sizes.resize(5);
	CHECK(ParquetFormat::encode_file_end(footer, bytes) == ERR_INVALID_PARAMETER);
	footer.unpacked_sizes.push_back(8);
	footer.groups[0].parts.resize(2);
	CHECK(ParquetFormat::encode_file_end(footer, bytes) == ERR_INVALID_PARAMETER);
	CHECK(bytes.is_empty());
}

TEST_CASE("[Parquet][Format] A file cut at any place") {
	const LocalVector<uint8_t> file = make_file(own_footer, sizeof(own_footer), OWN_PLACE);
	for (uint32_t length = 0; length < file.size(); length++) {
		INFO(length);
		ParquetFooter footer;
		String message;
		const Error error = read_bytes(file.ptr(), length, footer, message);
		CHECK(error == (length < 4 ? ERR_FILE_UNRECOGNIZED : ERR_FILE_CORRUPT));
		CHECK(message == (length < 4 ? "it is no Parquet file" : "the end of the file is missing"));
		CHECK(footer.columns.is_empty());
	}
	LocalVector<uint8_t> encrypted = make_file(own_footer, sizeof(own_footer), OWN_PLACE);
	encrypted[3] = 'E';
	ParquetFooter footer;
	String message;
	CHECK(read_bytes(encrypted.ptr(), encrypted.size(), footer, message) == ERR_FILE_UNRECOGNIZED);
}

static void check_cut_footer(const uint8_t *p_footer, uint32_t p_size, int p_place) {
	for (uint32_t length = 0; length < p_size; length++) {
		INFO(length);
		const LocalVector<uint8_t> file = make_file(p_footer, length, p_place);
		ParquetFooter footer;
		String message;
		CHECK(read_bytes(file.ptr(), file.size(), footer, message) == ERR_FILE_CORRUPT);
		CHECK(message.begins_with("the list of columns"));
		CHECK(footer.columns.is_empty());
		CHECK(footer.groups.is_empty());
	}
}

TEST_CASE("[Parquet][Format] A footer cut at any place, with a size that fits") {
	check_cut_footer(own_footer, sizeof(own_footer), OWN_PLACE);
	check_cut_footer(foreign_footer, sizeof(foreign_footer), FOREIGN_PLACE);
}

// True if every place lies between the magic and the footer and the numbers of records fit.
static bool is_footer_sound(const ParquetFooter &p_footer, int64_t p_data_end) {
	if (p_footer.unreadable.size() != p_footer.columns.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_footer.columns.size(); i++) {
		if ((p_footer.columns[i].value_type == 0) == p_footer.unreadable[i].is_empty()) {
			return false;
		}
	}
	int64_t records = 0;
	for (const ParquetGroup &group : p_footer.groups) {
		if (group.first_record != records || group.record_count < 0 || group.parts.size() != p_footer.columns.size()) {
			return false;
		}
		records += group.record_count;
		for (uint32_t i = 0; i < group.parts.size(); i++) {
			const ParquetColumnPart &part = group.parts[i];
			if (part.packed_size == 0) {
				if (p_footer.columns[i].value_type != 0 && group.record_count > 0) {
					return false;
				}
				continue;
			}
			const int64_t start = part.dictionary_offset != 0 ? part.dictionary_offset : part.values_offset;
			if (start < 4 || part.values_offset < start || part.packed_size < 0 || start > p_data_end || part.packed_size > p_data_end - start || part.values_offset >= start + part.packed_size || part.value_count != group.record_count || part.compression > 2) {
				return false;
			}
		}
	}
	return records == p_footer.record_count;
}

static void check_changed_footer(const uint8_t *p_footer, uint32_t p_size, int p_place) {
	LocalVector<uint8_t> file = make_file(p_footer, p_size, p_place);
	for (uint32_t i = 0; i < p_size; i++) {
		const uint8_t old_byte = p_footer[i];
		const uint8_t new_bytes[] = { 0x00, 0xFF, uint8_t(old_byte ^ 0x80) };
		for (const uint8_t new_byte : new_bytes) {
			INFO(i, " ", int(new_byte));
			file[uint32_t(p_place) + i] = new_byte;
			ParquetFooter footer;
			String message;
			const Error error = read_bytes(file.ptr(), file.size(), footer, message);
			if (error == OK) {
				CHECK(is_footer_sound(footer, p_place));
			} else {
				CHECK(error == ERR_FILE_CORRUPT);
				CHECK_FALSE(message.is_empty());
				CHECK(footer.columns.is_empty());
			}
		}
		file[uint32_t(p_place) + i] = old_byte;
	}
}

TEST_CASE("[Parquet][Format] Every byte of a footer changed: an error or places inside the file") {
	check_changed_footer(own_footer, sizeof(own_footer), OWN_PLACE);
	check_changed_footer(foreign_footer, sizeof(foreign_footer), FOREIGN_PLACE);
}

// One INT64 column `level` in one group of 2 records, 16 bytes at 4, with one part of it changed.
struct FooterRecipe {
	String second_name;
	int physical_type = 2;
	int converted_type = -1;
	int logical_type = 0;
	int compression = 0;
	int encoding = 0;
	bool has_encoding = true;
	bool has_metadata = true;
	bool in_other_file = false;
	bool encrypted = false;
	int64_t values_offset = 4;
	int64_t dictionary_offset = -1;
	int64_t packed_size = 16;
	int64_t value_count = 2;
	int64_t record_count = 2;
	int64_t total_count = 2;
	int chunk_type = -1;
	int chunk_count = -1;
};

static LocalVector<uint8_t> make_footer(const FooterRecipe &p_recipe) {
	LocalVector<uint8_t> bytes;
	ParquetThriftWriter writer(bytes);
	const int column_count = p_recipe.second_name.is_empty() ? 1 : 2;
	writer.write_i32(1, 1);
	writer.begin_list(2, PARQUET_THRIFT_STRUCT, uint32_t(column_count) + 1);
	writer.begin_item();
	writer.write_text(4, "schema");
	writer.write_i32(5, column_count);
	writer.end_struct();
	for (int i = 0; i < column_count; i++) {
		writer.begin_item();
		writer.write_i32(1, p_recipe.physical_type);
		writer.write_i32(3, 1);
		writer.write_text(4, i == 0 ? CharString("level") : p_recipe.second_name.utf8());
		if (p_recipe.converted_type >= 0) {
			writer.write_i32(6, p_recipe.converted_type);
		}
		if (p_recipe.logical_type > 0) {
			writer.begin_struct(10);
			writer.begin_struct(p_recipe.logical_type);
			writer.end_struct();
			writer.end_struct();
		}
		writer.end_struct();
	}
	writer.write_i64(3, p_recipe.total_count);
	writer.begin_list(4, PARQUET_THRIFT_STRUCT, 1);
	writer.begin_item();
	const int chunk_count = p_recipe.chunk_count >= 0 ? p_recipe.chunk_count : column_count;
	writer.begin_list(1, PARQUET_THRIFT_STRUCT, uint32_t(chunk_count));
	for (int i = 0; i < chunk_count; i++) {
		writer.begin_item();
		if (p_recipe.in_other_file) {
			writer.write_text(1, "other.parquet");
		}
		writer.write_i64(2, 0);
		if (p_recipe.has_metadata) {
			writer.begin_struct(3);
			writer.write_i32(1, p_recipe.chunk_type >= 0 ? p_recipe.chunk_type : p_recipe.physical_type);
			writer.begin_list(2, PARQUET_THRIFT_I32, p_recipe.has_encoding ? 2 : 0);
			if (p_recipe.has_encoding) {
				writer.write_i64(3);
				writer.write_i64(p_recipe.encoding);
			}
			writer.begin_list(3, PARQUET_THRIFT_BINARY, 1);
			writer.write_text("level");
			writer.write_i32(4, p_recipe.compression);
			writer.write_i64(5, p_recipe.value_count);
			writer.write_i64(6, 16);
			writer.write_i64(7, p_recipe.packed_size);
			writer.write_i64(9, p_recipe.values_offset);
			if (p_recipe.dictionary_offset >= 0) {
				writer.write_i64(11, p_recipe.dictionary_offset);
			}
			writer.end_struct();
		}
		if (p_recipe.encrypted) {
			writer.begin_struct(8);
			writer.end_struct();
		}
		writer.end_struct();
	}
	writer.write_i64(2, 16);
	writer.write_i64(3, p_recipe.record_count);
	writer.end_struct();
	writer.end_struct();
	return bytes;
}

static String get_reason(const FooterRecipe &p_recipe) {
	ParquetFooter footer;
	String message;
	if (read_footer(make_footer(p_recipe), footer, message, 20) != OK) {
		return "ERROR " + message;
	}
	return is_footer_sound(footer, 20) ? footer.unreadable[footer.unreadable.size() - 1] : String("NOT SOUND");
}

TEST_CASE("[Parquet][Format] A column that cannot be read names the reason") {
	CHECK(get_reason(FooterRecipe()) == "");
	FooterRecipe recipe;
	recipe.physical_type = 4;
	CHECK(get_reason(recipe) == "holds values of the type FLOAT");
	recipe.physical_type = 99;
	CHECK(get_reason(recipe) == "holds values of the type 99");

	recipe = FooterRecipe();
	recipe.converted_type = 14;
	CHECK(get_reason(recipe) == "holds values of the type UINT_64");
	recipe.converted_type = -1;
	recipe.logical_type = 10;
	CHECK(get_reason(recipe) == "holds values of the type INTEGER");
	// Text by either annotation; the older one has the number 0.
	recipe = FooterRecipe();
	recipe.physical_type = 6;
	recipe.converted_type = 0;
	CHECK(get_reason(recipe) == "");
	recipe.converted_type = -1;
	recipe.logical_type = 1;
	CHECK(get_reason(recipe) == "");
	recipe.logical_type = 12;
	CHECK(get_reason(recipe) == "holds values of the type JSON");

	recipe = FooterRecipe();
	recipe.compression = 6;
	CHECK(get_reason(recipe) == "");
	recipe.compression = 2;
	CHECK(get_reason(recipe) == "");
	recipe.compression = 1;
	CHECK(get_reason(recipe) == "uses the compression SNAPPY");
	recipe.compression = 77;
	CHECK(get_reason(recipe) == "uses the compression 77");

	recipe = FooterRecipe();
	recipe.encoding = 5;
	CHECK(get_reason(recipe) == "uses the encoding DELTA_BINARY_PACKED");
	recipe.encoding = 55;
	CHECK(get_reason(recipe) == "uses the encoding 55");
	recipe.encoding = 3;
	CHECK(get_reason(recipe) == "uses the encoding RLE");
	recipe.has_encoding = false;
	CHECK(get_reason(recipe) == "names no encoding");

	recipe = FooterRecipe();
	recipe.in_other_file = true;
	CHECK(get_reason(recipe) == "is stored in another file");
	recipe = FooterRecipe();
	recipe.encrypted = true;
	CHECK(get_reason(recipe) == "is encrypted");
	recipe.has_metadata = false;
	CHECK(get_reason(recipe) == "is encrypted");

	// A dictionary would lose the second column without a word.
	recipe = FooterRecipe();
	recipe.second_name = "price";
	CHECK(get_reason(recipe) == "");
	recipe.second_name = "level";
	CHECK(get_reason(recipe) == "has the name of another column");
}

TEST_CASE("[Parquet][Format] Wrong places and numbers are a broken file") {
	FooterRecipe recipe;
	recipe.dictionary_offset = 0; // Some programs write 0 for "no dictionary".
	CHECK(get_reason(recipe) == "");
	recipe.dictionary_offset = 4;
	recipe.values_offset = 10;
	CHECK(get_reason(recipe) == "");
	recipe.values_offset = 4;
	CHECK(get_reason(recipe).begins_with("ERROR "));

	const int64_t wrong_offsets[] = { INT64_MIN, -1, 0, 3, 5, 20, 21, INT64_MAX };
	for (const int64_t offset : wrong_offsets) {
		INFO(offset);
		recipe = FooterRecipe();
		recipe.values_offset = offset;
		CHECK(get_reason(recipe).contains("has a wrong place in group 1"));
	}
	const int64_t wrong_sizes[] = { INT64_MIN, -1, 0, 17, INT64_MAX };
	for (const int64_t size : wrong_sizes) {
		INFO(size);
		recipe = FooterRecipe();
		recipe.packed_size = size;
		CHECK(get_reason(recipe).contains("has a wrong place in group 1"));
	}
	recipe = FooterRecipe();
	recipe.value_count = 3;
	CHECK(get_reason(recipe).contains("wrong number of values"));
	recipe = FooterRecipe();
	recipe.total_count = 3;
	CHECK(get_reason(recipe).contains("do not hold all records"));
	recipe.total_count = 1;
	CHECK(get_reason(recipe).contains("wrong number of records"));
	recipe.total_count = -1;
	CHECK(get_reason(recipe).contains("the number of records is wrong"));
	recipe = FooterRecipe();
	recipe.record_count = -1;
	CHECK(get_reason(recipe).contains("wrong number of records"));
	recipe = FooterRecipe();
	recipe.chunk_type = 5;
	CHECK(get_reason(recipe).contains("has another type in group 1"));
	recipe = FooterRecipe();
	recipe.chunk_count = 2;
	CHECK(get_reason(recipe).contains("group 1 has 2 columns, the table has 1"));
	recipe = FooterRecipe();
	recipe.has_metadata = false;
	CHECK(get_reason(recipe).contains("the required field 3 is missing"));

	// A group without records needs no place.
	recipe = FooterRecipe();
	recipe.record_count = 0;
	recipe.total_count = 0;
	recipe.value_count = 0;
	recipe.packed_size = 0;
	recipe.values_offset = 0;
	CHECK(get_reason(recipe) == "");
}

TEST_CASE("[Parquet][Format] Wrong footer sizes") {
	ParquetFooter footer;
	String message;
	LocalVector<uint8_t> file = make_file(own_footer, sizeof(own_footer), OWN_PLACE);
	const uint32_t size_place = file.size() - 8;
	const uint32_t wrong_sizes[] = { 0, file.size() - 11, 0x7FFFFFFF, 0xFFFFFFFF };
	for (const uint32_t size : wrong_sizes) {
		INFO(size);
		encode_uint32(size, file.ptr() + size_place);
		CHECK(read_bytes(file.ptr(), file.size(), footer, message) == ERR_FILE_CORRUPT);
		CHECK(message.contains(itos(size)));
	}

	const uint32_t limit = 64 * 1024 * 1024;
	file.clear();
	file.resize_initialized(limit + 13);
	memcpy(file.ptr(), "PAR1", 4);
	encode_uint32(limit + 1, file.ptr() + limit + 5);
	memcpy(file.ptr() + limit + 9, "PAR1", 4);
	CHECK(read_bytes(file.ptr(), file.size(), footer, message) == ERR_OUT_OF_MEMORY);
	CHECK(message == "the list of columns takes 65 MiB, at most 64 MiB are allowed");
}

TEST_CASE("[Parquet][Format] Deep values and huge counts in the footer") {
	ParquetFooter footer;
	String message;
	// The unknown field 15 holds a list in a list, 1000 deep.
	LocalVector<uint8_t> bytes;
	bytes.push_back(0xF9);
	for (int i = 0; i < 1000; i++) {
		bytes.push_back(0x19);
	}
	bytes.push_back(0x00);
	CHECK(read_footer(bytes, footer, message) == ERR_FILE_CORRUPT);
	CHECK(message.contains("nested too deep"));

	// The list of columns says it has 4294967295 items.
	const uint8_t huge_list[] = { 0x15, 0x02, 0x19, 0xFC, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F, 0x00 };
	bytes = LocalVector<uint8_t>(Span<uint8_t>(huge_list, sizeof(huge_list)));
	CHECK(read_footer(bytes, footer, message) == ERR_FILE_CORRUPT);
	CHECK(message == "the list of columns is broken: wrong bytes at 9");

	// A name that is no UTF-8: an error without a print.
	bytes = make_footer(FooterRecipe());
	for (uint32_t i = 0; i + 5 <= bytes.size(); i++) {
		if (memcmp(bytes.ptr() + i, "level", 5) == 0) {
			bytes[i] = 0xC0;
			break;
		}
	}
	CHECK(read_footer(bytes, footer, message, 20) == ERR_FILE_CORRUPT);
	CHECK(message.contains("is not valid UTF-8"));
}

TEST_CASE("[Parquet][Format] Valid and broken UTF-8") {
	const char *valid[] = { "", "level", "St\xC3\xA4rke", "\xE2\x82\xAC", "\xED\x9F\xBF", "\xEE\x80\x80", "\xF0\x9F\x97\xA1", "\xF4\x8F\xBF\xBF" };
	for (const char *text : valid) {
		CHECK(ParquetFormat::is_valid_text(reinterpret_cast<const uint8_t *>(text), strlen(text)));
	}
	const char *broken[] = { "\x80", "\xC3", "\xC0\x80", "\xC1\xBF", "\xC3(", "\xE0\x9F\xBF", "\xE2\x82", "\xED\xA0\x80", "\xF0\x8F\xBF\xBF", "\xF0\x9F\x97", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\xFF" };
	for (const char *text : broken) {
		CHECK_FALSE(ParquetFormat::is_valid_text(reinterpret_cast<const uint8_t *>(text), strlen(text)));
	}
	const uint8_t zero[] = { 'a', 0, 'b' };
	CHECK_FALSE(ParquetFormat::is_valid_text(zero, sizeof(zero)));
}

TEST_CASE("[Parquet][Format] Thrift: every kind of field is written, read and skipped") {
	LocalVector<uint8_t> bytes;
	ParquetThriftWriter writer(bytes);
	const int64_t numbers[] = { 0, -1, 1, 63, -64, 64, INT32_MIN, INT32_MAX, INT64_MIN, INT64_MAX };
	writer.write_bool(1, true);
	writer.write_bool(2, false);
	writer.begin_list(3, PARQUET_THRIFT_I64, uint32_t(std_size(numbers)));
	for (const int64_t number : numbers) {
		writer.write_i64(number);
	}
	writer.begin_struct(4);
	writer.write_i32(20, -5); // Too far for the short form.
	writer.end_struct();
	writer.write_text(5, "sword");
	writer.end_struct();

	ParquetThriftReader reader(bytes.ptr(), bytes.size());
	ParquetThriftField field;
	REQUIRE(reader.next_field(field));
	CHECK(reader.read_bool(field));
	REQUIRE(reader.next_field(field));
	CHECK_FALSE(reader.read_bool(field));
	REQUIRE(reader.next_field(field));
	REQUIRE(reader.read_list(field, PARQUET_THRIFT_I64) == std_size(numbers));
	for (const int64_t number : numbers) {
		CHECK(reader.read_i64() == number);
	}
	REQUIRE(reader.next_field(field));
	ParquetThriftField inner;
	REQUIRE(reader.next_field(inner));
	CHECK(inner.id == 20);
	CHECK(reader.read_i32(inner) == -5);
	CHECK_FALSE(reader.next_field(inner));
	REQUIRE(reader.next_field(field));
	CHECK(field.id == 5);
	CHECK(reader.read_text(field) == "sword");
	CHECK_FALSE(reader.next_field(field));
	CHECK_FALSE(reader.is_failed());
	CHECK(reader.get_position() == bytes.size());

	// The same bytes, and all other types, skipped. A bool has a byte in a list, but none as a field.
	const uint8_t others[] = {
		0x13, 0x7F, // i8
		0x14, 0x80, 0x01, // i16
		0x17, 1, 2, 3, 4, 5, 6, 7, 8, // double
		0x19, 0x21, 0x01, 0x02, // list of two bools
		0x1A, 0x15, 0x02, // set of one i32
		0x1B, 0x01, 0x85, 0x01, 'a', 0x02, // map, text to i32
		0x1B, 0x00, // empty map
		0x1D, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, // uuid
		0x11, // bool
		0x00
	};
	const Span<uint8_t> inputs[] = { Span<uint8_t>(bytes.ptr(), bytes.size()), Span<uint8_t>(others, sizeof(others)) };
	const int field_counts[] = { 5, 9 };
	for (int i = 0; i < 2; i++) {
		ParquetThriftReader skipper(inputs[i].ptr(), inputs[i].size());
		ParquetThriftField skipped;
		int count = 0;
		while (skipper.next_field(skipped)) {
			skipper.skip(skipped);
			count++;
		}
		CHECK_FALSE(skipper.is_failed());
		CHECK(count == field_counts[i]);
		CHECK(skipper.get_position() == inputs[i].size());
	}

	// More than 64 bits, and a number too large for 32 bits.
	const uint8_t too_long[] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x02 };
	ParquetThriftReader long_reader(too_long, sizeof(too_long));
	CHECK(long_reader.read_varint() == 0);
	CHECK(long_reader.is_failed());
	const uint8_t too_large[] = { 0x80, 0x80, 0x80, 0x80, 0x10 };
	ParquetThriftReader large_reader(too_large, sizeof(too_large));
	CHECK(large_reader.read_i32() == 0);
	CHECK(large_reader.is_failed());
}

} // namespace TestParquet
