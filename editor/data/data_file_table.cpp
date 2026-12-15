/**************************************************************************/
/*  data_file_table.cpp                                                   */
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

#include "data_file_table.h"

#include "core/config/project_settings.h"
#include "core/core_string_names.h"
#include "core/io/cfg_format.h"
#include "core/io/csv_format.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_load_task.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/record_reader.h"
#include "core/io/record_writer.h"
#include "core/io/resource_error_capture.h"
#include "core/io/text_data_file.h"
#include "core/io/xml_format.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/localization_catalog.h"
#include "editor/data/data_tree_adapter.h"
#include "editor/data/file_data_tree_model.h"
#include "servers/subtitle/subtitle.h"

static int64_t _data_file_table_cell_key(int p_row, int p_column) {
	return ((int64_t)p_row << 32) | (uint32_t)p_column;
}

// JSON reads every number as a float: a float column whose cells are all whole numbers is an int column
// (the codec rule), so an edit writes `9` and not `9.0`.
// A column the file writes with a decimal point (`"price": 120.0`) stays a float column: the type of the file.
static void _data_file_table_whole_numbers(const Resource *p_resource, const LocalVector<StringName> &p_names, LocalVector<Variant::Type> &r_types, const Array &p_rows) {
	for (uint32_t column = 0; column < r_types.size(); column++) {
		if (r_types[column] != Variant::FLOAT || FileDataTreeModel::json_writes_float(p_resource, String(p_names[column]))) {
			continue;
		}
		bool whole = true;
		for (const Variant &row : p_rows) {
			const Variant *value = Dictionary(row).getptr(String(p_names[column]));
			const double number = value ? double(*value) : 0.0;
			whole = whole && Math::is_finite(number) && number == Math::floor(number) && Math::abs(number) < 9007199254740992.0;
		}
		if (whole) {
			r_types[column] = Variant::INT;
		}
	}
}

// Base.

DataFileTable::DataFileTable() {
	table.instantiate();
	table->connect_changed(callable_mp(this, &DataFileTable::_table_changed));
	table->connect(SNAME("rows_inserted"), callable_mp(this, &DataFileTable::_rows_inserted));
	table->connect(SNAME("rows_removed"), callable_mp(this, &DataFileTable::_rows_removed));
}

void DataFileTable::use_table(const Ref<DataTable> &p_table) {
	ERR_FAIL_COND(p_table.is_null());
	table->disconnect_changed(callable_mp(this, &DataFileTable::_table_changed));
	table->disconnect(SNAME("rows_inserted"), callable_mp(this, &DataFileTable::_rows_inserted));
	table->disconnect(SNAME("rows_removed"), callable_mp(this, &DataFileTable::_rows_removed));
	table = p_table;
	origin.clear(); // A page of a view has no rows of a resource: nothing follows its rows.
}

void DataFileTable::_table_changed() {
	dirty = dirty || !loading;
}

void DataFileTable::_rows_inserted(int p_row, int p_count) {
	for (int i = 0; i < p_count && !loading; i++) {
		origin.insert(p_row, -1);
	}
}

void DataFileTable::_rows_removed(int p_row, int p_count) {
	for (int i = 0; i < p_count && !loading; i++) {
		origin.remove_at(p_row);
	}
}

template <typename T>
static Ref<DataFileTable> _data_file_table_create() {
	return memnew(T);
}

// The sources.

// An int literal without a leading zero (`7`, `-3`, not `007`): the text of such a key is an int.
static bool _data_file_table_is_int_key(const String &p_text) {
	const String digits = p_text.begins_with("-") ? p_text.substr(1) : p_text;
	return p_text.is_valid_int() && !(digits.length() > 1 && digits.begins_with("0"));
}

// True if every record has the text of an int key in the field.
static bool _data_file_table_all_int_keys(const Array &p_rows, const String &p_field) {
	for (int row = 0; row < p_rows.size(); row++) {
		const Dictionary record = p_rows[row];
		const Variant *value = record.getptr(p_field);
		if (!value || value->get_type() != Variant::STRING || !_data_file_table_is_int_key(*value)) {
			return false;
		}
	}
	return p_rows.size() > 0;
}

// The rows of a CSV (kind "csv"): the header is the columns, typed by the hint schema, else String. Cells past
// the end of a short row, and empty cells of other types than String, are absent.
class CSVFile : public DataFileTable {
	GDCLASS(CSVFile, DataFileTable);

	Ref<CSV> csv;
	bool keyed = false;

protected:
	virtual void _load() override {
		csv = resource;
		LocalVector<StringName> names;
		LocalVector<Variant::Type> types;
		Array rows;
		if (csv.is_valid()) {
			const PackedStringArray header = csv->get_header();
			const int count = csv->get_column_count();
			// An empty corner cell marks the first column as the row keys (a matrix): the key column `Key`.
			keyed = count > 1 && !header.is_empty() && header[0].is_empty();
			for (int column = 0; column < count; column++) {
				const String title = column < header.size() ? header[column] : String();
				names.push_back(keyed && column == 0 ? String(DataTableCodecContext::KEY_COLUMN) : (title.is_empty() ? itos(column + 1) : title));
				types.push_back(Variant::STRING);
			}
			for (int row = 0; row < csv->get_row_count(); row++) {
				const PackedStringArray cells = csv->get_row(row);
				Dictionary record;
				for (int column = 0; column < cells.size() && column < count; column++) {
					record[String(names[column])] = cells[column];
				}
				rows.push_back(record);
			}
		}
		if (keyed) {
			// A matrix is typed: int keys, and a column of numbers is int or float.
			if (_data_file_table_all_int_keys(rows, names[0])) {
				types[0] = Variant::INT;
			}
			for (uint32_t column = 1; column < names.size(); column++) {
				bool ints = true;
				bool floats = true;
				bool any = false;
				for (int row = 0; row < rows.size(); row++) {
					const Variant *value = Dictionary(rows[row]).getptr(String(names[column]));
					if (!value || String(*value).is_empty()) {
						continue;
					}
					any = true;
					ints = ints && String(*value).is_valid_int();
					floats = floats && String(*value).is_valid_float();
				}
				types[column] = any && ints ? Variant::INT : (any && floats ? Variant::FLOAT : Variant::STRING);
			}
		}
		_fill(names, types, rows, true);
		if (keyed && table->get_column_count() > 0) {
			table->set_key_column(table->get_column_name(0));
		}
	}

