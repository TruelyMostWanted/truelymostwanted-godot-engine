/**************************************************************************/
/*  data_schema_picker.h                                                  */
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

#include "editor/data/data_file_table.h"
#include "editor/inspector/editor_resource_picker.h"

class CreateDialog;
class EditorFileDialog;

// The schema field of the data docks (Data Table, Data Tree): an EditorResourcePicker for a DataTableSchema. Clicking
// it opens the schema in the Inspector. Its "New from This Table" builds the schema from the columns of the shown table
// (DataFileTable::create_schema()), "New from Resource Class..." from the stored properties of a Resource class, asks where to save it, lists the file in the project setting
// `filesystem/data_tables/schema_files`, and then acts as if the schema was picked (`resource_changed`), so the dock types
// the cells with it and the next open of the file finds it.
class EditorDataSchemaPicker : public EditorResourcePicker {
	GDCLASS(EditorDataSchemaPicker, EditorResourcePicker);

	enum {
		OBJ_MENU_NEW_SCHEMA = 50,
		OBJ_MENU_NEW_FROM_CLASS,
	};

	Ref<DataFileTable> table;
	String file_path;
	EditorFileDialog *dialog = nullptr;
	CreateDialog *class_dialog = nullptr;
	Ref<DataTableSchema> class_schema; // Built from a Resource class, waits for its path.

	void _resource_selected(const Ref<Resource> &p_resource, bool p_inspect);
	void _new_schema_path_selected(const String &p_path);
	void _class_selected();
	void _popup_save_dialog(const String &p_base_name);

protected:
	void _notification(int p_what);

public:
	// Lists a schema file in `filesystem/data_tables/schema_files` (once) and saves the project settings; the error of the save.
	static Error add_schema_file(const String &p_path);

	virtual void set_create_options(Object *p_menu_node) override;
	virtual bool handle_menu_selected(int p_which) override;

	// The table "New DataTableSchema" is built from and the path of its file (the file pattern of the schema).
	void set_source(const Ref<DataFileTable> &p_table, const String &p_file_path);

	EditorDataSchemaPicker();
};
