/**************************************************************************/
/*  text_values.cpp                                                       */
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

#include "text_values.h"

#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/io/resource_tree_mapper.h"
#include "core/os/mutex.h"

namespace {

struct Entry {
	TextValues::WriteFunction write = nullptr;
	TextValues::ReadFunction read = nullptr;
};

} // namespace

static Mutex entries_mutex;
static Entry entries[TextValues::FORMAT_MAX];

static bool _get_entry(TextValues::Format p_format, Entry &r_entry) {
	if (int(p_format) < 0 || p_format >= TextValues::FORMAT_MAX) {
		return false;
	}
	MutexLock lock(entries_mutex);
	r_entry = entries[p_format];
	return r_entry.write != nullptr && r_entry.read != nullptr;
}

void TextValues::register_format(Format p_format, WriteFunction p_write, ReadFunction p_read) {
	ERR_FAIL_INDEX(p_format, FORMAT_MAX);
	ERR_FAIL_COND_MSG(p_write == nullptr || p_read == nullptr, "A text format needs a write function and a read function.");
	MutexLock lock(entries_mutex);
	entries[p_format].write = p_write;
	entries[p_format].read = p_read;
}

void TextValues::unregister_format(Format p_format) {
	ERR_FAIL_INDEX(p_format, FORMAT_MAX);
	MutexLock lock(entries_mutex);
	entries[p_format] = Entry();
}

bool TextValues::has_format(Format p_format) {
	Entry entry;
	return _get_entry(p_format, entry);
}

static Error _write_json(const Variant &p_values, const String &p_indent, String &r_text, String &r_error) {
	// No value is an empty object, not "null". The keys keep their order and the floats all their digits.
	r_text = p_values.get_type() == Variant::NIL ? String("{}\n") : JSON::stringify(p_values, p_indent.is_empty() ? String("  ") : p_indent, false, true);
	return OK;
}

static Error _read_json(const String &p_text, Variant &r_values, String &r_error) {
	Ref<JSON> json;
	json.instantiate();
	const Error err = json->parse(p_text);
	if (err != OK) {
		r_error = vformat("line %d: %s", json->get_error_line(), json->get_error_message());
		return err;
	}
	r_values = json->get_data();
	return OK;
}

static Error _write_ini(const Variant &p_values, const String &p_indent, String &r_text, String &r_error) {
	if (p_values.get_type() != Variant::DICTIONARY) {
		r_error = "The values of an INI file must be a Dictionary of sections.";
		return ERR_INVALID_DATA;
	}
	return ResourceTreeMapper::write_ini_values(p_values, ResourceTreeMapper::get_default_options(), r_text, r_error);
}

static Error _read_ini(const String &p_text, Variant &r_values, String &r_error) {
	Dictionary sections;
	String error;
	int line = 0;
	const Error err = ResourceTreeMapper::read_ini_values(p_text, sections, error, line);
	if (err != OK) {
		r_error = vformat("line %d: %s", line, error);
		return err;
	}
	r_values = sections;
	return OK;
}

void TextValues::register_builtin_formats() {
	register_format(FORMAT_JSON, &_write_json, &_read_json);
	register_format(FORMAT_INI, &_write_ini, &_read_ini);
}

void TextValues::clear_formats() {
	MutexLock lock(entries_mutex);
	for (Entry &entry : entries) {
		entry = Entry();
	}
}

Error TextValues::write(Format p_format, const Variant &p_values, const String &p_indent, String &r_text, String &r_error) {
	Entry entry;
	if (!_get_entry(p_format, entry)) {
		r_error = vformat("Text format %s is not available (no module implements it, or the module is disabled).", get_name(p_format));
		return ERR_UNAVAILABLE;
	}
	// Called without the lock: a format may print.
	return entry.write(p_values, p_indent, r_text, r_error);
}

Error TextValues::read(Format p_format, const String &p_text, Variant &r_values, String &r_error) {
	Entry entry;
	if (!_get_entry(p_format, entry)) {
		r_error = vformat("Text format %s is not available (no module implements it, or the module is disabled).", get_name(p_format));
		return ERR_UNAVAILABLE;
	}
	return entry.read(p_text, r_values, r_error);
}

String TextValues::get_default_indent() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const String name = "filesystem/resources/text_formats/indent";
	return settings != nullptr && settings->has_setting(name) ? String(settings->get_setting_with_override(name)) : String("  ");
}

String TextValues::get_name(Format p_format) {
	switch (p_format) {
		case FORMAT_JSON:
			return "JSON";
		case FORMAT_INI:
			return "INI";
		case FORMAT_CSV:
			return "CSV";
		case FORMAT_XML:
			return "XML";
		case FORMAT_TOML:
			return "TOML";
		case FORMAT_YAML:
			return "YAML";
		default:
			return itos(p_format);
	}
}

String TextValues::get_extension(Format p_format) {
	if (int(p_format) < 0 || p_format >= FORMAT_MAX) {
		return String();
	}
	return get_name(p_format).to_lower();
}

TextValues::Format TextValues::get_format_for_extension(const String &p_extension) {
	String extension = p_extension.strip_edges().to_lower();
	if (extension.begins_with(".")) {
		extension = extension.substr(1);
	}
	if (extension == "yml") {
		return FORMAT_YAML;
	}
	for (int i = 0; i < FORMAT_MAX; i++) {
		if (extension == get_extension(Format(i))) {
			return Format(i);
		}
	}
	return FORMAT_MAX;
}

void TextValues::make_tree_read_only(const Variant &p_tree) {
	if (p_tree.get_type() == Variant::DICTIONARY) {
		Dictionary map = p_tree;
		if (map.is_read_only()) {
			return;
		}
		map.make_read_only();
		for (const KeyValue<Variant, Variant> &kv : map) {
			make_tree_read_only(kv.value);
		}
	} else if (p_tree.get_type() == Variant::ARRAY) {
		Array list = p_tree;
		if (list.is_read_only()) {
			return;
		}
		list.make_read_only();
		for (const Variant &element : list) {
			make_tree_read_only(element);
		}
	}
}
