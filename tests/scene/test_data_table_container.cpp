/**************************************************************************/
/*  test_data_table_container.cpp                                         */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_data_table_container)

#ifndef ADVANCED_GUI_DISABLED

#include "core/config/project_settings.h"
#include "core/io/data_layout_column.h"
#include "core/io/data_table.h"
#include "core/io/data_table_view.h"
#include "core/io/file_access.h"
#include "core/object/message_queue.h"
#include "core/object/undo_redo.h"
#include "core/os/os.h"
#include "core/string/translation_server.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_container.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/display_server_mock.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv.

namespace TestDataTableContainer {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

// name (String), hp (int); hp 40, 55, 30.
static Ref<DataTable> make_table() {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("name", Variant::STRING);
	table->add_column("hp", Variant::INT);
	const char *names[] = { "Archer", "Knight", "Mage" };
	const int hp[] = { 40, 55, 30 };
	for (int i = 0; i < 3; i++) {
		Dictionary row;
		row["name"] = names[i];
		row["hp"] = hp[i];
		table->add_row(row);
	}
	return table;
}

static DataTableContainer *make_container(const Ref<DataTable> &p_table) {
	DataTableContainer *box = memnew(DataTableContainer);
	box->set_size(Size2(600, 400));
	box->set_table(p_table);
	SceneTree::get_singleton()->get_root()->add_child(box);
	SceneTree::get_singleton()->process(0); // Sorts the children.
	return box;
}

class CustomStatusContainer : public DataTableContainer {
	String _get_status_text() const override {
		return "custom";
	}
};

TEST_CASE("[SceneTree][DataTableContainer] Removing the container prints no move_child error") {
	ErrorDetector errors;
	DataTableContainer *box = make_container(make_table());
	box->get_toolbar()->add_child(memnew(Button("Extra")));
	MessageQueue::get_singleton()->flush();
	CHECK(box->get_toolbar()->get_child(-1)->get_class() == "LineEdit");
	SceneTree::get_singleton()->get_root()->remove_child(box);
	memdelete(box);
	MessageQueue::get_singleton()->flush();
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][DataTableContainer] Layout") {
	DataTableContainer *box = make_container(make_table());
	CHECK(box->get_grid()->get_table() == box->get_table());

	SUBCASE("The parts are stacked and fill the container") {
		const Rect2 toolbar = box->get_toolbar()->get_rect();
		const Rect2 grid = box->get_grid()->get_rect();
		const Rect2 status = box->get_status_bar()->get_rect();
		CHECK(toolbar.position.y == 0);
		CHECK(grid.position.y >= toolbar.get_end().y);
		CHECK(status.position.y >= grid.get_end().y);
		CHECK(status.get_end().y == doctest::Approx(400));
		CHECK(grid.size.x == doctest::Approx(600));
	}

	SUBCASE("Hidden parts give their space to the grid") {
		const float height = box->get_grid()->get_size().y;
		box->set_toolbar_visible(false);
		box->set_search_visible(false);
		box->set_status_bar_visible(false);
		SceneTree::get_singleton()->process(0); // Sorts the children.
		CHECK(box->get_grid()->get_position().y == 0);
		CHECK(box->get_grid()->get_size().y == doctest::Approx(400));
		CHECK(box->get_grid()->get_size().y > height);
	}

	SUBCASE("Added toolbar buttons wrap instead of widening the minimum size") {
		const float width = box->get_combined_minimum_size().width;
		Button *extra = nullptr;
		for (int i = 0; i < 12; i++) {
			extra = memnew(Button("A wide toolbar button"));
			box->get_toolbar()->add_child(extra);
		}
		// Twelve buttons in a row would need twelve times the width of one.
		CHECK(box->get_combined_minimum_size().width < width + extra->get_combined_minimum_size().width * 4);
	}

	SUBCASE("The search field is the last toolbar child, also after buttons are added") {
		box->get_toolbar()->add_child(memnew(Button("Extra")));
		MessageQueue::get_singleton()->flush();
		LineEdit *search = Object::cast_to<LineEdit>(box->get_toolbar()->get_child(-1));
		CHECK(search != nullptr);
	}

	SUBCASE("The toolbar buttons follow the bit field") {
		const BitField<DataTableContainer::ToolbarButton> default_buttons = box->get_toolbar_buttons();
		CHECK(default_buttons.has_flag(DataTableContainer::TOOLBAR_ADD_ROW));
		CHECK(default_buttons.has_flag(DataTableContainer::TOOLBAR_REMOVE_ROWS));
		CHECK_FALSE(default_buttons.has_flag(DataTableContainer::TOOLBAR_UNDO));
		CHECK(Object::cast_to<Button>(box->get_toolbar()->get_child(0))->is_visible());
		CHECK_FALSE(Object::cast_to<Button>(box->get_toolbar()->get_child(2))->is_visible());
		box->set_toolbar_buttons(DataTableContainer::TOOLBAR_UNDO | DataTableContainer::TOOLBAR_REDO);
		CHECK_FALSE(Object::cast_to<Button>(box->get_toolbar()->get_child(0))->is_visible());
		CHECK(Object::cast_to<Button>(box->get_toolbar()->get_child(2))->is_visible());
	}

