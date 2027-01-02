/**************************************************************************/
/*  toon_editor_format.cpp                                                */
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

#include "toon_editor_format.h"

#include "../toon_deserializer.h"
#include "../toon_options.h"
#include "../toon_printer.h"
#include "../toon_serializer.h"
#include "../toon_text.h"
#include "../toon_writer.h"

#include "editor/data/data_text_edit.h"

static bool _toon_is_plain(const Variant &p_value) {
	return p_value.get_type() != Variant::ARRAY && p_value.get_type() != Variant::DICTIONARY;
}

// Whether the text reads as what was asked for. TOON writes `5.0` as `5`, infinite as `null` and every key as text.
static bool _toon_reads_as(const Variant &p_asked, const Variant &p_read) {
	if (p_asked.get_type() == Variant::FLOAT && !Math::is_finite(double(p_asked))) {
		return p_read.get_type() == Variant::NIL;
	}
	if (p_asked.is_num() && p_read.is_num()) {
		return p_asked.get_type() == p_read.get_type() ? p_asked == p_read : double(p_asked) == double(p_read);
	}
	if (p_asked.is_string() && p_read.is_string()) {
		return String(p_asked) == String(p_read);
	}
	if (p_asked.get_type() != p_read.get_type()) {
		return false;
	}
	if (p_asked.get_type() == Variant::ARRAY) {
		const Array asked = p_asked;
		const Array read = p_read;
		for (int i = 0; i < asked.size() && asked.size() == read.size(); i++) {
			if (!_toon_reads_as(asked[i], read[i])) {
				return false;
			}
		}
		return asked.size() == read.size();
	}
	if (p_asked.get_type() == Variant::DICTIONARY) {
		const Dictionary asked = p_asked;
		const Dictionary read = p_read;
		for (const KeyValue<Variant, Variant> &entry : asked) {
			const Variant *value = read.getptr(String(entry.key));
			if (value == nullptr || !_toon_reads_as(entry.value, *value)) {
				return false;
			}
		}
		return asked.size() == read.size();
	}
	return p_asked == p_read;
}

// `p_new` with the comments and the lines of `p_old` that the edit did not change. DataTextEdit takes ` #` behind a value for a
// comment, here it is text: it is hidden meanwhile. `p_exact`: lines with other spaces are other lines. `p_drop_empty`: without the
// empty lines of `p_old`.
static String _toon_merge(const String &p_old, const String &p_new, bool p_exact, bool p_drop_empty) {
	static constexpr char32_t HIDDEN[] = { 0xF0001, 0xF0002, 0xF0003 }; // Private characters; a wrong result is not used.
	static constexpr char32_t SIGNS[] = { '#', ' ', '\t' };
	const int count = p_exact ? 3 : 1;
	const auto hide = [&](const String &p_text) {
		Vector<String> lines = p_text.replace("\r\n", "\n").split("\n");
		for (String &line : lines) {
			String rest = line.lstrip(" ");
			if (rest.is_empty() || rest[0] == '#') {
				continue;
			}
			const int indent = line.length() - rest.length();
			for (int i = 0; i < count; i++) {
				rest = rest.replace(String::chr(SIGNS[i]), String::chr(HIDDEN[i]));
			}
			line = line.substr(0, indent) + rest;
		}
		return String("\n").join(lines);
	};
	String old = hide(p_old);
	if (p_drop_empty) {
		Vector<String> kept;
		for (const String &line : old.split("\n")) {
			if (!line.strip_edges().is_empty()) {
				kept.push_back(line);
			}
		}
		old = String("\n").join(kept);
	}
	String text = DataTextEdit::merge_lines(old, hide(p_new), DataTextEdit::COMMENTS_HASH, true);
	for (int i = 0; i < count; i++) {
		text = text.replace(String::chr(HIDDEN[i]), String::chr(SIGNS[i]));
	}
	return text;
}

namespace {

// Where the values stand in a text that is valid.
class TOONTextPatcher {
	// A line that is neither empty nor a comment.
	struct Line {
		int begin = 0;
		int start = 0; // Behind the indentation.
		int end = 0; // Without the line break and the spaces in front of it.
		int depth = 0;
	};

	struct Node {
		enum Kind {
			KIND_OBJECT, // `name: value` lines.
			KIND_ITEMS, // A list with a hyphen per item.
			KIND_TABLE,
			KIND_VALUES, // A list on one line.
			KIND_RECORD, // A row of a table, or a group of fields in it.
			KIND_VALUE,
		};

