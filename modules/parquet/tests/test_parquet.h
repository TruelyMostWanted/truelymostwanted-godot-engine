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

#include "../parquet_deserializer.h"
#include "../parquet_encoding.h"
#include "../parquet_format.h"
#include "../parquet_options.h"
#include "../parquet_reader.h"
#include "../parquet_request.h"
#include "../parquet_serializer.h"
#include "../parquet_writer.h"

#include "core/config/project_settings.h"
#include "core/error/error_macros.h"
#include "core/io/compression.h"
#include "core/io/data_mapper.h"
#include "core/io/data_table.h"
#include "core/io/dir_access.h"
#include "core/io/file_access_memory.h"
#include "core/io/marshalls.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/os/os.h"
#include "tests/core/io/test_data_time_item.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#include <cfloat>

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

// The whole file of a table with the same columns and no records, and the entry `truely.records_per_group` with 65536 (#2728).
// clang-format off
static const uint8_t own_empty_file[] = {
	0x50, 0x41, 0x52, 0x31, 0x15, 0x02, 0x19, 0x4c, 0x48, 0x06, 0x73, 0x63, 0x68, 0x65, 0x6d, 0x61,
	0x15, 0x06, 0x00, 0x15, 0x0c, 0x25, 0x02, 0x18, 0x09, 0x69, 0x74, 0x65, 0x6d, 0x5f, 0x6e, 0x61,
	0x6d, 0x65, 0x25, 0x00, 0x4c, 0x1c, 0x00, 0x00, 0x00, 0x15, 0x04, 0x25, 0x02, 0x18, 0x05, 0x6c,
	0x65, 0x76, 0x65, 0x6c, 0x00, 0x15, 0x04, 0x25, 0x02, 0x18, 0x05, 0x70, 0x72, 0x69, 0x63, 0x65,
	0x00, 0x16, 0x00, 0x19, 0x0c, 0x19, 0x1c, 0x18, 0x18, 0x74, 0x72, 0x75, 0x65, 0x6c, 0x79, 0x2e,
	0x72, 0x65, 0x63, 0x6f, 0x72, 0x64, 0x73, 0x5f, 0x70, 0x65, 0x72, 0x5f, 0x67, 0x72, 0x6f, 0x75,
	0x70, 0x18, 0x05, 0x36, 0x35, 0x35, 0x33, 0x36, 0x00, 0x18, 0x13, 0x74, 0x72, 0x75, 0x65, 0x6c,
	0x79, 0x2d, 0x67, 0x6f, 0x64, 0x6f, 0x74, 0x2d, 0x65, 0x6e, 0x67, 0x69, 0x6e, 0x65, 0x00, 0x7b,
	0x00, 0x00, 0x00, 0x50, 0x41, 0x52, 0x31,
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
	written.records_per_group = 65536; // The file holds it as `truely.records_per_group`.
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
	CHECK(footer.records_per_group == 65536);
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

// The pages this engine writes for `get_own_page_values()` and `get_own_kind_values()`, one part per column, behind `PAR1`.
// pyarrow 27.0.0 reads the same values out of them, with its check of the checksums on.
// clang-format off
static const uint8_t own_pages[] = {
	0x50, 0x41, 0x52, 0x31, 0x15, 0x00, 0x15, 0x3a, 0x15, 0x3a, 0x15, 0x9b, 0x82, 0xc7, 0x42, 0x1c,
	0x15, 0x06, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x07,
	0x05, 0x00, 0x00, 0x00, 0x53, 0x77, 0x6f, 0x72, 0x64, 0x03, 0x00, 0x00, 0x00, 0x42, 0x6f, 0x77,
	0x03, 0x00, 0x00, 0x00, 0x41, 0x78, 0x65, 0x15, 0x00, 0x15, 0x2c, 0x15, 0x2c, 0x15, 0xb5, 0xae,
	0x98, 0xca, 0x08, 0x1c, 0x15, 0x06, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x00, 0x00, 0x02, 0x00,
	0x00, 0x00, 0x03, 0x05, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x15, 0x3c, 0x15, 0x3c, 0x15, 0x9d, 0xd3, 0xf4, 0x94, 0x0d,
	0x1c, 0x15, 0x06, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03,
	0x07, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x0c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
// clang-format on

// clang-format off
static const uint8_t own_kinds[] = {
	0x50, 0x41, 0x52, 0x31, 0x15, 0x00, 0x15, 0x16, 0x15, 0x16, 0x15, 0x9a, 0x8a, 0x89, 0xda, 0x03,
	0x1c, 0x15, 0x28, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x03,
	0xef, 0x18, 0x01, 0x29, 0x49, 0x02, 0x15, 0x04, 0x15, 0x30, 0x15, 0x30, 0x15, 0x80, 0x9d, 0xf2,
	0xb4, 0x0e, 0x3c, 0x15, 0x06, 0x15, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8,
	0x3f, 0x15, 0x00, 0x15, 0x1c, 0x15, 0x1c, 0x15, 0xd4, 0xa6, 0xe2, 0xf7, 0x0e, 0x1c, 0x15, 0x28,
	0x15, 0x10, 0x15, 0x06, 0x15, 0x06, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x07, 0x77, 0x77, 0x07,
	0x02, 0x05, 0x24, 0x49, 0x92, 0x24, 0x15, 0x04, 0x15, 0x3a, 0x15, 0x3a, 0x15, 0xa8, 0x81, 0x84,
	0xeb, 0x06, 0x3c, 0x15, 0x06, 0x15, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x53, 0x77, 0x6f,
	0x72, 0x64, 0x03, 0x00, 0x00, 0x00, 0x42, 0x6f, 0x77, 0x09, 0x00, 0x00, 0x00, 0xc3, 0x84, 0x78,
	0x74, 0x65, 0x20, 0xe2, 0x82, 0xac, 0x15, 0x00, 0x15, 0x1c, 0x15, 0x1c, 0x15, 0xa4, 0xef, 0xad,
	0xea, 0x0e, 0x1c, 0x15, 0x28, 0x15, 0x10, 0x15, 0x06, 0x15, 0x06, 0x00, 0x00, 0x02, 0x00, 0x00,
	0x00, 0x28, 0x01, 0x02, 0x07, 0x24, 0x49, 0x56, 0x55, 0x55, 0x00, 0x15, 0x04, 0x15, 0x1e, 0x15,
	0x1e, 0x15, 0xfc, 0xbe, 0x8d, 0xc8, 0x0a, 0x3c, 0x15, 0x06, 0x15, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0xff, 0x15, 0x00, 0x15,
	0x1c, 0x15, 0x1c, 0x15, 0x8b, 0xf8, 0xcb, 0xcd, 0x07, 0x1c, 0x15, 0x28, 0x15, 0x10, 0x15, 0x06,
	0x15, 0x06, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x07, 0xbb, 0xbb, 0x0b, 0x02, 0x05, 0x24, 0x49,
	0x92, 0x24, 0x15, 0x00, 0x15, 0x0c, 0x15, 0x0c, 0x15, 0xfb, 0xc7, 0xc2, 0xea, 0x0b, 0x1c, 0x15,
	0x28, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x28, 0x00, 0x15,
	0x04, 0x15, 0x10, 0x15, 0x10, 0x15, 0xe0, 0xd9, 0xbe, 0xfe, 0x0d, 0x3c, 0x15, 0x02, 0x15, 0x00,
	0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x15, 0x10, 0x15, 0x10,
	0x15, 0x90, 0xf4, 0xb4, 0xef, 0x0e, 0x1c, 0x15, 0x28, 0x15, 0x10, 0x15, 0x06, 0x15, 0x06, 0x00,
	0x00, 0x02, 0x00, 0x00, 0x00, 0x28, 0x01, 0x00, 0x28,
};
// clang-format on

// The same table of 5 records as pyarrow 27.0.0 writes it (without the footer), once per compression and version of the pages.
// Its columns: `item_name` with a dictionary, `level`, `price` (needs every value), `weight`, `on`. No checksums.
// clang-format off
static const uint8_t foreign_v1_none[] = {
	0x50, 0x41, 0x52, 0x31, 0x15, 0x04, 0x15, 0x2e, 0x15, 0x2e, 0x4c, 0x15, 0x06, 0x15, 0x00, 0x12,
	0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x53, 0x77, 0x6f, 0x72, 0x64, 0x03, 0x00, 0x00, 0x00, 0x42,
	0x6f, 0x77, 0x03, 0x00, 0x00, 0x00, 0x41, 0x78, 0x65, 0x15, 0x00, 0x15, 0x14, 0x15, 0x14, 0x2c,
	0x15, 0x0a, 0x15, 0x10, 0x15, 0x06, 0x15, 0x06, 0x1c, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
	0x03, 0x1b, 0x02, 0x03, 0x84, 0x00, 0x15, 0x00, 0x15, 0x4c, 0x15, 0x4c, 0x2c, 0x15, 0x0a, 0x15,
	0x00, 0x15, 0x06, 0x15, 0x06, 0x1c, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x1d, 0x03,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff,
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x15,
	0x00, 0x15, 0x50, 0x15, 0x50, 0x2c, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x1c, 0x00,
	0x00, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x0c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x15, 0x4c, 0x15, 0x4c,
	0x2c, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x1c, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00,
	0x00, 0x03, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xe0, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x08, 0x40, 0x15, 0x00, 0x15, 0x0e, 0x15, 0x0e, 0x2c, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x06,
	0x15, 0x06, 0x1c, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x1d, 0x0d,
};
// clang-format on

// clang-format off
static const uint8_t foreign_v1_zstd[] = {
	0x50, 0x41, 0x52, 0x31, 0x15, 0x04, 0x15, 0x2e, 0x15, 0x40, 0x4c, 0x15, 0x06, 0x15, 0x00, 0x12,
	0x00, 0x00, 0x28, 0xb5, 0x2f, 0xfd, 0x20, 0x17, 0xb9, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x53,
	0x77, 0x6f, 0x72, 0x64, 0x03, 0x00, 0x00, 0x00, 0x42, 0x6f, 0x77, 0x03, 0x00, 0x00, 0x00, 0x41,
	0x78, 0x65, 0x15, 0x00, 0x15, 0x14, 0x15, 0x26, 0x2c, 0x15, 0x0a, 0x15, 0x10, 0x15, 0x06, 0x15,
	0x06, 0x1c, 0x00, 0x00, 0x00, 0x28, 0xb5, 0x2f, 0xfd, 0x20, 0x0a, 0x51, 0x00, 0x00, 0x02, 0x00,
	0x00, 0x00, 0x03, 0x1b, 0x02, 0x03, 0x84, 0x00, 0x15, 0x00, 0x15, 0x4c, 0x15, 0x4a, 0x2c, 0x15,
	0x0a, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x1c, 0x00, 0x00, 0x00, 0x28, 0xb5, 0x2f, 0xfd, 0x20,
	0x26, 0xe5, 0x00, 0x00, 0x98, 0x02, 0x00, 0x00, 0x00, 0x03, 0x1d, 0x03, 0x00, 0x07, 0x00, 0xff,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x03, 0x10, 0x00, 0x59, 0x0c, 0x3c, 0x70, 0x01,
	0x15, 0x00, 0x15, 0x50, 0x15, 0x40, 0x2c, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x1c,
	0x00, 0x00, 0x00, 0x28, 0xb5, 0x2f, 0xfd, 0x20, 0x28, 0xbd, 0x00, 0x00, 0x80, 0x0a, 0x00, 0x0f,
	0x00, 0x0c, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x54, 0x02,
	0x00, 0x03, 0x01, 0x15, 0x00, 0x15, 0x4c, 0x15, 0x4c, 0x2c, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x06,
	0x15, 0x06, 0x1c, 0x00, 0x00, 0x00, 0x28, 0xb5, 0x2f, 0xfd, 0x20, 0x26, 0xed, 0x00, 0x00, 0xa8,
	0x02, 0x00, 0x00, 0x00, 0x03, 0x1d, 0x00, 0xe0, 0x3f, 0x00, 0x80, 0x00, 0x40, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x08, 0x40, 0x03, 0x10, 0x00, 0x03, 0xcf, 0xb8, 0x8c, 0x15, 0x00, 0x15, 0x0e,
	0x15, 0x20, 0x2c, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x1c, 0x00, 0x00, 0x00, 0x28,
	0xb5, 0x2f, 0xfd, 0x20, 0x07, 0x39, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x1d, 0x0d,
};
// clang-format on

// clang-format off
static const uint8_t foreign_v1_gzip[] = {
	0x50, 0x41, 0x52, 0x31, 0x15, 0x04, 0x15, 0x2e, 0x15, 0x4e, 0x4c, 0x15, 0x06, 0x15, 0x00, 0x12,
	0x00, 0x00, 0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x0a, 0x63, 0x65, 0x60, 0x60,
	0x08, 0x2e, 0xcf, 0x2f, 0x4a, 0x61, 0x06, 0x32, 0x9c, 0xf2, 0xcb, 0x41, 0x94, 0x63, 0x45, 0x2a,
	0x00, 0x7c, 0xcd, 0xd9, 0x40, 0x17, 0x00, 0x00, 0x00, 0x15, 0x00, 0x15, 0x14, 0x15, 0x3c, 0x2c,
	0x15, 0x0a, 0x15, 0x10, 0x15, 0x06, 0x15, 0x06, 0x1c, 0x00, 0x00, 0x00, 0x1f, 0x8b, 0x08, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x02, 0x0a, 0x63, 0x62, 0x60, 0x60, 0x60, 0x96, 0x66, 0x62, 0x6e, 0x61,
	0x00, 0x00, 0xeb, 0x47, 0x7b, 0x81, 0x0a, 0x00, 0x00, 0x00, 0x15, 0x00, 0x15, 0x4c, 0x15, 0x4a,
	0x2c, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x1c, 0x00, 0x00, 0x00, 0x1f, 0x8b, 0x08,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x0a, 0x63, 0x62, 0x60, 0x60, 0x60, 0x96, 0x65, 0x66, 0x80,
	0x00, 0x76, 0x28, 0xfd, 0x1f, 0x0a, 0xa0, 0x5c, 0x07, 0x00, 0x5a, 0x37, 0xbc, 0x74, 0x26, 0x00,
	0x00, 0x00, 0x15, 0x00, 0x15, 0x50, 0x15, 0x44, 0x2c, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x06, 0x15,
	0x06, 0x1c, 0x00, 0x00, 0x00, 0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x0a, 0xe3,
	0x62, 0x80, 0x00, 0x7e, 0x28, 0xcd, 0x03, 0xa5, 0x19, 0xa1, 0x34, 0x13, 0x94, 0x06, 0x00, 0x4d,
	0x8c, 0xa0, 0x1a, 0x28, 0x00, 0x00, 0x00, 0x15, 0x00, 0x15, 0x4c, 0x15, 0x50, 0x2c, 0x15, 0x0a,
	0x15, 0x00, 0x15, 0x06, 0x15, 0x06, 0x1c, 0x00, 0x00, 0x00, 0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x02, 0x0a, 0x63, 0x62, 0x60, 0x60, 0x60, 0x96, 0x65, 0x00, 0x83, 0x07, 0xf6, 0x10,
	0x9a, 0xa1, 0x01, 0x4a, 0x3b, 0x40, 0x28, 0x0e, 0x07, 0x00, 0x77, 0xde, 0xba, 0xa4, 0x26, 0x00,
	0x00, 0x00, 0x15, 0x00, 0x15, 0x0e, 0x15, 0x36, 0x2c, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x06, 0x15,
	0x06, 0x1c, 0x00, 0x00, 0x00, 0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x0a, 0x63,
	0x62, 0x60, 0x60, 0x60, 0x96, 0xe5, 0x05, 0x00, 0xaf, 0x60, 0x68, 0x89, 0x07, 0x00, 0x00, 0x00,
};
// clang-format on

// clang-format off
static const uint8_t foreign_v2_zstd[] = {
	0x50, 0x41, 0x52, 0x31, 0x15, 0x04, 0x15, 0x2e, 0x15, 0x40, 0x4c, 0x15, 0x06, 0x15, 0x00, 0x12,
	0x00, 0x00, 0x28, 0xb5, 0x2f, 0xfd, 0x20, 0x17, 0xb9, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x53,
	0x77, 0x6f, 0x72, 0x64, 0x03, 0x00, 0x00, 0x00, 0x42, 0x6f, 0x77, 0x03, 0x00, 0x00, 0x00, 0x41,
	0x78, 0x65, 0x15, 0x06, 0x15, 0x0c, 0x15, 0x0c, 0x5c, 0x15, 0x0a, 0x15, 0x02, 0x15, 0x0a, 0x15,
	0x10, 0x15, 0x04, 0x15, 0x00, 0x12, 0x1c, 0x00, 0x00, 0x00, 0x03, 0x1b, 0x02, 0x03, 0x84, 0x00,
	0x15, 0x06, 0x15, 0x44, 0x15, 0x42, 0x5c, 0x15, 0x0a, 0x15, 0x02, 0x15, 0x0a, 0x15, 0x00, 0x15,
	0x04, 0x15, 0x00, 0x11, 0x1c, 0x00, 0x00, 0x00, 0x03, 0x1d, 0x28, 0xb5, 0x2f, 0xfd, 0x20, 0x20,
	0xb5, 0x00, 0x00, 0x68, 0x03, 0x00, 0x07, 0x00, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x40, 0x03, 0x10, 0x00, 0x59, 0x0c, 0x3c, 0x60, 0x01, 0x15, 0x06, 0x15, 0x50, 0x15, 0x40, 0x5c,
	0x15, 0x0a, 0x15, 0x00, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x00, 0x15, 0x00, 0x11, 0x1c, 0x00, 0x00,
	0x00, 0x28, 0xb5, 0x2f, 0xfd, 0x20, 0x28, 0xbd, 0x00, 0x00, 0x80, 0x0a, 0x00, 0x0f, 0x00, 0x0c,
	0x00, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x54, 0x02, 0x00, 0x03,
	0x01, 0x15, 0x06, 0x15, 0x44, 0x15, 0x44, 0x5c, 0x15, 0x0a, 0x15, 0x02, 0x15, 0x0a, 0x15, 0x00,
	0x15, 0x04, 0x15, 0x00, 0x12, 0x1c, 0x00, 0x00, 0x00, 0x03, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0xe0, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x40, 0x15, 0x06, 0x15, 0x06, 0x15,
	0x06, 0x5c, 0x15, 0x0a, 0x15, 0x02, 0x15, 0x0a, 0x15, 0x00, 0x15, 0x04, 0x15, 0x00, 0x12, 0x1c,
	0x00, 0x00, 0x00, 0x03, 0x1d, 0x0d,
};
// clang-format on

// 48 records from 0 in steps of 3 by pyarrow 27.0.0: a dictionary of 8 values, then 5 pages without it.
// clang-format off
static const uint8_t foreign_fallback[] = {
	0x50, 0x41, 0x52, 0x31, 0x15, 0x04, 0x15, 0x80, 0x01, 0x15, 0x80, 0x01, 0x4c, 0x15, 0x10, 0x15,
	0x00, 0x12, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x12, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x15, 0x06, 0x15, 0x0e, 0x15, 0x0e, 0x5c, 0x15, 0x10, 0x15, 0x00, 0x15,
	0x10, 0x15, 0x10, 0x15, 0x04, 0x15, 0x00, 0x12, 0x1c, 0x00, 0x00, 0x00, 0x10, 0x01, 0x03, 0x03,
	0x88, 0xc6, 0xfa, 0x15, 0x06, 0x15, 0x84, 0x01, 0x15, 0x84, 0x01, 0x5c, 0x15, 0x10, 0x15, 0x00,
	0x15, 0x10, 0x15, 0x00, 0x15, 0x04, 0x15, 0x00, 0x12, 0x1c, 0x00, 0x00, 0x00, 0x10, 0x01, 0x18,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1e,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x24,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x27, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2a,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x15,
	0x06, 0x15, 0x84, 0x01, 0x15, 0x84, 0x01, 0x5c, 0x15, 0x10, 0x15, 0x00, 0x15, 0x10, 0x15, 0x00,
	0x15, 0x04, 0x15, 0x00, 0x12, 0x1c, 0x00, 0x00, 0x00, 0x10, 0x01, 0x30, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x33, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x39, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3c, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x42, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x45, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x15, 0x06, 0x15, 0x84, 0x01,
	0x15, 0x84, 0x01, 0x5c, 0x15, 0x10, 0x15, 0x00, 0x15, 0x10, 0x15, 0x00, 0x15, 0x04, 0x15, 0x00,
	0x12, 0x1c, 0x00, 0x00, 0x00, 0x10, 0x01, 0x48, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4b,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x51,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x57,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5d,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x15, 0x06, 0x15, 0x84, 0x01, 0x15, 0x84, 0x01, 0x5c,
	0x15, 0x10, 0x15, 0x00, 0x15, 0x10, 0x15, 0x00, 0x15, 0x04, 0x15, 0x00, 0x12, 0x1c, 0x00, 0x00,
	0x00, 0x10, 0x01, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x63, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x69, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x6c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x6f, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x72, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x75, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x15, 0x06, 0x15, 0x84, 0x01, 0x15, 0x84, 0x01, 0x5c, 0x15, 0x10, 0x15, 0x00,
	0x15, 0x10, 0x15, 0x00, 0x15, 0x04, 0x15, 0x00, 0x12, 0x1c, 0x00, 0x00, 0x00, 0x10, 0x01, 0x78,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7e,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x81, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x84,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x87, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8a,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
// clang-format on

struct ForeignFile {
	const char *name;
	const uint8_t *bytes;
	uint32_t size;
	ParquetOptions::CompressionKind compression;
	// Of the five columns: where the part starts and how long it is. Only the first one has a dictionary.
	int places[5];
	int sizes[5];
	int first_values_offset;
};

static const ForeignFile foreign_files[] = {
	{ "v1_none", foreign_v1_none, sizeof(foreign_v1_none), ParquetOptions::COMPRESSION_NONE, { 4, 70, 127, 186, 243 }, { 66, 57, 59, 57, 26 }, 41 },
	{ "v1_zstd", foreign_v1_zstd, sizeof(foreign_v1_zstd), ParquetOptions::COMPRESSION_ZSTD, { 4, 88, 144, 195, 252 }, { 84, 56, 51, 57, 35 }, 50 },
	{ "v1_gzip", foreign_v1_gzip, sizeof(foreign_v1_gzip), ParquetOptions::COMPRESSION_GZIP, { 4, 106, 162, 215, 274 }, { 102, 56, 53, 59, 46 }, 57 },
	{ "v2_zstd", foreign_v2_zstd, sizeof(foreign_v2_zstd), ParquetOptions::COMPRESSION_ZSTD, { 4, 80, 137, 193, 251 }, { 76, 57, 56, 58, 27 }, 50 },
};

static ParquetColumnPart get_foreign_part(const ForeignFile &p_file, int p_column) {
	const int place = p_file.places[p_column];
	return make_part(p_column == 0 ? p_file.first_values_offset : place, p_column == 0 ? place : 0, p_file.sizes[p_column], 5, p_file.compression);
}

static ParquetColumnPart get_fallback_part() {
	return make_part(84, 4, 571, 48, ParquetOptions::COMPRESSION_NONE);
}

static ParquetColumnValues make_values(Variant::Type p_type, std::initializer_list<Variant> p_values) {
	ParquetColumnValues values;
	values.reset(p_type);
	for (const Variant &value : p_values) {
		CHECK(values.append(value) == OK);
	}
	return values;
}

static ParquetColumnValues get_foreign_values(int p_column) {
	switch (p_column) {
		case 0:
			return make_values(Variant::STRING, { "Sword", "Bow", Variant(), "Sword", "Axe" });
		case 1:
			return make_values(Variant::INT, { 3, Variant(), 7, -1, int64_t(4611686018427387904) });
		case 2:
			return make_values(Variant::INT, { 10, 15, 12, 1, 2 });
		case 3:
			return make_values(Variant::FLOAT, { 0.5, Variant(), -0.0, 2.0, 3.0 });
		default:
			return make_values(Variant::BOOL, { true, Variant(), false, true, true });
	}
}

static ParquetColumn get_foreign_column(int p_column) {
	return ParquetFormat::make_column("column", get_foreign_values(p_column).type, p_column != 2);
}

// `own_pages`: `item_name`, `level`, `price`.
static ParquetColumnValues get_own_page_values(int p_column) {
	switch (p_column) {
		case 0:
			return make_values(Variant::STRING, { "Sword", "Bow", "Axe" });
		case 1:
			return make_values(Variant::INT, { 3, Variant(), 7 });
		default:
			return make_values(Variant::INT, { 10, 15, 12 });
	}
}

static const ParquetColumnPart own_page_parts[] = {
	make_part(4, 0, 51, 3, ParquetOptions::COMPRESSION_NONE),
	make_part(55, 0, 45, 3, ParquetOptions::COMPRESSION_NONE),
	make_part(100, 0, 53, 3, ParquetOptions::COMPRESSION_NONE),
};
// The bytes behind the header of each page.
static const uint32_t own_page_body_sizes[] = { 29, 22, 30 };

// `own_kinds`: `on`, `weight`, `kind`, `raw`, `gone`, `one` with 20 records.
static ParquetColumnValues get_own_kind_values(int p_column) {
	static constexpr Variant::Type TYPES[] = { Variant::BOOL, Variant::FLOAT, Variant::STRING, Variant::PACKED_BYTE_ARRAY, Variant::INT, Variant::INT };
	const Variant weights[] = { -0.0, 0.0, 1.5, Variant() };
	const Variant kinds[] = { "Sword", "Bow", String::utf8("\xC3\x84xte \xE2\x82\xAC") };
	const Variant raws[] = { PackedByteArray(), PackedByteArray({ 0, 1 }), Variant(), PackedByteArray({ 0xFF }) };
	ParquetColumnValues values;
	values.reset(TYPES[p_column]);
	for (int i = 0; i < 20; i++) {
		const Variant records[] = { i == 4 ? Variant() : Variant(i % 3 == 0), weights[i % 4], i < 9 ? kinds[i % 3] : kinds[1], raws[i % 4], Variant(), 7 };
		CHECK(values.append(records[p_column]) == OK);
	}
	return values;
}

static const ParquetColumnPart own_kind_parts[] = {
	make_part(4, 0, 34, 20, ParquetOptions::COMPRESSION_NONE),
	make_part(81, 38, 80, 20, ParquetOptions::COMPRESSION_NONE),
	make_part(166, 118, 85, 20, ParquetOptions::COMPRESSION_NONE),
	make_part(237, 203, 71, 20, ParquetOptions::COMPRESSION_NONE),
	make_part(274, 0, 29, 20, ParquetOptions::COMPRESSION_NONE),
	make_part(330, 303, 58, 20, ParquetOptions::COMPRESSION_NONE),
};

static int64_t get_part_start(const ParquetColumnPart &p_part) {
	return p_part.dictionary_offset > 0 ? p_part.dictionary_offset : p_part.values_offset;
}

static Ref<FileAccessMemory> open_bytes(const uint8_t *p_bytes, uint64_t p_size) {
	Ref<FileAccessMemory> file;
	file.instantiate();
	file->open_custom(p_bytes, p_size);
	return file;
}

// Reads all pages into one list, `r_counts` gets the number of records of each page.
static Error read_column(const Ref<FileAccess> &p_file, const ParquetColumn &p_column, const ParquetColumnPart &p_part, ParquetColumnValues &r_values, LocalVector<int64_t> &r_counts, String &r_message) {
	r_values.reset(Variant::Type(p_column.value_type));
	r_counts.clear();
	ParquetPageReader reader;
	Error error = reader.open(p_file, p_column, p_part, r_message);
	while (error == OK) {
		error = reader.next_page(r_message);
		if (error == ERR_FILE_EOF) {
			return OK;
		}
		if (error != OK) {
			break;
		}
		ParquetColumnValues page;
		error = reader.read_page(page, r_message);
		if (error != OK) {
			return page.size() == 0 ? error : ERR_BUG;
		}
		if (reader.get_first_record() != int64_t(r_values.size()) || reader.get_record_count() != int64_t(page.size())) {
			return ERR_BUG;
		}
		r_counts.push_back(page.size());
		for (uint32_t i = 0; i < page.size(); i++) {
			r_values.append(page.get_value(i));
		}
	}
	return error;
}

// Numbers are compared by their bits: -0.0 is not 0.0, and NaN is NaN.
static bool is_same_value(const Variant &p_a, const Variant &p_b) {
	if (p_a.get_type() != p_b.get_type()) {
		return false;
	}
	if (p_a.get_type() == Variant::FLOAT) {
		const double a = p_a;
		const double b = p_b;
		return memcmp(&a, &b, sizeof(double)) == 0;
	}
	return p_a == p_b;
}

// The first record that differs, -1 if there is none, -2 for another type or size.
static int64_t find_difference(const ParquetColumnValues &p_values, const ParquetColumnValues &p_expected) {
	if (p_values.type != p_expected.type || p_values.size() != p_expected.size()) {
		return -2;
	}
	for (uint32_t i = 0; i < p_expected.size(); i++) {
		if (!is_same_value(p_values.get_value(i), p_expected.get_value(i))) {
			return i;
		}
	}
	return -1;
}

struct EncodedPart {
	// A file: `PAR1`, then the part.
	LocalVector<uint8_t> file;
	ParquetColumnPart part;
	int64_t unpacked_size = 0;
	int64_t wrong_record = 0;
	String message;
};

static Error encode_part(const ParquetColumnValues &p_values, ParquetOptions::CompressionKind p_compression, EncodedPart &r_encoded, bool p_can_be_missing = true) {
	r_encoded.file = LocalVector<uint8_t>({ 'P', 'A', 'R', '1' });
	return ParquetPages::encode_column(ParquetFormat::make_column("column", p_values.type, p_can_be_missing), p_values, p_compression, 4, r_encoded.file, r_encoded.part, r_encoded.unpacked_size, r_encoded.wrong_record, r_encoded.message);
}

// Writes the values and reads them back. The numbers of records of the pages.
static LocalVector<int64_t> check_round_trip(const ParquetColumnValues &p_values, ParquetOptions::CompressionKind p_compression, bool p_can_be_missing = true) {
	LocalVector<int64_t> counts;
	EncodedPart encoded;
	CHECK(encode_part(p_values, p_compression, encoded, p_can_be_missing) == OK);
	CHECK(encoded.message == "");
	CHECK(encoded.wrong_record == -1);
	CHECK(encoded.part.packed_size == int64_t(encoded.file.size()) - 4);
	CHECK(encoded.part.value_count == int64_t(p_values.size()));
	if (p_compression == ParquetOptions::COMPRESSION_NONE) {
		CHECK(encoded.unpacked_size == encoded.part.packed_size);
	}
	if (p_values.size() > 0) {
		CHECK(encoded.part.compression == uint8_t(p_compression));
		CHECK(get_part_start(encoded.part) == 4);
	}
	ParquetColumnValues values;
	String message;
	const Ref<FileAccess> file = open_bytes(encoded.file.ptr(), encoded.file.size());
	CHECK(read_column(file, ParquetFormat::make_column("column", p_values.type, p_can_be_missing), encoded.part, values, counts, message) == OK);
	CHECK(message == "");
	CHECK(find_difference(values, p_values) == -1);
	return counts;
}

static void check_own_part(const uint8_t *p_file, uint32_t p_file_size, const ParquetColumnPart &p_part, const ParquetColumnValues &p_values) {
	const ParquetColumn column = ParquetFormat::make_column("column", p_values.type);
	const int64_t start = get_part_start(p_part);
	// What is already there stays.
	LocalVector<uint8_t> bytes;
	bytes.push_back(0xAA);
	ParquetColumnPart part;
	int64_t unpacked_size = 0;
	int64_t wrong_record = 0;
	String message;
	REQUIRE(ParquetPages::encode_column(column, p_values, ParquetOptions::COMPRESSION_NONE, start, bytes, part, unpacked_size, wrong_record, message) == OK);
	REQUIRE(int64_t(bytes.size()) == p_part.packed_size + 1);
	CHECK(bytes[0] == 0xAA);
	CHECK(memcmp(bytes.ptr() + 1, p_file + start, size_t(p_part.packed_size)) == 0);
	CHECK(part.values_offset == p_part.values_offset);
	CHECK(part.dictionary_offset == p_part.dictionary_offset);
	CHECK(part.packed_size == p_part.packed_size);
	CHECK(part.value_count == p_part.value_count);
	CHECK(part.compression == p_part.compression);
	CHECK(unpacked_size == p_part.packed_size);

	ParquetColumnValues values;
	LocalVector<int64_t> counts;
	CHECK(read_column(open_bytes(p_file, p_file_size), column, p_part, values, counts, message) == OK);
	CHECK(find_difference(values, p_values) == -1);
	CHECK(counts.size() == 1);
}

TEST_CASE("[Parquet][Encoding] Our pages have exactly these bytes and are read back") {
	for (int i = 0; i < 3; i++) {
		INFO(i);
		check_own_part(own_pages, sizeof(own_pages), own_page_parts[i], get_own_page_values(i));
	}
	for (int i = 0; i < 6; i++) {
		INFO(i);
		check_own_part(own_kinds, sizeof(own_kinds), own_kind_parts[i], get_own_kind_values(i));
	}
}

TEST_CASE("[Parquet][Encoding] The pages of another program") {
	for (const ForeignFile &foreign : foreign_files) {
		const Ref<FileAccess> file = open_bytes(foreign.bytes, foreign.size);
		for (int i = 0; i < 5; i++) {
			INFO(foreign.name, " ", i);
			ParquetColumnValues values;
			LocalVector<int64_t> counts;
			String message;
			CHECK(read_column(file, get_foreign_column(i), get_foreign_part(foreign, i), values, counts, message) == OK);
			CHECK(message == "");
			CHECK(find_difference(values, get_foreign_values(i)) == -1);
		}
	}

	// From the second page on the dictionary was full, so the values follow as they are.
	ParquetColumnValues values;
	LocalVector<int64_t> counts;
	String message;
	CHECK(read_column(open_bytes(foreign_fallback, sizeof(foreign_fallback)), ParquetFormat::make_column("n", Variant::INT), get_fallback_part(), values, counts, message) == OK);
	CHECK(counts.size() == 6);
	REQUIRE(values.size() == 48);
	for (int i = 0; i < 48; i++) {
		CHECK(values.get_value(i) == Variant(i * 3));
	}
}

static constexpr Variant::Type COLUMN_TYPES[] = { Variant::BOOL, Variant::INT, Variant::FLOAT, Variant::STRING, Variant::PACKED_BYTE_ARRAY };
static constexpr ParquetOptions::CompressionKind COMPRESSIONS[] = { ParquetOptions::COMPRESSION_NONE, ParquetOptions::COMPRESSION_ZSTD, ParquetOptions::COMPRESSION_GZIP };

static Variant make_value(Variant::Type p_type, int p_number) {
	switch (p_type) {
		case Variant::BOOL:
			return p_number % 2 == 1;
		case Variant::INT:
			return int64_t(p_number) * 1000003 - 5;
		case Variant::FLOAT:
			return p_number * 0.25 - 1.0;
		case Variant::STRING:
			return "item " + itos(p_number);
		default: {
			PackedByteArray bytes;
			bytes.push_back(uint8_t(p_number & 0xFF));
			bytes.push_back(uint8_t((p_number >> 8) & 0xFF));
			bytes.push_back(uint8_t((p_number >> 16) & 0xFF));
			return bytes;
		}
	}
}

// 0 = no value is missing, 1 = every third, 2 = all.
static ParquetColumnValues make_many_values(Variant::Type p_type, int p_count, int p_different, int p_missing) {
	ParquetColumnValues values;
	values.reset(p_type);
	for (int i = 0; i < p_count; i++) {
		const bool is_missing = p_missing == 2 || (p_missing == 1 && i % 3 == 1);
		values.append(is_missing ? Variant() : make_value(p_type, i % p_different));
	}
	return values;
}

TEST_CASE("[Parquet][Encoding] Write and read back: every type, every compression, missing values") {
	for (const Variant::Type type : COLUMN_TYPES) {
		for (const int count : { 0, 1, 7, 8, 9, 65536 }) {
			for (int missing = 0; missing < 3; missing++) {
				const ParquetColumnValues values = make_many_values(type, count, 1000, missing);
				for (const ParquetOptions::CompressionKind compression : COMPRESSIONS) {
					INFO(int(type), " ", count, " ", missing, " ", int(compression));
					const LocalVector<int64_t> counts = check_round_trip(values, compression);
					CHECK(counts.size() == (count > 0 ? 1 : 0));
					if (missing == 0) {
						check_round_trip(values, compression, false);
					}
				}
			}
		}
	}
}

TEST_CASE("[Parquet][Encoding] Write and read back: few and many different values") {
	for (const Variant::Type type : COLUMN_TYPES) {
		for (const int different : { 1, 2, 3, 256, 257 }) {
			for (int missing = 0; missing < 2; missing++) {
				INFO(int(type), " ", different, " ", missing);
				const ParquetColumnValues values = make_many_values(type, 3000, different, missing);
				for (const ParquetOptions::CompressionKind compression : COMPRESSIONS) {
					check_round_trip(values, compression);
				}
				EncodedPart encoded;
				REQUIRE(encode_part(values, ParquetOptions::COMPRESSION_NONE, encoded) == OK);
				CHECK((encoded.part.dictionary_offset == 4) == (type != Variant::BOOL));
			}
		}
	}
	// Only different values: a dictionary would make the part larger.
	EncodedPart encoded;
	REQUIRE(encode_part(make_many_values(Variant::INT, 1000, 1000, 0), ParquetOptions::COMPRESSION_NONE, encoded) == OK);
	CHECK(encoded.part.dictionary_offset == 0);
	CHECK(encoded.part.values_offset == 4);
}

TEST_CASE("[Parquet][Encoding] Write and read back: special values") {
	PackedByteArray long_bytes;
	for (int i = 0; i < 300; i++) {
		long_bytes.push_back(uint8_t(i & 0xFF));
	}
	const String mark = String::chr(0xFEFF);
	const ParquetColumnValues lists[] = {
		make_values(Variant::INT, { int64_t(INT64_MIN), int64_t(INT64_MAX), 0, -1, Variant() }),
		make_values(Variant::FLOAT, { Math::NaN, Math::INF, -Math::INF, -0.0, 0.0, DBL_MAX, DBL_MIN, Math::NaN, Variant() }),
		make_values(Variant::STRING, { "", String::utf8("St\xC3\xA4rke"), mark, mark + "a", mark + mark + "a", "a" + mark, String::utf8("\xF0\x9F\x97\xA1"), Variant() }),
		make_values(Variant::PACKED_BYTE_ARRAY, { PackedByteArray(), PackedByteArray({ 0 }), PackedByteArray({ 0, 0 }), long_bytes, Variant() }),
	};
	for (const ParquetColumnValues &list : lists) {
		// Once as they are, once through a dictionary.
		for (const int times : { 1, 20 }) {
			ParquetColumnValues values;
			values.reset(list.type);
			for (uint32_t i = 0; i < list.size() * uint32_t(times); i++) {
				values.append(list.get_value(i % list.size()));
			}
			INFO(int(list.type), " ", times);
			for (const ParquetOptions::CompressionKind compression : COMPRESSIONS) {
				check_round_trip(values, compression);
			}
			EncodedPart encoded;
			REQUIRE(encode_part(values, ParquetOptions::COMPRESSION_NONE, encoded) == OK);
			CHECK((encoded.part.dictionary_offset != 0) == (times > 1));
		}
	}
}

TEST_CASE("[Parquet][Encoding] The packed bytes: zstd, and gzip without the operating system") {
	const ParquetColumnValues values = make_many_values(Variant::STRING, 1000, 1000, 0);
	EncodedPart zstd;
	REQUIRE(encode_part(values, ParquetOptions::COMPRESSION_ZSTD, zstd) == OK);
	CHECK(zstd.unpacked_size > zstd.part.packed_size);
	EncodedPart gzip;
	REQUIRE(encode_part(values, ParquetOptions::COMPRESSION_GZIP, gzip) == OK);
	CHECK(gzip.unpacked_size > gzip.part.packed_size);

	const auto find_body = [](const EncodedPart &p_encoded, std::initializer_list<uint8_t> p_start) -> int64_t {
		for (uint32_t i = 4; i < 64 && i + p_start.size() <= p_encoded.file.size(); i++) {
			if (memcmp(p_encoded.file.ptr() + i, p_start.begin(), p_start.size()) == 0) {
				return i;
			}
		}
		return -1;
	};
	CHECK(find_body(zstd, { 0x28, 0xB5, 0x2F, 0xFD }) > 0);
	const int64_t gzip_place = find_body(gzip, { 0x1F, 0x8B, 0x08 });
	REQUIRE(gzip_place > 0);
	CHECK(gzip.file[uint32_t(gzip_place) + 9] == 255);
}

TEST_CASE("[Parquet][Encoding] Large columns get many pages") {
	const ParquetColumnValues numbers = make_many_values(Variant::INT, 200000, 200000, 0);
	LocalVector<int64_t> counts = check_round_trip(numbers, ParquetOptions::COMPRESSION_NONE);
	REQUIRE(counts.size() == 2);
	CHECK(counts[0] == 131072);
	CHECK(counts[1] == 68928);

	// The number of records ends a page of small values: bool, two different texts, nothing at all.
	for (const ParquetColumnValues &values : { make_many_values(Variant::BOOL, 131073, 2, 0), make_many_values(Variant::STRING, 131073, 2, 1), make_many_values(Variant::INT, 131073, 2, 2) }) {
		counts = check_round_trip(values, ParquetOptions::COMPRESSION_ZSTD);
		REQUIRE(counts.size() == 2);
		CHECK(counts[0] == 131072);
		CHECK(counts[1] == 1);
	}

	// A value above 1 MiB gets its own page.
	const ParquetColumnValues texts = make_values(Variant::STRING, { "a", String("x").repeat(2 * 1024 * 1024), "b" });
	for (const ParquetOptions::CompressionKind compression : COMPRESSIONS) {
		counts = check_round_trip(texts, compression);
		REQUIRE(counts.size() == 3);
		CHECK(counts[0] == 1);
		CHECK(counts[1] == 1);
		CHECK(counts[2] == 1);
	}
}

TEST_CASE("[Parquet][Encoding] A page that is passed over is not unpacked") {
	const ParquetColumn column = ParquetFormat::make_column("column", Variant::INT);
	const ParquetColumnValues numbers = make_many_values(Variant::INT, 200000, 200000, 0);
	EncodedPart encoded;
	REQUIRE(encode_part(numbers, ParquetOptions::COMPRESSION_NONE, encoded) == OK);
	// Inside the body of the first page, which has 1 MiB of values.
	memset(encoded.file.ptr() + 100, 0xFF, 1000000);
	const Ref<FileAccess> file = open_bytes(encoded.file.ptr(), encoded.file.size());
	ParquetPageReader reader;
	ParquetColumnValues page;
	String message;
	REQUIRE(reader.open(file, column, encoded.part, message) == OK);
	REQUIRE(reader.next_page(message) == OK);
	CHECK(reader.get_first_record() == 0);
	CHECK(reader.get_record_count() == 131072);
	REQUIRE(reader.next_page(message) == OK);
	CHECK(reader.get_first_record() == 131072);
	CHECK(reader.get_record_count() == 68928);
	REQUIRE(reader.read_page(page, message) == OK);
	REQUIRE(page.size() == 68928);
	CHECK(page.get_value(0) == numbers.get_value(131072));
	CHECK(page.get_value(68927) == numbers.get_value(199999));
	CHECK(reader.next_page(message) == ERR_FILE_EOF);
	CHECK(reader.get_record_count() == 0);

	REQUIRE(reader.open(file, column, encoded.part, message) == OK);
	REQUIRE(reader.next_page(message) == OK);
	CHECK(reader.read_page(page, message) == ERR_FILE_CORRUPT);
	CHECK(message == "the page at 4 has changed bytes, its checksum is wrong");
	CHECK(page.size() == 0);

	// The dictionary waits until a page needs it.
	const ForeignFile &foreign = foreign_files[1];
	LocalVector<uint8_t> broken = LocalVector<uint8_t>(Span<uint8_t>(foreign.bytes, foreign.size));
	broken[18] = 0; // The first byte of the packed dictionary.
	REQUIRE(reader.open(open_bytes(broken.ptr(), broken.size()), get_foreign_column(0), get_foreign_part(foreign, 0), message) == OK);
	CHECK(reader.next_page(message) == OK);
	CHECK(reader.read_page(page, message) == ERR_FILE_CORRUPT);
	CHECK(message == "the page at 4 cannot be unpacked");
}

TEST_CASE("[Parquet][Encoding] Two columns read in turn from one file") {
	const Ref<FileAccess> file = open_bytes(foreign_fallback, sizeof(foreign_fallback));
	const ParquetColumn column = ParquetFormat::make_column("n", Variant::INT);
	ParquetPageReader readers[2];
	ParquetColumnValues page;
	String message;
	REQUIRE(readers[0].open(file, column, get_fallback_part(), message) == OK);
	REQUIRE(readers[1].open(file, column, get_fallback_part(), message) == OK);
	REQUIRE(readers[1].next_page(message) == OK);
	for (int i = 0; i < 5; i++) {
		for (int k = 0; k < 2; k++) {
			REQUIRE(readers[k].next_page(message) == OK);
			REQUIRE(readers[k].read_page(page, message) == OK);
			CHECK(readers[k].get_first_record() == (i + k) * 8);
			CHECK(page.get_value(0) == Variant((i + k) * 24));
		}
	}
}

static void check_cut_part(const uint8_t *p_file, const ParquetColumn &p_column, const ParquetColumnPart &p_part) {
	const int64_t start = get_part_start(p_part);
	for (int64_t length = 0; length < p_part.packed_size; length++) {
		INFO(length);
		// Its own memory, so that a read behind the end is one.
		const LocalVector<uint8_t> bytes = LocalVector<uint8_t>(Span<uint8_t>(p_file, uint64_t(start + length)));
		const Ref<FileAccess> file = open_bytes(bytes.ptr(), bytes.size());
		ParquetColumnValues values;
		LocalVector<int64_t> counts;
		String message;
		CHECK(read_column(file, p_column, p_part, values, counts, message) == ERR_FILE_CORRUPT);
		CHECK(message == "the values are outside the file");
		// The footer says the same wrong size.
		ParquetColumnPart part = p_part;
		part.packed_size = length;
		CHECK(read_column(file, p_column, part, values, counts, message) == ERR_FILE_CORRUPT);
		CHECK_FALSE(message.is_empty());
	}
}

// The last `p_body_size` bytes are covered by the checksum.
static void check_changed_part(const uint8_t *p_file, uint32_t p_size, const ParquetColumn &p_column, const ParquetColumnPart &p_part, uint32_t p_body_size = 0) {
	LocalVector<uint8_t> bytes = LocalVector<uint8_t>(Span<uint8_t>(p_file, p_size));
	const uint32_t start = uint32_t(get_part_start(p_part));
	const uint32_t end = start + uint32_t(p_part.packed_size);
	for (uint32_t i = start; i < end; i++) {
		const uint8_t old_byte = bytes[i];
		const uint8_t new_bytes[] = { 0x00, 0xFF, uint8_t(old_byte ^ 0x80) };
		for (const uint8_t new_byte : new_bytes) {
			if (new_byte == old_byte) {
				continue;
			}
			INFO(i, " ", int(new_byte));
			bytes[i] = new_byte;
			ParquetColumnValues values;
			LocalVector<int64_t> counts;
			String message;
			const Error error = read_column(open_bytes(bytes.ptr(), bytes.size()), p_column, p_part, values, counts, message);
			if (error == OK) {
				CHECK(int64_t(values.size()) == p_part.value_count);
				CHECK(i < end - p_body_size);
			} else {
				CHECK((error == ERR_FILE_CORRUPT || error == ERR_UNAVAILABLE || error == ERR_OUT_OF_MEMORY));
				CHECK_FALSE(message.is_empty());
			}
			if (i >= end - p_body_size) {
				CHECK(error == ERR_FILE_CORRUPT);
				CHECK(message.contains("checksum"));
			}
		}
		bytes[i] = old_byte;
	}
}

TEST_CASE("[Parquet][Encoding] Our pages cut at any place or with any byte changed") {
	ErrorDetector detector;
	for (int i = 0; i < 3; i++) {
		INFO(i);
		const ParquetColumn column = ParquetFormat::make_column("column", get_own_page_values(i).type);
		check_cut_part(own_pages, column, own_page_parts[i]);
		check_changed_part(own_pages, sizeof(own_pages), column, own_page_parts[i], own_page_body_sizes[i]);
	}
	for (int i = 0; i < 6; i++) {
		INFO(i);
		const ParquetColumn column = ParquetFormat::make_column("column", get_own_kind_values(i).type);
		check_cut_part(own_kinds, column, own_kind_parts[i]);
		check_changed_part(own_kinds, sizeof(own_kinds), column, own_kind_parts[i]);
	}
	for (const ParquetOptions::CompressionKind compression : { ParquetOptions::COMPRESSION_ZSTD, ParquetOptions::COMPRESSION_GZIP }) {
		INFO(int(compression));
		EncodedPart encoded;
		REQUIRE(encode_part(get_own_kind_values(2), compression, encoded) == OK);
		const ParquetColumn column = ParquetFormat::make_column("column", Variant::STRING);
		check_cut_part(encoded.file.ptr(), column, encoded.part);
		check_changed_part(encoded.file.ptr(), encoded.file.size(), column, encoded.part);
	}
	CHECK_FALSE(detector.has_error);
}

// These pages have no checksum, so every wrong byte reaches the decoder.
TEST_CASE("[Parquet][Encoding] Pages of another program cut at any place or with any byte changed") {
	ErrorDetector detector;
	for (const ForeignFile &foreign : foreign_files) {
		for (int i = 0; i < 5; i++) {
			INFO(foreign.name, " ", i);
			check_cut_part(foreign.bytes, get_foreign_column(i), get_foreign_part(foreign, i));
			check_changed_part(foreign.bytes, foreign.size, get_foreign_column(i), get_foreign_part(foreign, i));
		}
	}
	const ParquetColumn column = ParquetFormat::make_column("n", Variant::INT);
	check_cut_part(foreign_fallback, column, get_fallback_part());
	check_changed_part(foreign_fallback, sizeof(foreign_fallback), column, get_fallback_part());
	CHECK_FALSE(detector.has_error);
}

// A page made by hand, without a checksum.
struct PageRecipe {
	// 0 = data, 1 = index, 2 = dictionary, 3 = data V2.
	int type = 0;
	// INT32_MIN = the size of the body.
	int32_t unpacked_size = INT32_MIN;
	int32_t packed_size = INT32_MIN;
	int32_t value_count = 2;
	int encoding = 0;
	int level_encoding = 3;
	int statistics_size = 0;
	// Only V2. `is_packed`: -1 = the header does not say it.
	int missing_count = 0;
	int levels_size = 0;
	int repeated_size = 0;
	int is_packed = -1;
	PackedByteArray body;

	PageRecipe(int p_type, int p_encoding, const PackedByteArray &p_body) :
			type(p_type), encoding(p_encoding), body(p_body) {}
};

static void append_page(const PageRecipe &p_page, LocalVector<uint8_t> &r_bytes) {
	const int32_t size = int32_t(p_page.body.size());
	ParquetThriftWriter writer(r_bytes);
	writer.write_i32(1, p_page.type);
	writer.write_i32(2, p_page.unpacked_size == INT32_MIN ? size : p_page.unpacked_size);
	writer.write_i32(3, p_page.packed_size == INT32_MIN ? size : p_page.packed_size);
	if (p_page.type == 0) {
		writer.begin_struct(5);
		writer.write_i32(1, p_page.value_count);
		writer.write_i32(2, p_page.encoding);
		writer.write_i32(3, p_page.level_encoding);
		writer.write_i32(4, 3);
		if (p_page.statistics_size > 0) {
			writer.begin_struct(5);
			writer.write_text(1, String("x").repeat(p_page.statistics_size).utf8());
			writer.end_struct();
		}
		writer.end_struct();
	} else if (p_page.type == 1) {
		writer.begin_struct(6);
		writer.end_struct();
	} else if (p_page.type == 2) {
		writer.begin_struct(7);
		writer.write_i32(1, p_page.value_count);
		writer.write_i32(2, p_page.encoding);
		writer.end_struct();
	} else if (p_page.type == 3) {
		writer.begin_struct(8);
		writer.write_i32(1, p_page.value_count);
		writer.write_i32(2, p_page.missing_count);
		writer.write_i32(3, p_page.value_count);
		writer.write_i32(4, p_page.encoding);
		writer.write_i32(5, p_page.levels_size);
		writer.write_i32(6, p_page.repeated_size);
		if (p_page.is_packed >= 0) {
			writer.write_bool(7, p_page.is_packed == 1);
		}
		writer.end_struct();
	}
	writer.end_struct();
	for (const uint8_t byte : p_page.body) {
		r_bytes.push_back(byte);
	}
}

struct HandReader {
	ParquetColumn column = ParquetFormat::make_column("column", Variant::INT);
	ParquetOptions::CompressionKind compression = ParquetOptions::COMPRESSION_NONE;
	int64_t value_count = 2;
	Error error = OK;
	ParquetColumnValues values;

	// The message, empty if it worked. The footer names no dictionary.
	String read(std::initializer_list<PageRecipe> p_pages) {
		LocalVector<uint8_t> bytes = LocalVector<uint8_t>({ 'P', 'A', 'R', '1' });
		for (const PageRecipe &page : p_pages) {
			append_page(page, bytes);
		}
		LocalVector<int64_t> counts;
		String message;
		ErrorDetector detector;
		error = read_column(open_bytes(bytes.ptr(), bytes.size()), column, make_part(4, 0, int64_t(bytes.size()) - 4, value_count, compression), values, counts, message);
		CHECK_FALSE(detector.has_error);
		CHECK((error == OK) == message.is_empty());
		return message;
	}
	bool has(std::initializer_list<Variant> p_values) const {
		return error == OK && find_difference(values, make_values(values.type, p_values)) == -1;
	}
};

static PackedByteArray join_bytes(const PackedByteArray &p_first, const PackedByteArray &p_second) {
	PackedByteArray bytes = p_first;
	bytes.append_array(p_second);
	return bytes;
}

static PackedByteArray make_ints(std::initializer_list<int64_t> p_numbers) {
	PackedByteArray bytes;
	for (const int64_t number : p_numbers) {
		uint8_t number_bytes[8];
		encode_uint64(uint64_t(number), number_bytes);
		for (const uint8_t byte : number_bytes) {
			bytes.push_back(byte);
		}
	}
	return bytes;
}

// The marks of two records that are both there, then `p_values`.
static PackedByteArray make_body(const PackedByteArray &p_values) {
	return join_bytes(PackedByteArray({ 2, 0, 0, 0, 0x03, 0x03 }), p_values);
}

static PackedByteArray pack_bytes(const PackedByteArray &p_bytes, Compression::Mode p_mode) {
	PackedByteArray packed;
	packed.resize_initialized(Compression::get_max_compressed_buffer_size(p_bytes.size(), p_mode));
	const int64_t size = Compression::compress(packed.ptrw(), p_bytes.ptr(), p_bytes.size(), p_mode);
	REQUIRE(size > 0);
	packed.resize_initialized(size);
	return packed;
}

TEST_CASE("[Parquet][Encoding] Wrong sizes and counts in the header of a page") {
	HandReader reader;
	const PageRecipe good(0, 0, make_body(make_ints({ 3, 7 })));
	CHECK(reader.read({ good }) == "");
	CHECK(reader.has({ 3, 7 }));

	PageRecipe page = good;
	page.unpacked_size = 64 * 1024 * 1024 + 1;
	CHECK(reader.read({ page }) == "the page at 4 takes more than 64 MiB");
	CHECK(reader.error == ERR_OUT_OF_MEMORY);
	page.unpacked_size = -1;
	CHECK(reader.read({ page }) == "the page at 4 has a negative size");
	CHECK(reader.error == ERR_FILE_CORRUPT);
	page.unpacked_size = 21;
	CHECK(reader.read({ page }) == "the page at 4 has two different sizes, but is not packed");
	CHECK(reader.error == ERR_FILE_CORRUPT);
	page.unpacked_size = 1000;
	page.packed_size = 1000;
	CHECK(reader.read({ page }) == "the page at 4 is longer than the column");
	CHECK(reader.error == ERR_FILE_CORRUPT);
	page = good;
	page.packed_size = -1;
	CHECK(reader.read({ page }) == "the page at 4 has a negative size");
	page.packed_size = 65 * 1024 * 1024 + 1;
	CHECK(reader.read({ page }) == "the page at 4 takes more than 64 MiB");
	CHECK(reader.error == ERR_OUT_OF_MEMORY);

	// A run of a few bytes could claim all of them.
	page = good;
	page.value_count = 2000000000;
	reader.value_count = 2000000000;
	CHECK(reader.read({ page }) == "the page at 4 takes more than 64 MiB");
	CHECK(reader.error == ERR_OUT_OF_MEMORY);
	reader.value_count = 2;
	page.value_count = -1;
	CHECK(reader.read({ page }) == "the page at 4 has a negative number of values");
	CHECK(reader.error == ERR_FILE_CORRUPT);
	PageRecipe dictionary(2, 0, make_ints({ 3, 7 }));
	dictionary.value_count = 2000000000;
	CHECK(reader.read({ dictionary, good }) == "the page at 4 takes more than 64 MiB");
	CHECK(reader.error == ERR_OUT_OF_MEMORY);

	reader.value_count = 1;
	CHECK(reader.read({ good }) == "the page at 4 has more records than the group");
	CHECK(reader.error == ERR_FILE_CORRUPT);
	reader.value_count = 3;
	CHECK(reader.read({ good }) == "the pages have 2 records, the group has 3");
	CHECK(reader.error == ERR_FILE_CORRUPT);
	reader.value_count = 2;

	// Other programs store long texts in the header.
	page = good;
	page.statistics_size = 10000;
	CHECK(reader.read({ page }) == "");
	CHECK(reader.has({ 3, 7 }));
	page.statistics_size = 2 * 1024 * 1024;
	CHECK(reader.read({ page }).begins_with("the page at 4 has a broken header"));
	CHECK(reader.error == ERR_FILE_CORRUPT);
}

TEST_CASE("[Parquet][Encoding] Pages without values are passed over") {
	HandReader reader;
	const PageRecipe good(0, 0, make_body(make_ints({ 3, 7 })));
	const PageRecipe index(1, 0, PackedByteArray({ 1, 2, 3 }));
	const PageRecipe unknown(9, 0, PackedByteArray({ 1, 2, 3 }));
	PageRecipe empty(0, 0, PackedByteArray());
	empty.value_count = 0;
	CHECK(reader.read({ index, unknown, empty, good, index }) == "");
	CHECK(reader.has({ 3, 7 }));

	// Bytes behind the values are no error.
	CHECK(reader.read({ PageRecipe(0, 0, make_body(make_ints({ 3, 7, 9 }))) }) == "");
	CHECK(reader.has({ 3, 7 }));
}

TEST_CASE("[Parquet][Encoding] Dictionaries: valid and broken") {
	HandReader reader;
	const PageRecipe dictionary(2, 0, make_ints({ 3, 7 }));
	const auto make_page = [](const PackedByteArray &p_numbers) {
		return PageRecipe(0, 8, make_body(p_numbers));
	};
	const PageRecipe good = make_page(PackedByteArray({ 1, 0x03, 0x02 }));
	CHECK(reader.read({ dictionary, good }) == "");
	CHECK(reader.has({ 3, 7 }));
	// The old number of the same encoding, in both kinds of pages.
	CHECK(reader.read({ PageRecipe(2, 2, make_ints({ 3, 7 })), PageRecipe(0, 2, good.body) }) == "");
	CHECK(reader.has({ 3, 7 }));
	CHECK(reader.read({ dictionary, make_page(PackedByteArray({ 32, 0x04, 1, 0, 0, 0 })) }) == "");
	CHECK(reader.has({ 7, 7 }));
	// One single value needs no bits.
	PageRecipe single(2, 0, make_ints({ 5 }));
	single.value_count = 1;
	CHECK(reader.read({ single, make_page(PackedByteArray({ 0, 0x04 })) }) == "");
	CHECK(reader.has({ 5, 5 }));
	// Without a value even the width is missing.
	CHECK(reader.read({ dictionary, PageRecipe(0, 8, PackedByteArray({ 2, 0, 0, 0, 0x04, 0x00 })) }) == "");
	CHECK(reader.has({ Variant(), Variant() }));

	const PackedByteArray wrong_numbers[] = {
		PackedByteArray({ 2, 0x03, 0x0C, 0x00 }), // 0 and 3, packed.
		PackedByteArray({ 2, 0x04, 0x02 }), // A run of 2.
		PackedByteArray({ 32, 0x04, 0xFF, 0xFF, 0xFF, 0xFF }),
		PackedByteArray({ 1, 0x00, 0x00, 0x00 }), // A run of length 0.
		PackedByteArray({ 1, 0x01, 0x01, 0x01 }), // No groups.
		PackedByteArray({ 1, 0x02, 0x00 }), // Only one number.
		PackedByteArray({ 1 }),
	};
	for (const PackedByteArray &numbers : wrong_numbers) {
		CHECK(reader.read({ dictionary, make_page(numbers) }).ends_with(" has a wrong number for a value of its dictionary"));
		CHECK(reader.error == ERR_FILE_CORRUPT);
	}
	CHECK(reader.read({ dictionary, make_page(PackedByteArray({ 33, 0x04, 0, 0, 0, 0, 0 })) }).ends_with(" has numbers of more than 32 bits"));
	CHECK(reader.error == ERR_FILE_CORRUPT);
	CHECK(reader.read({ dictionary, make_page(PackedByteArray()) }).ends_with(" has too few bytes for its values"));
	CHECK(reader.error == ERR_FILE_CORRUPT);

	CHECK(reader.read({ good }) == "the page at 4 needs a dictionary, but there is none");
	CHECK(reader.error == ERR_FILE_CORRUPT);
	reader.value_count = 4;
	CHECK(reader.read({ PageRecipe(0, 0, make_body(make_ints({ 3, 7 }))), dictionary, good }).ends_with(" is a dictionary behind other pages"));
	CHECK(reader.error == ERR_FILE_CORRUPT);
	reader.value_count = 2;
	CHECK(reader.read({ PageRecipe(2, 0, make_ints({ 3 })), good }) == "the page at 4 has too few bytes for its values");
	CHECK(reader.error == ERR_FILE_CORRUPT);
}

TEST_CASE("[Parquet][Encoding] Broken marks for missing values and broken texts") {
	HandReader reader;
	const PackedByteArray wrong_marks[] = {
		PackedByteArray({ 2, 0, 0, 0, 0x04, 0x02 }), // A level of 2.
		PackedByteArray({ 2, 0, 0, 0, 0x02, 0x01 }), // One mark for two records.
		PackedByteArray({ 0, 0, 0, 0 }),
		PackedByteArray({ 0xFF, 0xFF, 0xFF, 0xFF, 0x03, 0x03 }),
		PackedByteArray({ 2, 0 }),
	};
	for (const PackedByteArray &marks : wrong_marks) {
		CHECK(reader.read({ PageRecipe(0, 0, marks) }) == "the page at 4 has wrong marks for missing values");
		CHECK(reader.error == ERR_FILE_CORRUPT);
	}
	CHECK(reader.read({ PageRecipe(0, 0, make_body(make_ints({ 3 }))) }) == "the page at 4 has too few bytes for its values");
	CHECK(reader.error == ERR_FILE_CORRUPT);

	reader.column = ParquetFormat::make_column("column", Variant::STRING);
	CHECK(reader.read({ PageRecipe(0, 0, make_body(PackedByteArray({ 1, 0, 0, 0, 'a', 0, 0, 0, 0 }))) }) == "");
	CHECK(reader.has({ "a", "" }));
	CHECK(reader.read({ PageRecipe(0, 0, make_body(PackedByteArray({ 1, 0, 0, 0, 0xFF, 0, 0, 0, 0 }))) }) == "the page at 4 has a text that is not valid UTF-8");
	CHECK(reader.error == ERR_FILE_CORRUPT);
	CHECK(reader.read({ PageRecipe(0, 0, make_body(PackedByteArray({ 1, 0, 0, 0, 0, 0, 0, 0, 0 }))) }) == "the page at 4 has a text that is not valid UTF-8");
	CHECK(reader.read({ PageRecipe(0, 0, make_body(PackedByteArray({ 1, 0, 0, 0, 'a', 0xFF, 0xFF, 0xFF, 0xFF }))) }) == "the page at 4 has too few bytes for its values");
	CHECK(reader.error == ERR_FILE_CORRUPT);
}

TEST_CASE("[Parquet][Encoding] An encoding that is not read is named") {
	HandReader reader;
	const PackedByteArray body = make_body(make_ints({ 3, 7 }));
	CHECK(reader.read({ PageRecipe(0, 5, body) }) == "uses the encoding DELTA_BINARY_PACKED");
	CHECK(reader.error == ERR_UNAVAILABLE);
	CHECK(reader.read({ PageRecipe(0, 99, body) }) == "uses the encoding 99");
	CHECK(reader.error == ERR_UNAVAILABLE);
	CHECK(reader.read({ PageRecipe(2, 8, body) }) == "uses the encoding RLE_DICTIONARY");
	CHECK(reader.error == ERR_UNAVAILABLE);

	// The marks do not matter in a column that needs every value.
	PageRecipe page(0, 0, body);
	page.level_encoding = 4;
	CHECK(reader.read({ page }) == "uses the encoding BIT_PACKED");
	CHECK(reader.error == ERR_UNAVAILABLE);
	reader.column = ParquetFormat::make_column("column", Variant::INT, false);
	page.body = make_ints({ 3, 7 });
	CHECK(reader.read({ page }) == "");
	CHECK(reader.has({ 3, 7 }));

	reader.column = ParquetFormat::make_column("column", Variant::BOOL);
	CHECK(reader.read({ PageRecipe(0, 3, body) }) == "uses the encoding RLE");
	CHECK(reader.error == ERR_UNAVAILABLE);
}

TEST_CASE("[Parquet][Encoding] Pages of version 2") {
	HandReader reader;
	reader.compression = ParquetOptions::COMPRESSION_ZSTD;
	const PackedByteArray marks = { 0x03, 0x02 }; // Only the second record is there.
	PageRecipe good(3, 0, join_bytes(marks, pack_bytes(make_ints({ 7 }), Compression::MODE_ZSTD)));
	good.unpacked_size = 10;
	good.missing_count = 1;
	good.levels_size = 2;
	// The header may leave out that the values are packed.
	for (const int is_packed : { -1, 1 }) {
		PageRecipe page = good;
		page.is_packed = is_packed;
		CHECK(reader.read({ page }) == "");
		CHECK(reader.has({ Variant(), 7 }));
	}
	PageRecipe page = good;
	page.is_packed = 0;
	page.unpacked_size = INT32_MIN;
	page.body = join_bytes(marks, make_ints({ 7 }));
	CHECK(reader.read({ page }) == "");
	CHECK(reader.has({ Variant(), 7 }));

	// Nothing is left to unpack.
	page = PageRecipe(3, 0, PackedByteArray({ 0x04, 0x00 }));
	page.missing_count = 2;
	page.levels_size = 2;
	CHECK(reader.read({ page }) == "");
	CHECK(reader.has({ Variant(), Variant() }));

	for (const int missing_count : { -1, 0, 2, 3 }) {
		page = good;
		page.missing_count = missing_count;
		CHECK(reader.read({ page }) == "the page at 4 has a wrong number of missing values");
		CHECK(reader.error == ERR_FILE_CORRUPT);
	}
	for (const int levels_size : { -1, 11, 1000 }) {
		page = good;
		page.levels_size = levels_size;
		CHECK(reader.read({ page }) == "the page at 4 has levels of a wrong size");
		CHECK(reader.error == ERR_FILE_CORRUPT);
	}
	page = good;
	page.repeated_size = 1;
	CHECK(reader.read({ page }) == "the page at 4 has levels of a wrong size");
	CHECK(reader.error == ERR_FILE_CORRUPT);
}

TEST_CASE("[Parquet][Encoding] Packed bytes that are broken or have another size") {
	const PackedByteArray body = make_body(make_ints({ 3, 7 }));
	for (const bool is_gzip : { false, true }) {
		INFO(is_gzip);
		HandReader reader;
		reader.compression = is_gzip ? ParquetOptions::COMPRESSION_GZIP : ParquetOptions::COMPRESSION_ZSTD;
		PageRecipe good(0, 0, pack_bytes(body, is_gzip ? Compression::MODE_GZIP : Compression::MODE_ZSTD));
		good.unpacked_size = int32_t(body.size());
		CHECK(reader.read({ good }) == "");
		CHECK(reader.has({ 3, 7 }));

		for (const int change : { -1, 1 }) {
			PageRecipe page = good;
			page.unpacked_size += change;
			CHECK(reader.read({ page }) == "the page at 4 cannot be unpacked");
			CHECK(reader.error == ERR_FILE_CORRUPT);
		}
		PageRecipe page = good;
		page.body.set(0, 0);
		CHECK(reader.read({ page }) == "the page at 4 cannot be unpacked");
		CHECK(reader.error == ERR_FILE_CORRUPT);
		page = good;
		page.body.resize_initialized(page.body.size() - 1);
		CHECK(reader.read({ page }) == "the page at 4 cannot be unpacked");
		CHECK(reader.error == ERR_FILE_CORRUPT);
		page.body.clear();
		CHECK(reader.read({ page }) == "the page at 4 cannot be unpacked");
		CHECK(reader.error == ERR_FILE_CORRUPT);
	}
}

TEST_CASE("[Parquet][Encoding] What cannot be written is refused and appends nothing") {
	ErrorDetector detector;
	const ParquetColumn column = ParquetFormat::make_column("column", Variant::INT);
	const ParquetColumnValues numbers = make_values(Variant::INT, { 3, Variant() });
	LocalVector<uint8_t> bytes;
	ParquetColumnPart part;
	int64_t unpacked_size = 0;
	int64_t wrong_record = 0;
	String message;
	CHECK(ParquetPages::encode_column(column, numbers, ParquetOptions::COMPRESSION_NONE, 3, bytes, part, unpacked_size, wrong_record, message) == ERR_INVALID_PARAMETER);
	CHECK(ParquetPages::encode_column(column, numbers, ParquetOptions::CompressionKind(3), 4, bytes, part, unpacked_size, wrong_record, message) == ERR_INVALID_PARAMETER);
	CHECK(ParquetPages::encode_column(column, make_values(Variant::FLOAT, { 3.0 }), ParquetOptions::COMPRESSION_NONE, 4, bytes, part, unpacked_size, wrong_record, message) == ERR_INVALID_PARAMETER);
	CHECK(message == "the values do not have the type of the column");
	CHECK(ParquetPages::encode_column(ParquetColumn(), ParquetColumnValues(), ParquetOptions::COMPRESSION_NONE, 4, bytes, part, unpacked_size, wrong_record, message) == ERR_INVALID_PARAMETER);
	CHECK(bytes.is_empty());

	EncodedPart encoded;
	CHECK(encode_part(numbers, ParquetOptions::COMPRESSION_NONE, encoded, false) == ERR_INVALID_DATA);
	CHECK(encoded.wrong_record == 1);
	CHECK(encoded.message == "the value is missing, but the column needs one in every record");
	CHECK(encoded.file.size() == 4);

	// Half of a character that needs two in UTF-16.
	String text = "ab";
	text.ptrw()[1] = 0xD800;
	CHECK(encode_part(make_values(Variant::STRING, { "a", Variant(), text }), ParquetOptions::COMPRESSION_NONE, encoded) == ERR_INVALID_DATA);
	CHECK(encoded.wrong_record == 2);
	CHECK(encoded.message == "the text has a character that cannot be stored");
	CHECK(encoded.file.size() == 4);

	// Nothing is written that is refused when reading: 64 MiB with its length, then with the marks of the page.
	PackedByteArray large;
	large.resize_initialized(64 * 1024 * 1024 - 3);
	CHECK(encode_part(make_values(Variant::PACKED_BYTE_ARRAY, { PackedByteArray({ 1 }), large }), ParquetOptions::COMPRESSION_NONE, encoded) == ERR_OUT_OF_MEMORY);
	CHECK(encoded.wrong_record == 1);
	CHECK(encoded.message == "the value has 67108861 bytes, at most 64 MiB are allowed");
	CHECK(encoded.file.size() == 4);
	large.resize_initialized(64 * 1024 * 1024 - 4);
	CHECK(encode_part(make_values(Variant::PACKED_BYTE_ARRAY, { PackedByteArray({ 1 }), large }), ParquetOptions::COMPRESSION_NONE, encoded) == ERR_OUT_OF_MEMORY);
	CHECK(encoded.wrong_record == 1);
	CHECK(encoded.message == "a page would take 67108870 bytes, at most 64 MiB are allowed");
	CHECK(encoded.file.size() == 4);
	CHECK(encoded.part.packed_size == 0);
	CHECK(encoded.unpacked_size == 0);
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[Parquet][Encoding] The list of values takes only its type") {
	ParquetColumnValues values;
	values.reset(Variant::INT);
	CHECK(values.append(3) == OK);
	CHECK(values.append(Variant()) == OK);
	CHECK(values.append(1.5) == ERR_INVALID_DATA);
	CHECK(values.append("3") == ERR_INVALID_DATA);
	CHECK(values.append(true) == ERR_INVALID_DATA);
	CHECK(values.size() == 2);
	CHECK(values.get_value(0) == Variant(3));
	CHECK(values.get_value(1).get_type() == Variant::NIL);

	values.reset(Variant::FLOAT);
	CHECK(values.size() == 0);
	CHECK(values.append(3) == OK);
	CHECK(values.get_value(0).get_type() == Variant::FLOAT);
	CHECK(values.append("3") == ERR_INVALID_DATA);
	values.reset(Variant::BOOL);
	CHECK(values.append(1) == ERR_INVALID_DATA);
	values.reset(Variant::STRING);
	CHECK(values.append(StringName("sword")) == OK);
	CHECK(values.get_value(0).get_type() == Variant::STRING);
	CHECK(values.append(1) == ERR_INVALID_DATA);
	values.reset(Variant::PACKED_BYTE_ARRAY);
	CHECK(values.append("sword") == ERR_INVALID_DATA);
	values.reset(Variant::NIL);
	CHECK(values.append(Variant()) == ERR_INVALID_DATA);

	values.reset(Variant::STRING, 3);
	CHECK(values.size() == 3);
	CHECK(values.get_value(2).get_type() == Variant::NIL);
}

TEST_CASE("[Parquet][Encoding] A reader without a file, a column or a page") {
	ParquetPageReader reader;
	ParquetColumnValues page;
	String message;
	const ParquetColumn column = ParquetFormat::make_column("column", Variant::INT);
	const Ref<FileAccess> file = open_bytes(own_pages, sizeof(own_pages));
	CHECK(reader.open(Ref<FileAccess>(), column, own_page_parts[1], message) == ERR_INVALID_PARAMETER);
	CHECK(reader.open(file, ParquetColumn(), own_page_parts[1], message) == ERR_INVALID_PARAMETER);
	CHECK(reader.read_page(page, message) == ERR_UNCONFIGURED);
	CHECK(reader.get_record_count() == 0);

	ParquetColumnPart part = own_page_parts[1];
	part.compression = 3;
	CHECK(reader.open(file, column, part, message) == ERR_INVALID_PARAMETER);
	part = own_page_parts[1];
	part.values_offset = -1;
	CHECK(reader.open(file, column, part, message) == ERR_FILE_CORRUPT);
	part = own_page_parts[1];
	part.packed_size = INT64_MAX;
	CHECK(reader.open(file, column, part, message) == ERR_FILE_CORRUPT);
	CHECK(message == "the values are outside the file");

	REQUIRE(reader.open(file, column, own_page_parts[1], message) == OK);
	CHECK(reader.read_page(page, message) == ERR_UNCONFIGURED);
	CHECK(reader.next_page(message) == OK);
	CHECK(reader.read_page(page, message) == OK);
	CHECK(reader.next_page(message) == ERR_FILE_EOF);
	CHECK(reader.read_page(page, message) == ERR_UNCONFIGURED);

	// A group without records has no page.
	REQUIRE(reader.open(file, column, ParquetColumnPart(), message) == OK);
	CHECK(reader.next_page(message) == ERR_FILE_EOF);
}

static Ref<ParquetOptions> make_writer_options(int p_records_per_group, ParquetOptions::CompressionKind p_compression = ParquetOptions::COMPRESSION_NONE) {
	Ref<ParquetOptions> options;
	options.instantiate();
	options->set_records_per_group(p_records_per_group);
	options->set_compression(p_compression);
	return options;
}

static Ref<DataLayout> make_layout(std::initializer_list<KeyValue<String, Variant::Type>> p_columns) {
	TypedArray<DataLayoutColumn> list;
	for (const KeyValue<String, Variant::Type> &entry : p_columns) {
		Ref<DataLayoutColumn> column;
		column.instantiate();
		column->set_name(entry.key);
		column->set_value_type(entry.value);
		list.push_back(column);
	}
	Ref<DataLayout> layout;
	layout.instantiate();
	layout->set_columns(list);
	return layout;
}

static LocalVector<uint8_t> read_file(const String &p_path) {
	LocalVector<uint8_t> bytes;
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_valid()) {
		bytes.resize_uninitialized(uint32_t(file->get_length()));
		file->get_buffer(bytes.ptr(), bytes.size());
	}
	return bytes;
}

static void write_text_file(const String &p_path, const String &p_text) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(p_text);
}

// All groups of a written file, one list per column.
static void read_table(const uint8_t *p_bytes, uint64_t p_size, ParquetFooter &r_footer, LocalVector<ParquetColumnValues> &r_columns) {
	r_columns.clear();
	const Ref<FileAccessMemory> file = open_bytes(p_bytes, p_size);
	String message;
	REQUIRE(ParquetFormat::read_file_end(file, r_footer, message) == OK);
	for (uint32_t i = 0; i < r_footer.columns.size(); i++) {
		CHECK(r_footer.unreadable[i] == "");
		ParquetColumnValues all;
		all.reset(Variant::Type(r_footer.columns[i].value_type));
		for (const ParquetGroup &group : r_footer.groups) {
			ParquetColumnValues values;
			LocalVector<int64_t> counts;
			CHECK(read_column(file, r_footer.columns[i], group.parts[i], values, counts, message) == OK);
			CHECK(int64_t(values.size()) == group.record_count);
			for (uint32_t record = 0; record < values.size(); record++) {
				all.append(values.get_value(record));
			}
		}
		r_columns.push_back(std::move(all));
	}
}

// Closes a writer from `open_bytes()` and reads the table back.
static void read_written(const Ref<ParquetWriter> &p_writer, ParquetFooter &r_footer, LocalVector<ParquetColumnValues> &r_columns) {
	REQUIRE(p_writer->close() == OK);
	const PackedByteArray bytes = p_writer->get_bytes();
	read_table(bytes.ptr(), bytes.size(), r_footer, r_columns);
}

TEST_CASE("[Parquet][Writer] The example of the class page (REQ-12)") {
	const String path = TestUtils::get_temp_path("parquet_writer_example.parquet");
	const Ref<ParquetWriter> writer = ParquetWriter::open(path);
	CHECK(writer->is_open());
	CHECK(writer->write_record(Dictionary{ { "item_name", "Sword" }, { "level", 3 }, { "price", 10 } }) == OK);
	CHECK(writer->write_record(Dictionary{ { "item_name", "Axe" }, { "price", 12 } }) == OK);
	CHECK(writer->close() == OK);
	CHECK_FALSE(writer->is_open());
	CHECK(writer->close() == OK);
	CHECK(writer->get_result()->is_ok());
	CHECK(writer->get_result()->get_warnings().is_empty());
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));

	const LocalVector<uint8_t> bytes = read_file(path);
	ParquetFooter footer;
	LocalVector<ParquetColumnValues> columns;
	read_table(bytes.ptr(), bytes.size(), footer, columns);
	REQUIRE(columns.size() == 3);
	CHECK(footer.columns[0].name == StringName("item_name"));
	CHECK(footer.columns[1].name == StringName("level"));
	CHECK(footer.columns[2].name == StringName("price"));
	CHECK(footer.columns[1].can_be_missing);
	CHECK(find_difference(columns[0], make_values(Variant::STRING, { "Sword", "Axe" })) == -1);
	CHECK(find_difference(columns[1], make_values(Variant::INT, { 3, Variant() })) == -1);
	CHECK(find_difference(columns[2], make_values(Variant::INT, { 10, 12 })) == -1);
	// The default compression is zstd.
	CHECK(footer.groups[0].parts[0].compression == ParquetOptions::COMPRESSION_ZSTD);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Parquet][Writer] The bytes of the pages are the ones of the data model") {
	const Ref<ParquetWriter> writer = ParquetWriter::open_bytes(make_writer_options(65536));
	const Array records = { Dictionary{ { "item_name", "Sword" }, { "level", 3 }, { "price", 10 } },
		Dictionary{ { "item_name", "Bow" }, { "level", Variant() }, { "price", 15 } },
		Dictionary{ { "price", 12 }, { "level", 7 }, { "item_name", "Axe" } } };
	CHECK(writer->write_records(records) == OK);
	CHECK(writer->get_bytes().is_empty());
	ParquetFooter footer;
	LocalVector<ParquetColumnValues> columns;
	read_written(writer, footer, columns);
	const PackedByteArray bytes = writer->get_bytes();
	REQUIRE(bytes.size() > int64_t(sizeof(own_pages)));
	CHECK(memcmp(bytes.ptr(), own_pages, sizeof(own_pages)) == 0);
	REQUIRE(footer.groups.size() == 1);
	for (int i = 0; i < 3; i++) {
		CHECK(footer.groups[0].parts[i].values_offset == own_page_parts[i].values_offset);
		CHECK(footer.groups[0].parts[i].packed_size == own_page_parts[i].packed_size);
	}
}