	SUBCASE("The internal parts are not children") {
		CHECK(box->get_child_count(false) == 0);
		CHECK(box->get_child_count(true) > 0);
	}

	memdelete(box);
}

TEST_CASE("[SceneTree][DataTableContainer] Search and status") {
	DataTableContainer *box = make_container(make_table());
	Label *status = Object::cast_to<Label>(box->get_status_bar()->get_child(0));
	CHECK(status->get_text() == "3 / 3 rows, 0 selected");

	box->get_grid()->set_filter_text("K");
	CHECK(box->get_grid()->get_shown_row_count() == 1);
	CHECK(status->get_text() == "1 / 3 rows, 0 selected");
	box->get_grid()->select_row(1);
	CHECK(status->get_text() == "1 / 3 rows, 1 selected");

	box->get_table()->add_row();
	CHECK(status->get_text().begins_with("2 / 4 rows")); // The inserted row is shown until the filter changes.

	SUBCASE("Message and empty state") {
		box->set_status_message("saved");
		Label *message = Object::cast_to<Label>(box->get_status_bar()->get_child(2));
		CHECK(message->get_text() == "saved");
		box->set_table(Ref<DataTable>());
		CHECK(status->get_text() == "0 / 0 rows, 0 selected");
		box->set_empty_text("Nothing here");
		bool found = false;
		for (int i = 0; i < box->get_child_count(true); i++) {
			Label *label = Object::cast_to<Label>(box->get_child(i, true));
			if (label && label->get_text() == "Nothing here") {
				found = true;
				CHECK(label->is_visible());
			}
		}
		CHECK(found);
	}

	memdelete(box);

	CustomStatusContainer *custom = memnew(CustomStatusContainer);
	custom->set_table(make_table());
	SceneTree::get_singleton()->get_root()->add_child(custom);
	custom->get_grid()->select_row(0);
	CHECK(Object::cast_to<Label>(custom->get_status_bar()->get_child(0))->get_text() == "custom");
	memdelete(custom);
}

TEST_CASE("[SceneTree][DataTableContainer] Rows without a history") {
	Ref<DataTable> table = make_table();
	DataTableContainer *box = make_container(table);
	SIGNAL_WATCH(box, "undo_requested");

	box->get_grid()->emit_signal("row_add_requested", 1);
	CHECK(table->get_row_count() == 4);
	box->get_grid()->emit_signal("rows_removal_requested", PackedInt32Array({ 0, 2 }));
	CHECK(table->get_row_count() == 2);
	CHECK(table->get_cell(1, 0) == Variant("Mage"));

	SIGNAL_DISCARD("undo_requested");
	Object::cast_to<Button>(box->get_toolbar()->get_child(2))->emit_signal("pressed");
	Array args;
	args.push_back(Array());
	SIGNAL_CHECK("undo_requested", args);

	SUBCASE("A dock that turns commit_edits off edits the table itself") {
		box->get_grid()->set_commit_edits(false);
		box->get_grid()->emit_signal("row_add_requested", 0);
		CHECK(table->get_row_count() == 2);
	}

	SIGNAL_UNWATCH(box, "undo_requested");
	memdelete(box);
}

