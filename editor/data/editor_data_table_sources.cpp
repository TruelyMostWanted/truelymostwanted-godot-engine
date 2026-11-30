/**************************************************************************/
/*  editor_data_table_sources.cpp                                         */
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

#include "editor_data_table_sources.h"

#include "core/io/csv_format.h"
#include "core/io/csv_reader.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/text_data_format.h"
#include "core/io/xml_format.h"
#include "core/string/localization_catalog.h"
#include "core/templates/hash_set.h"

// The value converted to the column type when it converts, else as it is (the cell then shows the file's value).
static Variant _editor_data_table_typed(Variant::Type p_type, const Variant &p_value) {
	Variant typed;
	return DataTableColumn::coerce(p_type, p_value, typed) ? typed : p_value;
}

// Adds the keys of `p_fields` to the columns: first-seen order, a type when all values agree, else Variant.
static void _editor_data_table_collect_keys(const Dictionary &p_fields, LocalVector<Variant> &r_keys, LocalVector<Variant::Type> &r_types, HashMap<Variant, int> &r_index) {
	for (const KeyValue<Variant, Variant> &kv : p_fields) {
		const int *column = r_index.getptr(kv.key);
		if (column == nullptr) {
			r_index[kv.key] = r_keys.size();
			r_keys.push_back(kv.key);
			r_types.push_back(DataTableColumn::is_data_type(kv.value.get_type()) ? kv.value.get_type() : Variant::NIL);
		} else if (r_types[*column] != kv.value.get_type()) {
			r_types[*column] = Variant::NIL;
		}
	}
}

// A copy of `p_fields` with `p_old` renamed to `p_new`, in the same place.
static Dictionary _editor_data_table_rename_key(const Dictionary &p_fields, const Variant &p_old, const Variant &p_new) {
	Dictionary renamed;
	for (const KeyValue<Variant, Variant> &kv : p_fields) {
		renamed[kv.key == p_old ? p_new : kv.key] = kv.value;
	}
	return renamed;
}

// The same value of the same type: writing it would change nothing in the file.
static bool _editor_data_table_same(const Dictionary &p_fields, const Variant &p_key, const Variant &p_value) {
	const Variant *value = p_fields.getptr(p_key);
	return value && value->get_type() == p_value.get_type() && *value == p_value;
}

// CSVDataTable

void CSVDataTable::find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
	const Ref<CSV> data_csv = p_resource;
	if (data_csv.is_valid()) {
		Location table;
		table.kind = SNAME("csv");
		table.row_count = data_csv->get_row_count();
		r_locations.push_back(table);
	}
}

void CSVDataTable::_load() {
	csv = resource;
	TypedArray<DataTableColumn> fields;
	if (csv.is_valid()) {
		const PackedStringArray header = csv->get_header();
		const int count = csv->get_column_count();
		for (int column = 0; column < count; column++) {
			const String title = column < header.size() ? header[column] : String();
			fields.push_back(_make_field(title.is_empty() ? itos(column + 1) : title, Variant::STRING));
		}
	}
	_set_columns(fields);
}

Array CSVDataTable::_rows() const {
	return csv->get_data();
}

void CSVDataTable::_commit() {
	_commit_data(_rows());
}

int CSVDataTable::_get_source_row_count() const {
	return csv.is_valid() ? csv->get_row_count() : 0;
}

Variant CSVDataTable::_get_cell(int p_row, int p_column) const {
	return _editor_data_table_typed(get_column_type(p_column), csv->get_cell(p_row, p_column));
}

bool CSVDataTable::_has_cell(int p_row, int p_column) const {
	const PackedStringArray cells = csv->get_row(p_row);
	if (p_column >= cells.size()) {
		return false;
	}
	const Variant::Type type = get_column_type(p_column);
	return type == Variant::STRING || type == Variant::NIL || !cells[p_column].is_empty();
}

void CSVDataTable::_set_cell(int p_row, int p_column, const Variant &p_value) {
	const String text = DataTableColumn::value_to_text(p_value);
	Array rows = _rows();
	PackedStringArray cells = rows[p_row];
	if (p_column < cells.size() && cells[p_column] == text) {
		return;
	}
	if (p_column >= cells.size()) {
		cells.resize(p_column + 1);
	}
	cells.set(p_column, text);
	rows[p_row] = cells;
	dirty = true;
}

void CSVDataTable::_erase_cell(int p_row, int p_column) {
	Array rows = _rows();
	PackedStringArray cells = rows[p_row];
	if (p_column >= cells.size()) {
		return;
	}
	cells.set(p_column, String());
	// The last cell goes with the empty cells before it: the row is as short as before the cell was set.
	if (p_column == cells.size() - 1) {
		int size = cells.size();
		while (size > 1 && cells[size - 1].is_empty()) {
			size--;
		}
		cells.resize(size);
	}
	rows[p_row] = cells;
	dirty = true;
}

void CSVDataTable::_insert_rows(int p_row, int p_count) {
	// One empty cell per column: an empty row would be a blank line, which parsing the text again drops.
	PackedStringArray empty_cells;
	empty_cells.resize(get_column_count());
	Array rows = _rows();
	for (int i = 0; i < p_count; i++) {
		rows.insert(p_row, empty_cells);
	}
	dirty = true;
}

void CSVDataTable::_remove_rows(int p_row, int p_count) {
	Array rows = _rows();
	for (int i = 0; i < p_count; i++) {
		rows.remove_at(p_row);
	}
	dirty = true;
}

void CSVDataTable::_insert_column(int p_column) {
	if (loading) {
		return;
	}
	writing = true;
	// A CSV without a header stays without one.
	csv->insert_column(p_column, csv->get_header().is_empty() ? String() : String(get_column_name(p_column)));
	writing = false;
}

