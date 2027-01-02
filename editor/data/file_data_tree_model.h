/**************************************************************************/
/*  file_data_tree_model.h                                                */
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

#pragma once

#include "core/io/data_layout.h"
#include "core/io/resource.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "editor/data/editor_data_format.h"

// What the Tree dock shows of a data file (#875, #879), without any control: the plain tree that a format reads from the text
// (`EditorDataFormat.get_tree_from_text()`), which of its children are nodes and which are attributes, the path of each in the
// notation of the file, and the edits of the format (`EditorDataFormat.make_edit()`) that a change of the tree makes. The dock holds
// one model per open file and gives each edit to `EditorDataFormat.edit_text()`, so the text outside the edit stays as it is.
//
// A node is a child that holds children (an object, a list of objects, an INI section, an XML element, a TOML table). An
// attribute is every other child: a scalar, a short list of scalars, the attribute or text-only child element of an XML element,
// a value that the format shows as one cell (`EditorDataFormat.get_cell_text()`).
// An empty XML element can become either, so it is listed as both.
//
// A path is a list of segments: a key, a decimal index, or for an XML element "@attribute". Its text form (join_path()) separates
// the segments with "/" and escapes "~" as "~0" and "/" as "~1". An XML document is its element tree: the empty path holds the
// root element as its only child, whose segment is "0".
class FileDataTreeModel {
public:
	enum NodeKind {
		NODE_KIND_NAMED, // Children by key: object, INI section, XML element, TOML table.
		NODE_KIND_INDEXED, // Children by index: a list that holds objects or lists.
		NODE_KIND_VALUE, // A leaf: a scalar, or a list that holds no objects.
	};

	struct Entry {
		String segment; // The last segment of its path.
		String key; // The name the tree shows (the segment, or the tag of an XML element).
		NodeKind kind = NODE_KIND_VALUE;
		int child_count = 0;
	};

	struct Attribute {
		String segment; // The last segment of its path.
		String name;
		Variant value;
		Variant::Type type = Variant::NIL;
		String cell_text; // The text and the word for the type that the format gives a value of its own; empty: none.
		String cell_type;
	};

private:
	struct Child {
		String segment;
		String key;
		Variant node;
		NodeKind kind = NODE_KIND_VALUE;
	};

	Ref<EditorDataFormat> format;
	Variant tree; // Null when the text does not parse.
	String source; // The text of the tree (the spelling of JSON numbers).
	bool xml = false;
	// The elements under an XML element (its path) by their tag: segment -> position among those of the same tag, 0 when it is the
	// only one. Counted once for all siblings.
	mutable HashMap<String, HashMap<String, int>> xml_positions;
	bool ini = false; // The values of an INI text are text: a number or a bool shows as its type.

	NodeKind _get_kind(const Variant &p_node, const Variant &p_parent) const;
	bool _is_leaf_element(const Variant &p_element) const;
	// `p_list_items`: an Array of values lists its items too (the root of a file).
	void _get_children(const Variant &p_node, LocalVector<Child> &r_children, bool p_list_items = false) const;
	Variant _get_root() const;
	// The child `p_segment` of a node, without listing its siblings (a list can have thousands).
	bool _get_child(const Variant &p_node, const String &p_segment, bool p_list_items, Variant &r_child) const;
	bool _resolve(const PackedStringArray &p_path, Variant &r_node, Variant *r_parent = nullptr) const;
	int _count_nodes(const Variant &p_node, bool p_list_items) const;
	void _find_in(const Variant &p_node, const String &p_query, int p_max, PackedStringArray &r_path, Vector<PackedStringArray> &r_paths) const;
	// The path of the format tree for a path of the model (XML: "@id" is attributes/id, an index is children/<index>).
	PackedStringArray _to_edit_path(const PackedStringArray &p_path) const;
	// `a.b[0]` and `a["b.c"]`.
	static String _dotted_path(const PackedStringArray &p_path, bool p_toml = false);
	// The text of a key that the format shows as one cell (`Up`), else the key itself.
	String _get_key_text(const Variant &p_key) const;
	// The segment of a key typed beside the ones of `p_node`.
	String _get_typed_segment(const Variant &p_node, const String &p_key) const;

public:
	// The format of a file: the one registered for its ending. Null for a file the dock does not take (CSV, Markdown, no ending).
	static Ref<EditorDataFormat> get_format_of(const Ref<Resource> &p_resource);
	// A resource the dock takes: a data text file with a format that nests or holds sections, not a CSV.
	static bool is_tree_file(const Ref<Resource> &p_resource);