	virtual void _commit() override {
		const int columns = table->get_column_count();
		Array rows;
		for (int row = 0; row < table->get_row_count(); row++) {
			int last = -1;
			for (int column = 0; column < columns; column++) {
				if (table->has_cell(row, column)) {
					last = column;
				}
			}
			// A row without cells keeps one empty cell per column: an empty row is a blank line, which parsing drops.
			PackedStringArray cells;
			cells.resize(last >= 0 ? last + 1 : MAX(columns, 1));
			for (int column = 0; column < cells.size(); column++) {
				cells.set(column, column < columns && table->has_cell(row, column) ? DataTableColumn::value_to_text(table->get_cell(row, column)) : String());
			}
			rows.push_back(cells);
		}
		if (!csv->get_header().is_empty()) { // A CSV without a header stays without one.
			PackedStringArray header;
			for (int column = 0; column < columns; column++) {
				// The key column, first, is the row keys: its header cell stays empty.
				header.push_back(column == 0 && table->get_key_column() == table->get_column_name(0) ? String() : String(table->get_column_name(column)));
			}
			csv->set_header(header);
		}
		_commit_data(rows);
	}

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
		const Ref<CSV> data_csv = p_resource;
		if (data_csv.is_valid()) {
			Location found;
			found.kind = SNAME("csv");
			found.row_count = data_csv->get_row_count();
			r_locations.push_back(found);
		}
	}
};

// The rows a DataTable gives to the codecs.
class DataFileTableSource : public DataTableRowSource {
	const DataTable &table;

public:
	virtual int get_column_count() const override { return table.get_column_count(); }
	virtual StringName get_column_name(int p_column) const override { return table.get_column_name(p_column); }
	virtual Variant::Type get_column_type(int p_column) const override { return table.get_column_type(p_column); }
	virtual int get_row_count() const override { return table.get_row_count(); }
	virtual bool get_cell(int p_row, int p_column, Variant &r_value) const override {
		if (!table.has_cell(p_row, p_column)) {
			return false;
		}
		r_value = table.get_cell(p_row, p_column);
		return true;
	}

	explicit DataFileTableSource(const DataTable &p_table) :
			table(p_table) {}
};

// The rows a reader gives, as the columns and records of DataFileTable::_fill(): the type of a column is the type its cells
// have, Variant (NIL) when they differ.
class DataFileTableSink : public DataTableRowSink {
public:
	LocalVector<StringName> names;
	LocalVector<Variant::Type> types;
	LocalVector<bool> typed;
	Array rows;

	virtual int add_column(const StringName &p_name, Variant::Type p_type = Variant::NIL) override {
		for (uint32_t column = 0; column < names.size(); column++) {
			if (names[column] == p_name) {
				return column;
			}
		}
		names.push_back(p_name);
		types.push_back(Variant::NIL);
		typed.push_back(false);
		return names.size() - 1;
	}
	virtual void add_row() override { rows.push_back(Dictionary()); }
	virtual void set_cell(int p_column, const Variant &p_value) override {
		Dictionary record = rows[rows.size() - 1];
		record[String(names[p_column])] = p_value;
		const Variant::Type type = DataTableColumn::is_data_type(p_value.get_type()) ? p_value.get_type() : Variant::NIL;
		types[p_column] = typed[p_column] && types[p_column] != type ? Variant::NIL : type;
		typed[p_column] = true;
	}
};

// A container of a data file at a path of its data tree (kind "document"): JSON, YAML and TOML (a list of records, or a
// dictionary of records), INI sections and lists, XML list elements, a path CSV. The rows follow the shape rule of
// DataTableRecords::as_records() and are read with DataTableRecords::read_records(): an Array is one row per element,
// a Dictionary one row per entry with its key in the column `Key`, plain elements are the column `value`; a single node
// with plain values is one row (Location::single_as_row, #729). The table is written back with DataTableRecords::write()
// into the container of the path (DataTreeAdapter::set_container()), so the rest of the file stays.
class DocumentFile : public DataFileTable {
	GDCLASS(DocumentFile, DataFileTable);

	Ref<DataTreeAdapter> adapter;
	PackedStringArray path;
	LocalVector<bool> plain; // Per row of the last load or write: the element was no record.
	// Per key of a Dictionary, kept over reloads: a removed row that undo puts back has a stale origin, its key still says
	// whether its value was plain (`title: Sample` stays a scalar, #729).
	HashMap<String, bool> plain_by_key;
	bool keyed = false; // The container is a Dictionary: its keys are the column `Key`.
	bool single_record = false; // The container is a single node with plain values (DataTableRecords::is_single_record()).
	bool single = false; // ... shown as one row (Location::single_as_row).

	// XML keeps every value as text: a column whose texts all write back unchanged as one literal type (`32`, `true`,
	// `1.5`, as `infer_types` reads a CSV) takes that type; `007`, `1.50` or an empty text keep the column a String (#729).
	static void _infer_text_columns(DataFileTableSink &r_sink) {
		for (uint32_t column = 0; column < r_sink.names.size(); column++) {
			if (r_sink.types[column] != Variant::STRING) {
				continue;
			}
			const String key = r_sink.names[column];
			LocalVector<Variant> texts;
			for (const Variant &row : r_sink.rows) {
				const Variant *text = Dictionary(row).getptr(key);
				if (text) {
					texts.push_back(*text);
				}
			}
			const Variant::Type type = DataTable::infer_text_type(texts);
			if (type == Variant::STRING || texts.is_empty()) {
				continue;
			}
			LocalVector<Variant> values;
			for (const Variant &text : texts) {
				Variant value;
				if (!DataTable::convert_cell(type, text, value) || DataTableColumn::value_to_text(value) != String(text)) {
					break;
				}
				values.push_back(value);
			}
			if (values.size() != texts.size()) {
				continue;
			}
			r_sink.types[column] = type;
			uint32_t next = 0;
			for (const Variant &row : r_sink.rows) {
				Dictionary record = row;
				if (record.has(key)) {
					record[key] = values[next++];
				}
			}
		}
	}

	static bool _is_table(const DataTreeAdapter::Entry &p_entry, const LocalVector<DataTreeAdapter::Entry> &p_children, bool p_allow_map) {
		if (p_children.is_empty()) {
			return false;
		}
		if (p_entry.kind == DataTreeAdapter::NODE_KIND_NAMED && !p_allow_map) {
			return false;
		}
		bool has_field = false;
		for (const DataTreeAdapter::Entry &child : p_children) {
			if (child.kind != DataTreeAdapter::NODE_KIND_NAMED) {
				return false;
			}
			has_field = has_field || child.child_count > 0;
		}
		return has_field;
	}