		Kind kind = KIND_VALUE;
		String name; // In a dictionary.
		Vector2i name_span;
		uint32_t first = 0; // Its lines, `last` is exclusive.
		uint32_t last = 0;
		uint32_t body = 0; // The first line of its children.
		int depth = 0; // Of its children.
		int start = 0; // Where it starts in its first line, behind a hyphen.
		Vector2i span; // The characters of KIND_VALUE, or of all values of KIND_VALUES and KIND_RECORD.
		char32_t separator = ',';
		TOONText::Header header;

		// Of KIND_RECORD.
		const TOONText::Header *table = nullptr;
		uint32_t field = 0;
		uint32_t field_end = 0;
		uint32_t cell = 0;

		bool is_dictionary() const { return kind == KIND_OBJECT || kind == KIND_RECORD || (kind == KIND_TABLE && header.is_keyed); }
	};

	struct Change {
		Vector2i span;
		String text;

		bool operator<(const Change &p_other) const { return span.x < p_other.span.x; }
	};

	const String &text;
	const char32_t *src = nullptr;
	LocalVector<Line> lines;
	LocalVector<Change> changes;
	String line_break = "\n";
	char32_t separator = ',';
	int indent_width = 2;

	String _get_name(const Vector2i &p_span) const;
	void _read_header(Node &r_node) const;
	void _read_field(Node &r_node) const;
	void _read_item(Node &r_node) const;
	void _read_root(Node &r_node) const;
	void _get_children(const Node &p_node, LocalVector<Node> &r_children) const;
	int _find(const Node &p_node, const LocalVector<Node> &p_children, const String &p_segment) const;
	// The nodes of the path, the whole file first.
	bool _locate(const PackedStringArray &p_path, LocalVector<Node> &r_nodes) const;

	String _indent(const String &p_text, int p_depth, const String &p_line_break) const;
	bool _insert_lines(const Node &p_node, const LocalVector<Node> &p_children, int p_at, const String &p_lines);
	void _set_count(const Node &p_node, int64_t p_change);
	bool _add_cells(const TOONText::Header &p_header, uint32_t p_from, uint32_t p_end, const Dictionary &p_record, String &r_row) const;
	bool _add(const Node &p_node, const DataTextEdit::Edit &p_edit);
	bool _remove(const Node &p_parent, const LocalVector<Node> &p_children, int p_index);
	bool _apply_changes(String &r_text);

public:
	// The edit in its place. False: it needs rewrite().
	bool patch(const DataTextEdit::Edit &p_edit, String &r_text);
	// New plain values only, each in a field of a record of the container.
	bool patch_values(const PackedStringArray &p_container, const LocalVector<DataTextEdit::Edit> &p_edits, String &r_text);
	// The smallest `name: value` entry that holds the node is written again from the edited tree. `p_reads_right` looks at a text.
	template <typename F>
	bool rewrite(const PackedStringArray &p_path, const Variant &p_tree, F p_reads_right, String &r_text, bool &r_comments_lost) const;

