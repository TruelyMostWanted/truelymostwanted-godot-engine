/**************************************************************************/
/*  large_text_dock.h                                                     */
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

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/message_queue.h"
#include "core/object/undo_redo.h"
#include "core/os/os.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/file_data_table.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/button.h"
#include "scene/gui/line_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

// The Tables dock with a CSV or JSON file above a limit of 1 MiB, opened by its path as the editor does (#919). The columns are
// id, name, price; the price falls with the rows.
struct LargeTextDock {
	static constexpr int ROWS = 25000;

	String path;
	String limit;
	Variant old_limit;
	UndoRedo *undo_redo = nullptr;
	FileDataTablesDock *dock = nullptr;

	static void flush() { MessageQueue::get_singleton()->flush(); }

	// The file line by line. A CSV has the spelling `007` and needless quotes, which a save must keep.
	static Vector<String> make_lines(bool p_json) {
		Vector<String> lines;
		lines.push_back(p_json ? "[" : "id,name,price");
		for (int i = 0; i < ROWS; i++) {
			const String name = vformat("Item %d of the large table in the shop", i);
			if (p_json) {
				lines.push_back(vformat("  {\"id\": %d, \"name\":\"%s\",  \"price\": %d}%s", i, name, ROWS - i, i < ROWS - 1 ? "," : ""));
			} else {
				lines.push_back(vformat(i % 2 ? "%d,\"%s\",00%d" : "%d,%s,%d", i, name, ROWS - i));
			}
		}
		if (p_json) {
			lines.push_back("]");
		}
		return lines;
	}

	explicit LargeTextDock(const String &p_name, const String &p_text) {
		path = TestUtils::get_temp_path(p_name);
		write(p_text);
		limit = EditorDataDocument::get_max_file_size_setting(p_name.get_extension());
		old_limit = EditorSettings::get_singleton()->get_setting(limit);
		EditorSettings::get_singleton()->set_setting(limit, 1);
		REQUIRE(EditorDataDocument::is_above_document_limit(path));
		undo_redo = memnew(UndoRedo);
		EditorDataDocument::test_undo_redo = undo_redo;
		dock = memnew(FileDataTablesDock);
		SceneTree::get_singleton()->get_root()->add_child(dock);
		open();
	}
	~LargeTextDock() {
		memdelete(dock);
		flush();
		if (EditorCommandPalette::get_singleton()) {
			memdelete(EditorCommandPalette::get_singleton()); // Made by the dock shortcut.
		}
		EditorDataDocument::test_undo_redo = nullptr;
		memdelete(undo_redo);
		EditorSettings::get_singleton()->set_setting(limit, old_limit);
		DirAccess::remove_absolute(path);
	}

	void write(const String &p_text) const {
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(p_text);
	}
	void open() const {
		Ref<Resource> file;
		file.instantiate();
		file->set_path_cache(path);
		dock->show_opened_elsewhere(file);
		flush();
	}
	Ref<DataTableView> view() const { return dock->get_shown_table().is_valid() ? dock->get_shown_table()->get_view() : Ref<DataTableView>(); }
	Ref<DataTable> table() const { return view()->get_table(); }
	// Until the running count, sort or filter ends.
	void finish() const {
		for (int i = 0; i < 20000 && view()->is_loading(); i++) {
			OS::get_singleton()->delay_usec(1000);
			view()->step();
			flush();
		}
		REQUIRE_FALSE(view()->is_loading());
		flush();
	}
	void save() const {
		dock->save_binary_files();
		while (!dock->work_jobs(100000)) {
		}
		flush();
	}
	Node *find(const String &p_class, const String &p_text) const {
		const TypedArray<Node> nodes = dock->find_children("*", p_class, true, false);
		for (int i = 0; i < nodes.size(); i++) {
			const Button *button = Object::cast_to<Button>(nodes[i]);
			const LineEdit *edit = Object::cast_to<LineEdit>(nodes[i]);
			if ((button && button->get_tooltip_text().begins_with(p_text)) || (edit && edit->get_placeholder() == p_text)) {
				return Object::cast_to<Node>(nodes[i]);
			}
		}
		return nullptr;
	}
	Button *button(const String &p_tooltip) const { return Object::cast_to<Button>(find("Button", p_tooltip)); }
	void press(const String &p_tooltip) const {
		Button *found = button(p_tooltip);
		REQUIRE(found);
		REQUIRE_FALSE(found->is_disabled());
		found->emit_signal(SceneStringName(pressed));
		flush();
	}
	void press(FileDataTablesDock::Tool p_tool) const {
		REQUIRE_FALSE(dock->get_tool_button(p_tool)->is_disabled());
		dock->get_tool_button(p_tool)->emit_signal(SceneStringName(pressed));
		flush();
	}
	void filter_rows(const String &p_text) const {
		LineEdit *filter = Object::cast_to<LineEdit>(find("LineEdit", "Filter the whole file"));
		REQUIRE(filter);
		filter->set_text(p_text);
		filter->emit_signal(SceneStringName(text_submitted), p_text);
		flush();
	}
	void edit_cell(int p_row, int p_column, const Variant &p_value) const {
		dock->get_grid()->emit_signal(SNAME("cell_edited"), p_row, p_column, p_value);
		flush();
	}
};

#endif // TOOLS_ENABLED
