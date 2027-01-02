/**************************************************************************/
/*  toon_options.h                                                        */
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

// How a TOON text is written and read: the separator, the indentation, the entry name, the number of rows, the layout, the
// mapping (#3191). `new()` has the engine defaults; `create_from_project_settings()` fills an object with `data_files/toon/*`
// and `data_files/mapping/*`.
class TOONOptions : public Resource {
	GDCLASS(TOONOptions, Resource);

public:
	enum SeparatorStyle {
		SEPARATOR_COMMA,
		SEPARATOR_TAB,
		SEPARATOR_PIPE,
	};

	static constexpr const char *SETTING_SEPARATOR = "data_files/toon/separator";
	static constexpr const char *SETTING_INDENT_WIDTH = "data_files/toon/indent_width";
	static constexpr const char *SETTING_CHECK_COUNTS = "data_files/toon/check_counts";
	static constexpr int MIN_INDENT_WIDTH = 1;
	static constexpr int MAX_INDENT_WIDTH = 8;

private:
	String name;
	SeparatorStyle separator = SEPARATOR_COMMA;
	int indent_width = 2;
	bool check_counts = true;
	Ref<DataLayout> layout;
	bool build_on_worker = false;
	Ref<DataMapperOptions> mapping;

	// The options of a call without options: one per module, rebuilt when the Project Settings change.
	static inline Mutex default_mutex;
	static inline Ref<TOONOptions> default_options;
	static inline bool default_valid = false;
	static void _settings_changed();

protected:
	static void _bind_methods();

public:
	static void register_settings();
	static void unregister_settings();
	static Ref<TOONOptions> create_from_project_settings();
	// The cached options of the Project Settings.
	static Ref<TOONOptions> get_default();
	// `p_options` when set, else the cached default.
	static Ref<TOONOptions> resolve(const Ref<TOONOptions> &p_options);
	// A request keeps its own copy: the caller may change its options while the request runs.
	static Ref<TOONOptions> copy_for_request(const Ref<TOONOptions> &p_options);

	// The property is `name`; the methods avoid `set_name`/`get_name`, which Resource binds for `resource_name`.
	void set_entry_name(const String &p_name);
	String get_entry_name() const { return name; }
	void set_separator(SeparatorStyle p_separator);
	SeparatorStyle get_separator() const { return separator; }
	// The separator as it stands in the text.
	char32_t get_separator_char() const;
	void set_indent_width(int p_width);
	int get_indent_width() const { return indent_width; }
	void set_check_counts(bool p_enabled);
	bool is_checking_counts() const { return check_counts; }
	void set_layout(const Ref<DataLayout> &p_layout);
	Ref<DataLayout> get_layout() const { return layout; }
	void set_build_on_worker(bool p_enabled);
	bool is_build_on_worker() const { return build_on_worker; }
	void set_mapping(const Ref<DataMapperOptions> &p_mapping);
	Ref<DataMapperOptions> get_mapping() const { return mapping; }

	TOONOptions();
};

VARIANT_ENUM_CAST(TOONOptions::SeparatorStyle);
