/**************************************************************************/
/*  binary_record_deserializer.cpp                                        */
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

#include "binary_record_deserializer.h"

#include "binary_record_reader.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/object/script_language.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "scene/main/load_request_data.h"

namespace {
// What the call asks for: a list of records, a Dictionary keyed by a field, one record, or the flat records.
enum Shape {
	SHAPE_LIST,
	SHAPE_KEYED,
	SHAPE_ONE,
	SHAPE_PLAIN,
};

struct Request {
	Shape shape = SHAPE_PLAIN;
	bool into = false; // A typed target that is filled, not a type that is built.
	Variant type; // The type or the target.
};
} //namespace

static String _deserializer_message(const char *p_call, const Ref<DataResult> &p_result) {
	return vformat("BinaryRecordDeserializer.%s(): %s", p_call, p_result->get_error_message());
}

static Ref<DataResult> _fail(Error p_error, const String &p_message, const String &p_variable = String()) {
	return DataResult::create(Variant(), p_error, p_message, 0, 0, p_variable);
}

static Error _make_request(const Variant &p_type, bool p_into, Request &r_request, String &r_message) {
	r_request.into = p_into;
	r_request.type = p_type;
	switch (p_type.get_type()) {
		case Variant::NIL:
			if (p_into) {
				r_message = "The target is null: there is nothing to fill.";
				return ERR_INVALID_PARAMETER;
			}
			r_request.shape = SHAPE_PLAIN;
			return OK;
		case Variant::INT: {
			const int64_t builtin = p_type;
			if (builtin == Variant::ARRAY) {
				r_request.shape = SHAPE_LIST;
			} else if (builtin == Variant::DICTIONARY) {
				r_request.shape = SHAPE_KEYED;
			} else {
				r_message = "A binary layout file holds records: the type is a class, a typed Array or a typed Dictionary.";
				return ERR_INVALID_PARAMETER;
			}
			return OK;
		}
		case Variant::ARRAY:
			r_request.shape = SHAPE_LIST;
			return OK;
		case Variant::DICTIONARY:
			r_request.shape = SHAPE_KEYED;
			return OK;
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::OBJECT:
			r_request.shape = SHAPE_ONE;
			return OK;
		default:
			r_message = "The type is not a script class, a class name, a typed Array or Dictionary, or a typed target.";
			return ERR_INVALID_PARAMETER;
	}
}

// The names of the inner tables of a layout: `<prefix>.<variable>`, and the lists inside them.
static void _inner_names(const Ref<BinaryLayout> &p_layout, const String &p_prefix, int p_depth, Vector<String> &r_names) {
	if (p_depth > 16) {
		return;
	}
	const Dictionary inner = p_layout->get_inner_layouts();
	for (const Variant &key : inner.get_key_list()) {
		const Ref<BinaryLayout> layout = inner[key];
		if (layout.is_null()) {
			continue;
		}
		const String name = p_prefix + "." + String(key);
		r_names.push_back(name);
		_inner_names(layout, name, p_depth + 1, r_names);
	}
}

static Ref<BinaryLayout> _deserializer_table_layout(const Ref<BinaryLayout> &p_main, const String &p_main_name, const String &p_table) {
	if (p_table == p_main_name) {
		return p_main;
	}
	if (!p_table.begins_with(p_main_name + ".")) {
		return Ref<BinaryLayout>();
	}
	return p_main->find_inner_layout(p_table.substr(p_main_name.length() + 1));
}

// A record as the mapper reads it: the parts of a vector or color as a Dictionary, the presence of an object left out (its
// fields follow with dotted names; no object stays null).
static Dictionary _plain_record(const Dictionary &p_record, const HashMap<String, uint8_t> &p_kinds) {
	Dictionary plain;
	for (const Variant &key : p_record.get_key_list()) {
		const Variant &value = p_record[key];
		const HashMap<String, uint8_t>::ConstIterator kind = p_kinds.find(String(key));
		if (kind == p_kinds.end()) {
			plain[key] = value;
			continue;
		}
		switch (kind->value) {
			case BinaryLayout::FIELD_VECTOR2: {
				const Vector2 v = value;
				Dictionary parts;
				parts["x"] = v.x;
				parts["y"] = v.y;
				plain[key] = parts;
			} break;
			case BinaryLayout::FIELD_VECTOR3: {
				const Vector3 v = value;
				Dictionary parts;
				parts["x"] = v.x;
				parts["y"] = v.y;
				parts["z"] = v.z;
				plain[key] = parts;
			} break;
			case BinaryLayout::FIELD_COLOR: {
				const Color c = value;
				Dictionary parts;
				parts["r"] = c.r;
				parts["g"] = c.g;
				parts["b"] = c.b;
				parts["a"] = c.a;
				plain[key] = parts;
			} break;
			case BinaryLayout::FIELD_OBJECT:
				if (value.get_type() == Variant::NIL) {
					plain[key] = value;
				}
				break;
			default:
				plain[key] = value;
				break;
		}
	}
	return plain;
}

