/**************************************************************************/
/*  xml_serializer.h                                                      */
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

#include "xml_options.h"

#include "core/io/data_result.h"
#include "core/object/object.h"
#include "scene/main/load_request.h"

// Objects, typed arrays, typed dictionaries and values to XML text and back (#850). Static: the type comes from the call, never
// from the file. Writing goes through XMLWriter, reading through XMLReader, the values through DataMapper. A file call also
// writes the layout file `<name>_data_layout.xml` of typed objects.
class XMLSerializer : public Object {
	GDCLASS(XMLSerializer, Object);

	XMLSerializer() = delete;

protected:
	static void _bind_methods();

public:
	static String serialize(const Variant &p_value, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Error serialize_to_file(const String &p_path, const Variant &p_value, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Ref<DataResult> try_serialize(const Variant &p_value, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Ref<DataResult> try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Ref<LoadRequest> request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());

	// The path of the layout file of a data file: `items.xml` gives `items_data_layout.xml`, with the name `items.items_data_layout.xml`.
	static String get_layout_path(const String &p_path, const String &p_name);
	// C++: writes and reads a layout file (the columns as records `name`, `type`, `kind`, `enum_names`, `object_class`).
	// `p_temp`: leaves the finished `<p_path>.tmp`, the caller replaces the file.
	static Ref<DataResult> write_layout_file(const String &p_path, const Ref<DataLayout> &p_layout, const Ref<XMLOptions> &p_options, bool p_temp = false);
	static Ref<DataResult> read_layout_file(const String &p_path, const Ref<XMLOptions> &p_options);
};

class XMLDeserializer : public Object {
	GDCLASS(XMLDeserializer, Object);

	XMLDeserializer() = delete;

protected:
	static void _bind_methods();

public:
	static Variant deserialize(const String &p_text, const Variant &p_type, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Variant deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Error deserialize_into(const String &p_text, const Variant &p_target, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Error deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Ref<DataResult> try_deserialize(const String &p_text, const Variant &p_type, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Ref<DataResult> try_deserialize_into(const String &p_text, const Variant &p_target, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Ref<DataResult> try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Ref<DataResult> try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	static Ref<LoadRequest> request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
};