	static void _find_in(const Ref<DataTreeAdapter> &p_adapter, const PackedStringArray &p_path, bool p_allow_map, Vector<Location> &r_locations) {
		DataTreeAdapter::Entry entry;
		LocalVector<DataTreeAdapter::Entry> children;
		if (!p_adapter->get_entry(p_path, entry) || entry.kind == DataTreeAdapter::NODE_KIND_VALUE) {
			return;
		}
		p_adapter->get_children(p_path, 0, -1, children);
		const bool found_here = _is_table(entry, children, p_allow_map);
		if (found_here) {
			Location found;
			found.kind = SNAME("document");
			found.key = DataTreeAdapter::join_path(p_path);
			found.name = found.key;
			found.row_count = children.size();
			r_locations.push_back(found);
			if (entry.kind != DataTreeAdapter::NODE_KIND_NAMED) {
				return; // The rows of a list are not tables.
			}
		}
		if (p_path.size() >= MAX_FIND_DEPTH) {
			return;
		}
		// The rows of a dictionary of records are no tables, but a list inside them may be (INI items).
		const bool rows = found_here && entry.kind == DataTreeAdapter::NODE_KIND_NAMED;
		for (const DataTreeAdapter::Entry &child : children) {
			if (child.kind == DataTreeAdapter::NODE_KIND_INDEXED || (child.kind == DataTreeAdapter::NODE_KIND_NAMED && !rows)) {
				_find_in(p_adapter, _child_path(p_path, child.segment), p_allow_map, r_locations);
			}
		}
	}

	static PackedStringArray _child_path(const PackedStringArray &p_path, const String &p_segment) {
		PackedStringArray child = p_path;
		child.push_back(p_segment);
		return child;
	}

public:
	virtual String get_text_notice() const override { return adapter.is_valid() ? adapter->get_text_notice() : String(); }
	virtual void clear_text_notice() override {
		if (adapter.is_valid()) {
			adapter->clear_text_notice();
		}
	}

protected:
	virtual void _load() override {
		// The adapter stays over a reload (a keyed table reloads after each write): it holds the notice of its edits (#581).
		if (adapter.is_null() || adapter->get_resource() != resource) {
			adapter = DataTreeAdapter::create_for(resource);
		}
		path = DataTreeAdapter::split_path(String(location.key));
		const Variant container = adapter.is_valid() ? adapter->get_container(path) : Variant();
		// A path CSV stays as it is: one row per value.
		single_record = !Object::cast_to<CSV>(resource.ptr()) && DataTableRecords::is_single_record(container);
		single = single_record && location.single_as_row;
		plain.clear();
		if (single) {
			plain.push_back(false);
		} else if (container.get_type() == Variant::ARRAY) {
			for (const Variant &element : Array(container)) {
				plain.push_back(element.get_type() != Variant::DICTIONARY);
			}
		} else if (container.get_type() == Variant::DICTIONARY) {
			for (const KeyValue<Variant, Variant> &kv : Dictionary(container)) {
				plain.push_back(kv.value.get_type() != Variant::DICTIONARY);
				plain_by_key[String(kv.key)] = plain[plain.size() - 1];
			}
		}
		DataFileTableSink sink;
		DataTableCodecContext context;
		const Variant records = DataTableRecords::as_records(container, single);
		if (records.get_type() == Variant::ARRAY || records.get_type() == Variant::DICTIONARY) {
			DataTableRecords::read_records(records, context, sink);
		}
		if (Object::cast_to<XML>(resource.ptr())) {
			_infer_text_columns(sink);
		}
		keyed = context.key_column == StringName(DataTableCodecContext::KEY_COLUMN);
		if (keyed) {
			const int key_field = sink.names.find(StringName(DataTableCodecContext::KEY_COLUMN));
			if (key_field != -1 && sink.types[key_field] == Variant::STRING && _data_file_table_all_int_keys(sink.rows, DataTableCodecContext::KEY_COLUMN)) {
				sink.types[key_field] = Variant::INT; // Keys that are int literals are int, like DataTable.load().
			}
		}
		if (Object::cast_to<JSON>(resource.ptr())) {
			_data_file_table_whole_numbers(resource.ptr(), sink.names, sink.types, sink.rows);
		}
		_fill(sink.names, sink.types, sink.rows);
		if (keyed && table->find_column(DataTableCodecContext::KEY_COLUMN) != -1) {
			table->set_key_column(DataTableCodecContext::KEY_COLUMN); // The keys become the row header.
		}
	}

	virtual void _commit() override {
		keyed = keyed && table->get_column_count() > 0 && table->get_column_name(0) == StringName(DataTableCodecContext::KEY_COLUMN);
		if (keyed) {
			_name_new_keys();
		}
		DataTableCodecContext context;
		context.options.instantiate();
		context.key_column = keyed ? StringName(DataTableCodecContext::KEY_COLUMN) : StringName();
		Variant data;
		if (adapter.is_null() || DataTableRecords::write(DataFileTableSource(*table.ptr()), context, data) != OK) {
			// A Key that is missing or taken: the dock reloads the file, the edit is undone.
			last_error = context.error.contains("repeated") ? ERR_ALREADY_EXISTS : ERR_INVALID_DATA;
			reload_after_commit = true;
			return;
		}
		if (single) {
			_commit_single(data);
			return;
		}
		// The codec gives one record per row; anything else would shift the rows against their origin.
		const int record_count = keyed ? Dictionary(data).size() : Array(data).size();
		if (record_count != table->get_row_count() || (int)origin.size() < table->get_row_count()) {
			last_error = ERR_INVALID_DATA;
			reload_after_commit = true;
			return;
		}
		// Elements that were plain values (and still are) are stored as plain values.
		LocalVector<bool> next_plain;
		bool all_plain = plain.size() > 0;
		for (const bool is_plain : plain) {
			all_plain = all_plain && is_plain;
		}
		Array list;
		Dictionary map;
		const Array keys = keyed ? Dictionary(data).keys() : Array();
		for (int row = 0; row < table->get_row_count(); row++) {
			const Dictionary record = keyed ? Dictionary(Dictionary(data)[keys[row]]) : Dictionary(Array(data)[row]);
			bool was_plain = origin[row] >= 0 && origin[row] < (int)plain.size() ? plain[origin[row]] : all_plain;
			if (const bool *by_key = keyed ? plain_by_key.getptr(String(keys[row])) : nullptr) {
				was_plain = *by_key;
			}
			const bool unwrap = was_plain && (record.is_empty() || (record.size() == 1 && record.has(DataTableRecords::VALUE_COLUMN)));
			const Variant element = unwrap ? record.get(DataTableRecords::VALUE_COLUMN, Variant()) : Variant(record);
			next_plain.push_back(unwrap);
			if (keyed) {
				map[keys[row]] = element;
				plain_by_key[String(keys[row])] = unwrap;
			} else {
				list.push_back(element);
			}
		}
		PackedInt32Array rows_origin;
		for (int row = 0; row < table->get_row_count(); row++) {
			rows_origin.push_back(origin[row]);
		}
		const Error err = _patch_cells(keyed ? Variant(map) : Variant(list), rows_origin) ? OK : adapter->set_container(path, keyed ? Variant(map) : Variant(list), rows_origin);
		if (err != OK) {
			last_error = err;
		}
		plain = next_plain;
		// A Dictionary keeps its order in the file by key: the rows are read again.
		reload_after_commit = reload_after_commit || keyed || err != OK;
	}

