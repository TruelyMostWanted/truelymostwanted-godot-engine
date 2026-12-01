/**************************************************************************/
/*  data_schema_picker.cpp                                                */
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

#include "data_schema_picker.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/popup_menu.h"

Error EditorDataSchemaPicker::add_schema_file(const String &p_path) {
	PackedStringArray schema_files = GLOBAL_GET("filesystem/data/schema_files");
	if (schema_files.has(p_path)) {
		return OK;
	}
	schema_files.push_back(p_path);
	ProjectSettings::get_singleton()->set_setting("filesystem/data/schema_files", schema_files);
	return ProjectSettings::get_singleton()->save();
}

void EditorDataSchemaPicker::_resource_selected(const Ref<Resource> &p_resource, bool p_inspect) {
	if (p_resource.is_valid()) {
		EditorNode::get_singleton()->edit_resource(p_resource);
	}
}

void EditorDataSchemaPicker::_new_schema_path_selected(const String &p_path) {
	if (table.is_null()) {
		return;
	}
	const Ref<DataTableSchema> schema = table->create_schema(file_path);
	EditorNode::get_singleton()->save_resource_in_path(schema, p_path);
	if (schema->get_path() != p_path) {
		return; // The editor showed why it could not be saved.
	}
	if (add_schema_file(p_path) != OK) {
		EditorToaster::get_singleton()->popup_str(TTR("The schema is saved, but the project settings could not be written: add it to filesystem/data/schema_files by hand."), EditorToaster::SEVERITY_WARNING);
	}
	set_edited_resource(schema);
	emit_signal(SNAME("resource_changed"), schema);
	EditorNode::get_singleton()->edit_resource(schema);
}

void EditorDataSchemaPicker::_notification(int p_what) {
	if (p_what == NOTIFICATION_POSTINITIALIZE) {
		// Not in the constructor: the signals of the class are known after it.
		connect("resource_selected", callable_mp(this, &EditorDataSchemaPicker::_resource_selected));
	}
}

void EditorDataSchemaPicker::set_create_options(Object *p_menu_node) {
	PopupMenu *menu = Object::cast_to<PopupMenu>(p_menu_node);
	if (!menu) {
		return;
	}
	menu->add_icon_item(EditorNode::get_singleton()->get_class_icon("DataTableSchema"), TTR("New DataTableSchema"), OBJ_MENU_NEW_SCHEMA);
	menu->set_item_tooltip(-1, TTR("Builds a schema from the columns of the shown table, saves it, and lists it for this file in the project setting \"filesystem/data/schema_files\"."));
	menu->set_item_disabled(-1, table.is_null());
	menu->add_separator();
}

bool EditorDataSchemaPicker::handle_menu_selected(int p_which) {
	if (p_which != OBJ_MENU_NEW_SCHEMA) {
		return false;
	}
	const String directory = file_path.get_base_dir();
	dialog->set_current_dir(directory.is_empty() ? "res://" : directory);
	dialog->set_current_file(file_path.get_file().get_basename() + "_schema.tres");
	dialog->popup_file_dialog();
	return true;
}

void EditorDataSchemaPicker::set_source(const Ref<DataFileTable> &p_table, const String &p_file_path) {
	table = p_table;
	file_path = p_file_path;
}

EditorDataSchemaPicker::EditorDataSchemaPicker() {
	set_base_type("DataTableSchema");
	set_custom_minimum_size(Size2(200, 0) * EDSCALE);
	set_tooltip_text(TTR("Schema: types the cells and checks them. Click it to open the schema in the Inspector. Found by the schema's file patterns in the project setting \"filesystem/data/schema_files\"; use New DataTableSchema to make one from this table."));

	dialog = memnew(EditorFileDialog);
	dialog->set_title(TTR("New DataTableSchema"));
	dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	dialog->clear_filters();
	dialog->add_filter("*.tres", TTR("Text Resource"));
	dialog->add_filter("*.res", TTR("Binary Resource"));
	dialog->connect("file_selected", callable_mp(this, &EditorDataSchemaPicker::_new_schema_path_selected));
	add_child(dialog);
}
