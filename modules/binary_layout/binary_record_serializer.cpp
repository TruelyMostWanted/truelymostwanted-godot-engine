/**************************************************************************/
/*  binary_record_serializer.cpp                                          */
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

#include "binary_record_serializer.h"

#include "binary_record_request.h"
#include "binary_record_writer.h"

#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/pair.h"

static String _serializer_message(const char *p_call, const Ref<DataResult> &p_result) {
	return vformat("BinaryRecordSerializer.%s(): %s", p_call, p_result->get_error_message());
}

// The names of one record, flattened as the tables do (`reward.gold`), against the names the flat tables reserve.
static bool _find_reserved(const Variant &p_record, const String &p_prefix, String &r_variable) {
	if (p_record.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary record = p_record;
	for (const Variant &key : record.get_key_list()) {
		const String name = String(key);
		if (DataMapper::is_reserved_name(name)) {
			r_variable = p_prefix + name;
			return true;
		}
		const Variant &value = record[key];
		if (value.get_type() == Variant::DICTIONARY && _find_reserved(value, p_prefix + name + ".", r_variable)) {
			return true;
		}
		if (value.get_type() == Variant::ARRAY) {
			const Array list = value;
			for (int i = 0; i < list.size(); i++) {
				if (_find_reserved(list[i], p_prefix + name + "[" + itos(i) + "].", r_variable)) {
					return true;
				}
			}
		}
	}
	return false;
}

static void _rename_column(Variant &r_rows, const String &p_from, const String &p_to) {
	Array rows = r_rows;
	for (int i = 0; i < rows.size(); i++) {
		const Dictionary row = rows[i];
		Dictionary renamed;
		for (const Variant &key : row.get_key_list()) {
			renamed[String(key) == p_from ? Variant(p_to) : key] = row[key];
		}
		rows[i] = renamed;
	}
}

// The layout of a table: the main layout, or the inner layout of a list (`data.effects` -> `effects`).
static Ref<BinaryLayout> _serializer_table_layout(const Ref<BinaryLayout> &p_main, const String &p_main_name, const String &p_table) {
	if (p_table == p_main_name) {
		return p_main;
	}
	if (!p_table.begins_with(p_main_name + ".")) {
		return Ref<BinaryLayout>();
	}
	return p_main->find_inner_layout(p_table.substr(p_main_name.length() + 1));
}

// A list of objects that no record holds still has its table: an empty file, so that reading finds all files.
static void _add_missing_tables(const Ref<BinaryLayout> &p_layout, const String &p_table, Dictionary &r_tables, int p_depth) {
	if (p_depth > 16) {
		return;
	}
	const Dictionary inner = p_layout->get_inner_layouts();
	for (const Variant &key : inner.get_key_list()) {
		const String name = p_table + "." + String(key);
		const String wanted = BinaryLayout::normalize_name(name);
		bool found = false;
		for (const Variant &table : r_tables.get_key_list()) {
			if (BinaryLayout::normalize_name(String(table)) == wanted) {
				found = true;
				break;
			}
		}
		if (!found) {
			r_tables[name] = Array();
		}
		_add_missing_tables(inner[key], name, r_tables, p_depth + 1);
	}
}

namespace {
// How the cells of the flat rows of one table become the values of the fields.
struct TablePlan {
	struct Source {
		String direct; // The column of the same name.
		String parts[4]; // `x`, `y`, `z`, `w` or `r`, `g`, `b`, `a`.
		LocalVector<String> members; // The columns below an object.
	};
	LocalVector<Source> sources;
	bool all_direct = false; // Every column is a field and every field a column: the row is the record.
};
} //namespace

static int _part_count(BinaryLayout::FieldKind p_kind) {
	switch (p_kind) {
		case BinaryLayout::FIELD_VECTOR2:
			return 2;
		case BinaryLayout::FIELD_VECTOR3:
			return 3;
		case BinaryLayout::FIELD_COLOR:
			return 4;
		default:
			return 0;
	}
}

static void _make_plan(const Ref<BinaryLayout> &p_layout, const Dictionary &p_first_row, const String &p_table, TablePlan &r_plan, PackedStringArray &r_warnings) {
	HashMap<String, String> by_name;
	for (const Variant &key : p_first_row.get_key_list()) {
		by_name[BinaryLayout::normalize_name(String(key))] = String(key);
	}
	HashSet<String> consumed;
	const LocalVector<BinaryLayout::Field> &fields = p_layout->get_fields();
	r_plan.sources.resize(fields.size());
	for (uint32_t i = 0; i < fields.size(); i++) {
		const BinaryLayout::Field &field = fields[i];
		const String name = BinaryLayout::normalize_name(String(field.name));
		TablePlan::Source &source = r_plan.sources[i];
		const HashMap<String, String>::ConstIterator direct = by_name.find(name);
		if (direct != by_name.end()) {
			source.direct = direct->value;
			consumed.insert(direct->value);
		}
		const int parts = _part_count(BinaryLayout::FieldKind(field.kind));
		if (parts > 0 && source.direct.is_empty()) {
			static const char *vector_axes[4] = { "x", "y", "z", "w" };
			static const char *color_axes[4] = { "r", "g", "b", "a" };
			bool all = true;
			String found[4];
			for (int part = 0; part < parts; part++) {
				const HashMap<String, String>::ConstIterator it = by_name.find(name + "." + (field.kind == BinaryLayout::FIELD_COLOR ? color_axes[part] : vector_axes[part]));
				if (it == by_name.end()) {
					all = false;
					break;
				}
				found[part] = it->value;
			}
			if (all) {
				for (int part = 0; part < parts; part++) {
					source.parts[part] = found[part];
					consumed.insert(found[part]);
				}
			}
		}
		if (field.kind == BinaryLayout::FIELD_OBJECT) {
			for (const KeyValue<String, String> &entry : by_name) {
				if (entry.key.begins_with(name + ".")) {
					source.members.push_back(entry.value);
				}
			}
		}
	}
	r_plan.all_direct = consumed.size() == fields.size();
	for (uint32_t i = 0; i < fields.size() && r_plan.all_direct; i++) {
		r_plan.all_direct = fields[i].kind != BinaryLayout::FIELD_OBJECT && !r_plan.sources[i].direct.is_empty();
	}
	for (const Variant &key : p_first_row.get_key_list()) {
		if (!consumed.has(String(key))) {
			r_plan.all_direct = false;
			r_warnings.push_back(vformat("Table \"%s\": the column \"%s\" has no field in the layout; it is not written.", p_table, String(key)));
		}
	}
}

static bool _number(const Variant &p_value, double &r_number) {
	if (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT) {
		r_number = p_value;
		return true;
	}
	return false;
}

// One flat row as the record the writer takes: the field names as keys, the parts of a vector or color joined, the presence of
// an object, and the `index` of a row that owns lists.
static Dictionary _prepare_row(const Ref<BinaryLayout> &p_layout, const TablePlan &p_plan, const Dictionary &p_row, int p_ordinal) {
	const LocalVector<BinaryLayout::Field> &fields = p_layout->get_fields();
	Dictionary record;
	for (uint32_t i = 0; i < fields.size(); i++) {
		const BinaryLayout::Field &field = fields[i];
		const TablePlan::Source &source = p_plan.sources[i];
		if (field.kind == BinaryLayout::FIELD_OBJECT) {
			// The object is there if one of its fields has a value. A null object has `null` in its own column and in all of them.
			bool present = false;
			for (const String &member : source.members) {
				if (p_row[member].get_type() != Variant::NIL) {
					present = true;
					break;
				}
			}
			if (source.members.is_empty() && !source.direct.is_empty()) {
				const Variant &value = p_row[source.direct];
				present = value.get_type() != Variant::NIL && !(value.get_type() == Variant::BOOL && !bool(value));
			}
			record[String(field.name)] = present;
			continue;
		}
		if (!source.direct.is_empty()) {
			record[String(field.name)] = p_row[source.direct];
			continue;
		}
		const int parts = _part_count(BinaryLayout::FieldKind(field.kind));
		if (parts > 0 && !source.parts[0].is_empty()) {
			double values[4] = { 0, 0, 0, 0 };
			bool all = true;
			for (int part = 0; part < parts && all; part++) {
				all = _number(p_row[source.parts[part]], values[part]);
			}
			if (all) {
				if (field.kind == BinaryLayout::FIELD_VECTOR2) {
					record[String(field.name)] = Vector2(values[0], values[1]);
				} else if (field.kind == BinaryLayout::FIELD_VECTOR3) {
					record[String(field.name)] = Vector3(values[0], values[1], values[2]);
				} else {
					record[String(field.name)] = Color(values[0], values[1], values[2], values[3]);
				}
			}
			continue;
		}
		if (BinaryLayout::normalize_name(String(field.name)) == "index") {
			record[String(field.name)] = p_ordinal;
		}
	}
	return record;
}

Ref<DataResult> BinaryRecordSerializer::make_tables(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options, const String &p_main) {
	if (p_layout.is_null()) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "A binary file needs a BinaryLayout: it holds no names and no types.");
	}
	const Ref<BinaryRecordOptions> options = p_options.is_valid() ? p_options : BinaryRecordOptions::get_default();
	DataMapper *mapper = DataMapper::get_singleton();
	DataMapper::Settings settings;
	const Ref<DataMapperOptions> mapping = options->get_mapping();
	// A binary file always holds enum numbers and the parts of a color, and no names: only the selection counts.
	settings.enum_form = DataMapperOptions::ENUM_FORM_NUMBER;
	settings.color_form = DataMapperOptions::COLOR_FORM_PARTS;
	settings.name_case = DataMapperOptions::NAME_CASE_SNAKE;
	settings.selection = mapping->get_selection().ptr();
	settings.text = true;

	// The records: a list, a keyed Dictionary (every value a record) or one record.
	Array source;
	Array keys;
	bool keyed = false;
	if (p_value.get_type() == Variant::ARRAY) {
		source = p_value;
	} else if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary dictionary = p_value;
		keyed = !dictionary.is_empty();
		for (const Variant &key : dictionary.get_key_list()) {
			const Variant::Type type = dictionary[key].get_type();
			if (type != Variant::DICTIONARY && type != Variant::OBJECT) {
				keyed = false;
			}
		}
		if (keyed) {
			for (const Variant &key : dictionary.get_key_list()) {
				keys.push_back(key);
				source.push_back(dictionary[key]);
			}
		} else {
			source.push_back(p_value);
		}
	} else if (p_value.get_type() == Variant::OBJECT) {
		source.push_back(p_value);
	} else {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "A binary layout file holds a list of records, a Dictionary of records or one record.");
	}

	PackedStringArray warnings;
	Array rows;
	for (int i = 0; i < source.size(); i++) {
		Ref<DataResult> result;
		result.instantiate();
		const Variant plain = mapper->value_to_plain(source[i], PropertyInfo(), settings, "[" + itos(i) + "]", result.ptr());
		if (!result->is_ok()) {
			return DataResult::create(Variant(), result->get_error(), result->get_error_message(), 0, 0, result->get_error_variable(), result->get_warnings());
		}
		warnings.append_array(result->get_warnings());
		rows.push_back(plain);
	}

	String key = options->get_key();
	String generated_key;
	if (keyed) {
		if (key.is_empty()) {
			generated_key = GENERATED_KEY;
			key = GENERATED_KEY;
			if (p_layout->find_field("key") < 0) {
				return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The value is a Dictionary of records: the layout needs a field \"key\" for the keys (or set BinaryRecordOptions.key).", 0, 0, "key");
			}
		}
		for (int i = 0; i < rows.size(); i++) {
			Dictionary record;
			if (rows[i].get_type() == Variant::DICTIONARY) {
				record = Dictionary(rows[i]).duplicate();
			} else {
				record["value"] = rows[i];
			}
			if (!record.has(key)) {
				Dictionary with_key;
				with_key[key] = keys[i];
				for (const Variant &name : record.get_key_list()) {
					with_key[name] = record[name];
				}
				record = with_key;
			}
			rows[i] = record;
		}
	}
	for (int i = 0; i < rows.size(); i++) {
		String variable;
		if (_find_reserved(rows[i], "", variable)) {
			return DataResult::create(Variant(), ERR_DUPLICATE_SYMBOL, vformat("The variable \"%s\" collides with a generated field (key, index, parent, value).", variable), 0, 0, variable);
		}
	}
	if (!key.is_empty()) {
		if (generated_key.is_empty() && p_layout->find_field(key) < 0) {
			return DataResult::create(Variant(), ERR_INVALID_PARAMETER, vformat("The key \"%s\" names no field of the layout.", key), 0, 0, key);
		}
		if (!rows.is_empty()) {
			const Variant &first = rows[0];
			if (first.get_type() != Variant::DICTIONARY || !Dictionary(first).has(key)) {
				return DataResult::create(Variant(), ERR_INVALID_PARAMETER, vformat("The key \"%s\" names no variable of the records.", key), 0, 0, key);
			}
		}
	}

	Dictionary tables = mapper->values_to_tables(rows, p_main, key);
	if (tables.is_empty()) {
		return DataResult::create(Variant(), ERR_INVALID_DATA, "The values do not fit flat tables.");
	}
	if (!generated_key.is_empty()) {
		Variant main_rows = tables[p_main];
		_rename_column(main_rows, generated_key, "key");
	}
	_add_missing_tables(p_layout, p_main, tables, 0);

	// The bytes of every table.
	Dictionary bytes;
	for (const Variant &name : tables.get_key_list()) {
		const String table_name = String(name);
		const Ref<BinaryLayout> layout = _serializer_table_layout(p_layout, p_main, table_name);
		if (layout.is_null()) {
			return DataResult::create(Variant(), ERR_INVALID_PARAMETER, vformat("BinaryLayout.inner_layouts has no layout for the list \"%s\".", table_name.substr(p_main.length() + 1)), 0, 0, table_name.substr(p_main.length() + 1));
		}
		const Array table_rows = tables[name];
		TablePlan plan;
		if (!table_rows.is_empty()) {
			_make_plan(layout, table_rows[0], table_name, plan, warnings);
		}
		Ref<BinaryRecordWriter> writer = BinaryRecordWriter::open_bytes(layout);
		for (int i = 0; i < table_rows.size() && writer->get_result()->is_ok(); i++) {
			writer->write_record(plan.all_direct ? table_rows[i] : Variant(_prepare_row(layout, plan, table_rows[i], i)));
		}
		writer->close();
		const Ref<DataResult> written = writer->get_result();
		if (!written->is_ok()) {
			return DataResult::create(Variant(), written->get_error(), vformat("Table \"%s\": %s", table_name, written->get_error_message()), 0, 0, written->get_error_variable(), warnings);
		}
		for (const String &warning : written->get_warnings()) {
			warnings.push_back(vformat("Table \"%s\": %s", table_name, warning));
		}
		bytes[name] = writer->get_bytes();
	}
	return DataResult::create(bytes, OK, String(), 0, 0, String(), warnings);
}

