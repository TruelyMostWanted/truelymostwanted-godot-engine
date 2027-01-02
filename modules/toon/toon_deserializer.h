/**************************************************************************/
/*  toon_deserializer.h                                                   */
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

#include "toon_options.h"

#include "core/io/data_result.h"
#include "core/object/object.h"
#include "scene/main/load_request.h"

// TOON text or a file to objects, typed lists, dictionaries and plain values (#3191). The caller names the type, the file never
// does, and no file with types is looked for. A target is set in the last step: after an error it is as it was.
class TOONDeserializer : public Object {
	GDCLASS(TOONDeserializer, Object);

	static Ref<DataResult> _deserialize(const String *p_path, const String *p_text, const Variant &p_type, const Variant &p_target, bool p_into, const Ref<TOONOptions> &p_options, bool p_print);

protected:
	static void _bind_methods();

public:
	static Variant deserialize(const String &p_text, const Variant &p_type = Variant(), const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
	static Variant deserialize_from_file(const String &p_path, const Variant &p_type = Variant(), const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
	static Error deserialize_into(const String &p_text, const Variant &p_target, const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
	static Error deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
	static Ref<DataResult> try_deserialize(const String &p_text, const Variant &p_type = Variant(), const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
	static Ref<DataResult> try_deserialize_from_file(const String &p_path, const Variant &p_type = Variant(), const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
	static Ref<DataResult> try_deserialize_into(const String &p_text, const Variant &p_target, const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
	static Ref<DataResult> try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
	static Ref<LoadRequest> request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<TOONOptions> &p_options = Ref<TOONOptions>());
};