	TOONTextPatcher(const String &p_text, const TOONText::ParseResult &p_parsed, const Ref<Resource> &p_options);
};

TOONTextPatcher::TOONTextPatcher(const String &p_text, const TOONText::ParseResult &p_parsed, const Ref<Resource> &p_options) :
		text(p_text), src(p_text.ptr()) {
	const Ref<TOONOptions> options = TOONOptions::resolve(p_options);
	separator = p_parsed.separator != 0 ? p_parsed.separator : options->get_separator_char();
	indent_width = p_parsed.indent_width > 0 ? p_parsed.indent_width : options->get_indent_width();
	if (p_text.contains("\r\n")) {
		line_break = "\r\n";
	}
	const int length = p_text.length();
	int pos = length > 0 && src[0] == 0xFEFF ? 1 : 0;
	while (pos < length) {
		Line line;
		line.begin = pos;
		while (pos < length && src[pos] != '\n') {
			pos++;
		}
		line.end = pos;
		pos++;
		if (line.end > line.begin && src[line.end - 1] == '\r') {
			line.end--;
		}
		while (line.end > line.begin && src[line.end - 1] == ' ') {
			line.end--;
		}
		line.start = line.begin;
		while (line.start < line.end && src[line.start] == ' ') {
			line.start++;
		}
		if (line.start < line.end && src[line.start] != '#') {
			line.depth = (line.start - line.begin) / indent_width;
			lines.push_back(line);
		}
	}
}

String TOONTextPatcher::_get_name(const Vector2i &p_span) const {
	String name;
	String error;
	int error_at = 0;
	if (p_span.x < p_span.y && src[p_span.x] == '"') {
		TOONText::read_quoted(src, p_span.x, p_span.y, name, error, error_at);
		return name;
	}
	return text.substr(p_span.x, p_span.y - p_span.x);
}

// What stands at `start` is a header.
void TOONTextPatcher::_read_header(Node &r_node) const {
	const int end = lines[r_node.first].end;
	String error;
	int error_at = 0;
	TOONText::read_header(src, r_node.start, end, r_node.header, error, error_at);
	r_node.name = r_node.header.key;
	r_node.name_span = Vector2i(r_node.start, r_node.header.count_span.x - 1);
	r_node.separator = r_node.header.separator;
	r_node.span = Vector2i(r_node.header.content, end);
	r_node.body = r_node.first + 1;
	if (!r_node.header.fields.is_empty()) {
		r_node.kind = Node::KIND_TABLE;
	} else {
		r_node.kind = r_node.span.x < r_node.span.y ? Node::KIND_VALUES : Node::KIND_ITEMS;
	}
}

// `name: value`. `first`, `last`, `start`, `depth` and `separator` are set.
void TOONTextPatcher::_read_field(Node &r_node) const {
	const int end = lines[r_node.first].end;
	if (TOONText::is_header(src, r_node.start, end)) {
		_read_header(r_node);
		return;
	}
	const int colon = TOONText::find_unquoted(src, r_node.start, end, ':', ':');
	r_node.name_span = Vector2i(r_node.start, colon);
	while (r_node.name_span.y > r_node.name_span.x && src[r_node.name_span.y - 1] == ' ') {
		r_node.name_span.y--;
	}
	r_node.name = _get_name(r_node.name_span);
	r_node.span = Vector2i(MIN(colon + 1, end), end);
	while (r_node.span.x < end && src[r_node.span.x] == ' ') {
		r_node.span.x++;
	}
	r_node.body = r_node.first + 1;
	r_node.kind = r_node.span.x < end ? Node::KIND_VALUE : Node::KIND_OBJECT;
}

// `- value`. Its fields stand one level deeper, the first one behind the hyphen.
void TOONTextPatcher::_read_item(Node &r_node) const {
	const int end = lines[r_node.first].end;
	r_node.start++;
	while (r_node.start < end && src[r_node.start] == ' ') {
		r_node.start++;
	}
	r_node.body = r_node.first;
	if (r_node.start >= end) {
		r_node.kind = Node::KIND_OBJECT;
		r_node.body = r_node.last; // An empty one.
	} else if (src[r_node.start] == '[' && TOONText::is_header(src, r_node.start, end)) {
		_read_header(r_node);
	} else if (TOONText::find_unquoted(src, r_node.start, end, ':', ':') < end) {
		r_node.kind = Node::KIND_OBJECT;
	} else {
		r_node.kind = Node::KIND_VALUE;
		r_node.span = Vector2i(r_node.start, end);
	}
}

void TOONTextPatcher::_read_root(Node &r_node) const {
	r_node.last = lines.size();
	r_node.kind = Node::KIND_OBJECT;
	r_node.separator = separator;
	if (lines.is_empty()) {
		return;
	}
	const Line &line = lines[0];
	r_node.start = line.start;
	if (src[line.start] == '[' && TOONText::is_header(src, line.start, line.end)) {
		r_node.depth = 1;
		_read_header(r_node);
	} else if (TOONText::find_unquoted(src, line.start, line.end, ':', ':') >= line.end) {
		r_node.kind = Node::KIND_VALUE;
		r_node.span = Vector2i(line.start, line.end);
	}
}

void TOONTextPatcher::_get_children(const Node &p_node, LocalVector<Node> &r_children) const {
	r_children.clear();
	LocalVector<Vector2i> cells;
	if (p_node.kind == Node::KIND_VALUE) {
		return;
	}
	if (p_node.kind == Node::KIND_VALUES || p_node.kind == Node::KIND_RECORD) {
		TOONText::split_cells(src, p_node.span.x, p_node.span.y, p_node.separator, cells);
		uint32_t cell = p_node.cell;
		const uint32_t end = p_node.kind == Node::KIND_VALUES ? cells.size() : p_node.field_end;
		for (uint32_t i = p_node.field; i < end;) {
			Node child;
			child.first = p_node.first;
			child.last = p_node.last;
			child.separator = p_node.separator;
			if (p_node.kind == Node::KIND_RECORD) {
				const TOONText::Field &field = p_node.table->fields[i];
				child.name = field.name;
				if (field.is_group) {
					child.kind = Node::KIND_RECORD;
					child.span = p_node.span;
					child.table = p_node.table;
					child.field = i + 1;
					child.field_end = field.end;
					child.cell = cell;
					for (uint32_t j = i + 1; j < field.end; j++) {
						cell += p_node.table->fields[j].is_group ? 0 : 1;
					}
					i = field.end;
					r_children.push_back(child);
					continue;
				}
			}
			child.span = cells[cell];
			cell++;
			i++;
			r_children.push_back(child);
		}
		return;
	}
	for (uint32_t i = p_node.body; i < p_node.last;) {
		Node child;
		child.first = i;
		child.start = i == p_node.first ? p_node.start : lines[i].start;
		child.depth = p_node.depth + 1;
		i++;
		while (i < p_node.last && lines[i].depth > p_node.depth) {
			i++;
		}
		child.last = i;
		child.separator = p_node.kind == Node::KIND_ITEMS ? p_node.separator : separator;
		if (p_node.kind == Node::KIND_OBJECT) {
			_read_field(child);
		} else if (p_node.kind == Node::KIND_ITEMS) {
			_read_item(child);
		} else {
			const int end = lines[child.first].end;
			child.kind = Node::KIND_RECORD;
			child.separator = p_node.separator;
			child.table = &p_node.header;
			child.field_end = p_node.header.fields.size();
			child.span = Vector2i(child.start, end);
			if (p_node.header.is_keyed) {
				const int colon = TOONText::find_unquoted(src, child.start, end, ':', ':');
				child.name_span = Vector2i(child.start, colon);
				while (child.name_span.y > child.name_span.x && src[child.name_span.y - 1] == ' ') {
					child.name_span.y--;
				}
				child.name = _get_name(child.name_span);
				child.span.x = colon + 1;
			}
		}
		r_children.push_back(child);
	}
}

int TOONTextPatcher::_find(const Node &p_node, const LocalVector<Node> &p_children, const String &p_segment) const {
	if (!p_node.is_dictionary()) {
		return DataTextEdit::index_of(p_segment, p_children.size());
	}
	for (uint32_t i = 0; i < p_children.size(); i++) {
		if (p_children[i].name == p_segment) {
			return i;
		}
	}
	return -1;
}

bool TOONTextPatcher::_locate(const PackedStringArray &p_path, LocalVector<Node> &r_nodes) const {
	r_nodes.clear();
	r_nodes.reserve(p_path.size() + 1); // A row points to the header of its table: no node may move.
	r_nodes.push_back(Node());
	_read_root(r_nodes[0]);
	LocalVector<Node> children;
	for (int i = 0; i < p_path.size(); i++) {
		_get_children(r_nodes[i], children);
		const int index = _find(r_nodes[i], children, p_path[i]);
		if (index < 0) {
			return false;
		}
		r_nodes.push_back(children[index]);
	}
	return true;
}

// Every line behind the first one gets the indentation.
String TOONTextPatcher::_indent(const String &p_text, int p_depth, const String &p_line_break) const {
	return p_text.replace("\n", p_line_break + String(" ").repeat(p_depth * indent_width));
}

// New lines in front of the child `p_at`, right behind the one before it: the comments above a child stay with it.
bool TOONTextPatcher::_insert_lines(const Node &p_node, const LocalVector<Node> &p_children, int p_at, const String &p_lines) {
	Change change;
	int pos = text.length();
	if (p_at > 0) {
		pos = lines[p_children[p_at - 1].last - 1].end;
		change.text = _indent("\n" + p_lines, p_node.depth, line_break);
	} else if (p_node.body > p_node.first) {
		pos = lines[p_node.first].end;
		change.text = _indent("\n" + p_lines, p_node.depth, line_break);
	} else if (p_node.depth > 0) {
		return false; // Behind a hyphen.
	} else if (!p_children.is_empty()) {
		pos = lines[0].begin;
		change.text = _indent(p_lines + "\n", 0, line_break);
	} else {
		change.text = (pos > 0 && src[pos - 1] != '\n' && src[pos - 1] != 0xFEFF ? line_break : String()) + _indent(p_lines, 0, line_break);
	}
	change.span = Vector2i(pos, pos);
	changes.push_back(change);
	return true;
}

void TOONTextPatcher::_set_count(const Node &p_node, int64_t p_change) {
	changes.push_back({ p_node.header.count_span, itos(p_node.header.count + p_change) });
}

// The values of a new row. False: the record has other fields than the table.
bool TOONTextPatcher::_add_cells(const TOONText::Header &p_header, uint32_t p_from, uint32_t p_end, const Dictionary &p_record, String &r_row) const {
	int count = 0;
	for (uint32_t i = p_from; i < p_end; count++) {
		const TOONText::Field &field = p_header.fields[i];
		const Variant *value = p_record.getptr(field.name);
		if (value == nullptr || (field.is_group ? value->get_type() != Variant::DICTIONARY : !_toon_is_plain(*value))) {
			return false;
		}
		if (field.is_group) {
			if (!_add_cells(p_header, i + 1, field.end, *value, r_row)) {
				return false;
			}
			i = field.end;
			continue;
		}
		if (!r_row.is_empty()) {
			r_row += p_header.separator;
		}
		r_row += TOONPrinter::format_value(*value, p_header.separator);
		i++;
	}
	return count == p_record.size();
}

bool TOONTextPatcher::_add(const Node &p_node, const DataTextEdit::Edit &p_edit) {
	LocalVector<Node> children;
	_get_children(p_node, children);
	const int count = children.size();
	const int at = p_edit.index >= 0 && p_edit.index < count ? p_edit.index : count;
	TOONPrinter::Printer printer;
	printer.separator = p_node.separator;
	printer.indent_width = indent_width;
	switch (p_node.kind) {
		case Node::KIND_TABLE: {
			String row;
			if (p_edit.value.get_type() != Variant::DICTIONARY || !_add_cells(p_node.header, 0, p_node.header.fields.size(), p_edit.value, row)) {
				return false;
			}
			if (p_node.header.is_keyed) {
				row = TOONPrinter::format_key(p_edit.key) + ": " + row;
			}
			_set_count(p_node, 1);
			return _insert_lines(p_node, children, at, row);
		}
		case Node::KIND_VALUES: {
			if (!_toon_is_plain(p_edit.value)) {
				return false;
			}
			const String value = TOONPrinter::format_value(p_edit.value, p_node.separator);
			_set_count(p_node, 1);
			if (at < count) {
				changes.push_back({ Vector2i(children[at].span.x, children[at].span.x), value + String::chr(p_node.separator) });
			} else {
				changes.push_back({ Vector2i(p_node.span.y, p_node.span.y), String::chr(p_node.separator) + value });
			}
			return true;
		}
		case Node::KIND_ITEMS: {
			if (count == 0) {
				return false; // It gets another form.
			}
			// The printer writes whole lists: one with a list behind the item is always a list of items.
			Array inner;
			inner.push_back(0);
			Array list;
			list.push_back(p_edit.value);
			list.push_back(inner);
			printer.write_value(list);
			const int from = printer.text.find_char('\n') + 1 + indent_width;
			const String item = printer.text.substr(from, printer.text.rfind_char('\n') - from);
			_set_count(p_node, 1);
			return _insert_lines(p_node, children, at, item.replace("\n" + String(" ").repeat(indent_width), "\n"));
		}
		case Node::KIND_OBJECT: {
			printer.write_entry(p_edit.key, p_edit.value);
			return _insert_lines(p_node, children, at, printer.text);
		}
		default:
			return false;
	}
}

bool TOONTextPatcher::_remove(const Node &p_parent, const LocalVector<Node> &p_children, int p_index) {
	const Node &node = p_children[p_index];
	const int count = p_children.size();
	if (p_parent.kind == Node::KIND_VALUES && count > 1) {
		const bool is_last = p_index == count - 1;
		_set_count(p_parent, -1);
		changes.push_back({ is_last ? Vector2i(p_children[p_index - 1].span.y, node.span.y) : Vector2i(node.span.x, p_children[p_index + 1].span.x), String() });
		return true;
	}
	if (p_parent.kind == Node::KIND_VALUES || p_parent.kind == Node::KIND_RECORD || (p_parent.kind == Node::KIND_ITEMS && count == 1)) {
		return false;
	}
	if (p_parent.kind == Node::KIND_OBJECT && p_parent.depth > 0 && node.first == p_parent.first) {
		return false; // Behind a hyphen.
	}
	if (p_parent.kind != Node::KIND_OBJECT) {
		_set_count(p_parent, -1); // A table without rows keeps its fields for the next one.
	}
	// With the line break behind it, at the end of the file with the one in front of it.
	Vector2i span(lines[node.first].begin, text.find_char('\n', lines[node.last - 1].end) + 1);
	if (span.y == 0) {
		span.y = text.length();
		span.x = lines[node.first].begin - (lines[node.first].begin > 0 && src[lines[node.first].begin - 1] == '\n' ? 1 : 0);
		span.x -= span.x > 0 && src[span.x - 1] == '\r' ? 1 : 0;
	}
	changes.push_back({ span, String() });
	return true;
}

bool TOONTextPatcher::_apply_changes(String &r_text) {
	changes.sort();
	String result;
	int from = 0;
	for (const Change &change : changes) {
		if (change.span.x < from) {
			return false; // The same place twice.
		}
		result += text.substr(from, change.span.x - from) + change.text;
		from = change.span.y;
	}
	r_text = result + text.substr(from);
	return true;
}

bool TOONTextPatcher::patch(const DataTextEdit::Edit &p_edit, String &r_text) {
	changes.clear();
	LocalVector<Node> nodes;
	if (p_edit.action == EditorDataFormat::ACTION_ADD_VALUE || p_edit.action == EditorDataFormat::ACTION_ADD_CONTAINER) {
		return _locate(p_edit.path, nodes) && _add(nodes[nodes.size() - 1], p_edit) && _apply_changes(r_text);
	}
	if (p_edit.action == EditorDataFormat::ACTION_SET_VALUE) {
		if (!_toon_is_plain(p_edit.value) || !_locate(p_edit.path, nodes) || nodes[nodes.size() - 1].kind != Node::KIND_VALUE) {
			return false;
		}
		const Node &node = nodes[nodes.size() - 1];
		changes.push_back({ node.span, TOONPrinter::format_value(p_edit.value, node.separator) });
		return _apply_changes(r_text);
	}
	if (p_edit.path.is_empty() || !_locate(p_edit.path.slice(0, p_edit.path.size() - 1), nodes)) {
		return false;
	}
	const Node &parent = nodes[nodes.size() - 1];
	LocalVector<Node> children;
	_get_children(parent, children);
	const int index = _find(parent, children, p_edit.path[p_edit.path.size() - 1]);
	if (index < 0) {
		return false;
	}
	if (p_edit.action == EditorDataFormat::ACTION_REMOVE) {
		return _remove(parent, children, index) && _apply_changes(r_text);
	}
	if (p_edit.action == EditorDataFormat::ACTION_RENAME && parent.kind != Node::KIND_RECORD) {
		changes.push_back({ children[index].name_span, TOONPrinter::format_key(p_edit.key) });
		return _apply_changes(r_text);
	}
	return false;
}

bool TOONTextPatcher::patch_values(const PackedStringArray &p_container, const LocalVector<DataTextEdit::Edit> &p_edits, String &r_text) {
	changes.clear();
	LocalVector<Node> nodes;
	if (!_locate(p_container, nodes)) {
		return false;
	}
	const Node &container = nodes[nodes.size() - 1];
	LocalVector<Node> records;
	_get_children(container, records);
	HashMap<String, int> names;
	for (uint32_t i = 0; i < records.size() && container.is_dictionary(); i++) {
		names[records[i].name] = i;
	}
	const int depth = p_container.size();
	LocalVector<Node> fields;
	int open = -1; // The record of `fields`.
	for (const DataTextEdit::Edit &edit : p_edits) {
		const int *named = names.getptr(edit.path[depth]);
		const int index = container.is_dictionary() ? (named != nullptr ? *named : -1) : DataTextEdit::index_of(edit.path[depth], records.size());
		if (index < 0) {
			return false;
		}
		if (index != open) {
			_get_children(records[index], fields);
			open = index;
		}
		const int field = _find(records[index], fields, edit.path[depth + 1]);
		if (field < 0 || fields[field].kind != Node::KIND_VALUE) {
			return false;
		}
		changes.push_back({ fields[field].span, TOONPrinter::format_value(edit.value, fields[field].separator) });
	}
	return _apply_changes(r_text);
}

template <typename F>
bool TOONTextPatcher::rewrite(const PackedStringArray &p_path, const Variant &p_tree, F p_reads_right, String &r_text, bool &r_comments_lost) const {
	LocalVector<Node> nodes;
	if (!_locate(p_path, nodes)) {
		return false;
	}
	for (int i = p_path.size(); i >= 0; i--) {
		if (i > 0 && nodes[i - 1].kind != Node::KIND_OBJECT) {
			continue; // Only an entry with a name can be written alone.
		}
		const Node &node = nodes[i];
		Variant value = p_tree;
		for (int j = 0; j < i; j++) {
			value = value.get_type() == Variant::ARRAY ? Array(value)[p_path[j].to_int()] : Dictionary(value)[p_path[j]];
		}
		TOONPrinter::Printer printer;
		printer.separator = node.separator;
		printer.indent_width = indent_width;
		if (i == 0) {
			printer.write_value(value);
		} else {
			printer.write_entry(node.name, value);
		}
		const String written = _indent(printer.text, i > 0 ? nodes[i - 1].depth : 0, "\n");

		const int from = lines.is_empty() ? text.length() : node.start;
		const int to = lines.is_empty() ? from : lines[node.last - 1].end;
		const String before = text.substr(0, from) + (lines.is_empty() && from > 0 && src[from - 1] != '\n' ? line_break : String());
		const String old = text.substr(from, to - from);
		// The third attempt is for records that become a table: no empty line may stand in it, comments may.
		for (int attempt = 0; attempt < 4; attempt++) {
			const String entry = attempt < 3 ? _toon_merge(old, written, attempt > 0, attempt == 2) : written;
			const String result = before + entry.replace("\n", line_break) + text.substr(to);
			if (p_reads_right(result)) {
				r_text = result;
				r_comments_lost = false;
				for (const String &line : old.split("\n")) {
					r_comments_lost = r_comments_lost || (attempt == 3 && line.lstrip(" ").begins_with("#"));
				}
				return true;
			}
		}
	}
	return false;
}

} // namespace

