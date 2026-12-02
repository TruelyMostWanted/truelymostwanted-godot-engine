/**************************************************************************/
/*  resource_text_serializer.h                                            */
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

#include "core/io/resource.h"
#include "core/io/serializer_options.h"
#include "core/object/object.h"
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"
#include "core/variant/dictionary.h"

class TextDataFile;

// Maps any Resource to a tree of plain values (Dictionary, Array, String, numbers, booleans) and back,
// based on the properties with PROPERTY_USAGE_STORAGE. The text formats JSON, INI and CSV are built on
// this tree. Other formats (for example a TOML module) reuse encode_resource() and decode_resource().
class ResourceTextSerializer : public Object {
	GDCLASS(ResourceTextSerializer, Object);

	static ResourceTextSerializer *singleton;

protected:
	static void _bind_methods();

public:
	// Version of the text layout written into the files (key `format_version`).
	enum {
		TEXT_LAYOUT_VERSION = 1,
	};

	// The built-in text formats. Values are stable (append before FORMAT_MAX, never renumber), also when the module
	// that implements a format is disabled (TOML) or does not exist yet (YAML).
	enum Format {
		FORMAT_JSON,
		FORMAT_INI,
		FORMAT_CSV,
		FORMAT_XML,
		FORMAT_TOML,
		FORMAT_YAML,
		FORMAT_MAX,
	};

	// The values of a SerializerOptions and of a format instance (JSON, CSV, INI, XML or YAML), copied once per call so the formats do not call Object::get().
	struct Options {
		String indent = "  "; // JSON and XML indentation; empty writes one line.
		bool enums_as_names = true; // Enum properties as names instead of numbers.
		Ref<Resource> defaults; // Values of the root resource that are equal in this resource are not written.
		bool include_type_marker = false; // The type of the root resource (`$type`, XML attribute `type`).
		bool include_format_version = false; // `$format_version` of the root resource. SerializerOptions.include_metadata sets both.
		bool sort_keys = false; // Keys of objects, sections and elements in alphabetical order.
		bool full_precision_floats = false; // 32-bit floats of math types and colors with all digits.
		String csv_delimiter = ","; // One character.
		bool csv_headers = true; // CSV header row; without it, the columns are all stored properties in property order.
		bool ini_plain_values = false; // INI values without type syntax (other tools can read them).
		bool xml_declaration = true; // XML: `<?xml version="1.0" encoding="UTF-8"?>` first.
		bool xml_cell_attributes = false; // XML tables: one attribute per cell instead of one child element.
		bool json_root_key = false; // JSON records: wrapped in an object with the table name as the key.
		int json_spacing = 0; // JSON::Whitespace flags of one-line JSON.
		String ini_list_separator = "."; // INI records: `[Items.0]`.
	};

	// Reserved keys and the section of the root. Property names cannot start with `$`, so these never collide with properties.
	static constexpr const char *KEY_TYPE = "$type";
	static constexpr const char *SECTION_ROOT = "root";

	// One INI section: the path (`root`, `root/entries/0`) and its keys.
	typedef Pair<String, Dictionary> Section;

	static ResourceTextSerializer *get_singleton();

	static void register_settings();
	static Options get_default_options();
	// The default options of a file the resource savers write: the root carries its type, so the loader knows the class.
	static Options get_file_options();
	// The mapping options of `p_options` and the text options of `p_format` (a JSON, CSV, INI, XML or YAML instance); the project settings for what is null.
	static Options get_options(const Ref<SerializerOptions> &p_options, const Ref<Resource> &p_format = Ref<Resource>());

	// The properties of an object that are written to the text formats (storage usage, without script and path).
	static void get_serialized_properties(const Object *p_object, LocalVector<PropertyInfo> &r_properties);
	// True if an integer property is written as an enum name (enum hint or enum class).
	static bool is_enum_property(const PropertyInfo &p_info);
	// The names and values of an enum property (enum hint or enum class), or false.
	static bool get_enum_values(const PropertyInfo &p_info, Dictionary &r_values);

