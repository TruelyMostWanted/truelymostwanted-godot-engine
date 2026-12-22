/**************************************************************************/
/*  parquet_options.h                                                     */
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

#include "core/io/data_layout.h"
#include "core/io/data_mapper_options.h"
#include "core/io/resource.h"
#include "core/os/mutex.h"
#include "core/variant/binder_common.h"

// How a Parquet file is written and read (#2218). No own Project Setting: `create_from_project_settings()` and calls without
// options take `mapping` from `data_files/mapping/...`.
class ParquetOptions : public Resource {
	GDCLASS(ParquetOptions, Resource);

public:
	// Not the numbers of `FileAccess::CompressionMode`: never cast between the two.
	enum CompressionKind {
		COMPRESSION_NONE,
		COMPRESSION_ZSTD,
		COMPRESSION_GZIP,
	};

private:
	static constexpr int MAX_RECORDS_PER_GROUP = 1048576;

	static Mutex default_mutex;
	static Ref<ParquetOptions> default_options;

	String key;
	Vector<String> columns;
	Ref<DataLayout> layout;
	Ref<DataMapperOptions> mapping;
	int32_t records_per_group = 65536;
	uint8_t compression = COMPRESSION_ZSTD;
	bool build_on_worker = false;

	static void _settings_changed();

protected:
	static void _bind_methods();

public:
	static void register_default_watch();
	static void unregister_default_watch();

	static Ref<ParquetOptions> create_from_project_settings();
	// The options of a call that names none: one cached object, rebuilt when the Project Settings change. Read only.
	static Ref<ParquetOptions> get_default();
	// `p_options` or the cached default.
	static Ref<ParquetOptions> resolve(const Ref<ParquetOptions> &p_options);

	void set_key(const String &p_key);
	String get_key() const;
	void set_columns(const Vector<String> &p_columns);
	Vector<String> get_columns() const;
	void set_compression(CompressionKind p_compression);
	CompressionKind get_compression() const;
	void set_records_per_group(int p_count);
	int get_records_per_group() const;
	void set_layout(const Ref<DataLayout> &p_layout);
	Ref<DataLayout> get_layout() const;
	void set_build_on_worker(bool p_enable);
	bool is_build_on_worker() const;
	void set_mapping(const Ref<DataMapperOptions> &p_mapping);
	Ref<DataMapperOptions> get_mapping() const;

	// A copy for a request that runs on another thread.
	Ref<ParquetOptions> duplicate_for_request() const;

	ParquetOptions();
};

VARIANT_ENUM_CAST(ParquetOptions::CompressionKind);
