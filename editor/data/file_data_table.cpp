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
#include "core/io/resource_error_capture.h"
#include "core/io/text_file.h"
#include "core/io/text_values.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/string/char_utils.h"
#include "core/string/localization_catalog.h"
#include "core/string/translation_server.h"
#include "core/variant/variant_parser.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_table_changes.h"

#include "modules/modules_enabled.gen.h" // For parquet.

#ifdef MODULE_PARQUET_ENABLED
#include "modules/parquet/parquet_reader.h"
#include "modules/parquet/parquet_writer.h"
#endif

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
		const Variant::Type type = DataTable::is_data_type(p_value.get_type()) ? p_value.get_type() : Variant::NIL;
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

static Ref<EditorDataFormat> _format_of(const Ref<Resource> &p_resource) {
	return EditorDataDocument::is_data_file(p_resource) ? EditorDataDocument::get_format_of(p_resource) : Ref<EditorDataFormat>();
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
	for (const Variant &child : Array(Dictionary(p_element).get(TextValues::XML_KEY_CHILDREN, Array()))) {
		if (child.get_type() == Variant::DICTIONARY) {
			elements.push_back(child);
		}
	}
	return elements;
}

// True for an element without attributes whose children are text only; `r_text` is that text.
static bool _xml_text_only(const Variant &p_element, String &r_text) {
	const Dictionary element = p_element;
	if (!Dictionary(element.get(TextValues::XML_KEY_ATTRIBUTES, Dictionary())).is_empty()) {
		return false;
	}
	r_text = String();
	for (const Variant &grand : Array(element.get(TextValues::XML_KEY_CHILDREN, Array()))) {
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
		const Dictionary attributes = Dictionary(child).get(TextValues::XML_KEY_ATTRIBUTES, Dictionary());
		for (const KeyValue<Variant, Variant> &kv : attributes) {
			record[String(DataTableXml::unescape_name(String(kv.key)))] = String(kv.value);
		}
		// A child element with only text is a field of the row (`<hp>100</hp>`): its tag is the column (#729).
		for (const Variant &grand : _xml_elements(child)) {
			String text;
			const String field = DataTableXml::unescape_name(String(Dictionary(grand).get(TextValues::XML_KEY_NAME, String())));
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
			if (!DataTable::convert_cell(type, text, value) || DataTable::value_to_text(value) != String(text)) {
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

// Whether the key of a row, a text in the table, is the one of the file, which can be a number or a choice.
static bool _is_key(const Variant &p_file_key, const Variant &p_key) {
	return String(p_file_key) == String(p_key) || DataTable::value_to_text(p_file_key) == DataTable::value_to_text(p_key);
}

// The first row of an emptied RON table is `Enemy()`, which alone reads as a choice. The table knows that its rows are groups: as
// long as none of them has a field they get the name of the group as a row with fields has it. `r_node` is shared, so it is
// copied where it changes.
static void _name_empty_rows(Variant &r_node, const PackedStringArray &p_path, int p_depth = 0) {
	const bool is_map = r_node.get_type() == Variant::DICTIONARY;
	if (!is_map && r_node.get_type() != Variant::ARRAY) {
		return;
	}
	const Variant copy = r_node.duplicate(); // One level.
	const Array keys = is_map ? Dictionary(copy).keys() : Array();
	const int count = is_map ? keys.size() : Array(copy).size();
	Dictionary map = is_map ? Dictionary(copy) : Dictionary();
	Array list = is_map ? Array() : Array(copy);
	const auto get_child = [&](int p_index) {
		return is_map ? map[keys[p_index]] : list[p_index];
	};
	const auto set_child = [&](int p_index, const Variant &p_value) {
		if (is_map) {
			map[keys[p_index]] = p_value;
		} else {
			list[p_index] = p_value;
		}
	};
	if (p_depth < p_path.size()) {
		for (int i = 0; i < count; i++) {
			if ((is_map ? String(keys[i]) : itos(i)) == p_path[p_depth]) {
				Variant child = get_child(i);
				_name_empty_rows(child, p_path, p_depth + 1);
				set_child(i, child);
				r_node = copy;
				return;
			}
		}
		return;
	}
	for (int i = 0; i < count; i++) {
		const Variant row = get_child(i);
		const Dictionary choice = row.get_type() == Variant::DICTIONARY ? Dictionary(row) : Dictionary();
		const bool is_named = choice.has("$tuple") && Array(choice.get("values", Array())).is_empty();
		if (!is_named && !(choice.has("$unit") && String(choice["$unit"]).is_empty())) {
			return;
		}
		Dictionary group;
		group[FileDataTable::GROUP_COLUMN] = is_named ? choice["$tuple"] : Variant(String());
		set_child(i, group);
	}
	r_node = copy;
}

static int _container_size(const Variant &p_value) {
	return p_value.get_type() == Variant::DICTIONARY ? Dictionary(p_value).size() : (p_value.get_type() == Variant::ARRAY ? Array(p_value).size() : 0);
}

// A list or a dictionary whose entries are all dictionaries, one of them with fields (`allow_map`: a dictionary of records
// counts). A value that the format shows as one cell is no record.
static bool _is_table(const Variant &p_node, bool p_allow_map, const Ref<EditorDataFormat> &p_format) {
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
		if (entry.get_type() != Variant::DICTIONARY || !p_format->get_cell_text(entry).is_empty()) {
			return false;
		}
		has_field = has_field || !Dictionary(entry).is_empty();
	}
	return has_field;
}

static void _find_in(const Variant &p_node, const PackedStringArray &p_path, bool p_allow_map, const Ref<EditorDataFormat> &p_format, Vector<FileDataTable::Location> &r_locations) {
	if (!_table_is_container(p_node)) {
		return;
	}
	const bool found_here = _is_table(p_node, p_allow_map, p_format);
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
		const bool is_tuple = p_format->get_format_name() == "RON" && Dictionary(p_node).has("$tuple");
		for (const KeyValue<Variant, Variant> &kv : Dictionary(p_node)) {
			if (is_tuple && kv.value.get_type() == Variant::ARRAY) {
				// The values of one choice are no list of the file, but one of them can be a list.
				const Array values = kv.value;
				for (int i = 0; i < values.size(); i++) {
					_find_in(values[i], _child_path(_child_path(p_path, String(kv.key)), itos(i)), p_allow_map, p_format, r_locations);
				}
				continue;
			}
			if (kv.value.get_type() == Variant::ARRAY || (kv.value.get_type() == Variant::DICTIONARY && !rows)) {
				_find_in(kv.value, _child_path(p_path, String(kv.key)), p_allow_map, p_format, r_locations);
			}
		}
	} else {
		const Array list = p_node;
		for (int i = 0; i < list.size(); i++) {
			if (list[i].get_type() == Variant::ARRAY || list[i].get_type() == Variant::DICTIONARY) {
				_find_in(list[i], _child_path(p_path, itos(i)), p_allow_map, p_format, r_locations);
			}
		}
	}
}

// True when the children of the element are all elements of one tag with attributes or text-only fields, and no text.
static bool _xml_is_list(const Variant &p_element) {
	const Array children = Dictionary(p_element).get(TextValues::XML_KEY_CHILDREN, Array());
	const Array elements = _xml_elements(p_element);
	bool list = !elements.is_empty();
	bool attributes = false;
	String tag;
	for (const Variant &child : children) {
		list = list && (child.get_type() == Variant::DICTIONARY || String(child).strip_edges().is_empty()); // Text between the elements.
	}
	for (int i = 0; i < elements.size() && list; i++) {
		const Dictionary child = elements[i];
		const String name = child.get(TextValues::XML_KEY_NAME, String());
		list = (i == 0 || name == tag);
		tag = name;
		attributes = attributes || !Dictionary(child.get(TextValues::XML_KEY_ATTRIBUTES, Dictionary())).is_empty();
		for (const Variant &grand : Array(child.get(TextValues::XML_KEY_CHILDREN, Array()))) {
			// An element with text is no record of attributes: the Tree dock shows it (#810 T10).
			list = list && (grand.get_type() != Variant::STRING || String(grand).strip_edges().is_empty());
			String text;
			attributes = attributes || (grand.get_type() == Variant::DICTIONARY && _xml_text_only(grand, text)); // A field `<hp>100</hp>`.
		}
	}
	return list && attributes;
}

static void _find_xml(const Variant &p_element, const PackedStringArray &p_path, const String &p_name, Vector<FileDataTable::Location> &r_locations) {
	const Array children = Dictionary(p_element).get(TextValues::XML_KEY_CHILDREN, Array());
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
			const String name = Dictionary(children[i]).get(TextValues::XML_KEY_NAME, String());
			_find_xml(children[i], _child_path(_child_path(p_path, TextValues::XML_KEY_CHILDREN), itos(i)), p_name + "/" + name, r_locations);
		}
	}
}

