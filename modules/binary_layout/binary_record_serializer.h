/**************************************************************************/
/*  binary_record_serializer.h                                            */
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

#include "binary_layout.h"
#include "binary_record_options.h"

#include "core/io/data_result.h"
#include "core/object/object.h"
#include "scene/main/load_request.h"

// Values to binary layout bytes and files (#859, model #858). Static calls only; the layout is an argument. A value with a
// list of objects becomes several tables: `data` and `data.effects`; the file calls write one file per table (`items.bin`,
// `items.effects.bin`). No type marker is written.
class BinaryRecordSerializer : public Object {
	GDCLASS(BinaryRecordSerializer, Object);

public:
	static constexpr const char *MAIN_TABLE = "data";
	static constexpr const char *GENERATED_KEY = "__key";

protected:
	static void _bind_methods();

public:
	// C++: the result holds a Dictionary table name -> PackedByteArray. The main table is named `p_main`.
	static Ref<DataResult> make_tables(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options, const String &p_main);
	// C++: writes the tables as files, all replaced together; the name of a table is `<base>` or `<base>.<variable>`.
	static Error write_files(const String &p_path, const Dictionary &p_tables, String &r_message);

	static PackedByteArray serialize(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Error serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Dictionary serialize_tables(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Ref<DataResult> try_serialize(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Ref<DataResult> try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Ref<DataResult> try_serialize_tables(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Ref<LoadRequest> request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
};
