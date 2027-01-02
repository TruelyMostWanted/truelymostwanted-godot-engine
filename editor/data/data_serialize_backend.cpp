/**************************************************************************/
/*  data_serialize_backend.cpp                                            */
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

#include "data_serialize_backend.h"

#include "core/config/project_settings.h"
#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "core/string/translation_server.h"
#include "core/templates/hash_set.h"
#include "core/variant/typed_array.h"

#include "modules/modules_enabled.gen.h" // For parquet.

#ifdef MODULE_PARQUET_ENABLED
#include "modules/parquet/parquet_reader.h"
#endif

static Variant _call_static(const StringName &p_class, const StringName &p_method, const Variant **p_args, int p_count, bool *r_ok = nullptr) {
	if (r_ok) {
		*r_ok = false;
	}
	const MethodBind *method = ClassDB::get_method(p_class, p_method);
	if (!method) {
		return Variant();
	}
	Callable::CallError error;
	const Variant result = method->call(nullptr, p_args, p_count, error);
	if (r_ok) {
		*r_ok = error.error == Callable::CallError::CALL_OK;
	}
	return result;
}

const Vector<DataSerializeBackend::Format> &DataSerializeBackend::get_formats() {
	static Vector<Format> formats;
	if (formats.is_empty()) {
		struct Spec {
			const char *name;
			const char *prefix;
			const char *ending;
			bool has_name;
			bool has_entry;
			bool flat;
			bool binary;
			bool typed_bytes;
			bool has_layout_file;
		};
		static const Spec specs[] = {
			{ "JSON", "JSON", "json", true, false, false, false, false, true },
			{ "YAML", "YAML", "yaml", true, false, false, false, false, true },
			{ "TOML", "TOML", "toml", true, false, false, false, false, true },
			{ "TOON", "TOON", "toon", true, false, false, false, false, false },
			{ "RON", "RON", "ron", false, false, false, false, false, false },
			{ "XML", "XML", "xml", true, true, false, false, false, true },
			{ "INI", "INI", "ini", true, false, false, false, false, true },
			{ "CSV", "CSV", "csv", false, false, true, false, false, true },
			{ "Binary Layout", "BinaryRecord", "bin", false, false, true, true, false, true },
			{ "Parquet", "Parquet", "parquet", false, false, false, false, true, false },
		};
		for (const Spec &spec : specs) {
			if (!ClassDB::class_exists(String(spec.prefix) + "Serializer")) {
				continue;
			}
			Format format;
			format.name = spec.name;
			format.prefix = spec.prefix;
			format.ending = spec.ending;
			format.has_name = spec.has_name;
			format.has_entry_name = spec.has_entry;
			format.flat = spec.flat;
			format.binary = spec.binary;
			format.typed_bytes = spec.typed_bytes;
			format.has_layout_file = spec.has_layout_file;
			formats.push_back(format);
		}
	}
	return formats;
}

const DataSerializeBackend::Format *DataSerializeBackend::find_format(const String &p_name) {
	for (const Format &format : get_formats()) {
		if (format.name == p_name) {
			return &format;
		}
	}
	return nullptr;
}

String DataSerializeBackend::get_format_filter(const Format &p_format) {
	return vformat("*.%s ; %s", p_format.ending, p_format.name);
}

bool DataSerializeBackend::is_ending_of(const Format &p_format, const String &p_ending) {
	const String ending = p_ending.to_lower();
	return ending == p_format.ending || (p_format.name == "YAML" && ending == "yml");
}

Ref<Resource> DataSerializeBackend::create_options(const Format &p_format) {
	const String options_class = p_format.prefix + "Options";
	if (!ClassDB::class_exists(options_class)) {
		return Ref<Resource>();
	}
	bool ok = false;
	const Variant created = _call_static(options_class, "create_from_project_settings", nullptr, 0, &ok);
	Ref<Resource> options = created;
	if (options.is_null()) {
		options = ClassDB::instantiate(options_class);
	}
	return options;
}

bool DataSerializeBackend::has_property(const Object *p_object, const StringName &p_property) {
	if (!p_object) {
		return false;
	}
	List<PropertyInfo> properties;
	p_object->get_property_list(&properties);
	for (const PropertyInfo &info : properties) {
		if (info.name == p_property) {
			return true;
		}
	}
	return false;
}

void DataSerializeBackend::set_field(const Ref<Resource> &p_options, const StringName &p_property, const Variant &p_value) {
	if (p_options.is_valid() && has_property(p_options.ptr(), p_property)) {
		p_options->set(p_property, p_value);
	}
}