// The file of a table: the main table is named after the file; `data.effects` becomes `<base>.effects`.
static String _get_table_path(const String &p_path, const String &p_table) {
	const String base = p_path.get_file().get_basename();
	const String directory = p_path.get_base_dir();
	const String extension = p_path.get_extension();
	const int dot = p_table.find_char('.');
	const String table = dot < 0 ? base : base + p_table.substr(dot);
	return (directory.is_empty() ? String() : directory + "/") + table + (extension.is_empty() ? String() : "." + extension);
}

Error BinaryRecordSerializer::write_files(const String &p_path, const Dictionary &p_tables, String &r_message) {
	Vector<Pair<String, String>> files; // temp path, final path
	Error err = OK;
	for (const Variant &name : p_tables.get_key_list()) {
		const String final_path = _get_table_path(p_path, String(name));
		const String temp_path = final_path + ".tmp";
		Ref<FileAccess> file = FileAccess::open(temp_path, FileAccess::WRITE, &err);
		if (file.is_null()) {
			r_message = vformat("Cannot open \"%s\" for writing.", temp_path);
			err = err == OK ? ERR_FILE_CANT_WRITE : err;
			break;
		}
		files.push_back(Pair<String, String>(temp_path, final_path));
		const PackedByteArray content = p_tables[name];
		if (content.size() > 0) {
			file->store_buffer(content.ptr(), content.size());
		}
		file->flush();
		const Error file_error = file->get_error();
		if (file_error != OK && file_error != ERR_FILE_EOF) {
			r_message = vformat("Cannot write \"%s\".", temp_path);
			err = ERR_FILE_CANT_WRITE;
			break;
		}
		err = OK;
	}
	if (err == OK) {
		for (const Pair<String, String> &file : files) {
			Ref<DirAccess> dir = DirAccess::create_for_path(file.second);
			if (dir.is_null() || dir->rename(file.first, file.second) != OK) {
				r_message = vformat("Cannot rename \"%s\" to \"%s\".", file.first, file.second);
				err = ERR_FILE_CANT_WRITE;
				break;
			}
		}
	}
	if (err != OK) {
		for (const Pair<String, String> &file : files) {
			DirAccess::remove_absolute(file.first);
		}
	}
	return err;
}