/////////////////////////////////////////////////////////////////////////////

static Ref<DataResult> _toon_error(const TOONText::ParseResult &p_parsed) {
	return DataResult::create(Variant(), p_parsed.error, p_parsed.message, p_parsed.line, p_parsed.column);
}

// The edits, one after the other, as one change of the text. `p_container`: they are new values of its records.
static Ref<DataResult> _toon_edit(const TOONEditorFormat *p_format, const String &p_text, const Vector<Dictionary> &p_edits, const PackedStringArray *p_container, const Ref<Resource> &p_options) {
	TOONText::ParseResult parsed;
	if (TOONText::parse(p_text, TOONText::ParseOptions(), parsed) != OK) {
		return _toon_error(parsed);
	}
	LocalVector<DataTextEdit::Edit> edits;
	TOONPrinter::Report report;
	Variant tree = parsed.data;
	bool only_values = true;
	for (const Dictionary &source : p_edits) {
		DataTextEdit::Edit edit;
		if (!DataTextEdit::parse(source, edit)) {
			return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The edit has no action.");
		}
		if (edit.action == EditorDataFormat::ACTION_ADD_CONTAINER && edit.value.get_type() == Variant::NIL) {
			edit.value = edit.key.is_empty() ? Variant(Array()) : Variant(Dictionary());
		}
		bool needs_copy = false;
		const Ref<DataResult> plain = TOONWriter::to_plain(edit.value, TOONOptions::resolve(p_options), needs_copy);
		if (!plain->is_ok()) {
			return plain;
		}
		edit.value = plain->get_value().duplicate(true);
		if (!TOONPrinter::check(edit.value, String(".").join(edit.path), edit.path.size() + 1, report) || !TOONPrinter::check(edit.key, String(), 1, report)) {
			return DataResult::create(Variant(), ERR_INVALID_DATA, report.error, 0, 0, report.variable);
		}
		const Error error = DataTextEdit::apply(tree, edit);
		if (error != OK) {
			return DataResult::create(Variant(), error, vformat("The edit \"%s\" does not fit the tree.", edit.action));
		}
		only_values = only_values && edit.action == EditorDataFormat::ACTION_SET_VALUE && _toon_is_plain(edit.value);
		edits.push_back(edit);
	}

	const auto reads_right = [&](const String &p_new) {
		return _toon_reads_as(tree, p_format->get_shared_tree(p_new, p_options));
	};
	TOONTextPatcher patcher(p_text, parsed, p_options);
	String text;
	PackedStringArray warnings = report.warnings;
	const bool patched = p_container != nullptr ? only_values && patcher.patch_values(*p_container, edits, text) : patcher.patch(edits[0], text);
	if (!patched || !reads_right(text)) {
		PackedStringArray path;
		if (p_container != nullptr) {
			path = *p_container;
		} else {
			path = edits[0].path;
			const String &action = edits[0].action;
			if (!path.is_empty() && (action == EditorDataFormat::ACTION_REMOVE || action == EditorDataFormat::ACTION_RENAME || action == EditorDataFormat::ACTION_MOVE)) {
				path.resize(path.size() - 1);
			}
		}
		bool comments_lost = false;
		if (!patcher.rewrite(path, tree, reads_right, text, comments_lost)) {
			return DataResult::create(Variant(), ERR_INVALID_DATA, "TOON cannot hold the result of this edit.");
		}
		if (comments_lost) {
			warnings.push_back("The comments of the changed entry could not be kept: it was written again.");
		}
		warnings.append_array(parsed.warnings); // A number that was rounded when it was read is written rounded now.
	}
	return DataResult::create(text, OK, String(), 0, 0, String(), warnings);
}

