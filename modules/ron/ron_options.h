/**************************************************************************/
/*  ron_options.h                                                         */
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

#include "ron_marks.h"

#include "core/io/data_layout.h"
#include "core/io/data_mapper_options.h"
#include "core/io/resource.h"
#include "core/os/mutex.h"

// How RON is read and written (#3192): the extensions at the top, the form of vectors, the spelling of enums, the layout, the
// mapping. `new()` has the engine defaults; `create_from_project_settings()` fills an object with `data_files/ron/*` and
// `data_files/mapping/*`.
class RONOptions : public Resource {
	GDCLASS(RONOptions, Resource);

public:
	enum Extension {
		EXTENSION_UNWRAP_NEWTYPES = RONMarks::UNWRAP_NEWTYPES,
		EXTENSION_IMPLICIT_SOME = RONMarks::IMPLICIT_SOME,
		EXTENSION_UNWRAP_VARIANT_NEWTYPES = RONMarks::UNWRAP_VARIANT_NEWTYPES,
		EXTENSION_EXPLICIT_STRUCT_NAMES = RONMarks::EXPLICIT_STRUCT_NAMES,
	};

	enum VectorStyle {
		VECTOR_FORM_TUPLE,
		VECTOR_FORM_FIELDS,
	};

	static constexpr const char *SETTING_EXTENSIONS = "data_files/ron/extensions";
	static constexpr const char *SETTING_VECTOR_FORM = "data_files/ron/vector_form";
	static constexpr const char *SETTING_ENUM_CASE = "data_files/ron/enum_case";

private:
	static constexpr int64_t ALL_EXTENSIONS = EXTENSION_UNWRAP_NEWTYPES | EXTENSION_IMPLICIT_SOME | EXTENSION_UNWRAP_VARIANT_NEWTYPES | EXTENSION_EXPLICIT_STRUCT_NAMES;

	BitField<Extension> extensions = 0;
	VectorStyle vector_form = VECTOR_FORM_TUPLE;
	DataMapperOptions::NameStyle enum_case = DataMapperOptions::NAME_CASE_PASCAL;
	Ref<DataLayout> layout;
	Ref<DataMapperOptions> mapping;
	bool build_on_worker = false;

	// The options of a call without options, rebuilt when the Project Settings change.
	static inline Mutex default_mutex;
	static inline Ref<RONOptions> default_options;
	static void _settings_changed();

protected:
	static void _bind_methods();

public:
	static void register_settings();
	static void unregister_settings();
	static Ref<RONOptions> create_from_project_settings();
	// The cached options of the Project Settings.
	static Ref<RONOptions> get_default();
	// `p_options` when set, else the cached default.
	static Ref<RONOptions> resolve(const Ref<RONOptions> &p_options);
	// A request keeps its own copy: the caller may change its options while the request runs.
	static Ref<RONOptions> copy_for_request(const Ref<RONOptions> &p_options);

	void set_extensions(BitField<Extension> p_extensions);
	BitField<Extension> get_extensions() const { return extensions; }
	void set_vector_form(VectorStyle p_form);
	VectorStyle get_vector_form() const { return vector_form; }
	void set_enum_case(DataMapperOptions::NameStyle p_case);
	DataMapperOptions::NameStyle get_enum_case() const { return enum_case; }
	void set_layout(const Ref<DataLayout> &p_layout);
	Ref<DataLayout> get_layout() const { return layout; }
	void set_mapping(const Ref<DataMapperOptions> &p_mapping);
	Ref<DataMapperOptions> get_mapping() const { return mapping; }
	void set_build_on_worker(bool p_enabled);
	bool is_build_on_worker() const { return build_on_worker; }

	RONOptions();
};

VARIANT_BITFIELD_CAST(RONOptions::Extension);
VARIANT_ENUM_CAST(RONOptions::VectorStyle);
