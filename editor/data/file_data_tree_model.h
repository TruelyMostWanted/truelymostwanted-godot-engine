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
#include "core/templates/local_vector.h"
#include "editor/data/data_tree_adapter.h"

// What the Tree dock shows of a data file (#875), without any control: which files it takes, which children of a node are
// nodes and which are attributes, how a value reads as text and how typed text becomes a value. The dock and the unit tests
// use it; the adapters (DataTreeAdapter) own the data and its edits.
//
// A node is a child that holds children (an object, a list of objects, an INI section, an XML element, a TOML table). An
// attribute is every other child: a scalar, a short list of scalars, the attribute or text-only child element of an XML element.
class FileDataTreeModel {
public:
	struct Attribute {
		String segment; // The last segment of its path.
		String name;
		Variant value;
		Variant::Type type = Variant::NIL;
	};

	// A resource the dock takes: a data text file of a nesting format with an adapter, not a CSV.
	static bool is_tree_file(const Ref<Resource> &p_resource);
	// The adapter of a file for which is_tree_file() is true; null otherwise.
	static Ref<DataTreeAdapter> create_adapter(const Ref<Resource> &p_resource);

	// JSON reads every number as a float. True if the JSON text writes a number of the key `p_key` with a decimal point
	// or an exponent (`"price": 120.0`): its whole numbers then stay floats, the others become ints (the type of the file).
	static bool json_writes_float(const Resource *p_resource, const String &p_key);

	// The children of the node at `p_path` that are attributes, in file order.
	// The value as the docks show it: a whole JSON number without a decimal point is an int.
	static Variant get_value(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path);
	// With a DataLayout on the node (#876 L1), an attribute that has a column in it takes the column type, and its value
	// reads as that type when it can (XML holds text only).
	static void get_attributes(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path, Vector<Attribute> &r_attributes, const Ref<DataLayout> &p_layout = Ref<DataLayout>());
	// The children that are nodes, in file order.
	static void get_nodes(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path, LocalVector<DataTreeAdapter::Entry> &r_nodes);
	// True if the node has at least one child that is a node.
	static bool has_nodes(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path);
	// All nodes below `p_path` (the node itself not counted), also the nested ones.
	static int count_nodes(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path);
	// True if the node is a list of records (an indexed node whose items are nodes): the Tables dock can show it.
	static bool is_record_list(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path);

	// `float`, `String`, `bool`, `int`, `Array`, ...
	static String get_type_name(Variant::Type p_type);
	// The types an attribute can change to (the adapter's list, or every plain type).
	static Vector<Variant::Type> get_attribute_types(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path);
	// The value as shown in the Value column: `4.0` for a float, a glyph for a bool, `[a, b]` for a list.
	static String get_value_text(const Variant &p_value);
	// The text typed into the Value column as a value of `p_type`; false when it does not read as one.
	static bool parse_value(const String &p_text, Variant::Type p_type, Variant &r_value);
	// The value in another type (a number as text, text as a number, ...); false when the value has no such form.
	static bool convert_value(const Variant &p_value, Variant::Type p_type, Variant &r_value);
	// The text typed into the Value cell of attribute `p_name` as a value: of the column type when `p_layout` has the column
	// (#876 L3a), else of the type of `p_old_value` (String for null). Empty when it reads; else why not, in words.
	static String read_typed_value(const Ref<DataLayout> &p_layout, const String &p_name, const Variant &p_old_value, const String &p_text, Variant &r_value);
	// A new entry of a list under a node with a DataLayout (#876 L2): every variable of the layout with the empty value of its
	// type (an empty String for a column without a type).
	static Dictionary make_record(const Ref<DataLayout> &p_layout);
	// True if the name or the value text of the attribute contains `p_query` (lower case); every attribute for an empty query.
	static bool attribute_matches(const Attribute &p_attribute, const String &p_query);
	// Match `p_index` (counted from 0, wrapping) of a search: the node to show and the attribute of it to select (empty when
	// the node itself matched by its name). False when nothing matches.
	static bool find_match(const DataTreeAdapter *p_adapter, const String &p_query, int p_index, PackedStringArray &r_node, String &r_attribute);
	// The question before a node with children is deleted (#876 E5); empty for a node without children.
	static String get_delete_question(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path);
	// The "Edit Anyway" question before a rewrite removes comments (#824). With `p_node`: a value of that node
	// cannot be replaced on its own, so the comments of that node may change.
	static String get_comment_question(const String &p_file, int p_comments, const String &p_node = String());
	// A name for a new attribute or node that no child of `p_path` has: `p_base`, `p_base_2`, ...
	static String get_unique_name(const DataTreeAdapter *p_adapter, const PackedStringArray &p_path, const String &p_base);
	// The name of a long file shortened in the middle to at most `p_max_length` characters: `very_lo…ame.json`.
	static String elide_middle(const String &p_text, int p_max_length);
};