void CSVDataTable::_remove_column(int p_column) {
	if (loading) {
		return;
	}
	writing = true;
	csv->remove_column(p_column);
	writing = false;
}

void CSVDataTable::_rename_column(int p_column, const StringName &p_name) {
	PackedStringArray header = csv->get_header();
	if (p_column >= header.size()) {
		return; // Only the title: a CSV without a header stays without one.
	}
	header.set(p_column, p_name);
	writing = true;
	csv->set_header(header);
	writing = false;
}

EditorDataTable::CellState CSVDataTable::get_cell_state(int p_row, int p_column) const {
	const CellState state = EditorDataTable::get_cell_state(p_row, p_column);
	if (state != CELL_STATE_NONE || !has_cell(p_row, p_column)) {
		return state;
	}
	Variant typed;
	return DataTableColumn::coerce(get_column_type(p_column), csv->get_cell(p_row, p_column), typed) ? CELL_STATE_NONE : CELL_STATE_INVALID;
}

String CSVDataTable::get_cell_message(int p_row, int p_column) const {
	const String message = EditorDataTable::get_cell_message(p_row, p_column);
	if (message.is_empty() && get_cell_state(p_row, p_column) == CELL_STATE_INVALID) {
		return vformat(TTR("\"%s\" is not a value of type %s."), csv->get_cell(p_row, p_column), Variant::get_type_name(get_column_type(p_column)));
	}
	return message;
}

// CSVReaderDataTable

void CSVReaderDataTable::_load() {
	blocks.clear();
	block_order.clear();
	rows = 0;
	reader = resource.is_valid() ? CSVReader::open(resource->get_path()) : Ref<CSVReader>();
	TypedArray<DataTableColumn> fields;
	if (reader.is_valid()) {
		rows = MAX(0, reader->count_rows());
		for (const String &title : reader->get_header()) {
			fields.push_back(_make_field(title, Variant::STRING));
		}
	}
	_set_columns(fields);
}

PackedStringArray CSVReaderDataTable::_get_row(int p_row) const {
	const int block = p_row / BLOCK_ROWS;
	if (!blocks.has(block)) {
		if ((int)block_order.size() >= MAX_BLOCKS) {
			blocks.erase(block_order[0]);
			block_order.remove_at(0);
		}
		reader->seek_row(block * BLOCK_ROWS);
		blocks[block] = reader->read_rows(BLOCK_ROWS);
		block_order.push_back(block);
	}
	const Array &block_rows = blocks[block];
	const int index = p_row % BLOCK_ROWS;
	return index < block_rows.size() ? PackedStringArray(block_rows[index]) : PackedStringArray();
}

Variant CSVReaderDataTable::_get_cell(int p_row, int p_column) const {
	const PackedStringArray cells = _get_row(p_row);
	return _editor_data_table_typed(get_column_type(p_column), p_column < cells.size() ? cells[p_column] : String());
}

bool CSVReaderDataTable::_has_cell(int p_row, int p_column) const {
	return p_column < _get_row(p_row).size();
}

void CSVReaderDataTable::_set_cell(int p_row, int p_column, const Variant &p_value) {
	ERR_FAIL_MSG("A CSV file opened for reading is read only.");
}

void CSVReaderDataTable::_insert_rows(int p_row, int p_count) {
	ERR_FAIL_MSG("A CSV file opened for reading is read only.");
}

void CSVReaderDataTable::_remove_rows(int p_row, int p_count) {
	ERR_FAIL_MSG("A CSV file opened for reading is read only.");
}

void CSVReaderDataTable::_insert_column(int p_column) {
	ERR_FAIL_COND_MSG(!loading, "A CSV file opened for reading is read only.");
}

void CSVReaderDataTable::_remove_column(int p_column) {
	ERR_FAIL_COND_MSG(!loading, "A CSV file opened for reading is read only.");
}

// RecordsDataTable

bool RecordsDataTable::_is_records(const Variant &p_value) {
	// A non-empty array of dictionaries, at least one with a field.
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array values = p_value;
	bool has_field = false;
	for (const Variant &value : values) {
		if (value.get_type() != Variant::DICTIONARY) {
			return false;
		}
		has_field = has_field || !Dictionary(value).is_empty();
	}
	return has_field;
}