namespace {
// Reads the records of one table as rows, a part per call.
struct RowReader {
	Ref<BinaryRecordReader> reader;
	HashMap<String, uint8_t> kinds;
	bool convert = false; // Else the record of the reader is the row already.

	// `p_plain`: for the mapper (see _plain_record), else as the reader gives them.
	void open(const Ref<BinaryRecordReader> &p_reader, const Ref<BinaryLayout> &p_layout, bool p_plain) {
		reader = p_reader;
		kinds.clear();
		convert = false;
		for (const BinaryLayout::Field &field : p_layout->get_fields()) {
			kinds[String(field.name)] = field.kind;
			convert = convert || (p_plain && (field.kind == BinaryLayout::FIELD_VECTOR2 || field.kind == BinaryLayout::FIELD_VECTOR3 || field.kind == BinaryLayout::FIELD_COLOR || field.kind == BinaryLayout::FIELD_OBJECT));
		}
	}

	Ref<DataResult> read(int p_count, Array &r_rows) {
		const Array batch = reader->read_records(p_count);
		for (int i = 0; i < batch.size(); i++) {
			r_rows.push_back(convert ? _plain_record(batch[i], kinds) : Dictionary(batch[i]));
		}
		return reader->get_result();
	}
};
} //namespace

// All records of a reader as rows.
static Ref<DataResult> _read_rows(const Ref<BinaryRecordReader> &p_reader, const Ref<BinaryLayout> &p_layout, bool p_plain, Array &r_rows) {
	RowReader rows;
	rows.open(p_reader, p_layout, p_plain);
	while (!p_reader->is_eof()) {
		rows.read(1024, r_rows);
	}
	return p_reader->get_result();
}

// The file of an inner table (`items.effects`), next to the main file.
static String _inner_file(const String &p_path, const String &p_name) {
	const String extension = p_path.get_extension();
	return p_path.get_base_dir().path_join(p_name + (extension.is_empty() ? String() : "." + extension));
}

static bool _has_table(const Dictionary &p_tables, const String &p_name) {
	const String wanted = BinaryLayout::normalize_name(p_name);
	for (const Variant &key : p_tables.get_key_list()) {
		if (BinaryLayout::normalize_name(String(key)) == wanted) {
			return true;
		}
	}
	return false;
}

// Whether a record of the layout is a plain value already: no list, no object inside and no name the flat tables reserve.
static bool _is_flat(const Ref<BinaryLayout> &p_layout) {
	if (!p_layout->get_inner_layouts().is_empty()) {
		return false;
	}
	for (const BinaryLayout::Field &field : p_layout->get_fields()) {
		const String name = field.name;
		if (name.contains_char('.') || name.contains_char('\\') || DataMapper::is_reserved_name(name)) {
			return false;
		}
	}
	return true;
}

// The field that is the key of the records, empty for none. `r_generated`: the field `key`, which is no variable of the records.
static Ref<DataResult> _find_key(const Request &p_request, const Ref<BinaryRecordOptions> &p_options, const Ref<BinaryLayout> &p_layout, String &r_key, bool &r_generated) {
	r_key = p_options->get_key();
	r_generated = p_request.shape == SHAPE_KEYED && r_key.is_empty();
	if (r_generated) {
		r_key = "key";
	}
	if (!r_key.is_empty() && p_layout->find_field(r_key) < 0) {
		return _fail(r_generated ? ERR_INVALID_DATA : ERR_INVALID_PARAMETER, vformat("The layout has no field \"%s\" for the key.", r_key), r_key);
	}
	return DataResult::create(Variant(), OK);
}

// Every key once. `r_seen` holds the keys of the rows before.
static Ref<DataResult> _check_keys(const Array &p_rows, const String &p_key, HashSet<String> &r_seen) {
	for (int i = 0; i < p_rows.size() && !p_key.is_empty(); i++) {
		const Dictionary row = p_rows[i];
		if (!row.has(p_key)) {
			// The field name may differ in case from the key.
			continue;
		}
		const String value = String(row[p_key]);
		if (r_seen.has(value)) {
			return _fail(ERR_DUPLICATE_SYMBOL, vformat("The key \"%s\" appears twice in the field \"%s\".", value, p_key), p_key);
		}
		r_seen.insert(value);
	}
	return DataResult::create(Variant(), OK);
}

