/**************************************************************************/
/*  data_mapper_tables.cpp                                                */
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

#include "core/io/data_mapper.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

// The flat-table step of the data files (#829): plain values to tables of rows and back.
// - The record list of a table `T` is a table `T`; an inner list of the variable `v` is a table `T.v`.
// - A table that owns inner tables has an `index` column (or the `key` variable instead); an inner row holds `parent`,
//   the `index` (or key value) of its outer row. A list of plain values has the column `value`.
// - A nested object (`reward`) is flattened into the columns `reward.gold`.

static void _set_path(Dictionary &r_target, const String &p_path, const Variant &p_value) {
	const Vector<String> parts = p_path.split(".");
	Dictionary current = r_target;
	for (int i = 0; i < parts.size() - 1; i++) {
		Variant next = current.get(parts[i], Variant());
		if (next.get_type() != Variant::DICTIONARY) {
			current[parts[i]] = Dictionary();
			next = current[parts[i]];
		}
		current = next;
	}
	current[parts[parts.size() - 1]] = p_value;
}

namespace {
struct InnerTable {
	Array items;
	Array parents;
};
} //namespace

static Error _flatten(const Dictionary &p_record, const String &p_prefix, Dictionary &r_row, const Variant &p_parent, LocalVector<String> &r_inner_order, HashMap<String, InnerTable> &r_inner, String &r_message) {
	for (const Variant &k : p_record.get_key_list()) {
		const String name = String(k);
		if (DataMapper::is_reserved_name(name)) {
			r_message = vformat("The variable \"%s\" collides with a column of the flat tables (key, index, parent, value).", p_prefix + name);
			return ERR_DUPLICATE_SYMBOL;
		}
		const Variant &v = p_record[k];
		const String column = p_prefix + name;
		if (v.get_type() == Variant::DICTIONARY) {
			const Error err = _flatten(v, column + ".", r_row, p_parent, r_inner_order, r_inner, r_message);
			if (err != OK) {
				return err;
			}
		} else if (v.get_type() == Variant::ARRAY) {
			if (!r_inner.has(column)) {
				r_inner[column] = InnerTable();
				r_inner_order.push_back(column);
			}
			InnerTable &inner = r_inner[column];
			const Array list = v;
			for (int i = 0; i < list.size(); i++) {
				inner.items.push_back(list[i]);
				inner.parents.push_back(p_parent);
			}
		} else {
			r_row[column] = v;
		}
	}
	return OK;
}

static Error _build_table(const Array &p_items, const Array &p_parents, const String &p_name, const String &p_key, Dictionary &r_tables, String &r_message) {
	struct Entry {
		Dictionary row;
		Variant parent;
	};
	LocalVector<Entry> entries;
	LocalVector<String> inner_order;
	HashMap<String, InnerTable> inner;
	// Pass 1: flatten the rows and collect the inner lists, linked by the position of the row.
	for (int i = 0; i < p_items.size(); i++) {
		Entry entry;
		if (!p_parents.is_empty()) {
			entry.parent = p_parents[i];
		}
		Dictionary row;
		Variant parent_ref = i;
		if (p_items[i].get_type() == Variant::DICTIONARY) {
			const Dictionary record = p_items[i];
			if (!p_key.is_empty()) {
				if (!record.has(p_key)) {
					r_message = vformat("The key \"%s\" names no variable of the record %d.", p_key, i);
					return ERR_INVALID_PARAMETER;
				}
				parent_ref = record[p_key];
			}
			const Error err = _flatten(record, "", row, parent_ref, inner_order, inner, r_message);
			if (err != OK) {
				return err;
			}
		} else {
			row["value"] = p_items[i];
		}
		entry.row = row;
		entries.push_back(entry);
	}
	const bool owns = !inner_order.is_empty();
	// Pass 2: columns in order of first appearance; missing cells are null.
	LocalVector<String> columns;
	HashSet<String> seen;
	for (const Entry &entry : entries) {
		for (const Variant &k : entry.row.get_key_list()) {
			if (!seen.has(String(k))) {
				seen.insert(String(k));
				columns.push_back(String(k));
			}
		}
	}
	if (!p_key.is_empty() && !seen.has(p_key) && !entries.is_empty()) {
		r_message = vformat("The key \"%s\" names no variable.", p_key);
		return ERR_INVALID_PARAMETER;
	}
	Array rows;
	for (uint32_t i = 0; i < entries.size(); i++) {
		Dictionary row;
		if (owns && p_key.is_empty()) {
			row["index"] = int(i);
		}
		if (!p_parents.is_empty()) {
			row["parent"] = entries[i].parent;
		}
		for (const String &column : columns) {
			row[column] = entries[i].row.get(column, Variant());
		}
		rows.push_back(row);
	}
	r_tables[p_name] = rows;
	for (const String &column : inner_order) {
		const InnerTable &table = inner[column];
		const Error err = _build_table(table.items, table.parents, p_name + "." + column, String(), r_tables, r_message);
		if (err != OK) {
			return err;
		}
	}
	return OK;
}