bool RecordsDataTable::has_shared_key(const Array &p_records) {
	// A list of unrelated objects is no table to open on double-click ("Open in Data Tables Dock" still opens it).
	if (p_records.size() < 2) {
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

void RecordsDataTable::find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
	Resource *res = p_resource.ptr();
	if ((!Object::cast_to<JSON>(res) && !Object::cast_to<TextDataFormat>(res)) || Object::cast_to<CSV>(res) || Object::cast_to<INI>(res) || Object::cast_to<XML>(res)) {
		return;
	}
	// YAML (a module, so called by name): with several documents, a table edit would encode the first document
	// only and the others would be lost.
	if (res->has_method(SNAME("get_document_count")) && int(res->call(SNAME("get_document_count"))) > 1) {
		return;
	}
	// An array of dictionaries at the root or under a top-level key (TOML arrays of tables).
	const Variant file_data = _get_resource_data(p_resource);
	if (_is_records(file_data)) {
		Location table;
		table.kind = SNAME("records");
		table.row_count = Array(file_data).size();
		r_locations.push_back(table);
	} else if (file_data.get_type() == Variant::DICTIONARY) {
		const Dictionary root = file_data;
		for (const KeyValue<Variant, Variant> &kv : root) {
			if (_is_records(kv.value)) {
				Location table;
				table.kind = SNAME("records");
				table.key = kv.key;
				table.name = String(kv.key);
				table.row_count = Array(kv.value).size();
				r_locations.push_back(table);
			}
		}
	}
}

void RecordsDataTable::_load() {
	data = _get_resource_data(resource);
	records = Array();
	if (location.key.get_type() == Variant::NIL) {
		if (data.get_type() == Variant::ARRAY) {
			records = Array(data);
		}
	} else if (data.get_type() == Variant::DICTIONARY && Dictionary(data).get(location.key, Variant()).get_type() == Variant::ARRAY) {
		records = Array(Dictionary(data)[location.key]);
	}
	keys.clear();
	LocalVector<Variant::Type> types;
	HashMap<Variant, int> index;
	for (const Variant &record : records) {
		if (record.get_type() == Variant::DICTIONARY) {
			_editor_data_table_collect_keys(record, keys, types, index);
		}
	}
	TypedArray<DataTableColumn> fields;
	for (uint32_t i = 0; i < keys.size(); i++) {
		fields.push_back(_make_field(String(keys[i]), types[i]));
	}
	_set_columns(fields);
}

Variant RecordsDataTable::_get_cell(int p_row, int p_column) const {
	return _editor_data_table_typed(get_column_type(p_column), _record(p_row).get(keys[p_column], Variant()));
}

bool RecordsDataTable::_has_cell(int p_row, int p_column) const {
	return _record(p_row).has(keys[p_column]);
}

void RecordsDataTable::_set_cell(int p_row, int p_column, const Variant &p_value) {
	Dictionary record = _record(p_row);
	if (_editor_data_table_same(record, keys[p_column], p_value)) {
		return;
	}
	record[keys[p_column]] = p_value;
	dirty = true;
}

void RecordsDataTable::_erase_cell(int p_row, int p_column) {
	Dictionary record = _record(p_row);
	record.erase(keys[p_column]);
	dirty = true;
}

void RecordsDataTable::_insert_rows(int p_row, int p_count) {
	for (int i = 0; i < p_count; i++) {
		records.insert(p_row, Dictionary());
	}
	dirty = true;
}

void RecordsDataTable::_remove_rows(int p_row, int p_count) {
	for (int i = 0; i < p_count; i++) {
		records.remove_at(p_row);
	}
	dirty = true;
}

void RecordsDataTable::_insert_column(int p_column) {
	if (!loading) {
		keys.insert(p_column, String(get_column_name(p_column))); // No cells: nothing changes in the file.
	}
}

void RecordsDataTable::_remove_column(int p_column) {
	if (loading) {
		return;
	}
	for (const Variant &record : records) {
		Dictionary(record).erase(keys[p_column]);
	}
	keys.remove_at(p_column);
	dirty = true;
}

void RecordsDataTable::_rename_column(int p_column, const StringName &p_name) {
	const Variant new_key = String(p_name);
	for (int row = 0; row < records.size(); row++) {
		if (_record(row).has(keys[p_column])) {
			records[row] = _editor_data_table_rename_key(_record(row), keys[p_column], new_key);
		}
	}
	keys[p_column] = new_key;
	dirty = true;
}

bool RecordsDataTable::_retype_column(int p_column, Variant::Type p_type) {
	// Values that do not convert stay as they are; validation shows them.
	for (const Variant &record : records) {
		Dictionary fields = record;
		if (fields.has(keys[p_column])) {
			fields[keys[p_column]] = _editor_data_table_typed(p_type, fields[keys[p_column]]);
		}
	}
	dirty = true;
	return true;
}

// INISectionsDataTable

void INISectionsDataTable::find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
	const Ref<INI> ini = p_resource;
	if (ini.is_null() || ini->get_data().get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary data = ini->get_data();
	if (data.is_empty()) {
		return;
	}
	Location table;
	table.kind = SNAME("sections");
	table.row_count = data.size();
	r_locations.push_back(table);
	// Lists (#463): the sections [Name/0] .. [Name/n-1], all of them.
	HashMap<String, int> items;
	Vector<String> lists;
	for (const KeyValue<Variant, Variant> &kv : data) {
		const String section = kv.key;
		const int slash = section.rfind_char('/');
		if (slash > 0 && section.substr(slash + 1).is_valid_int()) {
			const String list = section.left(slash);
			if (!items.has(list)) {
				lists.push_back(list);
				items[list] = 0;
			}
			items[list]++;
		}
	}
	for (const String &list : lists) {
		bool complete = true;
		for (int i = 0; i < items[list] && complete; i++) {
			complete = data.has(list + "/" + itos(i));
		}
		if (complete) {
			Location list_table;
			list_table.kind = SNAME("sections");
			list_table.key = list;
			list_table.name = list;
			list_table.row_count = items[list];
			r_locations.push_back(list_table);
		}
	}
}

void INISectionsDataTable::_load() {
	const Ref<INI> ini = resource;
	sections = ini.is_valid() && ini->get_data().get_type() == Variant::DICTIONARY ? Dictionary(ini->get_data()) : Dictionary();
	names.clear();
	rows = Array();
	if (_is_list()) {
		const String list = location.key;
		for (int i = 0; sections.has(list + "/" + itos(i)); i++) {
			names.push_back(list + "/" + itos(i));
			rows.push_back(sections[names[i]]);
		}
	} else {
		for (const KeyValue<Variant, Variant> &kv : sections) {
			names.push_back(kv.key);
			rows.push_back(kv.value);
		}
	}
	keys.clear();
	LocalVector<Variant::Type> types;
	HashMap<Variant, int> index;
	TypedArray<DataTableColumn> fields;
	if (!_is_list()) {
		keys.push_back(Variant()); // The Section column.
		types.push_back(Variant::STRING);
	}
	for (const Variant &row : rows) {
		if (row.get_type() == Variant::DICTIONARY) {
			_editor_data_table_collect_keys(row, keys, types, index);
		}
	}
	for (uint32_t i = 0; i < keys.size(); i++) {
		fields.push_back(_make_field(keys[i].get_type() == Variant::NIL ? String(SECTION_COLUMN) : String(keys[i]), types[i]));
	}
	_set_columns(fields);
}

String INISectionsDataTable::_new_section_name() const {
	String section = "section";
	for (int i = 2; sections.has(section) || names.has(section); i++) {
		section = "section_" + itos(i);
	}
	return section;
}

void INISectionsDataTable::_commit() {
	Dictionary next;
	if (_is_list()) {
		// The items take the place of the first item; the other sections stay where they are.
		const String prefix = String(location.key) + "/";
		bool written = false;
		for (const KeyValue<Variant, Variant> &kv : sections) {
			const String section = kv.key;
			const bool item = section.begins_with(prefix) && section.substr(prefix.length()).is_valid_int();
			if (!item) {
				next[kv.key] = kv.value;
			} else if (!written) {
				written = true;
				for (int i = 0; i < rows.size(); i++) {
					next[prefix + itos(i)] = rows[i];
				}
			}
		}
		for (int i = 0; !written && i < rows.size(); i++) {
			next[prefix + itos(i)] = rows[i];
		}
		names.clear();
		for (int i = 0; i < rows.size(); i++) {
			names.push_back(prefix + itos(i));
		}
	} else {
		for (int i = 0; i < rows.size(); i++) {
			next[names[i]] = rows[i];
		}
	}
	sections = next;
	_commit_data(sections);
}

Variant INISectionsDataTable::_get_cell(int p_row, int p_column) const {
	const Variant value = _is_section_column(p_column) ? Variant(names[p_row]) : _row(p_row).get(keys[p_column], Variant());
	return _editor_data_table_typed(get_column_type(p_column), value);
}

bool INISectionsDataTable::_has_cell(int p_row, int p_column) const {
	return _is_section_column(p_column) || _row(p_row).has(keys[p_column]);
}

void INISectionsDataTable::_set_cell(int p_row, int p_column, const Variant &p_value) {
	if (_is_section_column(p_column)) {
		// Renames the section in its place.
		const String section = DataTableColumn::value_to_text(p_value);
		if (section == names[p_row]) {
			return;
		}
		ERR_FAIL_COND_MSG(section.is_empty(), "A section needs a name.");
		ERR_FAIL_COND_MSG(names.has(section), vformat("The file already has a section \"%s\".", section));
		names.set(p_row, section);
	} else {
		Dictionary row = _row(p_row);
		if (_editor_data_table_same(row, keys[p_column], p_value)) {
			return;
		}
		row[keys[p_column]] = p_value;
	}
	dirty = true;
}

void INISectionsDataTable::_erase_cell(int p_row, int p_column) {
	ERR_FAIL_COND_MSG(_is_section_column(p_column), "A section needs a name.");
	Dictionary row = _row(p_row);
	row.erase(keys[p_column]);
	dirty = true;
}

void INISectionsDataTable::_insert_rows(int p_row, int p_count) {
	for (int i = 0; i < p_count; i++) {
		names.insert(p_row + i, _is_list() ? String() : _new_section_name()); // List items are renumbered.
		rows.insert(p_row + i, Dictionary());
	}
	dirty = true;
}

void INISectionsDataTable::_remove_rows(int p_row, int p_count) {
	for (int i = 0; i < p_count; i++) {
		names.remove_at(p_row);
		rows.remove_at(p_row);
	}
	dirty = true;
}

void INISectionsDataTable::_insert_column(int p_column) {
	if (!loading) {
		keys.insert(p_column, String(get_column_name(p_column)));
	}
}

void INISectionsDataTable::_remove_column(int p_column) {
	if (loading) {
		return;
	}
	if (!_is_section_column(p_column)) {
		for (const Variant &row : rows) {
			Dictionary(row).erase(keys[p_column]);
		}
	}
	keys.remove_at(p_column);
	dirty = true;
}

void INISectionsDataTable::_rename_column(int p_column, const StringName &p_name) {
	if (_is_section_column(p_column)) {
		return; // Only the title.
	}
	const Variant new_key = String(p_name);
	for (int row = 0; row < rows.size(); row++) {
		if (_row(row).has(keys[p_column])) {
			rows[row] = _editor_data_table_rename_key(_row(row), keys[p_column], new_key);
		}
	}
	keys[p_column] = new_key;
	dirty = true;
}

bool INISectionsDataTable::_retype_column(int p_column, Variant::Type p_type) {
	if (_is_section_column(p_column)) {
		return true; // Section names stay text.
	}
	for (const Variant &row : rows) {
		Dictionary values = row;
		if (values.has(keys[p_column])) {
			values[keys[p_column]] = _editor_data_table_typed(p_type, values[keys[p_column]]);
		}
	}
	dirty = true;
	return true;
}

// XMLElementsDataTable

bool XMLElementsDataTable::_is_text_element(const Variant &p_node) {
	if (p_node.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary element = p_node;
	if (!Dictionary(element.get(XML::KEY_ATTRIBUTES, Dictionary())).is_empty()) {
		return false;
	}
	for (const Variant &child : Array(element.get(XML::KEY_CHILDREN, Array()))) {
		if (child.get_type() == Variant::DICTIONARY) {
			return false;
		}
	}
	return true;
}

int XMLElementsDataTable::_find_child(const Dictionary &p_element, const String &p_tag) {
	const Array children = p_element.get(XML::KEY_CHILDREN, Array());
	for (int i = 0; i < children.size(); i++) {
		if (_is_text_element(children[i]) && Dictionary(children[i]).get(XML::KEY_NAME, String()) == p_tag) {
			return i;
		}
	}
	return -1;
}

void XMLElementsDataTable::_find_in(const Dictionary &p_element, const PackedInt32Array &p_path, const String &p_tags, Vector<Location> &r_locations) {
	// A tag is a table when one of its elements has an attribute or a text-only child element.
	const Array children = p_element.get(XML::KEY_CHILDREN, Array());
	Vector<String> tags;
	HashMap<String, int> counts;
	HashMap<String, bool> tables;
	for (const Variant &child : children) {
		if (child.get_type() != Variant::DICTIONARY) {
			continue; // Text and comments between the elements.
		}
		const Dictionary element = child;
		const String child_tag = element.get(XML::KEY_NAME, String());
		if (!counts.has(child_tag)) {
			tags.push_back(child_tag);
			counts[child_tag] = 0;
			tables[child_tag] = false;
		}
		counts[child_tag]++;
		bool record = !Dictionary(element.get(XML::KEY_ATTRIBUTES, Dictionary())).is_empty();
		for (const Variant &grandchild : Array(element.get(XML::KEY_CHILDREN, Array()))) {
			record = record || (grandchild.get_type() == Variant::DICTIONARY && _is_text_element(grandchild));
		}
		tables[child_tag] = tables[child_tag] || record;
	}
	for (const String &child_tag : tags) {
		if (tables[child_tag]) {
			Location table;
			table.kind = SNAME("elements");
			table.key = p_path.is_empty() ? Variant(child_tag) : Variant(Array({ p_path, child_tag }));
			table.name = p_tags + child_tag;
			table.row_count = counts[child_tag];
			r_locations.push_back(table);
		}
	}
	// Tables further down: in the elements that are not rows themselves.
	if (p_path.size() >= 8) {
		return;
	}
	for (int i = 0; i < children.size(); i++) {
		if (children[i].get_type() == Variant::DICTIONARY) {
			const Dictionary element = children[i];
			const String child_tag = element.get(XML::KEY_NAME, String());
			if (!tables[child_tag]) {
				PackedInt32Array path = p_path;
				path.push_back(i);
				_find_in(element, path, p_tags + child_tag + "/", r_locations);
			}
		}
	}
}

void XMLElementsDataTable::find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
	const Ref<XML> xml = p_resource;
	if (xml.is_valid() && xml->get_data().get_type() == Variant::DICTIONARY) {
		_find_in(xml->get_data(), PackedInt32Array(), String(), r_locations);
	}
}

void XMLElementsDataTable::_load() {
	const Ref<XML> xml = resource;
	parent = xml.is_valid() && xml->get_data().get_type() == Variant::DICTIONARY ? Dictionary(xml->get_data()) : Dictionary();
	PackedInt32Array path;
	if (location.key.get_type() == Variant::ARRAY) {
		path = PackedInt32Array(Array(location.key)[0]);
		tag = String(Array(location.key)[1]);
	} else {
		tag = String(location.key);
	}
	// The tags of the path too (the table's name): rows inserted further up move the indices.
	const PackedStringArray tags = location.name.split("/");
	for (int step = 0; step < path.size(); step++) {
		const Array children = parent.get(XML::KEY_CHILDREN, Array());
		const int index = path[step];
		const bool found = index < children.size() && children[index].get_type() == Variant::DICTIONARY && step < tags.size() && String(Dictionary(children[index]).get(XML::KEY_NAME, String())) == tags[step];
		parent = found ? Dictionary(children[index]) : Dictionary();
	}
	rows = Array();
	for (const Variant &child : Array(parent.get(XML::KEY_CHILDREN, Array()))) {
		if (child.get_type() == Variant::DICTIONARY && Dictionary(child).get(XML::KEY_NAME, String()) == tag) {
			rows.push_back(child);
		}
	}
	// Attributes first, then the text-only child elements; an attribute wins over an element of the same name.
	names.clear();
	element_columns.clear();
	HashSet<String> seen;
	for (int pass = 0; pass < 2; pass++) {
		for (const Variant &row : rows) {
			const Dictionary element = row;
			if (pass == 0) {
				for (const KeyValue<Variant, Variant> &kv : Dictionary(element.get(XML::KEY_ATTRIBUTES, Dictionary()))) {
					if (!seen.has(kv.key)) {
						seen.insert(kv.key);
						names.push_back(kv.key);
						element_columns.push_back(false);
					}
				}
				continue;
			}
			for (const Variant &child : Array(element.get(XML::KEY_CHILDREN, Array()))) {
				const String child_tag = child.get_type() == Variant::DICTIONARY ? String(Dictionary(child).get(XML::KEY_NAME, String())) : String();
				if (_is_text_element(child) && !seen.has(child_tag)) {
					seen.insert(child_tag);
					names.push_back(child_tag);
					element_columns.push_back(true);
				}
			}
		}
	}
	TypedArray<DataTableColumn> fields;
	for (const String &column_name : names) {
		fields.push_back(_make_field(column_name, Variant::STRING));
	}
	_set_columns(fields);
}

void XMLElementsDataTable::_commit() {
	writing = true;
	Ref<XML>(resource)->notify_tree_changed();
	writing = false;
}

Variant XMLElementsDataTable::_get_cell(int p_row, int p_column) const {
	const Dictionary row = _row(p_row);
	const Dictionary attributes = row.get(XML::KEY_ATTRIBUTES, Dictionary());
	String text;
	if (attributes.has(names[p_column])) {
		text = String(attributes[names[p_column]]);
	} else {
		const int child = _find_child(row, names[p_column]);
		text = child < 0 ? String() : String(Dictionary(Array(row[XML::KEY_CHILDREN])[child]).get(XML::KEY_TEXT, String()));
	}
	return _editor_data_table_typed(get_column_type(p_column), text);
}

bool XMLElementsDataTable::_has_cell(int p_row, int p_column) const {
	const Dictionary row = _row(p_row);
	return Dictionary(row.get(XML::KEY_ATTRIBUTES, Dictionary())).has(names[p_column]) || _find_child(row, names[p_column]) >= 0;
}

void XMLElementsDataTable::_set_cell(int p_row, int p_column, const Variant &p_value) {
	Dictionary row = _row(p_row);
	if (!row.has(XML::KEY_ATTRIBUTES)) {
		row[XML::KEY_ATTRIBUTES] = Dictionary();
	}
	if (!row.has(XML::KEY_CHILDREN)) {
		row[XML::KEY_CHILDREN] = Array();
	}
	Dictionary attributes = row[XML::KEY_ATTRIBUTES];
	Array children = row[XML::KEY_CHILDREN];
	const String text = DataTableColumn::value_to_text(p_value);
	const int child = _find_child(row, names[p_column]);
	if (attributes.has(names[p_column]) || (child < 0 && !element_columns[p_column])) {
		attributes[names[p_column]] = text;
	} else if (child >= 0) {
		// The text is a child of the element too: XMLElement replaces both.
		XMLElement::create_view(children[child], ObjectID())->set_text(text);
	} else {
		Dictionary element;
		element[XML::KEY_NAME] = names[p_column];
		element[XML::KEY_ATTRIBUTES] = Dictionary();
		element[XML::KEY_CHILDREN] = text.is_empty() ? Array() : Array({ text });
		element[XML::KEY_TEXT] = text;
		children.push_back(element);
	}
	dirty = true;
}

void XMLElementsDataTable::_erase_cell(int p_row, int p_column) {
	Dictionary row = _row(p_row);
	Dictionary attributes = row.get(XML::KEY_ATTRIBUTES, Dictionary());
	if (attributes.has(names[p_column])) {
		attributes.erase(names[p_column]);
	} else {
		Array children = row.get(XML::KEY_CHILDREN, Array());
		children.remove_at(_find_child(row, names[p_column]));
	}
	dirty = true;
}

void XMLElementsDataTable::_insert_rows(int p_row, int p_count) {
	if (!parent.has(XML::KEY_CHILDREN)) {
		parent[XML::KEY_CHILDREN] = Array();
	}
	Array children = parent[XML::KEY_CHILDREN];
	// Before the row at p_row, or after the last row.
	const Dictionary anchor = rows.is_empty() ? Dictionary() : Dictionary(rows[MIN(p_row, rows.size() - 1)]);
	int at = children.size();
	for (int i = 0; i < children.size() && !anchor.is_empty(); i++) {
		if (children[i].get_type() == Variant::DICTIONARY && Dictionary(children[i]).id() == anchor.id()) {
			at = p_row < rows.size() ? i : i + 1;
			break;
		}
	}
	for (int i = 0; i < p_count; i++) {
		Dictionary element;
		element[XML::KEY_NAME] = tag;
		element[XML::KEY_ATTRIBUTES] = Dictionary();
		element[XML::KEY_CHILDREN] = Array();
		element[XML::KEY_TEXT] = String();
		children.insert(at + i, element);
		rows.insert(p_row + i, element);
	}
	dirty = true;
}

void XMLElementsDataTable::_remove_rows(int p_row, int p_count) {
	Array children = parent.get(XML::KEY_CHILDREN, Array());
	for (int r = p_row; r < p_row + p_count; r++) {
		const void *id = _row(r).id();
		for (int i = 0; i < children.size(); i++) {
			if (children[i].get_type() == Variant::DICTIONARY && Dictionary(children[i]).id() == id) {
				children.remove_at(i);
				break;
			}
		}
	}
	for (int i = 0; i < p_count; i++) {
		rows.remove_at(p_row);
	}
	dirty = true;
}

void XMLElementsDataTable::_insert_column(int p_column) {
	if (!loading) {
		names.insert(p_column, get_column_name(p_column));
		element_columns.insert(p_column, false); // New columns are attributes.
	}
}

void XMLElementsDataTable::_remove_column(int p_column) {
	if (loading) {
		return;
	}
	for (int row = 0; row < rows.size(); row++) {
		if (_has_cell(row, p_column)) {
			_erase_cell(row, p_column);
		}
	}
	names.remove_at(p_column);
	element_columns.remove_at(p_column);
	dirty = true;
}

void XMLElementsDataTable::_rename_column(int p_column, const StringName &p_name) {
	const String new_name = p_name;
	for (const Variant &row_element : rows) {
		Dictionary row = row_element;
		const Dictionary attributes = row.get(XML::KEY_ATTRIBUTES, Dictionary());
		if (attributes.has(names[p_column])) {
			row[XML::KEY_ATTRIBUTES] = _editor_data_table_rename_key(attributes, names[p_column], new_name);
		}
		const int child = _find_child(row, names[p_column]);
		if (child >= 0) {
			const Array children = row[XML::KEY_CHILDREN];
			Dictionary element = children[child];
			element[XML::KEY_NAME] = new_name;
		}
	}
	names[p_column] = new_name;
	dirty = true;
}

// LocalizationCatalogDataTable

void LocalizationCatalogDataTable::find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
	const Ref<LocalizationCatalog> found_catalog = p_resource;
	if (found_catalog.is_valid()) {
		Location table;
		table.kind = SNAME("catalog");
		table.row_count = found_catalog->get_key_count();
		r_locations.push_back(table);
	}
}