// The plain records of the rows (table name -> rows): a list, with a key a Dictionary.
static Ref<DataResult> _link_rows(const Dictionary &p_rows, const String &p_main_name, const String &p_key, bool p_generated_key, const Ref<BinaryLayout> &p_layout) {
	const bool is_flat = p_rows.size() == 1 && p_key.is_empty() && _is_flat(p_layout);
	const Variant values = is_flat ? p_rows[p_main_name] : DataMapper::get_singleton()->tables_to_values(p_rows, p_main_name, p_key);
	if (values.get_type() == Variant::NIL) {
		return _fail(p_rows.size() > 1 ? ERR_FILE_NOT_FOUND : ERR_INVALID_DATA, "The tables do not fit together (a missing inner table or a row without a parent).");
	}
	if (p_generated_key) {
		const Dictionary keyed = values;
		for (const Variant &record_key : keyed.get_key_list()) {
			if (keyed[record_key].get_type() == Variant::DICTIONARY) {
				Dictionary record = keyed[record_key];
				record.erase("key");
			}
		}
	}
	return DataResult::create(values, OK);
}

// The plain values of the tables (name -> bytes or rows).
static Ref<DataResult> _values_of(const Dictionary &p_tables, const Request &p_request, const Ref<BinaryRecordOptions> &p_options, const Ref<BinaryLayout> &p_layout) {
	if (p_tables.is_empty()) {
		return _fail(ERR_INVALID_PARAMETER, "There is no table.");
	}
	String main_name;
	for (const Variant &key : p_tables.get_key_list()) {
		const String name = String(key);
		if (main_name.is_empty() || name.length() < main_name.length()) {
			main_name = name;
		}
	}
	for (const Variant &key : p_tables.get_key_list()) {
		if (String(key) != main_name && !String(key).begins_with(main_name + ".")) {
			return _fail(ERR_INVALID_DATA, vformat("The table \"%s\" does not belong to \"%s\": inner tables are named \"%s.<variable>\".", String(key), main_name, main_name));
		}
	}
	// Every inner layout needs its table.
	Vector<String> inner_names;
	_inner_names(p_layout, main_name, 0, inner_names);
	for (const String &name : inner_names) {
		if (!_has_table(p_tables, name)) {
			return _fail(ERR_FILE_NOT_FOUND, vformat("The table \"%s\" is missing: the layout has an inner layout for it.", name));
		}
	}
	const bool typed = p_request.shape != SHAPE_PLAIN;
	PackedStringArray warnings;
	Dictionary rows_by_table;
	for (const Variant &key : p_tables.get_key_list()) {
		const String name = String(key);
		const Ref<BinaryLayout> layout = _deserializer_table_layout(p_layout, main_name, name);
		if (layout.is_null()) {
			return _fail(ERR_INVALID_DATA, vformat("The table \"%s\" has no inner layout in BinaryLayout.inner_layouts.", name));
		}
		const Variant &table = p_tables[key];
		if (table.get_type() == Variant::ARRAY) {
			rows_by_table[name] = table;
			continue;
		}
		if (table.get_type() != Variant::PACKED_BYTE_ARRAY) {
			return _fail(ERR_INVALID_DATA, vformat("The table \"%s\" is neither bytes nor a list of records.", name));
		}
		const Ref<BinaryRecordReader> reader = BinaryRecordReader::open_bytes(table, layout);
		Array rows;
		const Ref<DataResult> result = _read_rows(reader, layout, typed, rows);
		if (!result->is_ok()) {
			return DataResult::create(Variant(), result->get_error(), vformat("Table \"%s\": %s", name, result->get_error_message()), result->get_error_line(), result->get_error_column());
		}
		rows_by_table[name] = rows;
	}
	Array main_rows = rows_by_table[main_name];

	String key;
	bool generated_key = false;
	const Ref<DataResult> key_found = _find_key(p_request, p_options, p_layout, key, generated_key);
	if (!key_found->is_ok()) {
		return key_found;
	}
	HashSet<String> seen;
	const Ref<DataResult> keys_checked = _check_keys(main_rows, key, seen);
	if (!keys_checked->is_ok()) {
		return keys_checked;
	}
	if (p_request.shape == SHAPE_PLAIN) {
		return DataResult::create(main_rows, OK, String(), 0, 0, String(), warnings);
	}
	const Ref<DataResult> linked = _link_rows(rows_by_table, main_name, key, generated_key, p_layout);
	if (!linked->is_ok()) {
		return linked;
	}
	const Variant values = linked->get_value();
	Variant result_value = values;
	switch (p_request.shape) {
		case SHAPE_KEYED:
			break;
		case SHAPE_ONE: {
			const Array list = values.get_type() == Variant::DICTIONARY ? Dictionary(values).values() : Array(values);
			if (list.size() != 1) {
				return _fail(ERR_INVALID_DATA, vformat("The file holds %d records, the type is one record: ask for an Array or a Dictionary.", list.size()));
			}
			result_value = list[0];
		} break;
		default: {
			if (values.get_type() == Variant::DICTIONARY) { // A key was set on a list: keep the order of the records.
				result_value = Dictionary(values).values();
			}
		} break;
	}
	return DataResult::create(result_value, OK, String(), 0, 0, String(), warnings);
}