	// JSON and YAML patch their text per value: when the rows are the rows of the file (same count, same keys, same
	// order), only the cells that differ are written through set_value() like a tree edit, so the spelling of the other
	// cells (1.50, escapes), comments and blank lines stay (#581). TOML::set_value() writes the data again, so TOML keeps
	// the key splice of set_container(). False: not applicable.
	bool _patch_cells(const Variant &p_data, const PackedInt32Array &p_origin) {
		const String class_name = resource.is_valid() ? resource->get_class() : String();
		if (class_name != "JSON" && class_name != "YAML") {
			return false;
		}
		const Variant old_data = adapter->get_container(path);
		if (old_data.get_type() != p_data.get_type()) {
			return false;
		}
		const bool is_map = p_data.get_type() == Variant::DICTIONARY;
		const int count = is_map ? Dictionary(p_data).size() : Array(p_data).size();
		if (count != (is_map ? Dictionary(old_data).size() : Array(old_data).size()) || (int)p_origin.size() != count) {
			return false;
		}
		const Array old_keys = is_map ? Dictionary(old_data).keys() : Array();
		const Array new_keys = is_map ? Dictionary(p_data).keys() : Array();
		for (int row = 0; row < count; row++) {
			if (p_origin[row] != row || (is_map && String(old_keys[row]) != String(new_keys[row]))) {
				return false;
			}
		}
		adapter->begin_batch();
		Error result = OK;
		for (int row = 0; row < count && result == OK; row++) {
			PackedStringArray row_path = path;
			row_path.push_back(is_map ? String(new_keys[row]) : itos(row));
			const Variant before = is_map ? Dictionary(old_data)[old_keys[row]] : Array(old_data)[row];
			const Variant after = is_map ? Dictionary(p_data)[new_keys[row]] : Array(p_data)[row];
			if (before.get_type() != Variant::DICTIONARY || after.get_type() != Variant::DICTIONARY) {
				if (before != after) {
					result = adapter->set_value(row_path, after);
				}
				continue;
			}
			result = _patch_record(row_path, before, after);
		}
		adapter->end_batch();
		return result == OK;
	}

	// The values of the record at p_path that differ, are new or are gone, each as a tree edit (JSON, YAML).
	Error _patch_record(const PackedStringArray &p_path, const Dictionary &p_before_record, const Dictionary &p_after) {
		// A renamed column: the key is renamed where it is, so it keeps its place in the record (#874 A3).
		Dictionary p_before = p_before_record;
		const Array before_keys = p_before_record.keys();
		const Array after_keys = p_after.keys();
		for (int i = 0; i < before_keys.size() && before_keys.size() == after_keys.size(); i++) {
			if (before_keys[i] != after_keys[i] && !p_after.has(before_keys[i]) && !p_before_record.has(after_keys[i])) {
				PackedStringArray cell_path = p_path;
				cell_path.push_back(String(before_keys[i]));
				const Error result = adapter->rename(cell_path, String(after_keys[i]));
				if (result != OK) {
					return result;
				}
				p_before[after_keys[i]] = p_before_record[before_keys[i]];
				p_before.erase(before_keys[i]);
			}
		}
		for (const KeyValue<Variant, Variant> &kv : p_after) {
			PackedStringArray cell_path = p_path;
			cell_path.push_back(String(kv.key));
			Error result = OK;
			if (!p_before.has(kv.key)) {
				result = adapter->add_value(p_path, String(kv.key), kv.value);
			} else if (p_before[kv.key] != kv.value) {
				result = adapter->set_value(cell_path, kv.value);
			}
			if (result != OK) {
				return result;
			}
		}
		for (const Variant &key : p_before.keys()) {
			if (!p_after.has(key)) {
				PackedStringArray cell_path = p_path;
				cell_path.push_back(String(key));
				const Error result = adapter->remove(cell_path);
				if (result != OK) {
					return result;
				}
			}
		}
		// A moved column: the keys take the order of the columns (#874 A3), when the record has every key once.
		const Variant now = adapter->get_container(p_path);
		if (now.get_type() == Variant::DICTIONARY && Dictionary(now).keys() != after_keys && Dictionary(now).size() == after_keys.size()) {
			for (int i = 0; i < after_keys.size(); i++) {
				PackedStringArray cell_path = p_path;
				cell_path.push_back(String(after_keys[i]));
				const Error result = adapter->move(cell_path, i);
				if (result != OK) {
					return result;
				}
			}
		}
		return OK;
	}

	// A single node shown as one row: its record is the container. JSON and YAML patch the values that differ, the other
	// formats take the record with set_container() (XML attributes, INI keys, TOML keys keep their text).
	void _commit_single(const Variant &p_data) {
		const Array rows = p_data;
		const Variant old_data = adapter->get_container(path);
		if (rows.size() != 1 || old_data.get_type() != Variant::DICTIONARY) {
			last_error = ERR_INVALID_PARAMETER; // A single node is one row: no row is added or removed.
			reload_after_commit = true;
			return;
		}
		const Dictionary record = rows[0];
		const String class_name = resource->get_class();
		Error err = OK;
		if (class_name == "JSON" || class_name == "YAML") {
			adapter->begin_batch();
			err = _patch_record(path, old_data, record);
			adapter->end_batch();
		} else {
			err = adapter->set_container(path, record);
		}
		if (err != OK) {
			last_error = err;
		}
		reload_after_commit = reload_after_commit || err != OK || Dictionary(old_data).keys() != record.keys();
	}

public:
	static constexpr int MAX_FIND_DEPTH = 8;

	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
		Resource *res = p_resource.ptr();
		if (Object::cast_to<CSV>(res) || Object::cast_to<INI>(res)) {
			return; // Data CSVs are tables as a whole ("csv"), INI tables are section prefixes ("ini"); a path CSV is a tree.
		}
		// YAML (a module, so called by name): with several documents, a table edit would encode the first document
		// only and the others would be lost.
		if (res->has_method(SNAME("get_document_count")) && int(res->call(SNAME("get_document_count"))) > 1) {
			return;
		}
		const Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(p_resource);
		if (adapter.is_valid()) {
			// A dictionary of records is a table too, except in XML (a tag is a table by its elements).
			const int found = r_locations.size();
			_find_in(adapter, PackedStringArray(), !Object::cast_to<XML>(res), r_locations);
			if (Object::cast_to<XML>(res)) {
				// An element with text is no record of attributes: its list is no table, the Tree dock shows it (#874 T10).
				for (int i = r_locations.size() - 1; i >= found; i--) {
					const PackedStringArray path = DataTreeAdapter::split_path(String(r_locations[i].key));
					LocalVector<DataTreeAdapter::Entry> rows;
					adapter->get_children(path, 0, -1, rows);
					bool text = false;
					for (uint32_t row = 0; row < rows.size() && !text; row++) {
						LocalVector<DataTreeAdapter::Entry> fields;
						adapter->get_children(_child_path(path, rows[row].segment), 0, -1, fields);
						for (const DataTreeAdapter::Entry &field : fields) {
							text = text || field.segment == "#text";
						}
					}
					if (text) {
						r_locations.remove_at(i);
					}
				}
			}
			// A file that is one record with plain values is a table of one row (#823 decision of 2026-12-15).
			if (r_locations.size() == found && !Object::cast_to<XML>(res) && DataTableRecords::is_single_record(adapter->get_container(PackedStringArray()))) {
				Location location;
				location.kind = SNAME("document");
				location.key = String(); // The root.
				location.row_count = 1;
				r_locations.push_back(location);
			}
		}
	}

	// A Dictionary, or an Array that holds a container, is a node of the data tree (an Array of scalars is one value).
	static bool _is_nested(const Variant &p_value) { return DataTableRecords::is_tree_node(p_value); }

	virtual bool is_single_record() const override { return single_record; }

	// A nested container is no value of the row: it is a table of its own, opened from the tree.
	virtual PackedStringArray get_cell_path(int p_row, int p_column) const override {
		if (adapter.is_null() || !table->has_cell(p_row, p_column) || !_is_nested(table->get_cell(p_row, p_column))) {
			return PackedStringArray();
		}
		PackedStringArray cell_path = path;
		cell_path.push_back(keyed ? DataTableColumn::value_to_text(table->get_cell(p_row, 0)) : itos(p_row));
		if (p_row >= (int)plain.size() || !plain[p_row]) {
			cell_path.push_back(String(table->get_column_name(p_column))); // A plain element is the container itself.
		}
		DataTreeAdapter::Entry entry;
		if (!adapter->get_entry(cell_path, entry) || entry.kind == DataTreeAdapter::NODE_KIND_VALUE) {
			return PackedStringArray();
		}
		return cell_path;
	}
	virtual bool is_cell_read_only(int p_row, int p_column) const override {
		return is_column_read_only(p_column) || (table->has_cell(p_row, p_column) && _is_nested(table->get_cell(p_row, p_column)));
	}

	virtual Variant get_undo_snapshot() override {
		flush();
		return _get_text();
	}
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override { return _set_text(p_snapshot); }
};

