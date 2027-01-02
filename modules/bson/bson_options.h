/**************************************************************************/
/*  bson_options.h                                                        */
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

#include "core/io/data_mapper_options.h"
#include "core/io/resource.h"
#include "core/os/mutex.h"

// How a BSON file is written and read (#3267). No Project Setting of its own: `create_from_project_settings()` and calls without
// options take `mapping` from `data_files/mapping/...`.
class BSONOptions : public Resource {
	GDCLASS(BSONOptions, Resource);

	static inline Mutex default_mutex;
	static inline Ref<BSONOptions> default_options;

	Ref<DataMapperOptions> mapping;
	bool build_on_worker = false;

	static void _settings_changed();

protected:
	static void _bind_methods();

public:
	static void register_default_watch();
	static void unregister_default_watch();

	static Ref<BSONOptions> create_from_project_settings();
	// `p_options`, or for a call that names none one cached object, rebuilt when the Project Settings change. Read only.
	static Ref<BSONOptions> resolve(const Ref<BSONOptions> &p_options);
	// A request keeps its own copy: the caller may change its options while the request runs.
	static Ref<BSONOptions> copy_for_request(const Ref<BSONOptions> &p_options);

	void set_mapping(const Ref<DataMapperOptions> &p_mapping);
	Ref<DataMapperOptions> get_mapping() const { return mapping; }
	void set_build_on_worker(bool p_enabled);
	bool is_build_on_worker() const { return build_on_worker; }

	BSONOptions();
};
