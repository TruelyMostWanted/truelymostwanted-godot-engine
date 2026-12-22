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

#include "../parquet_options.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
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
	CHECK(ClassDB::class_get_default_property_value(class_name, "layout").get_type() == Variant::NIL);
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

} // namespace TestParquet