// A table of an INI file (kind "ini", #728): the sections of one prefix before '.' or '/' (`[Audiobus.Master]`, a String
// or int Key per section) or one section without a separator (`[Window]`, one row), read with the INI codec of DataTable.
// The table is written back into the kept text with INIRecordWriter: only the lines of changed keys and sections change, every
// other line stays, comments inside the table too.
class INITableFile : public DataFileTable {
	GDCLASS(INITableFile, DataFileTable);

	bool keyed = false;
	bool one_section = false; // The table is one section without a separator (`[Window]`): one row, always.

protected:
	virtual void _load() override {
		one_section = false;
		if (const Ref<INI> ini = resource; ini.is_valid()) {
			const String name = String(location.key);
			for (const String &section : ini->get_sections()) {
				if (section == name) {
					one_section = true;
				} else if (!section.is_empty() && INIRecordReader::get_section_table(section) == name) {
					one_section = false;
					break;
				}
			}
		}
		const Ref<DataTable> source = DataTable::create_from_text_table(_get_text(), DataTable::FORMAT_INI, String(location.key), resource);
		LocalVector<StringName> names;
		LocalVector<Variant::Type> types;
		Array rows;
		if (source.is_valid()) {
			for (int column = 0; column < source->get_column_count(); column++) {
				names.push_back(source->get_column_name(column));
				types.push_back(source->get_column_type(column));
			}
			for (int row = 0; row < source->get_row_count(); row++) {
				Dictionary record;
				for (int column = 0; column < source->get_column_count(); column++) {
					if (source->has_cell(row, column)) {
						record[String(names[column])] = source->get_cell(row, column);
					}
				}
				rows.push_back(record);
			}
		}
		_fill(names, types, rows);
		keyed = source.is_valid() && source->get_key_column() == StringName(DataTableCodecContext::KEY_COLUMN) && table->find_column(DataTableCodecContext::KEY_COLUMN) != -1;
		if (keyed) {
			table->set_key_column(DataTableCodecContext::KEY_COLUMN); // The keys become the row header.
		}
	}

	virtual void _commit() override {
		if (one_section && table->get_row_count() != 1) {
			// One section is one row: a second row would split it into `[Window.0]` and `[Window.1]`, no row would remove
			// it. The dock reads the file again, the edit is undone and not recorded.
			last_error = ERR_INVALID_PARAMETER;
			reload_after_commit = true;
			return;
		}
		const Ref<INI> ini = resource;
		keyed = keyed && table->get_column_count() > 0 && table->get_column_name(0) == StringName(DataTableCodecContext::KEY_COLUMN);
		if (keyed) {
			_name_new_keys();
		}
		DataTableCodecContext context;
		context.options.instantiate();
		context.table_name = String(location.key);
		context.key_column = keyed ? StringName(DataTableCodecContext::KEY_COLUMN) : StringName();
		Ref<INIRecordWriter> writer;
		writer.instantiate();
		Error err = writer->open_bytes(context.options, ini);
		if (err == OK) {
			writer->set_base_text(_get_text());
			err = DataTableRecordIO::write(*writer.ptr(), DataFileTableSource(*table.ptr()), context, keyed);
		}
		if (err != OK || ini.is_null() || ini->parse(writer->get_text(), true) != OK) {
			// A Key that is missing or taken: the dock reloads the file, the edit is undone.
			last_error = context.error.contains("repeated") ? ERR_ALREADY_EXISTS : ERR_INVALID_DATA;
		}
		// Renamed and new sections are read again in the order of the file.
		reload_after_commit = true;
	}

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
		const Ref<INI> ini = p_resource;
		if (ini.is_null()) {
			return;
		}
		// The tables in the order of their first section; a list counts its records, not its sub-sections.
		PackedStringArray names;
		HashMap<String, HashSet<String>> ids; // Table -> the ids of its sections ("" for the section `[name]`).
		for (const String &section : ini->get_sections()) {
			if (section.is_empty()) {
				continue; // The keys before the first section.
			}
			const String name = INIRecordReader::get_section_table(section);
			if (!ids.has(name)) {
				names.push_back(name);
				ids.insert(name, HashSet<String>());
			}
			const String id = section.length() > name.length() ? section.substr(name.length() + 1).get_slicec('.', 0).get_slicec('/', 0) : String();
			ids[name].insert(id);
		}
		for (const String &name : names) {
			const HashSet<String> &table_ids = ids[name];
			const bool one_section = table_ids.size() == 1 && table_ids.has(String());
			Location location;
			location.kind = SNAME("ini");
			location.key = name;
			location.name = name;
			location.row_count = one_section ? 1 : table_ids.size() - (table_ids.has(String()) ? 1 : 0);
			r_locations.push_back(location);
		}
	}

	virtual Variant get_undo_snapshot() override {
		flush();
		return _get_text();
	}
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override { return _set_text(p_snapshot); }
};