// Fills an object. When a value does not fit, the variables that were set already get their old values back.
static Ref<DataResult> _fill_object(const Variant &p_values, const Variant &p_target, const Ref<DataMapperOptions> &p_mapping) {
	LocalVector<PropertyInfo> properties;
	LocalVector<Variant> old_values;
	if (const Object *object = p_target.get_validated_object()) {
		DataMapper::get_stored_properties(object, properties);
		for (const PropertyInfo &property : properties) {
			old_values.push_back(object->get(property.name));
		}
	}
	const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values_into(p_values, p_target, p_mapping);
	Object *object = result->is_ok() ? nullptr : p_target.get_validated_object();
	for (uint32_t i = 0; object && i < properties.size(); i++) {
		if (!object->get(properties[i].name).identity_compare(old_values[i])) {
			object->set(properties[i].name, old_values[i]);
		}
	}
	return result;
}

// A mapper call on the values: the type is built, or the target is filled.
static Ref<DataResult> _apply(const Ref<DataResult> &p_values, const Request &p_request, const Ref<BinaryRecordOptions> &p_options) {
	if (!p_values->is_ok()) {
		return p_values;
	}
	DataMapper *mapper = DataMapper::get_singleton();
	Ref<DataResult> converted;
	if (p_request.shape == SHAPE_PLAIN) {
		converted = p_values;
	} else if (p_request.into) {
		if (p_request.type.get_type() == Variant::OBJECT) {
			converted = _fill_object(p_values->get_value(), p_request.type, p_options->get_mapping());
		} else {
			converted = mapper->try_from_values_into(p_values->get_value(), p_request.type, p_options->get_mapping());
		}
		if (converted->is_ok()) {
			converted = DataResult::create(Variant(), OK, String(), 0, 0, String(), converted->get_warnings());
		}
	} else {
		converted = mapper->try_from_values(p_values->get_value(), p_request.type, p_options->get_mapping());
	}
	if (!converted->is_ok()) {
		return DataResult::create(Variant(), converted->get_error(), converted->get_error_message(), converted->get_error_line(), converted->get_error_column(), converted->get_error_variable(), converted->get_warnings());
	}
	PackedStringArray warnings = p_values->get_warnings();
	warnings.append_array(converted->get_warnings());
	return DataResult::create(converted->get_value(), OK, String(), 0, 0, String(), warnings);
}

static Ref<DataResult> _from_bytes(const PackedByteArray &p_bytes, const Variant &p_type, bool p_into, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	if (p_layout.is_null()) {
		return _fail(ERR_INVALID_PARAMETER, "A binary file needs a BinaryLayout: it holds no names and no types.");
	}
	const Ref<BinaryRecordOptions> options = p_options.is_valid() ? p_options : BinaryRecordOptions::get_default();
	Request request;
	String message;
	const Error err = _make_request(p_type, p_into, request, message);
	if (err != OK) {
		return _fail(err, message);
	}
	if (!p_layout->get_inner_layouts().is_empty()) {
		return _fail(ERR_INVALID_PARAMETER, "The layout has inner layouts (a list of objects inside a record): use deserialize_tables_into() or a file call.");
	}
	Dictionary tables;
	tables["data"] = p_bytes;
	return _apply(_values_of(tables, request, options, p_layout), request, options);
}