String DataSerializeBackend::get_record_class(const Variant &p_value) {
	if (p_value.get_type() == Variant::ARRAY) {
		const Array array = p_value;
		if (array.is_typed()) {
			const Ref<Script> script = array.get_typed_script();
			if (script.is_valid() && !script->get_global_name().is_empty()) {
				return script->get_global_name();
			}
			if (array.get_typed_class_name() != StringName()) {
				return array.get_typed_class_name();
			}
		}
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_value;
		if (dictionary.is_typed_value()) {
			const Ref<Script> script = dictionary.get_typed_value_script();
			if (script.is_valid() && !script->get_global_name().is_empty()) {
				return script->get_global_name();
			}
			if (dictionary.get_typed_value_class_name() != StringName()) {
				return dictionary.get_typed_value_class_name();
			}
		}
	} else if (p_value.get_type() == Variant::OBJECT) {
		const Object *object = p_value;
		if (object) {
			const Ref<Script> script = object->get_script();
			if (script.is_valid() && !script->get_global_name().is_empty()) {
				return script->get_global_name();
			}
			return object->get_class();
		}
	}
	return String();
}

String DataSerializeBackend::describe_source(const String &p_origin, const String &p_member, const Variant &p_value, bool p_with_size) {
	String type;
	String size;
	const String record_class = get_record_class(p_value);
	if (p_value.get_type() == Variant::ARRAY) {
		const Array array = p_value;
		type = record_class.is_empty() ? String("Array") : vformat("Array[%s]", record_class);
		size = vformat(", size %d", array.size());
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_value;
		type = record_class.is_empty() ? String("Dictionary") : vformat("Dictionary[..., %s]", record_class);
		size = vformat(", size %d", dictionary.size());
	} else {
		type = record_class;
	}
	String text = p_origin;
	if (!p_member.is_empty()) {
		text += (text.is_empty() ? String() : String(U" · ")) + p_member;
	}
	return vformat("%s (%s%s)", text, type, p_with_size ? size : String());
}

String DataSerializeBackend::get_default_name(const String &p_member) {
	String name = p_member.get_file().get_basename();
	return name.is_empty() ? String("data") : name.to_snake_case();
}

Ref<DataLayout> DataSerializeBackend::make_layout(const Variant &p_value) {
	Ref<DataLayout> layout;
	if (p_value.get_type() == Variant::ARRAY) {
		const Array array = p_value;
		if (array.is_typed() && array.get_typed_builtin() == Variant::OBJECT) {
			// A native class gives a null script Object, which create_from_array() takes for a script.
			const Ref<Script> script = array.get_typed_script();
			layout = DataLayout::create_from_class(script.is_valid() ? Variant(script) : Variant(String(array.get_typed_class_name())));
		} else {
			layout = DataLayout::create_from_array(array);
		}
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		layout = DataLayout::create_from_record(p_value); // A Dictionary is no class: its keys are the columns (#868).
	} else if (p_value.get_type() == Variant::OBJECT) {
		const Object *object = p_value;
		if (object) {
			const Ref<Script> script = object->get_script();
			layout = DataLayout::create_from_class(script.is_valid() ? Variant(script) : Variant(String(object->get_class_name())));
		}
	}
	return layout;
}

Ref<DataLayout> DataSerializeBackend::make_binary_source_layout(const Variant &p_value) {
	// Records hold a Vector2 as a Dictionary of its parts, which no field kind holds; the binary writer flattens the
	// records first (DataMapper.values_to_tables) and finds `position.x`, `position.y`: the layout follows that row (#868 no. 19).
	const Array array = p_value.get_type() == Variant::ARRAY ? Array(p_value) : Array();
	if (array.is_empty() || array[0].get_type() != Variant::DICTIONARY || !DataMapper::get_singleton()) {
		return make_layout(p_value);
	}
	const Dictionary tables = DataMapper::get_singleton()->values_to_tables(array, "records");
	const Array rows = tables.get("records", Array());
	if (rows.is_empty() || rows[0].get_type() != Variant::DICTIONARY) {
		return make_layout(p_value);
	}
	Dictionary first = Dictionary(rows[0]).duplicate();
	first.erase("index"); // Generated by the binary layout itself when lists need it.
	first.erase("parent");
	return DataLayout::create_from_record(first);
}

Vector<String> DataSerializeBackend::get_variables(const Variant &p_value) {
	Vector<String> names;
	const Ref<DataLayout> layout = make_layout(p_value);
	if (layout.is_valid()) {
		const TypedArray<DataLayoutColumn> columns = layout->get_columns();
		for (int i = 0; i < columns.size(); i++) {
			const Ref<DataLayoutColumn> column = columns[i];
			if (column.is_valid()) {
				names.push_back(column->get_name());
			}
		}
	}
	return names;
}

