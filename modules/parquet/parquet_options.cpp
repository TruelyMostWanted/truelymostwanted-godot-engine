/**************************************************************************/
/*  parquet_options.cpp                                                   */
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

#include "parquet_options.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"

Mutex ParquetOptions::default_mutex;
Ref<ParquetOptions> ParquetOptions::default_options;

void ParquetOptions::register_default_watch() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && !settings->is_connected("settings_changed", callable_mp_static(&ParquetOptions::_settings_changed))) {
		settings->connect("settings_changed", callable_mp_static(&ParquetOptions::_settings_changed));
	}
}

void ParquetOptions::unregister_default_watch() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings != nullptr && settings->is_connected("settings_changed", callable_mp_static(&ParquetOptions::_settings_changed))) {
		settings->disconnect("settings_changed", callable_mp_static(&ParquetOptions::_settings_changed));
	}
	MutexLock lock(default_mutex);
	default_options.unref();
}

void ParquetOptions::_settings_changed() {
	MutexLock lock(default_mutex);
	default_options.unref();
}

Ref<ParquetOptions> ParquetOptions::create_from_project_settings() {
	Ref<ParquetOptions> options;
	options.instantiate();
	options->mapping = DataMapperOptions::create_from_project_settings();
	return options;
}

Ref<ParquetOptions> ParquetOptions::get_default() {
	MutexLock lock(default_mutex);
	if (default_options.is_null()) {
		default_options = create_from_project_settings();
	}
	return default_options;
}

Ref<ParquetOptions> ParquetOptions::resolve(const Ref<ParquetOptions> &p_options) {
	return p_options.is_valid() ? p_options : get_default();
}

void ParquetOptions::set_key(const String &p_key) {
	key = p_key;
	emit_changed();
}

String ParquetOptions::get_key() const {
	return key;
}

void ParquetOptions::set_columns(const Vector<String> &p_columns) {
	columns = p_columns;
	emit_changed();
}

Vector<String> ParquetOptions::get_columns() const {
	return columns;
}

void ParquetOptions::set_compression(CompressionKind p_compression) {
	// Checked before it is stored in a byte: 257 would become 1.
	ERR_FAIL_COND_MSG(int(p_compression) < COMPRESSION_NONE || int(p_compression) > COMPRESSION_GZIP, vformat("ParquetOptions.compression: %d is no compression.", int(p_compression)));
	compression = p_compression;
	emit_changed();
}

ParquetOptions::CompressionKind ParquetOptions::get_compression() const {
	return CompressionKind(compression);
}

void ParquetOptions::set_records_per_group(int p_count) {
	ERR_FAIL_COND_MSG(p_count < 1 || p_count > MAX_RECORDS_PER_GROUP, vformat("ParquetOptions.records_per_group: %d is not 1 to %d.", p_count, MAX_RECORDS_PER_GROUP));
	records_per_group = p_count;
	emit_changed();
}

int ParquetOptions::get_records_per_group() const {
	return records_per_group;
}

void ParquetOptions::set_layout(const Ref<DataLayout> &p_layout) {
	layout = p_layout;
	emit_changed();
}

Ref<DataLayout> ParquetOptions::get_layout() const {
	return layout;
}

void ParquetOptions::set_build_on_worker(bool p_enable) {
	build_on_worker = p_enable;
	emit_changed();
}

bool ParquetOptions::is_build_on_worker() const {
	return build_on_worker;
}

void ParquetOptions::set_mapping(const Ref<DataMapperOptions> &p_mapping) {
	if (p_mapping.is_valid()) {
		mapping = p_mapping;
	} else {
		mapping.instantiate();
	}
	emit_changed();
}

Ref<DataMapperOptions> ParquetOptions::get_mapping() const {
	return mapping;
}

Ref<ParquetOptions> ParquetOptions::duplicate_for_request() const {
	return duplicate_deep(RESOURCE_DEEP_DUPLICATE_ALL);
}

void ParquetOptions::_bind_methods() {
	ClassDB::bind_static_method("ParquetOptions", D_METHOD("create_from_project_settings"), &ParquetOptions::create_from_project_settings);

	ClassDB::bind_method(D_METHOD("set_key", "key"), &ParquetOptions::set_key);
	ClassDB::bind_method(D_METHOD("get_key"), &ParquetOptions::get_key);
	ClassDB::bind_method(D_METHOD("set_columns", "columns"), &ParquetOptions::set_columns);
	ClassDB::bind_method(D_METHOD("get_columns"), &ParquetOptions::get_columns);
	ClassDB::bind_method(D_METHOD("set_compression", "compression"), &ParquetOptions::set_compression);
	ClassDB::bind_method(D_METHOD("get_compression"), &ParquetOptions::get_compression);
	ClassDB::bind_method(D_METHOD("set_records_per_group", "records_per_group"), &ParquetOptions::set_records_per_group);
	ClassDB::bind_method(D_METHOD("get_records_per_group"), &ParquetOptions::get_records_per_group);
	ClassDB::bind_method(D_METHOD("set_layout", "layout"), &ParquetOptions::set_layout);
	ClassDB::bind_method(D_METHOD("get_layout"), &ParquetOptions::get_layout);
	ClassDB::bind_method(D_METHOD("set_build_on_worker", "build_on_worker"), &ParquetOptions::set_build_on_worker);
	ClassDB::bind_method(D_METHOD("is_build_on_worker"), &ParquetOptions::is_build_on_worker);
	ClassDB::bind_method(D_METHOD("set_mapping", "mapping"), &ParquetOptions::set_mapping);
	ClassDB::bind_method(D_METHOD("get_mapping"), &ParquetOptions::get_mapping);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "key"), "set_key", "get_key");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "columns"), "set_columns", "get_columns");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "compression", PROPERTY_HINT_ENUM, "None,Zstd,Gzip"), "set_compression", "get_compression");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "records_per_group", PROPERTY_HINT_RANGE, "1,1048576,1"), "set_records_per_group", "get_records_per_group");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "layout", PROPERTY_HINT_RESOURCE_TYPE, "DataLayout"), "set_layout", "get_layout");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "build_on_worker"), "set_build_on_worker", "is_build_on_worker");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mapping", PROPERTY_HINT_RESOURCE_TYPE, "DataMapperOptions", PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT), "set_mapping", "get_mapping");
	// Documented as null: an instantiated object default is not allowed (ClassDB warns); the getter never returns null.
	ClassDB::set_property_default_value(get_class_static(), "mapping", Variant());

	BIND_ENUM_CONSTANT(COMPRESSION_NONE);
	BIND_ENUM_CONSTANT(COMPRESSION_ZSTD);
	BIND_ENUM_CONSTANT(COMPRESSION_GZIP);
}

ParquetOptions::ParquetOptions() {
	mapping.instantiate();
}