TEST_CASE("[SceneTree][DataTableContainer] Undo and redo of edits") {
	Ref<DataTable> table = make_table();
	DataTableContainer *box = make_container(table);
	UndoRedo *undo_redo = memnew(UndoRedo);
	box->set_undo_redo(undo_redo);
	CHECK(box->get_undo_redo() == undo_redo);
	CHECK_FALSE(box->get_grid()->is_commit_edits());

	SUBCASE("Cell edits") {
		CHECK(box->get_grid()->edit_cell(0, 1));
		box->get_grid()->submit_cell_edit(99);
		CHECK(table->get_cell(0, 1) == Variant(99));
		CHECK(undo_redo->has_undo());
		undo_redo->undo();
		CHECK(table->get_cell(0, 1) == Variant(40));
		undo_redo->redo();
		CHECK(table->get_cell(0, 1) == Variant(99));
	}

	SUBCASE("Rows are added and removed") {
		box->get_grid()->emit_signal("row_add_requested", 1);
		CHECK(table->get_row_count() == 4);
		box->get_grid()->emit_signal("rows_removal_requested", PackedInt32Array({ 0, 2 }));
		CHECK(table->get_row_count() == 2);
		CHECK(table->get_cell(0, 0) == Variant());
		undo_redo->undo();
		CHECK(table->get_row_count() == 4);
		CHECK(table->get_cell(0, 0) == Variant("Archer"));
		CHECK(table->get_cell(2, 0) == Variant("Knight"));
		CHECK(table->get_cell(3, 0) == Variant("Mage"));
		undo_redo->undo();
		CHECK(table->get_row_count() == 3);
		undo_redo->redo();
		CHECK(table->get_row_count() == 4);
	}

	SUBCASE("Column edits") {
		CHECK(box->get_grid()->get_column_edit() != 0);
		box->get_grid()->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME | DataTableGrid::COLUMN_PERMISSION_RETYPE | DataTableGrid::COLUMN_PERMISSION_STRUCTURE);
		CHECK(box->get_grid()->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_RENAME, "title"));
		CHECK(table->get_column_name(0) == StringName("title"));
		undo_redo->undo();
		CHECK(table->get_column_name(0) == StringName("name"));

		CHECK(box->get_grid()->apply_column_edit(1, DataTableGrid::COLUMN_ACTION_RETYPE, int(Variant::STRING)));
		CHECK(table->get_column_type(1) == Variant::STRING);
		undo_redo->undo();
		CHECK(table->get_column_type(1) == Variant::INT);
		CHECK(table->get_cell(1, 1) == Variant(55));

		CHECK(box->get_grid()->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_REMOVE));
		CHECK(table->get_column_count() == 1);
		undo_redo->undo();
		CHECK(table->get_column_count() == 2);
		CHECK(table->get_column_name(0) == StringName("name"));
		CHECK(table->get_cell(2, 0) == Variant("Mage"));

		Dictionary column;
		column["name"] = "mana";
		column["type"] = int(Variant::INT);
		CHECK(box->get_grid()->apply_column_edit(2, DataTableGrid::COLUMN_ACTION_INSERT, column));
		CHECK(table->get_column_count() == 3);
		undo_redo->undo();
		CHECK(table->get_column_count() == 2);
	}

	SUBCASE("The history buttons follow the history") {
		Button *undo_button = Object::cast_to<Button>(box->get_toolbar()->get_child(2));
		CHECK(undo_button->is_disabled());
		box->get_grid()->emit_signal("row_add_requested", 0);
		CHECK_FALSE(undo_button->is_disabled());
	}

	SUBCASE("Removing the history gives commit_edits back") {
		box->set_undo_redo(nullptr);
		CHECK(box->get_grid()->is_commit_edits());
	}

	SUBCASE("Column settings survive retype and removal") {
		box->get_grid()->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RETYPE | DataTableGrid::COLUMN_PERMISSION_STRUCTURE);
		const Ref<DataLayoutColumn> hp = Array(table->get_columns())[1];
		hp->set_kind(DataLayoutColumn::KIND_ENUM);
		hp->set_enum_names(PackedStringArray({ "A", "B" }));
		ERR_PRINT_OFF; // The enum does not fit a text column: the kind is ignored with a warning.
		CHECK(box->get_grid()->apply_column_edit(1, DataTableGrid::COLUMN_ACTION_RETYPE, int(Variant::STRING)));
		undo_redo->undo();
		ERR_PRINT_ON;
		CHECK(table->get_column_type(1) == Variant::INT);
		CHECK(table->get_cell(0, 1) == Variant(40));
		const Ref<DataLayoutColumn> after_retype = Array(table->get_columns())[1];
		CHECK(after_retype->get_kind() == DataLayoutColumn::KIND_ENUM);
		CHECK(after_retype->get_enum_names() == PackedStringArray({ "A", "B" }));

		CHECK(box->get_grid()->apply_column_edit(1, DataTableGrid::COLUMN_ACTION_REMOVE));
		CHECK(table->get_column_count() == 1);
		undo_redo->undo();
		CHECK(table->get_column_count() == 2);
		const Ref<DataLayoutColumn> restored = Array(table->get_columns())[1];
		CHECK(restored->get_kind() == DataLayoutColumn::KIND_ENUM);
		CHECK(restored->get_enum_names() == PackedStringArray({ "A", "B" }));
		CHECK(table->get_cell(1, 1) == Variant(55));
	}

	SUBCASE("Pasted cells are undone") {
		box->get_grid()->emit_signal("cells_pasted", PackedInt32Array({ 0, 1 }), PackedInt32Array({ 1, 1 }), Array({ 1, 2 }));
		CHECK(table->get_cell(0, 1) == Variant(1));
		CHECK(table->get_cell(1, 1) == Variant(2));
		undo_redo->undo();
		CHECK(table->get_cell(0, 1) == Variant(40));
		CHECK(table->get_cell(1, 1) == Variant(55));
	}

	SUBCASE("Duplicate row indices remove a row once") {
		box->get_grid()->emit_signal("rows_removal_requested", PackedInt32Array({ 1, 1 }));
		CHECK(table->get_row_count() == 2);
	}

	SUBCASE("A new table clears the history") {
		box->get_grid()->emit_signal("row_add_requested", 0);
		CHECK(undo_redo->has_undo());
		box->set_table(make_table());
		CHECK_FALSE(undo_redo->has_undo());
	}

	SUBCASE("A history freed first does not leave the grid read-only") {
		memdelete(undo_redo);
		undo_redo = nullptr;
		CHECK(box->get_undo_redo() == nullptr);
		box->get_grid()->emit_signal("cell_edited", 0, 1, 77);
		CHECK(box->get_grid()->is_commit_edits());
		CHECK(table->get_cell(0, 1) == Variant(77));
		box->get_grid()->emit_signal("row_add_requested", 0);
		CHECK(table->get_row_count() == 4);
	}

	memdelete(box);
	if (undo_redo) {
		memdelete(undo_redo);
	}
}