// A resource with `to_data_table()` and `set_from_data_table()` (kind "resource"): a localization catalog, text
// insertion values, a subtitle or a script resource of the user. The table is the one the resource returns; the
// edited table is given back to the resource when it is written.
class ResourceTableFile : public DataFileTable {
	GDCLASS(ResourceTableFile, DataFileTable);

protected:
	// Rows without any cell (new rows that wait for their values) are not stored by a resource: they stay over a reload.
	int _count_empty_rows() const {
		int empty = 0;
		for (int row = 0; row < table->get_row_count(); row++) {
			bool has_cells = false;
			for (int column = 0; column < table->get_column_count() && !has_cells; column++) {
				has_cells = table->has_cell(row, column);
			}
			empty += has_cells ? 0 : 1;
		}
		return empty;
	}

	// After a refused write-back the table keeps its row count: rows the resource did not take come back empty.
	bool keep_row_count = false;

	virtual void _load() override {
		const Ref<DataTable> source = resource->call(SNAME("to_data_table"));
		const int source_rows = source.is_valid() ? source->get_row_count() : 0;
		const int kept_rows = keep_row_count ? MAX(0, table->get_row_count() - source_rows) : _count_empty_rows();
		keep_row_count = false;
		table->clear_rows();
		table->set_columns(source.is_valid() ? source->get_columns() : TypedArray<DataTableColumn>());
		if (source.is_valid()) {
			table->set_rows(source->get_rows());
		}
		for (int idx = _count_empty_rows(); idx < kept_rows; idx++) {
			table->add_row();
		}
	}

	virtual void _commit() override {
		ResourceErrorCapture capture; // The resource prints why it refuses a table; the dock shows it.
		const Error err = Error(int(resource->call(SNAME("set_from_data_table"), table)));
		if (err != OK) {
			// The table shows the resource again: a refused cell reverts to the value the resource kept.
			last_error = err;
			last_error_message = capture.get_message();
			keep_row_count = true;
			reload_after_commit = true;
		}
	}

public:
	static bool is_table_resource(const Ref<Resource> &p_resource) {
		return p_resource.is_valid() && p_resource->has_method(SNAME("to_data_table")) && p_resource->has_method(SNAME("set_from_data_table"));
	}

	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
		if (is_table_resource(p_resource)) {
			Location found;
			found.kind = SNAME("resource");
			r_locations.push_back(found);
		}
	}
};

// A DataTable resource (kind "datatable"): a `.gdtable` file or a table of a script. The dock edits a copy (own column
// objects); the edited table is written back into the resource, which the editor saves with the binary codec.
class DataTableResourceFile : public DataFileTable {
	GDCLASS(DataTableResourceFile, DataFileTable);

	static TypedArray<DataTableColumn> _copy_columns(const Ref<DataTable> &p_table) {
		TypedArray<DataTableColumn> columns;
		const TypedArray<DataTableColumn> source = p_table->get_columns();
		for (int idx = 0; idx < source.size(); idx++) {
			const Ref<DataTableColumn> column = source[idx];
			columns.push_back(column->duplicate());
		}
		return columns;
	}

protected:
	virtual void _load() override {
		const Ref<DataTable> source = resource;
		table->clear_rows();
		table->set_columns(source.is_valid() ? _copy_columns(source) : TypedArray<DataTableColumn>());
		if (source.is_valid()) {
			table->set_rows(source->get_rows());
			if (source->get_key_column() != StringName() && table->find_column(source->get_key_column()) != -1) {
				table->set_key_column(source->get_key_column());
			}
		}
	}

	virtual void _commit() override {
		const Ref<DataTable> target = resource;
		target->clear_rows();
		target->set_columns(_copy_columns(table));
		target->set_rows(table->get_rows());
		target->set_key_column(table->get_key_column());
	}

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
		const Ref<DataTable> data_table = p_resource;
		if (data_table.is_valid()) {
			Location found;
			found.kind = SNAME("datatable");
			found.row_count = data_table->get_row_count();
			r_locations.push_back(found);
		}
	}
};

// Registry and shared code.

void DataFileTable::_register_builtin_sources() {
	static bool registered = false;
	if (registered) {
		return;
	}
	registered = true;
	register_source("csv", &CSVFile::find, &_data_file_table_create<CSVFile>);
	register_source("document", &DocumentFile::find, &_data_file_table_create<DocumentFile>);
	register_source("ini", &INITableFile::find, &_data_file_table_create<INITableFile>);
	register_source("resource", &ResourceTableFile::find, &_data_file_table_create<ResourceTableFile>);
	register_source("datatable", &DataTableResourceFile::find, &_data_file_table_create<DataTableResourceFile>);
}

void DataFileTable::register_source(const char *p_kind, FindFunc p_find, CreateFunc p_create) {
	ERR_FAIL_NULL(p_create);
	_register_builtin_sources(); // The built-in sources come first.
	for (Factory &factory : factories) {
		if (String(factory.kind) == p_kind) {
			factory.find = p_find;
			factory.create = p_create;
			return;
		}
	}
	factories.push_back({ p_kind, p_find, p_create });
}

Vector<DataFileTable::Location> DataFileTable::find_tables(const Ref<Resource> &p_resource) {
	_register_builtin_sources();
	Vector<Location> locations;
	if (p_resource.is_null()) {
		return locations;
	}
	for (const Factory &factory : factories) {
		if (factory.find) {
			factory.find(p_resource, locations);
		}
	}
	return locations;
}

Ref<DataFileTable> DataFileTable::create_for(const Ref<Resource> &p_resource, const Location &p_location) {
	_register_builtin_sources();
	ERR_FAIL_COND_V(p_resource.is_null(), Ref<DataFileTable>());
	for (const Factory &factory : factories) {
		if (p_location.kind == StringName(factory.kind)) {
			Ref<DataFileTable> file = factory.create();
			file->setup(p_resource, p_location);
			return file;
		}
	}
	ERR_FAIL_V_MSG(Ref<DataFileTable>(), vformat("No data table source of kind \"%s\".", p_location.kind));
}

