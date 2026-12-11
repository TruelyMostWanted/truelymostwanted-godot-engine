/**************************************************************************/
/*  csv_options.h                                                         */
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
#include "core/variant/binder_common.h"

// How the CSV classes read and write (#843): the key column, the separator, the header line and the line ending, plus the
// parts every format holds (layout, build_on_worker, mapping). `new()` has the engine defaults; the Project Settings
// `data_files/csv/...` apply to calls without options and to create_from_project_settings().
class CSVOptions : public Resource {
	GDCLASS(CSVOptions, Resource);

public:
	enum LineEndingStyle {
		LINE_ENDING_LF,
		LINE_ENDING_CRLF,
	};

	static constexpr const char *SETTING_SEPARATOR = "data_files/csv/separator";
	static constexpr const char *SETTING_HEADER = "data_files/csv/header";
	static constexpr const char *SETTING_LINE_ENDING = "data_files/csv/line_ending";

private:
	String key;
	String separator;
	bool header = true;
	LineEndingStyle line_ending = LINE_ENDING_LF;
	Ref<DataLayout> layout;
	bool build_on_worker = false;
	Ref<DataMapperOptions> mapping;

	static void _settings_changed();

protected:
	static void _bind_methods();

public:
	static void register_settings();
	static Ref<CSVOptions> create_from_project_settings();
	// The options of a call without options: one cached object, rebuilt when the Project Settings change. Never modify it.
	static Ref<CSVOptions> get_default();
	static void clear_default();

	void set_key(const String &p_key);
	String get_key() const;
	// One character, not `"`, CR or LF; empty = detect on reading, `,` on writing. Anything else is refused.
	void set_separator(const String &p_separator);
	String get_separator() const;
	void set_header(bool p_header);
	bool has_header() const;
	void set_line_ending(LineEndingStyle p_line_ending);
	LineEndingStyle get_line_ending() const;
	void set_layout(const Ref<DataLayout> &p_layout);
	Ref<DataLayout> get_layout() const;
	void set_build_on_worker(bool p_enable);
	bool is_build_on_worker() const;
	void set_mapping(const Ref<DataMapperOptions> &p_mapping);
	Ref<DataMapperOptions> get_mapping() const;

	// A copy for a request that runs on another thread.
	Ref<CSVOptions> duplicate_for_request() const;

	CSVOptions();
};

VARIANT_ENUM_CAST(CSVOptions::LineEndingStyle);