PackedStringArray TOONEditorFormat::get_file_endings() const {
	return PackedStringArray({ "toon" });
}

Ref<DataResult> TOONEditorFormat::read_tree(const String &p_text) {
	TOONText::ParseResult parsed;
	if (TOONText::parse(p_text, TOONText::ParseOptions(), parsed) != OK) {
		return _toon_error(parsed);
	}
	return DataResult::create(parsed.data, OK, String(), 0, 0, String(), parsed.warnings);
}

Ref<DataResult> TOONEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return TOONSerializer::try_serialize_to_file(p_path, p_values, p_options);
}

// Options of the caller hold; without them the number of rows is checked, as everywhere in the editor.
Ref<DataResult> TOONEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	if (p_options.is_valid()) {
		return TOONDeserializer::try_deserialize_from_file(p_path, Variant(), p_options);
	}
	String text;
	TOONText::ParseResult parsed;
	if (TOONText::read_file(p_path, text, parsed) != OK) {
		return _toon_error(parsed);
	}
	return read_tree(text);
}

Variant TOONEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	String text;
	TOONText::ParseResult parsed;
	return TOONText::read_file(p_path, text, parsed) == OK ? read_tree(text)->get_value() : Variant();
}

Variant TOONEditorFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	return read_tree(p_text)->get_value();
}

Ref<DataResult> TOONEditorFormat::check_text(const String &p_text, const Ref<Resource> &p_options) const {
	const Ref<DataResult> result = read_tree(p_text);
	return DataResult::create(Variant(), result->get_error(), result->get_error_message(), result->get_error_line(), result->get_error_column(), String(), result->get_warnings());
}

Ref<Resource> TOONEditorFormat::create_options() const {
	return TOONOptions::create_from_project_settings();
}

Ref<DataResult> TOONEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	const Ref<DataResult> result = _toon_edit(this, p_text, { p_edit }, nullptr, p_options);
	if (result->is_ok()) {
		r_patch.text = result->get_value();
	}
	return result;
}

bool TOONEditorFormat::patch_records(const String &p_text, const PackedStringArray &p_container, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, String &r_text, PackedStringArray &r_warnings) const {
	LocalVector<Vector2i> groups;
	if (!DataTextEdit::group_by_record(p_container, p_edits, groups)) {
		return false;
	}
	const Ref<DataResult> result = _toon_edit(this, p_text, p_edits, &p_container, p_options);
	if (!result->is_ok()) {
		return false;
	}
	r_text = result->get_value();
	r_warnings = result->get_warnings();
	return true;
}