	// JSON reads every number as a float. True if the JSON text writes a number of the key `p_key` with a decimal point
	// or an exponent (`"price": 120.0`): its whole numbers then stay floats, the others become ints (the type of the file).
	static bool json_writes_float(const Resource *p_resource, const String &p_key);
	static bool text_writes_float(const String &p_text, const String &p_key);

	static String escape_segment(const String &p_segment);
	static String unescape_segment(const String &p_segment);
	// "a/b~1c/0" for ["a", "b/c", "0"]; the empty path is "".
	static String join_path(const PackedStringArray &p_path);
	static PackedStringArray split_path(const String &p_text);
	// True for a key that a path shows without quotes: letters, digits, `_` and `-`, not starting with a digit.
	static bool is_plain_name(const String &p_segment);

	// Reads the tree of `p_text` with the format. Valid after it only if the text parses.
	void setup(const Ref<EditorDataFormat> &p_format, const String &p_text);
	bool is_valid() const { return tree.get_type() != Variant::NIL; }
	const Variant &get_tree() const { return tree; }
	Ref<EditorDataFormat> get_format() const { return format; }
	const String &get_source() const { return source; }

	// The kind of the node at `p_path`; NODE_KIND_VALUE for a value or a path that does not exist.
	NodeKind get_kind(const PackedStringArray &p_path) const;
	// The entry of the node at `p_path` (the root with an empty path). False if there is no such node.
	bool get_entry(const PackedStringArray &p_path, Entry &r_entry) const;
	int get_child_count(const PackedStringArray &p_path) const;
	// The children of `p_path` from index `p_from`, at most `p_count` (all with -1).
	void get_children(const PackedStringArray &p_path, int p_from, int p_count, LocalVector<Entry> &r_entries) const;
	// The entries at the top of the file (XML: the children of the root element, not its attributes).
	int get_row_count() const;
	// The value as the docks show it: a whole JSON number without a decimal point is an int.
	Variant get_value(const PackedStringArray &p_path) const;
	// The text of a value that the format shows as one cell; empty for every other value.
	String get_cell_text(const PackedStringArray &p_path) const;
	// The node as plain data (a copy); null when there is no such node.
	Variant get_container(const PackedStringArray &p_path) const;
	// `p_path` in the notation of the file: `a.b[0]` and `a["b.c"]` (JSON, YAML, TOML, RON), `[section] key` (INI, CFG), `/root/item[2]/@id` (XML).
	String format_path(const PackedStringArray &p_path) const;
	// Paths of the nodes whose key or value contains `p_query` (case-insensitive), depth-first in file order, at most `p_max`.
	Vector<PackedStringArray> find(const String &p_query, int p_max) const;

	// The children of the node at `p_path` that are attributes, in file order.
	// With a DataLayout on the node (#810 L1), an attribute that has a column in it takes the column type, and its value
	// reads as that type when it can (XML holds text only).
	void get_attributes(const PackedStringArray &p_path, Vector<Attribute> &r_attributes, const Ref<DataLayout> &p_layout = Ref<DataLayout>()) const;
	// The children that are nodes, in file order.
	void get_nodes(const PackedStringArray &p_path, LocalVector<Entry> &r_nodes) const;
	// True if the node has at least one child that is a node.
	bool has_nodes(const PackedStringArray &p_path) const;
	// All nodes below `p_path` (the node itself not counted), also the nested ones.
	int count_nodes(const PackedStringArray &p_path) const;
	// True if the node is a list of records (an indexed node whose items are nodes): the Tables dock can show it.
	bool is_record_list(const PackedStringArray &p_path) const;
	// The types an attribute can change to (every plain type; XML holds text only).
	Vector<Variant::Type> get_attribute_types(const PackedStringArray &p_path) const;
	// Match `p_index` (counted from 0, wrapping) of a search: the node to show and the attribute of it to select (empty when
	// the node itself matched by its name). False when nothing matches.
	bool find_match(const String &p_query, int p_index, PackedStringArray &r_node, String &r_attribute) const;
	// The question before a node with children is deleted (#810 E5); empty for a node without children.
	String get_delete_question(const PackedStringArray &p_path) const;
	// A name for a new attribute or node that no child of `p_path` has: `p_base`, `p_base_2`, ...
	String get_unique_name(const PackedStringArray &p_path, const String &p_base) const;
	// The key of a copy of the node at `p_path`: as above, in RON the next free number, or the choice with a number behind its name
	// (`Down2`). Empty when the key has no such form.
	String get_copy_name(const PackedStringArray &p_path) const;
	// The name of the node as the dock shows it: its last segment, or the text of the format for a key that is no text.
	String get_shown_name(const PackedStringArray &p_path) const;

