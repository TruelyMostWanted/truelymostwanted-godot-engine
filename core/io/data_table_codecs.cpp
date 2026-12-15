/**************************************************************************/
/*  data_table_codecs.cpp                                                 */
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

// The codecs of the core formats (JSON, CSV, INI, XML) and the record rules shared with the YAML and TOML modules.

#include "core/io/csv_reader.h"
#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_column.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/record_reader.h"
#include "core/io/record_writer.h"
#include "core/io/xml_format.h"
#include "core/io/xml_reader.h"
#include "core/io/xml_writer.h"
#include "core/string/string_builder.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

int DataTableCodecContext::get_key_index(const DataTableRowSource &p_source) const {
	if (key_column == StringName()) {
		return -1;
	}
	for (int column = 0; column < p_source.get_column_count(); column++) {
		if (p_source.get_column_name(column) == key_column) {
			return column;
		}
	}
	return -1;
}

// Records.

Variant DataTableRecords::to_tree_value(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
		case Variant::BOOL:
		case Variant::INT:
		case Variant::FLOAT:
		case Variant::STRING:
		case Variant::ARRAY:
		case Variant::DICTIONARY:
			return p_value;
		case Variant::STRING_NAME:
			return String(p_value);
		default:
			return DataTable::value_to_text(p_value);
	}
}

String DataTableRecords::get_key_issue(const DataTableRowSource &p_source, const DataTableCodecContext &p_context) {
	const int key_index = p_context.get_key_index(p_source);
	if (key_index == -1) {
		return String();
	}
	HashSet<String> keys;
	Variant value;
	for (int row = 0; row < p_source.get_row_count(); row++) {
		if (!p_source.get_cell(row, key_index, value)) {
			return vformat("row %d has no Key, a dictionary of records needs one", row);
		}
		const String key = DataTable::value_to_text(value);
		if (keys.has(key)) {
			return vformat("the Key \"%s\" of row %d is repeated, a dictionary of records needs unique keys", key, row);
		}
		keys.insert(key);
	}
	return String();
}

Error DataTableRecords::write(const DataTableRowSource &p_source, DataTableCodecContext &r_context, Variant &r_data, bool p_skip_null) {
	const String issue = get_key_issue(p_source, r_context);
	if (!issue.is_empty()) {
		r_context.error = issue;
		return ERR_INVALID_DATA;
	}
	const int column_count = p_source.get_column_count();
	const int row_count = p_source.get_row_count();
	const int key_index = r_context.get_key_index(p_source);
	const bool keyed = key_index != -1;
	LocalVector<Variant> names;
	names.resize(column_count);
	for (int column = 0; column < column_count; column++) {
		names[column] = String(p_source.get_column_name(column));
	}
	Array list;
	Dictionary map;
	if (!keyed) {
		list.resize(row_count);
	}
	Variant value;
	for (int row = 0; row < row_count; row++) {
		Dictionary record;
		for (int column = 0; column < column_count; column++) {
			if (column == key_index || !p_source.get_cell(row, column, value)) {
				continue;
			}
			const Variant tree_value = to_tree_value(value);
			if (p_skip_null && tree_value.get_type() == Variant::NIL) {
				continue;
			}
			record[names[column]] = tree_value;
		}
		if (!keyed) {
			list[row] = record;
		} else {
			p_source.get_cell(row, key_index, value);
			map[DataTable::value_to_text(value)] = record;
		}
	}
	if (keyed) {
		r_data = map;
	} else {
		r_data = list;
	}
	return OK;
}

bool DataTableRecords::is_record_map(const Dictionary &p_dictionary) {
	if (p_dictionary.is_empty()) {
		return false;
	}
	for (const KeyValue<Variant, Variant> &entry : p_dictionary) {
		if (entry.value.get_type() != Variant::DICTIONARY) {
			return false;
		}
	}
	return true;
}

Array DataTableRecords::to_list(const Dictionary &p_map) {
	Array list;
	for (const KeyValue<Variant, Variant> &entry : p_map) {
		Dictionary record;
		record[DataTableCodecContext::KEY_COLUMN] = entry.key;
		record.merge(entry.value, true);
		list.push_back(record);
	}
	return list;
}

