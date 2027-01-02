/**************************************************************************/
/*  file_data_inspector_plugin.cpp                                        */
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

#include "file_data_inspector_plugin.h"

#include "core/io/file_access.h"
#include "core/io/text_file.h"
#include "core/templates/pair.h"
#include "editor/data/data_serialize_backend.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/panel_container.h"
#include "scene/scene_string_names.h"

String FileDataInspectorPlugin::format_size(int64_t p_bytes) {
	if (p_bytes < 1024) {
		return vformat(TTR("%d B"), p_bytes);
	}
	if (p_bytes < 1024 * 1024) {
		return vformat(TTR("%d KiB"), p_bytes / 1024);
	}
	return vformat(TTR("%s MiB"), String::num(p_bytes / (1024.0 * 1024.0), 1));
}

// The lists of a value: an Array, or the Arrays among the values of a Dictionary.
// The lists of records, also below nested objects (XML elements, YAML and TOML sections); `r_values` counts the plain values
// of a file without a list.
static void _collect_lists(const Variant &p_value, Vector<Array> &r_lists, int &r_values, int p_depth = 0) {
	if (p_value.get_type() == Variant::ARRAY) {
		r_lists.push_back(p_value);
	} else if (p_value.get_type() == Variant::DICTIONARY && p_depth < 16) {
		const Dictionary dictionary = p_value;
		for (const Variant &key : dictionary.get_key_list()) {
			_collect_lists(dictionary[key], r_lists, r_values, p_depth + 1);
		}
	} else if (p_value.get_type() != Variant::DICTIONARY) {
		r_values++;
	}
}

