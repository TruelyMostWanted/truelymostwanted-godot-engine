/**************************************************************************/
/*  file_data_table.cpp                                                   */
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

#include "file_data_table.h"

#include "core/core_string_names.h"
#include "core/io/data_table_codec.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/record_reader.h"
#include "core/io/record_writer.h"
#include "core/io/text_data_file.h"
#include "core/io/xml_format.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/string/char_utils.h"
#include "core/string/translation_server.h"
#include "core/variant/variant_parser.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"

static int64_t _file_data_table_cell_key(int p_row, int p_column) {
	return ((int64_t)p_row << 32) | (uint32_t)p_column;
}

// Whether the text of a JSON file writes the value of `p_key` with a decimal point or an exponent.
static bool _file_data_table_json_writes_float(const String &p_text, const String &p_key) {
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
static void _file_data_table_whole_numbers(const String &p_text, const LocalVector<StringName> &p_names, LocalVector<Variant::Type> &r_types, const Array &p_rows) {
	for (uint32_t column = 0; column < r_types.size(); column++) {
		if (r_types[column] != Variant::FLOAT || _file_data_table_json_writes_float(p_text, String(p_names[column]))) {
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

// An int literal without a leading zero (`7`, `-3`, not `007`): the text of such a key is an int.
static bool _file_data_table_is_int_key(const String &p_text) {
	const String digits = p_text.begins_with("-") ? p_text.substr(1) : p_text;
	return p_text.is_valid_int() && !(digits.length() > 1 && digits.begins_with("0"));
}

// True if every record has the text of an int key in the field.
static bool _file_data_table_all_int_keys(const Array &p_rows, const String &p_field) {
	for (int row = 0; row < p_rows.size(); row++) {
		const Dictionary record = p_rows[row];
		const Variant *value = record.getptr(p_field);
		if (!value || value->get_type() != Variant::STRING || !_file_data_table_is_int_key(*value)) {
			return false;
		}
	}
	return p_rows.size() > 0;
}

// The rows a DataTable gives to the codecs.
class FileDataRowSource : public DataTableRowSource {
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

	explicit FileDataRowSource(const DataTable &p_table) :
			table(p_table) {}
};

// The rows a reader gives, as the columns and records of FileDataTable::_fill(): the type of a column is the type its cells
// have, Variant (NIL) when they differ.
class FileDataRowSink : public DataTableRowSink {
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

static String _escape(const String &p_segment) {
	return p_segment.replace("~", "~0").replace("/", "~1");
}
static String _unescape(const String &p_segment) {
	return p_segment.replace("~1", "/").replace("~0", "~");
}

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

// The table and the row of an INI section name: `Heroes.knight` and `item_2` (a name that ends in `_<digits>`) are rows of the
// tables `Heroes` and `item` (#728); other names have no table.
static bool _ini_split_section(const String &p_name, String &r_table, String &r_row) {
	const int dot = p_name.find_char('.');
	if (dot > 0 && dot < p_name.length() - 1) {
		r_table = p_name.left(dot);
		r_row = p_name.substr(dot + 1);
		return true;
	}
	const int underscore = p_name.rfind_char('_');
	if (underscore > 0 && underscore < p_name.length() - 1 && p_name.substr(underscore + 1).is_valid_int() && !p_name.contains_char('/')) {
		r_table = p_name.left(underscore);
		r_row = p_name.substr(underscore + 1);
		return true;
	}
	return false;
}

// A binary layout file (`.bin`, class of the binary_layout module): its records are read by the module, called by name.
static bool _is_binary(const Ref<Resource> &p_resource) {
	return p_resource.is_valid() && p_resource->is_class("BinaryRecordFile");
}

// The type of the cells of a binary layout field kind (the constants of BinaryLayout).
static Variant::Type _binary_kind_type(int p_kind) {
	const StringName layout_class = "BinaryLayout";
	if (p_kind == ClassDB::get_integer_constant(layout_class, "FIELD_FLOAT32") || p_kind == ClassDB::get_integer_constant(layout_class, "FIELD_FLOAT64")) {
		return Variant::FLOAT;
	}
	if (p_kind == ClassDB::get_integer_constant(layout_class, "FIELD_BOOL") || p_kind == ClassDB::get_integer_constant(layout_class, "FIELD_OBJECT")) {
		return Variant::BOOL;
	}
	if (p_kind == ClassDB::get_integer_constant(layout_class, "FIELD_TEXT")) {
		return Variant::STRING;
	}
	if (p_kind == ClassDB::get_integer_constant(layout_class, "FIELD_VECTOR2")) {
		return Variant::VECTOR2;
	}
	if (p_kind == ClassDB::get_integer_constant(layout_class, "FIELD_VECTOR3")) {
		return Variant::VECTOR3;
	}
	if (p_kind == ClassDB::get_integer_constant(layout_class, "FIELD_COLOR")) {
		return Variant::COLOR;
	}
	return Variant::INT;
}

// The format of a data file, by the class of its resource (`CSV`, `INI`, `JSON`, `YAML`, `TOML`, `XML`, `CFG`).
static Ref<EditorDataFormat> _format_of(const Ref<Resource> &p_resource) {
	const EditorDataFormats *formats = EditorDataFormats::get_singleton();
	const String name = p_resource.is_valid() ? p_resource->get_class() : String();
	if (!formats || !(name == "CSV" || name == "INI" || name == "JSON" || name == "YAML" || name == "TOML" || name == "XML" || name == "CFG")) {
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

Variant _container_of(const Variant &p_tree, const PackedStringArray &p_path) {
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
static void _infer_text_columns(FileDataRowSink &r_sink) {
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

static bool _table_is_container(const Variant &p_value) {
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

static void _find_in(const Variant &p_node, const PackedStringArray &p_path, bool p_allow_map, Vector<FileDataTable::Location> &r_locations) {
	if (!_table_is_container(p_node)) {
		return;
	}
	const bool found_here = _is_table(p_node, p_allow_map);
	const bool is_map = p_node.get_type() == Variant::DICTIONARY;
	if (found_here) {
		FileDataTable::Location found;
		found.key = _join(p_path);
		found.name = found.key;
		found.row_count = _container_size(p_node);
		r_locations.push_back(found);
		if (!is_map) {
			return; // The rows of a list are not tables.
		}
	}
	if (p_path.size() >= FileDataTable::MAX_FIND_DEPTH) {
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

static void _find_xml(const Variant &p_element, const PackedStringArray &p_path, const String &p_name, Vector<FileDataTable::Location> &r_locations) {
	const Array children = Dictionary(p_element).get(XML::KEY_CHILDREN, Array());
	const Array elements = _xml_elements(p_element);
	if (_xml_is_list(p_element)) {
		FileDataTable::Location found;
		found.key = _join(p_path);
		found.name = p_name;
		found.row_count = elements.size();
		r_locations.push_back(found);
	}
	if (p_path.size() >= FileDataTable::MAX_FIND_DEPTH * 2) {
		return;
	}
	for (int i = 0; i < children.size(); i++) {
		if (children[i].get_type() == Variant::DICTIONARY) {
			const String name = Dictionary(children[i]).get(XML::KEY_NAME, String());
			_find_xml(children[i], _child_path(_child_path(p_path, XML::KEY_CHILDREN), itos(i)), p_name + "/" + name, r_locations);
		}
	}
}

// The separator of a CSV text: the one of `,` `;` and a tab that the first line has most outside quotes.
static char32_t _csv_separator(const String &p_text) {
	int counts[3] = { 0, 0, 0 };
	bool quoted = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == '"') {
			quoted = !quoted;
		} else if (!quoted && (c == '\n' || c == '\r')) {
			break;
		} else if (!quoted) {
			counts[c == ',' ? 0 : (c == ';' ? 1 : (c == '\t' ? 2 : 0))] += (c == ',' || c == ';' || c == '\t') ? 1 : 0;
		}
	}
	const int best = counts[1] > counts[0] && counts[1] >= counts[2] ? 1 : (counts[2] > counts[0] ? 2 : 0);
	return best == 1 ? ';' : (best == 2 ? '\t' : ',');
}

// The cells of the first line of a CSV text (a header without rows has no records to give them).
static PackedStringArray _csv_header(const String &p_text, char32_t *r_separator) {
	const char32_t separator = _csv_separator(p_text);
	if (r_separator) {
		*r_separator = separator;
	}
	PackedStringArray cells;
	String cell;
	bool quoted = false;
	bool any = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (quoted) {
			if (c == '"' && i + 1 < p_text.length() && p_text[i + 1] == '"') {
				cell += '"';
				i++;
			} else if (c == '"') {
				quoted = false;
			} else {
				cell += c;
			}
		} else if (c == '"') {
			quoted = true;
			any = true;
		} else if (c == separator) {
			cells.push_back(cell);
			cell = String();
			any = true;
		} else if (c == '\n' || c == '\r') {
			break;
		} else {
			cell += c;
			any = true;
		}
	}
	if (any) {
		cells.push_back(cell);
	}
	return cells;
}

static String _csv_line(const PackedStringArray &p_cells, char32_t p_separator) {
	String line;
	for (int i = 0; i < p_cells.size(); i++) {
		const String &cell = p_cells[i];
		const bool quote = cell.contains_char('"') || cell.contains_char(p_separator) || cell.contains_char('\n') || cell.contains_char('\r');
		line += (i > 0 ? String::chr(p_separator) : String()) + (quote ? "\"" + cell.replace("\"", "\"\"") + "\"" : cell);
	}
	return line;
}

void FileDataTable::_load() {
	if (_is_binary(resource)) {
		// One column per field of the layout, typed by its kind; the records are plain values.
		LocalVector<StringName> names;
		LocalVector<Variant::Type> types;
		Object *layout_object = resource->call(SNAME("get_layout"));
		for (int i = 0; layout_object && i < int(layout_object->call(SNAME("get_field_count"))); i++) {
			names.push_back(layout_object->call(SNAME("get_field_name"), i));
			types.push_back(_binary_kind_type(layout_object->call(SNAME("get_field_kind"), i)));
		}
		_fill(names, types, binary_records);
		return;
	}
	format = _format_of(resource);
	const String file_class = resource.is_valid() ? resource->get_class() : String();
	xml = file_class == "XML";
	csv = file_class == "CSV";
	text_cells = csv || file_class == "INI";
	path = _split(String(location.key));
	ini_group = String();
	if (file_class == "INI" && path.size() == 1) {
		const Variant flat = format->get_tree_from_text(_get_text(), Ref<Resource>());
		if (flat.get_type() == Variant::DICTIONARY && !Dictionary(flat).has(path[0])) {
			for (const KeyValue<Variant, Variant> &kv : Dictionary(flat)) {
				String table_name;
				String row_name;
				if (_ini_split_section(kv.key, table_name, row_name) && table_name == path[0]) {
					ini_group = path[0];
					break;
				}
			}
		}
	}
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
	FileDataRowSink sink;
	DataTableCodecContext context;
	const Variant records = DataTableRecords::as_records(container, single);
	if (records.get_type() == Variant::ARRAY || records.get_type() == Variant::DICTIONARY) {
		DataTableRecords::read_records(records, context, sink);
	}
	if (xml) {
		_infer_text_columns(sink);
	}
	if (csv && sink.names.is_empty()) {
		// A header without a row has no record to name its columns (#874 A8).
		for (const String &title : _csv_header(_get_text(), nullptr)) {
			sink.names.push_back(title);
			sink.types.push_back(Variant::STRING);
			sink.typed.push_back(true);
		}
	}
	keyed = context.key_column == StringName(DataTableCodecContext::KEY_COLUMN);
	if (keyed) {
		const int key_field = sink.names.find(StringName(DataTableCodecContext::KEY_COLUMN));
		if (key_field != -1 && sink.types[key_field] == Variant::STRING && _file_data_table_all_int_keys(sink.rows, DataTableCodecContext::KEY_COLUMN)) {
			sink.types[key_field] = Variant::INT; // Keys that are int literals are int, like DataTable.load().
		}
	}
	if (format.is_valid() && format->get_format_name() == "JSON") {
		_file_data_table_whole_numbers(_get_text(), sink.names, sink.types, sink.rows);
	}
	_fill(sink.names, sink.types, sink.rows);
	if (keyed && table->find_column(DataTableCodecContext::KEY_COLUMN) != -1) {
		table->set_key_column(DataTableCodecContext::KEY_COLUMN); // The keys become the row header.
	}
}

static String _var_literal(const Variant &p_value) {
	String text;
	VariantWriter::write_to_string(p_value, text);
	return text;
}

// A cell of a CSV holds the text as written: a value of a typed column is the text it writes as.
static Variant _cell_value(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		Dictionary written;
		for (const KeyValue<Variant, Variant> &kv : Dictionary(p_value)) {
			written[kv.key] = _cell_value(kv.value);
		}
		return written;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		Array written;
		for (const Variant &element : Array(p_value)) {
			written.push_back(_cell_value(element));
		}
		return written;
	}
	if (!DataTableColumn::is_data_type(p_value.get_type())) {
		return p_value;
	}
	return DataTableColumn::value_to_text(p_value);
}

// The text an INI value takes after the `=`: text that reads as a number or a bool stays bare, other text is quoted as the
// file does (`name="bow"`), any other value is its literal (`-3.0`). Void when the value has no line form.
static Variant _ini_literal(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		Dictionary written;
		for (const KeyValue<Variant, Variant> &kv : Dictionary(p_value)) {
			const Variant literal = _ini_literal(kv.value);
			if (literal.get_type() != Variant::STRING) {
				return Variant();
			}
			written[kv.key] = literal;
		}
		return written;
	}
	if (p_value.get_type() == Variant::STRING) {
		const String text = p_value;
		const String stripped = text.strip_edges();
		if (text.is_empty() || stripped != text || text.contains_char('"') || text.contains_char('\n') || text.begins_with(";") || text.begins_with("#")) {
			return Variant();
		}
		if (text == "true" || text == "false" || text.is_valid_float()) {
			return text;
		}
		return "\"" + text + "\"";
	}
	if (!DataTableColumn::is_data_type(p_value.get_type()) || p_value.get_type() == Variant::ARRAY) {
		return Variant();
	}
	return _var_literal(p_value);
}

// Whether the cell of the text (`p_before`) and the cell of the table (`p_after`) are the same value: `007` and the int 7 of a
// column the layout types are, so an edit elsewhere never rewrites the spelling of this cell.
static bool _same_cell(const Variant &p_before, const Variant &p_after, bool p_text_cells) {
	if (p_before == p_after) {
		return true;
	}
	if (!p_text_cells || p_before.get_type() != Variant::STRING || p_after.get_type() == Variant::STRING) {
		return false;
	}
	Variant converted;
	return DataTableColumn::coerce(p_after.get_type(), p_before, converted) && converted == p_after;
}

// One edit of the text under construction. False when the format refuses it (the edit is undone, the file is read again).
bool FileDataTable::_apply(const String &p_action, const PackedStringArray &p_virtual_path, const String &p_virtual_key, const Variant &p_value, int p_index) {
	PackedStringArray p_path = p_virtual_path;
	String p_key = p_virtual_key;
	if (!ini_group.is_empty() && p_path.size() >= 1 && p_path[0] == ini_group) {
		// A row of the table is the section `<table>.<row>` of the file.
		const String joiner = !ini_names.is_empty() && ini_names.begin()->value.begins_with(ini_group + "_") ? "_" : ".";
		if (p_path.size() == 1 && p_action == EditorDataFormat::ACTION_ADD_VALUE) {
			p_path = PackedStringArray();
			p_key = ini_group + joiner + p_key;
		} else if (p_path.size() >= 2) {
			const String *real = ini_names.getptr(p_path[1]);
			p_path.set(0, real ? *real : ini_group + joiner + p_path[1]);
			p_path.remove_at(1);
			if (p_path.size() == 1 && p_action == EditorDataFormat::ACTION_RENAME) {
				p_key = ini_group + joiner + p_key;
			}
		} else {
			return false; // The whole table is no section.
		}
	}
	Dictionary edit = EditorDataFormat::make_edit(p_action, p_path, p_key, csv ? _cell_value(p_value) : p_value, p_index);
	if (text_cells && !csv) {
		const Variant literal = _ini_literal(p_value);
		if (literal.get_type() == Variant::STRING || literal.get_type() == Variant::DICTIONARY) {
			edit["literal"] = literal;
		}
	}
	const Ref<DataResult> result = format->edit_text(pending_text, edit, Ref<Resource>());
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

void FileDataTable::_commit() {
	if (_is_binary(resource)) {
		Array rows;
		for (int row = 0; row < table->get_row_count(); row++) {
			Dictionary record;
			for (int column = 0; column < table->get_column_count(); column++) {
				if (table->has_cell(row, column)) {
					record[table->get_column_name(column)] = table->get_cell(row, column);
				}
			}
			rows.push_back(record);
		}
		const String message = _check_binary_records(rows);
		if (!message.is_empty()) {
			last_error = ERR_INVALID_DATA; // The table shows the records again: the refused value goes back.
			last_error_message = message;
			reload_after_commit = true;
		} else {
			binary_records = rows;
			last_error_message = String();
		}
		return;
	}
	TextDataFile *file = Object::cast_to<TextDataFile>(resource.ptr());
	keyed = keyed && table->get_column_count() > 0 && table->get_column_name(0) == StringName(DataTableCodecContext::KEY_COLUMN);
	if (keyed) {
		_name_new_keys();
	}
	DataTableCodecContext context;
	context.options.instantiate();
	context.key_column = keyed ? StringName(DataTableCodecContext::KEY_COLUMN) : StringName();
	Variant data;
	if (file == nullptr || format.is_null() || DataTableRecords::write(FileDataRowSource(*table.ptr()), context, data) != OK) {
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

// The rows of an INI table (`[Heroes.knight]`): sections renamed, removed and added, the others patched in place.
Error FileDataTable::_commit_group(const Variant &p_data) {
	const Dictionary old_rows = _container_of(tree, path);
	const Array old_keys = old_rows.keys();
	const Dictionary rows = p_data;
	const Array keys = rows.keys();
	if (!keyed || (int)origin.size() < keys.size()) {
		reload_after_commit = true;
		return ERR_INVALID_DATA;
	}
	LocalVector<bool> kept;
	kept.resize(old_keys.size());
	for (uint32_t i = 0; i < kept.size(); i++) {
		kept[i] = false;
	}
	Dictionary current = old_rows.duplicate();
	for (int row = 0; row < keys.size(); row++) {
		if (origin[row] >= 0 && origin[row] < old_keys.size()) {
			kept[origin[row]] = true;
			const Variant old_key = old_keys[origin[row]];
			if (String(old_key) != String(keys[row])) {
				if (!_apply(EditorDataFormat::ACTION_RENAME, _child_path(path, String(old_key)), String(keys[row]), Variant())) {
					return ERR_INVALID_DATA;
				}
				current[keys[row]] = current[old_key];
				current.erase(old_key);
			}
		}
	}
	for (int i = 0; i < old_keys.size(); i++) {
		if (!kept[i] && !_apply(EditorDataFormat::ACTION_REMOVE, _child_path(path, String(old_keys[i])), String(), Variant())) {
			return ERR_INVALID_DATA;
		}
	}
	for (int row = 0; row < keys.size(); row++) {
		const Dictionary record = rows[keys[row]];
		if (current.has(keys[row])) {
			if (!_patch_record(_child_path(path, String(keys[row])), current[keys[row]], record)) {
				return ERR_INVALID_DATA;
			}
		} else if (!_apply(EditorDataFormat::ACTION_ADD_VALUE, path, String(keys[row]), record)) {
			return ERR_INVALID_DATA;
		}
	}
	reload_after_commit = true;
	return OK;
}

Error FileDataTable::_commit_rows(const Variant &p_data) {
	if (!ini_group.is_empty()) {
		return _commit_group(p_data);
	}
	if (csv && table->get_row_count() == 0) {
		// No record holds the columns: the header line is the file.
		PackedStringArray header;
		for (int column = 0; column < table->get_column_count(); column++) {
			header.push_back(String(table->get_column_name(column)));
		}
		char32_t separator = ',';
		_csv_header(pending_text, &separator);
		pending_text = header.is_empty() ? String() : _csv_line(header, separator) + "\n";
		reload_after_commit = true;
		return OK;
	}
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
bool FileDataTable::_write_elements(const Array &p_records, const PackedInt32Array &p_origin) {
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
bool FileDataTable::_patch_cells(const Variant &p_data, const PackedInt32Array &p_origin) {
	const String class_name = resource.is_valid() ? resource->get_class() : String();
	if (class_name != "JSON" && class_name != "YAML" && !text_cells) {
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
			done = _same_cell(before, after, text_cells) || _apply(EditorDataFormat::ACTION_SET_VALUE, row_path, String(), after);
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
bool FileDataTable::_patch_record(const PackedStringArray &p_path, const Dictionary &p_before_record, const Dictionary &p_after) {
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
		} else if (!_same_cell(p_before[kv.key], kv.value, text_cells)) {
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
Error FileDataTable::_commit_single(const Variant &p_data) {
	const Array rows = p_data;
	const Variant old_data = _container_of(tree, path);
	if (rows.size() != 1 || old_data.get_type() != Variant::DICTIONARY) {
		reload_after_commit = true;
		return ERR_INVALID_PARAMETER; // A single node is one row: no row is added or removed.
	}
	const Dictionary record = rows[0];
	const String class_name = resource->get_class();
	bool done = false;
	if (class_name == "JSON" || class_name == "YAML" || text_cells) {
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

Vector<FileDataTable::Location> FileDataTable::find(const Ref<Resource> &p_resource) {
	Vector<Location> locations;
	const Ref<EditorDataFormat> found_format = _format_of(p_resource);
	if (found_format.is_null()) {
		return locations;
	}
	Resource *res = p_resource.ptr();
	// YAML (a module, so called by name): with several documents, a table edit would encode the first document
	// only and the others would be lost.
	if (res->has_method(SNAME("get_document_count")) && int(res->call(SNAME("get_document_count"))) > 1) {
		return locations;
	}
	const Variant root = found_format->get_tree_from_text(EditorDataDocument::get_text_of(res), Ref<Resource>());
	if (res->get_class() == "CSV") {
		// A CSV is a table whatever it holds: an empty or broken one says so (#874 A8). Every CSV is a table, also one with a
		// path column (#824 decision of 2026-12-15).
		Location found;
		found.row_count = root.get_type() == Variant::ARRAY ? Array(root).size() : 0;
		locations.push_back(found);
		return locations;
	}
	if (root.get_type() == Variant::NIL) {
		return locations;
	}
	if (res->get_class() == "XML") {
		if (root.get_type() == Variant::DICTIONARY) {
			_find_xml(root, PackedStringArray(), String(Dictionary(root).get(XML::KEY_NAME, String())), locations);
		}
		return locations;
	}
	if (res->get_class() == "INI") {
		// One table per section prefix (`[Heroes.knight]`, `[items/0]`), one row per section; a section of plain values
		// is a table of one row (#728). The sections are the top-level entries of the tree.
		HashMap<String, int> group_of; // The table (prefix) of the sections `<prefix>.<row>`: its place in `locations`.
		for (const KeyValue<Variant, Variant> &kv : Dictionary(root)) {
			const String section_name = kv.key;
			String prefix;
			String row_name;
			if (_ini_split_section(section_name, prefix, row_name) && !Dictionary(root).has(prefix) && kv.value.get_type() == Variant::DICTIONARY) {
				if (const int *at = group_of.getptr(prefix)) {
					locations.write[*at].row_count++;
				} else {
					Location group;
					group.key = prefix;
					group.name = prefix;
					group.row_count = 1;
					group_of[prefix] = locations.size();
					locations.push_back(group);
				}
				continue;
			}
			const PackedStringArray section_path = _child_path(PackedStringArray(), String(kv.key));
			if (_table_is_container(kv.value) && _is_table(kv.value, true)) {
				_find_in(kv.value, section_path, true, locations);
			} else if (kv.value.get_type() == Variant::DICTIONARY && !Dictionary(kv.value).is_empty() && DataTableRecords::is_single_record(kv.value)) { // The unnamed section of keys at the top is none.
				Location section;
				section.key = String(kv.key);
				section.name = section.key;
				section.row_count = 1;
				locations.push_back(section);
			}
		}
		return locations;
	}
	// A dictionary of records is a table too.
	_find_in(root, PackedStringArray(), true, locations);
	// A file that is one record with plain values is a table of one row (#823 decision of 2026-12-15).
	if (locations.is_empty() && DataTableRecords::is_single_record(root)) {
		Location location;
		location.row_count = 1;
		locations.push_back(location); // The root.
	}
	return locations;
}

Ref<FileDataTable> FileDataTable::create(const Ref<Resource> &p_resource, const Location &p_location, const Ref<DataLayout> &p_layout) {
	if (_format_of(p_resource).is_null()) {
		return Ref<FileDataTable>();
	}
	Ref<FileDataTable> created;
	created.instantiate();
	created->resource = p_resource;
	created->location = p_location;
	created->layout = p_layout;
	p_resource->connect_changed(callable_mp(created.ptr(), &FileDataTable::_file_changed));
	created->reload();
	return created;
}

FileDataTable::FileDataTable() {
	table.instantiate();
	table->connect_changed(callable_mp(this, &FileDataTable::_table_changed));
	table->connect(SNAME("rows_inserted"), callable_mp(this, &FileDataTable::_rows_inserted));
	table->connect(SNAME("rows_removed"), callable_mp(this, &FileDataTable::_rows_removed));
}

void FileDataTable::use_table(const Ref<DataTable> &p_table) {
	ERR_FAIL_COND(p_table.is_null());
	table->disconnect_changed(callable_mp(this, &FileDataTable::_table_changed));
	table->disconnect(SNAME("rows_inserted"), callable_mp(this, &FileDataTable::_rows_inserted));
	table->disconnect(SNAME("rows_removed"), callable_mp(this, &FileDataTable::_rows_removed));
	table = p_table;
	origin.clear(); // A page of a view has no rows of a file: nothing follows its rows.
}

void FileDataTable::_table_changed() {
	dirty = dirty || !loading;
}

void FileDataTable::_rows_inserted(int p_row, int p_count) {
	for (int i = 0; i < p_count && !loading; i++) {
		origin.insert(p_row, -1);
	}
}

void FileDataTable::_rows_removed(int p_row, int p_count) {
	for (int i = 0; i < p_count && !loading; i++) {
		origin.remove_at(p_row);
	}
}

Variant FileDataTable::_tree_of(const String &p_text) const {
	Variant read = format.is_valid() ? format->get_tree_from_text(p_text, Ref<Resource>()) : Variant();
	if (!ini_group.is_empty() && read.get_type() == Variant::DICTIONARY) {
		// The sections `[Heroes.knight]`, `[Heroes.archer]` are the rows `knight`, `archer` of the table `Heroes` (#728).
		Dictionary root = Dictionary(read).duplicate();
		Dictionary rows;
		ini_names.clear();
		for (const KeyValue<Variant, Variant> &kv : Dictionary(read)) {
			String table_name;
			String row_name;
			if (_ini_split_section(kv.key, table_name, row_name) && table_name == ini_group && !Dictionary(read).has(table_name)) {
				rows[row_name] = kv.value;
				ini_names[row_name] = String(kv.key);
			}
		}
		root[ini_group] = rows;
		read = root;
	}
	return read;
}

// A nested container is no value of the row: it is a table of its own, opened from the tree.
PackedStringArray FileDataTable::get_cell_path(int p_row, int p_column) const {
	if (xml || format.is_null() || !table->has_cell(p_row, p_column) || !DataTableRecords::is_tree_node(table->get_cell(p_row, p_column))) {
		return PackedStringArray();
	}
	PackedStringArray cell_path = path;
	cell_path.push_back(keyed ? DataTableColumn::value_to_text(table->get_cell(p_row, 0)) : itos(p_row));
	if (p_row >= (int)plain.size() || !plain[p_row]) {
		cell_path.push_back(String(table->get_column_name(p_column))); // A plain element is the container itself.
	}
	Variant node;
	if (!_walk(tree, cell_path, node) || !_table_is_container(node)) {
		return PackedStringArray();
	}
	return cell_path;
}

bool FileDataTable::is_cell_read_only(int p_row, int p_column) const {
	return is_column_read_only(p_column) || (table->has_cell(p_row, p_column) && DataTableRecords::is_tree_node(table->get_cell(p_row, p_column)));
}

void FileDataTable::reload() {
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

Ref<FileDataTable> FileDataTable::create_binary(const Ref<Resource> &p_file, const Array &p_records) {
	if (!_is_binary(p_file)) {
		return Ref<FileDataTable>();
	}
	Ref<FileDataTable> created;
	created.instantiate();
	created->resource = p_file;
	created->binary_records = p_records.duplicate(true);
	created->location.name = p_file->get_path().get_file().get_basename();
	created->location.row_count = p_records.size();
	p_file->connect_changed(callable_mp(created.ptr(), &FileDataTable::_file_changed));
	created->reload();
	return created;
}

// The reason `p_records` do not fit the layout of the file, empty when they do: the rows that differ from the last records are
// written by the format to a scratch file (its rules: range, text bytes, kind) and the file is deleted again.
String FileDataTable::_check_binary_records(const Array &p_records) const {
	const Ref<EditorDataFormat> binary_format = EditorDataFormats::get_singleton() ? EditorDataFormats::get_singleton()->get_format("Binary") : Ref<EditorDataFormat>();
	const Ref<Resource> binary_layout = resource->call(SNAME("get_layout"));
	if (binary_format.is_null() || binary_layout.is_null()) {
		return TTR("The file has no BinaryLayout.");
	}
	Array changed;
	for (int i = 0; i < p_records.size(); i++) {
		if (i >= binary_records.size() || binary_records[i] != p_records[i]) {
			changed.push_back(p_records[i]);
		}
	}
	if (changed.is_empty()) {
		return String();
	}
	const String scratch = OS::get_singleton()->get_cache_path().path_join("tables_dock_binary_check.bin");
	const Ref<DataResult> result = binary_format->write_file(scratch, changed, Ref<Resource>(), binary_layout);
	DirAccess::remove_absolute(scratch);
	if (result.is_valid() && result->is_ok()) {
		return String();
	}
	return result.is_valid() ? result->get_error_message() : String("The records cannot be written.");
}

void FileDataTable::flush() {
	if (!dirty || loading) {
		return;
	}
	dirty = false;
	writing = true;
	_commit();
	writing = false;
	origin.resize(table->get_row_count());
	for (uint32_t i = 0; i < origin.size(); i++) {
		origin[i] = i;
	}
	if (reload_after_commit) {
		reload_after_commit = false;
		reload();
	}
}

void FileDataTable::_file_changed() {
	if (!writing && !loading) {
		reload();
	}
}

void FileDataTable::set_layout(const Ref<DataLayout> &p_layout) {
	layout = p_layout;
	reload();
}

Ref<DataLayoutColumn> FileDataTable::_layout_column(const StringName &p_name) const {
	return layout.is_valid() ? layout->get_column(String(p_name)) : Ref<DataLayoutColumn>();
}

Ref<DataTableColumn> FileDataTable::_make_field(const StringName &p_name, Variant::Type p_type) const {
	Ref<DataTableColumn> field;
	field.instantiate();
	field->set_column_name(p_name);
	field->set_value_type(p_type);
	const Ref<DataLayoutColumn> column = _layout_column(p_name);
	if (column.is_valid()) {
		switch (column->get_effective_kind()) {
			case DataLayoutColumn::KIND_ENUM:
				field->set_hint(PROPERTY_HINT_ENUM);
				field->set_hint_string(String(",").join(column->get_enum_names()));
				break;
			case DataLayoutColumn::KIND_FLAGS:
				field->set_hint(PROPERTY_HINT_FLAGS);
				field->set_hint_string(String(",").join(column->get_enum_names()));
				break;
			case DataLayoutColumn::KIND_RESOURCE_PATH:
				field->set_hint(PROPERTY_HINT_FILE);
				break;
			default:
				break;
		}
	}
	return field;
}

void FileDataTable::_fill(const LocalVector<StringName> &p_names, const LocalVector<Variant::Type> &p_types, const Array &p_rows) {
	TypedArray<DataTableColumn> fields;
	for (uint32_t column = 0; column < p_names.size(); column++) {
		Variant::Type type = p_types[column];
		const Ref<DataLayoutColumn> typed = _layout_column(p_names[column]);
		if (typed.is_valid() && typed->get_value_type() != type) {
			// The layout type, when every cell converts (an empty text of a text file is no cell).
			const String key = p_names[column];
			bool converts = true;
			for (int row = 0; row < p_rows.size() && converts; row++) {
				const Dictionary record = p_rows[row];
				const Variant *value = record.getptr(key);
				Variant converted;
				converts = !value || (text_cells && value->get_type() == Variant::STRING && String(*value).is_empty()) || DataTableColumn::coerce(typed->get_value_type(), *value, converted);
			}
			if (converts) {
				type = typed->get_value_type();
			}
		}
		if (text_cells && type != Variant::STRING && type != Variant::STRING_NAME && type != Variant::NIL) {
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

// New rows without a Key get one, so a row can be added before its Key is typed.
void FileDataTable::_name_new_keys() {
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

String FileDataTable::_get_text() const {
	return EditorDataDocument::get_text_of(resource.ptr());
}

String FileDataTable::get_kept_text() const {
	if (const TextDataFile *file = Object::cast_to<TextDataFile>(resource.ptr())) {
		return file->get_parsed_text();
	}
	return String();
}

bool FileDataTable::_set_text(const String &p_text) {
	Error err = ERR_UNAVAILABLE;
	writing = true;
	if (TextDataFile *file = Object::cast_to<TextDataFile>(resource.ptr())) {
		err = file->parse(p_text, true); // Emits `changed`.
	}
	writing = false;
	reload();
	return err == OK;
}

FileDataTable::CellState FileDataTable::get_cell_state(int p_row, int p_column) const {
	const int64_t key = _file_data_table_cell_key(p_row, p_column);
	if (!issue_messages.has(key)) {
		return CELL_STATE_NONE;
	}
	return missing_cells.has(key) ? CELL_STATE_MISSING : CELL_STATE_INVALID;
}

String FileDataTable::get_cell_message(int p_row, int p_column) const {
	const String *message = issue_messages.getptr(_file_data_table_cell_key(p_row, p_column));
	return message ? *message : String();
}

void FileDataTable::set_issues(const Ref<DataTableValidation> &p_issues, bool p_empty_as_missing) {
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
		const int64_t key = _file_data_table_cell_key(row, column);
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