static Ref<DataResult> _to_bytes(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<DataResult> tables = BinaryRecordSerializer::make_tables(p_value, p_layout, p_options, BinaryRecordSerializer::MAIN_TABLE);
	if (!tables->is_ok()) {
		return tables;
	}
	const Dictionary bytes = tables->get_value();
	if (bytes.size() != 1) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The layout or the value has inner tables (a list of objects inside a record): use serialize_tables() or serialize_to_file().");
	}
	return DataResult::create(bytes[bytes.get_key_list()[0]], OK, String(), 0, 0, String(), tables->get_warnings());
}

static Ref<DataResult> _to_file(const String &p_path, const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const String base = p_path.get_file().get_basename();
	const Ref<DataResult> tables = BinaryRecordSerializer::make_tables(p_value, p_layout, p_options, base.is_empty() ? String(BinaryRecordSerializer::MAIN_TABLE) : base);
	if (!tables->is_ok()) {
		return tables;
	}
	String message;
	const Error err = BinaryRecordSerializer::write_files(p_path, tables->get_value(), message);
	if (err != OK) {
		return DataResult::create(Variant(), err, message);
	}
	return DataResult::create(Variant(), OK, String(), 0, 0, String(), tables->get_warnings());
}

PackedByteArray BinaryRecordSerializer::serialize(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<DataResult> result = _to_bytes(p_value, p_layout, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_serializer_message("serialize", result));
		return PackedByteArray();
	}
	return result->get_value();
}