String DataSerializeBackend::human_size(int64_t p_bytes) {
	if (p_bytes < 1024) {
		return vformat("%d B", p_bytes);
	}
	return vformat("%d KiB", MAX(1, (int)((p_bytes + 512) / 1024)));
}

static String _layout_path(const DataSerializeBackend::Format &p_format, const String &p_path, const String &p_table_name = String()) {
	const String base = p_path.get_basename();
	if (p_format.binary) {
		return base + "_binary_layout.tres";
	}
	return base + p_table_name + "_data_layout." + p_path.get_extension();
}

// The class of the records of the inner list `p_variable`, read from the first record that holds a typed Array there.
static String _get_inner_class(const Variant &p_value, const String &p_variable) {
	Array records;
	if (p_value.get_type() == Variant::ARRAY) {
		records = p_value;
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		records = Dictionary(p_value).values();
	}
	for (int i = 0; i < MIN(records.size(), 50); i++) {
		Object *record = records[i];
		if (!record) {
			continue;
		}
		bool valid = false;
		const Variant inner = record->get(p_variable, &valid);
		if (valid) {
			const String found = DataSerializeBackend::get_record_class(inner);
			if (!found.is_empty()) {
				return found;
			}
		}
	}
	return String();
}

// The path of table `data.effects` of a flat write: `<base>.effects.<ending>`, as the serializer names it.
static String _table_path(const String &p_path, const String &p_table) {
	const int dot = p_table.find_char('.');
	if (dot < 0) {
		return p_path;
	}
	return p_path.get_basename() + p_table.substr(dot) + "." + p_path.get_extension();
}

// The layout of the inner table behind `p_segments` (the variable names after the data name) of a flat write: the columns of the
// first inner record found. A Dictionary that holds only objects is a list of records, any other Dictionary is one record.
static Ref<DataLayout> _inner_layout(const Variant &p_value, const Vector<String> &p_segments) {
	Array records;
	if (p_value.get_type() == Variant::ARRAY) {
		records = p_value;
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_value;
		bool only_objects = !dictionary.is_empty();
		for (const Variant &entry : dictionary.values()) {
			only_objects = only_objects && entry.get_type() == Variant::OBJECT;
		}
		if (only_objects) {
			records = dictionary.values();
		} else {
			records.push_back(dictionary);
		}
	} else {
		records.push_back(p_value);
	}
	for (const String &segment : p_segments) {
		Array inner;
		for (const Variant &record : records) {
			Variant found;
			if (record.get_type() == Variant::DICTIONARY) {
				found = Dictionary(record).get(segment, Variant());
			} else if (record.get_type() == Variant::OBJECT) {
				const Object *object = record;
				bool valid = false;
				found = object ? object->get(segment, &valid) : Variant();
			}
			if (found.get_type() == Variant::ARRAY) {
				inner.append_array(found);
			} else if (found.get_type() == Variant::DICTIONARY || found.get_type() == Variant::OBJECT) {
				inner.push_back(found);
			}
		}
		records = inner;
	}
	return records.is_empty() ? Ref<DataLayout>() : DataSerializeBackend::make_layout(records[0]);
}

// The columns of a layout as the records its layout file holds.
static Array _data_serialize_layout_records(const Ref<DataLayout> &p_layout) {
	Array records;
	Ref<DataMapperOptions> mapping;
	mapping.instantiate();
	for (int i = 0; i < p_layout->get_columns().size(); i++) {
		// The key of the type is `type` in a layout file: the loaders of the formats skip `value_type` and lose the type.
		const Dictionary values = DataMapper::get_singleton()->to_values(p_layout->get_columns()[i], mapping);
		Dictionary record;
		for (const Variant &key : values.get_key_list()) {
			record[String(key) == "value_type" ? Variant("type") : key] = values[key];
		}
		records.push_back(record);
	}
	return records;
}

// The size of the text a layout file gets, `p_fallback` when the format cannot write it (#868, #873: every layout row
// was listed with the same 448 B).
static int64_t _layout_text_size(const String &p_serializer, const Ref<DataLayout> &p_layout, int64_t p_fallback) {
	if (p_layout.is_null()) {
		return p_fallback;
	}
	bool ok = false;
	Variant a0 = _data_serialize_layout_records(p_layout), a1 = Ref<Resource>();
	const Variant *argv[2] = { &a0, &a1 };
	const Ref<DataResult> result = _call_static(p_serializer, "try_serialize", argv, 2, &ok);
	return ok && result.is_valid() && result->is_ok() ? int64_t(String(result->get_value()).to_utf8_buffer().size()) : p_fallback;
}

