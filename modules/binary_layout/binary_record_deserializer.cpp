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
#include "binary_record_request.h"

#include "core/io/data_mapper.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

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

// All records of a reader as rows. `p_plain`: for the mapper (see _plain_record), else as the reader gives them.
static Ref<DataResult> _read_rows(const Ref<BinaryRecordReader> &p_reader, const Ref<BinaryLayout> &p_layout, bool p_plain, Array &r_rows) {
	HashMap<String, uint8_t> kinds;
	bool has_parts = false; // Else the record of the reader is the plain one already.
	for (const BinaryLayout::Field &field : p_layout->get_fields()) {
		kinds[String(field.name)] = field.kind;
		has_parts = has_parts || field.kind == BinaryLayout::FIELD_VECTOR2 || field.kind == BinaryLayout::FIELD_VECTOR3 || field.kind == BinaryLayout::FIELD_COLOR || field.kind == BinaryLayout::FIELD_OBJECT;
	}
	while (true) {
		const Array batch = p_reader->read_records(1024);
		if (batch.is_empty()) {
			break;
		}
		for (int i = 0; i < batch.size(); i++) {
			r_rows.push_back(p_plain && has_parts ? _plain_record(batch[i], kinds) : Dictionary(batch[i]));
		}
	}
	return p_reader->get_result();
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

	String key = p_options->get_key();
	const bool generated_key = p_request.shape == SHAPE_KEYED && key.is_empty();
	if (generated_key) {
		key = "key";
	}
	if (!key.is_empty()) {
		if (p_layout->find_field(key) < 0) {
			return _fail(generated_key ? ERR_INVALID_DATA : ERR_INVALID_PARAMETER, vformat("The layout has no field \"%s\" for the key.", key), key);
		}
		HashSet<String> seen;
		for (int i = 0; i < main_rows.size(); i++) {
			const Dictionary row = main_rows[i];
			if (!row.has(key)) {
				// The field name may differ in case from the key.
				continue;
			}
			const String value = String(row[key]);
			if (seen.has(value)) {
				return _fail(ERR_DUPLICATE_SYMBOL, vformat("The key \"%s\" appears twice in the field \"%s\".", value, key), key);
			}
			seen.insert(value);
		}
	}
	if (p_request.shape == SHAPE_PLAIN) {
		return DataResult::create(main_rows, OK, String(), 0, 0, String(), warnings);
	}
	const bool is_flat = p_tables.size() == 1 && key.is_empty() && _is_flat(p_layout);
	const Variant values = is_flat ? Variant(main_rows) : DataMapper::get_singleton()->tables_to_values(rows_by_table, main_name, key);
	if (values.get_type() == Variant::NIL) {
		return _fail(p_tables.size() > 1 ? ERR_FILE_NOT_FOUND : ERR_INVALID_DATA, "The tables do not fit together (a missing inner table or a row without a parent).");
	}
	Variant result_value = values;
	switch (p_request.shape) {
		case SHAPE_KEYED: {
			if (generated_key) {
				const Dictionary keyed = values;
				for (const Variant &record_key : keyed.get_key_list()) {
					if (keyed[record_key].get_type() == Variant::DICTIONARY) {
						Dictionary record = keyed[record_key];
						record.erase("key");
					}
				}
			}
		} break;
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
		converted = mapper->try_from_values_into(p_values->get_value(), p_request.type, p_options->get_mapping());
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
	const String directory = p_path.get_base_dir();
	const String extension = p_path.get_extension();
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
		const String inner_path = (directory.is_empty() ? String() : directory + "/") + name + (extension.is_empty() ? String() : "." + extension);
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

namespace {
// The file is read and parsed on the worker; objects are built on the main thread unless `build_on_worker` is set and the
// target is no Node.
class DeserializeWork : public BinaryRecordRequestWork {
	String path;
	Variant target;
	Ref<BinaryLayout> layout;
	Ref<BinaryRecordOptions> options;

public:
	virtual bool run_worker() override {
		result = _from_file(path, target, true, layout, options);
		return false;
	}
	DeserializeWork(const String &p_path, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) :
			path(p_path), target(p_target), layout(p_layout), options(p_options) {}
};
} //namespace

Ref<LoadRequest> BinaryRecordDeserializer::request_deserialize_from_file_into(const String &p_path, const Variant &p_target, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<BinaryRecordOptions> options = (p_options.is_valid() ? p_options : BinaryRecordOptions::get_default())->duplicate_for_request();
	// The request keeps its own copy of the layout, with its inner layouts: the caller may change the original at once.
	const Ref<BinaryLayout> layout = p_layout.is_valid() ? p_layout->duplicate_for_request() : Ref<BinaryLayout>();
	// A Node, or a script object, is filled on the main thread; a typed Array or Dictionary may be filled on the worker.
	const bool worker = options->is_build_on_worker() && (p_target.get_type() == Variant::ARRAY || p_target.get_type() == Variant::DICTIONARY);
	return BinaryRecordRequest::start(p_path, memnew(DeserializeWork(p_path, p_target, layout, options)), worker);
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