Error BinaryRecordSerializer::serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<DataResult> result = _to_file(p_path, p_value, p_layout, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_serializer_message("serialize_to_file", result));
	}
	return result->get_error();
}

Dictionary BinaryRecordSerializer::serialize_tables(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<DataResult> result = make_tables(p_value, p_layout, p_options, MAIN_TABLE);
	if (!result->is_ok()) {
		ERR_PRINT(_serializer_message("serialize_tables", result));
		return Dictionary();
	}
	return result->get_value();
}

Ref<DataResult> BinaryRecordSerializer::try_serialize(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	return _to_bytes(p_value, p_layout, p_options);
}

Ref<DataResult> BinaryRecordSerializer::try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	return _to_file(p_path, p_value, p_layout, p_options);
}

Ref<DataResult> BinaryRecordSerializer::try_serialize_tables(const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	return make_tables(p_value, p_layout, p_options, MAIN_TABLE);
}

namespace {
// The values become bytes on the calling thread (objects, scripts); the files are written on the worker.
class SerializeWork : public BinaryRecordRequestWork {
	String path;
	Dictionary tables;

public:
	virtual bool run_worker() override {
		if (result.is_valid()) {
			return false;
		}
		String message;
		const Error err = BinaryRecordSerializer::write_files(path, tables, message);
		for (const Variant &name : tables.get_key_list()) {
			BinaryRecordWriter::end_background_save(_get_table_path(path, String(name)));
		}
		if (err != OK) {
			result = DataResult::create(Variant(), err, vformat("BinaryRecordSerializer.request_serialize_to_file(): %s", message));
		} else {
			result = DataResult::create(Variant(), OK);
		}
		return false;
	}
	SerializeWork(const String &p_path, const Dictionary &p_tables, const Ref<DataResult> &p_failed = Ref<DataResult>()) :
			path(p_path), tables(p_tables) {
		result = p_failed;
		// Marked on the calling thread, before the worker starts (#2217). A failed request has no tables.
		for (const Variant &name : tables.get_key_list()) {
			BinaryRecordWriter::begin_background_save(_get_table_path(path, String(name)));
		}
	}
};
} //namespace

