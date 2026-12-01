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

#include "core/io/data_table.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_column.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/xml_format.h"
#include "core/io/xml_writer.h"
#include "core/string/string_builder.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

bool DataTableCodecContext::is_keyed(const DataTableRowSource &p_source) const {
	return key_column == StringName(KEY_COLUMN) && p_source.get_column_count() > 0 && p_source.get_column_name(0) == key_column;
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
			return DataTableColumn::value_to_text(p_value);
	}
}

String DataTableRecords::get_key_issue(const DataTableRowSource &p_source, const DataTableCodecContext &p_context) {
	if (!p_context.is_keyed(p_source)) {
		return String();
	}
	HashSet<String> keys;
	Variant value;
	for (int row = 0; row < p_source.get_row_count(); row++) {
		if (!p_source.get_cell(row, 0, value)) {
			return vformat("row %d has no Key, a dictionary of records needs one", row);
		}
		const String key = DataTableColumn::value_to_text(value);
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
	const bool keyed = r_context.is_keyed(p_source);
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
		for (int column = keyed ? 1 : 0; column < column_count; column++) {
			if (!p_source.get_cell(row, column, value)) {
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
			p_source.get_cell(row, 0, value);
			map[DataTableColumn::value_to_text(value)] = record;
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

Variant DataTableRecords::as_records(const Variant &p_container) {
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

// JSON.

static Error _data_table_read_json(const String &p_text, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	Ref<JSON> json;
	json.instantiate();
	const Error err = json->parse(p_text);
	if (err != OK) {
		r_context.error = vformat("Line %d: %s", json->get_error_line(), json->get_error_message());
		return err;
	}
	return DataTableRecords::read(json->get_data(), r_context, r_sink);
}

static Error _data_table_write_json(const DataTableRowSource &p_source, DataTableCodecContext &r_context, String &r_text) {
	Variant data;
	const Error err = DataTableRecords::write(p_source, r_context, data);
	if (err != OK) {
		return err;
	}
	if (r_context.options->is_json_root_key()) {
		Dictionary root;
		root[String(r_context.get_table_name_or_default())] = data;
		data = root;
	}
	// Full precision: a float reads back as the same number (`JSON::stringify` writes -0.0 as 0.0 and NaN as null).
	r_text = JSON::stringify(data, r_context.options->get_indent(), r_context.options->is_sort_keys(), true);
	return OK;
}

// CSV (RFC 4180). An absent cell is an empty field, an empty text is "".

static char32_t _data_table_csv_delimiter(const DataTableCodecContext &p_context) {
	const String delimiter = p_context.options->get_csv_delimiter();
	if (p_context.extension == "tsv" && delimiter == ",") {
		return '\t';
	}
	return delimiter.is_empty() ? ',' : delimiter[0];
}

static Error _data_table_read_csv(const String &p_text, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	const char32_t delimiter = _data_table_csv_delimiter(r_context);
	const bool headers = r_context.options->is_csv_headers();
	const char32_t *text = p_text.ptr();
	const int length = p_text.length();
	LocalVector<int> columns;
	LocalVector<String> fields;
	LocalVector<bool> quoted;
	// Distinct column names: an empty header is `column_N`, a repeated one `name_2`, `name_3`, ...
	HashSet<String> used;
	String duplicates;
	auto unique_name = [&](const String &p_header, uint32_t p_index) {
		String name = p_header.is_empty() ? vformat("column_%d", p_index + 1) : p_header;
		if (used.has(name)) {
			if (!p_header.is_empty()) {
				duplicates += (duplicates.is_empty() ? "" : ", ") + vformat("\"%s\"", p_header);
			}
			const String base = name;
			for (int count = 2; used.has(name); count++) {
				name = vformat("%s_%d", base, count);
			}
		}
		used.insert(name);
		return StringName(name);
	};
	int pos = 0;
	int line = 1;
	bool header_read = !headers;
	if (length > 0 && text[0] == 0xFEFF) {
		pos = 1;
	}
	while (pos < length) {
		fields.clear();
		quoted.clear();
		// One record.
		while (true) {
			String field;
			bool is_quoted = false;
			if (pos < length && text[pos] == '"') {
				is_quoted = true;
				pos++;
				int start = pos;
				while (true) {
					if (pos >= length) {
						r_context.error = vformat("Line %d: a quoted field is not closed.", line);
						return ERR_PARSE_ERROR;
					}
					if (text[pos] == '"') {
						field += p_text.substr(start, pos - start);
						if (pos + 1 < length && text[pos + 1] == '"') {
							field += "\"";
							pos += 2;
							start = pos;
							continue;
						}
						pos++;
						break;
					}
					if (text[pos] == '\n') {
						line++;
					}
					pos++;
				}
			}
			const int start = pos;
			while (pos < length && text[pos] != delimiter && text[pos] != '\n' && text[pos] != '\r') {
				pos++;
			}
			if (pos > start) {
				field += p_text.substr(start, pos - start);
			}
			fields.push_back(field);
			quoted.push_back(is_quoted);
			if (pos < length && text[pos] == delimiter) {
				pos++;
				continue;
			}
			break;
		}
		if (pos < length && text[pos] == '\r') {
			pos++;
		}
		if (pos < length && text[pos] == '\n') {
			pos++;
		}
		line++;
		// A blank line is no row, except in a table of one column: there it is a row without a cell.
		if (fields.size() == 1 && fields[0].is_empty() && !quoted[0] && !(header_read && columns.size() == 1)) {
			continue;
		}
		if (!header_read) {
			header_read = true;
			for (uint32_t i = 0; i < fields.size(); i++) {
				columns.push_back(r_sink.add_column(unique_name(fields[i], i)));
			}
			continue;
		}
		r_sink.add_row();
		for (uint32_t i = 0; i < fields.size(); i++) {
			if (i >= columns.size()) {
				columns.push_back(r_sink.add_column(unique_name(String(), i)));
			}
			if (fields[i].is_empty() && !quoted[i]) {
				continue;
			}
			r_sink.set_cell(columns[i], fields[i]);
		}
	}
	if (!duplicates.is_empty()) {
		r_context.warning = vformat("Repeated column names %s were numbered (name_2, name_3, ...).", duplicates);
	}
	return OK;
}

static void _data_table_csv_field(StringBuilder &r_text, const String &p_field, char32_t p_delimiter) {
	bool quote = p_field.is_empty() || p_field[0] == ' ' || p_field[p_field.length() - 1] == ' ';
	for (int i = 0; i < p_field.length() && !quote; i++) {
		const char32_t c = p_field[i];
		quote = c == p_delimiter || c == '"' || c == '\n' || c == '\r';
	}
	if (!quote) {
		r_text += p_field;
		return;
	}
	r_text += "\"";
	r_text += p_field.replace("\"", "\"\"");
	r_text += "\"";
}

static Error _data_table_write_csv(const DataTableRowSource &p_source, DataTableCodecContext &r_context, String &r_text) {
	const char32_t delimiter = _data_table_csv_delimiter(r_context);
	const String separator = String::chr(delimiter);
	const int column_count = p_source.get_column_count();
	const int row_count = p_source.get_row_count();
	StringBuilder text;
	if (r_context.options->is_csv_headers()) {
		for (int column = 0; column < column_count; column++) {
			if (column > 0) {
				text += separator;
			}
			_data_table_csv_field(text, p_source.get_column_name(column), delimiter);
		}
		text += "\n";
	}
	Variant value;
	for (int row = 0; row < row_count; row++) {
		for (int column = 0; column < column_count; column++) {
			if (column > 0) {
				text += separator;
			}
			if (p_source.get_cell(row, column, value)) {
				_data_table_csv_field(text, DataTableColumn::value_to_text(value), delimiter);
			}
		}
		text += "\n";
	}
	r_text = text.as_string();
	return OK;
}

// INI: one section per row, `[Items.0]` or `[Items.<key>]`. Readers also accept `/` (`[Items/0]`), a sub-section per
// nested cell (`[Items.0.Stats]`), and sections without a list name (one row per section, the name in `Key`).

static Error _data_table_read_ini(const String &p_text, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	Dictionary sections;
	int line = 0;
	const Error err = INI::parse_text(p_text, sections, r_context.error, line);
	if (err != OK) {
		r_context.error = vformat("Line %d: %s", line, r_context.error);
		return err;
	}
	String prefix = r_context.table_name;
	bool listed = false;
	for (const KeyValue<Variant, Variant> &entry : sections) {
		const String name = entry.key;
		int separator = name.find_char('.');
		const int slash = name.find_char('/');
		if (separator == -1 || (slash != -1 && slash < separator)) {
			separator = slash;
		}
		if (separator > 0) {
			listed = true;
			if (prefix.is_empty()) {
				prefix = name.substr(0, separator);
			}
			if (name.substr(0, separator) == prefix) {
				break;
			}
		}
	}
	// The rows in file order, by id, with the cells of their sub-sections.
	LocalVector<String> ids;
	LocalVector<Dictionary> rows;
	HashMap<String, uint32_t> row_of_id;
	bool numbered = true;
	for (const KeyValue<Variant, Variant> &entry : sections) {
		const String name = entry.key;
		String id = name;
		String sub;
		if (listed) {
			if (!name.begins_with(prefix) || name.length() <= prefix.length() + 1 || (name[prefix.length()] != '.' && name[prefix.length()] != '/')) {
				continue;
			}
			id = name.substr(prefix.length() + 1);
			int separator = id.find_char('.');
			if (separator == -1) {
				separator = id.find_char('/');
			}
			if (separator != -1) {
				sub = id.substr(separator + 1);
				id = id.substr(0, separator);
			}
		} else if (name.is_empty()) {
			continue;
		}
		uint32_t row;
		const uint32_t *found = row_of_id.getptr(id);
		if (found) {
			row = *found;
		} else {
			row = rows.size();
			row_of_id.insert(id, row);
			ids.push_back(id);
			rows.push_back(Dictionary());
			numbered = numbered && listed && id.is_valid_int();
		}
		if (sub.is_empty()) {
			rows[row].merge(entry.value, true);
		} else {
			rows[row][sub] = entry.value;
		}
	}
	if (listed) {
		r_context.table_name = prefix;
	}
	int key_column = -1;
	if (!numbered) {
		key_column = r_sink.add_column(DataTableCodecContext::KEY_COLUMN);
		r_context.key_column = DataTableCodecContext::KEY_COLUMN;
	}
	DataTableRecordColumns columns(r_sink);
	for (uint32_t row = 0; row < rows.size(); row++) {
		r_sink.add_row();
		if (key_column != -1) {
			r_sink.set_cell(key_column, ids[row]);
		}
		_data_table_read_record(rows[row], columns);
	}
	return OK;
}

static Error _data_table_write_ini(const DataTableRowSource &p_source, DataTableCodecContext &r_context, String &r_text) {
	const String prefix = String(r_context.get_table_name_or_default()) + r_context.options->get_ini_list_separator();
	const bool keyed = r_context.is_keyed(p_source);
	Variant records;
	const Error err = DataTableRecords::write(p_source, r_context, records);
	if (err != OK) {
		return err;
	}
	Dictionary sections;
	if (keyed) {
		for (const KeyValue<Variant, Variant> &entry : records.operator Dictionary()) {
			const String key = entry.key;
			if (key.is_empty() || key.contains_char('.') || key.contains_char('/')) {
				r_context.error = vformat("The Key \"%s\" cannot be a section name: it is empty or holds '.' or '/'.", key);
				return ERR_INVALID_DATA;
			}
			sections[prefix + key] = entry.value;
		}
	} else {
		const Array list = records;
		for (int row = 0; row < list.size(); row++) {
			sections[prefix + itos(row)] = list[row];
		}
	}
	return INI::write_text(sections, r_context.options, r_text, r_context.error);
}

// XML: `<Items><Item><Id>1</Id>...</Item></Items>`, or the cells as attributes (`xml_cell_style`). Readers accept both.
// A name that is no XML name is written with `_xHHHH_` for each character that is not allowed (`Max HP` is `Max_x0020_HP`);
// readers undo it.

String DataTableXml::escape_name(const String &p_name) {
	if (XMLWriter::is_valid_name(p_name) && !p_name.contains("_x")) {
		return p_name;
	}
	if (p_name.is_empty()) {
		return "_";
	}
	String name;
	for (int i = 0; i < p_name.length(); i++) {
		const String single = p_name.substr(i, 1);
		const bool escaped_start = p_name[i] == '_' && i + 7 <= p_name.length() && p_name[i + 1] == 'x' && p_name[i + 6] == '_' && p_name.substr(i + 2, 4).is_valid_hex_number(false);
		if (escaped_start || !XMLWriter::is_valid_name(i == 0 ? single : "a" + single)) {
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

static Error _data_table_read_xml(const String &p_text, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	Dictionary root;
	int line = 0;
	const Error err = XML::parse_text(p_text, root, r_context.error, line);
	if (err != OK) {
		r_context.error = vformat("Line %d: %s", line, r_context.error);
		return err;
	}
	Dictionary container = root;
	if (r_context.table_name != StringName() && String(root.get(XML::KEY_NAME, String())) != String(r_context.table_name)) {
		const Array children = root.get(XML::KEY_CHILDREN, Array());
		for (const Variant &child : children) {
			if (child.get_type() == Variant::DICTIONARY && String(child.operator Dictionary().get(XML::KEY_NAME, String())) == String(r_context.table_name)) {
				container = child;
				break;
			}
		}
	}
	r_context.table_name = DataTableXml::unescape_name(container.get(XML::KEY_NAME, String()));
	const Array rows = container.get(XML::KEY_CHILDREN, Array());
	DataTableRecordColumns columns(r_sink);
	for (const Variant &row_variant : rows) {
		if (row_variant.get_type() != Variant::DICTIONARY) {
			continue; // Text between the rows.
		}
		const Dictionary row = row_variant;
		if (r_context.row_name == StringName()) {
			r_context.row_name = DataTableXml::unescape_name(row.get(XML::KEY_NAME, String()));
		}
		r_sink.add_row();
		uint32_t position = 0;
		const Dictionary attributes = row.get(XML::KEY_ATTRIBUTES, Dictionary());
		for (const KeyValue<Variant, Variant> &entry : attributes) {
			r_sink.set_cell(columns.get(position++, DataTableXml::unescape_name(entry.key)), entry.value);
		}
		const Array cells = row.get(XML::KEY_CHILDREN, Array());
		for (const Variant &cell_variant : cells) {
			if (cell_variant.get_type() != Variant::DICTIONARY) {
				continue;
			}
			const Dictionary cell = cell_variant;
			r_sink.set_cell(columns.get(position++, DataTableXml::unescape_name(cell.get(XML::KEY_NAME, String()))), cell.get(XML::KEY_TEXT, String()));
		}
	}
	return OK;
}

static Error _data_table_write_xml(const DataTableRowSource &p_source, DataTableCodecContext &r_context, String &r_text) {
	const bool attributes = r_context.options->get_xml_cell_style() == SerializerOptions::XML_CELL_MARKUP_ATTRIBUTES;
	const String row_name = DataTableXml::escape_name(r_context.get_row_name_or_default());
	const int column_count = p_source.get_column_count();
	const int row_count = p_source.get_row_count();
	LocalVector<String> names;
	for (int column = 0; column < column_count; column++) {
		names.push_back(DataTableXml::escape_name(p_source.get_column_name(column)));
	}
	Array rows;
	rows.resize(row_count);
	Variant value;
	for (int row = 0; row < row_count; row++) {
		Dictionary cell_attributes;
		Array cells;
		for (int column = 0; column < column_count; column++) {
			if (!p_source.get_cell(row, column, value)) {
				continue;
			}
			const String text = DataTableColumn::value_to_text(value);
			if (attributes) {
				cell_attributes[names[column]] = text;
				continue;
			}
			Dictionary cell;
			cell[XML::KEY_NAME] = names[column];
			cell[XML::KEY_ATTRIBUTES] = Dictionary();
			cell[XML::KEY_CHILDREN] = Array{ text };
			cells.push_back(cell);
		}
		Dictionary element;
		element[XML::KEY_NAME] = row_name;
		element[XML::KEY_ATTRIBUTES] = cell_attributes;
		element[XML::KEY_CHILDREN] = cells;
		rows[row] = element;
	}
	Dictionary root;
	root[XML::KEY_NAME] = DataTableXml::escape_name(r_context.get_table_name_or_default());
	root[XML::KEY_ATTRIBUTES] = Dictionary();
	root[XML::KEY_CHILDREN] = rows;
	return XML::write_text(root, r_context.options, r_text, r_context.error);
}

void DataTable::_register_core_codecs() {
	DataTableCodec json;
	json.extensions = "json";
	json.float_numbers = true;
	json.keyed = true;
	json.read_text = &_data_table_read_json;
	json.write_text = &_data_table_write_json;
	register_codec(FORMAT_JSON, json);

	DataTableCodec csv;
	csv.extensions = "csv,tsv";
	csv.text_cells = true;
	csv.flat = true;
	csv.read_text = &_data_table_read_csv;
	csv.write_text = &_data_table_write_csv;
	register_codec(FORMAT_CSV, csv);

	DataTableCodec ini;
	ini.extensions = "ini,cfg";
	ini.text_cells = true;
	ini.keyed = true;
	ini.read_text = &_data_table_read_ini;
	ini.write_text = &_data_table_write_ini;
	register_codec(FORMAT_INI, ini);

	DataTableCodec xml;
	xml.extensions = "xml";
	xml.text_cells = true;
	xml.flat = true;
	xml.read_text = &_data_table_read_xml;
	xml.write_text = &_data_table_write_xml;
	register_codec(FORMAT_XML, xml);
}
