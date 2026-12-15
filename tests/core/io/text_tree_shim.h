/**************************************************************************/
/*  text_tree_shim.h                                                      */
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

#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/io/resource.h"
#include "core/io/resource_tree_mapper.h"
#include "core/io/text_values.h"
#include "core/io/xml_format.h"

// What the tests need of the former public ResourceTreeMapper: the text of a Resource in a format and back,
// through the functions behind it (ResourceTreeMapper::write_json, write_ini, ...). Test code only; the product
// has no public text <-> Resource API any more (#879).
class TextTreeShim {
public:
	// The numbers of the removed `Format` enum of the old text serializer and of SettingsServer.TextFormat.
	enum Format {
		FORMAT_JSON,
		FORMAT_INI,
		FORMAT_CSV,
		FORMAT_XML,
		FORMAT_TOML,
		FORMAT_YAML,
		FORMAT_MAX,
	};

	bool ini_plain_values = false; // INI values without type syntax.
	String csv_delimiter; // Empty: the one of the Project Settings.
	bool csv_headers = true;

	ResourceTreeMapper::Options get_options(const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_text_format) const {
		ResourceTreeMapper::Options options = SerializerOptions::get_text_options(p_options, p_text_format);
		options.ini_plain_values = ini_plain_values;
		if (!csv_delimiter.is_empty()) {
			options.csv_delimiter = csv_delimiter;
		}
		options.csv_headers = csv_headers;
		return options;
	}

	static String get_format_file_extension(Format p_format) {
		if (int(p_format) < 0 || p_format >= FORMAT_MAX) {
			return String();
		}
		return TextValues::get_extension(TextValues::Format(p_format));
	}

	static Format get_format_for_extension(const String &p_extension) {
		return Format(int(TextValues::get_format_for_extension(p_extension)));
	}

	// JSON, INI and CSV are in core; XML and TOML need their modules; YAML had no resource layout.
	static bool has_format_implementation(Format p_format) {
		switch (p_format) {
			case FORMAT_JSON:
			case FORMAT_INI:
			case FORMAT_CSV:
				return true;
			case FORMAT_XML:
			case FORMAT_TOML:
				return TextValues::has_format(TextValues::Format(p_format));
			default:
				return false;
		}
	}

	static Error write_format(Format p_format, const Ref<Resource> &p_resource, const ResourceTreeMapper::Options &p_options, String &r_text, String &r_error) {
		switch (p_format) {
			case FORMAT_JSON:
				return ResourceTreeMapper::write_json(p_resource, p_options, r_text, r_error);
			case FORMAT_INI:
				return ResourceTreeMapper::write_ini(p_resource, p_options, r_text, r_error);
			case FORMAT_CSV:
				return ResourceTreeMapper::write_csv(p_resource, p_options, r_text, r_error);
			case FORMAT_XML: {
				// The module reads an empty indent from the Project Settings: that is how a project asks for one line.
				const String setting = "filesystem/resources/text_formats/indent";
				ProjectSettings *settings = ProjectSettings::get_singleton();
				const Variant saved = settings->get_setting(setting);
				settings->set_setting(setting, p_options.indent);
				const Error err = ResourceTreeMapper::write_xml(p_resource, p_options, r_text, r_error);
				settings->set_setting(setting, saved);
				return err;
			}
			case FORMAT_TOML: {
				if (!has_format_implementation(p_format)) {
					break;
				}
				Dictionary tree;
				const Error err = ResourceTreeMapper::encode_resource(p_resource, p_options, true, tree, r_error);
				if (err != OK) {
					return err;
				}
				return TextValues::write(TextValues::FORMAT_TOML, tree, p_options.indent, r_text, r_error);
			}
			default:
				break;
		}
		r_error = vformat("Text format %s is not available.", get_format_file_extension(p_format));
		return ERR_UNAVAILABLE;
	}

	static Error parse_format(Format p_format, const String &p_text, const String &p_type_hint, const ResourceTreeMapper::Options &p_options, Ref<Resource> &r_resource, String &r_error) {
		switch (p_format) {
			case FORMAT_JSON:
				return ResourceTreeMapper::parse_json(p_text, p_type_hint, r_resource, r_error);
			case FORMAT_INI:
				return ResourceTreeMapper::parse_ini(p_text, p_type_hint, r_resource, r_error);
			case FORMAT_CSV:
				return ResourceTreeMapper::parse_csv(p_text, p_type_hint, p_options, r_resource, r_error);
			case FORMAT_XML:
				return ResourceTreeMapper::parse_xml(p_text, p_type_hint, r_resource, r_error);
			case FORMAT_TOML: {
				if (!has_format_implementation(p_format)) {
					break;
				}
				Variant values;
				const Error err = TextValues::read(TextValues::FORMAT_TOML, p_text, values, r_error);
				if (err != OK) {
					return err;
				}
				const String hint = p_type_hint == "Resource" ? String() : p_type_hint;
				return ResourceTreeMapper::decode_resource(values, hint, r_resource, r_error);
			}
			default:
				break;
		}
		r_error = vformat("Text format %s is not available.", get_format_file_extension(p_format));
		return ERR_UNAVAILABLE;
	}

	String serialize(const Ref<Resource> &p_resource, Format p_format, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>()) const {
		String text;
		String error;
		if (write_format(p_format, p_resource, get_options(p_options, p_text_format), text, error) != OK) {
			ERR_PRINT(error);
			return String();
		}
		return text;
	}

	Ref<Resource> deserialize(const String &p_text, Format p_format, const StringName &p_type_hint = StringName(), const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>()) const {
		Ref<Resource> resource;
		String error;
		if (parse_format(p_format, p_text, p_type_hint, get_options(p_options, p_text_format), resource, error) != OK) {
			ERR_PRINT(error);
			return Ref<Resource>();
		}
		return resource;
	}

	bool can_serialize(const Ref<Resource> &p_resource, Format p_format) const {
		if (p_resource.is_null() || !has_format_implementation(p_format)) {
			return false;
		}
		if (p_format == FORMAT_CSV) {
			String error;
			return ResourceTreeMapper::check_csv_list(p_resource, error) == OK;
		}
		return true;
	}

	Dictionary resource_to_dictionary(const Ref<Resource> &p_resource, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>()) const {
		Dictionary tree;
		String error;
		if (ResourceTreeMapper::encode_resource(p_resource, SerializerOptions::get_text_options(p_options), true, tree, error) != OK) {
			ERR_PRINT(error);
			return Dictionary();
		}
		return tree;
	}

	Ref<Resource> dictionary_to_resource(const Dictionary &p_data, const StringName &p_type_hint = StringName()) const {
		Ref<Resource> resource;
		String error;
		if (ResourceTreeMapper::decode_resource(p_data, p_type_hint, resource, error) != OK) {
			ERR_PRINT(error);
			return Ref<Resource>();
		}
		return resource;
	}
};