TEST_CASE("[Parquet][Writer] Groups are written when they are full, in every compression (REQ-9, REQ-13)") {
	for (const ParquetOptions::CompressionKind compression : COMPRESSIONS) {
		const Ref<ParquetWriter> writer = ParquetWriter::open_bytes(make_writer_options(4, compression));
		ParquetColumnValues expected;
		expected.reset(Variant::INT);
		for (int i = 0; i < 10; i++) {
			const Variant value = i % 3 == 0 ? Variant() : Variant(i);
			CHECK(writer->write_record(Dictionary{ { "number", value } }) == OK);
			expected.append(value);
		}
		ParquetFooter footer;
		LocalVector<ParquetColumnValues> columns;
		read_written(writer, footer, columns);
		CHECK(footer.record_count == 10);
		REQUIRE(footer.groups.size() == 3);
		CHECK(footer.groups[0].record_count == 4);
		CHECK(footer.groups[1].first_record == 4);
		CHECK(footer.groups[2].record_count == 2);
		for (const ParquetGroup &group : footer.groups) {
			CHECK(group.parts[0].compression == uint8_t(compression));
		}
		REQUIRE(columns.size() == 1);
		CHECK(find_difference(columns[0], expected) == -1);
	}

	// Exactly full groups: no empty one at the end.
	const Ref<ParquetWriter> writer = ParquetWriter::open_bytes(make_writer_options(1));
	CHECK(writer->write_records(Array{ Dictionary{ { "a", 1 } }, Dictionary{ { "a", 2 } } }) == OK);
	ParquetFooter footer;
	LocalVector<ParquetColumnValues> columns;
	read_written(writer, footer, columns);
	CHECK(footer.groups.size() == 2);
}

