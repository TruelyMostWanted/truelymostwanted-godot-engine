/**************************************************************************/
/*  ron.cpp                                                               */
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

#include "ron.h"

#include "ron_parser.h"

#include "core/object/class_db.h"

// Like TextValues::make_tree_read_only(), with the keys: in RON a key can be a list or a dictionary too.
static void _ron_make_read_only(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		Dictionary dictionary = p_value;
		dictionary.make_read_only();
		for (const KeyValue<Variant, Variant> &entry : dictionary) {
			_ron_make_read_only(entry.key);
			_ron_make_read_only(entry.value);
		}
	} else if (p_value.get_type() == Variant::ARRAY) {
		Array list = p_value;
		list.make_read_only();
		for (const Variant &element : list) {
			_ron_make_read_only(element);
		}
	}
}

Error RON::_text_changed() {
	RONParser::ParseResult parsed;
	RONParser::parse(text, parsed);
	data = parsed.value;
	extensions = int64_t(parsed.error == OK ? parsed.extensions : 0);
	if (parsed.error != OK) {
		error_message = parsed.message;
		error_line = parsed.line;
		error_column = parsed.column;
	}
	_ron_make_read_only(data);
	packed_text.take(text);
	emit_changed();
	return parsed.error;
}

void RON::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_data"), &RON::get_data);
	ClassDB::bind_method(D_METHOD("get_extensions"), &RON::get_extensions);

	// Stored, so that duplicate() keeps the text. The Inspector shows a preview of the file instead of all three.
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "text", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_text", "get_text");
	ADD_PROPERTY(PropertyInfo(Variant::NIL, "data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NIL_IS_VARIANT), "", "get_data");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "extensions", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE), "", "get_extensions");
}