Dictionary DataMapper::values_to_tables(const Variant &p_values, const String &p_table_name, const String &p_key) const {
	Dictionary tables;
	ERR_FAIL_COND_V_MSG(p_values.get_type() != Variant::ARRAY, tables, "values_to_tables() needs an Array of records.");
	String message;
	const Error err = _build_table(p_values, Array(), p_table_name, p_key, tables, message);
	if (err != OK) {
		ERR_PRINT(vformat("DataMapper.values_to_tables(): %s", message));
		return Dictionary();
	}
	return tables;
}

static Error _read_table(const Dictionary &p_tables, const String &p_name, const String &p_key, Array &r_items, Array &r_parents, String &r_message) {
	if (!p_tables.has(p_name) || p_tables[p_name].get_type() != Variant::ARRAY) {
		r_message = vformat("The table \"%s\" is missing.", p_name);
		return ERR_FILE_NOT_FOUND;
	}
	const Array rows = p_tables[p_name];
	// Inner tables: `<name>.<variable>` without a longer table name between.
	const String prefix = p_name + ".";
	LocalVector<String> names;
	for (const Variant &k : p_tables.get_key_list()) {
		const String table = String(k);
		if (table.begins_with(prefix)) {
			names.push_back(table);
		}
	}
	LocalVector<String> inner;
	for (const String &table : names) {
		bool nested_in_other = false;
		for (const String &other : names) {
			if (other != table && table.begins_with(other + ".")) {
				nested_in_other = true;
				break;
			}
		}
		if (!nested_in_other) {
			inner.push_back(table);
		}
	}
	bool owns = false;
	for (int i = 0; i < rows.size() && !owns; i++) {
		owns = p_key.is_empty() && Dictionary(rows[i]).has("index");
	}
	if (owns && inner.is_empty()) {
		r_message = vformat("The table \"%s\" has an index, but no inner table \"%s...\" exists.", p_name, prefix);
		return ERR_FILE_NOT_FOUND;
	}
	// Inner rows by the parent they link to.
	HashMap<String, HashMap<String, Array>> by_parent; // variable -> parent -> items
	HashSet<String> outer_refs;
	for (int i = 0; i < rows.size(); i++) {
		const Dictionary row = rows[i];
		outer_refs.insert(String(p_key.is_empty() ? row.get("index", i) : row.get(p_key, Variant())));
	}
	for (const String &table : inner) {
		Array items;
		Array parents;
		const Error err = _read_table(p_tables, table, String(), items, parents, r_message);
		if (err != OK) {
			return err;
		}
		HashMap<String, Array> groups;
		for (int i = 0; i < items.size(); i++) {
			const String parent = String(parents[i]);
			if (!outer_refs.has(parent)) {
				r_message = vformat("The row %d of the table \"%s\" links to the parent \"%s\", which has no row.", i, table, parent);
				return ERR_INVALID_DATA;
			}
			groups[parent].push_back(items[i]);
		}
		by_parent[table.substr(prefix.length())] = groups;
	}
	for (int i = 0; i < rows.size(); i++) {
		const Dictionary row = rows[i];
		Dictionary record;
		bool only_value = true;
		for (const Variant &k : row.get_key_list()) {
			const String column = String(k);
			if (column == "index" || column == "parent") {
				continue;
			}
			if (column != "value") {
				only_value = false;
			}
			_set_path(record, column, row[k]);
		}
		const String ref = String(p_key.is_empty() ? row.get("index", i) : row.get(p_key, Variant()));
		for (const String &table : inner) {
			const String variable = table.substr(prefix.length());
			const HashMap<String, Array>::ConstIterator group = by_parent[variable].find(ref);
			_set_path(record, variable, group == by_parent[variable].end() ? Array() : group->value);
		}
		if (only_value && record.has("value") && record.size() == 1 && row.has("parent")) {
			r_items.push_back(record["value"]);
		} else {
			r_items.push_back(record);
		}
		r_parents.push_back(row.get("parent", Variant()));
	}
	return OK;
}

Variant DataMapper::tables_to_values(const Dictionary &p_tables, const String &p_table_name, const String &p_key) const {
	Array items;
	Array parents;
	String message;
	const Error err = _read_table(p_tables, p_table_name, p_key, items, parents, message);
	if (err != OK) {
		ERR_PRINT(vformat("DataMapper.tables_to_values(): %s", message));
		return Variant();
	}
	if (p_key.is_empty()) {
		return items;
	}
	Dictionary keyed;
	for (int i = 0; i < items.size(); i++) {
		const Dictionary record = items[i];
		if (!record.has(p_key)) {
			ERR_PRINT(vformat("DataMapper.tables_to_values(): the key \"%s\" names no variable.", p_key));
			return Variant();
		}
		keyed[record[p_key]] = record;
	}
	return keyed;
}