static Ref<DataResult> _from_file(const String &p_path, const Variant &p_type, bool p_into, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	if (p_layout.is_null()) {
		return _fail(ERR_INVALID_PARAMETER, "A binary file needs a BinaryLayout: it holds no names and no types.");
	}
	const Ref<BinaryRecordOptions> options = p_options.is_valid() ? p_options : BinaryRecordOptions::get_default();
	Request request;
	String message;
	const Error err = _make_request(p_type, p_into, request, message);
	if (err != OK) {
		return _fail(err, message);
	}
	if (!FileAccess::exists(p_path)) {
		return _fail(ERR_FILE_NOT_FOUND, vformat("The file \"%s\" does not exist.", p_path));
	}
	const String base = p_path.get_file().get_basename();
	const bool typed = request.shape != SHAPE_PLAIN;
	Vector<String> names;
	_inner_names(p_layout, base, 0, names);

	// The main file streams through a reader; inner files are read whole.
	Dictionary tables;
	const Ref<BinaryRecordReader> reader = BinaryRecordReader::open(p_path, p_layout);
	Array main_rows;
	const Ref<DataResult> read = _read_rows(reader, p_layout, typed, main_rows);
	if (!read->is_ok()) {
		return DataResult::create(Variant(), read->get_error(), vformat("\"%s\": %s", p_path, read->get_error_message()), read->get_error_line(), read->get_error_column());
	}
	tables[base] = main_rows;
	for (const String &name : names) {
		const String inner_path = _inner_file(p_path, name);
		if (!FileAccess::exists(inner_path)) {
			return _fail(ERR_FILE_NOT_FOUND, vformat("The inner table file \"%s\" is missing.", inner_path));
		}
		const Ref<BinaryLayout> inner_layout = _deserializer_table_layout(p_layout, base, name);
		const Ref<BinaryRecordReader> inner_reader = BinaryRecordReader::open(inner_path, inner_layout);
		Array inner_rows;
		const Ref<DataResult> inner_read = _read_rows(inner_reader, inner_layout, typed, inner_rows);
		if (!inner_read->is_ok()) {
			return DataResult::create(Variant(), inner_read->get_error(), vformat("\"%s\": %s", inner_path, inner_read->get_error_message()), inner_read->get_error_line(), inner_read->get_error_column());
		}
		tables[name] = inner_rows;
	}
	return _apply(_values_of(tables, request, options, p_layout), request, options);
}

static Ref<DataResult> _from_tables(const Dictionary &p_tables, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	if (p_layout.is_null()) {
		return _fail(ERR_INVALID_PARAMETER, "A binary file needs a BinaryLayout: it holds no names and no types.");
	}
	const Ref<BinaryRecordOptions> options = p_options.is_valid() ? p_options : BinaryRecordOptions::get_default();
	Request request;
	String message;
	const Error err = _make_request(p_target, true, request, message);
	if (err != OK) {
		return _fail(err, message);
	}
	return _apply(_values_of(p_tables, request, options, p_layout), request, options);
}

Variant BinaryRecordDeserializer::deserialize(const PackedByteArray &p_bytes, const Variant &p_type, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<DataResult> result = _from_bytes(p_bytes, p_type, false, p_layout, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_deserializer_message("deserialize", result));
		return Variant();
	}
	return result->get_value();
}

Variant BinaryRecordDeserializer::deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<DataResult> result = _from_file(p_path, p_type, false, p_layout, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_deserializer_message("deserialize_from_file", result));
		return Variant();
	}
	return result->get_value();
}

Error BinaryRecordDeserializer::deserialize_into(const PackedByteArray &p_bytes, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<DataResult> result = _from_bytes(p_bytes, p_target, true, p_layout, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_deserializer_message("deserialize_into", result));
	}
	return result->get_error();
}

Error BinaryRecordDeserializer::deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<DataResult> result = _from_file(p_path, p_target, true, p_layout, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_deserializer_message("deserialize_from_file_into", result));
	}
	return result->get_error();
}

Error BinaryRecordDeserializer::deserialize_tables_into(const Dictionary &p_tables, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<DataResult> result = _from_tables(p_tables, p_target, p_layout, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_deserializer_message("deserialize_tables_into", result));
	}
	return result->get_error();
}

Ref<DataResult> BinaryRecordDeserializer::try_deserialize(const PackedByteArray &p_bytes, const Variant &p_type, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	return _from_bytes(p_bytes, p_type, false, p_layout, p_options);
}

Ref<DataResult> BinaryRecordDeserializer::try_deserialize_from_file(const String &p_path, const Variant &p_type, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	return _from_file(p_path, p_type, false, p_layout, p_options);
}

Ref<DataResult> BinaryRecordDeserializer::try_deserialize_into(const PackedByteArray &p_bytes, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	return _from_bytes(p_bytes, p_target, true, p_layout, p_options);
}

Ref<DataResult> BinaryRecordDeserializer::try_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	return _from_file(p_path, p_target, true, p_layout, p_options);
}

Ref<DataResult> BinaryRecordDeserializer::try_deserialize_tables_into(const Dictionary &p_tables, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	return _from_tables(p_tables, p_target, p_layout, p_options);
}