static Ref<DataTable> make_rows_table(int p_rows) {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("name", Variant::STRING);
	TypedArray<Dictionary> rows;
	for (int i = 0; i < p_rows; i++) {
		Dictionary row;
		row["name"] = "Row " + itos(i);
		rows.push_back(row);
	}
	table->add_rows(rows);
	return table;
}

TEST_CASE("[DataTableContainer] Page count math") {
	CHECK(DataTableContainer::calculate_page_count(0, 100) == 1);
	CHECK(DataTableContainer::calculate_page_count(1, 100) == 1);
	CHECK(DataTableContainer::calculate_page_count(100, 100) == 1);
	CHECK(DataTableContainer::calculate_page_count(101, 100) == 2);
	CHECK(DataTableContainer::calculate_page_count(100000, 1000) == 100);
	CHECK(DataTableContainer::calculate_page_count(100000, 0) == 1);
	CHECK(DataTableContainer::calculate_page_count(2147483647, 1) == 2147483647);
}

TEST_CASE("[SceneTree][DataTableContainer] Paging bar and page size") {
	TranslationServer *translation_server = TranslationServer::get_singleton();
	const String old_locale = translation_server->get_locale();
	translation_server->set_locale("en"); // The numbers are grouped for the locale.
	DataTableContainer *box = make_container(make_rows_table(250));
	DataTableGrid *grid = box->get_grid();
	CHECK(box->get_page_size() == 100); // The default, for every table size.
	CHECK(grid->get_row_limit() == 100);
	CHECK(box->get_page_count() == 3);

	SUBCASE("A page size cuts the grid to pages and keeps the table whole") {
		box->set_page_size(100);
		CHECK(grid->get_row_limit() == 100);
		CHECK(box->get_page_count() == 3);
		box->set_page(2);
		CHECK(grid->get_row_offset() == 200);
		CHECK(box->get_page() == 2);
		box->set_page(9); // Clamped to the last page.
		CHECK(box->get_page() == 2);
		CHECK(grid->get_shown_row_count() == 250);
		Label *status = Object::cast_to<Label>(box->get_status_bar()->get_child(0));
		CHECK(status->get_text() == "250 / 250 rows, 0 selected");
		box->set_page_size(0);
		CHECK(grid->get_row_limit() == 0);
		CHECK(grid->get_row_offset() == 0);
	}

	SUBCASE("The filter shrinks the pages and the page stays inside them") {
		box->set_page_size(100);
		box->set_page(2);
		grid->set_filter_text("Row 1"); // Row 1, 10-19, 100-199: 111 rows.
		CHECK(grid->get_shown_row_count() == 111);
		CHECK(box->get_page_count() == 2);
		CHECK(box->get_page() == 1);
		grid->set_filter_text("");
		CHECK(box->get_page_count() == 3);
	}

	SUBCASE("Select all counts the rows of every page") {
		box->set_page_size(100);
		grid->grab_focus();
		grid->select_cell(0, 0);
		SEND_GUI_KEY_EVENT(Key::A | KeyModifierMask::CMD_OR_CTRL);
		Label *status = Object::cast_to<Label>(box->get_status_bar()->get_child(0));
		CHECK(status->get_text() == "250 / 250 rows, 250 selected (100 on this page)");
		box->set_page_size(0);
		CHECK(status->get_text() == "250 / 250 rows, 250 selected");
	}

	SUBCASE("Removing rows from other pages asks first") {
		box->set_page_size(100);
		SIGNAL_WATCH(grid, "rows_removal_requested");
		grid->grab_focus();
		grid->select_cell(0, 0);
		SEND_GUI_KEY_EVENT(Key::A | KeyModifierMask::CMD_OR_CTRL);
		grid->request_rows_removal();
		SIGNAL_CHECK_FALSE("rows_removal_requested"); // 150 of the 250 rows are on other pages.
		TypedArray<Node> dialogs = grid->find_children("*", "ConfirmationDialog", true, false);
		REQUIRE(dialogs.size() == 1);
		ConfirmationDialog *dialog = Object::cast_to<ConfirmationDialog>(Object::cast_to<Node>(dialogs[0]));
		CHECK(dialog->get_text() == "Remove 250 rows? 150 of them are on other pages.");
		PackedInt32Array all = grid->get_selected_rows();
		CHECK(all.size() == 250);
		dialog->emit_signal(SceneStringName(confirmed));
		Array removed;
		removed.push_back(all);
		Array args;
		args.push_back(removed);
		SIGNAL_CHECK("rows_removal_requested", args);
		SIGNAL_UNWATCH(grid, "rows_removal_requested");
	}

	SUBCASE("Removing rows that are all on the page does not ask") {
		box->set_page_size(100);
		SIGNAL_WATCH(grid, "rows_removal_requested");
		grid->select_row(3);
		grid->select_row(4, false);
		grid->request_rows_removal();
		Array removed;
		removed.push_back(PackedInt32Array({ 3, 4 }));
		Array args;
		args.push_back(removed);
		SIGNAL_CHECK("rows_removal_requested", args); // At once.
		SIGNAL_UNWATCH(grid, "rows_removal_requested");
	}

	SUBCASE("Every table size starts with pages of 100 rows") {
		memdelete(box);
		box = make_container(make_rows_table(12000));
		CHECK(box->get_page_size() == 100);
		CHECK(box->get_grid()->get_row_limit() == 100);
		CHECK(box->get_page_count() == 120);
		box->get_table()->add_row();
		CHECK(box->get_page_size() == 100);
	}

	SUBCASE("A scene stores page_size, and never the page") {
		const auto usage_of = [&](const String &p_name) {
			List<PropertyInfo> properties;
			box->get_property_list(&properties);
			for (const PropertyInfo &property : properties) {
				if (property.name == p_name) {
					return property.usage;
				}
			}
			return uint32_t(0);
		};
		CHECK((usage_of("page_size") & PROPERTY_USAGE_STORAGE) != 0);
		CHECK((usage_of("page") & PROPERTY_USAGE_STORAGE) == 0);
		box->set_page_size(500);
		CHECK((usage_of("page_size") & PROPERTY_USAGE_STORAGE) != 0);
		CHECK((usage_of("page") & PROPERTY_USAGE_STORAGE) == 0);
	}

	SUBCASE("The page size list uses the number format") {
		memdelete(box);
		box = make_container(make_rows_table(250));
		OptionButton *sizes = Object::cast_to<OptionButton>(Object::cast_to<Control>(box->get_status_bar()->get_child(3))->get_child(5));
		REQUIRE(sizes);
		CHECK(sizes->get_item_text(2) == "1,000");
	}

	SUBCASE("Numbers in the status line are grouped like the page label") {
		memdelete(box);
		box = make_container(make_rows_table(12000));
		Label *status = Object::cast_to<Label>(box->get_status_bar()->get_child(0));
		CHECK(status->get_text() == "12,000 / 12,000 rows, 0 selected");
		CHECK(status->get_tooltip_text() == status->get_text());
		box->get_grid()->grab_focus();
		box->get_grid()->select_cell(0, 0);
		SEND_GUI_KEY_EVENT(Key::A | KeyModifierMask::CMD_OR_CTRL);
		CHECK(status->get_text() == "12,000 / 12,000 rows, 12,000 selected (100 on this page)");
	}

	SUBCASE("The default page size comes back when the host shows another source") {
		box->set_page_size(500);
		box->reset_page_size();
		CHECK(box->get_page_size() == 100);
		CHECK(grid->get_row_limit() == 100);
		box->set_page_size(0);
		box->set_table(make_rows_table(12000));
		CHECK(box->get_page_size() == 0); // Set on purpose: stays until reset.
		box->reset_page_size();
		CHECK(box->get_page_size() == 100);
	}

	SUBCASE("A long message clips and the paging bar collapses without growing the minimum width") {
		box->set_page_size(100);
		SceneTree::get_singleton()->process(0);
		const float minimum = box->get_combined_minimum_size().width;
		box->set_status_message(String("A very long message ").repeat(20));
		SceneTree::get_singleton()->process(0);
		CHECK(box->get_combined_minimum_size().width == doctest::Approx(minimum));
		Label *message = Object::cast_to<Label>(box->get_status_bar()->get_child(2));
		CHECK(message->get_tooltip_text() == String("A very long message ").repeat(20));
		Control *page_bar = Object::cast_to<Control>(box->get_status_bar()->get_child(3));
		CHECK(page_bar->get_child_count() == 6);
		CHECK(Object::cast_to<Control>(page_bar->get_child(5))->is_visible()); // Wide enough: every part.
		CHECK(Object::cast_to<Control>(page_bar->get_child(0))->is_visible());
		box->set_size(Size2(minimum, 400));
		SceneTree::get_singleton()->process(0);
		CHECK_FALSE(Object::cast_to<Control>(page_bar->get_child(5))->is_visible()); // Page size list.
		CHECK_FALSE(Object::cast_to<Control>(page_bar->get_child(0))->is_visible()); // First and last.
		CHECK_FALSE(Object::cast_to<Control>(page_bar->get_child(4))->is_visible());
		CHECK(Object::cast_to<Control>(page_bar->get_child(1))->is_visible());
		CHECK(Object::cast_to<Control>(page_bar->get_child(2))->is_visible());
		CHECK(Object::cast_to<Control>(page_bar->get_child(3))->is_visible());
		CHECK(box->get_status_bar()->get_rect().get_end().x <= minimum + 1); // Fits, up to the rounding of the sizes.
	}

	memdelete(box);
	translation_server->set_locale(old_locale);
}

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[SceneTree][DataTableContainer] load_table() fills a read-only table off the main thread") {
	const String path = TestUtils::get_temp_path("container_load.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(String("name,hp") + String::chr('\n'));
		for (int row = 0; row < 10000; row++) {
			file->store_string(vformat("Unit %d,%d", row, row) + String::chr('\n'));
		}
	}
	DataTableContainer *box = make_container(Ref<DataTable>());
	SIGNAL_WATCH(box, "load_finished");
	REQUIRE(box->load_table(path) == OK);
	CHECK(box->is_loading());
	CHECK_FALSE(box->get_grid()->is_editable());
	// set_editable() during the load is applied at its end.
	CHECK(box->is_editable());
	box->set_editable(false);
	CHECK_FALSE(box->is_editable());
	for (int i = 0; i < 100000 && box->is_loading(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(100);
	}
	CHECK_FALSE(box->is_loading());
	// The grid shows the loaded rows (#554 playtest: the dock showed "No table").
	CHECK(box->get_grid()->get_table() == box->get_table());
	CHECK(box->get_grid()->get_shown_row_count() > 0);
	CHECK_FALSE(box->is_editable());
	box->set_editable(true);
	CHECK(box->get_grid()->is_editable());
	CHECK(box->get_table()->get_row_count() == 10000);
	Array finished;
	finished.push_back(Array({ OK }));
	SIGNAL_CHECK("load_finished", finished);

	SUBCASE("Cancel ends the load with ERR_SKIP") {
		REQUIRE(box->load_table(path) == OK);
		box->cancel_load();
		CHECK_FALSE(box->is_loading());
		Array skipped;
		skipped.push_back(Array({ ERR_SKIP }));
		SIGNAL_CHECK("load_finished", skipped);
		// The cancelled chunk task ends on its own; its rows are dropped.
		const int rows = box->get_table()->get_row_count();
		for (int i = 0; i < 1000; i++) {
			MessageQueue::get_singleton()->flush();
			OS::get_singleton()->delay_usec(100);
		}
		CHECK(box->get_table()->get_row_count() == rows);
	}

	SUBCASE("Cancel ends the load with ERR_CANCELED when exact causes are on") {
		SpecificErrors specific_errors(true);
		REQUIRE(box->load_table(path) == OK);
		box->cancel_load();
		CHECK_FALSE(box->is_loading());
		Array canceled;
		canceled.push_back(Array({ ERR_CANCELED }));
		SIGNAL_CHECK("load_finished", canceled);
		// The canceled chunk task ends on its own; it reads the setting.
		for (int i = 0; i < 1000; i++) {
			MessageQueue::get_singleton()->flush();
			OS::get_singleton()->delay_usec(100);
		}
	}

	SUBCASE("A missing file is an error and keeps the running load") {
		REQUIRE(box->load_table(path) == OK);
		CHECK(box->load_table(path + ".missing") == ERR_FILE_NOT_FOUND);
		CHECK(box->is_loading());
		box->cancel_load();
	}

	SIGNAL_UNWATCH(box, "load_finished");
	memdelete(box);
}
#endif // MODULE_CSV_ENABLED