bool LocalizationCatalogDataTable::_is_text() const {
	return Object::cast_to<TextLocalizationCatalog>(catalog.ptr()) != nullptr;
}

bool LocalizationCatalogDataTable::_is_new_row(int p_row) const {
	return p_row >= catalog->get_key_count();
}

void LocalizationCatalogDataTable::_load() {
	if (catalog.ptr() != resource.ptr()) {
		new_rows = 0; // The rows without a key stay across reloads of the same catalog.
	}
	catalog = resource;
	kinds.clear();
	names.clear();
	TypedArray<DataTableColumn> fields;
	if (catalog.is_null()) {
		_set_columns(fields);
		return;
	}
	const String path = catalog->get_path();
	modified_time = path.is_resource_file() && FileAccess::exists(path) ? FileAccess::get_modified_time(path) : 0;
	const auto add = [&](ColumnKind p_kind, const String &p_name, Variant::Type p_type) {
		kinds.push_back(p_kind);
		names.push_back(p_name);
		fields.push_back(_make_field(p_name, p_type));
	};
	add(COLUMN_KEY, "key", Variant::STRING);
	add(COLUMN_CONTEXT, "context", Variant::STRING);
	add(COLUMN_EXTRA, _is_text() ? "plural" : "type", Variant::STRING);
	for (const String &locale : catalog->get_locales()) {
		// Text catalogs: a String, or the PackedStringArray of the plural forms of a key with a plural key.
		add(COLUMN_LOCALE, locale, _is_text() ? Variant::NIL : Variant::STRING);
	}
	for (const String &note : catalog->get_note_columns()) {
		add(COLUMN_NOTE, note, Variant::STRING);
	}
	_set_columns(fields);
}

