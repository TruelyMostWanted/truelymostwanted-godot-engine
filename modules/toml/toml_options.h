/**************************************************************************/
/*  toml_options.h                                                        */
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
#include "core/io/data_mapper.h"
#include "core/io/data_mapper_options.h"
#include "core/io/resource.h"
#include "core/os/mutex.h"

// How a TOML file is written and read (#855, #856): the list name, the blank line between tables, the layout that types plain
// text and the mapping of objects to values. `new()` has the engine defaults; `create_from_project_settings()` and calls
// without options use the Project Settings `data_files/toml/...` and `data_files/mapping/...`.
class TOMLOptions : public Resource {
	GDCLASS(TOMLOptions, Resource);

	static Mutex default_mutex;
	static Ref<TOMLOptions> default_options;

	String entry_name;
	bool blank_line = true;
	Ref<DataLayout> layout;
	bool build_on_worker = false;
	Ref<DataMapperOptions> mapping;

	static void _settings_changed();

protected:
	static void _bind_methods();

public:
	static constexpr const char *SETTING_BLANK_LINE = "data_files/toml/blank_line";

	static void register_settings();
	static void register_default_watch();
	static void unregister_default_watch();

	static Ref<TOMLOptions> create_from_project_settings();
	// The options of a call that names none: one cached object, rebuilt when the Project Settings change. Read only.
	static Ref<TOMLOptions> get_default();
	// `p_options` or the cached default.
	static Ref<TOMLOptions> resolve(const Ref<TOMLOptions> &p_options);

	// The property is `name`; the methods avoid `set_name`/`get_name`, which Resource binds for `resource_name`.
	void set_entry_name(const String &p_name);
	String get_entry_name() const;
	void set_blank_line(bool p_blank_line);
	bool is_blank_line() const;
	void set_layout(const Ref<DataLayout> &p_layout);
	Ref<DataLayout> get_layout() const;
	void set_build_on_worker(bool p_enabled);
	bool is_build_on_worker() const;
	void set_mapping(const Ref<DataMapperOptions> &p_mapping);
	Ref<DataMapperOptions> get_mapping() const;

	// The mapper settings of `mapping` for the C++ calls of the mapper.
	DataMapper::Settings get_mapper_settings() const;

	TOMLOptions();
};