TEST_CASE("[SceneTree][DataTableContainer] A table set on the grid directly is connected once") {
	// The editor grid's set_source() sets the grid's table itself; the container then sets the same table.
	Ref<DataTable> table = make_table();
	DataTableContainer *box = make_container(Ref<DataTable>());
	ErrorDetector errors;
	box->set_table(table);
	box->get_grid()->set_table(Ref<DataTable>());
	box->set_table(table);
	CHECK_FALSE(errors.has_error);
	box->get_grid()->set_table(table);
	box->set_table(table);
	CHECK_FALSE(errors.has_error);
	CHECK(box->get_grid()->get_table() == table);
	// Closing the source: the pager follows the empty grid.
	box->set_table(Ref<DataTable>());
	CHECK_FALSE(errors.has_error);
	CHECK(box->get_grid()->get_table().is_null());
	CHECK(box->get_page_count() <= 1);
	memdelete(box);
}

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[SceneTree][DataTableContainer] load_table() pages a file above the memory budget") {
	const String path = TestUtils::get_temp_path("container_paged.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(String("name,hp") + String::chr('\n'));
		for (int row = 0; row < 30000; row++) {
			file->store_string(vformat("Unit %d,%d", row, (row * 7919) % 10007) + String::chr('\n'));
		}
	}
	// 1 MiB budget: the file (about 400 KB) costs eight times its size as a DataTable.
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 1);
	DataTableContainer *box = make_container(Ref<DataTable>());
	SIGNAL_WATCH(box, "load_finished");
	REQUIRE(box->load_table(path) == OK);
	CHECK(box->is_paged());
	for (int i = 0; i < 100000 && box->is_loading(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(100);
	}
	CHECK_FALSE(box->is_loading());
	Array finished;
	finished.push_back(Array({ OK }));
	SIGNAL_CHECK("load_finished", finished);
	const Ref<DataTableView> view = box->get_view();
	REQUIRE(view.is_valid());
	CHECK(box->get_grid()->get_table() == view->get_table());
	CHECK(view->get_row_count() == 30000);
	CHECK(box->get_table()->get_row_count() == DataTableView::DEFAULT_PAGE_SIZE);
	CHECK(box->get_page_count() == 30);
	box->set_page(2);
	CHECK(box->get_page() == 2);
	CHECK(box->get_grid()->get_row_number_offset() == 2 * DataTableView::DEFAULT_PAGE_SIZE);
	CHECK(String(box->get_table()->get_cell(0, 0)) == "Unit 2000");
	CHECK(box->get_grid()->get_row_limit() == 0);
	// The default page size is one of the list (no extra item); All would read the whole file.
	OptionButton *sizes = Object::cast_to<OptionButton>(Object::cast_to<Control>(box->get_status_bar()->get_child(3))->get_child(5));
	REQUIRE(sizes);
	CHECK(sizes->get_item_count() == 4);
	CHECK(sizes->get_selected_id() == 1000);
	CHECK(sizes->is_item_disabled(sizes->get_item_index(0)));
	// A paged CSV file is read-only: the grid takes no edit and the view refuses one that arrives anyway.
	CHECK(view->is_read_only());
	CHECK_FALSE(box->get_grid()->is_editable());
	ERR_PRINT_OFF;
	box->get_grid()->emit_signal(SNAME("cell_edited"), 1, 1, 5);
	ERR_PRINT_ON;
	CHECK_FALSE(view->is_modified());
	// Back to a small file: a full load.
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 256);
	REQUIRE(box->load_table(path) == OK);
	CHECK_FALSE(box->is_paged());
	box->cancel_load();
	SIGNAL_UNWATCH(box, "load_finished");
	memdelete(box);
}
#endif // MODULE_CSV_ENABLED

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[SceneTree][DataTableContainer] Cancel while a paged file is indexed names the cause") {
	// A CSV file: a .gdtable knows its row count and is not indexed.
	const String path = TestUtils::get_temp_path("container_paged_cancel.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(String("name,hp") + String::chr('\n'));
		for (int row = 0; row < 30000; row++) {
			file->store_string(vformat("Unit %d,%d", row, row) + String::chr('\n'));
		}
	}
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 1);
	for (const bool enabled : { true, false }) {
		SpecificErrors specific_errors(enabled);
		DataTableContainer *box = make_container(Ref<DataTable>());
		SIGNAL_WATCH(box, "load_finished");
		CHECK(box->load_table(path) == OK);
		CHECK(box->is_paged());
		CHECK(box->is_loading());
		box->cancel_load();
		CHECK_FALSE(box->is_loading());
		Array canceled;
		canceled.push_back(Array({ enabled ? ERR_CANCELED : ERR_SKIP }));
		SIGNAL_CHECK("load_finished", canceled);
		// The canceled worker ends on its own; it reads the setting.
		for (int i = 0; i < 100; i++) {
			MessageQueue::get_singleton()->flush();
			OS::get_singleton()->delay_usec(1000);
		}
		SIGNAL_CHECK_FALSE("load_finished");
		SIGNAL_UNWATCH(box, "load_finished");
		memdelete(box);
	}
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 256);
}
#endif // MODULE_CSV_ENABLED