// The size of the file `try_serialize_to_file` writes at p_path, `p_fallback` if it fails. The same call writes to a scratch folder
// under the same file name: the module names the top after the file there too (TOML `[[items]]`, XML `<items>`, a text has
// `records`), and a named entry merges into a copy of the file that exists (#810 S12, playtest bugs 34, 35). A write the module
// refuses there (a named entry into a file whose top is a list) is refused by the plan with the same message.
static Error _written_size(const String &p_serializer, const String &p_path, const Variant &p_value, const Ref<Resource> &p_options, int64_t p_fallback, int64_t &r_size, String &r_message) {
	r_size = p_fallback;
	const String scratch = OS::get_singleton()->get_temp_path().path_join(vformat("godot_serialize_plan_%d", OS::get_singleton()->get_process_id()));
	if (DirAccess::make_dir_recursive_absolute(scratch) != OK) {
		return OK;
	}
	const String path = scratch.path_join(p_path.get_file());
	const String name = p_options.is_valid() && DataSerializeBackend::has_property(p_options.ptr(), "name") ? String(p_options->get("name")) : String();
	if (!name.is_empty() && FileAccess::exists(p_path)) {
		DirAccess::copy_absolute(ProjectSettings::get_singleton()->globalize_path(p_path), path);
	}
	bool ok = false;
	Variant a0 = path, a1 = p_value, a2 = p_options;
	const Variant *argv[3] = { &a0, &a1, &a2 };
	const Ref<DataResult> result = _call_static(p_serializer, "try_serialize_to_file", argv, 3, &ok);
	Error err = OK;
	if (ok && result.is_valid() && !result->is_ok()) {
		err = result->get_error();
		r_message = result->get_error_message().replace(path, p_path);
	} else if (ok && result.is_valid() && FileAccess::exists(path)) {
		r_size = FileAccess::get_size(path);
	}
	for (const String &file : DirAccess::get_files_at(scratch)) {
		DirAccess::remove_absolute(scratch.path_join(file));
	}
	DirAccess::remove_absolute(scratch);
	return err;
}

// A reader of Parquet bytes or, without bytes, of the file; null when the file cannot be opened.
static Ref<RefCounted> _open_parquet(const String &p_path, const PackedByteArray *p_bytes = nullptr) {
#ifdef MODULE_PARQUET_ENABLED
	const Ref<ParquetReader> reader = p_bytes ? ParquetReader::open_bytes(*p_bytes) : ParquetReader::open(p_path); // open_bytes() is C++ only.
	return reader->is_open() ? Ref<RefCounted>(reader) : Ref<RefCounted>();
#else
	return Ref<RefCounted>();
#endif
}

// The `*_data_layout.*` files in the folder of p_path.
static HashSet<String> _layout_files_at(const String &p_path) {
	HashSet<String> files;
	const String dir = p_path.get_base_dir();
	for (const String &file : DirAccess::get_files_at(dir)) {
		if (file.get_basename().ends_with("_data_layout")) {
			files.insert(dir.path_join(file));
		}
	}
	return files;
}