FileDataInspectorPlugin::Summary FileDataInspectorPlugin::summarize(const String &p_path, const String &p_unsaved_text, bool p_unsaved) {
	Summary summary;
	summary.file_name = p_path.get_file();
	const Ref<EditorDataFormat> format = EditorDataFormats::get_singleton() ? EditorDataFormats::get_singleton()->get_format_for_file(p_path) : Ref<EditorDataFormat>();
	summary.format = format.is_valid() && p_path.get_extension().to_lower() != "tsv" ? format->get_format_name() : p_path.get_extension().to_upper();
	const int64_t bytes = FileAccess::exists(p_path) ? int64_t(FileAccess::get_size(p_path)) : int64_t(p_unsaved_text.utf8().length());
	summary.size = format_size(bytes);
	const String layout = p_path.get_basename() + "_data_layout." + p_path.get_extension();
	if (FileAccess::exists(layout)) {
		summary.layout = layout.get_file();
	}
	// The content through the serializer of the format, as Deserialize From reads it (the base EditorDataFormat has no reader).
	const DataSerializeBackend::Format *serializer = nullptr;
	const String extension = p_path.get_extension().to_lower();
	for (const DataSerializeBackend::Format &candidate : DataSerializeBackend::get_formats()) {
		if (extension == candidate.ending || (candidate.name == "YAML" && extension == "yml")) {
			serializer = &candidate;
			break;
		}
	}
	const String limit_format = EditorDataDocument::get_limit_format_of_path(p_path);
	if (bytes > EditorDataDocument::get_max_file_size(limit_format)) {
		summary.content = TTR("Too large for a preview.") + " " + EditorDataDocument::get_too_large_hint(limit_format, bytes); // Not read: it would block the editor.
		return summary;
	}
	if (!p_unsaved && EditorDataDocument::is_not_utf8(p_path)) {
		summary.content = vformat(TTR("\"%s\" is not valid UTF-8."), p_path); // Said once, not for every wrong byte.
		return summary;
	}
	Ref<Resource> options = serializer ? DataSerializeBackend::create_options(*serializer) : Ref<Resource>();
	if (serializer && serializer->name == "TOON") {
		DataSerializeBackend::set_field(options, "check_counts", true); // As the script editor and the docks (#3191).
	}
	Ref<DataResult> result;
	if (serializer && p_unsaved) {
		result = DataSerializeBackend::read_plain_text(*serializer, p_unsaved_text, options);
	} else if (serializer) {
		result = DataSerializeBackend::read_plain(*serializer, p_path, options);
	} else if (format.is_valid()) {
		result = format->read_file(p_path);
	} else {
		return summary;
	}
	if (result.is_null() || !result->is_ok()) {
		summary.content = result.is_valid() ? result->get_error_message() : String();
		return summary;
	}
	summary.ok = true;
	Vector<Array> lists;
	int values = 0;
	_collect_lists(result->get_value(), lists, values);
	int records = 0;
	for (const Array &list : lists) {
		records += list.size();
	}
	summary.record_count = records;
	// Short, so the Inspector does not cut it: `3 records`, `2 lists · 5 records`, `4 values` (#879).
	if (lists.is_empty()) {
		summary.content = vformat(TTRN("%d value", "%d values", values), values);
	} else {
		summary.content = vformat(TTRN("%d record", "%d records", records), records);
		if (lists.size() > 1) {
			summary.content = vformat(TTRN("%d list", "%d lists", lists.size()), lists.size()) + String(U" · ") + summary.content;
		}
	}
	if (lists.is_empty() || lists[0].is_empty() || lists[0][0].get_type() != Variant::DICTIONARY) {
		return summary;
	}
	const Array first = lists[0];
	const LocalVector<Variant> keys = Dictionary(first[0]).get_key_list();
	for (uint32_t i = 0; i < keys.size() && i < uint32_t(PREVIEW_COLUMNS); i++) {
		summary.columns.push_back(String(keys[i]));
	}
	for (int row = 0; row < first.size() && row < PREVIEW_RECORDS; row++) {
		PackedStringArray cells;
		const Dictionary record = first[row].get_type() == Variant::DICTIONARY ? Dictionary(first[row]) : Dictionary();
		for (int column = 0; column < summary.columns.size(); column++) {
			const Variant value = record.get(summary.columns[column], Variant());
			const String own_text = format.is_valid() && record.has(summary.columns[column]) ? format->get_cell_text(value) : String(); // `Fire(5)`.
			cells.push_back(own_text.is_empty() && value.get_type() != Variant::NIL ? String(value) : own_text);
			if (value.get_type() == Variant::INT || value.get_type() == Variant::FLOAT) {
				summary.numbers[column] = true;
			}
		}
		summary.rows.push_back(cells);
	}
	return summary;
}

static Label *_make_label(const String &p_text, const StringName &p_variation, bool p_right = false) {
	Label *label = memnew(Label);
	label->set_text(p_text);
	label->set_theme_type_variation(p_variation);
	label->set_horizontal_alignment(p_right ? HORIZONTAL_ALIGNMENT_RIGHT : HORIZONTAL_ALIGNMENT_LEFT);
	label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	return label;
}

static PanelContainer *_make_cell(Control *p_child, const StringName &p_variation) {
	PanelContainer *cell = memnew(PanelContainer);
	cell->set_theme_type_variation(p_variation);
	cell->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	cell->add_child(p_child);
	return cell;
}