TEST_CASE("[Parquet][Writer] The columns of the first group") {
	const Ref<ParquetWriter> writer = ParquetWriter::open_bytes(make_writer_options(3));
	CHECK(writer->write_record(Dictionary{ { "mixed", 1 }, { "empty", Variant() } }) == OK);
	CHECK(writer->write_record(Dictionary{ { "late", true } }) == OK);
	CHECK(writer->write_record(Dictionary{ { "mixed", 2.5 } }) == OK);
	// After the first group a whole number still fits a column of floats, and the column without a value holds texts.
	CHECK(writer->write_record(Dictionary{ { "mixed", 4 }, { "empty", "text" } }) == OK);
	ParquetFooter footer;
	LocalVector<ParquetColumnValues> columns;
	read_written(writer, footer, columns);
	REQUIRE(columns.size() == 3);
	CHECK(find_difference(columns[0], make_values(Variant::FLOAT, { 1.0, Variant(), 2.5, 4.0 })) == -1);
	CHECK(find_difference(columns[1], make_values(Variant::STRING, { Variant(), Variant(), Variant(), "text" })) == -1);
	CHECK(find_difference(columns[2], make_values(Variant::BOOL, { Variant(), true, Variant(), Variant() })) == -1);
}

TEST_CASE("[Parquet][Writer] The values of the table of types") {
	const Ref<ParquetWriter> writer = ParquetWriter::open_bytes(make_writer_options(65536));
	const PackedByteArray raw = { 0, 1, 255 };
	CHECK(writer->write_record(Dictionary{
				  { "name", StringName("Sword") },
				  { "node", NodePath("Player/Hand") },
				  { "raw", raw },
				  { "color", Color(1, 0, 0) },
				  { "place", Vector2(1, 2) },
				  { "tags", Array{ "a", "b,c", 3 } },
				  { "nothing", Variant((Object *)nullptr) },
		  }) == OK);
	ParquetFooter footer;
	LocalVector<ParquetColumnValues> columns;
	read_written(writer, footer, columns);
	REQUIRE(columns.size() == 7);
	CHECK(columns[0].get_value(0) == Variant("Sword"));
	CHECK(columns[1].get_value(0) == Variant("Player/Hand"));
	CHECK(columns[2].get_value(0) == Variant(raw));
	CHECK(columns[3].get_value(0) == Variant(String(Variant(Color(1, 0, 0)))));
	CHECK(columns[4].get_value(0) == Variant(String(Variant(Vector2(1, 2)))));
	CHECK(columns[5].get_value(0) == Variant("a,\"b,c\",3"));
	CHECK(columns[6].get_value(0).get_type() == Variant::NIL);
}

