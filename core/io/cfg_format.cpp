/**************************************************************************/
/*  cfg_format.cpp                                                        */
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

#include "cfg_format.h"

#include "core/io/key_value_scanner.h"
#include "core/io/resource_text_serializer.h"
#include "core/object/class_db.h"

Error CFG::_parse_data(const String &p_text, const Ref<SerializerOptions> &p_options, Variant &r_data, String &r_error, int &r_line, int &r_column) {
	LocalVector<KeyValueScanner::Line> lines;
	RETURN_IF_ERROR(KeyValueScanner::scan(p_text, false, lines, r_error, r_line));
	Dictionary result;
	for (const KeyValueScanner::Line &line : lines) {
		result[line.name] = ResourceTextSerializer::ini_text_to_value(line.value);
	}
	r_data = result;
	return OK;
}

Error CFG::_encode_data(const Variant &p_data, const Ref<SerializerOptions> &p_options, String &r_text, String &r_error) const {
	const Dictionary entries = p_data;
	String text;
	for (const KeyValue<Variant, Variant> &kv : entries) {
		if (kv.key.get_type() != Variant::STRING || String(kv.key).is_empty()) {
			r_error = "The keys of a CFG must be non-empty Strings.";
			return ERR_INVALID_DATA;
		}
		text += String(kv.key).property_name_encode() + "=" + ResourceTextSerializer::ini_value_to_text(kv.value, false) + "\n";
	}
	r_text = text;
	return OK;
}

void CFG::_get_extensions(List<String> *r_extensions) const {
	r_extensions->push_back("cfg");
}

void CFG::set_value(const String &p_key, const Variant &p_value) {
	ERR_FAIL_COND_MSG(p_key.is_empty(), "The key of a CFG entry must not be empty.");
	if (p_value.get_type() == Variant::NIL) {
		erase_key(p_key);
		return;
	}
	Dictionary entries = _get_data_ref();
	entries[p_key] = p_value;
	_mark_data_changed();
}

Variant CFG::get_value(const String &p_key, const Variant &p_default) const {
	const Dictionary entries = get_data();
	return entries.get(p_key, p_default);
}

bool CFG::has_key(const String &p_key) const {
	const Dictionary entries = get_data();
	return entries.has(p_key);
}

PackedStringArray CFG::get_keys() const {
	const Dictionary entries = get_data();
	PackedStringArray keys;
	for (const KeyValue<Variant, Variant> &kv : entries) {
		keys.push_back(kv.key);
	}
	return keys;
}

void CFG::erase_key(const String &p_key) {
	Dictionary entries = _get_data_ref();
	if (entries.erase(p_key)) {
		_mark_data_changed();
	}
}

void CFG::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_value", "key", "value"), &CFG::set_value);
	ClassDB::bind_method(D_METHOD("get_value", "key", "default"), &CFG::get_value, DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("has_key", "key"), &CFG::has_key);
	ClassDB::bind_method(D_METHOD("get_keys"), &CFG::get_keys);
	ClassDB::bind_method(D_METHOD("erase_key", "key"), &CFG::erase_key);
}

CFG::CFG() {
	_get_data_ref() = Dictionary();
}