Control *FileDataInspectorPlugin::create_preview(const Summary &p_summary) {
	PanelContainer *card = memnew(PanelContainer);
	card->set_theme_type_variation(SNAME("FileDataCard"));
	card->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	VBoxContainer *column = memnew(VBoxContainer);
	column->set_theme_type_variation(SNAME("FileDataStack"));
	card->add_child(column);

	// The rows Format, Size, Content, DataLayout: label 120 wide, value, a line below each.
	const Pair<String, String> rows[] = {
		{ TTR("Format"), p_summary.format },
		{ TTR("Size"), p_summary.size },
		{ TTR("Content"), p_summary.content },
		{ TTR("DataLayout"), p_summary.layout },
	};
	for (const Pair<String, String> &row : rows) {
		if (row.second.is_empty() && row.first == TTR("DataLayout")) {
			continue; // No layout file next to the data file.
		}
		PanelContainer *line = memnew(PanelContainer);
		line->set_theme_type_variation(SNAME("FileDataRowLine"));
		HBoxContainer *line_box = memnew(HBoxContainer);
		line->add_child(line_box);
		Label *name = _make_label(row.first, SNAME("FileDataHeadLabel"));
		name->set_h_size_flags(Control::SIZE_FILL);
		name->set_custom_minimum_size(Size2(90 * EDSCALE, 0));
		line_box->add_child(name);
		// One line as drawn (`inspector-data-preview.png`); a narrow Inspector cuts it and the tooltip has it whole.
		Label *value = _make_label(row.second, SNAME("FileDataLabel"));
		value->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		value->set_tooltip_text(row.second);
		value->set_mouse_filter(Control::MOUSE_FILTER_PASS);
		line_box->add_child(value);
		column->add_child(line);
	}

	if (p_summary.ok && !p_summary.columns.is_empty()) {
		MarginContainer *margin = memnew(MarginContainer);
		margin->set_theme_type_variation(SNAME("FileDataCardMargin"));
		column->add_child(margin);
		VBoxContainer *table_box = memnew(VBoxContainer);
		margin->add_child(table_box);
		GridContainer *grid = memnew(GridContainer);
		grid->set_columns(p_summary.columns.size() + 1);
		grid->set_theme_type_variation(SNAME("FileDataCellGrid"));
		table_box->add_child(grid);
		grid->add_child(_make_cell(_make_label(String(), SNAME("FileDataFaintLabel")), SNAME("FileDataHeaderCell")));
		for (const String &name : p_summary.columns) {
			grid->add_child(_make_cell(_make_label(name, SNAME("FileDataHeadLabel")), SNAME("FileDataHeaderCell")));
		}
		for (int row = 0; row < p_summary.rows.size(); row++) {
			const StringName fill = row % 2 == 1 ? SNAME("FileDataAltCell") : SNAME("FileDataCell");
			grid->add_child(_make_cell(_make_label(itos(row + 1), SNAME("FileDataFaintLabel"), true), SNAME("FileDataHeaderCell")));
			for (int c = 0; c < p_summary.columns.size(); c++) {
				grid->add_child(_make_cell(_make_label(p_summary.rows[row][c], SNAME("FileDataLabel"), p_summary.numbers[c]), fill));
			}
		}
		Label *note = _make_label(vformat(TTR("First %d of %d records. Read-only."), p_summary.rows.size(), p_summary.record_count), SNAME("FileDataSmallDimLabel"));
		table_box->add_child(note);
	}
	return card;
}

bool FileDataInspectorPlugin::can_handle(Object *p_object) {
	return EditorDataDocument::is_text_resource(p_object) && EditorDataDocument::is_supported(Ref<Resource>(Object::cast_to<Resource>(p_object)));
}

void FileDataInspectorPlugin::parse_begin(Object *p_object) {
	const Resource *resource = Object::cast_to<Resource>(p_object);
	ERR_FAIL_NULL(resource);
	// A dock or the Script tab holds unsaved edits: the preview shows the text of the document, not the disk (#871).
	const Ref<EditorDataDocument> document = EditorDataDocument::find(Ref<Resource>(const_cast<Resource *>(resource)));
	const bool unsaved = document.is_valid() && document->is_unsaved();
	if (EditorDataFormats::get_singleton()->get_format_for_file(resource->get_path()).is_null()) {
		// Inside a scene, or not saved yet: no file with an ending, so the text of the resource under the ending of its class.
		const PackedStringArray endings = EditorDataDocument::get_format_of(Ref<Resource>(const_cast<Resource *>(resource)))->get_file_endings();
		add_custom_control(create_preview(summarize("data." + endings[0], EditorDataDocument::get_text_of(resource), true)));
		return;
	}
	add_custom_control(create_preview(summarize(resource->get_path(), unsaved ? document->get_text() : String(), unsaved)));
}