TEST_CASE("[Parquet][Writer] The columns of a layout") {
	const Ref<ParquetOptions> options = make_writer_options(1);
	options->set_layout(make_layout({ { "item_name", Variant::STRING }, { "level", Variant::INT }, { "weight", Variant::FLOAT }, { "color", Variant::COLOR }, { "reward", Variant::OBJECT }, { "reward.gold", Variant::INT } }));
	const Ref<ParquetWriter> writer = ParquetWriter::open_bytes(options);
	CHECK(writer->write_record(Dictionary{ { "item_name", "Sword" }, { "extra", 1 }, { "reward", Variant() } }) == OK);
	CHECK(writer->write_record(Dictionary{ { "level", 3 }, { "weight", 2 }, { "color", Color(1, 0, 0) }, { "reward.gold", 5 }, { "other", 1 } }) == OK);
	const PackedStringArray warnings = writer->get_result()->get_warnings();
	REQUIRE(warnings.size() == 1);
	CHECK(warnings[0] == "2 values have no column in the layout (first: \"extra\" in record 1); they were not written.");
	ParquetFooter footer;
	LocalVector<ParquetColumnValues> columns;
	read_written(writer, footer, columns);
	REQUIRE(columns.size() == 5);
	CHECK(find_difference(columns[0], make_values(Variant::STRING, { "Sword", Variant() })) == -1);
	CHECK(find_difference(columns[1], make_values(Variant::INT, { Variant(), 3 })) == -1);
	CHECK(find_difference(columns[2], make_values(Variant::FLOAT, { Variant(), 2.0 })) == -1);
	CHECK(footer.columns[3].value_type == Variant::STRING);
	CHECK(footer.columns[4].name == StringName("reward.gold"));
	CHECK(find_difference(columns[4], make_values(Variant::INT, { Variant(), 5 })) == -1);

	// The type of the layout stays, also in the first group.
	const Ref<ParquetWriter> wrong = ParquetWriter::open_bytes(options);
	CHECK(wrong->write_record(Dictionary{ { "level", 1.5 } }) == ERR_INVALID_DATA);
	CHECK(wrong->get_result()->get_error_message() == "Writing Parquet: \"level\" in record 1 has the type float, the column holds int.");

	options->set_layout(make_layout({ { "a", Variant::INT }, { "a", Variant::INT } }));
	const Ref<ParquetWriter> twice = ParquetWriter::open_bytes(options);
	CHECK_FALSE(twice->is_open());
	CHECK(twice->get_result()->get_error() == ERR_DUPLICATE_SYMBOL);
}

TEST_CASE("[Parquet][Writer] A file without records keeps the columns of the layout") {
	const Ref<ParquetOptions> options = make_writer_options(65536);
	options->set_layout(make_layout({ { "item_name", Variant::STRING }, { "level", Variant::INT }, { "price", Variant::INT } }));
	const Ref<ParquetWriter> writer = ParquetWriter::open_bytes(options);
	CHECK(writer->close() == OK);
	const PackedByteArray bytes = writer->get_bytes();
	REQUIRE(bytes.size() == int64_t(sizeof(own_empty_file)));
	CHECK(memcmp(bytes.ptr(), own_empty_file, sizeof(own_empty_file)) == 0);

	ParquetFooter footer;
	LocalVector<ParquetColumnValues> columns;
	read_written(ParquetWriter::open_bytes(), footer, columns);
	CHECK(columns.is_empty());
	CHECK(footer.record_count == 0);
}