	// Type names.
	static bool is_resource_type(const String &p_type);
	static String get_type_name(const Object *p_object);
	static bool is_of_type(const Ref<Resource> &p_resource, const String &p_type);
	static Ref<Resource> instantiate_type(const String &p_type, String &r_error);

	// The tree. With `p_plain`, the tree contains only JSON types; without, Godot types such as Vector2 stay.
	// With `r_sections` (INI), nested resources are not inlined but appended as sections.
	static Error encode_resource(const Ref<Resource> &p_resource, const Options &p_options, bool p_plain, Dictionary &r_tree, String &r_error, LocalVector<Section> *r_sections = nullptr);
	static Error decode_resource(const Dictionary &p_tree, const String &p_type_hint, Ref<Resource> &r_resource, String &r_error);

	// INI section paths use `/` between parts; parts are escaped so keys such as "metadata/x" stay one part.
	static String section_part_encode(const String &p_part);
	static String section_part_decode(const String &p_part);

	// The text of each format is written and read by its class: JSON, INI, CSV and XML (write_resource(), parse_resource()).

	// Implementations of the Format values, for serialize() and deserialize(). Core registers JSON, INI, CSV and XML;
	// modules register theirs (the TOML module registers FORMAT_TOML). The last registration wins. Thread-safe.
	// Implemented in resource_text_serializer_formats.cpp.
	typedef Error (*FormatWriteFunction)(const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error);
	typedef Error (*FormatParseFunction)(const String &p_text, const String &p_type_hint, const Options &p_options, Ref<Resource> &r_resource, String &r_error);
	static void register_format(Format p_format, FormatWriteFunction p_write, FormatParseFunction p_parse);
	static void unregister_format(Format p_format);
	static void register_builtin_formats();
	static void clear_formats();
	static bool has_format_implementation(Format p_format);
	// Returns ERR_UNAVAILABLE if no module implements the format.
	static Error write_format(Format p_format, const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error);
	static Error parse_format(Format p_format, const String &p_text, const String &p_type_hint, const Options &p_options, Ref<Resource> &r_resource, String &r_error);
	// "JSON", "TOML", ...
	static String get_format_display_name(Format p_format);
	// "json", "toml", ...; empty for FORMAT_MAX.
	static String get_format_file_extension(Format p_format);
	// FORMAT_MAX if the extension belongs to no format. Case-insensitive, a leading dot is ignored, "yml" is YAML.
	static Format get_format_for_extension(const String &p_extension);
	// A new TextDataFile of `p_format` (INI, CSV, XML, TOML, YAML) with the text options of `p_source` (an instance of the same class); null for JSON (the JSON
	// class is no TextDataFile) and, with an error, for formats whose module is not in this build.
	static Ref<TextDataFile> create_data_format(Format p_format, const Ref<Resource> &p_source = Ref<Resource>());

	// Bound API.
	Dictionary resource_to_dictionary(const Ref<Resource> &p_resource, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>()) const;
	Ref<Resource> dictionary_to_resource(const Dictionary &p_data, const StringName &p_type_hint = StringName()) const;

	bool can_serialize(const Ref<Resource> &p_resource, Format p_format) const;

	// `p_text_format`: a JSON, CSV, INI, XML or YAML instance that sets the text; null = the project settings.
	String serialize(const Ref<Resource> &p_resource, Format p_format, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>()) const;
	Ref<Resource> deserialize(const String &p_text, Format p_format, const StringName &p_type_hint = StringName(), const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<Resource> &p_text_format = Ref<Resource>()) const;
	bool is_format_available(Format p_format) const;
	PackedInt32Array get_available_formats() const;
	String get_format_extension(Format p_format) const;
	Format get_format_from_extension(const String &p_extension) const;

	ResourceTextSerializer();
	~ResourceTextSerializer();
};

VARIANT_ENUM_CAST(ResourceTextSerializer::Format);
