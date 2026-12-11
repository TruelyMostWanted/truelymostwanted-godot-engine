/**************************************************************************/
/*  csv_serializer.cpp                                                    */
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

#include "csv_serializer.h"

#include "csv_request.h"
#include "csv_writer.h"

#include "core/io/data_mapper.h"
#include "core/io/dir_access.h"
#include "core/object/class_db.h"

static String _serializer_message(const char *p_call, const Ref<DataResult> &p_result) {
	return vformat("CSVSerializer.%s(): %s", p_call, p_result->get_error_message());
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
		if (_find_reserved(value, p_prefix + name + ".", r_variable)) {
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

Ref<DataResult> CSVSerializer::make_tables(const Variant &p_value, const Ref<CSVOptions> &p_options, const String &p_main) {
	const Ref<CSVOptions> options = p_options.is_valid() ? p_options : CSVOptions::get_default();
	DataMapper *mapper = DataMapper::get_singleton();
	DataMapper::Settings settings = mapper->get_project_settings();
	const Ref<DataMapperOptions> mapping = options->get_mapping();
	if (mapping.is_valid()) {
		settings.enum_form = mapping->get_enum_form();
		settings.color_form = mapping->get_color_form();
		settings.name_case = mapping->get_name_case();
		settings.selection = mapping->get_selection().ptr();
	}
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
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "A CSV file holds a list of records, a Dictionary of records or one record.");
	}

	PackedStringArray warnings;
	Array rows;
	for (int i = 0; i < source.size(); i++) {
		Ref<DataResult> result;
		result.instantiate();
		const Variant plain = mapper->value_to_plain(source[i], PropertyInfo(), settings, vformat("[%d]", i), result.ptr());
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
			return DataResult::create(Variant(), ERR_DUPLICATE_SYMBOL, vformat("The variable \"%s\" collides with a generated column (key, index, parent, value).", variable), 0, 0, variable);
		}
	}
	if (!key.is_empty() && !rows.is_empty()) {
		const Variant &first = rows[0];
		if (first.get_type() != Variant::DICTIONARY || !Dictionary(first).has(key)) {
			return DataResult::create(Variant(), ERR_INVALID_PARAMETER, vformat("The key \"%s\" names no variable of the records.", key), 0, 0, key);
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

	// The text of every table; the layout of the options types the cells on reading, not the columns on writing.
	Ref<CSVOptions> writer_options = options->duplicate();
	writer_options->set_layout(Ref<DataLayout>());
	Dictionary texts;
	for (const Variant &name : tables.get_key_list()) {
		const Array table_rows = tables[name];
		Ref<CSVWriter> writer = CSVWriter::open_text(writer_options);
		for (int i = 0; i < table_rows.size(); i++) {
			if (writer->write_record(table_rows[i]) != OK) {
				return DataResult::create(Variant(), writer->get_result()->get_error(), vformat("Table \"%s\": %s", String(name), writer->get_result()->get_error_message()));
			}
		}
		writer->close();
		texts[name] = writer->get_text();
	}
	return DataResult::create(texts, OK, String(), 0, 0, String(), warnings);
}

Error CSVSerializer::write_files(const String &p_path, const Dictionary &p_tables, String &r_message) {
	const String base = p_path.get_file().get_basename();
	const String directory = p_path.get_base_dir();
	const String extension = p_path.get_extension();
	Vector<Pair<String, String>> files; // temp path, final path
	Error err = OK;
	for (const Variant &name : p_tables.get_key_list()) {
		String table = String(name);
		// The main table is named after the file; `data.effects` becomes `<base>.effects`.
		const int dot = table.find_char('.');
		table = dot < 0 ? base : base + table.substr(dot);
		const String final_path = (directory.is_empty() ? String() : directory + "/") + table + "." + extension;
		const String temp_path = final_path + ".tmp";
		Ref<FileAccess> file = FileAccess::open(temp_path, FileAccess::WRITE, &err);
		if (file.is_null()) {
			r_message = vformat("Cannot open \"%s\" for writing.", temp_path);
			err = err == OK ? ERR_FILE_CANT_WRITE : err;
			break;
		}
		files.push_back(Pair<String, String>(temp_path, final_path));
		file->store_string(String(p_tables[name]));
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

static Ref<DataResult> _to_text(const Variant &p_value, const Ref<CSVOptions> &p_options) {
	const Ref<DataResult> tables = CSVSerializer::make_tables(p_value, p_options, CSVSerializer::MAIN_TABLE);
	if (!tables->is_ok()) {
		return tables;
	}
	const Dictionary texts = tables->get_value();
	if (texts.size() != 1) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The value has inner tables (a list of objects inside a record): use serialize_tables() or serialize_to_file().");
	}
	return DataResult::create(texts[texts.get_key_list()[0]], OK, String(), 0, 0, String(), tables->get_warnings());
}

static Ref<DataResult> _to_file(const String &p_path, const Variant &p_value, const Ref<CSVOptions> &p_options) {
	const String base = p_path.get_file().get_basename();
	const Ref<DataResult> tables = CSVSerializer::make_tables(p_value, p_options, base.is_empty() ? String(CSVSerializer::MAIN_TABLE) : base);
	if (!tables->is_ok()) {
		return tables;
	}
	String message;
	const Error err = CSVSerializer::write_files(p_path, tables->get_value(), message);
	if (err != OK) {
		return DataResult::create(Variant(), err, message);
	}
	return DataResult::create(Variant(), OK, String(), 0, 0, String(), tables->get_warnings());
}

String CSVSerializer::serialize(const Variant &p_value, const Ref<CSVOptions> &p_options) {
	const Ref<DataResult> result = _to_text(p_value, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_serializer_message("serialize", result));
		return String();
	}
	return result->get_value();
}

Error CSVSerializer::serialize_to_file(const String &p_path, const Variant &p_value, const Ref<CSVOptions> &p_options) {
	const Ref<DataResult> result = _to_file(p_path, p_value, p_options);
	if (!result->is_ok()) {
		ERR_PRINT(_serializer_message("serialize_to_file", result));
	}
	return result->get_error();
}

Dictionary CSVSerializer::serialize_tables(const Variant &p_value, const Ref<CSVOptions> &p_options) {
	const Ref<DataResult> result = make_tables(p_value, p_options, MAIN_TABLE);
	if (!result->is_ok()) {
		ERR_PRINT(_serializer_message("serialize_tables", result));
		return Dictionary();
	}
	return result->get_value();
}

Ref<DataResult> CSVSerializer::try_serialize(const Variant &p_value, const Ref<CSVOptions> &p_options) {
	return _to_text(p_value, p_options);
}

Ref<DataResult> CSVSerializer::try_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<CSVOptions> &p_options) {
	return _to_file(p_path, p_value, p_options);
}

