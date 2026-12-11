/**************************************************************************/
/*  xml_options.h                                                         */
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

// How an XML file is written and read: the indent, the name of the top element and of the entries, the layout that types plain
// text and the mapping of objects to values (#849, #850). `new()` has the engine defaults; `create_from_project_settings()`
// fills an object with `data_files/xml/...` and `data_files/mapping/...`.
class XMLOptions : public Resource {
	GDCLASS(XMLOptions, Resource);

public:
	static constexpr const char *SETTING_INDENT = "data_files/xml/indent";

private:
	String indent = "\t";
	String name;
	String record_name = "record";
	Ref<DataLayout> layout;
	bool build_on_worker = false;
	Ref<DataMapperOptions> mapping;

	// The options of a call without options: one per module, rebuilt when the Project Settings change.
	static inline Mutex default_mutex;
	static inline Ref<XMLOptions> default_options;
	static inline bool default_valid = false;
	static void _settings_changed();

protected:
	static void _bind_methods();

public:
	static void register_settings();
	static void unregister_settings();
	static Ref<XMLOptions> create_from_project_settings();
	// The cached options of the Project Settings.
	static Ref<XMLOptions> get_default();
	// `p_options` when set, else the cached default.
	static Ref<XMLOptions> resolve(const Ref<XMLOptions> &p_options);
	// A request keeps its own copy: the caller may change its options while the request runs.
	static Ref<XMLOptions> copy_for_request(const Ref<XMLOptions> &p_options);

	void set_indent(const String &p_indent);
	String get_indent() const { return indent; }
	// The property is `name`; the methods avoid `set_name`/`get_name`, which Resource binds for `resource_name`.
	void set_entry_name(const String &p_name);
	String get_entry_name() const { return name; }
	void set_record_name(const String &p_name);
	String get_record_name() const { return record_name; }
	void set_layout(const Ref<DataLayout> &p_layout);
	Ref<DataLayout> get_layout() const { return layout; }
	void set_build_on_worker(bool p_enabled);
	bool is_build_on_worker() const { return build_on_worker; }
	void set_mapping(const Ref<DataMapperOptions> &p_mapping);
	Ref<DataMapperOptions> get_mapping() const { return mapping; }

	XMLOptions();
};
