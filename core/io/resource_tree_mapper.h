/**************************************************************************/
/*  resource_tree_mapper.h                                                */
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
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"
#include "core/variant/dictionary.h"

// Maps any Resource to a tree of plain values (Dictionary, Array, String, numbers, booleans) and back,
// based on the properties with PROPERTY_USAGE_STORAGE, and holds the text layouts of the settings files on top of it
// (JSON, INI, CSV list, XML `<resource>`). Internal helper, not bound: the settings files, the mermaid text of the
// flow graph and the table of arrays of resources use it. Everything else goes through the module serializers
// (DataSerializer, DataMapper). It includes no format class (JSON, INI, CSV, XML).
class ResourceTreeMapper {
public:
	// Version of the text layout written into the files (key `format_version`).
	enum {
		TEXT_LAYOUT_VERSION = 1,
	};

	// What one call needs: the mapping and the text layouts. Plain values, copied once per call.
	struct Options {
		String indent = "  "; // JSON and XML indentation; empty writes one line.
		bool enums_as_names = true; // Enum properties as names instead of numbers.
		Ref<Resource> defaults; // Values of the root resource that are equal in this resource are not written.
		bool include_type_marker = false; // The type of the root resource (`$type`, XML attribute `type`).
		bool include_format_version = false; // `$format_version` of the root resource.
		bool sort_keys = false; // Keys of objects, sections and elements in alphabetical order.
		bool full_precision_floats = false; // 32-bit floats of math types and colors with all digits.
		String csv_delimiter = ","; // One character.
		bool csv_headers = true; // CSV header row; without it, the columns are all stored properties in property order.
		bool ini_plain_values = false; // INI values without type syntax (other tools can read them).
		String ini_list_separator = "."; // INI records: `[Items.0]`.
	};

	// Reserved keys and the section of the root. Property names cannot start with `$`, so these never collide with properties.
	static constexpr const char *KEY_TYPE = "$type";
	static constexpr const char *SECTION_ROOT = "root";

	// One INI section: the path (`root`, `root/entries/0`) and its keys.
	typedef Pair<String, Dictionary> Section;

	// Defines the Project Settings `filesystem/resources/text_formats/indent` and `csv_delimiter`. The other text format
	// settings are gone: their values are the defaults of Options.
	static void register_settings();
	// The defaults of Options with the indent and the delimiter of the Project Settings.
	static Options get_default_options();

	// The properties of an object that are written to the text formats (storage usage, without script and path).
	static void get_serialized_properties(const Object *p_object, LocalVector<PropertyInfo> &r_properties);
	// True if an integer property is written as an enum name (enum hint or enum class).
	static bool is_enum_property(const PropertyInfo &p_info);
	// The names and values of an enum property (enum hint or enum class), or false.
	static bool get_enum_values(const PropertyInfo &p_info, Dictionary &r_values);
	// The same values by get_enum_key() of their name, for the cells of a table; empty if the property is no enum.
	static Dictionary get_enum_cell_values(const PropertyInfo &p_info);
	// Lower case without spaces, underscores and dashes: "TWO_HANDED", "TwoHanded" and "Two Handed" are the same enum name.
	static String get_enum_key(const String &p_name);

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

	// The text layouts of the settings files. `write_*` map the resource first; `parse_*` read the text and map it back.
	// `p_type_hint` is the class of the root when the text has no `$type` ("Resource" and empty: the text must name it).

	// JSON: one object; `indent` empty writes one line, the text ends with a line break when indented.
	static Error write_json(const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error);
	static Error parse_json(const String &p_text, const String &p_type_hint, Ref<Resource> &r_resource, String &r_error);

	// INI: `[root]` and one section per nested resource or list element (`[root/entries/0]`), one `key=value` line per value.
	// `Options::ini_plain_values`: values without type syntax.
	static Error write_ini(const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error);
	static Error parse_ini(const String &p_text, const String &p_type_hint, Ref<Resource> &r_resource, String &r_error);
	static Error parse_ini_sections(const String &p_text, LocalVector<Section> &r_sections, String &r_error, int *r_error_line = nullptr);
	// INI text with one Dictionary per section and Godot values (`name="Ann"`), as TextValues and the catalogs use it: the name of a
	// section is one key whatever it holds (`[items/0]`), keys before the first section belong to the section "", repeated sections are
	// merged. On an error, `r_line` is its 1-based line.
	static Error read_ini_values(const String &p_text, Dictionary &r_sections, String &r_error, int &r_line);
	static Error write_ini_values(const Dictionary &p_sections, const Options &p_options, String &r_text, String &r_error);
	// The tree of an INI text, in the layout of encode_resource(), without creating a resource.
	static Error parse_ini_tree(const String &p_text, Dictionary &r_tree, String &r_error);
	// One INI value as text: Godot Variant syntax (strings quoted), or plain text other tools can read; and back (either mode).
	static String ini_value_to_text(const Variant &p_value, bool p_plain);
	static Variant ini_text_to_value(const String &p_text);

	// CSV: a Resource with one typed Array of resources, one row per element. check_csv_list() says why a resource does not fit.
	static Error check_csv_list(const Ref<Resource> &p_resource, String &r_error);
	static Error write_csv(const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error);
	static Error parse_csv(const String &p_text, const String &p_type_hint, const Options &p_options, Ref<Resource> &r_resource, String &r_error);

	// XML: root `<resource>`, one element per key, through the XML module: ERR_UNAVAILABLE without it. An empty indent is the
	// one of the Project Settings.
	static Error write_xml_tree(const Variant &p_values, const String &p_indent, String &r_text, String &r_error);
	static Error read_xml_tree(const String &p_text, Variant &r_values, String &r_error);
	static Error write_xml(const Ref<Resource> &p_resource, const Options &p_options, String &r_text, String &r_error);
	static Error parse_xml(const String &p_text, const String &p_type_hint, Ref<Resource> &r_resource, String &r_error);
};
