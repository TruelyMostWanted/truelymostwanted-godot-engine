/**************************************************************************/
/*  editor_data_table.cpp                                                 */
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

#include "editor_data_table.h"

#include "core/core_string_names.h"
#include "core/io/cfg_format.h"
#include "core/io/csv_format.h"
#include "core/io/data_table_codec.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/record_reader.h"
#include "core/io/record_writer.h"
#include "core/io/text_data_file.h"
#include "core/io/xml_format.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/char_utils.h"
#include "core/string/translation_server.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"

static int64_t _editor_data_table_cell_key(int p_row, int p_column) {
	return ((int64_t)p_row << 32) | (uint32_t)p_column;
}

// Whether the text of a JSON file writes the value of `p_key` with a decimal point or an exponent.
static bool _editor_data_table_json_writes_float(const String &p_text, const String &p_key) {
	const String quoted = "\"" + p_key.json_escape() + "\"";
	const int length = p_text.length();
	for (int from = p_text.find(quoted); from != -1; from = p_text.find(quoted, from + quoted.length())) {
		int i = from + quoted.length();
		while (i < length && is_whitespace(p_text[i])) {
			i++;
		}
		if (i >= length || p_text[i] != ':') {
			continue;
		}
		i++;
		while (i < length && is_whitespace(p_text[i])) {
			i++;
		}
		for (int end = (i < length && p_text[i] == '-') ? i + 1 : i; end < length && (is_digit(p_text[end]) || p_text[end] == '.' || p_text[end] == 'e' || p_text[end] == 'E' || p_text[end] == '+' || p_text[end] == '-'); end++) {
			if (p_text[end] == '.' || p_text[end] == 'e' || p_text[end] == 'E') {
				return true;
			}
		}
	}
	return false;
}