int LocalizationCatalogDataTable::_get_source_row_count() const {
	return catalog.is_valid() ? catalog->get_key_count() + new_rows : 0;
}

String LocalizationCatalogDataTable::_get_text_cell(int p_row, int p_column) const {
	const StringName key = catalog->get_key(p_row);
	const StringName context = catalog->get_key_context(p_row);
	switch (kinds[p_column]) {
		case COLUMN_KEY:
			return key;
		case COLUMN_CONTEXT:
			return context;
		case COLUMN_EXTRA:
			return _is_text() ? Object::cast_to<TextLocalizationCatalog>(catalog.ptr())->get_plural_key(key, context) : String(Object::cast_to<ResourceLocalizationCatalog>(catalog.ptr())->get_expected_type(key));
		case COLUMN_LOCALE:
			return _is_text() ? Object::cast_to<TextLocalizationCatalog>(catalog.ptr())->get_text(key, names[p_column], context) : Object::cast_to<ResourceLocalizationCatalog>(catalog.ptr())->get_localized_path(key, names[p_column]);
		case COLUMN_NOTE:
			return catalog->get_note(key, context, names[p_column]);
	}
	return String();
}

Variant LocalizationCatalogDataTable::_get_cell(int p_row, int p_column) const {
	if (kinds[p_column] == COLUMN_LOCALE && _is_text()) {
		const TextLocalizationCatalog *text_catalog = Object::cast_to<TextLocalizationCatalog>(catalog.ptr());
		const StringName key = catalog->get_key(p_row);
		const StringName context = catalog->get_key_context(p_row);
		if (!text_catalog->get_plural_key(key, context).is_empty()) {
			return text_catalog->get_plural_texts(key, names[p_column], context);
		}
	}
	return _editor_data_table_typed(get_column_type(p_column), _get_text_cell(p_row, p_column));
}

