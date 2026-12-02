/**************************************************************************/
/*  resource_text_serializer_internal.h                                   */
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

#include "core/io/resource.h"
#include "core/object/script_language.h"

// Helpers of resource_text_serializer.cpp that the CSV parser (csv_format.cpp) needs. Not API.
namespace ResourceTextSerializerInternal {

bool is_packed_type(Variant::Type p_type);
// Values of the base class Resource that are only written when they are set.
bool is_skipped_default(const String &p_name, const Variant &p_value);
Ref<Resource> instantiate_script(const Ref<Script> &p_script, String &r_error);
// An instance of the same type, for comparing with defaults.
Ref<Resource> instantiate_like(const Ref<Resource> &p_resource, String &r_error);
// Element type of an Array property: from the typed array value, and enum names from the hint.
PropertyInfo get_element_info(const PropertyInfo &p_array_info, const Variant &p_array, Variant &r_script);
String get_declared_type(const PropertyInfo &p_info, const Variant &p_script);
// One value as a plain cell value (JSON types, enums as names or numbers), with the 32-bit float rules of the options.
Variant encode_plain_value(const Variant &p_value, const PropertyInfo &p_info, bool p_enums_as_names, bool p_full_precision, const String &p_path, bool &r_omit);

} // namespace ResourceTextSerializerInternal