TEST_CASE("[Parquet][Writer] A value that does not fit names the column (REQ-17)") {
	const String way_out = ". Parquet holds one flat table: leave it out, or use JSON or SQLite.";
	Ref<RefCounted> object;
	object.instantiate();
	const struct {
		Variant value;
		const char *reason;
	} nested[] = {
		{ Dictionary{ { "gold", 1 } }, "is a Dictionary" },
		{ Dictionary(), "is a Dictionary" },
		{ Array({ Dictionary() }), "is a list of objects" },
		{ Array({ 1, object }), "is a list of objects" },
		{ object, "is an object" },
	};
	for (const auto &entry : nested) {
		const Ref<ParquetWriter> writer = ParquetWriter::open_bytes();
		CHECK(writer->write_record(Dictionary{ { "effects", entry.value } }) == ERR_INVALID_DATA);
		CHECK(writer->get_result()->get_error_message() == "Writing Parquet: \"effects\" in record 1 " + String(entry.reason) + way_out);
		CHECK(writer->get_result()->get_error_variable() == "effects");
	}

	// A text in a column of numbers, also in the first group.
	Ref<ParquetWriter> writer = ParquetWriter::open_bytes();
	CHECK(writer->write_record(Dictionary{ { "price", 10 } }) == OK);
	CHECK(writer->write_record(Dictionary{ { "price", "ten" } }) == ERR_INVALID_DATA);
	CHECK(writer->get_result()->get_error_message() == "Writing Parquet: \"price\" in record 2 has the type String, the column holds int.");
	CHECK_FALSE(writer->is_open());
	// Every later call returns the first error.
	CHECK(writer->write_record(Dictionary{ { "price", 10 } }) == ERR_INVALID_DATA);
	CHECK(writer->write_records(Array()) == ERR_INVALID_DATA);
	CHECK(writer->close() == ERR_INVALID_DATA);
	CHECK(writer->get_bytes().is_empty());

	// A float in a column of whole numbers after the first group.
	writer = ParquetWriter::open_bytes(make_writer_options(1));
	CHECK(writer->write_record(Dictionary{ { "price", 10 } }) == OK);
	CHECK(writer->write_record(Dictionary{ { "price", 1.5 } }) == ERR_INVALID_DATA);
	CHECK(writer->get_result()->get_error_message() == "Writing Parquet: \"price\" in record 2 has the type float, the column holds int. Name all columns in ParquetOptions.layout.");

	// A new column after the first group.
	writer = ParquetWriter::open_bytes(make_writer_options(2));
	CHECK(writer->write_records(Array{ Dictionary{ { "price", 1 } }, Dictionary{ { "price", 2 } }, Dictionary{ { "price", 3 }, { "level", 1 } }, Dictionary{ { "price", "x" } } }) == ERR_INVALID_DATA);
	CHECK(writer->get_result()->get_error_message() == "Writing Parquet: record 3 has a new column \"level\". Name all columns in ParquetOptions.layout.");

	writer = ParquetWriter::open_bytes();
	CHECK(writer->write_records(Array{ Dictionary{ { "price", 1 } }, 5 }) == ERR_INVALID_DATA);
	CHECK(writer->get_result()->get_error_message() == "Writing Parquet: record 2 is no Dictionary.");

	// A text that cannot be stored is found when the group is packed.
	String text = "ab";
	text.ptrw()[1] = 0xD800;
	writer = ParquetWriter::open_bytes(make_writer_options(2));
	CHECK(writer->write_records(Array{ Dictionary{ { "a", "x" } }, Dictionary{ { "a", "y" } }, Dictionary{ { "a", "z" } } }) == OK);
	ERR_PRINT_OFF;
	const Error text_error = writer->write_record(Dictionary{ { "a", text } });
	ERR_PRINT_ON;
	CHECK(text_error == ERR_INVALID_DATA);
	CHECK(writer->get_result()->get_error_message().begins_with("Writing Parquet: \"a\" in record 4: "));
}

TEST_CASE("[Parquet][Writer] The old file stays until the end (REQ-18)") {
	const String path = TestUtils::get_temp_path("parquet_writer_old.parquet");
	const String temp_path = path + ".tmp";
	write_text_file(path, "old");

	// Freed without close().
	{
		const Ref<ParquetWriter> writer = ParquetWriter::open(path, make_writer_options(1));
		CHECK(writer->write_record(Dictionary{ { "price", 1 } }) == OK);
		CHECK(FileAccess::exists(temp_path));
		CHECK(FileAccess::get_file_as_string(path) == "old");
	}
	CHECK_FALSE(FileAccess::exists(temp_path));
	CHECK(FileAccess::get_file_as_string(path) == "old");

	// Stopped by an error, which names the file.
	Ref<ParquetWriter> writer = ParquetWriter::open(path, make_writer_options(1));
	CHECK(writer->write_record(Dictionary{ { "price", 1 } }) == OK);
	ERR_PRINT_OFF;
	CHECK(writer->write_record(Dictionary{ { "level", 1 } }) == ERR_INVALID_DATA);
	ERR_PRINT_ON;
	CHECK(writer->get_result()->get_error_message() == vformat("Writing \"%s\": record 2 has a new column \"level\". Name all columns in ParquetOptions.layout.", path));
	CHECK_FALSE(FileAccess::exists(temp_path));
	CHECK(writer->close() == ERR_INVALID_DATA);
	CHECK(FileAccess::get_file_as_string(path) == "old");

	// Closed: the new file is there.
	writer = ParquetWriter::open(path);
	CHECK(writer->write_record(Dictionary{ { "price", 1 } }) == OK);
	CHECK(FileAccess::get_file_as_string(path) == "old");
	CHECK(writer->close() == OK);
	CHECK_FALSE(FileAccess::exists(temp_path));
	const LocalVector<uint8_t> bytes = read_file(path);
	ParquetFooter footer;
	LocalVector<ParquetColumnValues> columns;
	read_table(bytes.ptr(), bytes.size(), footer, columns);
	CHECK(footer.record_count == 1);

	// A record after close() is refused and changes nothing.
	ERR_PRINT_OFF;
	CHECK(writer->write_record(Dictionary{ { "price", 2 } }) == ERR_UNCONFIGURED);
	ERR_PRINT_ON;
	CHECK(writer->close() == OK);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Parquet][Writer] A target that cannot be replaced stays (REQ-18)") {
	const String path = TestUtils::get_temp_path("parquet_writer_folder.parquet");
	REQUIRE(DirAccess::make_dir_absolute(path) == OK);
	const Ref<ParquetWriter> writer = ParquetWriter::open_silent(path);
	CHECK(writer->write_record(Dictionary{ { "price", 1 } }) == OK);
	ERR_PRINT_OFF;
	const Error error = writer->close();
	ERR_PRINT_ON;
	CHECK(error == ERR_FILE_CANT_WRITE);
	CHECK(writer->close() == ERR_FILE_CANT_WRITE);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	CHECK(DirAccess::exists(path));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Parquet][Writer] An enum column of a layout follows the mapping") {
	Ref<DataLayoutColumn> flags;
	flags.instantiate();
	flags->set_name("flags");
	flags->set_value_type(Variant::INT);
	flags->set_kind(DataLayoutColumn::KIND_FLAGS);
	flags->set_enum_names({ "fire", "ice" });
	// The class has the enum `compression`: none, zstd, gzip.
	const Ref<DataLayout> layout = DataLayout::create_from_class("ParquetOptions");
	REQUIRE(layout.is_valid());
	TypedArray<DataLayoutColumn> list = layout->get_columns().duplicate();
	list.push_back(flags);
	layout->set_columns(list);

	for (const DataMapperOptions::EnumStyle form : { DataMapperOptions::ENUM_FORM_NAME, DataMapperOptions::ENUM_FORM_NUMBER }) {
		const Ref<ParquetOptions> options = make_writer_options(2);
		options->set_layout(layout);
		options->get_mapping()->set_enum_form(form);
		const Ref<ParquetWriter> writer = ParquetWriter::open_bytes(options);
		// Numbers, names, a missing value, a number the enum does not have, and a value for the second time.
		for (const Variant &value : { Variant(2), Variant("zstd"), Variant(StringName("None")), Variant(), Variant(7), Variant(2) }) {
			CHECK(writer->write_record(Dictionary{ { "compression", value }, { "flags", 3 } }) == OK);
		}
		ParquetFooter footer;
		LocalVector<ParquetColumnValues> columns;
		read_written(writer, footer, columns);
		int found = 0;
		for (uint32_t i = 0; i < columns.size(); i++) {
			if (footer.columns[i].name == StringName("compression")) {
				found++;
				if (form == DataMapperOptions::ENUM_FORM_NAME) {
					CHECK(find_difference(columns[i], make_values(Variant::STRING, { "gzip", "zstd", "none", Variant(), "7", "gzip" })) == -1);
				} else {
					CHECK(find_difference(columns[i], make_values(Variant::INT, { 2, 1, 0, Variant(), 7, 2 })) == -1);
				}
			} else if (footer.columns[i].name == StringName("flags")) {
				found++;
				CHECK(find_difference(columns[i], make_values(Variant::INT, { 3, 3, 3, 3, 3, 3 })) == -1);
			}
		}
		CHECK(found == 2);

		const Ref<ParquetWriter> wrong = ParquetWriter::open_bytes(options);
		CHECK(wrong->write_record(Dictionary{ { "compression", "lz4" } }) == ERR_INVALID_DATA);
		CHECK(wrong->get_result()->get_error_message().begins_with("Writing Parquet: \"compression\" in record 1: "));
	}
}

TEST_CASE("[Parquet][Writer] A folder that does not exist") {
	const String path = TestUtils::get_temp_path("parquet_no_such_folder").path_join("drops.parquet");
	const Ref<ParquetWriter> writer = ParquetWriter::open_silent(path);
	REQUIRE(writer.is_valid());
	CHECK_FALSE(writer->is_open());
	const Error error = writer->get_result()->get_error();
	CHECK(error != OK);
	CHECK(writer->get_result()->get_error_message().contains(path));
	CHECK(writer->write_record(Dictionary{ { "price", 1 } }) == error);
	CHECK(writer->close() == error);
}

TEST_CASE("[Parquet][Writer] Only open() prints the error") {
	const String path = TestUtils::get_temp_path("parquet_writer_print.parquet");
	const Dictionary wrong = Dictionary{ { "price", Dictionary() } };
	struct Counter {
		int count = 0;
		static void add(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_explanation, bool p_editor_notify, ErrorHandlerType p_type) {
			static_cast<Counter *>(p_self)->count++;
		}
	} counter;
	ErrorHandlerList handler;
	handler.errfunc = Counter::add;
	handler.userdata = &counter;
	add_error_handler(&handler);
	CHECK(ParquetWriter::open_silent(path)->write_record(wrong) == ERR_INVALID_DATA);
	CHECK(ParquetWriter::open_bytes()->write_record(wrong) == ERR_INVALID_DATA);
	const int silent_count = counter.count;
	ERR_PRINT_OFF;
	const Ref<ParquetWriter> writer = ParquetWriter::open(path);
	writer->write_record(wrong);
	writer->write_record(wrong);
	writer->close();
	ERR_PRINT_ON;
	remove_error_handler(&handler);
	CHECK(silent_count == 0);
	CHECK(counter.count == 1);
}

// Collects the errors that are printed, without showing them.
struct ErrorTexts {
	PackedStringArray texts;
	ErrorHandlerList handler;

	static void add(void *p_self, const char *p_function, const char *p_file, int p_line, const char *p_error, const char *p_explanation, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorTexts *>(p_self)->texts.push_back(String::utf8(p_error));
	}
	// The one new error; a text that matches nothing if there are none or many.
	String take() {
		const String text = texts.size() == 1 ? texts[0] : vformat("%d ERRORS", texts.size());
		texts.clear();
		return text;
	}

	ErrorTexts() {
		handler.errfunc = add;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorTexts() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static PackedByteArray to_byte_array(const LocalVector<uint8_t> &p_bytes) {
	PackedByteArray bytes;
	bytes.resize_uninitialized(p_bytes.size());
	memcpy(bytes.ptrw(), p_bytes.ptr(), p_bytes.size());
	return bytes;
}

static PackedByteArray write_table(const Array &p_records, const Ref<ParquetOptions> &p_options) {
	const Ref<ParquetWriter> writer = ParquetWriter::open_bytes(p_options);
	REQUIRE(writer->write_records(p_records) == OK);
	REQUIRE(writer->close() == OK);
	return writer->get_bytes();
}

static Ref<ParquetOptions> make_reader_options(const PackedStringArray &p_columns) {
	Ref<ParquetOptions> options;
	options.instantiate();
	options->set_columns(p_columns);
	return options;
}

// The records of the data model.
static Array make_drops() {
	return Array{ Dictionary{ { "item_name", "Sword" }, { "level", 3 }, { "price", 10 } },
		Dictionary{ { "item_name", "Bow" }, { "price", 15 } },
		Dictionary{ { "item_name", "Axe" }, { "level", 7 }, { "price", 12 } } };
}

// A file with the column `level`: these pages, and what the footer says about them.
static PackedByteArray make_page_file(std::initializer_list<PageRecipe> p_pages, int64_t p_record_count) {
	LocalVector<uint8_t> bytes = LocalVector<uint8_t>({ 'P', 'A', 'R', '1' });
	for (const PageRecipe &page : p_pages) {
		append_page(page, bytes);
	}
	ParquetFooter footer;
	footer.columns.push_back(ParquetFormat::make_column("level", Variant::INT));
	add_group(footer, p_record_count);
	add_part(footer, make_part(4, 0, int64_t(bytes.size()) - 4, p_record_count, ParquetOptions::COMPRESSION_NONE), 16);
	REQUIRE(ParquetFormat::encode_file_end(footer, bytes) == OK);
	return to_byte_array(bytes);
}

// `level` with 3 and 7, and a second column that cannot be read.
struct UnreadableRecipe {
	const char *name;
	bool nested;
	int physical_type;
	int compression;
	int encoding;
	const char *reason;
};

static PackedByteArray make_unreadable_file(const UnreadableRecipe &p_recipe) {
	LocalVector<uint8_t> bytes = LocalVector<uint8_t>({ 'P', 'A', 'R', '1' });
	append_page(PageRecipe(0, 0, make_body(make_ints({ 3, 7 }))), bytes);
	const int64_t page_size = int64_t(bytes.size()) - 4;
	const uint32_t footer_place = bytes.size();
	{
		ParquetThriftWriter writer(bytes);
		writer.write_i32(1, 1);
		writer.begin_list(2, PARQUET_THRIFT_STRUCT, p_recipe.nested ? 4 : 3);
		writer.begin_item();
		writer.write_text(4, "schema");
		writer.write_i32(5, 2);
		writer.end_struct();
		writer.begin_item();
		writer.write_i32(1, 2);
		writer.write_i32(3, 1);
		writer.write_text(4, "level");
		writer.end_struct();
		writer.begin_item();
		if (p_recipe.nested) {
			writer.write_i32(3, 1);
			writer.write_text(4, p_recipe.name);
			writer.write_i32(5, 1);
			writer.end_struct();
			writer.begin_item();
			writer.write_i32(1, p_recipe.physical_type);
			writer.write_i32(3, 2);
			writer.write_text(4, "element");
		} else {
			writer.write_i32(1, p_recipe.physical_type);
			writer.write_i32(3, 1);
			writer.write_text(4, p_recipe.name);
		}
		writer.end_struct();
		writer.write_i64(3, 2);
		writer.begin_list(4, PARQUET_THRIFT_STRUCT, 1);
		writer.begin_item();
		writer.begin_list(1, PARQUET_THRIFT_STRUCT, 2);
		for (int i = 0; i < 2; i++) {
			writer.begin_item();
			writer.write_i64(2, 0);
			writer.begin_struct(3);
			writer.write_i32(1, i == 0 ? 2 : p_recipe.physical_type);
			writer.begin_list(2, PARQUET_THRIFT_I32, 1);
			writer.write_i64(i == 0 ? 0 : p_recipe.encoding);
			writer.begin_list(3, PARQUET_THRIFT_BINARY, 1);
			writer.write_text(i == 0 ? "level" : p_recipe.name);
			writer.write_i32(4, i == 0 ? 0 : p_recipe.compression);
			writer.write_i64(5, 2);
			writer.write_i64(6, page_size);
			writer.write_i64(7, page_size);
			writer.write_i64(9, 4);
			writer.end_struct();
			writer.end_struct();
		}
		writer.write_i64(2, page_size);
		writer.write_i64(3, 2);
		writer.end_struct();
		writer.end_struct();
	}
	uint8_t size_bytes[4];
	encode_uint32(bytes.size() - footer_place, size_bytes);
	for (const uint8_t byte : size_bytes) {
		bytes.push_back(byte);
	}
	for (const char letter : { 'P', 'A', 'R', '1' }) {
		bytes.push_back(uint8_t(letter));
	}
	return to_byte_array(bytes);
}

TEST_CASE("[Parquet][Reader] The example of the class page (REQ-5, REQ-12)") {
	ErrorDetector detector;
	const String path = TestUtils::get_temp_path("parquet_reader_example.parquet");
	const Array drops = make_drops();
	{
		const Ref<ParquetWriter> writer = ParquetWriter::open(path);
		REQUIRE(writer->write_records(drops) == OK);
		REQUIRE(writer->close() == OK);
	}
	const Ref<ParquetReader> reader = ParquetReader::open(path);
	REQUIRE(reader->is_open());
	CHECK(reader->get_result()->is_ok());
	CHECK(reader->get_record_count() == 3);
	CHECK(reader->get_record_index() == 0);
	CHECK_FALSE(reader->is_eof());
	const TypedArray<DataLayoutColumn> columns = reader->get_columns();
	REQUIRE(columns.size() == 3);
	const StringName names[] = { "item_name", "level", "price" };
	const Variant::Type types[] = { Variant::STRING, Variant::INT, Variant::INT };
	for (int i = 0; i < 3; i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		CHECK(column->get_name() == names[i]);
		CHECK(column->get_value_type() == types[i]);
	}

	CHECK(reader->read_record() == drops[0]);
	// One column does not move the place.
	CHECK(reader->read_column_values("level") == Variant(PackedInt64Array({ 3, 0, 7 })));
	CHECK(reader->get_missing_records("level") == PackedInt64Array({ 1 }));
	CHECK(reader->get_missing_records("price").is_empty());
	CHECK(reader->get_record_index() == 1);
	// A missing value is not in the record.
	const Dictionary bow = reader->read_record();
	CHECK_FALSE(bow.has("level"));
	CHECK(bow == Dictionary(drops[1]));
	CHECK(reader->seek_record(2) == OK);
	CHECK(reader->read_record() == drops[2]);
	CHECK(reader->is_eof());
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->is_ok());
	CHECK(reader->seek_record(0) == OK);
	CHECK(reader->read_records(100) == drops);

	reader->close();
	reader->close();
	CHECK_FALSE(reader->is_open());
	CHECK(reader->is_eof());
	CHECK(reader->get_record_count() == 0);
	CHECK(reader->get_columns().is_empty());
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(bow["item_name"] == Variant("Bow"));
	CHECK_FALSE(detector.has_error);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Parquet][Reader] Every type of a column (REQ-12)") {
	const PackedByteArray raw = { 0, 255 };
	const Dictionary filled = Dictionary{ { "on", true }, { "number", -5 }, { "weight", 1.5 }, { "text", "Bow" }, { "raw", raw } };
	// Not missing, although it looks like it in the list of one column.
	const Dictionary zeros = Dictionary{ { "on", false }, { "number", 0 }, { "weight", 0.0 }, { "text", "" }, { "raw", PackedByteArray() } };
	const Array records = { filled, Dictionary(), zeros };
	const Ref<ParquetReader> reader = ParquetReader::open_bytes(write_table(records, make_writer_options(65536)));
	REQUIRE(reader->is_open());
	CHECK(reader->read_records(3) == records);
	CHECK(reader->read_column_values("on") == Variant(PackedByteArray({ 1, 0, 0 })));
	CHECK(reader->read_column_values("number") == Variant(PackedInt64Array({ -5, 0, 0 })));
	CHECK(reader->read_column_values("weight") == Variant(PackedFloat64Array({ 1.5, 0.0, 0.0 })));
	CHECK(reader->read_column_values("text") == Variant(PackedStringArray({ "Bow", "", "" })));
	Array raws;
	raws.push_back(raw);
	raws.push_back(PackedByteArray());
	raws.push_back(PackedByteArray());
	CHECK(reader->read_column_values("raw") == Variant(raws));
	for (const char *name : { "on", "number", "weight", "text", "raw" }) {
		CHECK(reader->get_missing_records(name) == PackedInt64Array({ 1 }));
	}
}

TEST_CASE("[Parquet][Reader] Over the borders of groups, in every compression (REQ-5, REQ-9, REQ-13)") {
	Array records;
	PackedInt64Array levels;
	PackedInt64Array missing;
	for (int i = 0; i < 40; i++) {
		Dictionary record = Dictionary{ { "item_name", "item " + itos(i) } };
		if (i % 5 == 2) {
			missing.push_back(i);
		} else {
			record["level"] = i * 10;
		}
		levels.push_back(i % 5 == 2 ? 0 : i * 10);
		records.push_back(record);
	}
	for (const ParquetOptions::CompressionKind compression : COMPRESSIONS) {
		INFO(int(compression));
		const Ref<ParquetReader> reader = ParquetReader::open_bytes(write_table(records, make_writer_options(7, compression)));
		REQUIRE(reader->is_open());
		CHECK(reader->read_records(9) == records.slice(0, 9));
		CHECK(reader->get_record_index() == 9);
		CHECK(reader->read_records(100) == records.slice(9));
		for (const int index : { 39, 0, 7, 6, 5, 20, 21, 13, 14, 38 }) {
			INFO(index);
			CHECK(reader->seek_record(index) == OK);
			CHECK(reader->get_record_index() == index);
			CHECK(reader->read_record() == records[index]);
			CHECK(reader->get_record_index() == index + 1);
		}
		CHECK(reader->read_column_values("level") == Variant(levels));
		CHECK(reader->get_missing_records("level") == missing);
		for (int first = 0; first <= 40; first++) {
			for (const int count : { 0, 1, 7, 8, 100 }) {
				INFO(first, " ", count);
				const int end = MIN(40, first + count);
				CHECK(reader->read_column_values("level", first, count) == Variant(levels.slice(first, end)));
				PackedInt64Array expected;
				for (const int64_t record : missing) {
					if (record >= first && record < end) {
						expected.push_back(record);
					}
				}
				CHECK(reader->get_missing_records("level", first, count) == expected);
			}
		}
	}
}

TEST_CASE("[Parquet][Reader] Over the borders of pages, and groups without records (REQ-5)") {
	// Two groups with the same 6 pages of 8 records.
	LocalVector<uint8_t> bytes = LocalVector<uint8_t>(Span<uint8_t>(foreign_fallback, sizeof(foreign_fallback)));
	ParquetFooter footer;
	footer.columns.push_back(ParquetFormat::make_column("n", Variant::INT));
	for (const int count : { 0, 48, 0, 0, 48, 0 }) {
		add_group(footer, count);
		add_part(footer, count == 0 ? ParquetColumnPart() : get_fallback_part(), 0);
	}
	REQUIRE(ParquetFormat::encode_file_end(footer, bytes) == OK);
	const Ref<ParquetReader> reader = ParquetReader::open_bytes(to_byte_array(bytes));
	REQUIRE(reader->is_open());
	REQUIRE(reader->get_record_count() == 96);
	PackedInt64Array numbers;
	for (int i = 0; i < 96; i++) {
		INFO(i);
		numbers.push_back(i % 48 * 3);
		CHECK(reader->read_record() == Variant(Dictionary{ { "n", i % 48 * 3 } }));
	}
	CHECK(reader->is_eof());
	for (int i = 95; i >= 0; i--) {
		INFO(i);
		CHECK(reader->seek_record(i) == OK);
		CHECK(reader->read_record() == Variant(Dictionary{ { "n", i % 48 * 3 } }));
	}
	CHECK(reader->read_column_values("n") == Variant(numbers));
	CHECK(reader->read_column_values("n", 7, 2) == Variant(PackedInt64Array({ 21, 24 })));
	CHECK(reader->read_column_values("n", 45, 7) == Variant(PackedInt64Array({ 135, 138, 141, 0, 3, 6, 9 })));
	CHECK(reader->get_result()->is_ok());
}