Ref<LoadRequest> BinaryRecordSerializer::request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<BinaryLayout> &p_layout, const Ref<BinaryRecordOptions> &p_options) {
	const Ref<BinaryRecordOptions> options = p_options.is_valid() ? p_options->duplicate_for_request() : BinaryRecordOptions::get_default()->duplicate_for_request();
	const String base = p_path.get_file().get_basename();
	const Ref<DataResult> tables = make_tables(p_value, p_layout, options, base.is_empty() ? String(MAIN_TABLE) : base);
	if (!tables->is_ok()) {
		ERR_PRINT(_serializer_message("request_serialize_to_file", tables));
		return BinaryRecordRequest::start(p_path, memnew(SerializeWork(String(), Dictionary(), tables)), false);
	}
	return BinaryRecordRequest::start(p_path, memnew(SerializeWork(p_path, tables->get_value())), true);
}

void BinaryRecordSerializer::_bind_methods() {
	ClassDB::bind_static_method("BinaryRecordSerializer", D_METHOD("serialize", "value", "layout", "options"), &BinaryRecordSerializer::serialize, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordSerializer", D_METHOD("serialize_to_file", "path", "value", "layout", "options"), &BinaryRecordSerializer::serialize_to_file, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordSerializer", D_METHOD("serialize_tables", "value", "layout", "options"), &BinaryRecordSerializer::serialize_tables, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordSerializer", D_METHOD("try_serialize", "value", "layout", "options"), &BinaryRecordSerializer::try_serialize, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordSerializer", D_METHOD("try_serialize_to_file", "path", "value", "layout", "options"), &BinaryRecordSerializer::try_serialize_to_file, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordSerializer", D_METHOD("try_serialize_tables", "value", "layout", "options"), &BinaryRecordSerializer::try_serialize_tables, DEFVAL(Ref<BinaryRecordOptions>()));
	ClassDB::bind_static_method("BinaryRecordSerializer", D_METHOD("request_serialize_to_file", "path", "value", "layout", "options"), &BinaryRecordSerializer::request_serialize_to_file, DEFVAL(Ref<BinaryRecordOptions>()));
}