Error DataSerializeBackend::plan_files(const Format &p_format, const String &p_path, const Variant &p_value, const Ref<Resource> &p_options, const Ref<Resource> &p_binary_layout, bool p_data, bool p_layout, Vector<PlannedFile> &r_files, String &r_message) {
	r_files.clear();
	const String serializer = p_format.prefix + "Serializer";
	const Ref<DataLayout> layout = make_layout(p_value);
	const int columns = layout.is_valid() ? layout->get_columns().size() : 0;

	int count = 1;
	if (p_value.get_type() == Variant::ARRAY) {
		count = Array(p_value).size();
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		count = Dictionary(p_value).size();
	}
	const String record_class = get_record_class(p_value);
	if (p_format.typed_bytes) {
		if (!p_data) {
			return OK; // The file holds the types: there is no layout file to write alone.
		}
		bool ok = false;
		Variant args[2] = { p_value, p_options };
		const Variant *argv[2] = { &args[0], &args[1] };
		const Ref<DataResult> result = _call_static(serializer, "try_serialize", argv, 2, &ok);
		if (!ok || result.is_null()) {
			r_message = vformat(TTR("%s cannot write this value."), p_format.name);
			return ERR_UNAVAILABLE;
		}
		if (!result->is_ok()) {
			r_message = result->get_error_message();
			return result->get_error();
		}
		const PackedByteArray bytes = result->get_value();
		PlannedFile file;
		file.path = p_path;
		file.size = bytes.size();
		// Counted in the bytes: a nested object is several columns, a Dictionary has a column for its keys.
		const Ref<RefCounted> reader = _open_parquet(p_path, &bytes);
		if (reader.is_valid()) {
			file.rows = reader->call("get_record_count");
			const int file_columns = Array(reader->call("get_columns")).size();
			file.content = vformat(TTRN("%d record", "%d records", file.rows), file.rows) + ", " + vformat(TTRN("%d column", "%d columns", file_columns), file_columns);
		}
		r_files.push_back(file);
		return OK;
	}
	const String entry = p_value.get_type() == Variant::OBJECT ? String("1 record") : vformat(count == 1 ? "%d entry" : "%d entries", count);

	if (!p_format.flat) {
		if (p_data) {
			bool ok = false;
			Variant args[2] = { p_value, p_options };
			const Variant *argv[2] = { &args[0], &args[1] };
			Ref<DataResult> result = _call_static(serializer, "try_serialize", argv, 2, &ok);
			if (!ok || result.is_null()) {
				r_message = vformat(TTR("%s cannot write this value."), p_format.name);
				return ERR_UNAVAILABLE;
			}
			if (!result->is_ok()) {
				r_message = result->get_error_message();
				return result->get_error();
			}
			PlannedFile file;
			file.path = p_path;
			const String text = result->get_value();
			const Error size_error = _written_size(serializer, p_path, p_value, p_options, text.to_utf8_buffer().size(), file.size, r_message);
			if (size_error != OK) {
				return size_error;
			}
			if (p_format.name == "XML") {
				String root = p_options.is_valid() && has_property(p_options.ptr(), "name") ? String(p_options->get("name")) : String();
				String record = p_options.is_valid() && has_property(p_options.ptr(), "record_name") ? String(p_options->get("record_name")) : String();
				file.content = vformat("<%s> with %s <%s>, %d variables", root.is_empty() ? p_path.get_file().get_basename().capitalize() : root, entry, record.is_empty() ? (record_class.is_empty() ? String("record") : record_class) : record, columns);
			} else {
				file.content = vformat("%s, %d variables", entry, columns);
			}
			r_files.push_back(file);
		}
		if (p_layout && p_format.has_layout_file) {
			PlannedFile file;
			file.path = _layout_path(p_format, p_path);
			file.content = vformat(TTR("%d columns with their types"), columns);
			file.size = 256 + columns * 64;
			if (layout.is_valid()) {
				String ignored; // The layout file is written over whole: no merge to refuse.
				_written_size(serializer, file.path, _data_serialize_layout_records(layout), Ref<Resource>(), file.size, file.size, ignored);
			}
			file.is_layout = true;
			r_files.push_back(file);
		}
		return OK;
	}

	// Flat: one file per table.
	bool ok = false;
	Variant a0 = p_value, a1 = p_options, a2 = p_binary_layout;
	Variant tables_value;
	if (p_format.binary) {
		if (p_binary_layout.is_null()) {
			r_message = TTR("Pick a Binary Layout first.");
			return ERR_UNCONFIGURED;
		}
		const Variant *argv[3] = { &a0, &a2, &a1 };
		tables_value = _call_static(serializer, "try_serialize_tables", argv, 3, &ok);
	} else {
		const Variant *argv[2] = { &a0, &a1 };
		tables_value = _call_static(serializer, "try_serialize_tables", argv, 2, &ok);
	}
	Ref<DataResult> result = tables_value;
	if (!ok || result.is_null()) {
		r_message = vformat(TTR("%s cannot write this value."), p_format.name);
		return ERR_UNAVAILABLE;
	}
	if (!result->is_ok()) {
		r_message = result->get_error_message();
		return result->get_error();
	}
	const Dictionary tables = result->get_value();
	// Every table gets the same layout text (write_files()): one size for every layout row.
	const int64_t layout_size = p_layout && !p_format.binary ? _layout_text_size(serializer, layout, -1) : -1;
	for (const Variant &name : tables.get_key_list()) {
		const String table = name;
		const Variant content = tables[name];
		int64_t size = 0;
		int rows = 0;
		int table_columns = 0;
		if (content.get_type() == Variant::PACKED_BYTE_ARRAY) {
			size = PackedByteArray(content).size();
			rows = count;
			table_columns = columns;
		} else {
			const String text = content;
			size = text.to_utf8_buffer().size();
			const Vector<String> lines = text.split("\n", false);
			rows = MAX(0, lines.size() - 1);
			table_columns = lines.is_empty() ? 0 : lines[0].split(",").size();
		}
		const String table_path = _table_path(p_path, table);
		const bool inner = table.find_char('.') >= 0;
		String header_line;
		if (content.get_type() != Variant::PACKED_BYTE_ARRAY) {
			header_line = String(content).get_slicec('\n', 0).strip_edges();
		}
		const Vector<String> header = header_line.split(",");
		if (p_data) {
			PlannedFile file;
			file.path = table_path;
			file.size = size;
			file.rows = rows;
			String table_class = record_class;
			if (inner) {
				table_class = _get_inner_class(p_value, table.get_slicec('.', table.get_slice_count(".") - 1));
			}
			if (p_format.binary) {
				// `serialize-dialog-binary.png`: "200 records of 193 bytes".
				file.content = vformat(TTR("%d records of %d bytes"), rows, rows > 0 ? int(size / rows) : 0);
			} else {
				// `Quest, with index and reward.* as columns`.
				Vector<String> extras;
				for (const String &column : header) {
					const String column_name = column.strip_edges().trim_prefix("\"").trim_suffix("\"");
					if (column_name == "index" && !inner) {
						extras.push_back(column_name);
					} else if (column_name.contains(".") && !column_name.begins_with("parent")) {
						const String shown = column_name.get_slicec('.', 0) + ".*";
						if (!extras.has(shown)) {
							extras.push_back(shown);
						}
					}
				}
				String text = table_class.is_empty() ? (inner ? table.get_slicec('.', table.get_slice_count(".") - 1).capitalize() : TTR("Records")) : table_class;
				if (!extras.is_empty()) {
					text += TTR(", with ") + String(" and ").join(extras) + TTR(" as columns");
				}
				file.content = text;
			}
			if (inner) {
				for (const String &column : header) {
					const String column_name = column.strip_edges().trim_prefix("\"").trim_suffix("\"");
					if (column_name == "parent" || column_name.begins_with("parent_")) {
						file.linked_by = vformat(TTR("%s = index of its %s"), column_name, record_class.is_empty() ? TTR("parent") : record_class.to_lower());
						break;
					}
				}
			}
			r_files.push_back(file);
		}
		if (p_layout) {
			PlannedFile file;
			file.path = p_format.binary ? _layout_path(p_format, p_path) : table_path.get_basename() + "_data_layout." + table_path.get_extension();
			file.rows = table_columns;
			file.content = p_format.binary && p_binary_layout.is_valid() ? vformat(TTR("%d fields with type and size"), int(p_binary_layout->call("get_field_count"))) : vformat(TTR("columns of %s"), table_path.get_file());
			file.size = layout_size >= 0 ? layout_size : 256 + table_columns * 64;
			file.is_layout = true;
			if (!p_format.binary || r_files.is_empty() || r_files[r_files.size() - 1].path != file.path) {
				r_files.push_back(file);
			}
		}
	}
	return OK;
}

