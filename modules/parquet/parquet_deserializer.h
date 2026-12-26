/**************************************************************************/
/*  parquet_deserializer.h                                                */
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

#include "parquet_options.h"

#include "core/io/data_result.h"
#include "core/object/object.h"
#include "scene/main/load_request.h"

// A whole Parquet file as one value (#2224): objects, records, simple values, a Dictionary of records or a DataTable. Static calls
// only. ParquetReader gives the flat records piece by piece; the value is built at the end and set last, so a target stays as it was
// after an error. Reads what ParquetSerializer writes: `reward.gold` is the variable `gold` of the object in `reward`.
class ParquetDeserializer : public Object {
	GDCLASS(ParquetDeserializer, Object);

protected:
	static void _bind_methods();

public:
	static Variant deserialize(const PackedByteArray &p_bytes, const Variant &p_type = Variant(), const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	static Variant deserialize_from_file(const String &p_path, const Variant &p_type = Variant(), const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	static Error deserialize_into(const PackedByteArray &p_bytes, const Variant &p_target, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	static Error deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	static Ref<DataResult> try_deserialize(const PackedByteArray &p_bytes, const Variant &p_type = Variant(), const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	static Ref<DataResult> try_deserialize_from_file(const String &p_path, const Variant &p_type = Variant(), const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	static Ref<DataResult> try_deserialize_into(const PackedByteArray &p_bytes, const Variant &p_target, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	static Ref<DataResult> try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
	static Ref<LoadRequest> request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<ParquetOptions> &p_options = Ref<ParquetOptions>());
};