TEST_CASE("[Parquet][Reader] Only the pages that are needed are unpacked (REQ-11, REQ-15)") {
	Array records;
	for (int i = 0; i < 6; i++) {
		records.push_back(Dictionary{ { "level", i }, { "price", i * 100 } });
	}
	PackedByteArray bytes = write_table(records, make_writer_options(2));
	ParquetFooter footer;
	String message;
	REQUIRE(read_bytes(bytes.ptr(), bytes.size(), footer, message) == OK);
	// The last byte of `price` in the second group.
	const ParquetColumnPart &part = footer.groups[1].parts[1];
	bytes.ptrw()[get_part_start(part) + part.packed_size - 1] ^= 0xFF;

	Ref<ParquetReader> reader = ParquetReader::open_bytes(bytes, make_reader_options({ "level" }));
	const Array levels = reader->read_records(10);
	REQUIRE(levels.size() == 6);
	CHECK(levels[2] == Variant(Dictionary{ { "level", 2 } }));
	CHECK(reader->get_result()->is_ok());

	ErrorTexts errors;
	reader = ParquetReader::open_bytes(bytes);
	CHECK(reader->seek_record(4) == OK);
	CHECK(reader->read_record() == records[4]);
	CHECK(reader->seek_record(0) == OK);
	CHECK(reader->read_records(10) == records.slice(0, 2));
	CHECK(reader->is_eof());
	const Ref<DataResult> result = reader->get_result();
	CHECK(result->get_error() == ERR_FILE_CORRUPT);
	CHECK(result->get_error_message().begins_with("Reading Parquet: column \"price\": the page at "));
	CHECK(result->get_error_message().ends_with(" has changed bytes, its checksum is wrong."));
	CHECK(result->get_error_line() == 3);
	CHECK(result->get_error_column() == 2);
	CHECK(result->get_error_variable() == "price");
	// The first error stays.
	CHECK(reader->seek_record(0) == OK);
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(errors.texts.is_empty());

	// One column alone: printed, and the reader stops.
	reader = ParquetReader::open_bytes(bytes);
	CHECK(reader->read_column_values("price", 0, 2) == Variant(PackedInt64Array({ 0, 100 })));
	CHECK(reader->read_column_values("price", 4) == Variant(PackedInt64Array({ 400, 500 })));
	CHECK(errors.texts.is_empty());
	CHECK(reader->read_column_values("price").get_type() == Variant::NIL);
	const String printed = errors.take();
	CHECK(printed == result->get_error_message());
	CHECK(reader->get_result()->get_error() == ERR_FILE_CORRUPT);
	CHECK(reader->get_result()->get_error_message() == printed);
	CHECK(reader->get_result()->get_error_line() == 3);
	CHECK(reader->get_result()->get_error_column() == 2);
	CHECK(reader->get_result()->get_error_variable() == "price");
	CHECK(reader->is_eof());
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(errors.texts.is_empty());
	// Every later call says it again: an empty list must not look like an answer.
	CHECK(reader->read_column_values("level").get_type() == Variant::NIL);
	CHECK(errors.take() == printed);
	CHECK(reader->get_missing_records("level").is_empty());
	CHECK(errors.take() == printed);

	// The record is the first one that is asked for and cannot be read.
	reader = ParquetReader::open_bytes(bytes);
	CHECK(reader->get_missing_records("price", 3, 1).is_empty());
	CHECK(errors.take() == printed);
	CHECK(reader->get_result()->get_error() == ERR_FILE_CORRUPT);
	CHECK(reader->get_result()->get_error_line() == 4);
	CHECK(reader->is_eof());
}

// A file with groups of these sizes and these entries (key, text) at its end; opening it reads no page.
static PackedByteArray make_entry_file(std::initializer_list<int64_t> p_groups, std::initializer_list<KeyValue<CharString, CharString>> p_entries) {
	ParquetFooter footer;
	footer.columns.push_back(ParquetFormat::make_column("level", Variant::INT));
	for (const int64_t records : p_groups) {
		add_group(footer, records);
		add_part(footer, make_part(4, 0, 16, records, ParquetOptions::COMPRESSION_NONE), 16);
	}
	LocalVector<uint8_t> end;
	REQUIRE(ParquetFormat::encode_file_end(footer, end) == OK);
	// The footer ends with the name of the program (field 6, 21 bytes), the stop byte, its size and the magic. The entries take their place.
	end.resize(end.size() - 8 - 1 - 21);
	end.push_back(0x19); // Field 5, a list.
	end.push_back(uint8_t((p_entries.size() << 4) | PARQUET_THRIFT_STRUCT));
	ParquetThriftWriter writer(end);
	for (const KeyValue<CharString, CharString> &entry : p_entries) {
		writer.begin_item();
		writer.write_text(1, entry.key);
		writer.write_text(2, entry.value);
		writer.end_struct();
	}
	end.push_back(0x00);
	return to_byte_array(make_file(end.ptr(), end.size(), 20));
}

static int get_group_size(const PackedByteArray &p_bytes) {
	const Ref<ParquetReader> reader = ParquetReader::open_bytes(p_bytes);
	CHECK(reader->is_open());
	return reader->get_records_per_group();
}

TEST_CASE("[Parquet][Reader] A file remembers the group size of its writer (REQ-30)") {
	Array records;
	for (int i = 0; i < 10; i++) {
		records.push_back(Dictionary{ { "level", i } });
	}
	// One group that is not full, exactly full, and several groups.
	CHECK(get_group_size(write_table(records, make_writer_options(100))) == 100);
	CHECK(get_group_size(write_table(records, make_writer_options(10))) == 10);
	CHECK(get_group_size(write_table(records, make_writer_options(4))) == 4);
	CHECK(get_group_size(write_table(records, make_writer_options(1))) == 1);
	CHECK(get_group_size(write_table(records, make_writer_options(1048576))) == 1048576);
	CHECK(get_group_size(write_table(records, Ref<ParquetOptions>())) == 65536);
	// An export of a whole value uses the same writer.
	CHECK(get_group_size(ParquetSerializer::serialize(records, make_writer_options(100))) == 100);
	CHECK(ParquetReader::open_bytes(write_table(records, make_writer_options(100)))->read_records(20) == records);
}

TEST_CASE("[Parquet][Reader] The group size of a file without a valid entry (REQ-31)") {
	const CharString key = "truely.records_per_group";
	CHECK(get_group_size(make_entry_file({ 10 }, {})) == 65536);
	CHECK(get_group_size(make_entry_file({ 70000 }, {})) == 70000);
	CHECK(get_group_size(make_entry_file({ 2000000 }, {})) == 1048576);
	CHECK(get_group_size(make_entry_file({ 10, 30, 5 }, {})) == 30);

	for (const char *text : { "abc", "0", "1048577", "", "-5", "+5", " 50", "50.0", "5e3", "18446744073709551716" }) {
		INFO(text);
		CHECK(get_group_size(make_entry_file({ 10 }, { { key, text } })) == 65536);
		CHECK(get_group_size(make_entry_file({ 10, 30, 5 }, { { key, text } })) == 30);
	}
	// Smaller than a group: the entry is wrong.
	CHECK(get_group_size(make_entry_file({ 10 }, { { key, "9" } })) == 65536);
	CHECK(get_group_size(make_entry_file({ 10, 30, 5 }, { { key, "29" } })) == 30);

	CHECK(get_group_size(make_entry_file({ 10 }, { { key, "10" } })) == 10);
	CHECK(get_group_size(make_entry_file({ 10, 30, 5 }, { { key, "500" } })) == 500);
	// Two entries: the first counts. Entries of other programs are skipped, also with a text that is no UTF-8.
	CHECK(get_group_size(make_entry_file({ 10 }, { { key, "500" }, { key, "600" } })) == 500);
	CHECK(get_group_size(make_entry_file({ 10 }, { { "pandas", "{}" }, { "\xC0\xFF", "\xFF" }, { key, "500" }, { "other", "7" } })) == 500);
	CHECK(get_group_size(make_entry_file({ 10 }, { { "truely.records_per_grou", "500" }, { "Truely.records_per_group", "500" } })) == 65536);
}

TEST_CASE("[Parquet][Reader] The columns of the options (REQ-11)") {
	const PackedByteArray bytes = write_table(make_drops(), make_writer_options(65536));
	ErrorDetector detector;
	const Ref<ParquetOptions> options = make_reader_options({ "price", "item_name", "price" });
	Ref<ParquetReader> reader = ParquetReader::open_bytes(bytes, options);
	REQUIRE(reader->is_open());
	// A change while the file is open has no effect.
	options->set_columns({ "level" });
	CHECK(reader->read_record() == Variant(Dictionary{ { "item_name", "Sword" }, { "price", 10 } }));
	CHECK(reader->get_columns().size() == 3);
	CHECK(reader->read_column_values("level") == Variant(PackedInt64Array({ 3, 0, 7 })));

	reader = ParquetReader::open_bytes(bytes, make_reader_options({ "price", "weight" }));
	CHECK_FALSE(reader->is_open());
	CHECK(reader->is_eof());
	CHECK(reader->get_record_count() == 0);
	CHECK(reader->get_result()->get_error() == ERR_DOES_NOT_EXIST);
	CHECK(reader->get_result()->get_error_message() == "Reading Parquet: the file has no column \"weight\", which ParquetOptions.columns names.");
	CHECK(reader->get_result()->get_error_variable() == "weight");
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[Parquet][Reader] A column that cannot be read is named (REQ-16)") {
	const UnreadableRecipe recipes[] = {
		{ "tags", true, 6, 0, 0, "holds nested values" },
		{ "tags", false, 2, 5, 0, "uses the compression LZ4" },
		{ "tags", false, 4, 0, 0, "holds values of the type FLOAT" },
		{ "tags", false, 2, 0, 5, "uses the encoding DELTA_BINARY_PACKED" },
		{ "level", false, 2, 0, 0, "has the name of another column" },
	};
	for (const UnreadableRecipe &recipe : recipes) {
		INFO(recipe.reason);
		const PackedByteArray bytes = make_unreadable_file(recipe);
		const String reason = vformat("Reading Parquet: column \"%s\" %s.", recipe.name, recipe.reason);
		ErrorTexts errors;
		// Only reading the column is an error.
		Ref<ParquetReader> reader = ParquetReader::open_bytes(bytes);
		REQUIRE(reader->is_open());
		CHECK(reader->get_result()->is_ok());
		const TypedArray<DataLayoutColumn> columns = reader->get_columns();
		REQUIRE(columns.size() == 2);
		CHECK(Ref<DataLayoutColumn>(columns[0])->get_value_type() == Variant::INT);
		CHECK(Ref<DataLayoutColumn>(columns[1])->get_name() == StringName(recipe.name));
		CHECK(Ref<DataLayoutColumn>(columns[1])->get_value_type() == Variant::NIL);

		CHECK(reader->read_record().get_type() == Variant::NIL);
		CHECK(reader->get_result()->get_error() == ERR_UNAVAILABLE);
		CHECK(reader->get_result()->get_error_message() == reason + " Name the other columns in ParquetOptions.columns to read them.");
		CHECK(reader->get_result()->get_error_line() == 0);
		CHECK(reader->get_result()->get_error_column() == 2);
		CHECK(errors.texts.is_empty());

		reader = ParquetReader::open_bytes(bytes, make_reader_options({ "level" }));
		if (String(recipe.name) == "tags") {
			CHECK(reader->read_column_values("tags").get_type() == Variant::NIL);
			CHECK(errors.take() == reason);
			CHECK(reader->get_missing_records("tags").is_empty());
			CHECK(errors.take() == reason);
			CHECK(reader->get_result()->is_ok());
		}
		CHECK(reader->read_column_values("level") == Variant(PackedInt64Array({ 3, 7 })));
		const Array records = { Dictionary{ { "level", 3 } }, Dictionary{ { "level", 7 } } };
		CHECK(reader->read_records(10) == records);
		CHECK(reader->get_result()->is_ok());
		CHECK(errors.texts.is_empty());
	}

	// An encoding that only the page names. One column alone: the reader stays usable.
	Ref<ParquetReader> reader = ParquetReader::open_bytes(make_page_file({ PageRecipe(0, 5, make_body(make_ints({ 3, 7 }))) }, 2));
	REQUIRE(reader->is_open());
	{
		ErrorTexts errors;
		CHECK(reader->read_column_values("level").get_type() == Variant::NIL);
		CHECK(errors.take() == "Reading Parquet: column \"level\" uses the encoding DELTA_BINARY_PACKED.");
		CHECK(reader->get_result()->is_ok());
		CHECK_FALSE(reader->is_eof());
	}
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->get_error() == ERR_UNAVAILABLE);
	CHECK(reader->get_result()->get_error_message() == "Reading Parquet: column \"level\" uses the encoding DELTA_BINARY_PACKED. Name the other columns in ParquetOptions.columns to read them.");
}

TEST_CASE("[Parquet][Reader] A broken page after a column that cannot be read (REQ-15, REQ-16)") {
	// `level` has a good page and one with too few values, the encoding of `tags` is not read.
	LocalVector<uint8_t> bytes = LocalVector<uint8_t>({ 'P', 'A', 'R', '1' });
	append_page(PageRecipe(0, 0, make_body(make_ints({ 3, 7 }))), bytes);
	append_page(PageRecipe(0, 0, make_body(make_ints({ 9 }))), bytes);
	const int64_t tags_place = bytes.size();
	PageRecipe tags(0, 5, make_body(make_ints({ 1, 2, 3, 4 })));
	tags.value_count = 4;
	append_page(tags, bytes);
	ParquetFooter footer;
	footer.columns.push_back(ParquetFormat::make_column("level", Variant::INT));
	footer.columns.push_back(ParquetFormat::make_column("tags", Variant::INT));
	add_group(footer, 4);
	add_part(footer, make_part(4, 0, tags_place - 4, 4, ParquetOptions::COMPRESSION_NONE), 16);
	add_part(footer, make_part(tags_place, 0, int64_t(bytes.size()) - tags_place, 4, ParquetOptions::COMPRESSION_NONE), 16);
	REQUIRE(ParquetFormat::encode_file_end(footer, bytes) == OK);

	ErrorTexts errors;
	const Ref<ParquetReader> reader = ParquetReader::open_bytes(to_byte_array(bytes));
	REQUIRE(reader->is_open());
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->get_error() == ERR_UNAVAILABLE);
	CHECK(reader->get_result()->get_error_variable() == "tags");

	// A good page can still be read, and the error stays.
	CHECK(reader->read_column_values("level", 0, 2) == Variant(PackedInt64Array({ 3, 7 })));
	CHECK(errors.texts.is_empty());
	CHECK(reader->get_result()->get_error() == ERR_UNAVAILABLE);

	CHECK(reader->read_column_values("level", 1).get_type() == Variant::NIL);
	const String printed = errors.take();
	CHECK(printed.begins_with("Reading Parquet: column \"level\": the page at "));
	CHECK(printed.ends_with(" has too few bytes for its values."));
	CHECK(reader->get_result()->get_error() == ERR_FILE_CORRUPT);
	CHECK(reader->get_result()->get_error_message() == printed);
	CHECK(reader->get_result()->get_error_line() == 3);
	CHECK(reader->get_result()->get_error_column() == 1);
	CHECK(reader->get_result()->get_error_variable() == "level");
	// Stopped, also for the good page.
	CHECK(reader->is_eof());
	CHECK(reader->read_column_values("level", 0, 2).get_type() == Variant::NIL);
	CHECK(errors.take() == printed);
}

TEST_CASE("[Parquet][Reader] Wrong arguments change nothing") {
	const Array drops = make_drops();
	const Ref<ParquetReader> reader = ParquetReader::open_bytes(write_table(drops, make_writer_options(2)));
	REQUIRE(reader->seek_record(1) == OK);
	CHECK(reader->seek_record(-1) == ERR_PARAMETER_RANGE_ERROR);
	CHECK(reader->seek_record(4) == ERR_PARAMETER_RANGE_ERROR);
	CHECK(reader->get_record_index() == 1);
	CHECK(reader->read_records(0).is_empty());
	CHECK(reader->read_records(-1).is_empty());
	CHECK(reader->get_record_index() == 1);

	ErrorTexts errors;
	CHECK(reader->read_column_values("weight").get_type() == Variant::NIL);
	CHECK(errors.take() == "Reading Parquet: the file has no column \"weight\". Its columns are item_name, level, price.");
	CHECK(reader->read_column_values("level", -1).get_type() == Variant::NIL);
	CHECK(errors.take() == "Reading Parquet: the first record -1 is outside the file, it has 3 records.");
	CHECK(reader->read_column_values("level", 4).get_type() == Variant::NIL);
	CHECK(errors.take() == "Reading Parquet: the first record 4 is outside the file, it has 3 records.");
	CHECK(reader->get_missing_records("weight").is_empty());
	CHECK(errors.texts.size() == 1);
	CHECK(reader->get_missing_records("level", 4).is_empty());
	CHECK(errors.texts.size() == 2);
	errors.texts.clear();
	CHECK(reader->read_column_values("level", 3) == Variant(PackedInt64Array()));
	CHECK(reader->read_column_values("level", 1, INT64_MAX) == Variant(PackedInt64Array({ 0, 7 })));
	CHECK(reader->read_column_values("level", 1, INT64_MIN) == Variant(PackedInt64Array({ 0, 7 })));
	CHECK(errors.texts.is_empty());
	CHECK(reader->read_record() == drops[1]);

	reader->close();
	CHECK(reader->read_column_values("level").get_type() == Variant::NIL);
	CHECK(errors.texts.size() == 1);
	CHECK(reader->get_missing_records("level").is_empty());
	CHECK(errors.texts.size() == 2);
	CHECK(reader->seek_record(0) == ERR_UNCONFIGURED);
	CHECK(errors.texts.size() == 3);
}

TEST_CASE("[Parquet][Reader] A table without records") {
	PackedByteArray bytes;
	for (const uint8_t byte : own_empty_file) {
		bytes.push_back(byte);
	}
	ErrorDetector detector;
	const Ref<ParquetReader> reader = ParquetReader::open_bytes(bytes);
	REQUIRE(reader->is_open());
	CHECK(reader->is_eof());
	CHECK(reader->get_columns().size() == 3);
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->is_ok());
	CHECK(reader->read_column_values("level") == Variant(PackedInt64Array()));
	CHECK(reader->read_column_values("item_name") == Variant(PackedStringArray()));
	CHECK(reader->get_missing_records("level").is_empty());
	CHECK(reader->seek_record(0) == OK);
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[Parquet][Reader] A file that cannot be opened (REQ-15)") {
	ErrorDetector detector;
	const String path = TestUtils::get_temp_path("parquet_reader_text.parquet");
	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
	Ref<ParquetReader> reader = ParquetReader::open(path);
	REQUIRE(reader.is_valid());
	CHECK_FALSE(reader->is_open());
	CHECK(reader->get_result()->get_error() == ERR_FILE_NOT_FOUND);
	CHECK(reader->get_result()->get_error_message() == vformat("Reading \"%s\": the file does not exist.", path));

	write_text_file(path, "item_name,level\nSword,3\n");
	reader = ParquetReader::open(path);
	CHECK_FALSE(reader->is_open());
	CHECK(reader->get_result()->get_error() == ERR_FILE_UNRECOGNIZED);
	CHECK(reader->get_result()->get_error_message() == vformat("Reading \"%s\": it is no Parquet file.", path));
	reader.unref();
	DirAccess::remove_absolute(path);

	reader = ParquetReader::open_bytes(PackedByteArray());
	CHECK_FALSE(reader->is_open());
	CHECK(reader->get_result()->get_error() == ERR_FILE_UNRECOGNIZED);

	const PackedByteArray bytes = write_table(make_drops(), make_writer_options(2));
	for (int64_t length = 4; length < bytes.size(); length++) {
		INFO(length);
		reader = ParquetReader::open_bytes(bytes.slice(0, length));
		CHECK_FALSE(reader->is_open());
		CHECK(reader->get_result()->get_error() == ERR_FILE_CORRUPT);
		CHECK(reader->get_result()->get_error_message() == "Reading Parquet: the end of the file is missing.");
		CHECK(reader->read_record().get_type() == Variant::NIL);
	}
	CHECK_FALSE(detector.has_error);
}

TEST_CASE("[Parquet][Reader] Every byte of a file changed: an error or all records (REQ-15)") {
	LocalVector<uint8_t> file = LocalVector<uint8_t>(Span<uint8_t>(own_pages, sizeof(own_pages)));
	ParquetFooter footer;
	for (int i = 0; i < 3; i++) {
		footer.columns.push_back(ParquetFormat::make_column("column " + itos(i), get_own_page_values(i).type));
	}
	add_group(footer, 3);
	for (const ParquetColumnPart &part : own_page_parts) {
		add_part(footer, part, part.packed_size);
	}
	REQUIRE(ParquetFormat::encode_file_end(footer, file) == OK);
	PackedByteArray bytes = to_byte_array(file);
	REQUIRE(ParquetReader::open_bytes(bytes)->read_records(10).size() == 3);

	int error_count = 0;
	for (int64_t i = 0; i < bytes.size(); i++) {
		bool is_body = false;
		for (int k = 0; k < 3; k++) {
			const int64_t end = own_page_parts[k].values_offset + own_page_parts[k].packed_size;
			is_body = is_body || (i < end && i >= end - int64_t(own_page_body_sizes[k]));
		}
		const uint8_t old_byte = bytes[i];
		for (const uint8_t new_byte : { uint8_t(0x00), uint8_t(0xFF), uint8_t(old_byte ^ 0x80) }) {
			if (new_byte == old_byte) {
				continue;
			}
			INFO(i, " ", int(new_byte));
			bytes.set(i, new_byte);
			ErrorTexts errors;
			const Ref<ParquetReader> reader = ParquetReader::open_bytes(bytes);
			const bool was_open = reader->is_open();
			const int64_t size = reader->read_records(10).size();
			const Ref<DataResult> result = reader->get_result();
			CHECK(errors.texts.is_empty());
			if (result->is_ok()) {
				CHECK(was_open);
				CHECK(size == 3);
			} else {
				error_count++;
				CHECK(result->get_error_message().begins_with("Reading Parquet: "));
				CHECK(size == 0);
			}
			if (is_body) {
				CHECK(result->get_error() == ERR_FILE_CORRUPT);
				CHECK(result->get_error_message().contains("checksum"));
			}
			if (was_open) {
				const Ref<ParquetReader> column_reader = ParquetReader::open_bytes(bytes);
				const Variant values = column_reader->read_column_values("column 1");
				const Error column_error = column_reader->get_result()->get_error();
				if (values.get_type() == Variant::NIL) {
					CHECK(errors.texts.size() == 1);
					// Not stopped: the name or the kind of the column changed.
					CHECK((column_error == OK || column_error == ERR_FILE_CORRUPT || column_error == ERR_OUT_OF_MEMORY));
					CHECK((!is_body || column_error == ERR_FILE_CORRUPT));
				} else {
					CHECK(column_error == OK);
					CHECK(PackedInt64Array(values).size() == 3);
					CHECK(errors.texts.is_empty());
				}
			}
		}
		bytes.set(i, old_byte);
	}
	CHECK(error_count > 0);
}

