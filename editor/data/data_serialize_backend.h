/**************************************************************************/
/*  data_serialize_backend.h                                              */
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

#include "core/io/data_layout.h"
#include "core/io/data_result.h"
#include "core/io/resource.h"
#include "core/variant/variant.h"

// What Serialize As and Deserialize From (#868) ask of the format modules: the formats that are compiled in, their options,
// the files a call writes, and the call itself. It reaches a module only through ClassDB (`<Prefix>Serializer`,
// `<Prefix>Deserializer`, `<Prefix>Options`), so a module that is switched off does not show and the bytes are those of the
// call in code. Static, editor only.
class DataSerializeBackend {
public:
	struct Format {
		String name; // Shown in the menu: `JSON`.
		String prefix; // Class prefix: `JSON` gives `JSONSerializer`.
		String ending; // First file ending without the dot.
		bool has_name = false; // JSON, YAML, TOML, TOON, XML, INI: the name of the list in the file.
		bool has_entry_name = false; // XML: the name of one entry.
		bool flat = false; // CSV and Binary Layout: one file per table.
		bool binary = false; // Binary Layout: takes a `BinaryLayout`, writes no `_data_layout` file.
		bool typed_bytes = false; // Parquet: one file of bytes that holds the names and types itself, never a layout file.
		bool has_layout_file = true; // Not TOON and RON: their modules neither read nor write one. Not Parquet.

		bool has_text() const { return !binary && !typed_bytes; }
	};

	struct PlannedFile {
		String path;
		String content;
		int64_t size = 0;
		int rows = 0; // Records of a data file, columns of a layout file.
		String linked_by; // A flat inner table: `parent = index of its quest`.
		bool is_layout = false;
	};

	// A column of a file that names its columns (Parquet).
	struct FileColumn {
		String name;
		int64_t missing = 0; // Records without a value.
	};

	// The formats whose module is compiled in, always in the order JSON, YAML, TOML, TOON, RON, XML, INI, CSV, Binary Layout, Parquet.
	static const Vector<Format> &get_formats();
	static const Format *find_format(const String &p_name);
	static String get_format_filter(const Format &p_format);
	// True for an ending of the format, upper or lower case; YAML has two (`yaml`, `yml`).
	static bool is_ending_of(const Format &p_format, const String &p_ending);

	// A fresh options object filled from the Project Settings; null if the format has none.
	static Ref<Resource> create_options(const Format &p_format);
	static bool has_property(const Object *p_object, const StringName &p_property);
	static void set_field(const Ref<Resource> &p_options, const StringName &p_property, const Variant &p_value);

	// The text under `Source`: `items.tres · Entries (Array[Item], size 200)`.
	static String describe_source(const String &p_origin, const String &p_member, const Variant &p_value, bool p_with_size = true);
	// The class of the records: the class name of a typed Array, the script class, the engine class.
	static String get_record_class(const Variant &p_value);
	// The default name of a file for a value: the property, the resource file or the node name, lower case.
	static String get_default_name(const String &p_member);

	// The layout of the records the value writes; null if none can be made.
	static Ref<DataLayout> make_layout(const Variant &p_value);
	// The layout a new binary layout is made from: for records, their flat columns as the binary writer sees them
	// (`position.x`, `position.y`), else make_layout().
	static Ref<DataLayout> make_binary_source_layout(const Variant &p_value);
	// The names of the variables of the records (the columns of the layout); empty if there is none.
	static Vector<String> get_variables(const Variant &p_value);
	// The files a write creates, each with its content line and size. ERR_* and a message if the format cannot write the value.
	static Error plan_files(const Format &p_format, const String &p_path, const Variant &p_value, const Ref<Resource> &p_options, const Ref<Resource> &p_binary_layout, bool p_data, bool p_layout, Vector<PlannedFile> &r_files, String &r_message);
	// Writes the files with the same call as in code (`<Prefix>Serializer.try_serialize_to_file`) and, if asked, the layout.
	// True for a file of 0 bytes or only white space, and for a text file whose value is an empty list or mapping, or a
	// mapping of empty lists only (zero records). Deserialize From then says "The file is empty." (#868).
	static bool has_no_records(const Format &p_format, const String &p_path, const Ref<Resource> &p_options);
	// Why a file that exists cannot be written over: it is read-only or in use. Empty if nothing is known against it.
	static String get_write_problem(const String &p_path);
	// The planned files that exist already (Serialize As asks before it writes over them, #868).
	static PackedStringArray get_existing_files(const Vector<PlannedFile> &p_plan);
	static Error write_files(const Format &p_format, const String &p_path, const Variant &p_value, const Ref<Resource> &p_options, const Ref<Resource> &p_binary_layout, bool p_data, bool p_layout, PackedStringArray &r_written, String &r_message);
	// Reads a file into typed values: `p_type` is a typed Array or Dictionary, a class name or a script. The result is the DataResult
	// of `try_deserialize_from_file`; null if the format has no deserializer.
	static Ref<DataResult> read_file(const Format &p_format, const String &p_path, const Variant &p_type, const Ref<Resource> &p_options, const Ref<Resource> &p_binary_layout);
	// The columns a Parquet file names, in the order of the file; empty for another format or a file that cannot be read.
	static Vector<FileColumn> get_file_columns(const Format &p_format, const String &p_path);
	// The plain records of a file (no type), for nodes.
	static Ref<DataResult> read_plain(const Format &p_format, const String &p_path, const Ref<Resource> &p_options);
	// The same from a text instead of a file (text formats only; null for a format of bytes).
	static Ref<DataResult> read_plain_text(const Format &p_format, const String &p_text, const Ref<Resource> &p_options, const Variant &p_type = Variant());

	// The plain values to a text or a file with `<Prefix>Serializer.try_serialize[_to_file]` (text formats only; null for a format of bytes).
	static Ref<DataResult> write_plain_text(const Format &p_format, const Variant &p_values, const Ref<Resource> &p_options);
	static Ref<DataResult> write_plain(const Format &p_format, const String &p_path, const Variant &p_values, const Ref<Resource> &p_options);

	static String human_size(int64_t p_bytes);
};
