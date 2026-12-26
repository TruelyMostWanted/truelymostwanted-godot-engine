/**************************************************************************/
/*  parquet_editor_format.cpp                                             */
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

#include "parquet_editor_format.h"

#include "../parquet_deserializer.h"
#include "../parquet_options.h"
#include "../parquet_serializer.h"

PackedStringArray ParquetEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	endings.push_back("parquet");
	return endings;
}

static Ref<ParquetOptions> _options_of(const Ref<Resource> &p_options) {
	const Ref<ParquetOptions> options = p_options;
	return options.is_valid() ? options : ParquetOptions::create_from_project_settings();
}

Ref<DataResult> ParquetEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return ParquetSerializer::try_serialize_to_file(p_path, p_values, _options_of(p_options));
}

Ref<DataResult> ParquetEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return ParquetDeserializer::try_deserialize_from_file(p_path, Variant(), _options_of(p_options));
}

Variant ParquetEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	const Ref<DataResult> result = read_file(p_path, p_options, p_layout);
	return result.is_valid() && result->is_ok() ? result->get_value() : Variant();
}

Ref<Resource> ParquetEditorFormat::create_options() const {
	return ParquetOptions::create_from_project_settings();
}