TEST_CASE("[Parquet][Reader] Huge numbers in a small file reserve nothing (REQ-13, REQ-15)") {
	const PageRecipe good(0, 0, make_body(make_ints({ 3, 7 })));
	const int64_t huge = int64_t(1) << 62;
	ErrorTexts errors;
	Ref<ParquetReader> reader = ParquetReader::open_bytes(make_page_file({ good }, huge));
	REQUIRE(reader->is_open());
	CHECK(reader->get_record_count() == huge);
	CHECK(reader->read_column_values("level", 0, 2) == Variant(PackedInt64Array({ 3, 7 })));
	CHECK(errors.texts.is_empty());
	const String reason = vformat("Reading Parquet: column \"level\": the pages have 2 records, the group has %d.", huge);
	CHECK(reader->read_column_values("level").get_type() == Variant::NIL);
	CHECK(errors.take() == reason);
	CHECK(reader->get_result()->get_error() == ERR_FILE_CORRUPT);
	CHECK(reader->get_result()->get_error_line() == 3);
	reader = ParquetReader::open_bytes(make_page_file({ good }, huge));
	CHECK(reader->get_missing_records("level").is_empty());
	CHECK(errors.take() == reason);
	CHECK(reader->get_result()->get_error() == ERR_FILE_CORRUPT);
	reader = ParquetReader::open_bytes(make_page_file({ good }, huge));
	CHECK(reader->read_records(INT64_MAX).size() == 2);
	CHECK(reader->get_result()->get_error() == ERR_FILE_CORRUPT);
	CHECK(reader->get_result()->get_error_message() == reason);
	CHECK(reader->get_result()->get_error_line() == 3);
	// The last record of the claim.
	reader = ParquetReader::open_bytes(make_page_file({ good }, huge));
	CHECK(reader->seek_record(huge - 1) == OK);
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->get_error_message() == reason);
	CHECK(reader->get_result()->get_error_line() == INT32_MAX);

	PageRecipe page = good;
	page.value_count = 2000000000;
	reader = ParquetReader::open_bytes(make_page_file({ page }, 2000000000));
	REQUIRE(reader->is_open());
	CHECK(reader->read_record().get_type() == Variant::NIL);
	CHECK(reader->get_result()->get_error() == ERR_OUT_OF_MEMORY);
	CHECK(reader->get_result()->get_error_message() == "Reading Parquet: column \"level\": the page at 4 takes more than 64 MiB.");
	CHECK(errors.texts.is_empty());
}

// An object with every kind of value of the class page of `ParquetSerializer`.
class ParquetTestReward : public Resource {
	GDCLASS(ParquetTestReward, Resource);

	int gold = 0;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_gold", "value"), &ParquetTestReward::set_gold);
		ClassDB::bind_method(D_METHOD("get_gold"), &ParquetTestReward::get_gold);
		ADD_PROPERTY(PropertyInfo(Variant::INT, "gold"), "set_gold", "get_gold");
	}

public:
	void set_gold(int p_value) { gold = p_value; }
	int get_gold() const { return gold; }
};

class ParquetTestDrop : public Resource {
	GDCLASS(ParquetTestDrop, Resource);

	String item_name;
	int rarity = 0;
	Color tint = Color(1, 0, 0, 1);
	Vector2 place = Vector2(1.5, -2);
	PackedStringArray tags;
	PackedByteArray icon;
	Ref<ParquetTestReward> reward;
	Array effects;

protected:
	static void _bind_methods() {
		ClassDB::bind_method(D_METHOD("set_item_name", "value"), &ParquetTestDrop::set_item_name);
		ClassDB::bind_method(D_METHOD("get_item_name"), &ParquetTestDrop::get_item_name);
		ClassDB::bind_method(D_METHOD("set_rarity", "value"), &ParquetTestDrop::set_rarity);
		ClassDB::bind_method(D_METHOD("get_rarity"), &ParquetTestDrop::get_rarity);
		ClassDB::bind_method(D_METHOD("set_tint", "value"), &ParquetTestDrop::set_tint);
		ClassDB::bind_method(D_METHOD("get_tint"), &ParquetTestDrop::get_tint);
		ClassDB::bind_method(D_METHOD("set_place", "value"), &ParquetTestDrop::set_place);
		ClassDB::bind_method(D_METHOD("get_place"), &ParquetTestDrop::get_place);
		ClassDB::bind_method(D_METHOD("set_tags", "value"), &ParquetTestDrop::set_tags);
		ClassDB::bind_method(D_METHOD("get_tags"), &ParquetTestDrop::get_tags);
		ClassDB::bind_method(D_METHOD("set_icon", "value"), &ParquetTestDrop::set_icon);
		ClassDB::bind_method(D_METHOD("get_icon"), &ParquetTestDrop::get_icon);
		ClassDB::bind_method(D_METHOD("set_reward", "value"), &ParquetTestDrop::set_reward);
		ClassDB::bind_method(D_METHOD("get_reward"), &ParquetTestDrop::get_reward);
		ClassDB::bind_method(D_METHOD("set_effects", "value"), &ParquetTestDrop::set_effects);
		ClassDB::bind_method(D_METHOD("get_effects"), &ParquetTestDrop::get_effects);
		ADD_PROPERTY(PropertyInfo(Variant::STRING, "item_name"), "set_item_name", "get_item_name");
		ADD_PROPERTY(PropertyInfo(Variant::INT, "rarity", PROPERTY_HINT_ENUM, "Common,Rare,Epic"), "set_rarity", "get_rarity");
		ADD_PROPERTY(PropertyInfo(Variant::COLOR, "tint"), "set_tint", "get_tint");
		ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "place"), "set_place", "get_place");
		ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "tags"), "set_tags", "get_tags");
		ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "icon"), "set_icon", "get_icon");
		ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "reward", PROPERTY_HINT_RESOURCE_TYPE, "ParquetTestReward"), "set_reward", "get_reward");
		ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "effects"), "set_effects", "get_effects");
	}

public:
	void set_item_name(const String &p_value) { item_name = p_value; }
	String get_item_name() const { return item_name; }
	void set_rarity(int p_value) { rarity = p_value; }
	int get_rarity() const { return rarity; }
	void set_tint(const Color &p_value) { tint = p_value; }
	Color get_tint() const { return tint; }
	void set_place(const Vector2 &p_value) { place = p_value; }
	Vector2 get_place() const { return place; }
	void set_tags(const PackedStringArray &p_value) { tags = p_value; }
	PackedStringArray get_tags() const { return tags; }
	void set_icon(const PackedByteArray &p_value) { icon = p_value; }
	PackedByteArray get_icon() const { return icon; }
	void set_reward(const Ref<ParquetTestReward> &p_value) { reward = p_value; }
	Ref<ParquetTestReward> get_reward() const { return reward; }
	void set_effects(const Array &p_value) { effects = p_value; }
	Array get_effects() const { return effects; }
};

static void register_test_classes() {
	static bool registered = false;
	if (!registered) {
		registered = true;
		GDREGISTER_CLASS(ParquetTestReward);
		GDREGISTER_CLASS(ParquetTestDrop);
	}
}

static Ref<ParquetTestReward> make_reward(int p_gold) {
	Ref<ParquetTestReward> reward;
	reward.instantiate();
	reward->set_gold(p_gold);
	return reward;
}

static Ref<ParquetTestDrop> make_test_drop(const String &p_name, int p_rarity) {
	register_test_classes();
	Ref<ParquetTestDrop> drop;
	drop.instantiate();
	drop->set_item_name(p_name);
	drop->set_rarity(p_rarity);
	return drop;
}

static PackedStringArray get_column_names(const Ref<ParquetReader> &p_reader) {
	PackedStringArray names;
	const TypedArray<DataLayoutColumn> columns = p_reader->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		names.push_back(Ref<DataLayoutColumn>(columns[i])->get_name());
	}
	return names;
}

static Dictionary get_column_types(const PackedByteArray &p_bytes) {
	const Ref<ParquetReader> reader = ParquetReader::open_bytes(p_bytes);
	REQUIRE(reader->is_open());
	Dictionary types;
	const TypedArray<DataLayoutColumn> columns = reader->get_columns();
	for (int i = 0; i < columns.size(); i++) {
		const Ref<DataLayoutColumn> column = columns[i];
		types[String(column->get_name())] = column->get_value_type();
	}
	return types;
}

// Writes the value and reads the plain table back.
static Array serialize_and_read(const Variant &p_value, PackedStringArray &r_columns, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>()) {
	const Ref<DataResult> result = ParquetSerializer::try_serialize(p_value, p_options);
	INFO(result->get_error_message());
	REQUIRE(result->is_ok());
	const Ref<ParquetReader> reader = ParquetReader::open_bytes(result->get_value());
	REQUIRE(reader->is_open());
	r_columns = get_column_names(reader);
	return reader->read_records(INT64_MAX);
}

static String get_serialize_error(const Variant &p_value, Error p_error, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>()) {
	const Ref<DataResult> result = ParquetSerializer::try_serialize(p_value, p_options);
	CHECK(result->get_error() == p_error);
	return result->get_error_message();
}

static Ref<ParquetOptions> make_key_options(const String &p_key) {
	Ref<ParquetOptions> options;
	options.instantiate();
	options->set_key(p_key);
	return options;
}

TEST_CASE("[Parquet][Serializer] A list of objects: every kind of value (REQ-6)") {
	const Ref<ParquetTestDrop> sword = make_test_drop("Sword", 2);
	sword->set_tags({ "sharp", "a, b" });
	sword->set_icon({ 1, 2, 255 });
	sword->set_reward(make_reward(5));
	const Ref<ParquetTestDrop> bow = make_test_drop("Bow", 7); // No name for this number.
	bow->set_tint(Color(2, 0, 0.5, 1));
	PackedStringArray columns;
	const Array records = serialize_and_read(Array{ sword, bow }, columns);
	CHECK(columns == PackedStringArray({ "item_name", "rarity", "tint", "place", "tags", "icon", "effects", "reward.gold" }));
	REQUIRE(records.size() == 2);
	const Dictionary first = records[0];
	CHECK(first["item_name"] == Variant("Sword"));
	CHECK(first["rarity"] == Variant("epic"));
	CHECK(first["tint"] == Variant("#ff0000ff"));
	CHECK(first["place"] == Variant("1.5 -2.0"));
	CHECK(first["tags"] == Variant("sharp,\"a, b\""));
	CHECK(first["icon"] == Variant(PackedByteArray({ 1, 2, 255 })));
	CHECK(first["reward.gold"] == Variant(5));
	const Dictionary second = records[1];
	CHECK(second["rarity"] == Variant("7"));
	CHECK(second["tint"] == Variant("2.0 0.0 0.5 1.0"));
	CHECK_FALSE(second.has("reward.gold")); // Missing, not 0.

	// The texts are the ones the mapper reads.
	const DataMapper *mapper = DataMapper::get_singleton();
	CHECK(mapper->from_values(first["place"], Variant::VECTOR2) == Variant(Vector2(1.5, -2)));
	CHECK(mapper->from_values(second["tint"], Variant::COLOR) == Variant(Color(2, 0, 0.5, 1)));
}

TEST_CASE("[Parquet][Serializer] The mapping of the options (REQ-6)") {
	const Ref<ParquetTestDrop> sword = make_test_drop("Sword", 2);
	Ref<DataMapperOptions> mapping;
	mapping.instantiate();
	mapping->set_enum_form(DataMapperOptions::ENUM_FORM_NUMBER);
	mapping->set_name_case(DataMapperOptions::NAME_CASE_PASCAL);
	Ref<PropertySelection> selection;
	selection.instantiate();
	selection->set_properties({ "item_name", "rarity" });
	mapping->set_selection(selection);
	const Ref<ParquetOptions> options = make_writer_options(10);
	options->set_mapping(mapping);
	PackedStringArray columns;
	const Array records = serialize_and_read(sword, columns, options); // One object is one record.
	CHECK(columns == PackedStringArray({ "ItemName", "Rarity" }));
	REQUIRE(records.size() == 1);
	CHECK(Dictionary(records[0])["Rarity"] == Variant(2));
}

TEST_CASE("[Parquet][Serializer] Records: missing values, late columns and numbers (REQ-6)") {
	PackedStringArray columns;
	const Array source = { Dictionary{ { "level", 3 }, { "reward", Variant() } }, Dictionary{ { "level", Variant() }, { "a.b", true } },
		Dictionary{ { "level", 2.5 }, { "reward", Dictionary{ { "gold", 1 } } }, { "late", "x" } } };
	// One record per group: the first group shows neither all columns nor the type.
	const Array records = serialize_and_read(source, columns, make_writer_options(1));
	CHECK(columns == PackedStringArray({ "level", "a\\.b", "reward.gold", "late" }));
	REQUIRE(records.size() == 3);
	CHECK(records[0] == Variant(Dictionary{ { "level", 3.0 } }));
	CHECK(records[1] == Variant(Dictionary{ { "a\\.b", true } }));
	CHECK(records[2] == Variant(Dictionary{ { "level", 2.5 }, { "reward.gold", 1 }, { "late", "x" } }));
}

TEST_CASE("[Parquet][Serializer] A Dictionary of records and its key (REQ-6)") {
	PackedStringArray columns;
	const Dictionary source = { { "sword", Dictionary{ { "level", 3 } } }, { "bow", Dictionary{ { "level", 7 } } } };
	Array records = serialize_and_read(source, columns);
	CHECK(columns == PackedStringArray({ "key", "level" }));
	REQUIRE(records.size() == 2);
	CHECK(records[1] == Variant(Dictionary{ { "key", "bow" }, { "level", 7 } }));

	const Dictionary numbers = { { 4, make_test_drop("Sword", 0) } };
	records = serialize_and_read(numbers, columns, make_key_options("item_name"));
	CHECK(columns[0] == "item_name");
	CHECK(Dictionary(records[0])["item_name"] == Variant("Sword")); // The record holds its key itself.
	records = serialize_and_read(numbers, columns, make_key_options("id"));
	CHECK(Dictionary(records[0])["id"] == Variant(4));

	const Dictionary taken = { { "a", Dictionary{ { "key", 1 } } } };
	CHECK(get_serialize_error(taken, ERR_DUPLICATE_SYMBOL).contains("ParquetOptions.key"));
	CHECK(get_serialize_error(make_drops(), ERR_INVALID_PARAMETER, make_key_options("id")) == "Writing Parquet: the key \"id\" is no column.");
	serialize_and_read(make_drops(), columns, make_key_options("level"));
	CHECK(columns == PackedStringArray({ "item_name", "level", "price" }));
}

TEST_CASE("[Parquet][Serializer] A list of simple values") {
	PackedStringArray columns;
	Array records = serialize_and_read(Array{ 1, Variant(), 3 }, columns);
	CHECK(columns == PackedStringArray({ "value" }));
	REQUIRE(records.size() == 3);
	CHECK(records[0] == Variant(Dictionary{ { "value", 1 } }));
	CHECK(records[1] == Variant(Dictionary()));
	records = serialize_and_read(PackedVector2Array({ Vector2(1, 2) }), columns);
	CHECK(records[0] == Variant(Dictionary{ { "value", "1.0 2.0" } }));
	CHECK(get_column_types(ParquetSerializer::serialize(TypedArray<int>())) == Dictionary{ { "value", Variant::INT } });
}

TEST_CASE("[Parquet][Serializer] Lists without records keep the columns of the type (REQ-6)") {
	register_test_classes();
	PackedStringArray columns;
	CHECK(serialize_and_read(TypedArray<ParquetTestReward>(), columns).is_empty());
	CHECK(columns == PackedStringArray({ "gold" }));
	const Dictionary types = get_column_types(ParquetSerializer::serialize(TypedArray<ParquetTestDrop>()));
	CHECK(types["rarity"] == Variant(Variant::STRING));
	CHECK(types["place"] == Variant(Variant::STRING));
	CHECK(types["icon"] == Variant(Variant::PACKED_BYTE_ARRAY));
	CHECK(serialize_and_read(Array(), columns).is_empty());
	CHECK(columns.is_empty());
}

TEST_CASE("[Parquet][Serializer] A DataTable: its columns and types, also empty ones (REQ-6)") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("pos.x", Variant::FLOAT);
	table->add_column("level", Variant::INT);
	table->add_column("rare", Variant::BOOL);
	table->add_column("tint", Variant::COLOR);
	const PackedByteArray empty = ParquetSerializer::serialize(table);
	const Dictionary types = { { "pos.x", Variant::FLOAT }, { "level", Variant::INT }, { "rare", Variant::BOOL }, { "tint", Variant::STRING } };
	CHECK(get_column_types(empty) == types);

	table->add_row(Dictionary{ { "pos.x", 1.0 }, { "tint", Color(0, 1, 0) } });
	table->add_row(Dictionary{ { "level", 4 } });
	PackedStringArray columns;
	const Array records = serialize_and_read(table, columns);
	REQUIRE(records.size() == 2);
	CHECK(records[0] == Variant(Dictionary{ { "pos.x", 1.0 }, { "tint", "#00ff00ff" } }));
	CHECK(records[1] == Variant(Dictionary{ { "level", 4 } }));
	CHECK(get_column_types(ParquetSerializer::serialize(table)) == types);
}

TEST_CASE("[Parquet][Serializer] A value that does not fit names the variable (REQ-17)") {
	const Ref<ParquetTestDrop> sword = make_test_drop("Sword", 0);
	const Ref<ParquetTestDrop> bow = make_test_drop("Bow", 0);
	bow->set_effects(Array{ make_reward(1) });
	const Array drops = { sword, bow };
	const String path = TestUtils::get_temp_path("parquet_serializer_nested.parquet");
	write_text_file(path, "old");
	ErrorTexts errors;
	CHECK(ParquetSerializer::serialize_to_file(path, drops) == ERR_INVALID_DATA);
	const String message = vformat("Writing \"%s\": \"effects\" in record 2 is a list of objects. Parquet holds one flat table: leave it out, or use JSON or SQLite.", path);
	CHECK(errors.texts.size() == 1);
	errors.texts.clear();
	const Ref<DataResult> result = ParquetSerializer::try_serialize_to_file(path, drops);
	CHECK(errors.texts.is_empty());
	CHECK(result->get_error_message() == message);
	CHECK(result->get_error_variable() == "effects");
	CHECK(result->get_error_line() == 2);
	CHECK(FileAccess::get_file_as_string(path) == "old");
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);
	CHECK(ParquetSerializer::serialize(drops).is_empty());
	CHECK(errors.texts.size() == 1);

	const Array mixed = { Dictionary{ { "level", 3 } }, Dictionary{ { "level", "high" } } };
	CHECK(get_serialize_error(mixed, ERR_INVALID_DATA).begins_with("Writing Parquet: \"level\" in record 2 has the type String"));
	CHECK(get_serialize_error(Array{ Dictionary{ { "a", 1 } }, 5 }, ERR_INVALID_DATA).contains("record 2"));
	CHECK(get_serialize_error(Array{ Variant(), Dictionary{ { "a", 1 } } }, ERR_INVALID_DATA).contains("record 1 is null"));
	const Array half = { Dictionary{ { "reward", "x" } }, Dictionary{ { "reward", Dictionary{ { "gold", 1 } } } } };
	CHECK(get_serialize_error(half, ERR_INVALID_DATA).contains("\"reward\" is an object in some records"));
	CHECK(get_serialize_error(Variant(), ERR_INVALID_PARAMETER) == "Writing Parquet: a file holds a list, a Dictionary of records, a DataTable or one object.");
	CHECK(get_serialize_error(5, ERR_INVALID_PARAMETER) != "");
}

TEST_CASE("[Parquet][Serializer] Files, compression and the layout of the options (REQ-9, REQ-18)") {
	const String path = TestUtils::get_temp_path("parquet_serializer.parquet");
	for (const ParquetOptions::CompressionKind compression : COMPRESSIONS) {
		CHECK(ParquetSerializer::serialize_to_file(path, make_drops(), make_writer_options(2, compression)) == OK);
		const Ref<ParquetReader> reader = ParquetReader::open(path);
		CHECK(reader->read_records(INT64_MAX) == make_drops());
		reader->close();
	}
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));

	const Ref<ParquetOptions> options = make_writer_options(2);
	options->set_layout(make_layout({ { "price", Variant::FLOAT }, { "note", Variant::STRING } }));
	const Ref<DataResult> result = ParquetSerializer::try_serialize_to_file(path, make_drops(), options);
	CHECK(result->is_ok());
	CHECK(result->get_warnings().size() == 1); // The other variables were left out.
	CHECK(get_column_names(ParquetReader::open(path)) == PackedStringArray({ "price", "note" }));
	DirAccess::remove_absolute(path);

	CHECK(ParquetSerializer::try_serialize_to_file(path.get_base_dir().path_join("no_such_folder/drops.parquet"), make_drops())->get_error() == ERR_FILE_CANT_WRITE);
	CHECK(ParquetSerializer::try_serialize_to_file("", make_drops())->get_error() == ERR_FILE_CANT_WRITE);
}

#ifdef THREADS_ENABLED
// Runs the messages until no request works on the file. Cancels after the first piece if wanted.
static bool run_request(const String &p_path, const Ref<LoadRequest> &p_request, bool p_cancel) {
	bool partial = false;
	const uint64_t start = OS::get_singleton()->get_ticks_msec();
	while (ParquetRequest::is_busy(p_path) && OS::get_singleton()->get_ticks_msec() - start < 20000) {
		MessageQueue::get_singleton()->flush();
		const int done = p_request->get_completed_count();
		if (done > 0 && done < p_request->get_total_count()) {
			partial = true;
			if (p_cancel) {
				p_request->cancel();
			}
		}
		OS::get_singleton()->delay_usec(100);
	}
	MessageQueue::get_singleton()->flush();
	return partial;
}
#endif // THREADS_ENABLED

static Array make_many_drops(int p_count) {
	Array records;
	for (int i = 0; i < p_count; i++) {
		records.push_back(Dictionary{ { "level", i }, { "item_name", "Sword " + itos(i) } });
	}
	return records;
}