TEST_CASE("[SceneTree][DataTableContainer] A paged .gdtable file is editable and its edits go to the view") {
	const String path = TestUtils::get_temp_path("container_paged.gdtable");
	{
		Ref<DataTable> table;
		table.instantiate();
		table->add_column("name", Variant::STRING);
		table->add_column("hp", Variant::INT);
		for (int row = 0; row < 30000; row++) {
			table->add_row(Dictionary{ { "name", vformat("Unit %d", row) }, { "hp", (row * 7919) % 10007 } });
		}
		REQUIRE(table->save(path) == OK);
	}
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 1);
	DataTableContainer *box = make_container(Ref<DataTable>());
	REQUIRE(box->load_table(path) == OK);
	CHECK(box->is_paged());
	for (int i = 0; i < 100000 && box->is_loading(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(100);
	}
	const Ref<DataTableView> view = box->get_view();
	REQUIRE(view.is_valid());
	CHECK_FALSE(view->is_read_only());
	CHECK(box->get_grid()->is_editable());
	box->get_grid()->emit_signal(SNAME("cell_edited"), 1, 1, 5);
	CHECK(view->is_modified());
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 256);
	box->cancel_load();
	memdelete(box);
}

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[SceneTree][DataTableContainer] attach_view() leaves the edits to the owner of the view") {
	const String path = TestUtils::get_temp_path("container_attached.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(String("name,hp") + String::chr('\n'));
		for (int row = 0; row < 300; row++) {
			file->store_string(vformat("Unit %d,%d", row, row) + String::chr('\n'));
		}
	}
	Ref<DataTableView> view;
	view.instantiate();
	view->set_threaded(false);
	view->set_page_size(100);
	REQUIRE(view->open(path) == OK);
	for (int i = 0; i < 100000 && view->is_loading(); i++) {
		view->step();
	}
	REQUIRE(view->get_state() == DataTableView::STATE_READY);
	DataTableContainer *box = make_container(Ref<DataTable>());
	box->get_grid()->set_commit_edits(false); // A dock answers the grid's signals itself.
	box->attach_view(view);
	CHECK(box->is_paged());
	CHECK_FALSE(box->get_grid()->is_editable()); // A CSV view is read-only.
	CHECK(box->get_view() == view);
	CHECK(box->get_page_count() == 3);
	{
		ErrorDetector errors;
		box->set_page(999); // After the last page: the last page, without an error of the view.
		CHECK_FALSE(errors.has_error);
		CHECK(view->get_page() == 2);
	}
	box->set_page(1);
	CHECK(view->get_page() == 1);
	box->get_grid()->emit_signal(SNAME("cell_edited"), 1, 1, 5);
	CHECK_FALSE(view->is_modified());
	// Another table lets go of the view without closing it.
	box->set_table(Ref<DataTable>());
	CHECK_FALSE(box->is_paged());
	CHECK(view->get_state() == DataTableView::STATE_READY);
	memdelete(box);
}