bool LocalizationCatalogDataTable::_has_cell(int p_row, int p_column) const {
	if (_is_new_row(p_row)) {
		return false;
	}
	const ColumnKind kind = kinds[p_column];
	return kind == COLUMN_KEY || kind == COLUMN_LOCALE || !_get_text_cell(p_row, p_column).is_empty();
}

void LocalizationCatalogDataTable::_set_cell(int p_row, int p_column, const Variant &p_value) {
	const String text = p_value.get_type() == Variant::PACKED_STRING_ARRAY ? String() : DataTableColumn::value_to_text(p_value);
	writing = true;
	if (_is_new_row(p_row)) {
		// The key makes the row an entry of the catalog (at its end).
		if (kinds[p_column] == COLUMN_KEY && !text.is_empty() && !catalog->has_key(text)) {
			catalog->add_key(text);
			new_rows--;
		}
		writing = false;
		return;
	}
	const StringName key = catalog->get_key(p_row);
	const StringName context = catalog->get_key_context(p_row);
	TextLocalizationCatalog *text_catalog = Object::cast_to<TextLocalizationCatalog>(catalog.ptr());
	ResourceLocalizationCatalog *resource_catalog = Object::cast_to<ResourceLocalizationCatalog>(catalog.ptr());
	switch (kinds[p_column]) {
		case COLUMN_KEY:
			if (!text.is_empty() && !catalog->has_key(text, context)) {
				catalog->rename_key(key, text, context, context);
			}
			break;
		case COLUMN_CONTEXT:
			if (!catalog->has_key(key, text)) {
				catalog->rename_key(key, key, context, text);
			}
			break;
		case COLUMN_EXTRA:
			if (text_catalog) {
				text_catalog->set_plural_key(key, text, context);
			} else if (resource_catalog) {
				resource_catalog->set_expected_type(key, text);
			}
			break;
		case COLUMN_LOCALE:
			if (text_catalog && p_value.get_type() == Variant::PACKED_STRING_ARRAY) {
				text_catalog->set_plural_texts(key, names[p_column], p_value, context);
			} else if (text_catalog) {
				text_catalog->set_text(key, names[p_column], text, context);
			} else if (resource_catalog) {
				resource_catalog->set_localized_path(key, names[p_column], text);
			}
			break;
		case COLUMN_NOTE:
			catalog->set_note(key, text, context, names[p_column]);
			break;
	}
	writing = false;
}