// At least one record and a key that every record has; a one-record file is a table of one row (#873).
static bool _data_file_table_has_shared_key(const Array &p_records) {
	// A list of unrelated objects is no table to open on double-click ("Open in Data Tables Dock" still opens it).
	if (p_records.is_empty() || p_records[0].get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary first = p_records[0];
	for (const KeyValue<Variant, Variant> &kv : first) {
		bool shared = true;
		for (int idx = 1; idx < p_records.size() && shared; idx++) {
			shared = Dictionary(p_records[idx]).has(kv.key);
		}
		if (shared) {
			return true;
		}
	}
	return false;
}

bool DataFileTable::can_open_automatically(const Ref<Resource> &p_resource) {
	// Text formats only (called for every edited resource: no database is opened here).
	if (ResourceTableFile::is_table_resource(p_resource)) {
		// Catalogs at any size, other resources are converted on opening. The Subtitles dock edits subtitles.
		const String path = p_resource->get_path();
		const bool large = !Object::cast_to<LocalizationCatalog>(p_resource.ptr()) && path.is_resource_file() && FileAccess::exists(path) && FileAccess::get_size(path) > get_max_file_size();
		return !large && !Object::cast_to<Subtitle>(p_resource.ptr());
	}
	if (Object::cast_to<DataTable>(p_resource.ptr())) {
		// A saved table file (`.gdtable`, `.tres`, ...) opens with the file; a table made in the inspector or a script,
		// or a sub-resource of a scene, does not.
		const String path = p_resource->get_path();
		return path.is_resource_file() && !path.contains("::") && (!FileAccess::exists(path) || FileAccess::get_size(path) <= get_max_file_size());
	}
	const TextDataFile *format = Object::cast_to<TextDataFile>(p_resource.ptr());
	if (!format || Object::cast_to<CFG>(p_resource.ptr()) || is_too_large(p_resource)) {
		return false;
	}
	if (Object::cast_to<CSV>(p_resource.ptr())) {
		// Data and translation CSVs; a path CSV (Path,Key,Value) is a tree and opens in the Tree dock (#456).
		return !CSVTreeAdapter::is_path_form(Ref<CSV>(p_resource));
	}
	if (const INI *ini = Object::cast_to<INI>(p_resource.ptr())) {
		// Numbered sections (`[items/0]`, `[items.1]`) are a table (#823 decision of 2026-12-15); named sections are a tree.
		for (const String &section : ini->get_sections()) {
			const String name = INIRecordReader::get_section_table(section);
			if (section.length() > name.length() && section.substr(name.length() + 1).get_slicec('.', 0).get_slicec('/', 0).is_valid_int()) {
				return true;
			}
		}
		return false;
	}
	// A single record with plain values is a table of one row (#823 decision of 2026-12-15).
	const Variant data = format->get_data();
	if (data.get_type() == Variant::DICTIONARY && !Object::cast_to<XML>(p_resource.ptr()) && DataTableRecords::is_single_record(data)) {
		return true;
	}
	const bool xml = Object::cast_to<XML>(p_resource.ptr());
	for (const Location &found : find_tables(p_resource)) {
		if (found.kind != SNAME("document")) {
			continue;
		}
		if (xml) {
			if (found.row_count >= 2) {
				return true;
			}
			continue;
		}
		const Variant container = DataTreeAdapter::create_for(p_resource)->get_container(DataTreeAdapter::split_path(String(found.key)));
		if (container.get_type() == Variant::ARRAY && _data_file_table_has_shared_key(container)) {
			return true;
		}
	}
	return false;
}

int64_t DataFileTable::get_max_file_size() {
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	const int megabytes = settings && settings->has_setting(SETTING_MAX_FILE_SIZE) ? int(settings->get_setting(SETTING_MAX_FILE_SIZE)) : DEFAULT_MAX_FILE_SIZE_MB;
	const int64_t limit = int64_t(MAX(megabytes, 1)) * 1024 * 1024;
	// Above the document limit a file gets no EditorDataDocument, so the docks could not even say it is too large.
	const int64_t document_limit = DataTableLoadTask::get_document_limit();
	return document_limit > 0 ? MIN(limit, document_limit) : limit;
}

bool DataFileTable::is_too_large(const Ref<Resource> &p_resource) {
	const TextDataFile *format = Object::cast_to<TextDataFile>(p_resource.ptr());
	if (!format) {
		return false;
	}
	const int64_t limit = get_max_file_size();
	if (format->get_parsed_text().length() > limit) {
		return true;
	}
	const String path = p_resource->get_path();
	return path.is_resource_file() && FileAccess::exists(path) && FileAccess::get_size(path) > limit;
}

void DataFileTable::setup(const Ref<Resource> &p_resource, const Location &p_location) {
	const Callable callable = callable_mp(this, &DataFileTable::_resource_changed);
	if (resource.is_valid() && resource->is_connected(CoreStringName(changed), callable)) {
		resource->disconnect_changed(callable);
	}
	resource = p_resource;
	location = p_location;
	if (resource.is_valid()) {
		resource->connect_changed(callable);
	}
	reload();
}

void DataFileTable::reload() {
	issue_messages.clear();
	missing_cells.clear();
	dirty = false;
	loading = true;
	origin.clear();
	_load();
	if (origin.size() != (uint32_t)table->get_row_count()) {
		origin.resize(table->get_row_count());
		for (uint32_t i = 0; i < origin.size(); i++) {
			origin[i] = i;
		}
	}
	// Again with the rows: listeners of the signals inside _fill() saw no rows.
	table->emit_signal(SNAME("columns_changed"));
	table->emit_changed();
	loading = false;
}

void DataFileTable::flush() {
	if (!dirty || loading) {
		return;
	}
	dirty = false;
	writing = true;
	_commit();
	writing = false;
	if (!keep_origin) {
		origin.resize(table->get_row_count());
		for (uint32_t i = 0; i < origin.size(); i++) {
			origin[i] = i;
		}
	}
	if (reload_after_commit) {
		reload_after_commit = false;
		reload();
	}
}

void DataFileTable::_resource_changed() {
	if (!writing && !loading) {
		_reload_keeping_edits();
	}
}

void DataFileTable::set_hint_schema(const Ref<DataTableSchema> &p_schema) {
	hint_schema = p_schema;
	if (resource.is_valid()) {
		_reload_keeping_edits();
	}
}

void DataFileTable::_reload_keeping_edits() {
	// A table with edits that are not written yet (keep_origin) keeps its rows over the reload.
	const Array rows = keep_origin ? table->get_rows() : Array();
	const LocalVector<int> old_origin(origin);
	reload();
	if (keep_origin && table->get_rows() != rows) {
		loading = true;
		table->set_rows(rows);
		origin = old_origin;
		table->emit_changed();
		loading = false;
	}
}

Ref<DataTableSchema> DataFileTable::create_schema(const String &p_file_path) const {
	Ref<DataTableSchema> schema;
	schema.instantiate();
	for (int column = 0; column < table->get_column_count(); column++) {
		Ref<DataTableColumn> field;
		field.instantiate();
		field->set_column_name(table->get_column_name(column));
		field->set_value_type(table->get_column_type(column));
		schema->add_column(field);
	}
	schema->set_file_patterns(PackedStringArray({ p_file_path }));
	return schema;
}

Ref<DataTableColumn> DataFileTable::_make_field(const StringName &p_name, Variant::Type p_type) const {
	Ref<DataTableColumn> field;
	field.instantiate();
	field->set_column_name(p_name);
	field->set_value_type(p_type);
	const Ref<DataTableColumn> hint = hint_schema.is_valid() ? hint_schema->get_column(p_name) : Ref<DataTableColumn>();
	if (hint.is_valid()) {
		field->set_hint(hint->get_hint());
		field->set_hint_string(hint->get_hint_string());
		field->set_required(hint->is_required());
	}
	return field;
}

void DataFileTable::_fill(const LocalVector<StringName> &p_names, const LocalVector<Variant::Type> &p_types, const Array &p_rows, bool p_text_cells) {
	TypedArray<DataTableColumn> fields;
	for (uint32_t column = 0; column < p_names.size(); column++) {
		Variant::Type type = p_types[column];
		const Ref<DataTableColumn> hint = hint_schema.is_valid() ? hint_schema->get_column(p_names[column]) : Ref<DataTableColumn>();
		if (hint.is_valid() && hint->get_value_type() != type) {
			// The hint type, when every cell converts (an empty text of a text file is no cell).
			const String key = p_names[column];
			bool converts = true;
			for (int row = 0; row < p_rows.size() && converts; row++) {
				const Dictionary record = p_rows[row];
				const Variant *value = record.getptr(key);
				Variant typed;
				converts = !value || (p_text_cells && value->get_type() == Variant::STRING && String(*value).is_empty()) || DataTableColumn::coerce(hint->get_value_type(), *value, typed);
			}
			if (converts) {
				type = hint->get_value_type();
			}
		}
		if (p_text_cells && type != Variant::STRING && type != Variant::STRING_NAME && type != Variant::NIL) {
			const String key = p_names[column];
			for (int row = 0; row < p_rows.size(); row++) {
				Dictionary record = p_rows[row];
				const Variant *value = record.getptr(key);
				if (value && value->get_type() == Variant::STRING && String(*value).is_empty()) {
					record.erase(key);
				}
			}
		}
		fields.push_back(_make_field(p_names[column], type));
	}
	// A column without any cell is not in the file (no format writes an empty column): a reload keeps it at its place,
	// so the table keeps the shape its operations were applied to and undo/redo stay in order (#873).
	for (int column = 0; column < table->get_column_count(); column++) {
		const StringName name = table->get_column_name(column);
		if (p_names.find(name) != -1) {
			continue;
		}
		bool empty = true;
		for (int row = 0; row < table->get_row_count() && empty; row++) {
			empty = !table->has_cell(row, column);
		}
		if (empty) {
			fields.insert(MIN(column, fields.size()), _make_field(name, table->get_column_type(column)));
		}
	}
	Ref<DataTableSchema> own;
	own.instantiate();
	own->set_columns(fields);
	table->clear_rows();
	table->set_schema(own);
	table->set_rows(p_rows);
}

void DataFileTable::_commit_data(const Variant &p_data) {
	if (TextDataFile *format = Object::cast_to<TextDataFile>(resource.ptr())) {
		format->set_data(p_data);
	}
}

// New rows without a Key get one, so a row can be added before its Key is typed.
void DataFileTable::_name_new_keys() {
	HashSet<String> used;
	for (int row = 0; row < table->get_row_count(); row++) {
		if (table->has_cell(row, 0)) {
			used.insert(DataTableColumn::value_to_text(table->get_cell(row, 0)));
		}
	}
	loading = true; // Not an edit of the user.
	for (int row = 0; row < table->get_row_count(); row++) {
		if (!table->has_cell(row, 0)) {
			String key = "new_key";
			for (int count = 2; used.has(key); count++) {
				key = "new_key_" + itos(count);
			}
			used.insert(key);
			table->set_cell(row, 0, key);
		}
	}
	loading = false;
}

String DataFileTable::_get_text() const {
	if (const TextDataFile *format = Object::cast_to<TextDataFile>(resource.ptr())) {
		const String text = format->get_parsed_text();
		return text.is_empty() ? format->encode_to_text() : text;
	}
	if (const TextFile *file = Object::cast_to<TextFile>(resource.ptr())) {
		return file->get_text(); // A text file that is no data file (Markdown, #617): the text is the data.
	}
	return String();
}

String DataFileTable::get_kept_text() const {
	if (const TextDataFile *format = Object::cast_to<TextDataFile>(resource.ptr())) {
		return format->get_parsed_text();
	}
	return String();
}

bool DataFileTable::_set_text(const String &p_text) {
	Error err = ERR_UNAVAILABLE;
	writing = true;
	if (TextDataFile *format = Object::cast_to<TextDataFile>(resource.ptr())) {
		err = format->parse(p_text, true); // Emits `changed`.
	} else if (TextFile *file = Object::cast_to<TextFile>(resource.ptr())) {
		file->set_text(p_text);
		err = OK;
	}
	writing = false;
	reload();
	return err == OK;
}

DataFileTable::CellState DataFileTable::get_cell_state(int p_row, int p_column) const {
	const int64_t key = _data_file_table_cell_key(p_row, p_column);
	if (!issue_messages.has(key)) {
		return CELL_STATE_NONE;
	}
	return missing_cells.has(key) ? CELL_STATE_MISSING : CELL_STATE_INVALID;
}

String DataFileTable::get_cell_message(int p_row, int p_column) const {
	const String *message = issue_messages.getptr(_data_file_table_cell_key(p_row, p_column));
	return message ? *message : String();
}

void DataFileTable::set_issues(const Ref<DataTableValidation> &p_issues, bool p_empty_as_missing) {
	issue_messages.clear();
	missing_cells.clear();
	for (int i = 0; p_issues.is_valid() && i < p_issues->get_issue_count(); i++) {
		const int row = p_issues->get_issue_row(i);
		int column = p_issues->get_issue_column(i);
		if (column < 0) {
			column = find_column(p_issues->get_issue_column_name(i));
		}
		if (row < 0 || row >= get_row_count() || column < 0 || column >= get_column_count()) {
			continue;
		}
		const int64_t key = _data_file_table_cell_key(row, column);
		String &message = issue_messages[key];
		// A cell is a gap only while all its issues are gaps.
		const bool missing = p_empty_as_missing && p_issues->get_issue_kind(i) == DataTableValidation::ISSUE_KIND_EMPTY_REQUIRED;
		if (missing && (message.is_empty() || missing_cells.has(key))) {
			missing_cells.insert(key);
		} else {
			missing_cells.erase(key);
		}
		message += (message.is_empty() ? "" : "\n") + p_issues->get_issue_message(i);
	}
	table->emit_signal(SNAME("cells_changed"), 0, 0, get_row_count(), get_column_count());
}