#ifdef THREADS_ENABLED
TEST_CASE("[Parquet][Serializer] In the background: copied values, progress and cancel (REQ-14, REQ-18)") {
	const String path = TestUtils::get_temp_path("parquet_serializer_request.parquet");
	const Ref<ParquetOptions> options = make_writer_options(100);
	Array records = make_many_drops(2000);
	Ref<LoadRequest> request = ParquetSerializer::request_serialize_to_file(path, records, options);
	REQUIRE(request.is_valid());
	CHECK(request->is_running());
	Dictionary last_record = records[1999];
	last_record["level"] = -1; // Too late: the values are copied.
	options->set_records_per_group(1);
	CHECK(ParquetSerializer::try_serialize_to_file(path, records)->get_error() == ERR_BUSY);
	run_request(path, request, false);
	CHECK(request->get_state() == LoadRequest::STATE_FINISHED);
	CHECK(request->get_total_count() == 20);
	CHECK(request->get_ratio() == 1.0f);
	REQUIRE(request->get_result().is_valid());
	CHECK(request->get_result()->is_ok());
	Ref<ParquetReader> reader = ParquetReader::open(path);
	CHECK(reader->get_record_count() == 2000);
	CHECK(reader->seek_record(1999) == OK);
	CHECK(Dictionary(reader->read_record())["level"] == Variant(1999));
	reader->close();

	// Canceled before the end: the old file stays.
	const PackedByteArray old = FileAccess::get_file_as_bytes(path);
	request = ParquetSerializer::request_serialize_to_file(path, make_many_drops(2000), make_writer_options(1));
	CHECK(run_request(path, request, true));
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	CHECK_FALSE(ParquetRequest::is_busy(path));
	CHECK(FileAccess::get_file_as_bytes(path) == old);
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));

	// Canceled when the only group is running or packed already: also the last piece does not touch the old file.
	const Array few = make_many_drops(30);
	for (const bool is_packed : { false, true }) {
		INFO(is_packed);
		request = ParquetSerializer::request_serialize_to_file(path, few, make_writer_options(100));
		if (is_packed) {
			const int64_t new_size = ParquetSerializer::serialize(few, make_writer_options(100)).size();
			bool is_there = false;
			for (int i = 0; i < 5000 && !is_there; i++) {
				OS::get_singleton()->delay_usec(1000);
				is_there = FileAccess::exists(path + ".tmp") && int64_t(FileAccess::get_size(path + ".tmp")) == new_size;
			}
			CHECK(is_there);
		}
		request->cancel();
		run_request(path, request, false);
		CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
		CHECK_FALSE(ParquetRequest::is_busy(path));
		CHECK(FileAccess::get_file_as_bytes(path) == old);
		CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	}

	// Two saves of one file run one after the other: the last one stays.
	const Ref<LoadRequest> first = ParquetSerializer::request_serialize_to_file(path, make_many_drops(500), make_writer_options(50));
	const Ref<LoadRequest> second = ParquetSerializer::request_serialize_to_file(path, make_many_drops(30), make_writer_options(50));
	run_request(path, second, false);
	CHECK(first->get_state() == LoadRequest::STATE_FINISHED);
	CHECK(second->get_state() == LoadRequest::STATE_FINISHED);
	reader = ParquetReader::open(path);
	CHECK(reader->get_record_count() == 30);
	reader->close();
	DirAccess::remove_absolute(path);
}

TEST_CASE("[Parquet][Serializer] In the background: a request that fails (REQ-17, REQ-18)") {
	const String path = TestUtils::get_temp_path("parquet_serializer_fail.parquet");
	write_text_file(path, "old");
	const Array nested = { Dictionary{ { "effects", Array{ Dictionary() } } } };
	Ref<LoadRequest> request = ParquetSerializer::request_serialize_to_file(path, nested);
	REQUIRE(request.is_valid());
	MessageQueue::get_singleton()->flush();
	CHECK(request->get_state() == LoadRequest::STATE_FAILED);
	CHECK(request->get_error() == ERR_INVALID_DATA);
	CHECK(request->get_result()->get_error_message().contains("\"effects\" in record 1 is a list of objects."));

	// Found by the worker, in the last group.
	Array records = make_many_drops(20);
	Dictionary last_record = records[19];
	last_record["level"] = "high";
	request = ParquetSerializer::request_serialize_to_file(path, records, make_writer_options(5));
	run_request(path, request, false);
	CHECK(request->get_state() == LoadRequest::STATE_FAILED);
	CHECK(request->get_result()->get_error_line() == 20);
	CHECK(FileAccess::get_file_as_string(path) == "old");
	CHECK_FALSE(FileAccess::exists(path + ".tmp"));
	DirAccess::remove_absolute(path);
}
#endif // THREADS_ENABLED

static Array read_back(const PackedByteArray &p_bytes, const Variant &p_type = Variant(), const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>()) {
	const Ref<DataResult> result = ParquetDeserializer::try_deserialize(p_bytes, p_type, p_options);
	INFO(result->get_error_message());
	REQUIRE(result->is_ok());
	return result->get_value();
}

static String get_deserialize_error(const PackedByteArray &p_bytes, const Variant &p_type, Error p_error, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>()) {
	const Ref<DataResult> result = ParquetDeserializer::try_deserialize(p_bytes, p_type, p_options);
	CHECK(result->get_error() == p_error);
	CHECK(result->get_value() == Variant());
	return result->get_error_message();
}

TEST_CASE("[Parquet][Deserializer] More records than the machine can hold are refused before the first one (REQ-15)") {
	const Dictionary memory = OS::get_singleton()->get_memory_info();
	const int64_t most = MAX(int64_t(memory["physical"]), int64_t(memory["available"]));
	const PackedByteArray bytes = make_page_file({ PageRecipe(0, 0, make_body(make_ints({ 3, 7 }))) }, 2000000000);
	if (most > 0 && most < (int64_t(100) << 30)) { // Else they could fit, or the size of the memory is not known.
		CHECK(get_deserialize_error(bytes, Variant(), ERR_OUT_OF_MEMORY).contains("2000000000 records do not fit into memory"));
	}
	// The footer claims more than the pages hold: also a number that would fit ends with an error.
	CHECK(get_deserialize_error(make_page_file({ PageRecipe(0, 0, make_body(make_ints({ 3, 7 }))) }, 3), Variant(), ERR_FILE_CORRUPT).contains("the pages have 2 records, the group has 3"));
}

TEST_CASE("[Parquet][Deserializer] A list of objects: every kind of value (REQ-6, REQ-9)") {
	const Ref<ParquetTestDrop> sword = make_test_drop("Sword", 2);
	sword->set_tags({ "sharp", "a, b" });
	sword->set_icon({ 1, 2, 255 });
	sword->set_reward(make_reward(5));
	const Ref<ParquetTestDrop> bow = make_test_drop("Bow", 7);
	bow->set_tint(Color(2, 0, 0.5, 1));
	bow->set_place(Vector2(0.25, 3));
	for (const ParquetOptions::CompressionKind compression : COMPRESSIONS) {
		TypedArray<ParquetTestDrop> drops;
		drops.push_back(make_test_drop("Old", 0));
		REQUIRE(ParquetDeserializer::deserialize_into(ParquetSerializer::serialize(Array{ sword, bow }, make_writer_options(1, compression)), drops) == OK);
		REQUIRE(drops.size() == 2);
		const Ref<ParquetTestDrop> first = drops[0];
		CHECK(first->get_item_name() == "Sword");
		CHECK(first->get_rarity() == 2);
		CHECK(first->get_tint() == Color(1, 0, 0, 1));
		CHECK(first->get_place() == Vector2(1.5, -2));
		CHECK(first->get_tags() == PackedStringArray({ "sharp", "a, b" }));
		CHECK(first->get_icon() == PackedByteArray({ 1, 2, 255 }));
		REQUIRE(first->get_reward().is_valid());
		CHECK(first->get_reward()->get_gold() == 5);
		const Ref<ParquetTestDrop> second = drops[1];
		CHECK(second->get_rarity() == 7);
		CHECK(second->get_tint() == Color(2, 0, 0.5, 1));
		CHECK(second->get_place() == Vector2(0.25, 3));
		CHECK(second->get_reward().is_null());
	}
}

TEST_CASE("[Parquet][Deserializer] A TimeSpan and a DateTime of an object round-trip as text (REQ-6)") {
	const TypedArray<DataTimeItem> items = DataTimeItem::create_records();
	const PackedByteArray bytes = ParquetSerializer::serialize(items);
	const Dictionary types = { { "wait", Variant::STRING }, { "at", Variant::STRING } };
	CHECK(get_column_types(bytes) == types);
	TypedArray<DataTimeItem> back;
	CHECK(ParquetDeserializer::deserialize_into(bytes, back) == OK);
	CHECK(DataTimeItem::are_records(back));
	// The columns keep their type also without a record.
	CHECK(get_column_types(ParquetSerializer::serialize(TypedArray<DataTimeItem>())) == types);
}

TEST_CASE("[Parquet][Deserializer] Records: missing values, objects inside and escaped names (REQ-6, REQ-12)") {
	const Array source = { Dictionary{ { "level", 3 }, { "a.b", true } },
		Dictionary{ { "level", 4 }, { "reward", Dictionary{ { "gold", 1 }, { "title", "" } } } },
		Dictionary{ { "reward", Dictionary{ { "title", "" } } } } };
	const PackedByteArray bytes = ParquetSerializer::serialize(source, make_writer_options(1));
	CHECK(read_back(bytes) == source); // Missing stays missing, an empty text stays a text.
	CHECK(read_back(bytes, Variant::ARRAY) == source);
	Array target = { "old" };
	CHECK(ParquetDeserializer::deserialize_into(bytes, target) == OK);
	CHECK(target == source);
	CHECK(read_back(ParquetSerializer::serialize(make_drops())) == make_drops());
	CHECK(read_back(ParquetSerializer::serialize(Array())).is_empty());

	// An object keeps the default of its class; names fit in any case, a column without a variable is skipped.
	register_test_classes();
	const Array records = { Dictionary{ { "itemName", "Axe" }, { "Tint", Variant() }, { "other", 1 } } };
	const Array drops = read_back(ParquetSerializer::serialize(records), TypedArray<ParquetTestDrop>());
	REQUIRE(drops.size() == 1);
	const Ref<ParquetTestDrop> axe = drops[0];
	CHECK(axe->get_item_name() == "Axe");
	CHECK(axe->get_tint() == Color(1, 0, 0, 1));
	CHECK(axe->get_place() == Vector2(1.5, -2));
}

TEST_CASE("[Parquet][Deserializer] The columns of the options (REQ-11)") {
	const PackedByteArray bytes = ParquetSerializer::serialize(Array{ make_test_drop("Sword", 2) });
	const Array records = read_back(bytes, Variant(), make_reader_options({ "rarity" }));
	CHECK(records == Array{ Dictionary{ { "rarity", "epic" } } });
	const Array drops = read_back(bytes, TypedArray<ParquetTestDrop>(), make_reader_options({ "rarity" }));
	const Ref<ParquetTestDrop> drop = drops[0];
	CHECK(drop->get_rarity() == 2);
	CHECK(drop->get_item_name().is_empty());
	CHECK(get_deserialize_error(bytes, Variant(), ERR_DOES_NOT_EXIST, make_reader_options({ "nothing" })).contains("\"nothing\""));
}

TEST_CASE("[Parquet][Deserializer] A Dictionary of records and its key (REQ-6)") {
	const Dictionary source = { { "sword", Dictionary{ { "level", 3 } } }, { "bow", Dictionary{ { "level", 7 } } } };
	const PackedByteArray bytes = ParquetSerializer::serialize(source);
	CHECK(ParquetDeserializer::deserialize(bytes, Variant::DICTIONARY) == Variant(source));
	Dictionary target = { { "old", 1 } };
	CHECK(ParquetDeserializer::deserialize_into(bytes, target) == OK);
	CHECK(target == source);

	const Dictionary numbers = { { 4, make_test_drop("Sword", 1) }, { 9, make_test_drop("Bow", 0) } };
	TypedDictionary<int, ParquetTestDrop> drops;
	REQUIRE(ParquetDeserializer::deserialize_into(ParquetSerializer::serialize(numbers), drops) == OK);
	REQUIRE(drops.has(4));
	CHECK(Ref<ParquetTestDrop>(drops[4])->get_rarity() == 1);
	// A key the records hold themselves.
	const Dictionary by_name = ParquetDeserializer::deserialize(ParquetSerializer::serialize(numbers.values()), Variant::DICTIONARY, make_key_options("item_name"));
	REQUIRE(by_name.has("Bow"));
	CHECK(Dictionary(by_name["Bow"])["item_name"] == Variant("Bow"));

	// A Dictionary of simple values is one record.
	const Dictionary settings = { { "volume", 0.5 }, { "name", "x" } };
	CHECK(ParquetDeserializer::deserialize(ParquetSerializer::serialize(settings), Variant::DICTIONARY) == Variant(settings));

	const PackedByteArray twice = ParquetSerializer::serialize(Array{ Dictionary{ { "key", "a" } }, Dictionary{ { "key", "a" } } });
	CHECK(get_deserialize_error(twice, Variant::DICTIONARY, ERR_DUPLICATE_SYMBOL).contains("again in record 2"));
	const PackedByteArray half = ParquetSerializer::serialize(Array{ Dictionary{ { "key", "a" } }, Dictionary{ { "level", 1 } } });
	CHECK(get_deserialize_error(half, Variant::DICTIONARY, ERR_INVALID_DATA).contains("record 2 has no key"));
	const PackedByteArray no_key = ParquetSerializer::serialize(make_drops());
	CHECK(get_deserialize_error(no_key, Variant::DICTIONARY, ERR_INVALID_DATA).contains("ParquetOptions.key"));
	CHECK(get_deserialize_error(no_key, Variant::DICTIONARY, ERR_INVALID_PARAMETER, make_key_options("id")).contains("\"id\""));
}

TEST_CASE("[Parquet][Deserializer] Simple values and one object (REQ-6, REQ-15)") {
	TypedArray<int> numbers = { 1, 2 };
	CHECK(read_back(ParquetSerializer::serialize(numbers), TypedArray<int>()) == numbers);
	TypedArray<Vector2> places = { Vector2(1, 2), Vector2(0.5, -3) };
	CHECK(read_back(ParquetSerializer::serialize(places), TypedArray<Vector2>()) == places);
	CHECK(get_deserialize_error(ParquetSerializer::serialize(make_drops()), TypedArray<int>(), ERR_INVALID_DATA).contains("\"value\""));

	const Ref<ParquetTestDrop> sword = make_test_drop("Sword", 2);
	const PackedByteArray bytes = ParquetSerializer::serialize(sword);
	const Ref<ParquetTestDrop> built = ParquetDeserializer::deserialize(bytes, "ParquetTestDrop");
	REQUIRE(built.is_valid());
	CHECK(built->get_item_name() == "Sword");
	const Ref<ParquetTestDrop> filled = make_test_drop("Old", 0);
	CHECK(ParquetDeserializer::deserialize_into(bytes, filled) == OK);
	CHECK(filled->get_item_name() == "Sword");
	CHECK(get_deserialize_error(ParquetSerializer::serialize(make_drops()), "ParquetTestDrop", ERR_INVALID_DATA).contains("the file has 3 records"));

	// After an error the object is as before, also the variables in front of the wrong one.
	const PackedByteArray wrong = ParquetSerializer::serialize(Array{ Dictionary{ { "item_name", "New" }, { "place", "no place" } } });
	const Ref<DataResult> result = ParquetDeserializer::try_deserialize_into(wrong, filled);
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_variable() == "place");
	CHECK(result->get_error_line() == 1);
	CHECK(filled->get_item_name() == "Sword");
}

TEST_CASE("[Parquet][Deserializer] A DataTable: columns, types and absent cells (REQ-6, REQ-12, REQ-15)") {
	Ref<DataTable> source;
	source.instantiate();
	source->add_column("pos.x", Variant::FLOAT);
	source->add_column("level", Variant::INT);
	source->add_column("tint", Variant::COLOR);
	source->add_row(Dictionary{ { "pos.x", 1.0 }, { "tint", Color(0, 1, 0) } });
	source->add_row(Dictionary{ { "level", 4 } });
	const PackedByteArray bytes = ParquetSerializer::serialize(source);
	const Ref<DataTable> built = ParquetDeserializer::deserialize(bytes, "DataTable");
	REQUIRE(built.is_valid());
	CHECK(built->get_column_types() == Dictionary{ { "pos.x", Variant::FLOAT }, { "level", Variant::INT }, { "tint", Variant::STRING } });
	REQUIRE(built->get_row_count() == 2);
	CHECK_FALSE(built->has_cell(0, 1));
	CHECK(built->get_cell(1, 1) == Variant(4));

	// A column of the target keeps its type. The layout it shares with others does not change.
	Ref<DataTable> target;
	target.instantiate();
	target->add_column("tint", Variant::COLOR);
	target->add_column("old", Variant::INT);
	target->add_row(Dictionary{ { "old", 1 } });
	const Ref<DataLayout> layout = target->get_layout();
	CHECK(ParquetDeserializer::deserialize_into(bytes, target) == OK);
	CHECK(target->get_column_types() == source->get_column_types());
	CHECK(target->get_rows() == source->get_rows());
	CHECK(layout->get_columns().size() == 2);

	const PackedByteArray wrong = ParquetSerializer::serialize(Array{ Dictionary{ { "level", 1 } }, Dictionary{ { "tint", "no color" } } });
	const Ref<DataResult> result = ParquetDeserializer::try_deserialize_into(wrong, target);
	CHECK(result->get_error() == ERR_INVALID_DATA);
	CHECK(result->get_error_variable() == "tint");
	CHECK(result->get_error_line() == 2);
	CHECK(target->get_rows() == source->get_rows());
}

TEST_CASE("[Parquet][Deserializer] The error table: the target stays as it was (REQ-15, REQ-16)") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("parquet_deserializer.parquet");
	DirAccess::remove_absolute(path);
	const Ref<ParquetTestDrop> old_drop = make_test_drop("Old", 0);
	TypedArray<ParquetTestDrop> drops;
	drops.push_back(old_drop);
	const auto check_same = [&]() {
		CHECK(drops.size() == 1);
		CHECK(Ref<ParquetTestDrop>(drops[0]) == old_drop);
	};
	ErrorTexts errors;
	CHECK(ParquetDeserializer::deserialize_from_file_into(path, drops) == ERR_FILE_NOT_FOUND);
	CHECK(errors.texts.size() == 1);
	CHECK(ParquetDeserializer::deserialize_from_file(path) == Variant());
	CHECK(errors.texts.size() == 2);
	check_same();
	errors.texts.clear();

	write_text_file(path, "This is a text and no Parquet file.");
	CHECK(ParquetDeserializer::try_deserialize_from_file_into(path, drops)->get_error() == ERR_FILE_UNRECOGNIZED);
	const PackedByteArray good = ParquetSerializer::serialize(make_drops());
	CHECK_FALSE(ParquetDeserializer::try_deserialize_into(good.slice(0, good.size() - 9), drops)->is_ok()); // Cut.
	PackedByteArray broken = good;
	for (int i = 4; i < 12; i++) {
		broken.write[i] = 0xff;
	}
	CHECK(ParquetDeserializer::try_deserialize_into(broken, drops)->get_error() == ERR_FILE_CORRUPT);
	check_same();

	// A column that cannot be read; the others can.
	const PackedByteArray unreadable = make_unreadable_file({ "tags", true, 1, 0, 0, "" });
	const Ref<DataResult> result = ParquetDeserializer::try_deserialize(unreadable);
	CHECK(result->get_error() == ERR_UNAVAILABLE);
	CHECK(result->get_error_variable() == "tags");
	CHECK(result->get_error_message().contains("ParquetOptions.columns"));
	CHECK(read_back(unreadable, Variant(), make_reader_options({ "level" })) == Array{ Dictionary{ { "level", 3 } }, Dictionary{ { "level", 7 } } });

	// A value that does not fit names record and column.
	const Array records = { Dictionary{ { "place", "1.0 2.0" } }, Dictionary{ { "place", "far" } } };
	CHECK(ParquetSerializer::serialize_to_file(path, records) == OK);
	const Ref<DataResult> misfit = ParquetDeserializer::try_deserialize_from_file_into(path, drops);
	CHECK(misfit->get_error() == ERR_INVALID_DATA);
	CHECK(misfit->get_error_message().begins_with(vformat("Reading \"%s\": \"place\" in record 2: ", path)));
	CHECK(misfit->get_error_variable() == "place");
	CHECK(misfit->get_error_line() == 2);
	check_same();

	// Types and targets that do not work.
	CHECK(ParquetDeserializer::try_deserialize_into(good, Variant())->get_error() == ERR_INVALID_PARAMETER);
	CHECK(ParquetDeserializer::try_deserialize_into(good, 5)->get_error() == ERR_INVALID_PARAMETER);
	CHECK(ParquetDeserializer::try_deserialize(good, Variant::INT)->get_error() == ERR_INVALID_PARAMETER);
	Array fixed = { 1 };
	fixed.make_read_only();
	CHECK(ParquetDeserializer::try_deserialize_into(good, fixed)->get_error() == ERR_INVALID_PARAMETER);
	CHECK(errors.texts.is_empty());
	DirAccess::remove_absolute(path);
}

#ifdef THREADS_ENABLED
TEST_CASE("[Parquet][Deserializer] In the background: progress, cancel and errors (REQ-14, REQ-15)") {
	register_test_classes();
	const String path = TestUtils::get_temp_path("parquet_deserializer_request.parquet");
	REQUIRE(ParquetSerializer::serialize_to_file(path, make_many_drops(20000)) == OK);
	for (const bool on_worker : { false, true }) {
		const Ref<ParquetOptions> options = make_reader_options({ "item_name" });
		options->set_build_on_worker(on_worker);
		TypedArray<ParquetTestDrop> drops;
		drops.push_back(make_test_drop("Old", 0));
		const Ref<LoadRequest> request = ParquetDeserializer::request_deserialize_from_file_into(path, drops, options);
		REQUIRE(request.is_valid());
		CHECK(request->is_running());
		CHECK(drops.size() == 1); // Filled in the last step.
		options->set_columns({ "nothing" }); // Too late: the options are copied.
		run_request(path, request, false);
		CHECK(request->get_state() == LoadRequest::STATE_FINISHED);
		CHECK(request->get_total_count() == 3);
		CHECK(request->get_ratio() == 1.0f);
		REQUIRE(drops.size() == 20000);
		CHECK(Ref<ParquetTestDrop>(drops[19999])->get_item_name() == "Sword 19999");
	}

	Array target = { "old" };
	Ref<LoadRequest> request = ParquetDeserializer::request_deserialize_from_file_into(path, target);
	request->cancel();
	run_request(path, request, false);
	CHECK(request->get_state() == LoadRequest::STATE_CANCELED);
	CHECK_FALSE(ParquetRequest::is_busy(path));
	CHECK(target == Array{ "old" });

	// A save and a load of the same file run one after the other.
	const Ref<LoadRequest> save = ParquetSerializer::request_serialize_to_file(path, make_drops());
	request = ParquetDeserializer::request_deserialize_from_file_into(path, target);
	run_request(path, request, false);
	CHECK(save->get_state() == LoadRequest::STATE_FINISHED);
	CHECK(target == make_drops());

	DirAccess::remove_absolute(path);
	request = ParquetDeserializer::request_deserialize_from_file_into(path, target);
	run_request(path, request, false);
	CHECK(request->get_state() == LoadRequest::STATE_FAILED);
	CHECK(request->get_error() == ERR_FILE_NOT_FOUND);
	CHECK(request->get_result()->get_error_message().contains("does not exist"));
	CHECK(target == make_drops());
	request = ParquetDeserializer::request_deserialize_from_file_into(path, Variant());
	MessageQueue::get_singleton()->flush();
	CHECK(request->get_error() == ERR_INVALID_PARAMETER);
}
#endif // THREADS_ENABLED

} // namespace TestParquet
