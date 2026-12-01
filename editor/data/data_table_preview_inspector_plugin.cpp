/**************************************************************************/
/*  data_table_preview_inspector_plugin.cpp                               */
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

#include "data_table_preview_inspector_plugin.h"

#include "core/core_string_names.h"
#include "core/io/csv_format.h"
#include "core/io/data_table_codec.h"
#include "core/io/data_table_column.h"
#include "core/io/ini_format.h"
#include "core/io/json.h"
#include "core/io/text_data_format.h"
#include "core/io/xml_format.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "editor/editor_string_names.h"
#include "editor/gui/editor_data_table_grid.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/label.h"
#include "scene/scene_string_names.h"

// A list of records: at least one element, every element a Dictionary. Reads the type of the elements only.
static bool _is_record_list(const Array &p_array) {
	if (p_array.is_empty()) {
		return false;
	}
	for (const Variant &element : p_array) {
		if (element.get_type() != Variant::DICTIONARY) {
			return false;
		}
	}
	return true;
}

static bool _is_record_container(const Variant &p_value) {
	if (p_value.get_type() == Variant::ARRAY) {
		return _is_record_list(p_value);
	}
	return p_value.get_type() == Variant::DICTIONARY && DataTableRecords::is_record_map(p_value);
}

static void _set_shape(const Variant &p_records, const String &p_name, DataTablePreview::Shape &r_shape) {
	r_shape.records = p_records;
	r_shape.name = p_name;
	r_shape.row_count = p_records.get_type() == Variant::ARRAY ? Array(p_records).size() : Dictionary(p_records).size();
	r_shape.keyed = p_records.get_type() == Variant::DICTIONARY;
}

bool DataTablePreview::find_records(const Variant &p_data, Shape &r_shape) {
	if (p_data.get_type() == Variant::ARRAY) {
		if (!_is_record_list(p_data)) {
			return false;
		}
		_set_shape(p_data, String(), r_shape);
		return true;
	}
	if (p_data.get_type() != Variant::DICTIONARY) {
		return false;
	}
	// The rules of DataTableRecords::read(): the only key of the document, else the document as a dictionary of records.
	const Dictionary document = p_data;
	if (document.size() == 1) {
		const Variant key = document.get_key_at_index(0);
		const Variant value = document.get_value_at_index(0);
		if (_is_record_container(value)) {
			_set_shape(value, String(key), r_shape);
			return true;
		}
	}
	if (DataTableRecords::is_record_map(document)) {
		_set_shape(document, String(), r_shape);
		return true;
	}
	// A document with other content next to its tables: the first table at the root.
	int examined = 0;
	for (const KeyValue<Variant, Variant> &entry : document) {
		if (examined++ >= MAX_ROOT_KEYS) {
			break;
		}
		if (_is_record_container(entry.value)) {
			_set_shape(entry.value, String(entry.key), r_shape);
			return true;
		}
	}
	return false;
}

// The first `p_count` records as a list; the records of a dictionary get their key as the first field `Key`.
static Array _take_records(const Variant &p_records, int p_count) {
	if (p_records.get_type() == Variant::ARRAY) {
		return Array(p_records).slice(0, p_count);
	}
	Array taken;
	for (const KeyValue<Variant, Variant> &entry : Dictionary(p_records)) {
		if (taken.size() >= p_count) {
			break;
		}
		Dictionary record;
		record[DataTableCodecContext::KEY_COLUMN] = entry.key;
		record.merge(entry.value, true);
		taken.push_back(record);
	}
	return taken;
}

// A float column whose cells are all whole numbers is an int column (the rule of the Data Table dock for JSON).
static void _whole_numbers(const Ref<DataTable> &p_table) {
	for (int column = 0; column < p_table->get_column_count(); column++) {
		if (p_table->get_column_type(column) != Variant::FLOAT) {
			continue;
		}
		bool whole = true;
		for (int row = 0; row < p_table->get_row_count() && whole; row++) {
			const double number = p_table->has_cell(row, column) ? double(p_table->get_cell(row, column)) : 0.0;
			whole = Math::is_finite(number) && number == Math::floor(number) && Math::abs(number) < 9007199254740992.0;
		}
		if (whole) {
			p_table->set_column_type(column, Variant::INT);
		}
	}
}

Ref<DataTable> DataTablePreview::create_table(const Shape &p_shape, bool p_json) {
	const Array records = _take_records(p_shape.records, SCAN_ROWS);
	Ref<DataTable> table = DataTable::create_from_records(records);
	if (p_json) {
		_whole_numbers(table);
	}
	if (table->get_row_count() > PREVIEW_ROWS) {
		table->remove_rows(PREVIEW_ROWS, table->get_row_count() - PREVIEW_ROWS);
	}
	return table;
}