String DataSerializeBackend::get_write_problem(const String &p_path) {
	if (!FileAccess::exists(p_path)) {
		return String();
	}
	if (FileAccess::get_read_only_attribute(p_path)) {
		return vformat(TTR("\"%s\" is read-only, so it was not changed."), p_path);
	}
	// READ_WRITE keeps the content; only a program that locks the file or missing rights refuse it.
	if (FileAccess::open(p_path, FileAccess::READ_WRITE).is_null()) {
		return vformat(TTR("\"%s\" is open in another program or you have no right to write it, so it was not changed."), p_path);
	}
	return String();
}

// The modules write `<file>.tmp` and rename it. A rename that fails is told about the file, not about the helper file.
static String _hide_temp_file(const String &p_message, const Vector<DataSerializeBackend::PlannedFile> &p_plan) {
	for (const DataSerializeBackend::PlannedFile &file : p_plan) {
		if (p_message.contains(file.path + ".tmp")) {
			return vformat(TTR("\"%s\" cannot be written. Another program may have it open, or the folder is missing or read-only."), file.path);
		}
	}
	return p_message;
}

Error DataSerializeBackend::write_files(const Format &p_format, const String &p_path, const Variant &p_value, const Ref<Resource> &p_options, const Ref<Resource> &p_binary_layout, bool p_data, bool p_layout, PackedStringArray &r_written, String &r_message) {
	Vector<PlannedFile> plan;
	const Error plan_error = plan_files(p_format, p_path, p_value, p_options, p_binary_layout, p_data, p_layout, plan, r_message);
	if (plan_error != OK) {
		return plan_error;
	}
	// Asked before the first write, so no file of several is written alone.
	for (const PlannedFile &file : plan) {
		r_message = get_write_problem(file.path);
		if (!r_message.is_empty()) {
			return ERR_FILE_CANT_WRITE;
		}
	}
	const String serializer = p_format.prefix + "Serializer";
	// The modules write a layout file of their own next to the data, named after the entry or the table
	// (`items.Items_data_layout.toml`, `nodes.loose_data_layout.loose_data_layout.csv`): only the planned ones stay (#868).
	const HashSet<String> layouts_before = _layout_files_at(p_path);
	HashSet<String> planned;
	for (const PlannedFile &file : plan) {
		planned.insert(file.path.simplify_path());
	}
	if (p_data) {
		bool ok = false;
		Variant a0 = p_path, a1 = p_value, a2 = p_binary_layout, a3 = p_options;
		Variant result_value;
		if (p_format.binary) {
			const Variant *argv[4] = { &a0, &a1, &a2, &a3 };
			result_value = _call_static(serializer, "try_serialize_to_file", argv, 4, &ok);
		} else {
			const Variant *argv[3] = { &a0, &a1, &a3 };
			result_value = _call_static(serializer, "try_serialize_to_file", argv, 3, &ok);
		}
		Ref<DataResult> result = result_value;
		if (!ok || result.is_null()) {
			r_message = vformat(TTR("%s cannot write this value."), p_format.name);
			return ERR_UNAVAILABLE;
		}
		if (!result->is_ok()) {
			r_message = _hide_temp_file(result->get_error_message(), plan);
			return result->get_error();
		}
	}
	if (p_layout && p_format.has_layout_file) {
		const Ref<DataLayout> layout = make_layout(p_value);
		if (p_format.binary) {
			Ref<Resource> binary = p_binary_layout;
			if (binary.is_null()) {
				r_message = TTR("Pick a Binary Layout first.");
				return ERR_UNCONFIGURED;
			}
			const Error err = ResourceSaver::save(binary, _layout_path(p_format, p_path));
			if (err != OK) {
				r_message = TTR("Cannot save the Binary Layout.");
				return err;
			}
		} else if (layout.is_valid()) {
			// The layout is a list of the columns; the same format writes it, so the module reads it back.
			const Array records = _data_serialize_layout_records(layout);
			const String data_name = p_path.get_file().get_basename();
			for (const PlannedFile &file : plan) {
				if (!file.is_layout) {
					continue;
				}
				// The layout file of an inner table (`data.weapons_data_layout.csv`) holds the columns of that table.
				Array file_records = records;
				const String table = file.path.get_file().get_basename().trim_suffix("_data_layout");
				if (p_format.flat && table.begins_with(data_name + ".")) {
					// The serializer would take the dots of the name for a table name: it gives the text, the file is written here.
					const Ref<DataLayout> inner = _inner_layout(p_value, table.substr(data_name.length() + 1).split("."));
					if (inner.is_valid() && inner->get_columns().size() > 0) {
						bool text_ok = false;
						Variant t0 = _data_serialize_layout_records(inner), t1 = Ref<Resource>();
						const Variant *text_argv[2] = { &t0, &t1 };
						const Ref<DataResult> text = _call_static(serializer, "try_serialize", text_argv, 2, &text_ok);
						if (text_ok && text.is_valid() && text->is_ok()) {
							const Ref<FileAccess> out = FileAccess::open(file.path, FileAccess::WRITE);
							if (out.is_null()) {
								r_message = vformat(TTR("Cannot write \"%s\"."), file.path);
								return FileAccess::get_open_error();
							}
							out->store_string(text->get_value());
							continue;
						}
					}
				}
				bool ok = false;
				Variant a0 = file.path, a1 = file_records, a2 = Ref<Resource>();
				const Variant *argv[3] = { &a0, &a1, &a2 };
				Ref<DataResult> result = _call_static(serializer, "try_serialize_to_file", argv, 3, &ok);
				if (ok && result.is_valid() && !result->is_ok()) {
					r_message = _hide_temp_file(result->get_error_message(), plan);
					return result->get_error();
				}
			}
		}
	}
	for (const String &file : _layout_files_at(p_path)) {
		if (!layouts_before.has(file) && !planned.has(file.simplify_path())) {
			DirAccess::remove_absolute(file);
		}
	}
	for (const PlannedFile &file : plan) {
		r_written.push_back(file.path);
	}
	return OK;
}