// The type of the elements of a typed container for DataMapper; null when it is not typed.
static Variant _get_element_type(uint32_t p_builtin, const StringName &p_class, const Variant &p_script) {
	if (p_builtin != Variant::OBJECT) {
		return p_builtin == Variant::NIL ? Variant() : Variant(p_builtin);
	}
	// The script is a null Object (not NIL) for a native class.
	const Ref<Script> script = p_script;
	return script.is_valid() ? Variant(script) : Variant(String(p_class));
}

// Nodes and classes with a converter are built on the main thread.
static bool _can_build_on_worker(const Variant &p_type) {
	const Ref<Script> script = p_type;
	const StringName native = script.is_valid() ? script->get_instance_base_type() : StringName(p_type.get_type() == Variant::STRING ? String(p_type) : String());
	return !DataMapper::get_singleton()->has_converter(p_type) && !(ClassDB::class_exists(native) && ClassDB::is_parent_class(native, SNAME("Node")));
}

namespace {
// A load in the background: the worker reads blocks of records, the main thread builds the objects. The files of inner tables
// link to records anywhere in the main file: with them all rows are read first, a part per call.
class BinaryReadFormat : public DataFormat {
	Ref<BinaryLayout> layout;
	Ref<BinaryRecordOptions> options;
	Request request;
	Variant build_type; // Of one record, for a Dictionary target of a Dictionary with one record. Null: plain values.

	// Reading.
	Vector<String> names; // The tables in the order of the files; empty until the first block.
	int table = 0;
	RowReader rows;
	Dictionary table_rows; // Only with inner tables, until they are linked.
	Array linked; // Only with inner tables: all records.
	bool is_linked = false;
	int64_t record_count = 0;
	int64_t next_record = 0;
	String key;
	bool generated_key = false;
	HashSet<String> seen_keys;

	// Building. Objects without a reference count (nodes), freed when the target does not take them.
	bool track_objects = false;
	LocalVector<ObjectID> uncounted;

	static Ref<DataResult> _file_error(const String &p_path, const Ref<DataResult> &p_result) {
		const int record = p_result->get_error_line();
		return DataResult::create(Variant(), p_result->get_error(), vformat("\"%s\": %s%s", p_path, record > 0 ? vformat("Record %d: ", record) : String(), p_result->get_error_message()), record, p_result->get_error_column());
	}

	static Ref<DataResult> _with_record(const Ref<DataResult> &p_result, int p_record) {
		if (p_result->is_ok()) {
			return p_result;
		}
		return DataResult::create(Variant(), p_result->get_error(), vformat("Record %d: %s", p_record, p_result->get_error_message()), p_record, 0, p_result->get_error_variable(), p_result->get_warnings());
	}

	Ref<DataResult> _open_table(const DataJob &p_job) {
		const String &path = p_job.files[table].path;
		const Ref<BinaryLayout> table_layout = _deserializer_table_layout(layout, names[0], names[table]);
		rows.open(BinaryRecordReader::open(path, table_layout), table_layout, true);
		const Ref<DataResult> result = rows.reader->get_result();
		return result->is_ok() ? result : _file_error(path, result);
	}

	Ref<DataResult> _open(const DataJob &p_job) {
		if (layout.is_null()) {
			return _fail(ERR_INVALID_PARAMETER, "A binary file needs a BinaryLayout: it holds no names and no types.");
		}
		String message;
		const Error err = _make_request(p_job.target, true, request, message);
		if (err != OK) {
			return _fail(err, message);
		}
		for (const FileEntry &file : p_job.files) {
			if (!FileAccess::exists(file.path)) {
				return _fail(ERR_FILE_NOT_FOUND, vformat(names.is_empty() ? "The file \"%s\" does not exist." : "The inner table file \"%s\" is missing.", file.path));
			}
			if (names.is_empty()) {
				names.push_back(file.path.get_file().get_basename());
				_inner_names(layout, names[0], 0, names);
			}
		}
		const Ref<DataResult> key_found = _find_key(request, options, layout, key, generated_key);
		if (!key_found->is_ok()) {
			return key_found;
		}
		const Ref<DataResult> result = _open_table(p_job);
		record_count = rows.reader->get_record_count();
		if (result->is_ok() && request.shape == SHAPE_ONE && record_count != 1) {
			return _fail(ERR_INVALID_DATA, vformat("The file holds %d records, the target is one record: use an Array or a Dictionary.", record_count));
		}
		return result;
	}