String DataTablePreview::get_summary_text(const Shape &p_shape, int p_column_count) {
	const String rows = vformat(TTRN("%s row", "%s rows", p_shape.row_count), DataTableGrid::format_count(p_shape.row_count));
	const String columns = vformat(TTRN("%s column", "%s columns", p_column_count), DataTableGrid::format_count(p_column_count));
	const String text = vformat(U"%s × %s", rows, columns);
	return p_shape.name.is_empty() ? text : vformat(TTR("%s: %s"), p_shape.name, text);
}

bool DataTablePreview::can_preview(const Object *p_object) {
	if (Object::cast_to<JSON>(p_object)) {
		return true;
	}
	// CSV, INI and XML have their own views (a CSV is a table already, INI and XML are not lists of records).
	return Object::cast_to<TextDataFormat>(p_object) && !Object::cast_to<CSV>(p_object) && !Object::cast_to<INI>(p_object) && !Object::cast_to<XML>(p_object);
}

Variant DataTablePreview::get_data(const Object *p_object) {
	if (const JSON *json = Object::cast_to<JSON>(p_object)) {
		return json->get_data();
	}
	if (const TextDataFormat *format = Object::cast_to<TextDataFormat>(p_object)) {
		return format->get_data();
	}
	return Variant();
}

void DataTablePreview::_queue_update() {
	// Once after a burst of changes (the text editor parses the file again while typing).
	if (!update_queued) {
		update_queued = true;
		callable_mp(this, &DataTablePreview::_update).call_deferred();
	}
}

void DataTablePreview::_update() {
	update_queued = false;
	Shape shape;
	if (!find_records(get_data(resource.ptr()), shape)) {
		hide();
		return;
	}
	const Ref<DataTable> table = create_table(shape, Object::cast_to<JSON>(resource.ptr()) != nullptr);
	if (table->get_column_count() == 0) {
		hide();
		return;
	}
	summary_label->set_text(get_summary_text(shape, table->get_column_count()));
	grid->set_table(table);
	hint_label->set_text(shape.row_count > PREVIEW_ROWS ? vformat(TTR("The first %d rows. This preview is read-only: open the file in the Data Table dock to edit it."), PREVIEW_ROWS) : TTR("This preview is read-only: open the file in the Data Table dock to edit it."));
	show();
	callable_mp(this, &DataTablePreview::_update_size).call_deferred();
}

void DataTablePreview::_update_size() {
	const Ref<DataTable> table = grid->get_table();
	if (table.is_null() || table->get_column_count() == 0) {
		return;
	}
	// The title, the panel and one row; the other rows are as high as the distance of the first two.
	float height = grid->get_minimum_size().y;
	if (table->get_row_count() > 1) {
		height += (table->get_row_count() - 1) * (grid->get_cell_rect(1, 0).position.y - grid->get_cell_rect(0, 0).position.y);
	}
	grid->set_custom_minimum_size(Size2(0, height));
}

void DataTablePreview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			resource->connect(CoreStringName(changed), callable_mp(this, &DataTablePreview::_queue_update));
		} break;

		case NOTIFICATION_EXIT_TREE: {
			resource->disconnect(CoreStringName(changed), callable_mp(this, &DataTablePreview::_queue_update));
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			hint_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor)));
			callable_mp(this, &DataTablePreview::_update_size).call_deferred();
		} break;
	}
}

DataTablePreview::DataTablePreview(const Ref<Resource> &p_resource) {
	resource = p_resource;

	summary_label = memnew(Label);
	summary_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	summary_label->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	add_child(summary_label);

	// Read-only: no editing, sorting or selection, only column widths.
	grid = memnew(EditorDataTableGrid);
	grid->set_editable(false);
	grid->set_sortable(false);
	grid->set_select_mode(DataTableGrid::SELECTION_KIND_NONE);
	add_child(grid);

	hint_label = memnew(Label);
	hint_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	hint_label->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
	add_child(hint_label);

	_update();
}

// DataTablePreviewInspectorPlugin

bool DataTablePreviewInspectorPlugin::can_handle(Object *p_object) {
	return DataTablePreview::can_preview(p_object);
}

void DataTablePreviewInspectorPlugin::parse_begin(Object *p_object) {
	// Hides itself when the data is no table.
	add_custom_control(memnew(DataTablePreview(Ref<Resource>(Object::cast_to<Resource>(p_object)))));
}
