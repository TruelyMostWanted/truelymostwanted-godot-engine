/**************************************************************************/
/*  editor_data_table_sources.h                                           */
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

#include "editor/data/editor_data_table.h"

class CSV;
class CSVReader;
class LocalizationCatalog;

// The rows of a CSV (kind "csv"): the header is the columns, typed by the hint schema, else String. Cells past
// the end of a short row, and empty cells of other types than String, are absent; erasing the last cell of a row
// shortens it again. Writes into the rows of the CSV.
class CSVDataTable : public EditorDataTable {
	GDCLASS(CSVDataTable, EditorDataTable);

	Ref<CSV> csv;

	Array _rows() const; // The rows of the CSV (shared with it).

protected:
	virtual void _load() override;
	virtual void _commit() override;
	virtual int _get_source_row_count() const override;
	virtual Variant _get_cell(int p_row, int p_column) const override;
	virtual bool _has_cell(int p_row, int p_column) const override;
	virtual void _set_cell(int p_row, int p_column, const Variant &p_value) override;
	virtual void _erase_cell(int p_row, int p_column) override;
	virtual void _insert_rows(int p_row, int p_count) override;
	virtual void _remove_rows(int p_row, int p_count) override;
	virtual void _insert_column(int p_column) override;
	virtual void _remove_column(int p_column) override;
	virtual void _rename_column(int p_column, const StringName &p_name) override;
	virtual bool _retype_column(int p_column, Variant::Type p_type) override { return true; } // Cells are text.

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations);
	virtual CellState get_cell_state(int p_row, int p_column) const override;
	virtual String get_cell_message(int p_row, int p_column) const override;
};

// A large CSV file read on demand (kind "csv_reader", not found by find_tables(): the docks create it for files
// above AUTO_OPEN_SIZE). Read only; String columns; rows come in blocks through CSVReader.seek_row().
class CSVReaderDataTable : public EditorDataTable {
	GDCLASS(CSVReaderDataTable, EditorDataTable);

	static constexpr int BLOCK_ROWS = 500;
	static constexpr int MAX_BLOCKS = 8;

	mutable Ref<CSVReader> reader;
	int rows = 0;
	mutable HashMap<int, Array> blocks; // Block index -> rows (PackedStringArray).
	mutable LocalVector<int> block_order; // First read first (the oldest block goes).

	PackedStringArray _get_row(int p_row) const;

protected:
	virtual void _load() override;
	virtual int _get_source_row_count() const override { return rows; }
	virtual Variant _get_cell(int p_row, int p_column) const override;
	virtual bool _has_cell(int p_row, int p_column) const override;
	virtual void _set_cell(int p_row, int p_column, const Variant &p_value) override;
	virtual void _erase_cell(int p_row, int p_column) override { _set_cell(p_row, p_column, Variant()); }
	virtual void _insert_rows(int p_row, int p_count) override;
	virtual void _remove_rows(int p_row, int p_count) override;
	virtual void _insert_column(int p_column) override;
	virtual void _remove_column(int p_column) override;
	virtual bool _retype_column(int p_column, Variant::Type p_type) override { return true; } // Cells are text.

public:
	virtual bool is_column_read_only(int p_column) const override { return true; }
};

// The dictionaries of an array (kind "records") in JSON, YAML or TOML, at the root (key null) or under a
// top-level key. Columns are the union of the keys in first-seen order, typed when all values agree, else
// Variant. Writes through JSON.set_data() and TextDataFormat.set_data().
class RecordsDataTable : public EditorDataTable {
	GDCLASS(RecordsDataTable, EditorDataTable);

	Variant data; // The resource's data.
	Array records;
	LocalVector<Variant> keys; // The dictionary key of each column (YAML keys need not be Strings).

	static bool _is_records(const Variant &p_value);
	Dictionary _record(int p_row) const { return records[p_row]; }

protected:
	virtual void _load() override;
	virtual void _commit() override { _commit_data(data); }
	virtual int _get_source_row_count() const override { return records.size(); }
	virtual Variant _get_cell(int p_row, int p_column) const override;
	virtual bool _has_cell(int p_row, int p_column) const override;
	virtual void _set_cell(int p_row, int p_column, const Variant &p_value) override;
	virtual void _erase_cell(int p_row, int p_column) override;
	virtual void _insert_rows(int p_row, int p_count) override;
	virtual void _remove_rows(int p_row, int p_count) override;
	virtual void _insert_column(int p_column) override;
	virtual void _remove_column(int p_column) override;
	virtual void _rename_column(int p_column, const StringName &p_name) override;
	virtual bool _retype_column(int p_column, Variant::Type p_type) override;

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations);
	// At least two records and a key that every record has (opened on double-click).
	static bool has_shared_key(const Array &p_records);
	virtual Variant get_undo_snapshot() const override { return _get_text(); }
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override { return _set_text(p_snapshot); }
};

// INI sections (kind "sections"). Key null: every section, the column "Section" holds its name (editing it
// renames the section) and the other columns are the union of the keys. Key "Name": the list [Name/0] ..
// [Name/n-1] (#463), one row per item, renumbered after inserts and removals. Writes through INI.set_data().
class INISectionsDataTable : public EditorDataTable {
	GDCLASS(INISectionsDataTable, EditorDataTable);

	Dictionary sections; // The INI data: section name -> keys.
	PackedStringArray names; // Section of each row.
	Array rows; // Keys of each row (Dictionary, shared with `sections`).
	LocalVector<Variant> keys; // INI key of each column; the Section column has a null key.