TEST_CASE("[SceneTree][DataTableContainer] set_table(null) lets go of a view whose file closed") {
	const String path = TestUtils::get_temp_path("container_closed_view.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(String("name,hp") + String::chr('\n'));
		for (int row = 0; row < 300; row++) {
			file->store_string(vformat("Unit %d,%d", row, row) + String::chr('\n'));
		}
	}
	Ref<DataTableView> view;
	view.instantiate();
	view->set_threaded(false);
	view->set_page_size(250);
	REQUIRE(view->open(path) == OK);
	for (int i = 0; i < 100000 && view->is_loading(); i++) {
		view->step();
	}
	DataTableContainer *box = make_container(Ref<DataTable>());
	box->attach_view(view);
	CHECK(box->is_paged());
	CHECK(box->get_page_size() == 250);
	view->close(); // The view's table is null now.
	box->set_table(Ref<DataTable>());
	CHECK_FALSE(box->is_paged());
	CHECK(box->get_page_size() == DataTableContainer::DEFAULT_PAGE_SIZE);
	Label *status = Object::cast_to<Label>(box->get_status_bar()->get_child(0));
	CHECK_FALSE(status->get_text().contains("paged"));
	memdelete(box);
}

TEST_CASE("[SceneTree][DataTableContainer] A container that owns a view closes it before its children are freed") {
	const String path = TestUtils::get_temp_path("container_deleted.csv");
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(String("name,hp") + String::chr('\n'));
		for (int row = 0; row < 30000; row++) {
			file->store_string(vformat("Unit %d,%d", row, row) + String::chr('\n'));
		}
	}
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 1);
	DataTableContainer *box = make_container(Ref<DataTable>());
	REQUIRE(box->load_table(path) == OK);
	for (int i = 0; i < 100000 && box->is_loading(); i++) {
		MessageQueue::get_singleton()->flush();
		OS::get_singleton()->delay_usec(100);
	}
	const Ref<DataTableView> view = box->get_view();
	REQUIRE(view.is_valid());
	const Ref<DataTable> table = view->get_table();
	REQUIRE(table->get_row_count() > 0);
	// The view clears its table when it closes: the container must not answer rows_removed any more.
	memdelete(box);
	CHECK(view->get_state() == DataTableView::STATE_CLOSED);
	CHECK(table->get_row_count() == 0);
	ProjectSettings::get_singleton()->set_setting("filesystem/data_tables/memory_budget_mb", 256);
}
#endif // MODULE_CSV_ENABLED