// The separator of a CSV text: the one of the options (a tab for `.tsv`), else the one of `,` `;` and a tab that the first line
// has most outside quotes.
static char32_t _csv_separator(const String &p_text, const Ref<Resource> &p_options) {
	const String set_separator = p_options.is_valid() ? String(p_options->get(SNAME("separator"))) : String();
	if (!set_separator.is_empty()) {
		return set_separator[0];
	}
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
static PackedStringArray _csv_header(const String &p_text, const Ref<Resource> &p_options, char32_t *r_separator) {
	const char32_t separator = _csv_separator(p_text, p_options);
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

bool FileDataTable::is_resource_table() const {
	return EditorDataDocument::is_table_resource(resource.ptr());
}

// A row the resource does not hold: one without any cell, in a catalog one without a key. It waits in the table for its values.
bool FileDataTable::_is_waiting_row(const Ref<DataTable> &p_table, int p_row) const {
	if (Object::cast_to<LocalizationCatalog>(resource.ptr())) {
		const int key_column = p_table->find_column(SNAME("key"));
		return key_column < 0 || !p_table->has_cell(p_row, key_column) || String(p_table->get_cell(p_row, key_column)).is_empty();
	}
	for (int column = 0; column < p_table->get_column_count(); column++) {
		if (p_table->has_cell(p_row, column)) {
			return false;
		}
	}
	return true;
}

// What tells a row from the others: of a catalog the key, the context and the plural form, else the key column, else all cells.
Variant FileDataTable::_get_row_identity(const Ref<DataTable> &p_table, int p_row) const {
	PackedStringArray names;
	if (Object::cast_to<LocalizationCatalog>(resource.ptr())) {
		names = { "key", "context", "plural", "type" };
	} else if (!p_table->get_key_column().is_empty()) {
		names.push_back(p_table->get_key_column());
	} else {
		return p_table->get_row(p_row);
	}
	Array identity;
	for (const String &name : names) {
		const int column = p_table->find_column(name);
		identity.push_back(column != -1 && p_table->has_cell(p_row, column) ? p_table->get_cell(p_row, column) : Variant());
	}
	return identity;
}

uint32_t FileDataTable::get_shape_hash() const {
	if (!is_resource_table()) {
		return 0;
	}
	Array shape;
	for (int column = 0; column < table->get_column_count(); column++) {
		shape.push_back(String(table->get_column_name(column)));
	}
	for (int row = 0; row < table->get_row_count(); row++) {
		shape.push_back(_get_row_identity(table, row));
	}
	return shape.hash();
}

void FileDataTable::_load_resource() {
	TypedArray<Dictionary> rows;
	Ref<DataLayout> columns;
	const int row_count = table->get_row_count();
	if (refused) {
		// The table as it was before the edit. Rows the edit added come back empty, so the operations of the history still fit.
		rows = taken_rows.duplicate();
		columns = taken_layout;
		while (rows.size() < row_count) {
			rows.push_back(Dictionary());
		}
		refused = false;
	} else {
		const Ref<DataTable> source = resource->call(SNAME("to_data_table"));
		ERR_FAIL_COND(source.is_null());
		rows = source->get_rows();
		columns = source->get_layout();
		int waiting = 0;
		Array source_ids;
		for (int row = 0; row < source->get_row_count(); row++) {
			waiting += _is_waiting_row(source, row) ? 1 : 0;
			source_ids.push_back(_get_row_identity(source, row));
		}
		Array table_ids;
		LocalVector<int> own_rows; // The waiting rows the resource does not know.
		for (int row = 0; row < row_count; row++) {
			if (_is_waiting_row(table, row) && --waiting < 0) {
				own_rows.push_back(row);
			} else {
				table_ids.push_back(_get_row_identity(table, row));
			}
		}
		// Between the same rows they keep their place, else they go to the end.
		const bool same_rows = source_ids == table_ids;
		for (const int row : own_rows) {
			rows.insert(same_rows ? row : rows.size(), table->get_row(row));
		}
	}
	table->clear_rows();
	Ref<DataLayout> own_columns; // A table without columns may have no layout.
	if (columns.is_valid()) {
		own_columns = columns->duplicate(true);
	} else {
		own_columns.instantiate();
	}
	table->set_layout(own_columns);
	table->set_rows(rows);
	taken_rows = table->get_rows();
	taken_layout = columns;
}

void FileDataTable::_commit_resource() {
	const LocalizationCatalog *catalog = Object::cast_to<LocalizationCatalog>(resource.ptr());
	TextLocalizationCatalog *texts = Object::cast_to<TextLocalizationCatalog>(resource.ptr());
	for (int i = 0; texts && i < texts->get_locales().size(); i++) {
		const String locale = texts->get_locales()[i];
		plural_rules[locale] = texts->get_plural_rule(locale);
	}
	Error err = OK;
	String message;
	if (catalog) {
		LocalVector<int> row_forms;
		err = catalog->check_data_table(table, row_forms, message); // A taken key is told in the dock, not printed.
	}
	if (err == OK) {
		ResourceErrorCapture capture; // The resource prints why it refuses a table; the dock shows it.
		err = Error(int(resource->call(SNAME("set_from_data_table"), table)));
		message = capture.get_message();
	}
	if (err != OK) {
		last_error = err;
		last_error_message = message;
		refused = true;
		reload_after_commit = true;
		return;
	}
	for (int i = 0; texts && i < texts->get_locales().size(); i++) {
		const String locale = texts->get_locales()[i];
		const String *rule = plural_rules.getptr(locale);
		if (rule && texts->get_plural_rule(locale) != *rule) {
			texts->set_plural_rule(locale, *rule);
		}
	}
	taken_rows = table->get_rows();
	taken_layout = table->get_layout().is_valid() ? Ref<DataLayout>(table->get_layout()->duplicate(true)) : Ref<DataLayout>();
	EditorDataDocument::mark_scene_unsaved(resource);
}

void FileDataTable::_load() {
	if (is_resource_table()) {
		_load_resource();
		return;
	}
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
	format_options = format.is_valid() ? format->create_file_options(EditorDataDocument::get_path_of(resource.ptr())) : Ref<Resource>();
	const String file_class = format.is_valid() ? format->get_format_name() : String();
	xml = file_class == "XML";
	csv = file_class == "CSV";
	ron = file_class == "RON";
	text_cells = csv || file_class == "INI";
	path = _split(String(location.key));
	ini_group = String();
	if (file_class == "INI" && path.size() == 1) {
		const Variant flat = format->get_shared_tree(_get_text(), Ref<Resource>());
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
	if (ron && group_name.get_type() != Variant::NIL) {
		_name_empty_rows(tree, path);
	}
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
	const int64_t group_column = ron && table->find_column(GROUP_COLUMN) == -1 ? sink.names.find(StringName(GROUP_COLUMN)) : -1;
	if (group_column != -1) {
		// Groups without a name, `(hp: 12)`, show no column for it. A column that is there stays: undo counts the columns.
		bool has_name = false;
		for (const Variant &row : sink.rows) {
			has_name = has_name || !String(Dictionary(row).get(GROUP_COLUMN, String())).is_empty();
		}
		if (!has_name) {
			for (const Variant &row : sink.rows) {
				Dictionary record = row; // Shared with the sink.
				record.erase(GROUP_COLUMN);
			}
			sink.names.remove_at(group_column);
			sink.types.remove_at(group_column);
			sink.typed.remove_at(group_column);
		}
	}
	if (csv) {
		// The header names the columns and their order: a record has no cell for an empty one (#810 A8, #879).
		const PackedStringArray titles = _csv_header(_get_text(), format_options, nullptr);
		csv_header = true; // CSVOptions.header can be off: the names come from the options.
		for (const StringName &name : sink.names) {
			csv_header = csv_header && titles.has(name);
		}
		if (csv_header) {
			LocalVector<StringName> names;
			LocalVector<Variant::Type> types;
			for (const String &title : titles) {
				const int64_t column = sink.names.find(title);
				names.push_back(title);
				if (column != -1) {
					types.push_back(sink.types[column]);
				} else {
					// No cell gives the type: the column keeps the one it has, so undo finds the shape it left (#873).
					const int shown = table->find_column(title);
					types.push_back(shown == -1 ? Variant::STRING : table->get_column_type(shown));
				}
			}
			sink.names = names;
			sink.types = types;
			sink.typed.resize(names.size());
			for (bool &typed : sink.typed) {
				typed = true;
			}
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
	if (!DataTable::is_data_type(p_value.get_type())) {
		return p_value;
	}
	return DataTable::value_to_text(p_value);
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
	return DataTable::coerce(p_after.get_type(), p_before, converted) && converted == p_after;
}

void FileDataTable::_note_columns() {
	noted_names.clear();
	noted_types.clear();
	for (int column = 0; column < table->get_column_count(); column++) {
		noted_names.push_back(table->get_column_name(column));
		noted_types.push_back(table->get_column_type(column));
	}
}

// A float column holds the `1` of the file as 1.0 (an int column its `1.0` as 1): a number that is still what the column made of
// it was not edited and goes back as the file has it (#3169). A column with a new type is an edit of all its numbers.
void FileDataTable::_keep_spelling(Variant &r_data) const {
	if (text_cells || xml || format->get_format_name() == "JSON") {
		return; // Their cells are texts; JSON has one kind of number.
	}
	struct Column {
		String name;
		String old_name;
		Variant::Type type = Variant::NIL;
	};
	LocalVector<Column> columns;
	for (int i = 0; i < table->get_column_count(); i++) {
		const StringName name = table->get_column_name(i);
		const Variant::Type type = table->get_column_type(i);
		int64_t noted = noted_names.find(name);
		if (noted == -1 && (int)noted_names.size() == table->get_column_count() && table->find_column(noted_names[i]) == -1) {
			noted = i; // A renamed column.
		}
		if ((type == Variant::INT || type == Variant::FLOAT) && noted != -1 && noted_types[noted] == type) {
			columns.push_back({ String(name), String(noted_names[noted]), type });
		}
	}
	const Variant old_records = DataTableRecords::as_records(_container_of(tree, path), single);
	const Array old_rows = old_records.get_type() == Variant::DICTIONARY ? Dictionary(old_records).values() : Array(old_records);
	const Array rows = r_data.get_type() == Variant::DICTIONARY ? Dictionary(r_data).values() : Array(r_data);
	for (int row = 0; row < rows.size() && row < (int)origin.size() && !columns.is_empty(); row++) {
		if (origin[row] < 0 || origin[row] >= old_rows.size()) {
			continue;
		}
		const Dictionary old_record = old_rows[origin[row]];
		Dictionary record = rows[row]; // Shared with r_data.
		for (const Column &column : columns) {
			const Variant *before = old_record.getptr(column.old_name);
			const Variant *after = record.getptr(column.name);
			if (!before || !after || before->get_type() == after->get_type() || (before->get_type() != Variant::INT && before->get_type() != Variant::FLOAT)) {
				continue;
			}
			Variant converted;
			if (DataTable::coerce(column.type, *before, converted) && converted == *after) {
				record[column.name] = *before;
			}
		}
	}
}

// A value that the format shows as one cell goes back as it is: the codec makes a text of bytes.
void FileDataTable::_keep_own_values(Variant &r_data) const {
	const Array rows = r_data.get_type() == Variant::DICTIONARY ? Dictionary(r_data).values() : Array(r_data);
	for (int column = 0; column < table->get_column_count(); column++) {
		if (table->get_column_type(column) != Variant::NIL) {
			continue;
		}
		const String name = table->get_column_name(column);
		for (int row = 0; row < rows.size() && row < table->get_row_count(); row++) {
			Dictionary record = rows[row]; // Shared with r_data.
			const Variant *written = record.getptr(name);
			const Variant value = written && table->has_cell(row, column) ? table->get_cell(row, column) : Variant();
			if (written && written->get_type() != value.get_type() && !_get_own_text(record, value).is_empty()) {
				record[name] = value;
			}
		}
	}
}

// The name of a group is no cell of every row: without the column for it, in a new row, or when the cell was emptied. Each record
// gets it again, in front of its fields; a new row takes the name of the row beside it.
void FileDataTable::_keep_groups(Variant &r_data, const Array &p_old_rows) {
	const Array rows = r_data.get_type() == Variant::DICTIONARY ? Dictionary(r_data).values() : Array(r_data);
	const bool is_shown = table->find_column(GROUP_COLUMN) != -1;
	Variant beside; // Null: no row in front of it is a group.
	for (int i = 0; i < p_old_rows.size() && beside.get_type() == Variant::NIL; i++) {
		beside = Dictionary(p_old_rows[i]).get(GROUP_COLUMN, Variant());
	}
	if (beside.get_type() == Variant::NIL) {
		beside = group_name; // All rows were removed: undo puts one back.
	}
	for (int row = 0; row < rows.size() && row < (int)origin.size(); row++) {
		Dictionary record = rows[row]; // Shared with r_data.
		Variant name = record.get(GROUP_COLUMN, Variant());
		if (name.get_type() == Variant::NIL) {
			if (origin[row] < 0 || origin[row] >= p_old_rows.size()) {
				name = beside;
			} else if (Dictionary(p_old_rows[origin[row]]).has(GROUP_COLUMN)) {
				name = is_shown ? Variant(String()) : Dictionary(p_old_rows[origin[row]])[GROUP_COLUMN];
			}
		}
		if (name.get_type() == Variant::NIL || (record.size() == 1 && record.has(DataTableRecords::VALUE_COLUMN))) {
			continue; // A map or a plain value.
		}
		const Dictionary fields = record.duplicate();
		record.clear();
		record[GROUP_COLUMN] = name;
		record.merge(fields);
		beside = name;
	}
	group_name = beside;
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
	const Dictionary edit = EditorDataFormat::make_edit(p_action, p_path, p_key, csv ? _cell_value(p_value) : p_value, p_index);
	if (collecting) {
		collected.push_back(edit);
		return true;
	}
	return _apply_edit(edit);
}

// The edits collected since `collecting` was set, as one change of the text.
bool FileDataTable::_apply_collected() {
	const Vector<Dictionary> edits = collected;
	collected.clear();
	collecting = false;
	const bool toml = format->get_format_name() == "TOML";
	for (int i = 0; i < edits.size() && toml; i++) {
		if (edits[i]["action"] != Variant(EditorDataFormat::ACTION_SET_VALUE)) {
			return false; // TOML puts only new values into their place: the container is written at once.
		}
	}
	if (edits.size() > 1) {
		String text;
		PackedStringArray warnings;
		if (format->patch_records(pending_text, ini_group.is_empty() ? path : PackedStringArray(), edits, format_options, text, warnings)) {
			pending_text = text;
			if (!warnings.is_empty()) {
				text_notice = warnings[0];
			}
			return true;
		}
		if (toml || format->get_format_name() == "TOON") {
			return false; // TOON: a new column row by row would turn the table into a list and back.
		}
	}
	for (const Dictionary &edit : edits) {
		if (!_apply_edit(edit)) {
			return false;
		}
	}
	return true;
}

bool FileDataTable::_apply_edit(const Dictionary &p_edit) {
	const Ref<DataResult> result = format->edit_text(pending_text, p_edit, format_options);
	if (result.is_null() || !result->is_ok() || result->get_value().get_type() != Variant::STRING) {
		if (ron && result.is_valid()) {
			last_error_message = result->get_error_message();
		}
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
	if (is_resource_table()) {
		_commit_resource();
		return;
	}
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
	keyed = keyed && table->get_column_count() > 0 && table->get_column_name(0) == StringName(DataTableCodecContext::KEY_COLUMN);
	if (keyed) {
		_name_new_keys();
	}
	DataTableCodecContext context;
	context.key_column = keyed ? StringName(DataTableCodecContext::KEY_COLUMN) : StringName();
	Variant data;
	if (format.is_null() || DataTableRecords::write(FileDataRowSource(*table.ptr()), context, data) != OK) {
		// A Key that is missing or taken: the dock reloads the file, the edit is undone.
		last_error = context.error.contains("repeated") ? ERR_ALREADY_EXISTS : ERR_INVALID_DATA;
		reload_after_commit = true;
		return;
	}
	_keep_spelling(data);
	_keep_own_values(data);
	if (ron) {
		const Variant old_records = DataTableRecords::as_records(_container_of(tree, path), single);
		_keep_groups(data, old_records.get_type() == Variant::DICTIONARY ? Dictionary(old_records).values() : Array(old_records));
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
		const String ending = format->get_format_name().to_lower();
		// RON writes nothing again: a comment goes only with the entry it stands in.
		const bool lost_comments = !ron && EditorDataDocument::count_comments(pending_text, ending) < EditorDataDocument::count_comments(_get_text(), ending);
		writing = true;
		err = EditorDataDocument::set_text_of(resource, pending_text); // Emits `changed`.
		writing = false;
		if (err == OK && lost_comments) {
			text_notice = TTR("This edit could not keep the text of the file: comments and formatting will be rewritten on save.");
		}
	}
	if (err != OK) {
		last_error = err;
	}
	tree = _tree_of(_get_text());
	if (ron && group_name.get_type() != Variant::NIL) {
		_name_empty_rows(tree, path);
	}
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
	collecting = true;
	for (const Variant &key : keys) {
		if (current.has(key)) {
			_patch_record(_child_path(path, String(key)), current[key], rows[key]);
		}
	}
	if (!_apply_collected()) {
		return ERR_INVALID_DATA;
	}
	for (const Variant &key : keys) {
		if (!current.has(key) && !_apply(EditorDataFormat::ACTION_ADD_VALUE, path, String(key), rows[key])) {
			return ERR_INVALID_DATA;
		}
	}
	reload_after_commit = true;
	return OK;
}

// A value with no content in the shape of `p_like`: null, for a group of fields one null per field.
static Variant _null_like(const Variant &p_like) {
	if (p_like.get_type() != Variant::DICTIONARY) {
		return Variant();
	}
	Dictionary group;
	for (const KeyValue<Variant, Variant> &kv : Dictionary(p_like)) {
		group[kv.key] = _null_like(kv.value);
	}
	return group;
}

// The first record of a TOON table (records with the same fields); empty when the container is none.
static Dictionary _toon_table_record(const Variant &p_container) {
	if (p_container.get_type() != Variant::ARRAY && p_container.get_type() != Variant::DICTIONARY) {
		return Dictionary();
	}
	const Array records = p_container.get_type() == Variant::DICTIONARY ? Dictionary(p_container).values() : Array(p_container);
	Dictionary first;
	for (const Variant &element : records) {
		if (element.get_type() != Variant::DICTIONARY) {
			return Dictionary();
		}
		const Dictionary record = element;
		if (first.is_empty()) {
			first = record;
		}
		if (record.size() != first.size()) {
			return Dictionary();
		}
		for (const KeyValue<Variant, Variant> &kv : record) {
			if (!first.has(kv.key) || kv.value.get_type() == Variant::ARRAY) {
				return Dictionary();
			}
		}
	}
	return first;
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
		_csv_header(pending_text, format_options, &separator);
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
	// The header of a TOON table wants a value for every field in every row, else the table becomes a list (#3191).
	const Dictionary toon_record = format->get_format_name() == "TOON" ? _toon_table_record(_container_of(tree, path)) : Dictionary();
	for (int row = 0; row < table->get_row_count(); row++) {
		Dictionary record = keyed ? Dictionary(Dictionary(p_data)[keys[row]]) : Dictionary(Array(p_data)[row]);
		if (csv && (row == 0 || record.is_empty())) {
			// The first record gives the columns and their order: it holds its empty cells too. The others need none, an edit
			// for each empty cell of the file would take seconds (#879).
			Dictionary line;
			for (int column = 0; column < table->get_column_count(); column++) {
				const String name = table->get_column_name(column);
				line[name] = record.get(name, String());
			}
			record = line;
		}
		if (!toon_record.is_empty()) {
			Dictionary line;
			for (int column = keyed ? 1 : 0; column < table->get_column_count(); column++) {
				const String name = table->get_column_name(column);
				line[name] = record.has(name) ? record[name] : _null_like(toon_record.get(name, Variant()));
			}
			record = line;
		}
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
	if (ron) {
		if (_patch_rows(container, rows_origin)) {
			return OK;
		}
		// An empty container has nothing to lose. With rows in it the edit is refused: written again, the file would lose the
		// comments and the spelling of its numbers.
		const Variant old_data = _container_of(tree, path);
		if (_container_size(old_data) > 0 || EditorDataDocument::count_comments(pending_text, "ron") > 0) {
			return ERR_INVALID_DATA;
		}
		last_error_message = String();
		return _apply(EditorDataFormat::ACTION_SET_VALUE, path, String(), container) ? OK : ERR_INVALID_DATA;
	}
	if (_append_row(container, rows_origin)) {
		return OK;
	}
	if (_patch_cells(container, rows_origin)) {
		return csv ? _drop_empty_columns() : OK;
	}
	return _apply(EditorDataFormat::ACTION_SET_VALUE, path, String(), container) ? OK : ERR_INVALID_DATA;
}

// A removed column without a cell is in no record, only in the header of the CSV: the records are written without it, with the
// texts they have.
Error FileDataTable::_drop_empty_columns() {
	bool dropped = false;
	for (const String &title : csv_header ? _csv_header(pending_text, format_options, nullptr) : PackedStringArray()) {
		dropped = dropped || table->find_column(title) == -1;
	}
	if (!dropped) {
		return OK;
	}
	Array lines;
	for (const Variant &record : Array(_container_of(_tree_of(pending_text), path))) {
		Dictionary line;
		for (int column = 0; column < table->get_column_count(); column++) {
			const String name = table->get_column_name(column);
			line[name] = Dictionary(record).get(name, String());
		}
		lines.push_back(line);
	}
	return _apply(EditorDataFormat::ACTION_SET_VALUE, path, String(), lines) ? OK : ERR_INVALID_DATA;
}

// The child elements of the XML element: the record of a row is its attributes (as text), the rest of an element that was
// a row before stays.
bool FileDataTable::_write_elements(const Array &p_records, const PackedInt32Array &p_origin) {
	const Variant element = _container_of(tree, path);
	const Array old_children = _xml_elements(element);
	const String tag = old_children.is_empty() ? String("item") : String(Dictionary(old_children[0]).get(TextValues::XML_KEY_NAME, String("item")));
	// The columns that are text-only child elements (`<hp>100</hp>`) in some row; every other column is an attribute.
	HashSet<String> element_columns;
	for (const Variant &old_child : old_children) {
		for (const Variant &grand : _xml_elements(old_child)) {
			String text;
			if (_xml_text_only(grand, text)) {
				element_columns.insert(DataTableXml::unescape_name(String(Dictionary(grand).get(TextValues::XML_KEY_NAME, String()))));
			}
		}
	}
	Array children;
	for (int row = 0; row < p_records.size(); row++) {
		Dictionary attributes;
		Dictionary fields;
		for (const KeyValue<Variant, Variant> &kv : Dictionary(p_records[row])) {
			if (element_columns.has(String(kv.key))) {
				fields[kv.key] = DataTable::value_to_text(kv.value);
			} else {
				attributes[DataTableXml::escape_name(String(kv.key))] = DataTable::value_to_text(kv.value);
			}
		}
		Dictionary child;
		if (p_origin[row] >= 0 && p_origin[row] < old_children.size()) {
			child = Dictionary(old_children[p_origin[row]]).duplicate();
		} else {
			child[TextValues::XML_KEY_NAME] = tag;
			child[TextValues::XML_KEY_CHILDREN] = Array();
		}
		child[TextValues::XML_KEY_ATTRIBUTES] = attributes;
		// The text-only elements follow the cells: changed in place, a cell without a value removes its element, a new
		// one is added at the end.
		Array grandchildren;
		HashSet<String> seen;
		for (const Variant &grand : Array(child.get(TextValues::XML_KEY_CHILDREN, Array()))) {
			String text;
			const String name = grand.get_type() == Variant::DICTIONARY ? String(DataTableXml::unescape_name(String(Dictionary(grand).get(TextValues::XML_KEY_NAME, String())))) : String();
			if (grand.get_type() == Variant::DICTIONARY && _xml_text_only(grand, text) && element_columns.has(name) && !seen.has(name)) {
				seen.insert(name);
				if (fields.has(name)) {
					Dictionary field = Dictionary(grand).duplicate();
					Array field_children;
					field_children.push_back(fields[name]);
					field[TextValues::XML_KEY_CHILDREN] = field_children;
					grandchildren.push_back(field);
				}
			} else {
				grandchildren.push_back(grand);
			}
		}
		for (const KeyValue<Variant, Variant> &kv : fields) {
			if (!seen.has(String(kv.key))) {
				Dictionary field;
				field[TextValues::XML_KEY_NAME] = DataTableXml::escape_name(String(kv.key));
				field[TextValues::XML_KEY_ATTRIBUTES] = Dictionary();
				Array field_children;
				field_children.push_back(kv.value);
				field[TextValues::XML_KEY_CHILDREN] = field_children;
				grandchildren.push_back(field);
			}
		}
		child[TextValues::XML_KEY_CHILDREN] = grandchildren;
		children.push_back(child);
	}
	return _apply(EditorDataFormat::ACTION_SET_VALUE, _child_path(path, TextValues::XML_KEY_CHILDREN), String(), children);
}

// RON: rows are removed, moved, added and changed each at its place in the text, so all others keep their spelling and comments.
// All of them are one pass over the text, whatever the size of the file. False: `last_error_message` can say why.
bool FileDataTable::_patch_rows(const Variant &p_data, const PackedInt32Array &p_origin) {
	const Variant old_data = _container_of(tree, path);
	if (old_data.get_type() != p_data.get_type() || !_table_is_container(old_data)) {
		return false;
	}
	const bool is_map = p_data.get_type() == Variant::DICTIONARY;
	const Array old_keys = is_map ? Dictionary(old_data).keys() : Array();
	const Array old_rows = is_map ? Dictionary(old_data).values() : Array(old_data);
	const Array keys = is_map ? Dictionary(p_data).keys() : Array();
	const Array rows = is_map ? Dictionary(p_data).values() : Array(p_data);
	// A moved row arrives as new cells in all rows between, or as a row taken out and put in again: it is found by its key or its
	// values, so its comments move with it.
	LocalVector<int> from; // The old row of each row, -1 for a new one.
	LocalVector<int> open_rows;
	LocalVector<bool> is_open; // By old row: no row has taken it yet.
	is_open.resize(old_rows.size());
	for (bool &open : is_open) {
		open = true;
	}
	const auto is_row = [&](int p_old_row, int p_row) {
		return is_map ? _is_key(old_keys[p_old_row], keys[p_row]) : old_rows[p_old_row] == rows[p_row];
	};
	for (int row = 0; row < rows.size(); row++) {
		from.push_back(p_origin[row] < old_rows.size() ? p_origin[row] : -1);
		if (from[row] >= 0 && is_row(from[row], row)) {
			is_open[from[row]] = false;
		} else {
			open_rows.push_back(row);
		}
	}
	struct SameRows {
		LocalVector<int> rows;
		uint32_t next = 0;
	};
	HashMap<uint32_t, SameRows> by_hash; // The old rows that no row has taken.
	for (int i = 0; i < old_rows.size() && !open_rows.is_empty(); i++) {
		if (is_open[i]) {
			by_hash[is_map ? DataTable::value_to_text(old_keys[i]).hash() : EditorDataFormat::hash_value(old_rows[i])].rows.push_back(i);
		}
	}
	for (int &row : open_rows) {
		SameRows *same = by_hash.getptr(is_map ? DataTable::value_to_text(keys[row]).hash() : EditorDataFormat::hash_value(rows[row]));
		if (same && same->next < same->rows.size() && is_row(same->rows[same->next], row)) {
			from[row] = same->rows[same->next++];
			is_open[from[row]] = false;
			row = -1;
		}
	}
	for (const int row : open_rows) {
		if (row >= 0 && from[row] >= 0) { // Changed, or its old row is another one now.
			from[row] = is_open[from[row]] ? from[row] : -1;
			if (from[row] >= 0) {
				is_open[from[row]] = false;
			}
		}
	}

	LocalVector<EditorDataFormat::RowPatch> patches;
	bool has_new = false;
	for (int row = 0; row < rows.size(); row++) {
		EditorDataFormat::RowPatch patch;
		patch.from = from[row];
		patch.key = is_map ? DataTable::value_to_text(keys[row]) : String();
		if (from[row] < 0) {
			patch.value = rows[row];
			has_new = true;
		} else {
			patch.renames = is_map && !_is_key(old_keys[from[row]], keys[row]);
			const Variant &before = old_rows[from[row]];
			collecting = true; // The edits of the row, their path counts from it.
			if (before.get_type() == Variant::DICTIONARY && rows[row].get_type() == Variant::DICTIONARY) {
				_patch_record(PackedStringArray(), before, rows[row]);
			} else if (before != rows[row]) {
				_apply(EditorDataFormat::ACTION_SET_VALUE, PackedStringArray(), String(), rows[row]);
			}
			collecting = false;
			patch.edits = collected;
			collected.clear();
		}
		patches.push_back(patch);
	}
	String text;
	if (!format->patch_rows(pending_text, path, patches, format_options, text, last_error_message)) {
		return false;
	}
	pending_text = text;
	reload_after_commit = reload_after_commit || has_new; // The name the new row took.
	return true;
}

// JSON, YAML, TOML and TOON patch their text per value: when the rows are the rows of the file (same count, same keys, same order),
// only the cells that differ are written, so the spelling of the other cells (1.50, escapes), comments and blank lines stay
// (#581). False: not applicable.
bool FileDataTable::_patch_cells(const Variant &p_data, const PackedInt32Array &p_origin) {
	const String class_name = format.is_valid() ? format->get_format_name() : String();
	if (class_name != "JSON" && class_name != "YAML" && class_name != "TOML" && class_name != "TOON" && !text_cells) {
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
	collecting = true;
	for (int row = 0; row < count; row++) {
		PackedStringArray row_path = path;
		row_path.push_back(is_map ? String(new_keys[row]) : itos(row));
		const Variant before = is_map ? Dictionary(old_data)[old_keys[row]] : Array(old_data)[row];
		const Variant after = is_map ? Dictionary(p_data)[new_keys[row]] : Array(p_data)[row];
		if (before.get_type() == Variant::DICTIONARY && after.get_type() == Variant::DICTIONARY) {
			_patch_record(row_path, before, after);
		} else if (!_same_cell(before, after, text_cells)) {
			_apply(EditorDataFormat::ACTION_SET_VALUE, row_path, String(), after);
		}
	}
	if (!_apply_collected()) {
		pending_text = text_before;
		return false; // The whole container is written instead.
	}
	return true;
}

// One new row behind the unchanged records of a JSON list is put behind the last one. Writing the whole list for each new row took
// about half of its time in a file of 10,000 rows, and lost the spelling of the others (#895). False: not applicable.
bool FileDataTable::_append_row(const Variant &p_data, const PackedInt32Array &p_origin) {
	const Variant old_data = _container_of(tree, path);
	if (format->get_format_name() != "JSON" || p_data.get_type() != Variant::ARRAY || old_data.get_type() != Variant::ARRAY) {
		return false;
	}
	const Array before = old_data;
	const Array after = p_data;
	if (before.is_empty() || after.size() != before.size() + 1 || p_origin.size() != after.size()) {
		return false;
	}
	const auto same = [](const Variant &p_old, const Variant &p_new) {
		// JSON has one kind of number: the 1.0 of the tree is the 1 of an int column.
		return p_old.is_num() && p_new.is_num() ? double(p_old) == double(p_new) : p_old == p_new;
	};
	for (int row = 0; row < after.size(); row++) {
		if (p_origin[row] != (row < before.size() ? row : -1)) {
			return false;
		}
		if (row == before.size()) {
			break;
		}
		if (before[row].get_type() != Variant::DICTIONARY || after[row].get_type() != Variant::DICTIONARY) {
			return false; // A list of plain values is written as a whole, in the spelling of JSON.stringify().
		}
		const Dictionary old_record = before[row];
		const Dictionary record = after[row];
		if (old_record.size() != record.size()) {
			return false;
		}
		for (const KeyValue<Variant, Variant> &kv : old_record) {
			const Variant *value = record.getptr(kv.key);
			if (!value || !same(kv.value, *value)) {
				return false;
			}
		}
	}
	const String text_before = pending_text;
	if (!_apply(EditorDataFormat::ACTION_ADD_VALUE, path, String(), after[before.size()])) {
		pending_text = text_before;
		return false; // The whole list is written instead.
	}
	return true;
}

// The values of the record at p_path that differ, are new or are gone, each as an edit (JSON, YAML).
bool FileDataTable::_patch_record(const PackedStringArray &p_path, const Dictionary &p_before_record, const Dictionary &p_after) {
	// A renamed column: the key is renamed where it is, so it keeps its place in the record (#810 A3).
	const Array before_keys = p_before_record.keys();
	const Array after_keys = p_after.keys();
	Dictionary p_before = before_keys == after_keys ? p_before_record : p_before_record.duplicate(); // The tree itself is shared.
	Array now = before_keys.duplicate(); // The keys of the record after the edits.
	for (int i = 0; i < before_keys.size() && before_keys.size() == after_keys.size(); i++) {
		if (before_keys[i] != after_keys[i] && !p_after.has(before_keys[i]) && !p_before_record.has(after_keys[i])) {
			if (!_apply(EditorDataFormat::ACTION_RENAME, _child_path(p_path, String(before_keys[i])), String(after_keys[i]), Variant())) {
				return false;
			}
			p_before[after_keys[i]] = p_before_record[before_keys[i]];
			p_before.erase(before_keys[i]);
			now[i] = after_keys[i];
		}
	}
	for (const KeyValue<Variant, Variant> &kv : p_after) {
		bool done = true;
		if (!p_before.has(kv.key)) {
			done = _apply(EditorDataFormat::ACTION_ADD_VALUE, p_path, String(kv.key), kv.value);
			now.push_back(kv.key);
		} else if (!_same_cell(p_before[kv.key], kv.value, text_cells)) {
			done = _apply(EditorDataFormat::ACTION_SET_VALUE, _child_path(p_path, String(kv.key)), String(), kv.value);
		}
		if (!done) {
			return false;
		}
	}
	for (const Variant &key : p_before.keys()) {
		if (!p_after.has(key)) {
			if (!_apply(EditorDataFormat::ACTION_REMOVE, _child_path(p_path, String(key)), String(), Variant())) {
				return false;
			}
			now.erase(key);
		}
	}
	// A moved column: the keys take the order of the columns (#810 A3). A key that is at its place already is not moved.
	for (int i = 0; i < after_keys.size() && now != after_keys; i++) {
		if (now[i] != after_keys[i]) {
			if (!_apply(EditorDataFormat::ACTION_MOVE, _child_path(p_path, String(after_keys[i])), String(), Variant(), i)) {
				return false;
			}
			now.erase(after_keys[i]);
			now.insert(i, after_keys[i]);
		}
	}
	return true;
}

// A single node shown as one row: its record is the container. JSON, YAML, TOML, TOON and RON patch the values that differ,
// the other formats take the record as one value (XML attributes).
Error FileDataTable::_commit_single(const Variant &p_data) {
	const Array rows = p_data;
	const Variant old_data = _container_of(tree, path);
	if (rows.size() != 1 || old_data.get_type() != Variant::DICTIONARY) {
		reload_after_commit = true;
		return ERR_INVALID_PARAMETER; // A single node is one row: no row is added or removed.
	}
	const Dictionary record = rows[0];
	const String class_name = format.is_valid() ? format->get_format_name() : String();
	bool done = false;
	if (class_name == "JSON" || class_name == "YAML" || class_name == "TOML" || class_name == "TOON" || ron || text_cells) {
		const String text_before = pending_text;
		collecting = class_name == "TOML";
		done = _patch_record(path, old_data, record);
		if (collecting) {
			done = _apply_collected();
		}
		if (!done) {
			pending_text = text_before;
		}
	}
	if (!done && !ron) { // RON refuses the edit, as in _commit_rows().
		done = _apply(EditorDataFormat::ACTION_SET_VALUE, path, String(), record);
	}
	reload_after_commit = reload_after_commit || !done || Dictionary(old_data).keys() != record.keys();
	return done ? OK : ERR_INVALID_DATA;
}

Vector<FileDataTable::Location> FileDataTable::find(const Ref<Resource> &p_resource) {
	Vector<Location> locations;
	if (EditorDataDocument::is_table_resource(p_resource.ptr())) {
		locations.push_back(Location()); // The resource is the table; its rows are counted once it is open.
		return locations;
	}
	const Ref<EditorDataFormat> found_format = _format_of(p_resource);
	if (found_format.is_null()) {
		return locations;
	}
	Resource *res = p_resource.ptr();
	const String text = EditorDataDocument::get_text_of(res);
	// With several documents (YAML), a table edit would write the first document only and the others would be lost.
	if (found_format->get_document_count(text) > 1) {
		return locations;
	}
	const String format_name = found_format->get_format_name();
	const Variant root = found_format->get_shared_tree(text, found_format->create_file_options(EditorDataDocument::get_path_of(res)));
	if (format_name == "CSV") {
		// A CSV is a table whatever it holds: an empty or broken one says so (#810 A8). Every CSV is a table, also one with a
		// path column (#810 decision of 2026-12-15).
		Location found;
		found.row_count = root.get_type() == Variant::ARRAY ? Array(root).size() : 0;
		locations.push_back(found);
		return locations;
	}
	if (root.get_type() == Variant::NIL) {
		return locations;
	}
	if (format_name == "XML") {
		if (root.get_type() == Variant::DICTIONARY) {
			_find_xml(root, PackedStringArray(), String(Dictionary(root).get(TextValues::XML_KEY_NAME, String())), locations);
		}
		return locations;
	}
	if (format_name == "INI") {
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
			if (_table_is_container(kv.value) && _is_table(kv.value, true, found_format)) {
				_find_in(kv.value, section_path, true, found_format, locations);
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
	_find_in(root, PackedStringArray(), true, found_format, locations);
	// A file that is one record with plain values is a table of one row (#810 decision of 2026-12-15).
	if (locations.is_empty() && DataTableRecords::is_single_record(root) && found_format->get_cell_text(root).is_empty()) {
		Location location;
		location.row_count = 1;
		locations.push_back(location); // The root.
	}
	return locations;
}

Ref<FileDataTable> FileDataTable::create(const Ref<Resource> &p_resource, const Location &p_location, const Ref<DataLayout> &p_layout) {
	if (_format_of(p_resource).is_null() && !EditorDataDocument::is_table_resource(p_resource.ptr())) {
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

// The changes of a paged file (#2227): the view keeps them, a job writes them or counts values.

struct FileDataTableJob {
#ifdef MODULE_PARQUET_ENABLED
	struct Column {
		String name;
		int32_t id = 0;
		Variant::Type type = Variant::NIL;
	};
	Ref<ParquetReader> reader;
	Ref<ParquetWriter> writer; // Null: the job only counts.
	LocalVector<Column> columns;
	LocalVector<Variant> cells;
#endif
	bool is_text = false; // A CSV or JSON file: `text_save` does the work (#919).
	FileDataTableTextSave text_save;
	bool write = false;
	LocalVector<int32_t> order;
	uint32_t next = 0;
	// Its own outcome: a call that is refused meanwhile sets only last_error.
	Error error = OK;
	String message;

	void fail(Error p_error, const String &p_message) {
		error = p_error;
		message = p_message;
	}
};

Error FileDataTable::_fail(Error p_error, const String &p_message) {
	last_error = p_error;
	last_error_message = p_message;
	return p_error;
}

void FileDataTable::_note_view_file() {
	view_time = FileAccess::get_modified_time(view->get_path());
	view_size = FileAccess::get_size(view->get_path());
}

bool FileDataTable::_is_view_file_changed() const {
	const String file = view->get_path();
	return !FileAccess::exists(file) || FileAccess::get_modified_time(file) != view_time || uint64_t(FileAccess::get_size(file)) != view_size;
}

bool FileDataTable::is_view_column_type(Variant::Type p_type) {
	return p_type == Variant::BOOL || p_type == Variant::INT || p_type == Variant::FLOAT || p_type == Variant::STRING || p_type == Variant::PACKED_BYTE_ARRAY;
}

String FileDataTable::get_view_file_error(const String &p_path, int64_t p_first, int p_count) {
#ifdef MODULE_PARQUET_ENABLED
	const Ref<ParquetReader> reader = ParquetReader::open(p_path);
	if (reader->is_open()) {
		reader->leave_out_unreadable_columns();
		if (p_first > 0) {
			reader->seek_record(p_first);
		}
		LocalVector<Variant> cells;
		for (int i = 0; i < p_count && reader->read_cells(cells); i++) {
		}
	}
	const Ref<DataResult> result = reader->get_result();
	return result->is_ok() ? String() : result->get_error_message().trim_prefix(vformat("Reading \"%s\": ", p_path));
#else
	return TTR("this engine was built without Parquet.");
#endif
}

Error FileDataTable::use_view(const Ref<DataTableView> &p_view) {
	ERR_FAIL_COND_V(p_view.is_null() || p_view->get_table().is_null(), ERR_INVALID_PARAMETER);
	cancel_job();
	take_last_error();
	if (table != p_view->get_table()) {
		use_table(p_view->get_table());
	}
	view = p_view;
	text_view = FileDataTableTextSave::can_page(view->get_path());
	if (text_view) {
		_note_view_file();
		return view->set_keep_changes(true) == OK ? OK : _fail(ERR_UNAVAILABLE, vformat(TTR("\"%s\" can only be looked at."), view->get_path().get_file()));
	}
#ifdef MODULE_PARQUET_ENABLED
	const String file = view->get_path();
	if (!file.has_extension("parquet")) {
		return _fail(ERR_UNAVAILABLE, vformat(TTR("\"%s\" can only be looked at."), file.get_file()));
	}
	_note_view_file();
	const Ref<ParquetReader> reader = ParquetReader::open(file);
	if (!reader->is_open()) {
		return _fail(reader->get_result()->get_error(), reader->get_result()->get_error_message());
	}
	const TypedArray<DataLayoutColumn> file_columns = reader->get_columns();
	HashSet<StringName> names;
	for (int i = 0; i < file_columns.size(); i++) {
		const StringName name = Ref<DataLayoutColumn>(file_columns[i])->get_name();
		const String issue = reader->get_column_issue(i);
		if (!issue.is_empty()) {
			return _fail(ERR_UNAVAILABLE, vformat(TTR("View only: the %s, which the engine cannot read. Saving would lose this column."), issue.trim_suffix(".")));
		}
		if (names.has(name)) {
			return _fail(ERR_UNAVAILABLE, vformat(TTR("View only: two columns have the name \"%s\". Saving would lose one of them."), name));
		}
		names.insert(name);
	}
	const Error err = view->set_keep_changes(true);
	return err == OK ? OK : _fail(err, vformat(TTR("\"%s\" can only be looked at."), file.get_file()));
#else
	return _fail(ERR_UNAVAILABLE, TTR("This engine was built without Parquet."));
#endif
}

void FileDataTable::move_view_file(const String &p_path) {
	ERR_FAIL_COND(view.is_null());
	cancel_job();
	view->move_file(p_path, view_time, int64_t(view_size));
}

Array FileDataTable::get_column_state() const {
	Array state;
	if (view.is_valid()) {
		for (const ChangedColumn &column : view->get_changed_columns()) {
			state.push_back(Array({ column.name, column.id, int(column.value_type) }));
		}
	}
	return state;
}

Error FileDataTable::set_column_state(const Array &p_state) {
	ERR_FAIL_COND_V(view.is_null(), ERR_UNCONFIGURED);
	take_last_error();
	if (p_state.is_empty()) {
		return _fail(ERR_INVALID_PARAMETER, TTR("A table needs a column."));
	}
	LocalVector<ChangedColumn> columns;
	for (const Variant &entry : p_state) {
		const Array values = entry;
		ERR_FAIL_COND_V(values.size() != 3, ERR_INVALID_PARAMETER);
		const Variant::Type type = Variant::Type(int(values[2]));
		if (!is_view_column_type(type)) {
			return _fail(ERR_INVALID_PARAMETER, vformat(TTR("A Parquet column cannot have the type %s."), Variant::get_type_name(type)));
		}
		columns.push_back({ values[0], values[1], uint8_t(type) });
	}
	const Error err = view->set_changed_columns(columns);
	switch (err) {
		case OK:
			return OK;
		case ERR_ALREADY_EXISTS:
			return _fail(err, TTR("The table has a column of this name."));
		case ERR_INVALID_PARAMETER:
			return _fail(err, TTR("A column needs a name."));
		case ERR_BUSY:
			return _fail(err, TTR("The table is still busy with the file."));
		default:
			return _fail(err, TTR("The columns of this file cannot be changed."));
	}
}

Error FileDataTable::insert_column(int p_at, const StringName &p_name, Variant::Type p_type) {
	ERR_FAIL_COND_V(view.is_null(), ERR_UNCONFIGURED);
	Array state = get_column_state();
	ERR_FAIL_INDEX_V(p_at, state.size() + 1, ERR_PARAMETER_RANGE_ERROR);
	state.insert(p_at, Array({ p_name, view->make_column_id(), int(p_type) }));
	return set_column_state(state);
}

Error FileDataTable::rename_column(int p_column, const StringName &p_name) {
	Array state = get_column_state();
	ERR_FAIL_INDEX_V(p_column, state.size(), ERR_PARAMETER_RANGE_ERROR);
	Array column = state[p_column]; // A reference.
	column[0] = p_name;
	return set_column_state(state);
}

Error FileDataTable::move_column(int p_column, int p_to) {
	Array state = get_column_state();
	ERR_FAIL_INDEX_V(p_column, state.size(), ERR_PARAMETER_RANGE_ERROR);
	ERR_FAIL_INDEX_V(p_to, state.size(), ERR_PARAMETER_RANGE_ERROR);
	state.insert(p_to, state.pop_at(p_column));
	return set_column_state(state);
}

Error FileDataTable::remove_column(int p_column) {
	Array state = get_column_state();
	ERR_FAIL_INDEX_V(p_column, state.size(), ERR_PARAMETER_RANGE_ERROR);
	state.remove_at(p_column);
	return set_column_state(state);
}

Error FileDataTable::change_column_type(int p_column, Variant::Type p_type) {
	Array state = get_column_state();
	ERR_FAIL_INDEX_V(p_column, state.size(), ERR_PARAMETER_RANGE_ERROR);
	Array column = state[p_column];
	column[2] = int(p_type);
	return set_column_state(state);
}

Error FileDataTable::_begin_job(bool p_write) {
	ERR_FAIL_COND_V(view.is_null(), ERR_UNCONFIGURED);
	take_last_error();
	if (job != nullptr) {
		return _fail(ERR_BUSY, TTR("The table is still busy with the file."));
	}
	if (_is_view_file_changed()) {
		return _fail(ERR_FILE_CORRUPT, vformat(TTR("\"%s\" was changed by another program. Your changes are still here, the file was not written."), view->get_path().get_file()));
	}
	if (text_view) {
		ERR_FAIL_COND_V(!p_write, ERR_UNAVAILABLE); // The columns of a text file have no types to count.
		FileDataTableJob *text_job = memnew(FileDataTableJob);
		text_job->write = true;
		text_job->is_text = true;
		const Error err = view->begin_save(text_job->order);
		if (err != OK) {
			memdelete(text_job);
			return _fail(err, err == ERR_BUSY ? TTR("The table is still busy with the file.") : TTR("This file can only be looked at."));
		}
		job = text_job;
		return OK;
	}
#ifdef MODULE_PARQUET_ENABLED
	FileDataTableJob *started = memnew(FileDataTableJob);
	started->write = p_write;
	started->reader = ParquetReader::open(view->get_path());
	if (!started->reader->is_open()) {
		const Ref<DataResult> result = started->reader->get_result();
		memdelete(started);
		return _fail(result->get_error(), result->get_error_message());
	}
	const Error err = view->begin_save(started->order);
	if (err != OK) {
		memdelete(started);
		return _fail(err, err == ERR_BUSY ? TTR("The table is still busy with the file.") : TTR("This file can only be looked at."));
	}
	for (const ChangedColumn &column : view->get_changed_columns()) {
		started->columns.push_back({ column.name, column.id, Variant::Type(column.value_type) });
	}
	job = started;
	return OK;
#else
	return _fail(ERR_UNAVAILABLE, TTR("This engine was built without Parquet."));
#endif
}

Error FileDataTable::start_count(int p_column, Variant::Type p_type) {
	ERR_FAIL_INDEX_V(p_column, get_column_count(), ERR_PARAMETER_RANGE_ERROR);
	if (job == nullptr) {
		misfit_count = 0; // Else the call is refused and the job counts on.
	}
	const Error err = _begin_job(false);
#ifdef MODULE_PARQUET_ENABLED
	if (err == OK) {
		FileDataTableJob::Column column = job->columns[p_column];
		column.type = p_type;
		job->columns.clear();
		job->columns.push_back(column);
	}
#endif
	return err;
}

Error FileDataTable::start_save() {
	const Error err = _begin_job(true);
	if (err == OK && job->is_text) {
		if (job->text_save.open(view.ptr(), job->order) != OK) {
			const Error open_error = job->text_save.get_error();
			const String why = job->text_save.get_error_message();
			cancel_job();
			return _fail(open_error, vformat(TTR("The file was not saved: %s"), why));
		}
		return OK;
	}
#ifdef MODULE_PARQUET_ENABLED
	if (err == OK) {
		TypedArray<DataLayoutColumn> fields;
		for (const FileDataTableJob::Column &column : job->columns) {
			Ref<DataLayoutColumn> field;
			field.instantiate();
			field->set_name(column.name);
			field->set_value_type(column.type);
			fields.push_back(field);
		}
		Ref<DataLayout> written;
		written.instantiate();
		written->set_columns(fields);
		Ref<ParquetOptions> options;
		options.instantiate();
		options->set_layout(written);
		options->set_compression(job->reader->get_compression());
		options->set_records_per_group(job->reader->get_records_per_group());
		job->writer = ParquetWriter::open_silent(view->get_path(), options);
		if (!job->writer->is_open()) {
			const Ref<DataResult> result = job->writer->get_result();
			cancel_job();
			return _fail(result->get_error(), result->get_error_message());
		}
	}
#endif
	return err;
}

// The next rows of the job; true at the end or after an error (job->error).
bool FileDataTable::_work_job(uint64_t p_usec) {
	if (job->is_text) {
		const bool ended = job->text_save.work(p_usec);
		if (job->text_save.get_error() != OK) {
			job->fail(job->text_save.get_error(), vformat(TTR("The file was not saved: %s"), job->text_save.get_error_message()));
		}
		return ended;
	}
#ifdef MODULE_PARQUET_ENABLED
	const uint64_t begin = OS::get_singleton()->get_ticks_usec();
	const DataTableChanges &changes = view->get_changes();
	const int32_t source_rows = view->get_source_row_count();
	const int file_columns = job->reader->get_columns().size();
	while (job->next < job->order.size()) {
		const int32_t id = job->order[job->next];
		const bool in_file = id < source_rows;
		if (in_file) {
			if (job->reader->get_record_index() != id) {
				job->reader->seek_record(id);
			}
			if (!job->reader->read_cells(job->cells)) {
				const Ref<DataResult> result = job->reader->get_result();
				job->fail(result->is_ok() ? ERR_FILE_CORRUPT : result->get_error(), result->is_ok() ? TTR("The file ends too early.") : result->get_error_message());
				return true;
			}
		}
		const HashMap<int, DataTableChanges::Cell> *edits = changes.cells.getptr(id);
		Dictionary record;
		for (const FileDataTableJob::Column &column : job->columns) {
			const DataTableChanges::Cell *edit = edits ? edits->getptr(column.id) : nullptr;
			Variant raw;
			if (edit) {
				raw = edit->present ? edit->value : Variant();
			} else if (in_file && column.id < file_columns) {
				raw = job->cells[column.id];
			}
			if (raw.get_type() == Variant::NIL) {
				continue;
			}
			Variant value;
			if (raw.get_type() == column.type) {
				value = raw;
			} else if (!DataTable::convert_cell(column.type, raw, value)) {
				misfit_count += job->write ? 0 : 1;
				continue;
			}
			if (job->write) {
				record[column.name] = value;
			}
		}
		if (job->write && job->writer->write_record(record) != OK) {
			job->fail(job->writer->get_result()->get_error(), job->writer->get_result()->get_error_message());
			return true;
		}
		job->next++;
		// The clock is read every 64 rows.
		if (job->next % 64 == 0 && OS::get_singleton()->get_ticks_usec() - begin >= p_usec) {
			return false;
		}
	}
#endif
	return true;
}

void FileDataTable::_finish_save() {
	if (_is_view_file_changed()) {
		job->fail(ERR_FILE_CORRUPT, vformat(TTR("\"%s\" was changed by another program. Your changes are still here, the file was not written."), view->get_path().get_file()));
		return;
	}
	// Windows does not replace a file that is open.
	view->release_file();
	Error err = ERR_UNAVAILABLE;
	if (job->is_text) {
		err = job->text_save.commit();
		if (err != OK) {
			job->fail(err, vformat(TTR("The file was not saved: %s"), job->text_save.get_error_message()));
		}
	}
#ifdef MODULE_PARQUET_ENABLED
	if (!job->is_text) {
		job->reader.unref();
		err = job->writer->close();
		if (err != OK) {
			job->fail(err, job->writer->get_result()->get_error_message());
		}
	}
#endif
	const Error reopened = view->end_save(err == OK, job->order);
	if (err == OK) {
		if (reopened != OK) {
			job->fail(reopened, TTR("The file was saved, but it cannot be opened again."));
			return;
		}
		_note_view_file();
	}
}

bool FileDataTable::work_job(uint64_t p_usec) {
	if (job == nullptr) {
		return true;
	}
	if (!view->is_saving()) { // Somebody closed the view.
		cancel_job();
		_fail(ERR_SKIP, TTR("The file was closed."));
		return true;
	}
	if (!_work_job(p_usec)) {
		return false;
	}
	if (job->error == OK && job->write) {
		_finish_save();
	}
	const Error err = job->error;
	const String message = job->message;
	cancel_job();
	_fail(err, message);
	return true;
}

float FileDataTable::get_job_progress() const {
	if (job != nullptr && job->is_text) {
		return job->text_save.get_progress();
	}
	return job == nullptr || job->order.is_empty() ? 1.0f : float(double(job->next) / double(job->order.size()));
}

// Freeing the writer deletes `<path>.tmp`; after a finished save nothing is left to give back.
void FileDataTable::cancel_job() {
	if (job == nullptr) {
		return;
	}
	memdelete(job);
	job = nullptr;
	if (view->is_saving()) {
		view->end_save(false, LocalVector<int32_t>());
	}
}

FileDataTable::~FileDataTable() {
	cancel_job();
}

void FileDataTable::_table_changed() {
	dirty = dirty || !loading;
	column_kinds.clear();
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
	Variant read = format.is_valid() ? format->get_shared_tree(p_text, format_options) : Variant();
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
	if (xml || format.is_null() || !table->has_cell(p_row, p_column) || !DataTableRecords::is_tree_node(table->get_cell(p_row, p_column)) || !get_cell_text(p_row, p_column).is_empty()) {
		return PackedStringArray();
	}
	PackedStringArray cell_path = path;
	cell_path.push_back(keyed ? DataTable::value_to_text(table->get_cell(p_row, 0)) : itos(p_row));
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
	if (view.is_valid() && table->get_column_type(p_column) == Variant::PACKED_BYTE_ARRAY) {
		return true; // Bytes of a Parquet file: the cell shows their size (#2230).
	}
	return is_column_read_only(p_column) || (table->has_cell(p_row, p_column) && DataTableRecords::is_tree_node(table->get_cell(p_row, p_column)) && get_cell_text(p_row, p_column).is_empty());
}

String FileDataTable::_get_own_text(const Dictionary &p_record, const Variant &p_value) const {
	if (format.is_null() || text_cells || xml) {
		return String(); // The cells of CSV and INI are texts as written, an XML table is made of attributes.
	}
	if (keyed && p_value.get_type() == Variant::DICTIONARY && p_record.size() == 2 && p_record.has(DataTableCodecContext::KEY_COLUMN)) {
		Dictionary record = p_record.duplicate();
		record.erase(DataTableCodecContext::KEY_COLUMN); // The key of the row stands outside of the record.
		return format->get_child_cell_text(record, p_value);
	}
	return format->get_child_cell_text(p_record, p_value);
}

String FileDataTable::get_cell_text(int p_row, int p_column) const {
	// Only a column without a type holds such cells, see _fill().
	if (format.is_null() || view.is_valid() || table->get_column_type(p_column) != Variant::NIL || !table->has_cell(p_row, p_column)) {
		return String();
	}
	const Variant value = table->get_cell(p_row, p_column);
	Dictionary record;
	if (value.get_type() == Variant::DICTIONARY && String(table->get_column_name(p_column)).begins_with("$")) {
		for (int column = 0; column < table->get_column_count(); column++) {
			if (table->has_cell(p_row, column)) {
				record[String(table->get_column_name(column))] = Variant(); // Only the names count.
			}
		}
	}
	return _get_own_text(record, value);
}

Ref<DataResult> FileDataTable::parse_cell_text(const String &p_text) const {
	ERR_FAIL_COND_V(format.is_null(), DataResult::create(Variant(), ERR_UNAVAILABLE));
	return format->parse_cell_text(p_text);
}

bool FileDataTable::keeps_null(int p_row, int p_column) const {
	return ron && takes_cell_text(p_row, p_column);
}

bool FileDataTable::takes_cell_text(int p_row, int p_column) const {
	return table->has_cell(p_row, p_column) ? !get_cell_text(p_row, p_column).is_empty() : _get_column_kind(p_column).own;
}

const FileDataTable::ColumnKind &FileDataTable::_get_column_kind(int p_column) const {
	if (const ColumnKind *known = column_kinds.getptr(p_column)) {
		return *known;
	}
	ColumnKind kind;
	bool own = false; // A column without such a cell shows no word, as before.
	for (int row = 0; row < table->get_row_count() && table->get_column_type(p_column) == Variant::NIL; row++) {
		if (!table->has_cell(row, p_column)) {
			continue;
		}
		const Variant value = table->get_cell(row, p_column);
		const String text = get_cell_text(row, p_column);
		own = own || !text.is_empty();
		if (value.get_type() == Variant::NIL || (text.is_empty() && DataTableRecords::is_tree_node(value))) {
			continue;
		}
		String word = text.is_empty() ? String() : format->get_cell_type(value);
		const bool own_word = !word.is_empty();
		if (!own_word) {
			word = Variant::get_type_name(value.get_type());
		}
		if (!kind.word.is_empty() && kind.word != word) {
			kind = ColumnKind();
			break;
		}
		kind = { word, own_word };
	}
	return column_kinds.insert(p_column, own ? kind : ColumnKind())->value;
}

void FileDataTable::reload() {
	stale = false;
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
	_note_columns();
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

void FileDataTable::set_hidden(bool p_hidden) {
	hidden = p_hidden;
	if (!hidden && stale) {
		reload();
	}
}

void FileDataTable::flush() {
	if (stale) {
		reload(); // An undo step of a hidden table: it works on the current rows.
	}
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
	_note_columns();
	if (reload_after_commit) {
		reload_after_commit = false;
		reload();
	}
}

void FileDataTable::_file_changed() {
	if (writing || loading) {
		return;
	}
	if (hidden) {
		stale = true;
	} else {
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

Ref<DataLayoutColumn> FileDataTable::_make_field(const StringName &p_name, Variant::Type p_type) const {
	Ref<DataLayoutColumn> field;
	field.instantiate();
	field->set_name(p_name);
	field->set_value_type(p_type);
	const Ref<DataLayoutColumn> column = _layout_column(p_name);
	// The cells keep their own type when they do not fit the layout (an enum written as text): the kind does not fit them then.
	if (column.is_valid() && DataLayoutColumn::is_kind_of_type(column->get_kind(), p_type)) {
		field->set_kind(column->get_kind());
		field->set_enum_names(column->get_enum_names());
		field->set_object_class(column->get_object_class());
	}
	return field;
}

void FileDataTable::_fill(const LocalVector<StringName> &p_names, const LocalVector<Variant::Type> &p_types, const Array &p_rows) {
	TypedArray<DataLayoutColumn> fields;
	for (uint32_t column = 0; column < p_names.size(); column++) {
		Variant::Type type = p_types[column];
		const Ref<DataLayoutColumn> typed = _layout_column(p_names[column]);
		bool own_cells = false; // A value of the format: the column stays without a type, so every other value fits too.
		for (int row = 0; row < p_rows.size() && !own_cells; row++) {
			const Dictionary record = p_rows[row];
			const Variant *value = record.getptr(String(p_names[column]));
			own_cells = value && !_get_own_text(record, *value).is_empty();
		}
		if (own_cells) {
			type = Variant::NIL;
		} else if (typed.is_valid() && typed->get_value_type() != type) {
			// The layout type, when every cell converts (an empty text of a text file is no cell).
			const String key = p_names[column];
			bool converts = true;
			for (int row = 0; row < p_rows.size() && converts; row++) {
				const Dictionary record = p_rows[row];
				const Variant *value = record.getptr(key);
				Variant converted;
				converts = !value || (text_cells && value->get_type() == Variant::STRING && String(*value).is_empty()) || DataTable::coerce(typed->get_value_type(), *value, converted);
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
	Ref<DataLayout> own;
	own.instantiate();
	own->set_columns(fields);
	table->clear_rows();
	table->set_layout(own);
	table->set_rows(p_rows);
}

// New rows without a Key get one, so a row can be added before its Key is typed.
void FileDataTable::_name_new_keys() {
	const bool numbered = table->get_column_type(0) == Variant::INT; // `[item_1]`, `{"1": ...}`: the next number.
	int64_t next_number = 0;
	HashSet<String> used;
	for (int row = 0; row < table->get_row_count(); row++) {
		if (table->has_cell(row, 0)) {
			if (numbered) {
				next_number = MAX(next_number, int64_t(table->get_cell(row, 0)) + 1);
			}
			used.insert(DataTable::value_to_text(table->get_cell(row, 0)));
		}
	}
	loading = true; // Not an edit of the user.
	for (int row = 0; row < table->get_row_count(); row++) {
		if (!table->has_cell(row, 0)) {
			if (numbered) {
				table->set_cell(row, 0, next_number++);
				continue;
			}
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
	return format.is_valid() ? _get_text() : String();
}

bool FileDataTable::_set_text(const String &p_text) {
	Error err = ERR_UNAVAILABLE;
	writing = true;
	if (format.is_valid()) {
		err = EditorDataDocument::set_text_of(resource, p_text); // Emits `changed`.
	}
	writing = false;
	reload();
	return err == OK;
}

FileDataTable::CellState FileDataTable::get_cell_state(int p_row, int p_column) const {
	const int64_t key = _file_data_table_cell_key(p_row, p_column);
	if (issue_messages.has(key)) {
		return CELL_STATE_INVALID;
	}
	return missing_cells.has(key) ? CELL_STATE_MISSING : CELL_STATE_NONE;
}

String FileDataTable::get_cell_message(int p_row, int p_column) const {
	const int64_t key = _file_data_table_cell_key(p_row, p_column);
	const String *message = issue_messages.getptr(key);
	if (message) {
		return *message;
	}
	return missing_cells.has(key) ? vformat(TTR("Missing translation for \"%s\"."), get_column_name(p_column)) : String();
}

void FileDataTable::set_issues(const Vector<CellIssue> &p_issues) {
	issue_messages.clear();
	missing_cells.clear();
	for (const CellIssue &issue : p_issues) {
		if (issue.row < 0 || issue.row >= get_row_count() || issue.column < 0 || issue.column >= get_column_count()) {
			continue;
		}
		if (issue.missing) {
			missing_cells.insert(_file_data_table_cell_key(issue.row, issue.column));
			continue;
		}
		String &message = issue_messages[_file_data_table_cell_key(issue.row, issue.column)];
		message += (message.is_empty() ? "" : "\n") + issue.message;
	}
	table->emit_signal(SNAME("cells_changed"), 0, 0, get_row_count(), get_column_count());
}