Dictionary DataTableRecords::to_map(const Array &p_list, int *r_dropped) {
	Dictionary map;
	int dropped = 0;
	for (const Variant &element : p_list) {
		Dictionary record = Dictionary(element).duplicate(false);
		const Variant key = record.get(DataTableCodecContext::KEY_COLUMN, Variant());
		record.erase(DataTableCodecContext::KEY_COLUMN);
		if (key.get_type() == Variant::NIL || map.has(key)) {
			dropped++;
			continue;
		}
		map[key] = record;
	}
	if (r_dropped) {
		*r_dropped = dropped;
	}
	return map;
}

bool DataTableRecords::is_tree_node(const Variant &p_value) {
	if (p_value.get_type() == Variant::ARRAY) {
		for (const Variant &item : Array(p_value)) {
			if (item.get_type() == Variant::DICTIONARY || item.get_type() == Variant::ARRAY) {
				return true;
			}
		}
		return false;
	}
	return p_value.get_type() == Variant::DICTIONARY;
}

bool DataTableRecords::is_single_record(const Variant &p_container) {
	if (p_container.get_type() != Variant::DICTIONARY || Dictionary(p_container).is_empty()) {
		return false;
	}
	for (const KeyValue<Variant, Variant> &entry : Dictionary(p_container)) {
		if (is_tree_node(entry.value)) {
			return false;
		}
	}
	return true;
}

Variant DataTableRecords::as_records(const Variant &p_container, bool p_single_as_row) {
	if (p_single_as_row && is_single_record(p_container)) {
		return Array{ p_container };
	}
	if (p_container.get_type() == Variant::ARRAY) {
		Array records;
		for (const Variant &element : Array(p_container)) {
			if (element.get_type() == Variant::DICTIONARY) {
				records.push_back(element);
			} else {
				Dictionary record;
				record[VALUE_COLUMN] = element;
				records.push_back(record);
			}
		}
		return records;
	}
	if (p_container.get_type() == Variant::DICTIONARY) {
		Dictionary records;
		for (const KeyValue<Variant, Variant> &entry : Dictionary(p_container)) {
			if (entry.value.get_type() == Variant::DICTIONARY) {
				records[entry.key] = entry.value;
			} else {
				Dictionary record;
				record[VALUE_COLUMN] = entry.value;
				records[entry.key] = record;
			}
		}
		return records;
	}
	return p_container;
}

// Column lookups by the key of a record: records of one file mostly have the same keys in the same order, so the column of
// each key position is cached and checked before the sink's lookup by name.
struct DataTableRecordColumns {
	DataTableRowSink &sink;
	LocalVector<String> keys;
	LocalVector<int> columns;

	int get(uint32_t p_position, const Variant &p_key) {
		const String key = p_key;
		if (p_position < keys.size() && keys[p_position] == key) {
			return columns[p_position];
		}
		const int column = sink.add_column(StringName(key));
		if (p_position >= keys.size()) {
			keys.resize(p_position + 1);
			columns.resize(p_position + 1);
		}
		keys[p_position] = key;
		columns[p_position] = column;
		return column;
	}

	explicit DataTableRecordColumns(DataTableRowSink &p_sink) :
			sink(p_sink) {}
};

static void _data_table_read_record(const Dictionary &p_record, DataTableRecordColumns &r_columns) {
	uint32_t position = 0;
	for (const KeyValue<Variant, Variant> &entry : p_record) {
		r_columns.sink.set_cell(r_columns.get(position++, entry.key), entry.value);
	}
}

Error DataTableRecords::read_records(const Variant &p_records, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	DataTableRecordColumns columns(r_sink);
	if (p_records.get_type() == Variant::ARRAY) {
		const Array records = p_records;
		for (const Variant &record : records) {
			if (record.get_type() != Variant::DICTIONARY) {
				r_context.error = "Every element of the list must be a record (Dictionary).";
				return ERR_INVALID_DATA;
			}
			r_sink.add_row();
			_data_table_read_record(record, columns);
		}
		return OK;
	}
	if (p_records.get_type() == Variant::DICTIONARY) {
		const Dictionary records = p_records;
		const int key_column = r_sink.add_column(DataTableCodecContext::KEY_COLUMN);
		r_context.key_column = DataTableCodecContext::KEY_COLUMN;
		for (const KeyValue<Variant, Variant> &entry : records) {
			if (entry.value.get_type() != Variant::DICTIONARY) {
				r_context.error = vformat("The entry \"%s\" is no record (Dictionary).", String(entry.key));
				return ERR_INVALID_DATA;
			}
			r_sink.add_row();
			r_sink.set_cell(key_column, entry.key);
			_data_table_read_record(entry.value, columns);
		}
		return OK;
	}
	r_context.error = "The table must be a list or a dictionary of records.";
	return ERR_INVALID_DATA;
}

