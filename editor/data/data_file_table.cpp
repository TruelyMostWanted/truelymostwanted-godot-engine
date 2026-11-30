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

#include "core/core_string_names.h"
#include "core/io/csv_format.h"
#include "core/io/data_table_codec.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/text_data_format.h"
#include "core/io/xml_format.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/localization_catalog.h"
#include "editor/data/data_tree_adapter.h"

static int64_t _data_file_table_cell_key(int p_row, int p_column) {
	return ((int64_t)p_row << 32) | (uint32_t)p_column;
}

// Adds the keys of `p_fields` to the columns: first-seen order, a type when all values agree, else Variant.
static void _data_file_table_collect_keys(const Dictionary &p_fields, LocalVector<Variant> &r_keys, LocalVector<Variant::Type> &r_types, HashMap<Variant, int> &r_index) {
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

// The columns and rows of dictionaries: the keys in first-seen order become the columns (named by their text);
// `r_key_of` remembers the key of each column name.
static void _data_file_table_columns_of_records(const Array &p_records, LocalVector<StringName> &r_names, LocalVector<Variant::Type> &r_types, Array &r_rows, HashMap<String, Variant> &r_key_of, int p_first_column = 0) {
	LocalVector<Variant> keys;
	LocalVector<Variant::Type> types;
	HashMap<Variant, int> index;
	for (const Variant &record : p_records) {
		if (record.get_type() == Variant::DICTIONARY) {
			_data_file_table_collect_keys(record, keys, types, index);
		}
	}
	r_key_of.clear();
	for (uint32_t i = 0; i < keys.size(); i++) {
		r_names.push_back(String(keys[i]));
		r_types.push_back(types[i]);
		r_key_of[String(keys[i])] = keys[i];
	}
	for (const Variant &record : p_records) {
		Dictionary row;
		for (const KeyValue<Variant, Variant> &kv : Dictionary(record)) {
			row[String(kv.key)] = kv.value;
		}
		r_rows.push_back(row);
	}
}

// Base.

DataFileTable::DataFileTable() {
	table.instantiate();
	table->connect_changed(callable_mp(this, &DataFileTable::_table_changed));
	table->connect(SNAME("rows_inserted"), callable_mp(this, &DataFileTable::_rows_inserted));
	table->connect(SNAME("rows_removed"), callable_mp(this, &DataFileTable::_rows_removed));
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

// The rows of a CSV (kind "csv"): the header is the columns, typed by the hint schema, else String. Cells past
// the end of a short row, and empty cells of other types than String, are absent.
class CSVFile : public DataFileTable {
	GDCLASS(CSVFile, DataFileTable);

	Ref<CSV> csv;

protected:
	virtual void _load() override {
		csv = resource;
		LocalVector<StringName> names;
		LocalVector<Variant::Type> types;
		Array rows;
		if (csv.is_valid()) {
			const PackedStringArray header = csv->get_header();
			const int count = csv->get_column_count();
			for (int column = 0; column < count; column++) {
				const String title = column < header.size() ? header[column] : String();
				names.push_back(title.is_empty() ? itos(column + 1) : title);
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
		_fill(names, types, rows, true);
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
				header.push_back(table->get_column_name(column));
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

// A large CSV file (kind "csv_reader", not found by find_tables(): the docks create it for files above
// AUTO_OPEN_SIZE). Read only: the file is read as a whole, with String columns.
class CSVFileReader : public DataFileTable {
	GDCLASS(CSVFileReader, DataFileTable);

protected:
	virtual void _load() override {
		table->clear_rows();
		if (resource.is_valid()) {
			table->load(resource->get_path());
		}
	}

public:
	virtual bool is_column_read_only(int p_column) const override { return true; }
};

static bool _data_file_table_is_records(const Variant &p_value) {
	// A non-empty array of dictionaries, at least one with a field.
	if (p_value.get_type() != Variant::ARRAY) {
		return false;
	}
	bool has_field = false;
	for (const Variant &value : Array(p_value)) {
		if (value.get_type() != Variant::DICTIONARY) {
			return false;
		}
		has_field = has_field || !Dictionary(value).is_empty();
	}
	return has_field;
}

// The dictionaries of an array (kind "records") in JSON, YAML or TOML, at the root (key null) or under a
// top-level key. Columns are the union of the keys in first-seen order, typed when all values agree, else
// Variant. Writes through JSON.set_data() and TextDataFormat.set_data(); a record keeps the keys of columns
// the table does not have.
class RecordsFile : public DataFileTable {
	GDCLASS(RecordsFile, DataFileTable);

	Array records; // The records of the resource at the last load or write.
	HashMap<String, Variant> key_of; // The dictionary key of each column (YAML keys need not be Strings).
	bool keyed = false; // A dictionary of records (the codecs' shape): the dictionary keys are the column `Key`.

	static Variant _table_value(const Variant &p_data, const Variant &p_key) {
		return p_key.get_type() == Variant::NIL ? p_data : (p_data.get_type() == Variant::DICTIONARY ? Dictionary(p_data).get(p_key, Variant()) : Variant());
	}

protected:
	virtual void _load() override {
		const Variant value = _table_value(_get_resource_data(resource), location.key);
		records = Array();
		keyed = value.get_type() == Variant::DICTIONARY && DataTableRecords::is_record_map(value);
		if (value.get_type() == Variant::ARRAY) {
			records = Array(value);
		} else if (keyed) {
			records = DataTableRecords::to_list(value);
		}
		LocalVector<StringName> names;
		LocalVector<Variant::Type> types;
		Array rows;
		_data_file_table_columns_of_records(records, names, types, rows, key_of);
		_fill(names, types, rows);
	}

	virtual void _commit() override {
		Array next;
		for (int row = 0; row < table->get_row_count(); row++) {
			const Dictionary old = origin[row] >= 0 && origin[row] < records.size() ? Dictionary(records[origin[row]]).duplicate(false) : Dictionary();
			next.push_back(_make_record(row, old, key_of));
		}
		records = next;
		key_of.clear();
		for (int column = 0; column < table->get_column_count(); column++) {
			key_of[String(table->get_column_name(column))] = String(table->get_column_name(column));
		}
		Variant value = next;
		if (keyed) {
			int dropped = 0;
			value = DataTableRecords::to_map(next, &dropped);
			reload_after_commit = reload_after_commit || dropped > 0; // A row without a unique Key cannot be stored.
		}
		Variant data = _get_resource_data(resource);
		if (location.key.get_type() == Variant::NIL) {
			data = value;
		} else {
			Dictionary root = data;
			root[location.key] = value;
		}
		_commit_data(data);
	}

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
		Resource *res = p_resource.ptr();
		if ((!Object::cast_to<JSON>(res) && !Object::cast_to<TextDataFormat>(res)) || Object::cast_to<CSV>(res) || Object::cast_to<INI>(res) || Object::cast_to<XML>(res)) {
			return;
		}
		// YAML (a module, so called by name): with several documents, a table edit would encode the first document
		// only and the others would be lost.
		if (res->has_method(SNAME("get_document_count")) && int(res->call(SNAME("get_document_count"))) > 1) {
			return;
		}
		// An array of dictionaries or a dictionary of records (key column `Key`) at the root or under a top-level key
		// (TOML arrays of tables).
		const Variant file_data = _get_resource_data(p_resource);
		if (_data_file_table_is_records(file_data)) {
			Location found;
			found.kind = SNAME("records");
			found.row_count = Array(file_data).size();
			r_locations.push_back(found);
		} else if (file_data.get_type() == Variant::DICTIONARY) {
			const int first = r_locations.size();
			for (const KeyValue<Variant, Variant> &kv : Dictionary(file_data)) {
				const bool list = _data_file_table_is_records(kv.value);
				if (list || (kv.value.get_type() == Variant::DICTIONARY && DataTableRecords::is_record_map(kv.value))) {
					Location found;
					found.kind = SNAME("records");
					found.key = kv.key;
					found.name = String(kv.key);
					found.row_count = list ? Array(kv.value).size() : Dictionary(kv.value).size();
					r_locations.push_back(found);
				}
			}
			// The root itself, when no key holds a table.
			if (r_locations.size() == first && DataTableRecords::is_record_map(file_data)) {
				Location found;
				found.kind = SNAME("records");
				found.row_count = Dictionary(file_data).size();
				r_locations.push_back(found);
			}
		}
	}

	virtual Variant get_undo_snapshot() override {
		flush();
		return _get_text();
	}
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override { return _set_text(p_snapshot); }
};

// INI sections (kind "sections"). Key null: every section, the column "Section" holds its name (editing it
// renames the section) and the other columns are the union of the keys. Key "Name": the list [Name/0] ..
// [Name/n-1] (#463), one row per item, renumbered after inserts and removals. Writes through INI.set_data().
class INISectionsFile : public DataFileTable {
	GDCLASS(INISectionsFile, DataFileTable);

	Dictionary sections; // The INI data: section name -> keys.
	Array records; // The keys of each row at the last load or write.
	HashMap<String, Variant> key_of;
	char32_t separator = '/'; // Of the list items: [Name/0] or [Name.0] (the codec writes '.').

	// The list and the separator of an item section ([Name/0], [Name.0]); false for other names.
	static bool _split_item(const String &p_section, String &r_list, char32_t &r_separator) {
		const int at = MAX(p_section.rfind_char('/'), p_section.rfind_char('.'));
		if (at <= 0 || !p_section.substr(at + 1).is_valid_int()) {
			return false;
		}
		r_list = p_section.left(at);
		r_separator = p_section[at];
		return true;
	}

	bool _is_list() const { return location.key.get_type() != Variant::NIL; }
	String _new_section_name(const HashSet<String> &p_used) const {
		String section = "section";
		for (int i = 2; sections.has(section) || p_used.has(section); i++) {
			section = "section_" + itos(i);
		}
		return section;
	}

protected:
	virtual void _load() override {
		const Ref<INI> ini = resource;
		sections = ini.is_valid() && ini->get_data().get_type() == Variant::DICTIONARY ? Dictionary(ini->get_data()) : Dictionary();
		PackedStringArray names;
		records = Array();
		if (_is_list()) {
			const String list = location.key;
			separator = sections.has(list + ".0") ? '.' : '/';
			for (int i = 0; sections.has(list + separator + itos(i)); i++) {
				names.push_back(list + separator + itos(i));
				records.push_back(sections[names[i]]);
			}
		} else {
			for (const KeyValue<Variant, Variant> &kv : sections) {
				names.push_back(kv.key);
				records.push_back(kv.value);
			}
		}
		LocalVector<StringName> columns;
		LocalVector<Variant::Type> types;
		Array rows;
		if (!_is_list()) {
			columns.push_back(SECTION_COLUMN);
			types.push_back(Variant::STRING);
		}
		_data_file_table_columns_of_records(records, columns, types, rows, key_of);
		if (!_is_list()) { // The Section column is not a key: the types of the others come after it.
			for (int i = 0; i < rows.size(); i++) {
				Dictionary row = rows[i];
				row[String(SECTION_COLUMN)] = names[i];
			}
		}
		_fill(columns, types, rows);
	}

	virtual void _commit() override {
		const int section_column = _is_list() ? -1 : table->find_column(SECTION_COLUMN);
		const String prefix = String(location.key) + separator;
		Array next_records;
		PackedStringArray next_names;
		HashSet<String> used;
		for (int row = 0; row < table->get_row_count(); row++) {
			const Dictionary old = origin[row] >= 0 && origin[row] < records.size() ? Dictionary(records[origin[row]]).duplicate(false) : Dictionary();
			next_records.push_back(_make_record(row, old, key_of, section_column));
			String name = _is_list() ? prefix + itos(row) : (section_column >= 0 && table->has_cell(row, section_column) ? String(table->get_cell(row, section_column)) : String());
			if (name.is_empty() || used.has(name)) {
				name = _new_section_name(used);
			}
			used.insert(name);
			next_names.push_back(name);
		}
		Dictionary next;
		if (_is_list()) {
			// The items take the place of the first item; the other sections stay where they are.
			bool written = false;
			for (const KeyValue<Variant, Variant> &kv : sections) {
				const String section = kv.key;
				if (!(section.begins_with(prefix) && section.substr(prefix.length()).is_valid_int())) {
					next[kv.key] = kv.value;
				} else if (!written) {
					written = true;
					for (int i = 0; i < next_records.size(); i++) {
						next[next_names[i]] = next_records[i];
					}
				}
			}
			for (int i = 0; !written && i < next_records.size(); i++) {
				next[next_names[i]] = next_records[i];
			}
		} else {
			for (int i = 0; i < next_records.size(); i++) {
				next[next_names[i]] = next_records[i];
			}
		}
		sections = next;
		records = next_records;
		key_of.clear();
		for (int column = 0; column < table->get_column_count(); column++) {
			key_of[String(table->get_column_name(column))] = String(table->get_column_name(column));
		}
		_commit_data(sections);
	}

public:
	static constexpr const char *SECTION_COLUMN = "Section";

	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
		const Ref<INI> ini = p_resource;
		if (ini.is_null() || ini->get_data().get_type() != Variant::DICTIONARY) {
			return;
		}
		const Dictionary data = ini->get_data();
		if (data.is_empty()) {
			return;
		}
		Location found;
		found.kind = SNAME("sections");
		found.row_count = data.size();
		r_locations.push_back(found);
		// Lists (#463): the sections [Name/0] .. [Name/n-1] or [Name.0] .. [Name.n-1] (the codec's form), all of them.
		HashMap<String, int> items;
		HashMap<String, char32_t> separators;
		Vector<String> lists;
		for (const KeyValue<Variant, Variant> &kv : data) {
			String list;
			char32_t item_separator = 0;
			if (_split_item(kv.key, list, item_separator)) {
				if (!items.has(list)) {
					lists.push_back(list);
					items[list] = 0;
					separators[list] = item_separator;
				}
				items[list]++;
			}
		}
		for (const String &list : lists) {
			bool complete = true;
			for (int i = 0; i < items[list] && complete; i++) {
				complete = data.has(list + separators[list] + itos(i));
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

	virtual Variant get_undo_snapshot() override {
		flush();
		return _get_text();
	}
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override { return _set_text(p_snapshot); }
};

// The same-tag child elements of one XML element (kind "elements"): attributes and text-only child elements are
// the columns, all String. Key: the tag for children of the root element, else [element path, tag] with the
// path as child indices from the root. A cell is written where the row has it (attribute or element), a new
// cell as the kind of its column. Writes into the element tree and XML.notify_tree_changed(); other content of a
// row element stays.
class XMLElementsFile : public DataFileTable {
	GDCLASS(XMLElementsFile, DataFileTable);

	Dictionary parent; // The element whose children are the rows.
	String tag;
	Array rows; // The row elements at the last load or write (Dictionary, shared with the tree).
	LocalVector<String> names;
	HashMap<String, bool> element_columns; // The column is a text-only child element, not an attribute.

	static bool _is_text_element(const Variant &p_node) {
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

	static int _find_child(const Dictionary &p_element, const String &p_tag) {
		const Array children = p_element.get(XML::KEY_CHILDREN, Array());
		for (int i = 0; i < children.size(); i++) {
			if (_is_text_element(children[i]) && Dictionary(children[i]).get(XML::KEY_NAME, String()) == p_tag) {
				return i;
			}
		}
		return -1;
	}

	bool _is_row(const Variant &p_child) const {
		return p_child.get_type() == Variant::DICTIONARY && Dictionary(p_child).get(XML::KEY_NAME, String()) == tag;
	}

	static void _erase(const Dictionary &p_element, const String &p_name) {
		Dictionary attributes = p_element.get(XML::KEY_ATTRIBUTES, Dictionary());
		if (attributes.has(p_name)) {
			attributes.erase(p_name);
			return;
		}
		const int child = _find_child(p_element, p_name);
		if (child >= 0) {
			Array children = p_element.get(XML::KEY_CHILDREN, Array());
			children.remove_at(child);
		}
	}

	void _write(Dictionary p_element, const String &p_name, const String &p_text) {
		Dictionary attributes = p_element[XML::KEY_ATTRIBUTES];
		Array children = p_element[XML::KEY_CHILDREN];
		const int child = _find_child(p_element, p_name);
		if (attributes.has(p_name) || (child < 0 && !element_columns.has(p_name))) {
			attributes[p_name] = p_text;
		} else if (child >= 0) {
			// The text is a child of the element too: both are replaced.
			Dictionary element = children[child];
			element[XML::KEY_CHILDREN] = p_text.is_empty() ? Array() : Array({ p_text });
			element[XML::KEY_TEXT] = p_text;
		} else {
			Dictionary element;
			element[XML::KEY_NAME] = p_name;
			element[XML::KEY_ATTRIBUTES] = Dictionary();
			element[XML::KEY_CHILDREN] = p_text.is_empty() ? Array() : Array({ p_text });
			element[XML::KEY_TEXT] = p_text;
			children.push_back(element);
		}
	}

	static void _find_in(const Dictionary &p_element, const PackedInt32Array &p_path, const String &p_tags, Vector<Location> &r_locations) {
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
				Location found;
				found.kind = SNAME("elements");
				found.key = p_path.is_empty() ? Variant(child_tag) : Variant(Array({ p_path, child_tag }));
				found.name = p_tags + child_tag;
				found.row_count = counts[child_tag];
				r_locations.push_back(found);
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

protected:
	virtual void _load() override {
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
			if (_is_row(child)) {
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
						}
					}
					continue;
				}
				for (const Variant &child : Array(element.get(XML::KEY_CHILDREN, Array()))) {
					const String child_tag = child.get_type() == Variant::DICTIONARY ? String(Dictionary(child).get(XML::KEY_NAME, String())) : String();
					if (_is_text_element(child) && !seen.has(child_tag)) {
						seen.insert(child_tag);
						names.push_back(child_tag);
						element_columns[child_tag] = true;
					}
				}
			}
		}
		LocalVector<StringName> columns;
		LocalVector<Variant::Type> types;
		// The column names are the codec's: an escaped XML name (`Max_x0020_HP`) is shown as `Max HP`.
		for (const String &column_name : names) {
			columns.push_back(DataTableXml::unescape_name(column_name));
			types.push_back(Variant::STRING);
		}
		Array records;
		for (const Variant &row : rows) {
			const Dictionary element = row;
			const Dictionary attributes = element.get(XML::KEY_ATTRIBUTES, Dictionary());
			Dictionary record;
			for (const String &column_name : names) {
				const String cell_name = DataTableXml::unescape_name(column_name);
				if (attributes.has(column_name)) {
					record[cell_name] = String(attributes[column_name]);
				} else if (const int child = _find_child(element, column_name); child >= 0) {
					record[cell_name] = String(Dictionary(Array(element[XML::KEY_CHILDREN])[child]).get(XML::KEY_TEXT, String()));
				}
			}
			records.push_back(record);
		}
		_fill(columns, types, records, true);
	}

	virtual void _commit() override {
		HashSet<String> current;
		for (int column = 0; column < table->get_column_count(); column++) {
			current.insert(DataTableXml::escape_name(table->get_column_name(column)));
		}
		Array next_rows;
		for (int row = 0; row < table->get_row_count(); row++) {
			Dictionary element;
			if (origin[row] >= 0 && origin[row] < rows.size()) {
				element = rows[origin[row]];
			} else {
				element[XML::KEY_NAME] = tag;
				element[XML::KEY_TEXT] = String();
			}
			if (!element.has(XML::KEY_ATTRIBUTES)) {
				element[XML::KEY_ATTRIBUTES] = Dictionary();
			}
			if (!element.has(XML::KEY_CHILDREN)) {
				element[XML::KEY_CHILDREN] = Array();
			}
			for (const String &old_name : names) {
				if (!current.has(old_name)) {
					_erase(element, old_name);
				}
			}
			for (int column = 0; column < table->get_column_count(); column++) {
				const String column_name = DataTableXml::escape_name(table->get_column_name(column));
				if (table->has_cell(row, column)) {
					_write(element, column_name, DataTableColumn::value_to_text(table->get_cell(row, column)));
				} else {
					_erase(element, column_name);
				}
			}
			next_rows.push_back(element);
		}
		// The rows take the places of the old rows; more rows follow the last of them.
		Array merged;
		int next = 0;
		int after_last = -1;
		for (const Variant &child : Array(parent.get(XML::KEY_CHILDREN, Array()))) {
			if (_is_row(child)) {
				if (next < next_rows.size()) {
					merged.push_back(next_rows[next++]);
				}
				after_last = merged.size();
			} else {
				merged.push_back(child);
			}
		}
		for (after_last = after_last < 0 ? merged.size() : after_last; next < next_rows.size(); next++) {
			merged.insert(after_last++, next_rows[next]);
		}
		Array children = parent.get(XML::KEY_CHILDREN, Array());
		if (parent.has(XML::KEY_CHILDREN)) {
			children.clear();
			children.append_array(merged);
		} else {
			parent[XML::KEY_CHILDREN] = merged;
		}
		rows = next_rows;
		names.clear();
		for (const String &column_name : current) {
			names.push_back(column_name);
		}
		Ref<XML>(resource)->notify_tree_changed();
	}

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
		const Ref<XML> xml = p_resource;
		if (xml.is_valid() && xml->get_data().get_type() == Variant::DICTIONARY) {
			_find_in(xml->get_data(), PackedInt32Array(), String(), r_locations);
		}
	}

	virtual Variant get_undo_snapshot() override {
		flush();
		return _get_text();
	}
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override { return _set_text(p_snapshot); }
};

// A localization catalog (kind "catalog"): key, context, plural key (text catalogs) or expected type (resource
// catalogs), one column per locale and one per note column. One row per key; the plural forms of a key are one
// PackedStringArray cell. A row without a key is read only except for the key, and is written to the catalog when
// it has one. Writes through LocalizationCatalog; the file is written on Save.
class CatalogFile : public DataFileTable {
	GDCLASS(CatalogFile, DataFileTable);

	enum ColumnKind {
		COLUMN_KEY,
		COLUMN_CONTEXT,
		COLUMN_EXTRA,
		COLUMN_LOCALE,
		COLUMN_NOTE,
	};

	Ref<LocalizationCatalog> catalog;
	HashMap<String, ColumnKind> kinds;
	Array old_rows; // The records of the rows at the last load or write.
	Array keyless; // Rows without a key: the catalog cannot store them, a reload keeps them.
	uint64_t modified_time = 0;

	bool _is_text() const { return Object::cast_to<TextLocalizationCatalog>(catalog.ptr()) != nullptr; }
	String _extra_name() const { return _is_text() ? "plural" : "type"; }
	int _key_column() const { return table->find_column(SNAME("key")); }

	void _write_cell(const String &p_key, const String &p_context, const String &p_name, ColumnKind p_kind, const Variant &p_value) {
		const String text = p_value.get_type() == Variant::PACKED_STRING_ARRAY ? String() : DataTableColumn::value_to_text(p_value);
		TextLocalizationCatalog *text_catalog = Object::cast_to<TextLocalizationCatalog>(catalog.ptr());
		ResourceLocalizationCatalog *resource_catalog = Object::cast_to<ResourceLocalizationCatalog>(catalog.ptr());
		const StringName key = p_key;
		const StringName context = p_context;
		switch (p_kind) {
			case COLUMN_EXTRA:
				if (text_catalog) {
					text_catalog->set_plural_key(key, text, context);
				} else if (resource_catalog) {
					resource_catalog->set_expected_type(key, text);
				}
				break;
			case COLUMN_LOCALE:
				if (text_catalog && p_value.get_type() == Variant::PACKED_STRING_ARRAY) {
					text_catalog->set_plural_texts(key, p_name, p_value, context);
				} else if (text_catalog) {
					text_catalog->set_text(key, p_name, text, context);
				} else if (resource_catalog) {
					resource_catalog->set_localized_path(key, p_name, text);
				}
				break;
			case COLUMN_NOTE:
				catalog->set_note(key, text, context, p_name);
				break;
			default:
				break;
		}
	}

protected:
	virtual void _load() override {
		kinds.clear();
		LocalVector<StringName> names;
		LocalVector<Variant::Type> types;
		Array rows;
		old_rows = Array();
		catalog = resource;
		if (catalog.is_valid()) {
			const String path = catalog->get_path();
			modified_time = path.is_resource_file() && FileAccess::exists(path) ? FileAccess::get_modified_time(path) : 0;
			const auto add = [&](ColumnKind p_kind, const String &p_name, Variant::Type p_type) {
				kinds[p_name] = p_kind;
				names.push_back(p_name);
				types.push_back(p_type);
			};
			add(COLUMN_KEY, "key", Variant::STRING);
			add(COLUMN_CONTEXT, "context", Variant::STRING);
			add(COLUMN_EXTRA, _extra_name(), Variant::STRING);
			const PackedStringArray locales = catalog->get_locales();
			for (const String &locale : locales) {
				// Text catalogs: a String, or the PackedStringArray of the plural forms of a key with a plural key.
				add(COLUMN_LOCALE, locale, _is_text() ? Variant::NIL : Variant::STRING);
			}
			const PackedStringArray notes = catalog->get_note_columns();
			for (const String &note : notes) {
				add(COLUMN_NOTE, note, Variant::STRING);
			}
			const TextLocalizationCatalog *text_catalog = Object::cast_to<TextLocalizationCatalog>(catalog.ptr());
			const ResourceLocalizationCatalog *resource_catalog = Object::cast_to<ResourceLocalizationCatalog>(catalog.ptr());
			for (int row = 0; row < catalog->get_key_count(); row++) {
				const StringName key = catalog->get_key(row);
				const StringName context = catalog->get_key_context(row);
				Dictionary record;
				record["key"] = String(key);
				if (!context.is_empty()) {
					record["context"] = String(context);
				}
				const String extra = text_catalog ? text_catalog->get_plural_key(key, context) : String(resource_catalog->get_expected_type(key));
				if (!extra.is_empty()) {
					record[_extra_name()] = extra;
				}
				const bool plural = text_catalog && !extra.is_empty();
				for (const String &locale : locales) {
					if (plural) {
						record[locale] = text_catalog->get_plural_texts(key, locale, context);
					} else {
						record[locale] = text_catalog ? text_catalog->get_text(key, locale, context) : resource_catalog->get_localized_path(key, locale);
					}
				}
				for (const String &note : notes) {
					const String text = catalog->get_note(key, context, note);
					if (!text.is_empty()) {
						record[note] = text;
					}
				}
				rows.push_back(record);
			}
		}
		for (const Variant &pending : keyless) {
			Dictionary record = pending;
			for (const Variant &name : Array(record.keys())) {
				if (!kinds.has(String(name))) {
					record.erase(name);
				}
			}
			rows.push_back(record);
		}
		_fill(names, types, rows);
		old_rows = table->get_rows();
	}

	virtual void _commit() override {
		HashSet<String> current;
		for (int column = 0; column < table->get_column_count(); column++) {
			current.insert(String(table->get_column_name(column)));
		}
		bool conflict = false;
		HashSet<int> kept;
		for (int row_origin : origin) {
			if (row_origin >= 0) {
				kept.insert(row_origin);
			}
		}
		for (int idx = old_rows.size() - 1; idx >= 0; idx--) {
			const Dictionary old = old_rows[idx];
			if (!kept.has(idx) && !String(old.get("key", String())).is_empty()) {
				catalog->remove_key(String(old.get("key", String())), String(old.get("context", String())));
			}
		}
		// Columns: removed locales and notes go, a column that is no known kind is a new locale.
		Vector<String> removed;
		for (const KeyValue<String, ColumnKind> &kv : kinds) {
			if (!current.has(kv.key)) {
				removed.push_back(kv.key);
			}
		}
		for (const String &name : removed) {
			if (kinds[name] == COLUMN_LOCALE) {
				catalog->remove_locale(name);
			} else if (kinds[name] == COLUMN_NOTE) {
				for (const Variant &old_row : old_rows) {
					const Dictionary old = old_row;
					if (String(old.get("key", String())).is_empty()) {
						continue;
					}
					catalog->set_note(String(old.get("key", String())), String(), String(old.get("context", String())), name);
				}
			}
			kinds.erase(name);
		}
		for (const String &name : current) {
			if (!kinds.has(name)) {
				catalog->add_locale(name);
				kinds[name] = COLUMN_LOCALE;
			}
		}
		int keyed = 0;
		keyless.clear();
		for (int row = 0; row < table->get_row_count(); row++) {
			const Dictionary record = table->get_row(row);
			const String key = String(record.get("key", String()));
			if (key.is_empty()) {
				keyless.push_back(record);
			}
			const String context = String(record.get("context", String()));
			String current_key = key;
			String current_context = context;
			Dictionary old;
			const Dictionary known = origin[row] >= 0 && origin[row] < old_rows.size() ? Dictionary(old_rows[origin[row]]) : Dictionary();
			if (!String(known.get("key", String())).is_empty()) {
				old = known;
				const String old_key = String(old.get("key", String()));
				const String old_context = String(old.get("context", String()));
				current_key = old_key;
				current_context = old_context;
				if (key.is_empty()) {
					catalog->remove_key(old_key, old_context); // The row stays, without a key.
					continue;
				}
				if (key != old_key || context != old_context) {
					if (catalog->has_key(key, context)) {
						conflict = true;
					} else {
						catalog->rename_key(old_key, key, old_context, context);
						current_key = key;
						current_context = context;
					}
				}
				keyed++;
			} else {
				if (key.is_empty()) {
					continue;
				}
				if (catalog->has_key(key, context)) {
					conflict = true;
					continue;
				}
				catalog->add_key(key, context);
				catalog->move_key(key, keyed++, context);
			}
			for (int column = 0; column < table->get_column_count(); column++) {
				const String name = table->get_column_name(column);
				const ColumnKind kind = kinds[name];
				if (kind == COLUMN_KEY || kind == COLUMN_CONTEXT) {
					continue;
				}
				const Variant *old_value = old.getptr(name);
				const Variant value = record.get(name, Variant());
				if (value.get_type() == Variant::NIL && !old_value) {
					continue;
				}
				if (!old_value || old_value->get_type() != value.get_type() || *old_value != value) {
					_write_cell(current_key, current_context, name, kind, value);
				}
			}
		}
		old_rows = table->get_rows();
		reload_after_commit = reload_after_commit || conflict;
	}

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
		const Ref<LocalizationCatalog> found_catalog = p_resource;
		if (found_catalog.is_valid()) {
			Location found;
			found.kind = SNAME("catalog");
			found.row_count = found_catalog->get_key_count();
			r_locations.push_back(found);
		}
	}

	virtual bool is_outdated() const override {
		const String path = catalog.is_valid() ? catalog->get_path() : String();
		return path.is_resource_file() && FileAccess::exists(path) && FileAccess::get_modified_time(path) != modified_time;
	}

	virtual bool is_cell_read_only(int p_row, int p_column) const override {
		// A row without a key takes its key first.
		const int key_column = _key_column();
		return p_column != key_column && (key_column < 0 || !table->has_cell(p_row, key_column) || String(table->get_cell(p_row, key_column)).is_empty());
	}

	virtual CellState get_cell_state(int p_row, int p_column) const override {
		const CellState state = DataFileTable::get_cell_state(p_row, p_column);
		const HashMap<String, ColumnKind>::ConstIterator kind = kinds.find(String(table->get_column_name(p_column)));
		if (state != CELL_STATE_NONE || !kind || kind->value != COLUMN_LOCALE || (p_row < table->get_row_count() && is_cell_read_only(p_row, p_column))) {
			return state;
		}
		const Variant value = table->get_cell(p_row, p_column);
		bool missing = value.get_type() != Variant::PACKED_STRING_ARRAY ? String(value).is_empty() : PackedStringArray(value).is_empty();
		for (const String &form : value.get_type() == Variant::PACKED_STRING_ARRAY ? PackedStringArray(value) : PackedStringArray()) {
			missing = missing || form.is_empty();
		}
		return missing ? CELL_STATE_MISSING : CELL_STATE_NONE;
	}

	virtual String get_cell_message(int p_row, int p_column) const override {
		const String message = DataFileTable::get_cell_message(p_row, p_column);
		if (message.is_empty() && get_cell_state(p_row, p_column) == CELL_STATE_MISSING) {
			return vformat(TTR("No translation for \"%s\"."), table->get_column_name(p_column));
		}
		return message;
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
	register_source("csv_reader", nullptr, &_data_file_table_create<CSVFileReader>);
	register_source("records", &RecordsFile::find, &_data_file_table_create<RecordsFile>);
	register_source("sections", &INISectionsFile::find, &_data_file_table_create<INISectionsFile>);
	register_source("elements", &XMLElementsFile::find, &_data_file_table_create<XMLElementsFile>);
	register_source("catalog", &CatalogFile::find, &_data_file_table_create<CatalogFile>);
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

Variant DataFileTable::_get_resource_data(const Ref<Resource> &p_resource) {
	if (const JSON *json = Object::cast_to<JSON>(p_resource.ptr())) {
		return json->get_data();
	}
	if (const TextDataFormat *format = Object::cast_to<TextDataFormat>(p_resource.ptr())) {
		return format->get_data();
	}
	return Variant();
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

// At least two records and a key that every record has.
static bool _data_file_table_has_shared_key(const Array &p_records) {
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

bool DataFileTable::can_open_automatically(const Ref<Resource> &p_resource) {
	// Text formats only (called for every edited resource: no database is opened here).
	if (Object::cast_to<LocalizationCatalog>(p_resource.ptr())) {
		return true;
	}
	if (p_resource.is_null() || Object::cast_to<INI>(p_resource.ptr()) || (!Object::cast_to<JSON>(p_resource.ptr()) && !Object::cast_to<TextDataFormat>(p_resource.ptr()))) {
		return false;
	}
	const String path = p_resource->get_path();
	if (path.is_resource_file() && FileAccess::exists(path) && FileAccess::get_size(path) > AUTO_OPEN_SIZE) {
		return false;
	}
	if (Object::cast_to<CSV>(p_resource.ptr())) {
		// Data and translation CSVs; a path CSV (Path,Key,Value) is a tree and opens in the Data Tree (#456).
		return !CSVTreeAdapter::is_path_form(Ref<CSV>(p_resource));
	}
	for (const Location &found : find_tables(p_resource)) {
		if (found.kind == SNAME("elements") && found.row_count >= 2) {
			return true;
		}
		if (found.kind == SNAME("records")) {
			const Variant data = _get_resource_data(p_resource);
			if (_data_file_table_has_shared_key(found.key.get_type() == Variant::NIL ? Array(data) : Array(Dictionary(data).get(found.key, Array())))) {
				return true;
			}
		}
	}
	return false;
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
	Ref<DataTableSchema> own;
	own.instantiate();
	own->set_columns(fields);
	table->clear_rows();
	table->set_schema(own);
	table->set_rows(p_rows);
}

Dictionary DataFileTable::_make_record(int p_row, const Dictionary &p_old, const HashMap<String, Variant> &p_key_of, int p_skip) const {
	Dictionary record = p_old;
	HashSet<Variant> current;
	for (int column = 0; column < table->get_column_count(); column++) {
		if (column == p_skip) {
			continue;
		}
		const String name = table->get_column_name(column);
		const Variant *found = p_key_of.getptr(name);
		const Variant key = found ? *found : Variant(name);
		current.insert(key);
		if (!table->has_cell(p_row, column)) {
			record.erase(key);
			continue;
		}
		const Variant value = table->get_cell(p_row, column);
		const Variant *old = record.getptr(key);
		if (!old || old->get_type() != value.get_type() || *old != value) {
			record[key] = value;
		}
	}
	for (const KeyValue<String, Variant> &kv : p_key_of) {
		if (!current.has(kv.value)) {
			record.erase(kv.value);
		}
	}
	return record;
}

void DataFileTable::_commit_data(const Variant &p_data) {
	if (JSON *json = Object::cast_to<JSON>(resource.ptr())) {
		json->set_data(p_data);
		json->emit_changed(); // JSON.set_data() does not emit it.
	} else if (TextDataFormat *format = Object::cast_to<TextDataFormat>(resource.ptr())) {
		format->set_data(p_data);
	}
}

String DataFileTable::_get_text() const {
	if (const JSON *json = Object::cast_to<JSON>(resource.ptr())) {
		const String text = json->get_parsed_text();
		// Full precision: numbers the edit did not touch keep their value.
		return text.is_empty() ? JSON::stringify(json->get_data(), "\t", false, true) : text;
	}
	if (const TextDataFormat *format = Object::cast_to<TextDataFormat>(resource.ptr())) {
		const String text = format->get_parsed_text();
		return text.is_empty() ? format->encode_to_text() : text;
	}
	return String();
}

bool DataFileTable::_set_text(const String &p_text) {
	Error err = ERR_UNAVAILABLE;
	writing = true;
	if (JSON *json = Object::cast_to<JSON>(resource.ptr())) {
		err = json->parse(p_text, true);
		json->emit_changed();
	} else if (TextDataFormat *format = Object::cast_to<TextDataFormat>(resource.ptr())) {
		err = format->parse(p_text, true); // Emits `changed`.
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