	bool _is_list() const { return location.key.get_type() != Variant::NIL; }
	bool _is_section_column(int p_column) const { return keys[p_column].get_type() == Variant::NIL; }
	Dictionary _row(int p_row) const { return rows[p_row]; }
	String _new_section_name() const;

protected:
	virtual void _load() override;
	virtual void _commit() override;
	virtual int _get_source_row_count() const override { return rows.size(); }
	virtual Variant _get_cell(int p_row, int p_column) const override;
	virtual bool _has_cell(int p_row, int p_column) const override;
	virtual void _set_cell(int p_row, int p_column, const Variant &p_value) override;
	virtual void _erase_cell(int p_row, int p_column) override;
	virtual void _insert_rows(int p_row, int p_count) override;
	virtual void _remove_rows(int p_row, int p_count) override;
	virtual void _insert_column(int p_column) override;
	virtual void _remove_column(int p_column) override;
	virtual void _rename_column(int p_column, const StringName &p_name) override;
	virtual bool _retype_column(int p_column, Variant::Type p_type) override;

public:
	static constexpr const char *SECTION_COLUMN = "Section";
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations);
	virtual Variant get_undo_snapshot() const override { return _get_text(); }
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override { return _set_text(p_snapshot); }
};

// The same-tag child elements of one XML element (kind "elements"): attributes and text-only child elements are
// the columns, all String. Key: the tag for children of the root element, else [element path, tag] with the
// path as child indices from the root. A cell is written where the row has it (attribute or element), a new
// cell as the kind of its column. Writes into the element tree and XML.notify_tree_changed().
class XMLElementsDataTable : public EditorDataTable {
	GDCLASS(XMLElementsDataTable, EditorDataTable);

	Dictionary parent; // The element whose children are the rows.
	String tag;
	Array rows; // The row elements (Dictionary, shared with the tree).
	LocalVector<String> names;
	LocalVector<bool> element_columns; // The column is a text-only child element, not an attribute.

	static bool _is_text_element(const Variant &p_node);
	static int _find_child(const Dictionary &p_element, const String &p_tag);
	static void _find_in(const Dictionary &p_element, const PackedInt32Array &p_path, const String &p_tags, Vector<Location> &r_locations);
	Dictionary _row(int p_row) const { return rows[p_row]; }

protected:
	virtual void _load() override;
	virtual void _commit() override;
	virtual int _get_source_row_count() const override { return rows.size(); }
	virtual Variant _get_cell(int p_row, int p_column) const override;
	virtual bool _has_cell(int p_row, int p_column) const override;
	virtual void _set_cell(int p_row, int p_column, const Variant &p_value) override;
	virtual void _erase_cell(int p_row, int p_column) override;
	virtual void _insert_rows(int p_row, int p_count) override;
	virtual void _remove_rows(int p_row, int p_count) override;
	virtual void _insert_column(int p_column) override;
	virtual void _remove_column(int p_column) override;
	virtual void _rename_column(int p_column, const StringName &p_name) override;
	virtual bool _retype_column(int p_column, Variant::Type p_type) override { return true; } // Cells are text.

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations);
	virtual Variant get_undo_snapshot() const override { return _get_text(); }
	virtual bool restore_undo_snapshot(const Variant &p_snapshot) override { return _set_text(p_snapshot); }
};

// A localization catalog (kind "catalog"): key, context, plural key (text catalogs) or expected type (resource
// catalogs), one column per locale and one per note column. One row per key; the plural forms of a key are one
// PackedStringArray cell. New rows are added at the end only and have no key yet: they are read only except for
// the key until it is set, and stay across reloads. Writes through LocalizationCatalog; the file is written on Save.
class LocalizationCatalogDataTable : public EditorDataTable {
	GDCLASS(LocalizationCatalogDataTable, EditorDataTable);

	enum ColumnKind {
		COLUMN_KEY,
		COLUMN_CONTEXT,
		COLUMN_EXTRA,
		COLUMN_LOCALE,
		COLUMN_NOTE,
	};

	Ref<LocalizationCatalog> catalog;
	LocalVector<ColumnKind> kinds;
	LocalVector<String> names; // Locale or note column of each column.
	int new_rows = 0; // Rows without a key, after the keys.
	uint64_t modified_time = 0;

	bool _is_text() const;
	bool _is_new_row(int p_row) const;
	String _get_text_cell(int p_row, int p_column) const;

protected:
	virtual void _load() override;
	virtual int _get_source_row_count() const override;
	virtual Variant _get_cell(int p_row, int p_column) const override;
	virtual bool _has_cell(int p_row, int p_column) const override;
	virtual void _set_cell(int p_row, int p_column, const Variant &p_value) override;
	virtual void _erase_cell(int p_row, int p_column) override;
	virtual void _insert_rows(int p_row, int p_count) override;
	virtual void _remove_rows(int p_row, int p_count) override;
	virtual void _insert_column(int p_column) override;
	virtual void _remove_column(int p_column) override;
	virtual void _rename_column(int p_column, const StringName &p_name) override;
	virtual bool _retype_column(int p_column, Variant::Type p_type) override { return true; }

public:
	static void find(const Ref<Resource> &p_resource, Vector<Location> &r_locations);
	virtual bool is_outdated() const override;
	virtual bool is_cell_read_only(int p_row, int p_column) const override;
	virtual CellState get_cell_state(int p_row, int p_column) const override;
	virtual String get_cell_message(int p_row, int p_column) const override;

	// Rows with a key: the first rows of the table.
	int get_key_count() const;
	// Moves a key row (LocalizationCatalog::move_key()), emitting the row signals: undo of a removal appends the
	// key, then puts it back at its place (DataTableActions).
	void move_key_row(int p_from, int p_to);
};