TEST_CASE("[SceneTree][DataTableContainer] A refusal message goes with the next accepted edit, a message of the owner stays (#877)") {
	DataTableContainer *box = make_container(make_table());
	Label *message = Object::cast_to<Label>(box->get_status_bar()->get_child(2));
	REQUIRE(message != nullptr);
	DataTableGrid *grid = box->get_grid();
	grid->emit_signal(SNAME("cells_refused"), PackedInt32Array({ 0 }), PackedInt32Array({ 1 }), PackedStringArray({ "lots" }), "\"lots\" is no whole number.");
	CHECK(message->get_text() == "\"lots\" is no whole number.");
	grid->emit_signal(SNAME("cell_edited"), 0, 1, 60);
	CHECK(message->get_text().is_empty());

	// A paste with refused cells: the message of the paste stays.
	grid->emit_signal(SNAME("cells_pasted"), PackedInt32Array({ 1 }), PackedInt32Array({ 1 }), Array{ 70 });
	grid->emit_signal(SNAME("cells_refused"), PackedInt32Array({ 2 }), PackedInt32Array({ 1 }), PackedStringArray({ "x" }), "1 cell refused.");
	CHECK(message->get_text() == "1 cell refused.");
	grid->emit_signal(SNAME("cells_pasted"), PackedInt32Array({ 1 }), PackedInt32Array({ 1 }), Array{ 75 });
	CHECK(message->get_text().is_empty());

	box->set_status_message("saved");
	grid->emit_signal(SNAME("cell_edited"), 0, 1, 61);
	CHECK(message->get_text() == "saved");
	memdelete(box);
}

} // namespace TestDataTableContainer

#endif // ADVANCED_GUI_DISABLED