Ref<DataResult> CSVSerializer::try_serialize_tables(const Variant &p_value, const Ref<CSVOptions> &p_options) {
	return make_tables(p_value, p_options, MAIN_TABLE);
}

namespace {
// The values become text on the calling thread (objects, scripts); the files are written on the worker.
class SerializeWork : public CSVRequestWork {
	String path;
	Dictionary tables;

public:
	virtual bool run_worker() override {
		if (result.is_valid()) {
			return false;
		}
		String message;
		const Error err = CSVSerializer::write_files(path, tables, message);
		if (err != OK) {
			result = DataResult::create(Variant(), err, vformat("CSVSerializer.request_serialize_to_file(): %s", message));
		} else {
			result = DataResult::create(Variant(), OK);
		}
		return false;
	}
	SerializeWork(const String &p_path, const Dictionary &p_tables, const Ref<DataResult> &p_failed = Ref<DataResult>()) :
			path(p_path), tables(p_tables) {
		result = p_failed;
	}
};
} //namespace

Ref<LoadRequest> CSVSerializer::request_serialize_to_file(const String &p_path, const Variant &p_value, const Ref<CSVOptions> &p_options) {
	const Ref<CSVOptions> options = p_options.is_valid() ? p_options->duplicate_for_request() : CSVOptions::get_default()->duplicate_for_request();
	const String base = p_path.get_file().get_basename();
	const Ref<DataResult> tables = make_tables(p_value, options, base.is_empty() ? String(MAIN_TABLE) : base);
	if (!tables->is_ok()) {
		ERR_PRINT(_serializer_message("request_serialize_to_file", tables));
		return CSVRequest::start(p_path, memnew(SerializeWork(String(), Dictionary(), tables)), false);
	}
	return CSVRequest::start(p_path, memnew(SerializeWork(p_path, tables->get_value())), true);
}

void CSVSerializer::_bind_methods() {
	ClassDB::bind_static_method("CSVSerializer", D_METHOD("serialize", "value", "options"), &CSVSerializer::serialize, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVSerializer", D_METHOD("serialize_to_file", "path", "value", "options"), &CSVSerializer::serialize_to_file, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVSerializer", D_METHOD("serialize_tables", "value", "options"), &CSVSerializer::serialize_tables, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVSerializer", D_METHOD("try_serialize", "value", "options"), &CSVSerializer::try_serialize, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVSerializer", D_METHOD("try_serialize_to_file", "path", "value", "options"), &CSVSerializer::try_serialize_to_file, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVSerializer", D_METHOD("try_serialize_tables", "value", "options"), &CSVSerializer::try_serialize_tables, DEFVAL(Ref<CSVOptions>()));
	ClassDB::bind_static_method("CSVSerializer", D_METHOD("request_serialize_to_file", "path", "value", "options"), &CSVSerializer::request_serialize_to_file, DEFVAL(Ref<CSVOptions>()));
}