void LocalizationCatalogDataTable::_erase_cell(int p_row, int p_column) {
	if (kinds[p_column] != COLUMN_KEY) {
		_set_cell(p_row, p_column, String());
		return;
	}
	// Undo of the key of a new row: the last key becomes a row without a key again, in the same place.
	ERR_FAIL_COND_MSG(_is_new_row(p_row) || p_row != catalog->get_key_count() - 1, "A catalog entry needs a key.");
	writing = true;
	catalog->remove_key(catalog->get_key(p_row), catalog->get_key_context(p_row));
	new_rows++;
	writing = false;
}

void LocalizationCatalogDataTable::_insert_rows(int p_row, int p_count) {
	ERR_FAIL_COND_MSG(p_row != _get_source_row_count(), "A catalog adds rows at its end only.");
	new_rows += p_count;
}

void LocalizationCatalogDataTable::_remove_rows(int p_row, int p_count) {
	writing = true;
	for (int row = p_row + p_count - 1; row >= p_row; row--) {
		if (_is_new_row(row)) {
			new_rows--;
		} else {
			catalog->remove_key(catalog->get_key(row), catalog->get_key_context(row));
		}
	}
	writing = false;
}

int LocalizationCatalogDataTable::get_key_count() const {
	return catalog.is_valid() ? catalog->get_key_count() : 0;
}

