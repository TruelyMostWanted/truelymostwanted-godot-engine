/**************************************************************************/
/*  editor_data_formats.cpp                                               */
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

#include "editor_data_formats.h"

#include "core/object/class_db.h"

EditorDataFormats *EditorDataFormats::singleton = nullptr;

EditorDataFormats *EditorDataFormats::get_singleton() {
	return singleton;
}

Error EditorDataFormats::register_format(const Ref<EditorDataFormat> &p_format) {
	ERR_FAIL_COND_V(p_format.is_null(), ERR_INVALID_PARAMETER);
	const String name = p_format->get_format_name();
	ERR_FAIL_COND_V_MSG(name.is_empty(), ERR_INVALID_PARAMETER, "A data format needs a name.");
	ERR_FAIL_COND_V_MSG(p_format->get_file_endings().is_empty(), ERR_INVALID_PARAMETER, vformat("The data format \"%s\" needs at least one file ending.", name));
	ERR_FAIL_COND_V_MSG(has_format(name), ERR_ALREADY_EXISTS, vformat("A data format named \"%s\" is registered already.", name));
	formats.push_back(p_format);
	return OK;
}

bool EditorDataFormats::unregister_format(const String &p_name) {
	for (int i = 0; i < formats.size(); i++) {
		if (formats[i]->get_format_name() == p_name) {
			formats.remove_at(i);
			return true;
		}
	}
	return false;
}

bool EditorDataFormats::has_format(const String &p_name) const {
	return get_format(p_name).is_valid();
}

Ref<EditorDataFormat> EditorDataFormats::get_format(const String &p_name) const {
	for (const Ref<EditorDataFormat> &format : formats) {
		if (format->get_format_name() == p_name) {
			return format;
		}
	}
	return Ref<EditorDataFormat>();
}

TypedArray<EditorDataFormat> EditorDataFormats::get_formats() const {
	TypedArray<EditorDataFormat> result;
	for (const Ref<EditorDataFormat> &format : formats) {
		result.push_back(format);
	}
	return result;
}

PackedStringArray EditorDataFormats::get_format_names() const {
	PackedStringArray names;
	for (const Ref<EditorDataFormat> &format : formats) {
		names.push_back(format->get_format_name());
	}
	return names;
}

Ref<EditorDataFormat> EditorDataFormats::get_format_for_file(const String &p_path) const {
	for (const Ref<EditorDataFormat> &format : formats) {
		if (format->handles_file(p_path)) {
			return format;
		}
	}
	return Ref<EditorDataFormat>();
}

PackedStringArray EditorDataFormats::get_file_filters() const {
	PackedStringArray filters;
	for (const Ref<EditorDataFormat> &format : formats) {
		PackedStringArray patterns;
		for (const String &ending : format->get_file_endings()) {
			patterns.push_back("*." + ending.trim_prefix("."));
		}
		filters.push_back(String(",").join(patterns) + " ; " + format->get_format_name());
	}
	return filters;
}

void EditorDataFormats::_bind_methods() {
	ClassDB::bind_method(D_METHOD("register_format", "format"), &EditorDataFormats::register_format);
	ClassDB::bind_method(D_METHOD("unregister_format", "name"), &EditorDataFormats::unregister_format);
	ClassDB::bind_method(D_METHOD("has_format", "name"), &EditorDataFormats::has_format);
	ClassDB::bind_method(D_METHOD("get_format", "name"), &EditorDataFormats::get_format);
	ClassDB::bind_method(D_METHOD("get_formats"), &EditorDataFormats::get_formats);
	ClassDB::bind_method(D_METHOD("get_format_names"), &EditorDataFormats::get_format_names);
	ClassDB::bind_method(D_METHOD("get_format_for_file", "path"), &EditorDataFormats::get_format_for_file);
	ClassDB::bind_method(D_METHOD("get_file_filters"), &EditorDataFormats::get_file_filters);
}

EditorDataFormats::EditorDataFormats() {
	singleton = this;
}

EditorDataFormats::~EditorDataFormats() {
	singleton = nullptr;
}
