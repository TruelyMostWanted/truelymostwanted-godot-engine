/**************************************************************************/
/*  ron_names.cpp                                                         */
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

#include "ron_names.h"

#include "ron_marks.h"

#include "core/object/script_language.h"

static constexpr const char *RON_META_NAME = "ron_name";
static constexpr const char *RON_META_FIELDS = "ron_fields";

void RONNames::keep(Object *p_object, const Dictionary &p_values, const Dictionary &p_unknown) {
	const String name = p_values.get(RONMarks::STRUCT, "");
	// With unwrap_variant_newtypes `Some(hp: 12)` is the optional value, its struct has no name there.
	p_object->set_meta(RON_META_NAME, name == "Some" ? String() : name);
	// Also an empty one: it tells an object of a file from a new one, whose fields may be missing.
	p_object->set_meta(RON_META_FIELDS, p_unknown);
}

void RONNames::add_object(const Object *p_object, const String &p_path, Dictionary &r_fields) {
	WrittenObject object;
	const Ref<Script> script = p_object->get_script();
	object.class_key = script.is_valid() ? itos(int64_t(script->get_instance_id())) : String(p_object->get_class_name());
	object.place = p_path;
	object.is_new = !p_object->has_meta(RON_META_NAME);
	object.has_no_fields = !p_object->has_meta(RON_META_FIELDS);
	object.name = object.is_new ? String() : String(p_object->get_meta(RON_META_NAME));
	object.fields[RONMarks::STRUCT] = object.name;
	object.fields.merge(r_fields);
	if (!object.has_no_fields) {
		// A copy: the game may change the metadata while another thread writes.
		object.other_fields = p_object->get_meta(RON_META_FIELDS).duplicate(true);
		object.fields.merge(object.other_fields); // A variable with the same name wins.
	}
	r_fields = object.fields;
	by_id[r_fields.id()] = objects.size();
	objects.push_back(object);
}

void RONNames::add_list(const Array &p_values, const String &p_path) {
	if (objects.is_empty() || p_path.ends_with("[values]")) { // A tuple: its values are of different types.
		return;
	}
	LocalVector<uint32_t> new_objects;
	String named;
	bool has_unnamed = false;
	for (const Variant &value : p_values) {
		if (value.get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary fields = value;
		const uint32_t *index = by_id.getptr(fields.id());
		if (index != nullptr && objects[*index].is_new) {
			new_objects.push_back(*index);
			continue;
		}
		for (const char *mark : { RONMarks::STRUCT, RONMarks::TUPLE, RONMarks::UNIT }) {
			const Variant *name = fields.getptr(mark);
			if (name == nullptr) {
				continue;
			}
			if (String(*name).is_empty()) {
				has_unnamed = true;
			} else if (named.is_empty()) {
				named = *name;
			}
		}
	}
	for (const uint32_t index : new_objects) {
		objects[index].neighbor = named;
		objects[index].is_beside_unnamed = has_unnamed;
	}
}

static String _ron_place_text(const String &p_place) {
	return p_place.is_empty() ? String() : p_place + ": ";
}

static String _ron_more_text(int p_count) {
	return p_count > 1 ? vformat(" (%d more)", p_count - 1) : String();
}

bool RONNames::check(bool p_explicit_names, String &r_error, String &r_place, PackedStringArray &r_warnings) const {
	struct KnownClass {
		String name;
		Dictionary other_fields;
		bool has_unnamed = false;
	};
	HashMap<String, KnownClass> classes;
	String any_name;
	bool was_loaded = false;
	for (const WrittenObject &object : objects) {
		KnownClass &known = classes[object.class_key];
		if (known.other_fields.is_empty()) {
			known.other_fields = object.other_fields;
		}
		if (!object.is_new) {
			was_loaded = true;
			known.has_unnamed = known.has_unnamed || object.name.is_empty();
			if (known.name.is_empty()) {
				known.name = object.name;
			}
			if (any_name.is_empty()) {
				any_name = object.name;
			}
		}
	}
	if (any_name.is_empty()) {
		any_name = "Enemy";
	}
	int unnamed_count = 0;
	String first_unnamed;
	int incomplete_count = 0;
	String first_incomplete;
	for (const WrittenObject &object : objects) {
		const Dictionary &other_fields = classes[object.class_key].other_fields;
		if (object.has_no_fields && !other_fields.is_empty() && incomplete_count++ == 0) {
			first_incomplete = vformat("%sThis new object has no \"%s\", a field that another object of its class has and the class does not. Add such fields to its metadata \"ron_fields\".", _ron_place_text(object.place), String(other_fields.get_key_at_index(0)));
		}
		if (!object.name.is_empty()) {
			continue;
		}
		const KnownClass &known = classes[object.class_key];
		if (p_explicit_names) {
			r_error = vformat("This object needs a name, because explicit_struct_names is on. Give it one in a script: set_meta(\"ron_name\", \"%s\").", known.name.is_empty() ? any_name : known.name);
			r_place = object.place;
			return false;
		}
		if (!object.is_new) {
			continue;
		}
		const String other = known.name.is_empty() ? object.neighbor : known.name;
		if (!other.is_empty()) {
			r_error = vformat("This new object has no name, but \"%s\" has one. Give it its name in a script, such as set_meta(\"ron_name\", \"%s\"), or \"\" for none.", other, other);
			r_place = object.place;
			return false;
		}
		if (was_loaded && !known.has_unnamed && !object.is_beside_unnamed) {
			if (unnamed_count++ == 0) {
				first_unnamed = object.place;
			}
		}
	}
	if (unnamed_count > 0) {
		r_warnings.push_back(vformat("%sThis new object is saved without a name, Rust may need one. Give it one in a script: set_meta(\"ron_name\", \"%s\"), or \"\" for none.%s", _ron_place_text(first_unnamed), any_name, _ron_more_text(unnamed_count)));
	}
	if (incomplete_count > 0) {
		r_warnings.push_back(first_incomplete + _ron_more_text(incomplete_count));
	}
	return true;
}
