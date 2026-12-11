/**************************************************************************/
/*  sqlite_options.h                                                      */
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

#include "core/io/data_mapper.h"
#include "core/io/data_mapper_options.h"
#include "core/io/resource.h"
#include "core/os/mutex.h"

// How typed values are written to and read from a table of an SQLiteDatabase (#861, #862): the key variable, where a request
// builds the objects and the mapping of objects to values. No `name` (the table is the argument of the call) and no own Project
// Setting: `create_from_project_settings()` and calls without options take `mapping` from `data_files/mapping/...`.
class SQLiteOptions : public Resource {
	GDCLASS(SQLiteOptions, Resource);

	static Mutex default_mutex;
	static Ref<SQLiteOptions> default_options;

	String key;
	bool build_on_worker = false;
	Ref<DataMapperOptions> mapping;

	static void _settings_changed();

protected:
	static void _bind_methods();

public:
	static void register_default_watch();
	static void unregister_default_watch();

	static Ref<SQLiteOptions> create_from_project_settings();
	// The options of a call that names none: one cached object, rebuilt when the Project Settings change. Read only.
	static Ref<SQLiteOptions> get_default();
	// `p_options` or the cached default.
	static Ref<SQLiteOptions> resolve(const Ref<SQLiteOptions> &p_options);

	void set_key(const String &p_key);
	String get_key() const;
	void set_build_on_worker(bool p_enabled);
	bool is_build_on_worker() const;
	void set_mapping(const Ref<DataMapperOptions> &p_mapping);
	Ref<DataMapperOptions> get_mapping() const;

	// The mapper settings of `mapping` for the C++ calls of the mapper; `text` is set (a table holds no lists).
	DataMapper::Settings get_mapper_settings() const;

	SQLiteOptions();
};