	// The next rows of the open file, which is closed after its last one.
	Ref<DataResult> _read_part(const DataJob &p_job, uint64_t p_max_bytes, Array &r_rows) {
		const Ref<BinaryLayout> table_layout = _deserializer_table_layout(layout, names[0], names[table]);
		const Ref<DataResult> result = rows.read(int(MAX(int64_t(1), int64_t(p_max_bytes) / table_layout->get_record_size())), r_rows);
		if (!result->is_ok()) {
			return _file_error(p_job.files[table].path, result);
		}
		if (rows.reader->is_eof()) {
			rows.reader->close();
		}
		return result;
	}

	// The records as build_record() takes them: for a Dictionary target every one with its key.
	Array _to_records(const Variant &p_values) const {
		if (p_values.get_type() != Variant::DICTIONARY) {
			return p_values;
		}
		const Dictionary keyed = p_values;
		if (request.shape != SHAPE_KEYED) {
			return keyed.values();
		}
		Array records;
		for (const Variant &record_key : keyed.get_key_list()) {
			Dictionary entry;
			entry[record_key] = keyed[record_key];
			records.push_back(entry);
		}
		return records;
	}

	// Reads a part of the files, links the rows after the last one.
	Ref<DataResult> _read_tables(const DataJob &p_job, uint64_t p_max_bytes) {
		Array part = table_rows.get_or_add(names[table], Array());
		Ref<DataResult> result = _read_part(p_job, p_max_bytes, part);
		if (!result->is_ok() || rows.reader->is_open()) {
			return result;
		}
		if (table + 1 < names.size()) {
			table++;
			return _open_table(p_job);
		}
		result = _check_keys(table_rows[names[0]], key, seen_keys);
		if (result->is_ok()) {
			result = _link_rows(table_rows, names[0], key, generated_key, layout);
		}
		if (result->is_ok()) {
			linked = _to_records(result->get_value());
			is_linked = true;
			table_rows.clear();
		}
		return result;
	}

public:
	virtual Ref<DataResult> read_block(const DataJob &p_job, uint64_t p_max_bytes, DataBlock &r_block, bool &r_last) override {
		if (names.is_empty()) {
			const Ref<DataResult> opened = _open(p_job);
			if (!opened->is_ok()) {
				return opened;
			}
		}
		if (names.size() > 1 && !is_linked) {
			const Ref<DataResult> read = _read_tables(p_job, p_max_bytes);
			return read->is_ok() ? Ref<DataResult>() : read; // No records yet.
		}
		const int64_t record_size = layout->get_record_size();
		r_block.byte_start = next_record * record_size;
		r_block.first_line = int32_t(MIN(next_record + 1, int64_t(INT32_MAX)));
		if (is_linked) {
			const int64_t end = MIN(record_count, next_record + MAX(int64_t(1), int64_t(p_max_bytes) / record_size));
			r_block.records = linked.slice(int(next_record), int(end));
			next_record = end;
		} else {
			Array part;
			Ref<DataResult> result = _read_part(p_job, p_max_bytes, part);
			if (result->is_ok()) {
				result = _check_keys(part, key, seen_keys);
			}
			if (result->is_ok()) {
				Dictionary single;
				single[names[0]] = part;
				result = _link_rows(single, names[0], key, generated_key, layout);
			}
			if (!result->is_ok()) {
				return result;
			}
			r_block.records = _to_records(result->get_value());
			next_record += part.size();
		}
		r_block.byte_end = next_record * record_size;
		r_last = next_record >= record_count;
		return Ref<DataResult>();
	}

	virtual Ref<DataResult> build_record(const DataJob &p_job, const DataBlock &p_block, int p_record, Variant &r_object) override {
		if (build_type.get_type() == Variant::NIL) {
			return DataFormat::build_record(p_job, p_block, p_record, r_object);
		}
		const int record = p_block.first_line + p_record;
		const Ref<DataResult> result = DataMapper::get_singleton()->try_from_values(p_block.records[p_record], build_type, options->get_mapping());
		if (!result->is_ok()) {
			return _with_record(result, record);
		}
		r_object = result->get_value();
		Variant object = r_object;
		if (request.shape == SHAPE_KEYED) {
			const Array values = Dictionary(r_object).values();
			if (values.is_empty()) {
				return _with_record(_fail(ERR_INVALID_DATA, "A value does not fit the type of the target dictionary."), record);
			}
			object = values[0];
		}
		const Object *built = track_objects ? object.get_validated_object() : nullptr;
		if (built && !built->is_ref_counted()) {
			uncounted.push_back(built->get_instance_id());
		}
		return result;
	}

