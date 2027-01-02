/**************************************************************************/
/*  second_property_name.cpp                                              */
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

#include "second_property_name.h"

#include "core/object/class_db.h"
#include "core/object/object.h"
#include "core/object/script_instance.h"

struct SecondPropertyNameEntry {
	const char *class_name;
	const char *stored;
	const char *shown;
};

static constexpr SecondPropertyNameEntry SECOND_PROPERTY_NAMES[] = {
	{ "AudioCommand", "fade_time", "fade_duration" },
	{ "ClipRecordingOptions", "max_length", "max_duration" },
	{ "DataTableGrid", "row_limit", "max_row_count" },
	{ "OSMOptions", "max_points", "max_point_count" },
	{ "VideoCommand", "fade_time", "fade_duration" },
};

StringName SecondPropertyName::get_stored(const StringName &p_class, const StringName &p_name) {
	for (const SecondPropertyNameEntry &entry : SECOND_PROPERTY_NAMES) {
		if (p_name == entry.shown && ClassDB::is_parent_class(p_class, entry.class_name)) {
			return entry.stored;
		}
	}
	return p_name;
}

StringName SecondPropertyName::get_stored(const Object *p_object, const StringName &p_name) {
	ERR_FAIL_NULL_V(p_object, p_name);
	const StringName stored = get_stored(p_object->get_class_name(), p_name);
	if (stored != p_name && p_object->get_script_instance() != nullptr) {
		bool is_script_variable = false;
		p_object->get_script_instance()->get_property_type(p_name, &is_script_variable);
		if (is_script_variable) {
			return p_name;
		}
	}
	return stored;
}

StringName SecondPropertyName::get_shown(const StringName &p_class, const StringName &p_name) {
	for (const SecondPropertyNameEntry &entry : SECOND_PROPERTY_NAMES) {
		if (p_name == entry.stored && ClassDB::is_parent_class(p_class, entry.class_name)) {
			return entry.shown;
		}
	}
	return p_name;
}

String SecondPropertyName::get_twice_message(const String &p_shown, const String &p_stored) {
	return vformat("\"%s\" is left out: it is another name of \"%s\", which is there too and counts.", p_shown, p_stored);
}

bool SecondPropertyNameReader::is_left_out(const Object *p_object, const StringName &p_name) {
	const StringName stored = SecondPropertyName::get_stored(p_object, p_name);
	const bool is_shown = stored != p_name;
	const StringName shown = is_shown ? p_name : SecondPropertyName::get_shown(p_object->get_class_name(), p_name);
	if (shown == stored || SecondPropertyName::get_stored(p_object, shown) != stored) {
		return false; // No second name.
	}
	const StringName &other = is_shown ? stored : shown;
	if (!seen.has(other)) {
		seen.push_back(p_name);
		return false;
	}
	WARN_PRINT(SecondPropertyName::get_twice_message(shown, stored));
	return is_shown;
}
