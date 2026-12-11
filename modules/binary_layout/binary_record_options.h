/**************************************************************************/
/*  binary_record_options.h                                               */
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

// How the binary layout classes read and write (#859, model #858): the key and the parts every format holds
// (build_on_worker, mapping). The layout is an argument of every call, not an option. `new()` has the engine defaults; there
// is no Project Setting group of its own, only `data_files/mapping/...` for create_from_project_settings().
class BinaryRecordOptions : public Resource {
	GDCLASS(BinaryRecordOptions, Resource);

	String key;
	bool build_on_worker = false;
	Ref<DataMapperOptions> mapping;

	static void _settings_changed();

protected:
	static void _bind_methods();

public:
	static Ref<BinaryRecordOptions> create_from_project_settings();
	// The options of a call without options: one cached object, rebuilt when the Project Settings change. Never modify it.
	static Ref<BinaryRecordOptions> get_default();
	static void clear_default();

	void set_key(const String &p_key);
	String get_key() const;
	void set_build_on_worker(bool p_enable);
	bool is_build_on_worker() const;
	void set_mapping(const Ref<DataMapperOptions> &p_mapping);
	Ref<DataMapperOptions> get_mapping() const;

	// A copy for a request that runs on another thread.
	Ref<BinaryRecordOptions> duplicate_for_request() const;

	BinaryRecordOptions();
};