// JSON reads every number as a float: a float column whose cells are all whole numbers is an int column
// (the codec rule), so an edit writes `9` and not `9.0`.
// A column the file writes with a decimal point (`"price": 120.0`) stays a float column: the type of the file.
static void _editor_data_table_whole_numbers(const String &p_text, const LocalVector<StringName> &p_names, LocalVector<Variant::Type> &r_types, const Array &p_rows) {
	for (uint32_t column = 0; column < r_types.size(); column++) {
		if (r_types[column] != Variant::FLOAT || _editor_data_table_json_writes_float(p_text, String(p_names[column]))) {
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

EditorDataTable::EditorDataTable() {
	table.instantiate();
	table->connect_changed(callable_mp(this, &EditorDataTable::_table_changed));
	table->connect(SNAME("rows_inserted"), callable_mp(this, &EditorDataTable::_rows_inserted));
	table->connect(SNAME("rows_removed"), callable_mp(this, &EditorDataTable::_rows_removed));
}

void EditorDataTable::use_table(const Ref<DataTable> &p_table) {
	ERR_FAIL_COND(p_table.is_null());
	table->disconnect_changed(callable_mp(this, &EditorDataTable::_table_changed));
	table->disconnect(SNAME("rows_inserted"), callable_mp(this, &EditorDataTable::_rows_inserted));
	table->disconnect(SNAME("rows_removed"), callable_mp(this, &EditorDataTable::_rows_removed));
	table = p_table;
	origin.clear(); // A page of a view has no rows of a resource: nothing follows its rows.
}

void EditorDataTable::_table_changed() {
	dirty = dirty || !loading;
}

void EditorDataTable::_rows_inserted(int p_row, int p_count) {
	for (int i = 0; i < p_count && !loading; i++) {
		origin.insert(p_row, -1);
	}
}

void EditorDataTable::_rows_removed(int p_row, int p_count) {
	for (int i = 0; i < p_count && !loading; i++) {
		origin.remove_at(p_row);
	}
}

template <typename T>
static Ref<EditorDataTable> _editor_data_table_create() {
	return memnew(T);
}

// The sources.

// An int literal without a leading zero (`7`, `-3`, not `007`): the text of such a key is an int.
static bool _editor_data_table_is_int_key(const String &p_text) {
	const String digits = p_text.begins_with("-") ? p_text.substr(1) : p_text;
	return p_text.is_valid_int() && !(digits.length() > 1 && digits.begins_with("0"));
}

// True if every record has the text of an int key in the field.
static bool _editor_data_table_all_int_keys(const Array &p_rows, const String &p_field) {
	for (int row = 0; row < p_rows.size(); row++) {
		const Dictionary record = p_rows[row];
		const Variant *value = record.getptr(p_field);
		if (!value || value->get_type() != Variant::STRING || !_editor_data_table_is_int_key(*value)) {
			return false;
		}
	}
	return p_rows.size() > 0;
}

// The rows of a CSV (kind "csv"): the header is the columns, typed by the hint schema, else String. Cells past
// the end of a short row, and empty cells of other types than String, are absent.
class CSVTableSource : public EditorDataTable {
	GDCLASS(CSVTableSource, EditorDataTable);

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
			if (_editor_data_table_all_int_keys(rows, names[0])) {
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
class EditorDataTableSource : public DataTableRowSource {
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

	explicit EditorDataTableSource(const DataTable &p_table) :
			table(p_table) {}
};

// The rows a reader gives, as the columns and records of EditorDataTable::_fill(): the type of a column is the type its cells
// have, Variant (NIL) when they differ.
class EditorDataTableSink : public DataTableRowSink {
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
		if (!typed[p_column] || types[p_column] == type) {
			types[p_column] = type;
		} else {
			// Whole numbers and decimals in one column: a float column. Other mixtures stay untyped.
			const bool numbers = (type == Variant::INT || type == Variant::FLOAT) && (types[p_column] == Variant::INT || types[p_column] == Variant::FLOAT);
			types[p_column] = numbers ? Variant::FLOAT : Variant::NIL;
		}
		typed[p_column] = true;
	}
};

// A container of a data file at a path of its tree (kind "document"): JSON, YAML, TOML, CFG and XML, read through the
// EditorDataFormat of the file (get_tree_from_text() of the unsaved text) and written back as edits of that text
// (EditorDataFormat::edit_text()), so the comments and the formatting outside the edit stay. The rows follow the shape rule of
// DataTableRecords::as_records() and are read with DataTableRecords::read_records(): an Array is one row per element, a
// Dictionary one row per entry with its key in the column `Key`, plain elements are the column `value`; a single node with
// plain values is one row (Location::single_as_row, #729). An XML element whose children are all elements of one tag is a
// table: one row per child, its attributes the columns.
class DocumentTableSource : public EditorDataTable {
	GDCLASS(DocumentTableSource, EditorDataTable);

	Ref<EditorDataFormat> format;
	PackedStringArray path; // The container in the tree (XML: the element).
	Variant tree; // The tree of the text of the last load or write.
	String pending_text; // The text while a write-back builds its edits.
	String text_notice;
	LocalVector<bool> plain; // Per row of the last load or write: the element was no record.
	// Per key of a Dictionary, kept over reloads: a removed row that undo puts back has a stale origin, its key still says
	// whether its value was plain (`title: Sample` stays a scalar, #729).
	HashMap<String, bool> plain_by_key;
	bool keyed = false; // The container is a Dictionary: its keys are the column `Key`.
	bool single_record = false; // The container is a single node with plain values (DataTableRecords::is_single_record()).
	bool single = false; // ... shown as one row (Location::single_as_row).
	bool xml = false; // The rows are the child elements of an XML element.

	static String _escape(const String &p_segment) { return p_segment.replace("~", "~0").replace("/", "~1"); }
	static String _unescape(const String &p_segment) { return p_segment.replace("~1", "/").replace("~0", "~"); }

	static String _join(const PackedStringArray &p_path) {
		String text;
		for (int i = 0; i < p_path.size(); i++) {
			text += (i > 0 ? "/" : "") + _escape(p_path[i]);
		}
		return text;
	}

	static PackedStringArray _split(const String &p_text) {
		PackedStringArray segments;
		if (p_text.is_empty()) {
			return segments;
		}
		for (const String &part : p_text.split("/", true)) {
			segments.push_back(_unescape(part));
		}
		return segments;
	}

	static PackedStringArray _child_path(const PackedStringArray &p_path, const String &p_segment) {
		PackedStringArray child = p_path;
		child.push_back(p_segment);
		return child;
	}

	// The format of a nesting data file, by the class of its resource (`JSON`, `YAML`, `TOML`, `XML`, `CFG`).
	static Ref<EditorDataFormat> _format_of(const Ref<Resource> &p_resource) {
		const EditorDataFormats *formats = EditorDataFormats::get_singleton();
		const String name = p_resource.is_valid() ? p_resource->get_class() : String();
		if (!formats || !(name == "JSON" || name == "YAML" || name == "TOML" || name == "XML" || name == "CFG")) {
			return Ref<EditorDataFormat>();
		}
		return formats->get_format(name);
	}

	// The value at `p_path` of a tree; false when there is none.
	static bool _walk(const Variant &p_tree, const PackedStringArray &p_path, Variant &r_value) {
		Variant node = p_tree;
		for (const String &segment : p_path) {
			if (node.get_type() == Variant::DICTIONARY) {
				const Dictionary map = node;
				bool found = false;
				for (const KeyValue<Variant, Variant> &kv : map) {
					if (String(kv.key) == segment) {
						node = kv.value;
						found = true;
						break;
					}
				}
				if (!found) {
					return false;
				}
			} else if (node.get_type() == Variant::ARRAY) {
				const Array list = node;
				if (!segment.is_valid_int() || segment.to_int() < 0 || segment.to_int() >= list.size()) {
					return false;
				}
				node = list[segment.to_int()];
			} else {
				return false;
			}
		}
		r_value = node;
		return true;
	}

	Variant _tree_of(const String &p_text) const {
		return format.is_valid() ? format->get_tree_from_text(p_text, Ref<Resource>()) : Variant();
	}

	Variant _container_of(const Variant &p_tree, const PackedStringArray &p_path) const {
		Variant value;
		return _walk(p_tree, p_path, value) ? value : Variant();
	}

	// The child elements of an XML element (the text between them is not a row).
	static Array _xml_elements(const Variant &p_element) {
		Array elements;
		for (const Variant &child : Array(Dictionary(p_element).get(XML::KEY_CHILDREN, Array()))) {
			if (child.get_type() == Variant::DICTIONARY) {
				elements.push_back(child);
			}
		}
		return elements;
	}

	// True for an element without attributes whose children are text only; `r_text` is that text.
	static bool _xml_text_only(const Variant &p_element, String &r_text) {
		const Dictionary element = p_element;
		if (!Dictionary(element.get(XML::KEY_ATTRIBUTES, Dictionary())).is_empty()) {
			return false;
		}
		r_text = String();
		for (const Variant &grand : Array(element.get(XML::KEY_CHILDREN, Array()))) {
			if (grand.get_type() != Variant::STRING) {
				return false;
			}
			r_text += String(grand);
		}
		return true;
	}

	// The records of an XML element's child elements: their attributes and text-only child elements as text.
	static Array _xml_records(const Variant &p_element) {
		Array records;
		for (const Variant &child : _xml_elements(p_element)) {
			Dictionary record;
			const Dictionary attributes = Dictionary(child).get(XML::KEY_ATTRIBUTES, Dictionary());
			for (const KeyValue<Variant, Variant> &kv : attributes) {
				record[String(DataTableXml::unescape_name(String(kv.key)))] = String(kv.value);
			}
			// A child element with only text is a field of the row (`<hp>100</hp>`): its tag is the column (#729).
			for (const Variant &grand : _xml_elements(child)) {
				String text;
				const String field = DataTableXml::unescape_name(String(Dictionary(grand).get(XML::KEY_NAME, String())));
				if (_xml_text_only(grand, text) && !record.has(field)) {
					record[field] = text;
				}
			}
			records.push_back(record);
		}
		return records;
	}

	// XML keeps every value as text: a column whose texts all write back unchanged as one literal type (`32`, `true`,
	// `1.5`, as `infer_types` reads a CSV) takes that type; `007`, `1.50` or an empty text keep the column a String (#729).
	static void _infer_text_columns(EditorDataTableSink &r_sink) {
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

	static bool _is_container(const Variant &p_value) {
		return p_value.get_type() == Variant::DICTIONARY || p_value.get_type() == Variant::ARRAY;
	}

	static int _container_size(const Variant &p_value) {
		return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value).size() : (p_value.get_type() == Variant::ARRAY ? Array(p_value).size() : 0);
	}

	// A list or a dictionary whose entries are all dictionaries, one of them with fields (`allow_map`: a dictionary of records
	// counts).
	static bool _is_table(const Variant &p_node, bool p_allow_map) {
		if (p_node.get_type() == Variant::DICTIONARY && !p_allow_map) {
			return false;
		}
		Array entries;
		if (p_node.get_type() == Variant::ARRAY) {
			entries = p_node;
		} else if (p_node.get_type() == Variant::DICTIONARY) {
			entries = Dictionary(p_node).values();
		}
		if (entries.is_empty()) {
			return false;
		}
		bool has_field = false;
		for (const Variant &entry : entries) {
			if (entry.get_type() != Variant::DICTIONARY) {
				return false;
			}
			has_field = has_field || !Dictionary(entry).is_empty();
		}
		return has_field;
	}

	static void _find_in(const Variant &p_node, const PackedStringArray &p_path, bool p_allow_map, Vector<Location> &r_locations) {
		if (!_is_container(p_node)) {
			return;
		}
		const bool found_here = _is_table(p_node, p_allow_map);
		const bool is_map = p_node.get_type() == Variant::DICTIONARY;
		if (found_here) {
			Location found;
			found.kind = SNAME("document");
			found.key = _join(p_path);
			found.name = found.key;
			found.row_count = _container_size(p_node);
			r_locations.push_back(found);
			if (!is_map) {
				return; // The rows of a list are not tables.
			}
		}
		if (p_path.size() >= MAX_FIND_DEPTH) {
			return;
		}
		// The rows of a dictionary of records are no tables, but a list inside them may be.
		const bool rows = found_here && is_map;
		if (is_map) {
			for (const KeyValue<Variant, Variant> &kv : Dictionary(p_node)) {
				if (kv.value.get_type() == Variant::ARRAY || (kv.value.get_type() == Variant::DICTIONARY && !rows)) {
					_find_in(kv.value, _child_path(p_path, String(kv.key)), p_allow_map, r_locations);
				}
			}
		} else {
			const Array list = p_node;
			for (int i = 0; i < list.size(); i++) {
				if (list[i].get_type() == Variant::ARRAY || list[i].get_type() == Variant::DICTIONARY) {
					_find_in(list[i], _child_path(p_path, itos(i)), p_allow_map, r_locations);
				}
			}
		}
	}

	// True when the children of the element are all elements of one tag with attributes or text-only fields, and no text.
	static bool _xml_is_list(const Variant &p_element) {
		const Array children = Dictionary(p_element).get(XML::KEY_CHILDREN, Array());
		const Array elements = _xml_elements(p_element);
		bool list = !elements.is_empty();
		bool attributes = false;
		String tag;
		for (const Variant &child : children) {
			list = list && (child.get_type() == Variant::DICTIONARY || String(child).strip_edges().is_empty()); // Text between the elements.
		}
		for (int i = 0; i < elements.size() && list; i++) {
			const Dictionary child = elements[i];
			const String name = child.get(XML::KEY_NAME, String());
			list = (i == 0 || name == tag);
			tag = name;
			attributes = attributes || !Dictionary(child.get(XML::KEY_ATTRIBUTES, Dictionary())).is_empty();
			for (const Variant &grand : Array(child.get(XML::KEY_CHILDREN, Array()))) {
				// An element with text is no record of attributes: the Tree dock shows it (#874 T10).
				list = list && (grand.get_type() != Variant::STRING || String(grand).strip_edges().is_empty());
				String text;
				attributes = attributes || (grand.get_type() == Variant::DICTIONARY && _xml_text_only(grand, text)); // A field `<hp>100</hp>`.
			}
		}
		return list && attributes;
	}

	static void _find_xml(const Variant &p_element, const PackedStringArray &p_path, const String &p_name, Vector<Location> &r_locations) {
		const Array children = Dictionary(p_element).get(XML::KEY_CHILDREN, Array());
		const Array elements = _xml_elements(p_element);
		if (_xml_is_list(p_element)) {
			Location found;
			found.kind = SNAME("document");
			found.key = _join(p_path);
			found.name = p_name;
			found.row_count = elements.size();
			r_locations.push_back(found);
		}
		if (p_path.size() >= MAX_FIND_DEPTH * 2) {
			return;
		}
		for (int i = 0; i < children.size(); i++) {
			if (children[i].get_type() == Variant::DICTIONARY) {
				const String name = Dictionary(children[i]).get(XML::KEY_NAME, String());
				_find_xml(children[i], _child_path(_child_path(p_path, XML::KEY_CHILDREN), itos(i)), p_name + "/" + name, r_locations);
			}
		}
	}

public:
	virtual String get_text_notice() const override { return text_notice; }
	virtual void clear_text_notice() override { text_notice = String(); }

protected:
	virtual void _load() override {
		format = _format_of(resource);
		xml = resource.is_valid() && resource->get_class() == "XML";
		path = _split(String(location.key));
		tree = _tree_of(_get_text());
		const Variant xml_element = xml ? _container_of(tree, path) : Variant();
		const Variant container = xml ? Variant(_xml_is_list(xml_element) ? _xml_records(xml_element) : Array()) : _container_of(tree, path);
		// A single record stays one row; an XML element is never one.
		single_record = !xml && DataTableRecords::is_single_record(container);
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
		EditorDataTableSink sink;
		DataTableCodecContext context;
		const Variant records = DataTableRecords::as_records(container, single);
		if (records.get_type() == Variant::ARRAY || records.get_type() == Variant::DICTIONARY) {
			DataTableRecords::read_records(records, context, sink);
		}
		if (xml) {
			_infer_text_columns(sink);
		}
		keyed = context.key_column == StringName(DataTableCodecContext::KEY_COLUMN);
		if (keyed) {
			const int key_field = sink.names.find(StringName(DataTableCodecContext::KEY_COLUMN));
			if (key_field != -1 && sink.types[key_field] == Variant::STRING && _editor_data_table_all_int_keys(sink.rows, DataTableCodecContext::KEY_COLUMN)) {
				sink.types[key_field] = Variant::INT; // Keys that are int literals are int, like DataTable.load().
			}
		}
		if (format.is_valid() && format->get_format_name() == "JSON") {
			_editor_data_table_whole_numbers(_get_text(), sink.names, sink.types, sink.rows);
		}
		_fill(sink.names, sink.types, sink.rows);
		if (keyed && table->find_column(DataTableCodecContext::KEY_COLUMN) != -1) {
			table->set_key_column(DataTableCodecContext::KEY_COLUMN); // The keys become the row header.
		}
	}

	// One edit of the text under construction. False when the format refuses it (the edit is undone, the file is read again).
	bool _apply(const String &p_action, const PackedStringArray &p_path, const String &p_key, const Variant &p_value, int p_index = -1) {
		const Ref<DataResult> result = format->edit_text(pending_text, EditorDataFormat::make_edit(p_action, p_path, p_key, p_value, p_index), Ref<Resource>());
		if (result.is_null() || !result->is_ok() || result->get_value().get_type() != Variant::STRING) {
			return false;
		}
		pending_text = result->get_value();
		const PackedStringArray warnings = result->get_warnings();
		if (!warnings.is_empty()) {
			text_notice = warnings[0];
		}
		return true;
	}

	virtual void _commit() override {
		TextDataFile *file = Object::cast_to<TextDataFile>(resource.ptr());
		keyed = keyed && table->get_column_count() > 0 && table->get_column_name(0) == StringName(DataTableCodecContext::KEY_COLUMN);
		if (keyed) {
			_name_new_keys();
		}
		DataTableCodecContext context;
		context.options.instantiate();
		context.key_column = keyed ? StringName(DataTableCodecContext::KEY_COLUMN) : StringName();
		Variant data;
		if (file == nullptr || format.is_null() || DataTableRecords::write(EditorDataTableSource(*table.ptr()), context, data) != OK) {
			// A Key that is missing or taken: the dock reloads the file, the edit is undone.
			last_error = context.error.contains("repeated") ? ERR_ALREADY_EXISTS : ERR_INVALID_DATA;
			reload_after_commit = true;
			return;
		}
		pending_text = _get_text();
		Error err = OK;
		if (single) {
			err = _commit_single(data);
		} else {
			err = _commit_rows(data);
		}
		if (err == OK && pending_text != _get_text()) {
			// A format that writes the changed line again can drop the comment of that line: the notice says it (#581).
			const String ending = resource->get_class().to_lower();
			const bool lost_comments = EditorDataDocument::count_comments(pending_text, ending) < EditorDataDocument::count_comments(_get_text(), ending);
			writing = true;
			err = file->parse(pending_text, true); // Emits `changed`.
			writing = false;
			if (err == OK && lost_comments) {
				text_notice = TTR("This edit could not keep the text of the file: comments and formatting will be rewritten on save.");
			}
		}
		if (err != OK) {
			last_error = err;
		}
		tree = _tree_of(_get_text());
		// A Dictionary keeps its order in the file by key: the rows are read again.
		reload_after_commit = reload_after_commit || keyed || err != OK;
	}

	Error _commit_rows(const Variant &p_data) {
		// The codec gives one record per row; anything else would shift the rows against their origin.
		const int record_count = keyed ? Dictionary(p_data).size() : Array(p_data).size();
		if (record_count != table->get_row_count() || (int)origin.size() < table->get_row_count()) {
			reload_after_commit = true;
			return ERR_INVALID_DATA;
		}
		// Elements that were plain values (and still are) are stored as plain values.
		LocalVector<bool> next_plain;
		bool all_plain = plain.size() > 0;
		for (const bool is_plain : plain) {
			all_plain = all_plain && is_plain;
		}
		Array list;
		Dictionary map;
		const Array keys = keyed ? Dictionary(p_data).keys() : Array();
		for (int row = 0; row < table->get_row_count(); row++) {
			const Dictionary record = keyed ? Dictionary(Dictionary(p_data)[keys[row]]) : Dictionary(Array(p_data)[row]);
			bool was_plain = origin[row] >= 0 && origin[row] < (int)plain.size() ? plain[origin[row]] : all_plain;
			if (const bool *by_key = keyed ? plain_by_key.getptr(String(keys[row])) : nullptr) {
				was_plain = *by_key;
			}
			const bool unwrap = !xml && was_plain && (record.is_empty() || (record.size() == 1 && record.has(DataTableRecords::VALUE_COLUMN)));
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
		plain = next_plain;
		if (xml) {
			return _write_elements(list, rows_origin) ? OK : ERR_INVALID_DATA;
		}
		const Variant container = keyed ? Variant(map) : Variant(list);
		if (_patch_cells(container, rows_origin)) {
			return OK;
		}
		return _apply(EditorDataFormat::ACTION_SET_VALUE, path, String(), container) ? OK : ERR_INVALID_DATA;
	}

	// The child elements of the XML element: the record of a row is its attributes (as text), the rest of an element that was
	// a row before stays.
	bool _write_elements(const Array &p_records, const PackedInt32Array &p_origin) {
		const Variant element = _container_of(tree, path);
		const Array old_children = _xml_elements(element);
		const String tag = old_children.is_empty() ? String("item") : String(Dictionary(old_children[0]).get(XML::KEY_NAME, String("item")));
		// The columns that are text-only child elements (`<hp>100</hp>`) in some row; every other column is an attribute.
		HashSet<String> element_columns;
		for (const Variant &old_child : old_children) {
			for (const Variant &grand : _xml_elements(old_child)) {
				String text;
				if (_xml_text_only(grand, text)) {
					element_columns.insert(DataTableXml::unescape_name(String(Dictionary(grand).get(XML::KEY_NAME, String()))));
				}
			}
		}
		Array children;
		for (int row = 0; row < p_records.size(); row++) {
			Dictionary attributes;
			Dictionary fields;
			for (const KeyValue<Variant, Variant> &kv : Dictionary(p_records[row])) {
				if (element_columns.has(String(kv.key))) {
					fields[kv.key] = DataTableColumn::value_to_text(kv.value);
				} else {
					attributes[DataTableXml::escape_name(String(kv.key))] = DataTableColumn::value_to_text(kv.value);
				}
			}
			Dictionary child;
			if (p_origin[row] >= 0 && p_origin[row] < old_children.size()) {
				child = Dictionary(old_children[p_origin[row]]).duplicate();
			} else {
				child[XML::KEY_NAME] = tag;
				child[XML::KEY_CHILDREN] = Array();
			}
			child[XML::KEY_ATTRIBUTES] = attributes;
			// The text-only elements follow the cells: changed in place, a cell without a value removes its element, a new
			// one is added at the end.
			Array grandchildren;
			HashSet<String> seen;
			for (const Variant &grand : Array(child.get(XML::KEY_CHILDREN, Array()))) {
				String text;
				const String name = grand.get_type() == Variant::DICTIONARY ? String(DataTableXml::unescape_name(String(Dictionary(grand).get(XML::KEY_NAME, String())))) : String();
				if (grand.get_type() == Variant::DICTIONARY && _xml_text_only(grand, text) && element_columns.has(name) && !seen.has(name)) {
					seen.insert(name);
					if (fields.has(name)) {
						Dictionary field = Dictionary(grand).duplicate();
						Array field_children;
						field_children.push_back(fields[name]);
						field[XML::KEY_CHILDREN] = field_children;
						grandchildren.push_back(field);
					}
				} else {
					grandchildren.push_back(grand);
				}
			}
			for (const KeyValue<Variant, Variant> &kv : fields) {
				if (!seen.has(String(kv.key))) {
					Dictionary field;
					field[XML::KEY_NAME] = DataTableXml::escape_name(String(kv.key));
					field[XML::KEY_ATTRIBUTES] = Dictionary();
					Array field_children;
					field_children.push_back(kv.value);
					field[XML::KEY_CHILDREN] = field_children;
					grandchildren.push_back(field);
				}
			}
			child[XML::KEY_CHILDREN] = grandchildren;
			children.push_back(child);
		}
		return _apply(EditorDataFormat::ACTION_SET_VALUE, _child_path(path, XML::KEY_CHILDREN), String(), children);
	}

	// JSON and YAML patch their text per value: when the rows are the rows of the file (same count, same keys, same order),
	// only the cells that differ are written, so the spelling of the other cells (1.50, escapes), comments and blank lines stay
	// (#581). False: not applicable.
	bool _patch_cells(const Variant &p_data, const PackedInt32Array &p_origin) {
		const String class_name = resource.is_valid() ? resource->get_class() : String();
		if (class_name != "JSON" && class_name != "YAML") {
			return false;
		}
		const Variant old_data = _container_of(tree, path);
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
		const String text_before = pending_text;
		for (int row = 0; row < count; row++) {
			PackedStringArray row_path = path;
			row_path.push_back(is_map ? String(new_keys[row]) : itos(row));
			const Variant before = is_map ? Dictionary(old_data)[old_keys[row]] : Array(old_data)[row];
			const Variant after = is_map ? Dictionary(p_data)[new_keys[row]] : Array(p_data)[row];
			bool done = true;
			if (before.get_type() != Variant::DICTIONARY || after.get_type() != Variant::DICTIONARY) {
				done = before == after || _apply(EditorDataFormat::ACTION_SET_VALUE, row_path, String(), after);
			} else {
				done = _patch_record(row_path, before, after);
			}
			if (!done) {
				pending_text = text_before;
				return false; // The whole container is written instead.
			}
		}
		return true;
	}

	// The values of the record at p_path that differ, are new or are gone, each as an edit (JSON, YAML).
	bool _patch_record(const PackedStringArray &p_path, const Dictionary &p_before_record, const Dictionary &p_after) {
		// A renamed column: the key is renamed where it is, so it keeps its place in the record (#874 A3).
		Dictionary p_before = p_before_record;
		const Array before_keys = p_before_record.keys();
		const Array after_keys = p_after.keys();
		for (int i = 0; i < before_keys.size() && before_keys.size() == after_keys.size(); i++) {
			if (before_keys[i] != after_keys[i] && !p_after.has(before_keys[i]) && !p_before_record.has(after_keys[i])) {
				if (!_apply(EditorDataFormat::ACTION_RENAME, _child_path(p_path, String(before_keys[i])), String(after_keys[i]), Variant())) {
					return false;
				}
				p_before[after_keys[i]] = p_before_record[before_keys[i]];
				p_before.erase(before_keys[i]);
			}
		}
		for (const KeyValue<Variant, Variant> &kv : p_after) {
			bool done = true;
			if (!p_before.has(kv.key)) {
				done = _apply(EditorDataFormat::ACTION_ADD_VALUE, p_path, String(kv.key), kv.value);
			} else if (p_before[kv.key] != kv.value) {
				done = _apply(EditorDataFormat::ACTION_SET_VALUE, _child_path(p_path, String(kv.key)), String(), kv.value);
			}
			if (!done) {
				return false;
			}
		}
		for (const Variant &key : p_before.keys()) {
			if (!p_after.has(key) && !_apply(EditorDataFormat::ACTION_REMOVE, _child_path(p_path, String(key)), String(), Variant())) {
				return false;
			}
		}
		// A moved column: the keys take the order of the columns (#874 A3), when the record has every key once.
		const Variant now = _container_of(_tree_of(pending_text), p_path);
		if (now.get_type() == Variant::DICTIONARY && Dictionary(now).keys() != after_keys && Dictionary(now).size() == after_keys.size()) {
			for (int i = 0; i < after_keys.size(); i++) {
				if (!_apply(EditorDataFormat::ACTION_MOVE, _child_path(p_path, String(after_keys[i])), String(), Variant(), i)) {
					return false;
				}
			}
		}
		return true;
	}

	// A single node shown as one row: its record is the container. JSON and YAML patch the values that differ, the other
	// formats take the record as one value (XML attributes, TOML keys keep their text).
	Error _commit_single(const Variant &p_data) {
		const Array rows = p_data;
		const Variant old_data = _container_of(tree, path);
		if (rows.size() != 1 || old_data.get_type() != Variant::DICTIONARY) {
			reload_after_commit = true;
			return ERR_INVALID_PARAMETER; // A single node is one row: no row is added or removed.
		}
		const Dictionary record = rows[0];
		const String class_name = resource->get_class();
		bool done = false;
		if (class_name == "JSON" || class_name == "YAML") {
			const String text_before = pending_text;
			done = _patch_record(path, old_data, record);
			if (!done) {
				pending_text = text_before;
			}
		}
		if (!done) {
			done = _apply(EditorDataFormat::ACTION_SET_VALUE, path, String(), record);
		}
		reload_after_commit = reload_after_commit || !done || Dictionary(old_data).keys() != record.keys();
		return done ? OK : ERR_INVALID_DATA;
	}

public:
	static constexpr int MAX_FIND_DEPTH = 8;

	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations) {
		const Ref<EditorDataFormat> found_format = _format_of(p_resource);
		if (found_format.is_null()) {
			return;
		}
		Resource *res = p_resource.ptr();
		// YAML (a module, so called by name): with several documents, a table edit would encode the first document
		// only and the others would be lost.
		if (res->has_method(SNAME("get_document_count")) && int(res->call(SNAME("get_document_count"))) > 1) {
			return;
		}
		const bool is_xml = res->get_class() == "XML";
		const Variant root = found_format->get_tree_from_text(EditorDataDocument::get_text_of(res), Ref<Resource>());
		if (root.get_type() == Variant::NIL) {
			return;
		}
		const int found = r_locations.size();
		if (is_xml) {
			if (root.get_type() == Variant::DICTIONARY) {
				_find_xml(root, PackedStringArray(), String(Dictionary(root).get(XML::KEY_NAME, String())), r_locations);
			}
			return;
		}
		// A dictionary of records is a table too.
		_find_in(root, PackedStringArray(), true, r_locations);
		// A file that is one record with plain values is a table of one row (#823 decision of 2026-12-15).
		if (r_locations.size() == found && DataTableRecords::is_single_record(root)) {
			Location location;
			location.kind = SNAME("document");
			location.key = String(); // The root.
			location.row_count = 1;
			r_locations.push_back(location);
		}
	}

	virtual bool is_single_record() const override { return single_record; }

	// A nested container is no value of the row: it is a table of its own, opened from the tree.
	virtual PackedStringArray get_cell_path(int p_row, int p_column) const override {
		if (xml || format.is_null() || !table->has_cell(p_row, p_column) || !DataTableRecords::is_tree_node(table->get_cell(p_row, p_column))) {
			return PackedStringArray();
		}
		PackedStringArray cell_path = path;
		cell_path.push_back(keyed ? DataTableColumn::value_to_text(table->get_cell(p_row, 0)) : itos(p_row));
		if (p_row >= (int)plain.size() || !plain[p_row]) {
			cell_path.push_back(String(table->get_column_name(p_column))); // A plain element is the container itself.
		}
		Variant node;
		if (!_walk(tree, cell_path, node) || !_is_container(node)) {
			return PackedStringArray();
		}
		return cell_path;
	}
	virtual bool is_cell_read_only(int p_row, int p_column) const override {
		return is_column_read_only(p_column) || (table->has_cell(p_row, p_column) && DataTableRecords::is_tree_node(table->get_cell(p_row, p_column)));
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
class INITableSource : public EditorDataTable {
	GDCLASS(INITableSource, EditorDataTable);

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
			err = DataTableRecordIO::write(*writer.ptr(), EditorDataTableSource(*table.ptr()), context, keyed);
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

// Registry and shared code.

void EditorDataTable::_register_builtin_sources() {
	static bool registered = false;
	if (registered) {
		return;
	}
	registered = true;
	register_source("csv", &CSVTableSource::find, &_editor_data_table_create<CSVTableSource>);
	register_source("document", &DocumentTableSource::find, &_editor_data_table_create<DocumentTableSource>);
	register_source("ini", &INITableSource::find, &_editor_data_table_create<INITableSource>);
}

void EditorDataTable::register_source(const char *p_kind, FindFunc p_find, CreateFunc p_create) {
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

Vector<EditorDataTable::Location> EditorDataTable::find_tables(const Ref<Resource> &p_resource) {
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

Ref<EditorDataTable> EditorDataTable::create_for(const Ref<Resource> &p_resource, const Location &p_location) {
	_register_builtin_sources();
	ERR_FAIL_COND_V(p_resource.is_null(), Ref<EditorDataTable>());
	for (const Factory &factory : factories) {
		if (p_location.kind == StringName(factory.kind)) {
			Ref<EditorDataTable> file = factory.create();
			file->setup(p_resource, p_location);
			return file;
		}
	}
	ERR_FAIL_V_MSG(Ref<EditorDataTable>(), vformat("No data table source of kind \"%s\".", p_location.kind));
}

void EditorDataTable::setup(const Ref<Resource> &p_resource, const Location &p_location) {
	const Callable callable = callable_mp(this, &EditorDataTable::_resource_changed);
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

void EditorDataTable::reload() {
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

void EditorDataTable::flush() {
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

void EditorDataTable::_resource_changed() {
	if (!writing && !loading) {
		_reload_keeping_edits();
	}
}

void EditorDataTable::set_hint_schema(const Ref<DataTableSchema> &p_schema) {
	hint_schema = p_schema;
	if (resource.is_valid()) {
		_reload_keeping_edits();
	}
}

void EditorDataTable::_reload_keeping_edits() {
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

Ref<DataTableSchema> EditorDataTable::create_schema(const String &p_file_path) const {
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

Ref<DataTableColumn> EditorDataTable::_make_field(const StringName &p_name, Variant::Type p_type) const {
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

void EditorDataTable::_fill(const LocalVector<StringName> &p_names, const LocalVector<Variant::Type> &p_types, const Array &p_rows, bool p_text_cells) {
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

void EditorDataTable::_commit_data(const Variant &p_data) {
	if (TextDataFile *format = Object::cast_to<TextDataFile>(resource.ptr())) {
		format->set_data(p_data);
	}
}

// New rows without a Key get one, so a row can be added before its Key is typed.
void EditorDataTable::_name_new_keys() {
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

String EditorDataTable::_get_text() const {
	if (const TextDataFile *format = Object::cast_to<TextDataFile>(resource.ptr())) {
		const String text = format->get_parsed_text();
		return text.is_empty() ? format->encode_to_text() : text;
	}
	if (const TextFile *file = Object::cast_to<TextFile>(resource.ptr())) {
		return file->get_text(); // A text file that is no data file (Markdown, #617): the text is the data.
	}
	return String();
}

String EditorDataTable::get_kept_text() const {
	if (const TextDataFile *format = Object::cast_to<TextDataFile>(resource.ptr())) {
		return format->get_parsed_text();
	}
	return String();
}

bool EditorDataTable::_set_text(const String &p_text) {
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

EditorDataTable::CellState EditorDataTable::get_cell_state(int p_row, int p_column) const {
	const int64_t key = _editor_data_table_cell_key(p_row, p_column);
	if (!issue_messages.has(key)) {
		return CELL_STATE_NONE;
	}
	return missing_cells.has(key) ? CELL_STATE_MISSING : CELL_STATE_INVALID;
}

String EditorDataTable::get_cell_message(int p_row, int p_column) const {
	const String *message = issue_messages.getptr(_editor_data_table_cell_key(p_row, p_column));
	return message ? *message : String();
}

void EditorDataTable::set_issues(const Ref<DataTableValidation> &p_issues, bool p_empty_as_missing) {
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
		const int64_t key = _editor_data_table_cell_key(row, column);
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