Ref<DataResult> DataSerializeBackend::read_file(const Format &p_format, const String &p_path, const Variant &p_type, const Ref<Resource> &p_options, const Ref<Resource> &p_binary_layout) {
	const String deserializer = p_format.prefix + "Deserializer";
	bool ok = false;
	Variant a0 = p_path, a1 = p_type, a2 = p_binary_layout, a3 = p_options;
	Variant value;
	if (p_format.binary) {
		const Variant *argv[4] = { &a0, &a1, &a2, &a3 };
		value = _call_static(deserializer, "try_deserialize_from_file", argv, 4, &ok);
	} else if (ClassDB::get_method(deserializer, "try_deserialize_from_file")) {
		// A file call: CSV finds the inner tables of a nested value next to the file.
		const Variant *argv[3] = { &a0, &a1, &a3 };
		value = _call_static(deserializer, "try_deserialize_from_file", argv, 3, &ok);
	} else {
		// A format without `try_deserialize_from_file`: read the text and use `try_deserialize`.
		Variant text = FileAccess::get_file_as_string(p_path);
		const Variant *argv[3] = { &text, &a1, &a3 };
		value = _call_static(deserializer, "try_deserialize", argv, 3, &ok);
	}
	return ok ? Ref<DataResult>(value) : Ref<DataResult>();
}

