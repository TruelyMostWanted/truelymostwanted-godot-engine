/**************************************************************************/
/*  resource_text_serializer_formats.cpp                                  */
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

#include "core/io/csv_format.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/resource_text_serializer.h"
#include "core/io/xml_format.h"
#include "core/io/xml_parser.h"
#include "core/io/xml_writer.h"
#include "core/math/math_defs.h"
#include "core/os/mutex.h"

/////////////////////////////////////////////////////////////////////////////
// Format registry.

namespace {

struct TextFormat {
	ResourceTextSerializer::FormatWriteFunction write = nullptr;
	ResourceTextSerializer::FormatParseFunction parse = nullptr;
};

} // namespace

// One slot per Format value; a slot without functions is a format no module implements.
static Mutex text_formats_mutex;
static TextFormat text_formats[ResourceTextSerializer::FORMAT_MAX];

static bool _get_text_format(ResourceTextSerializer::Format p_format, TextFormat &r_format) {
	if (int(p_format) < 0 || p_format >= ResourceTextSerializer::FORMAT_MAX) {
		return false;
	}
	MutexLock lock(text_formats_mutex);
	r_format = text_formats[p_format];
	return r_format.write != nullptr && r_format.parse != nullptr;
}

void ResourceTextSerializer::register_format(Format p_format, FormatWriteFunction p_write, FormatParseFunction p_parse) {
	ERR_FAIL_INDEX_MSG(p_format, FORMAT_MAX, "A text format needs a value of ResourceTextSerializer::Format.");
	ERR_FAIL_COND_MSG(p_write == nullptr || p_parse == nullptr, "A text format needs a write function and a parse function.");
	MutexLock lock(text_formats_mutex);
	// The last registration wins, so a module can replace a format.
	text_formats[p_format].write = p_write;
	text_formats[p_format].parse = p_parse;
}

void ResourceTextSerializer::unregister_format(Format p_format) {
	ERR_FAIL_INDEX(p_format, FORMAT_MAX);
	MutexLock lock(text_formats_mutex);
	text_formats[p_format] = TextFormat();
}

bool ResourceTextSerializer::has_format_implementation(Format p_format) {
	TextFormat format;
	return _get_text_format(p_format, format);
}

static Error _parse_json_format(const String &p_text, const String &p_type_hint, const ResourceTextSerializer::Options &p_options, Ref<Resource> &r_resource, String &r_error) {
	return JSON::parse_resource(p_text, p_type_hint, r_resource, r_error);
}

static Error _parse_ini_format(const String &p_text, const String &p_type_hint, const ResourceTextSerializer::Options &p_options, Ref<Resource> &r_resource, String &r_error) {
	return INI::parse_resource(p_text, p_type_hint, r_resource, r_error);
}

static Error _parse_xml_format(const String &p_text, const String &p_type_hint, const ResourceTextSerializer::Options &p_options, Ref<Resource> &r_resource, String &r_error) {
	return XML::parse_resource(p_text, p_type_hint, r_resource, r_error);
}

void ResourceTextSerializer::register_builtin_formats() {
	register_format(FORMAT_JSON, &JSON::write_resource, &_parse_json_format);
	register_format(FORMAT_INI, &INI::write_resource, &_parse_ini_format);
	register_format(FORMAT_CSV, &CSV::write_resource, &CSV::parse_resource);
	register_format(FORMAT_XML, &XML::write_resource, &_parse_xml_format);
}

void ResourceTextSerializer::clear_formats() {
	MutexLock lock(text_formats_mutex);
	for (TextFormat &format : text_formats) {
		format = TextFormat();
	}
}

String ResourceTextSerializer::get_format_display_name(Format p_format) {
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

String ResourceTextSerializer::get_format_file_extension(Format p_format) {
	if (int(p_format) < 0 || p_format >= FORMAT_MAX) {
		return String();
	}
	return get_format_display_name(p_format).to_lower();
}

ResourceTextSerializer::Format ResourceTextSerializer::get_format_for_extension(const String &p_extension) {
	String extension = p_extension.strip_edges().to_lower();
	if (extension.begins_with(".")) {
		extension = extension.substr(1);
	}
	if (extension == "yml") {
		return FORMAT_YAML;
	}
	for (int i = 0; i < FORMAT_MAX; i++) {
		if (extension == get_format_file_extension(Format(i))) {
			return Format(i);
		}
	}
	return FORMAT_MAX;
}

static String _format_unavailable_message(ResourceTextSerializer::Format p_format) {
	if (int(p_format) < 0 || p_format >= ResourceTextSerializer::FORMAT_MAX) {
		return vformat("%d is not a value of ResourceTextSerializer.Format.", int(p_format));
	}
	return vformat("Text format %s is not available (no module implements it, or the module is disabled).", ResourceTextSerializer::get_format_display_name(p_format));
}

Error ResourceTextSerializer::write_format(Format p_format, const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error) {
	TextFormat format;
	if (!_get_text_format(p_format, format)) {
		r_error = _format_unavailable_message(p_format);
		return ERR_UNAVAILABLE;
	}
	// Called without the lock: a format may print or load other resources.
	return format.write(p_resource, p_options, r_text, r_error);
}

Error ResourceTextSerializer::parse_format(Format p_format, const String &p_text, const String &p_type_hint, const Options &p_options, Ref<Resource> &r_resource, String &r_error) {
	TextFormat format;
	if (!_get_text_format(p_format, format)) {
		r_error = _format_unavailable_message(p_format);
		return ERR_UNAVAILABLE;
	}
	return format.parse(p_text, p_type_hint, p_options, r_resource, r_error);
}

/////////////////////////////////////////////////////////////////////////////
// Bound API.

String ResourceTextSerializer::serialize(const Ref<Resource> &p_resource, Format p_format, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) const {
	String text;
	String error;
	if (write_format(p_format, p_resource, get_options(p_options, p_text_format), text, error) != OK) {
		ERR_PRINT(error);
		return String();
	}
	return text;
}

Ref<Resource> ResourceTextSerializer::deserialize(const String &p_text, Format p_format, const StringName &p_type_hint, const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) const {
	Ref<Resource> resource;
	String error;
	if (parse_format(p_format, p_text, p_type_hint, get_options(p_options, p_text_format), resource, error) != OK) {
		ERR_PRINT(error);
		return Ref<Resource>();
	}
	return resource;
}

bool ResourceTextSerializer::is_format_available(Format p_format) const {
	return has_format_implementation(p_format);
}

PackedInt32Array ResourceTextSerializer::get_available_formats() const {
	PackedInt32Array formats;
	for (int i = 0; i < FORMAT_MAX; i++) {
		if (has_format_implementation(Format(i))) {
			formats.push_back(i);
		}
	}
	return formats;
}

String ResourceTextSerializer::get_format_extension(Format p_format) const {
	return get_format_file_extension(p_format);
}

ResourceTextSerializer::Format ResourceTextSerializer::get_format_from_extension(const String &p_extension) const {
	return get_format_for_extension(p_extension);
}