	// The edits of the format for a change of the tree; each is a Dictionary of EditorDataFormat.make_edit().
	Dictionary make_set_value(const PackedStringArray &p_path, const Variant &p_value) const;
	Dictionary make_add_value(const PackedStringArray &p_path, const String &p_key, const Variant &p_value) const;
	Dictionary make_add_container(const PackedStringArray &p_path, const String &p_key, NodeKind p_kind) const;
	Dictionary make_rename(const PackedStringArray &p_path, const String &p_key) const;
	Dictionary make_remove(const PackedStringArray &p_path) const;
	Dictionary make_move(const PackedStringArray &p_path, int p_index) const;
	// The segment a child added under `p_path` with `p_key` gets (an INDEXED node and an XML element: its index; else the key).
	String get_new_segment(const PackedStringArray &p_path, const String &p_key) const;
	// The last segment of the node at `p_path` after a rename to `p_key` (an XML element keeps its index).
	String get_renamed_segment(const PackedStringArray &p_path, const String &p_key) const;
	// Why the edit is refused before the format is asked, in words for the dock (an XML root cannot be deleted); empty if it is not.
	String get_refusal(const PackedStringArray &p_path, bool p_remove) const;

	// `float`, `String`, `bool`, `int`, `Array`, ...
	static String get_type_name(Variant::Type p_type);
	// The value as shown in the Value column: `4.0` for a float, a glyph for a bool, `[a, b]` for a list.
	static String get_value_text(const Variant &p_value);
	// The same for an attribute: the text and the word of the format where it has one.
	static String get_attribute_text(const Attribute &p_attribute) { return p_attribute.cell_text.is_empty() ? get_value_text(p_attribute.value) : p_attribute.cell_text; }
	static String get_attribute_type_name(const Attribute &p_attribute) { return p_attribute.cell_type.is_empty() ? get_type_name(p_attribute.type) : p_attribute.cell_type; }
	// The text typed into the Value column as a value of `p_type`; false when it does not read as one.
	static bool parse_value(const String &p_text, Variant::Type p_type, Variant &r_value);
	// The value in another type (a number as text, text as a number, ...); false when the value has no such form.
	static bool convert_value(const Variant &p_value, Variant::Type p_type, Variant &r_value);
	// The text typed into the Value cell of attribute `p_name` as a value: of the column type when `p_layout` has the column
	// (#810 L3a), else of the type of `p_old_value` (String for null). Empty when it reads; else why not, in words.
	static String read_typed_value(const Ref<DataLayout> &p_layout, const String &p_name, const Variant &p_old_value, const String &p_text, Variant &r_value);
	// The same for a cell with a text of the format, which reads what was typed.
	String read_cell_text(const String &p_text, Variant &r_value) const;
	// A new entry of a list under a node with a DataLayout (#810 L2): every variable of the layout with the empty value of its
	// type (an empty String for a column without a type).
	static Dictionary make_record(const Ref<DataLayout> &p_layout);
	// True if the name or the value text of the attribute contains `p_query` (lower case); every attribute for an empty query.
	static bool attribute_matches(const Attribute &p_attribute, const String &p_query);
	// The "Edit Anyway" question before a rewrite removes comments (#810). With `p_node`: a value of that node
	// cannot be replaced on its own, so the comments of that node may change.
	static String get_comment_question(const String &p_file, int p_comments, const String &p_node = String());
	// The name of a long file shortened in the middle to at most `p_max_length` characters: `very_lo…ame.json`.
	static String elide_middle(const String &p_text, int p_max_length);
};