	virtual Ref<DataResult> fill_target(const DataJob &p_job) override {
		const Array built = p_job.built;
		Ref<DataResult> result;
		if (p_job.target.get_type() == Variant::OBJECT) {
			result = _with_record(_fill_object(built[0], p_job.target, options->get_mapping()), 1);
		} else if (p_job.target.get_type() == Variant::DICTIONARY) {
			Dictionary dictionary = p_job.target;
			if (dictionary.is_read_only()) {
				return _fail(ERR_INVALID_PARAMETER, "The target dictionary is read-only.");
			}
			dictionary.clear();
			for (int i = 0; i < built.size(); i++) {
				dictionary.merge(built[i], true); // Built with the types of the target: every entry fits.
			}
		} else {
			result = DataFormat::fill_target(p_job);
		}
		if (result.is_null() || result->is_ok()) {
			uncounted.clear();
		}
		return result;
	}

	BinaryReadFormat(const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options, const Variant &p_build_type, bool p_track_objects) :
			layout(p_layout), options(p_options), build_type(p_build_type), track_objects(p_track_objects) {}

	~BinaryReadFormat() {
		for (const ObjectID &id : uncounted) {
			if (Object *object = ObjectDB::get_instance(id)) {
				memdelete(object);
			}
		}
	}
};
} //namespace

Ref<LoadRequest> BinaryRecordDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<BinaryRecordOptions> options = (p_options.is_valid() ? p_options : BinaryRecordOptions::get_default())->duplicate_for_request();
	// The request keeps its own copy of the layout, with its inner layouts: the caller may change the original at once.
	const Ref<BinaryLayout> layout = p_layout.is_valid() ? p_layout->duplicate_for_request() : Ref<BinaryLayout>();
	Vector<String> paths = { p_path };
	if (layout.is_valid()) {
		Vector<String> inner;
		_inner_names(layout, p_path.get_file().get_basename(), 0, inner);
		for (const String &name : inner) {
			paths.push_back(_inner_file(p_path, name));
		}
	}
	Variant element_type; // An object is filled in the last step, from plain values.
	Variant build_type;
	if (p_target.get_type() == Variant::ARRAY) {
		const Array target = p_target;
		element_type = _get_element_type(target.get_typed_builtin(), target.get_typed_class_name(), target.get_typed_script());
		build_type = element_type;
	} else if (p_target.get_type() == Variant::DICTIONARY) {
		const Dictionary target = p_target;
		element_type = _get_element_type(target.get_typed_value_builtin(), target.get_typed_value_class_name(), target.get_typed_value_script());
		Dictionary prototype;
		prototype.set_typed(target.get_key_type(), target.get_value_type());
		build_type = prototype;
	}
	const bool has_converter = DataMapper::get_singleton()->has_converter(element_type); // It may return an object of the game.
	const bool build_on_worker = options->is_build_on_worker() && _can_build_on_worker(element_type);
	return DataRequests::start_read(memnew(BinaryReadFormat(layout, options, build_type, !has_converter)), paths, p_target, options, Ref<DataLayout>(), build_on_worker);
}

void BinaryRecordDeserializer::_bind_methods() {
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("deserialize", "bytes", "type", "layout", "options"), &BinaryRecordDeserializer::deserialize, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("deserialize_from_file", "path", "type", "layout", "options"), &BinaryRecordDeserializer::deserialize_from_file, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("deserialize_into", "bytes", "target", "layout", "options"), &BinaryRecordDeserializer::deserialize_into, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("deserialize_from_file_into", "path", "target", "layout", "options"), &BinaryRecordDeserializer::deserialize_from_file_into, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("deserialize_tables_into", "tables", "target", "layout", "options"), &BinaryRecordDeserializer::deserialize_tables_into, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("try_deserialize", "bytes", "type", "layout", "options"), &BinaryRecordDeserializer::try_deserialize, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("try_deserialize_from_file", "path", "type", "layout", "options"), &BinaryRecordDeserializer::try_deserialize_from_file, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("try_deserialize_into", "bytes", "target", "layout", "options"), &BinaryRecordDeserializer::try_deserialize_into, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("try_deserialize_from_file_into", "path", "target", "layout", "options"), &BinaryRecordDeserializer::try_deserialize_from_file_into, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("try_deserialize_tables_into", "tables", "target", "layout", "options"), &BinaryRecordDeserializer::try_deserialize_tables_into, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordDeserializer", D_METHOD("request_deserialize_from_file_into", "path", "target", "layout", "options"), &BinaryRecordDeserializer::request_deserialize_from_file_into, DEFVAL(Ref<BinaryRecordOptions>()));
}
