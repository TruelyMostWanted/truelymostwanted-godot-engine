/**************************************************************************/
/*  binary_record_deserializer.h                                          */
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

// Binary layout bytes and files to typed values (#859, model #858). Static calls only; the layout is an argument. The type
// comes from the call: a script class, an engine class name, a typed Array or Dictionary, or the typed target that is filled;
// `null` gives the flat records as the reader reads them. A layout with inner layouts needs several tables: byte calls refuse
// it (use deserialize_tables_into), file calls read `items.effects.bin` next to `items.bin`.
class BinaryRecordDeserializer : public Object {
	GDCLASS(BinaryRecordDeserializer, Object);

protected:
	static void _bind_methods();

public:
	static Variant deserialize(const PackedByteArray &p_bytes, const Variant &p_type, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Variant deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Error deserialize_into(const PackedByteArray &p_bytes, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Error deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Error deserialize_tables_into(const Dictionary &p_tables, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Ref<DataResult> try_deserialize(const PackedByteArray &p_bytes, const Variant &p_type, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Ref<DataResult> try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Ref<DataResult> try_deserialize_into(const PackedByteArray &p_bytes, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Ref<DataResult> try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Ref<DataResult> try_deserialize_tables_into(const Dictionary &p_tables, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
	static Ref<LoadRequest> request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options = Ref<BinaryRecordOptions>());
};
