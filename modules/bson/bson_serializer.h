/**************************************************************************/
/*  bson_serializer.h                                                     */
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

#include "bson_options.h"

#include "core/io/data_result.h"
#include "core/object/object.h"
#include "scene/main/load_request.h"

// Objects, lists and records to BSON bytes or a file (#3267). Static; the mapping is DataMapper's, the bytes are BSONRecord's.
class BSONSerializer : public Object {
	GDCLASS(BSONSerializer, Object);

protected:
	static void _bind_methods();

public:
	// The field of a record that stands for a plain value of a list.
	static constexpr const char *VALUE_FIELD = "value";

	static PackedByteArray serialize(const Variant &p_value, const Ref<BSONOptions> &p_options = Ref<BSONOptions>());
	static Error serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BSONOptions> &p_options = Ref<BSONOptions>());
	static Ref<DataResult> try_serialize(const Variant &p_value, const Ref<BSONOptions> &p_options = Ref<BSONOptions>());
	static Ref<DataResult> try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BSONOptions> &p_options = Ref<BSONOptions>());
	static Ref<LoadRequest> request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BSONOptions> &p_options = Ref<BSONOptions>());
};