Error DataTableRecords::read(const Variant &p_document, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	if (p_document.get_type() == Variant::ARRAY) {
		return read_records(p_document, r_context, r_sink);
	}
	if (p_document.get_type() != Variant::DICTIONARY) {
		r_context.error = "The document holds no list of records.";
		return ERR_INVALID_DATA;
	}
	const Dictionary document = p_document;
	if (r_context.table_name != StringName()) {
		const Variant named = document.get(String(r_context.table_name), Variant());
		if (named.get_type() == Variant::ARRAY || (named.get_type() == Variant::DICTIONARY && DataTableRecords::is_record_map(named))) {
			return read_records(named, r_context, r_sink);
		}
	}
	if (document.size() == 1) {
		const Variant key = document.keys()[0];
		const Variant value = document[key];
		if (value.get_type() == Variant::ARRAY || (value.get_type() == Variant::DICTIONARY && DataTableRecords::is_record_map(value))) {
			r_context.table_name = String(key);
			return read_records(value, r_context, r_sink);
		}
	}
	if (DataTableRecords::is_record_map(document)) {
		return read_records(document, r_context, r_sink);
	}
	r_context.error = "The document holds no list of records: expected a list, a dictionary of records, or one of them under one key.";
	return ERR_INVALID_DATA;
}

// XML: `<Items><Item><Id>1</Id>...</Item></Items>`, or the cells as attributes (`XML.cell_style`). Readers accept both.
// A name that is no XML name is written with `_xHHHH_` for each character that is not allowed (`Max HP` is `Max_x0020_HP`);
// readers undo it.

String DataTableXml::escape_name(const String &p_name) {
	if (XMLRecordWriter::is_valid_name(p_name) && !p_name.contains("_x")) {
		return p_name;
	}
	if (p_name.is_empty()) {
		return "_";
	}
	String name;
	for (int i = 0; i < p_name.length(); i++) {
		const String single = p_name.substr(i, 1);
		const bool escaped_start = p_name[i] == '_' && i + 7 <= p_name.length() && p_name[i + 1] == 'x' && p_name[i + 6] == '_' && p_name.substr(i + 2, 4).is_valid_hex_number(false);
		if (escaped_start || !XMLRecordWriter::is_valid_name(i == 0 ? single : "a" + single)) {
			name += vformat("_x%04X_", (uint32_t)p_name[i]);
		} else {
			name += single;
		}
	}
	return name;
}

StringName DataTableXml::unescape_name(const String &p_name) {
	if (!p_name.contains("_x")) {
		return p_name;
	}
	String name;
	int i = 0;
	while (i < p_name.length()) {
		if (p_name[i] == '_' && i + 7 <= p_name.length() && p_name[i + 1] == 'x' && p_name[i + 6] == '_' && p_name.substr(i + 2, 4).is_valid_hex_number(false)) {
			name += String::chr(p_name.substr(i + 2, 4).hex_to_int());
			i += 7;
		} else {
			name += p_name[i];
			i++;
		}
	}
	return name;
}

// Record readers and writers.

Error DataTableRecordIO::read(RecordReader &r_reader, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	while (!r_reader.is_eof()) {
		const Error err = r_reader.read_into(r_sink);
		if (err == ERR_FILE_EOF) {
			break;
		}
		if (err != OK) {
			r_context.error = r_reader.get_error_message();
			return err;
		}
	}
	if (!r_reader.get_table_name().is_empty()) {
		r_context.table_name = r_reader.get_table_name();
	}
	if (!r_reader.get_row_name().is_empty()) {
		r_context.row_name = r_reader.get_row_name();
	}
	if (r_reader.is_keyed()) {
		r_context.key_column = r_reader.get_key_name();
	}
	return OK;
}