void LocalizationCatalogDataTable::move_key_row(int p_from, int p_to) {
	ERR_FAIL_INDEX(p_from, get_key_count());
	ERR_FAIL_INDEX(p_to, get_key_count());
	if (p_from == p_to) {
		return;
	}
	writing = true;
	catalog->move_key(catalog->get_key(p_from), p_to, catalog->get_key_context(p_from));
	writing = false;
	emit_signal(SNAME("rows_removed"), p_from, 1);
	emit_signal(SNAME("rows_inserted"), p_to, 1);
	emit_changed();
}

void LocalizationCatalogDataTable::_insert_column(int p_column) {
	if (loading) {
		return;
	}
	// A new column is a locale.
	const String locale = get_column_name(p_column);
	writing = true;
	catalog->add_locale(locale);
	writing = false;
	kinds.insert(p_column, COLUMN_LOCALE);
	names.insert(p_column, locale);
}

void LocalizationCatalogDataTable::_remove_column(int p_column) {
	if (loading) {
		return;
	}
	writing = true;
	if (kinds[p_column] == COLUMN_LOCALE) {
		catalog->remove_locale(names[p_column]);
	} else if (kinds[p_column] == COLUMN_NOTE) {
		for (int row = 0; row < catalog->get_key_count(); row++) {
			catalog->set_note(catalog->get_key(row), String(), catalog->get_key_context(row), names[p_column]);
		}
	}
	writing = false;
	kinds.remove_at(p_column);
	names.remove_at(p_column);
}

void LocalizationCatalogDataTable::_rename_column(int p_column, const StringName &p_name) {
	const ColumnKind kind = kinds[p_column];
	if (kind != COLUMN_LOCALE && kind != COLUMN_NOTE) {
		return; // Only the title.
	}
	// The catalog has no rename: the cells move to the new locale or note column.
	const String old_name = names[p_column];
	names[p_column] = p_name;
	writing = true;
	if (kind == COLUMN_LOCALE) {
		catalog->add_locale(p_name);
	}
	for (int row = 0; row < catalog->get_key_count(); row++) {
		const StringName key = catalog->get_key(row);
		const StringName context = catalog->get_key_context(row);
		if (kind == COLUMN_NOTE) {
			catalog->set_note(key, catalog->get_note(key, context, old_name), context, p_name);
			catalog->set_note(key, String(), context, old_name);
		} else if (TextLocalizationCatalog *text_catalog = Object::cast_to<TextLocalizationCatalog>(catalog.ptr())) {
			const PackedStringArray forms = text_catalog->get_plural_texts(key, old_name, context);
			if (forms.size() > 1) {
				text_catalog->set_plural_texts(key, p_name, forms, context);
			} else {
				text_catalog->set_text(key, p_name, text_catalog->get_text(key, old_name, context), context);
			}
		} else if (ResourceLocalizationCatalog *resource_catalog = Object::cast_to<ResourceLocalizationCatalog>(catalog.ptr())) {
			resource_catalog->set_localized_path(key, p_name, resource_catalog->get_localized_path(key, old_name));
		}
	}
	if (kind == COLUMN_LOCALE) {
		catalog->remove_locale(old_name);
	}
	writing = false;
}

bool LocalizationCatalogDataTable::is_outdated() const {
	const String path = catalog.is_valid() ? catalog->get_path() : String();
	return path.is_resource_file() && FileAccess::exists(path) && FileAccess::get_modified_time(path) != modified_time;
}

bool LocalizationCatalogDataTable::is_cell_read_only(int p_row, int p_column) const {
	// A row without a key takes its key first.
	return _is_new_row(p_row) && kinds[p_column] != COLUMN_KEY;
}

EditorDataTable::CellState LocalizationCatalogDataTable::get_cell_state(int p_row, int p_column) const {
	const CellState state = EditorDataTable::get_cell_state(p_row, p_column);
	if (state != CELL_STATE_NONE || _is_new_row(p_row) || kinds[p_column] != COLUMN_LOCALE) {
		return state;
	}
	const Variant value = _get_cell(p_row, p_column);
	bool missing = value.get_type() != Variant::PACKED_STRING_ARRAY ? String(value).is_empty() : PackedStringArray(value).is_empty();
	for (const String &form : value.get_type() == Variant::PACKED_STRING_ARRAY ? PackedStringArray(value) : PackedStringArray()) {
		missing = missing || form.is_empty();
	}
	return missing ? CELL_STATE_MISSING : CELL_STATE_NONE;
}

String LocalizationCatalogDataTable::get_cell_message(int p_row, int p_column) const {
	const String message = EditorDataTable::get_cell_message(p_row, p_column);
	if (message.is_empty() && get_cell_state(p_row, p_column) == CELL_STATE_MISSING) {
		return vformat(TTR("No translation for \"%s\"."), names[p_column]);
	}
	return message;
}