bool DataSerializeBackend::has_no_records(const Format &p_format, const String &p_path, const Ref<Resource> &p_options) {
	if (!FileAccess::exists(p_path) || FileAccess::get_size(p_path) == 0) {
		return true;
	}
	if (p_format.binary) {
		return false; // Its records need the BinaryLayout to be read.
	}
	if (p_format.typed_bytes) {
		const Ref<RefCounted> reader = _open_parquet(p_path);
		return reader.is_valid() && int64_t(reader->call("get_record_count")) == 0;
	}
	const String text = FileAccess::get_file_as_string(p_path);
	if (text.strip_edges().is_empty()) {
		return true;
	}
	const Ref<DataResult> result = read_plain_text(p_format, text, p_options);
	if (result.is_null() || !result->is_ok()) {
		return false; // An error is shown by the reader, not as an empty file.
	}
	const Variant value = result->get_value();
	if (value.get_type() == Variant::ARRAY) {
		return Array(value).is_empty();
	}
	if (value.get_type() != Variant::DICTIONARY) {
		return value.get_type() == Variant::NIL;
	}
	const Dictionary mapping = value;
	for (const Variant &key : mapping.get_key_list()) {
		const Variant entry = mapping[key];
		if (entry.get_type() != Variant::ARRAY || !Array(entry).is_empty()) {
			return false;
		}
	}
	return true;
}

PackedStringArray DataSerializeBackend::get_existing_files(const Vector<PlannedFile> &p_plan) {
	PackedStringArray existing;
	for (const PlannedFile &file : p_plan) {
		if (FileAccess::exists(file.path)) {
			existing.push_back(file.path);
		}
	}
	return existing;
}

Vector<DataSerializeBackend::FileColumn> DataSerializeBackend::get_file_columns(const Format &p_format, const String &p_path) {
	Vector<FileColumn> columns;
	const Ref<RefCounted> reader = p_format.typed_bytes ? _open_parquet(p_path) : Ref<RefCounted>();
	if (reader.is_null()) {
		return columns;
	}
	const Array found = reader->call("get_columns");
	for (int i = 0; i < found.size(); i++) {
		const Ref<DataLayoutColumn> entry = found[i];
		FileColumn column;
		column.name = entry->get_name();
		if (entry->get_value_type() != Variant::NIL) { // NIL: a column that cannot be read, the call would print an error.
			column.missing = PackedInt64Array(reader->call("get_missing_records", column.name)).size();
		}
		columns.push_back(column);
	}
	return columns;
}

Ref<DataResult> DataSerializeBackend::read_plain(const Format &p_format, const String &p_path, const Ref<Resource> &p_options) {
	return read_file(p_format, p_path, Variant(), p_options, Ref<Resource>());
}

Ref<DataResult> DataSerializeBackend::write_plain_text(const Format &p_format, const Variant &p_values, const Ref<Resource> &p_options) {
	if (!p_format.has_text()) {
		return Ref<DataResult>();
	}
	bool ok = false;
	Variant values = p_values, options = p_options;
	const Variant *argv[2] = { &values, &options };
	const Variant value = _call_static(p_format.prefix + "Serializer", "try_serialize", argv, 2, &ok);
	return ok ? Ref<DataResult>(value) : Ref<DataResult>();
}

Ref<DataResult> DataSerializeBackend::write_plain(const Format &p_format, const String &p_path, const Variant &p_values, const Ref<Resource> &p_options) {
	if (p_format.binary) {
		return Ref<DataResult>();
	}
	bool ok = false;
	Variant path = p_path, values = p_values, options = p_options;
	const Variant *argv[3] = { &path, &values, &options };
	const Variant value = _call_static(p_format.prefix + "Serializer", "try_serialize_to_file", argv, 3, &ok);
	return ok ? Ref<DataResult>(value) : Ref<DataResult>();
}

Ref<DataResult> DataSerializeBackend::read_plain_text(const Format &p_format, const String &p_text, const Ref<Resource> &p_options, const Variant &p_type) {
	if (!p_format.has_text()) {
		return Ref<DataResult>();
	}
	bool ok = false;
	Variant text = p_text, type = p_type, options = p_options;
	const Variant *argv[3] = { &text, &type, &options };
	const Variant value = _call_static(p_format.prefix + "Deserializer", "try_deserialize", argv, 3, &ok);
	return ok ? Ref<DataResult>(value) : Ref<DataResult>();
}
