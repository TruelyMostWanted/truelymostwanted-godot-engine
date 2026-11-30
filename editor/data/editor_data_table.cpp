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
#include "core/io/csv_format.h"
#include "core/io/file_access.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/text_data_format.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/localization_catalog.h"
#include "editor/data/data_tree_adapter.h"
#include "editor/data/editor_data_table_sources.h"

template <typename T>
static Ref<EditorDataTable> _editor_data_table_create() {
	return memnew(T);
}

static int64_t _editor_data_table_cell_key(int p_row, int p_column) {
	return ((int64_t)p_row << 32) | (uint32_t)p_column;
}

void EditorDataTable::_register_builtin_sources() {
	static bool registered = false;
	if (registered) {
		return;
	}
	registered = true;
	register_source("csv", &CSVDataTable::find, &_editor_data_table_create<CSVDataTable>);
	register_source("csv_reader", nullptr, &_editor_data_table_create<CSVReaderDataTable>);
	register_source("records", &RecordsDataTable::find, &_editor_data_table_create<RecordsDataTable>);
	register_source("sections", &INISectionsDataTable::find, &_editor_data_table_create<INISectionsDataTable>);
	register_source("elements", &XMLElementsDataTable::find, &_editor_data_table_create<XMLElementsDataTable>);
	register_source("catalog", &LocalizationCatalogDataTable::find, &_editor_data_table_create<LocalizationCatalogDataTable>);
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

Variant EditorDataTable::_get_resource_data(const Ref<Resource> &p_resource) {
	if (const JSON *json = Object::cast_to<JSON>(p_resource.ptr())) {
		return json->get_data();
	}
	if (const TextDataFormat *format = Object::cast_to<TextDataFormat>(p_resource.ptr())) {
		return format->get_data();
	}
	return Variant();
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
			Ref<EditorDataTable> table = factory.create();
			table->setup(p_resource, p_location);
			return table;
		}
	}
	ERR_FAIL_V_MSG(Ref<EditorDataTable>(), vformat("No data table source of kind \"%s\".", p_location.kind));
}

bool EditorDataTable::can_open_automatically(const Ref<Resource> &p_resource) {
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
	for (const Location &table : find_tables(p_resource)) {
		if (table.kind == SNAME("elements") && table.row_count >= 2) {
			return true;
		}
		if (table.kind == SNAME("records")) {
			const Variant data = _get_resource_data(p_resource);
			if (RecordsDataTable::has_shared_key(table.key.get_type() == Variant::NIL ? Array(data) : Array(Dictionary(data).get(table.key, Array())))) {
				return true;
			}
		}
	}
	return false;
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
	const Callable flush = callable_mp(this, &EditorDataTable::_flush);
	if (!is_connected(CoreStringName(changed), flush)) {
		connect_changed(flush); // Before the views connect: they see the committed resource.
	}
	reload();
}

void EditorDataTable::reload() {
	issue_messages.clear();
	dirty = false;
	loading = true;
	_load();
	loading = false;
	// Again with the rows: listeners of the signals inside _set_columns() saw no rows.
	emit_signal(SNAME("columns_changed"));
	emit_changed();
}

void EditorDataTable::_flush() {
	if (dirty && !loading) {
		dirty = false;
		_commit();
	}
}

void EditorDataTable::_resource_changed() {
	if (!writing && !loading) {
		reload();
	}
}

void EditorDataTable::set_hint_schema(const Ref<DataTableSchema> &p_schema) {
	hint_schema = p_schema;
	if (resource.is_valid()) {
		reload();
	}
}

Ref<DataTableColumn> EditorDataTable::_make_field(const StringName &p_name, Variant::Type p_type) const {
	Ref<DataTableColumn> field;
	field.instantiate();
	field->set_column_name(p_name);
	field->set_value_type(p_type);
	const Ref<DataTableColumn> hint = hint_schema.is_valid() ? hint_schema->get_column(p_name) : Ref<DataTableColumn>();
	if (hint.is_valid()) {
		field->set_value_type(hint->get_value_type());
		field->set_hint(hint->get_hint());
		field->set_hint_string(hint->get_hint_string());
		field->set_required(hint->is_required());
	}
	return field;
}

void EditorDataTable::_set_columns(const TypedArray<DataTableColumn> &p_fields) {
	Ref<DataTableSchema> own;
	own.instantiate();
	own->set_columns(p_fields);
	set_schema(own);
}

void EditorDataTable::_commit_data(const Variant &p_data) {
	writing = true;
	if (JSON *json = Object::cast_to<JSON>(resource.ptr())) {
		json->set_data(p_data);
		json->emit_changed(); // JSON.set_data() does not emit it.
	} else if (TextDataFormat *format = Object::cast_to<TextDataFormat>(resource.ptr())) {
		format->set_data(p_data);
	}
	writing = false;
}

String EditorDataTable::_get_text() const {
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

bool EditorDataTable::_set_text(const String &p_text) {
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
	emit_signal(SNAME("cells_changed"), 0, 0, get_row_count(), get_column_count());
}