Error DataTableRecordIO::read_with(const DataTableCodec &p_codec, const String &p_path, const PackedByteArray *p_bytes, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	Ref<RecordReader> reader = p_codec.create_reader();
	reader->set_table_hint(r_context.table_name);
	reader->set_extension(r_context.extension);
	const Error err = p_bytes ? reader->open_bytes(*p_bytes, r_context.options, r_context.format) : reader->open_file(p_path, r_context.options, r_context.format);
	if (err != OK) {
		r_context.error = reader->get_error_message();
		return err;
	}
	const Error read_error = read(*reader.ptr(), r_context, r_sink);
	reader->close();
	return read_error;
}

Error DataTableRecordIO::write(RecordWriter &r_writer, const DataTableRowSource &p_source, DataTableCodecContext &r_context, bool p_keyed) {
	const String issue = p_keyed ? DataTableRecords::get_key_issue(p_source, r_context) : String();
	if (!issue.is_empty()) {
		r_context.error = issue;
		r_writer.abort(issue);
		return ERR_INVALID_DATA;
	}
	r_writer.set_table_name(r_context.table_name);
	r_writer.set_row_name(r_context.row_name);
	PackedStringArray names;
	for (int column = 0; column < p_source.get_column_count(); column++) {
		names.push_back(p_source.get_column_name(column));
	}
	r_writer.set_columns(names);
	if (p_keyed && r_context.is_keyed(p_source)) {
		r_writer.set_key_column(r_context.key_column);
		r_writer.set_keys_checked(true);
	} else if (r_context.is_keyed(p_source)) {
		r_writer.set_marked_key(r_context.key_column);
	}
	const int row_count = p_source.get_row_count();
	for (int row = 0; row < row_count; row++) {
		const Error err = r_writer.write_row_from(p_source, row);
		if (err != OK) {
			r_context.error = r_writer.get_error_message();
			return err;
		}
	}
	const Error err = r_writer.close();
	if (err != OK) {
		r_context.error = r_writer.get_error_message();
	}
	return err;
}

// The cursor of a JSON file: records one at a time through JSONRecordReader.
static DataTableRowCursor *_open_json_cursor(const String &p_path, DataTableCodecContext &r_context) {
	Ref<JSONRecordReader> reader;
	reader.instantiate();
	reader->set_extension(p_path.get_extension().to_lower());
	if (reader->open_file(p_path, r_context.options, r_context.format) != OK) {
		r_context.error = reader->get_error_message();
		return nullptr;
	}
	if (reader->is_keyed()) {
		r_context.key_column = reader->get_key_name();
	}
	return memnew(RecordReaderCursor(reader, true));
}

void DataTable::_register_core_codecs() {
	register_row_cursor("json", &_open_json_cursor);

	DataTableCodec json;
	json.extensions = "json";
	json.float_numbers = true;
	json.keyed = true;
	json.create_reader = []() -> Ref<RecordReader> { return memnew(JSONRecordReader); };
	json.create_writer = []() -> Ref<RecordWriter> { return memnew(JSONRecordWriter); };
	register_codec(FORMAT_JSON, json);

	DataTableCodec csv;
	csv.extensions = "csv,tsv";
	csv.text_cells = true;
	csv.flat = true;
	csv.create_reader = []() -> Ref<RecordReader> { return memnew(CSVRecordReader); };
	csv.create_writer = []() -> Ref<RecordWriter> { return memnew(CSVRecordWriter); };
	register_codec(FORMAT_CSV, csv);

	DataTableCodec ini;
	ini.extensions = "ini,cfg";
	ini.text_cells = true;
	ini.keyed = true;
	ini.get_table_names = [](const String &p_path, DataTableCodecContext &r_context, PackedStringArray &r_names) -> Error {
		Ref<INIRecordReader> reader;
		reader.instantiate();
		const Error err = reader->open_file(p_path, r_context.options, r_context.format);
		if (err != OK) {
			r_context.error = reader->get_error_message();
			return err;
		}
		r_names = reader->get_file_tables();
		reader->close();
		return OK;
	};
	ini.create_reader = []() -> Ref<RecordReader> { return memnew(INIRecordReader); };
	ini.create_writer = []() -> Ref<RecordWriter> { return memnew(INIRecordWriter); };
	register_codec(FORMAT_INI, ini);

	DataTableCodec xml;
	xml.extensions = "xml";
	xml.text_cells = true;
	xml.flat = true;
	xml.create_reader = []() -> Ref<RecordReader> { return memnew(XMLRecordReader); };
	xml.create_writer = []() -> Ref<RecordWriter> { return memnew(XMLRecordWriter); };
	register_codec(FORMAT_XML, xml);
}
