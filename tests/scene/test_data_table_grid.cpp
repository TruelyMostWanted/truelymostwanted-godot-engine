/**************************************************************************/
/*  test_data_table_grid.cpp                                              */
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

TEST_FORCE_LINK(test_data_table_grid)

#ifndef ADVANCED_GUI_DISABLED

#include "core/input/input.h"
#include "core/io/data_table.h"
#include "core/object/callable_mp.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/line_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"
#include "tests/display_server_mock.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"

namespace TestDataTableGrid {

// name (String), hp (int), alive (bool); hp 40, 55, 30, 35, 50.
static Ref<DataTable> make_table() {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("name", Variant::STRING);
	table->add_column("hp", Variant::INT);
	table->add_column("alive", Variant::BOOL);
	const char *names[] = { "Archer", "Knight", "Mage", "Rogue", "Monk" };
	const int hp[] = { 40, 55, 30, 35, 50 };
	for (int i = 0; i < 5; i++) {
		Dictionary row;
		row["name"] = names[i];
		row["hp"] = hp[i];
		row["alive"] = true;
		table->add_row(row);
	}
	return table;
}

// A cell editor that applies its text only when it loses the focus, as EditorSpinSlider does.
class FocusApplyGrid : public DataTableGrid {
public:
	LineEdit *line = nullptr;

	void apply_text() {
		set_cell_edit_value(line->get_text());
	}

protected:
	Control *_create_cell_editor(int p_row, int p_column) override {
		line = memnew(LineEdit);
		line->connect(SceneStringName(focus_exited), callable_mp(this, &FocusApplyGrid::apply_text));
		return line;
	}

	String _get_cell_tooltip(int p_row, int p_column) const override {
		return p_column == 1 ? String("hp of row ") + itos(p_row) : String();
	}
};

// A source that sorts itself: reversed table order.
class ReversedSortTable : public DataTable {
protected:
	PackedInt32Array _get_sorted_rows(int p_column, SortOrder p_order) const override {
		PackedInt32Array order;
		for (int row = get_row_count() - 1; row >= 0; row--) {
			order.push_back(row);
		}
		return order;
	}
};

static DataTableGrid *make_grid(const Ref<DataTable> &p_table) {
	DataTableGrid *grid = memnew(DataTableGrid);
	grid->set_size(Size2(400, 300));
	grid->set_table(p_table);
	SceneTree::get_singleton()->get_root()->add_child(grid);
	return grid;
}

TEST_CASE("[SceneTree][DataTableGrid] View mapping follows the sort column") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);

	CHECK_EQ(grid->get_sort_column(), DataTableGrid::SORT_COLUMN_NONE);
	CHECK_EQ(grid->get_table_row(2), 2);
	CHECK_EQ(grid->get_view_row(4), 4);

	grid->set_sort_column(1);
	CHECK_EQ(grid->get_table_row(0), 2); // 30
	CHECK_EQ(grid->get_table_row(1), 3); // 35
	CHECK_EQ(grid->get_table_row(4), 1); // 55
	CHECK_EQ(grid->get_view_row(1), 4);
	CHECK_MESSAGE(table->get_cell(0, 1) == Variant(40), "Sorting the view does not change the table.");

	grid->set_sort_order(DataTable::SORT_ORDER_DESCENDING);
	CHECK_EQ(grid->get_table_row(0), 1);
	CHECK_EQ(grid->get_table_row(4), 2);

	// An edit keeps the rows in place until the view sorts again.
	table->set_cell(2, 1, 99);
	CHECK_EQ(grid->get_table_row(4), 2);
	grid->set_sort_column(1);
	CHECK_EQ(grid->get_table_row(0), 2);

	// Added rows are sorted in.
	Dictionary row;
	row["name"] = "Bard";
	row["hp"] = 60;
	table->add_row(row);
	CHECK_EQ(grid->get_table_row(1), 5);
	CHECK_EQ(grid->get_view_row(5), 1);

	grid->set_sort_column(DataTableGrid::SORT_COLUMN_NONE);
	CHECK_EQ(grid->get_table_row(1), 1);

	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] Selection is kept in table rows") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);

	SUBCASE("Rows mode") {
		CHECK_EQ(grid->get_select_mode(), DataTableGrid::SELECT_MODE_ROWS);
		grid->select_row(1);
		grid->select_row(3, false);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 1, 3 }));
		CHECK(grid->get_selected_cell() == Vector2i(0, 3));

		// Sorting moves the rows on screen, not the selection.
		grid->set_sort_column(1);
		CHECK(grid->is_row_selected(1));
		CHECK(grid->is_row_selected(3));

		// Removing and inserting rows shifts the selected rows.
		table->remove_rows(0);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 0, 2 }));
		table->insert_row(0);
		table->insert_row(0);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 2, 4 }));
		table->remove_rows(2, 1);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 3 }));

		grid->deselect_all();
		CHECK(grid->get_selected_rows().is_empty());
		CHECK(grid->get_selected_cell() == Vector2i(-1, -1));
	}

	SUBCASE("Row mode keeps one row") {
		grid->set_select_mode(DataTableGrid::SELECT_MODE_ROW);
		grid->select_row(1);
		grid->select_row(3, false);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 3 }));
	}

	SUBCASE("Cells mode selects the rows of the cells") {
		grid->set_select_mode(DataTableGrid::SELECT_MODE_CELLS);
		grid->select_cell(2, 1);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 2 }));
		grid->select_row(4);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 4 }));
		CHECK(grid->get_selected_cell() == Vector2i(2, 4));
	}

	SUBCASE("A table without columns selects nothing, without an error") {
		Ref<DataTable> empty;
		empty.instantiate();
		empty->insert_row(0); // A new row of a new or empty file.
		grid->set_table(empty);
		ErrorDetector errors;
		grid->select_cell(0, 0);
		CHECK_FALSE(errors.has_error);
		CHECK(grid->get_selected_cell() == Vector2i(-1, -1));
	}

	SUBCASE("A new table clears the selection") {
		grid->select_row(2);
		grid->set_table(make_table());
		CHECK(grid->get_selected_rows().is_empty());
	}

	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] Cell edits") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	SIGNAL_WATCH(grid, "cell_edited");

	SUBCASE("Committed to the table") {
		CHECK(grid->edit_cell(0, 1));
		CHECK(grid->is_editing());
		grid->submit_cell_edit("45"); // Converted to the column type.
		CHECK_FALSE(grid->is_editing());
		CHECK(table->get_cell(0, 1) == Variant(45));
		Array args;
		args.push_back(Array({ 0, 1, 45 }));
		SIGNAL_CHECK("cell_edited", args);
	}

	SUBCASE("Only reported without commit_edits") {
		grid->set_commit_edits(false);
		CHECK(grid->edit_cell(1, 0));
		grid->submit_cell_edit("Paladin");
		CHECK(table->get_cell(1, 0) == Variant("Knight"));
		Array args;
		args.push_back(Array({ 1, 0, "Paladin" }));
		SIGNAL_CHECK("cell_edited", args);
	}

	SUBCASE("Canceled and unchanged edits do not report") {
		CHECK(grid->edit_cell(0, 0));
		grid->cancel_cell_edit();
		CHECK_FALSE(grid->is_editing());
		CHECK(grid->edit_cell(0, 1));
		grid->submit_cell_edit(40);
		SIGNAL_CHECK_FALSE("cell_edited");
	}

	SUBCASE("Bool cells toggle") {
		CHECK(grid->edit_cell(2, 2));
		CHECK_FALSE(grid->is_editing());
		CHECK(table->get_cell(2, 2) == Variant(false));
		SIGNAL_DISCARD("cell_edited");
	}

	SUBCASE("Read-only columns and grids") {
		grid->set_column_editable(0, false);
		CHECK_FALSE(grid->is_column_editable(0));
		CHECK_FALSE(grid->edit_cell(0, 0));
		grid->set_editable(false);
		CHECK_FALSE(grid->edit_cell(0, 1));
		SIGNAL_CHECK_FALSE("cell_edited");
	}

	SIGNAL_UNWATCH(grid, "cell_edited");
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] Columns follow the table") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);

	grid->set_column_width(1, 120);
	grid->set_column_expand(0, true);
	CHECK_EQ(grid->get_column_width(1), 120);
	CHECK(grid->is_column_expand(0));
	CHECK_GT(grid->get_column_width(0), 0);

	// Settings stay with the column name when columns are added or removed.
	table->add_column("level", Variant::INT, 0);
	CHECK_EQ(grid->get_column_width(2), 120);
	CHECK(grid->is_column_expand(1));
	table->remove_column(0);
	CHECK_EQ(grid->get_column_width(1), 120);

	// A sort column past the columns shows the table order.
	grid->set_sort_column(1);
	table->remove_column(2);
	table->remove_column(1);
	CHECK_EQ(grid->get_sort_column(), DataTableGrid::SORT_COLUMN_NONE);
	CHECK_EQ(grid->get_table_row(0), 0);

	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] Keyboard, clipboard and requests") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	grid->grab_focus();
	grid->select_cell(0, 0);

	SUBCASE("Arrow keys move the selected cell") {
		SIGNAL_WATCH(grid, "selection_changed");
		SEND_GUI_KEY_EVENT(Key::DOWN);
		SEND_GUI_KEY_EVENT(Key::RIGHT);
		CHECK(grid->get_selected_cell() == Vector2i(1, 1));
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 1 }));
		SEND_GUI_KEY_EVENT(Key::DOWN | KeyModifierMask::SHIFT);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 1, 2 }));
		SEND_GUI_KEY_EVENT(Key::END);
		CHECK(grid->get_selected_cell() == Vector2i(1, 4));
		SIGNAL_DISCARD("selection_changed");
		SIGNAL_UNWATCH(grid, "selection_changed");
	}

	SUBCASE("Enter edits, Escape cancels, Enter applies") {
		SEND_GUI_KEY_EVENT(Key::ENTER);
		CHECK(grid->is_editing());
		SEND_GUI_KEY_EVENT(Key::ESCAPE);
		CHECK_FALSE(grid->is_editing());
		CHECK(table->get_cell(0, 0) == Variant("Archer"));

		SEND_GUI_KEY_EVENT(Key::ENTER);
		LineEdit *line = Object::cast_to<LineEdit>(grid->get_viewport()->gui_get_focus_owner());
		REQUIRE(line != nullptr);
		line->set_text("Ranger");
		line->emit_signal(SceneStringName(text_changed), "Ranger");
		SEND_GUI_KEY_EVENT(Key::ENTER);
		CHECK_FALSE(grid->is_editing());
		CHECK(table->get_cell(0, 0) == Variant("Ranger"));
	}

	SUBCASE("Copy and paste tab-separated cells") {
		grid->set_select_mode(DataTableGrid::SELECT_MODE_CELLS);
		grid->select_cell(0, 0);
		SEND_GUI_KEY_EVENT(Key::RIGHT | KeyModifierMask::SHIFT);
		SEND_GUI_KEY_EVENT(Key::DOWN | KeyModifierMask::SHIFT);
		SEND_GUI_KEY_EVENT(Key::C | KeyModifierMask::CMD_OR_CTRL);
		CHECK(DisplayServer::get_singleton()->clipboard_get().replace("\r\n", "\n").strip_edges() == "Archer\t40\nKnight\t55");

		// One paste, one signal (one undo step for the docks), with every changed cell.
		SIGNAL_WATCH(grid, "cells_pasted");
		SIGNAL_WATCH(grid, "cell_edited");
		DisplayServer::get_singleton()->clipboard_set("Bard\t61");
		grid->select_cell(4, 0);
		SEND_GUI_KEY_EVENT(Key::V | KeyModifierMask::CMD_OR_CTRL);
		CHECK(table->get_cell(4, 0) == Variant("Bard"));
		CHECK(table->get_cell(4, 1) == Variant(61));
		Array pasted;
		pasted.push_back(Array({ PackedInt32Array({ 4, 4 }), PackedInt32Array({ 0, 1 }), Array({ "Bard", 61 }) }));
		SIGNAL_CHECK("cells_pasted", pasted);
		SIGNAL_CHECK_FALSE("cell_edited");
		SIGNAL_UNWATCH(grid, "cells_pasted");
		SIGNAL_UNWATCH(grid, "cell_edited");
	}

	SUBCASE("Left and Right keep the selected rows") {
		grid->select_row(1);
		grid->select_row(3, false);
		SEND_GUI_KEY_EVENT(Key::RIGHT);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 1, 3 }));
		CHECK(grid->get_selected_cell() == Vector2i(1, 3));
	}

	SUBCASE("Editing a cell of a selected row keeps the selected rows") {
		grid->select_row(1);
		grid->select_row(3, false);
		grid->edit_cell(1, 0);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 1, 3 }));
		CHECK(grid->get_selected_cell() == Vector2i(0, 1));
		grid->cancel_cell_edit();
		grid->edit_cell(2, 0); // Not selected: selects only this row.
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 2 }));
		grid->cancel_cell_edit();
	}

	SUBCASE("No selection_changed without a change") {
		grid->select_cell(0, 0);
		SIGNAL_WATCH(grid, "selection_changed");
		SEND_GUI_KEY_EVENT(Key::UP);
		SEND_GUI_KEY_EVENT(Key::LEFT);
		SIGNAL_CHECK_FALSE("selection_changed");
		SIGNAL_UNWATCH(grid, "selection_changed");
	}

	SUBCASE("The edit stays open when its cell scrolls out of view") {
		Dictionary row;
		for (int i = 0; i < 200; i++) {
			table->add_row(row);
		}
		grid->select_cell(0, 0);
		SEND_GUI_KEY_EVENT(Key::ENTER);
		REQUIRE(grid->is_editing());
		Control *editor = grid->get_viewport()->gui_get_focus_owner();
		grid->ensure_cell_visible(190, 0);
		CHECK(grid->is_editing());
		CHECK(grid->get_viewport()->gui_get_focus_owner() == editor);
		SEND_GUI_KEY_EVENT(Key::ESCAPE);
		CHECK_FALSE(grid->is_editing());
	}

	SUBCASE("Leaving the tree ends the edit") {
		REQUIRE(grid->edit_cell(0, 0));
		SceneTree::get_singleton()->get_root()->remove_child(grid);
		CHECK_FALSE(grid->is_editing());
		SceneTree::get_singleton()->get_root()->add_child(grid);
	}

	SUBCASE("A click below the rows is empty_clicked") {
		SIGNAL_WATCH(grid, "empty_clicked");
		const Vector2 below(100, grid->get_cell_rect(4, 0).get_end().y + 20);
		Ref<InputEventMouseButton> click;
		click.instantiate();
		click->set_button_index(MouseButton::RIGHT);
		click->set_pressed(true);
		click->set_position(below);
		static_cast<Control *>(grid)->gui_input(click);
		Array empty;
		empty.push_back(Array({ below, int(MouseButton::RIGHT) }));
		SIGNAL_CHECK("empty_clicked", empty);
		SIGNAL_UNWATCH(grid, "empty_clicked");
	}

	SUBCASE("Delete and Insert only request") {
		SIGNAL_WATCH(grid, "rows_removal_requested");
		SIGNAL_WATCH(grid, "row_add_requested");
		grid->select_row(1);
		grid->select_row(3, false);
		SEND_GUI_KEY_EVENT(Key::KEY_DELETE);
		Array removal;
		removal.push_back(Array({ PackedInt32Array({ 1, 3 }) }));
		SIGNAL_CHECK("rows_removal_requested", removal);
		SEND_GUI_KEY_EVENT(Key::INSERT);
		Array add;
		add.push_back(Array({ 4 }));
		SIGNAL_CHECK("row_add_requested", add);
		CHECK_EQ(table->get_row_count(), 5);
		SIGNAL_UNWATCH(grid, "rows_removal_requested");
		SIGNAL_UNWATCH(grid, "row_add_requested");
	}

	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] Scrolls to a row far down") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("value", Variant::INT);
	for (int i = 0; i < 10000; i++) {
		Dictionary row;
		row["value"] = i;
		table->add_row(row);
	}
	DataTableGrid *grid = make_grid(table);

	// The rectangle of a row far down is below the grid until the grid scrolls to it.
	CHECK_GT(grid->get_cell_rect(9000, 0).position.y, grid->get_size().y);
	grid->ensure_cell_visible(9000, 0);
	const Rect2 rect = grid->get_cell_rect(9000, 0);
	CHECK_GE(rect.position.y, 0);
	CHECK_LE(rect.get_end().y, grid->get_size().y);

	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] A finger drag scrolls, a tap selects") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("value", Variant::INT);
	for (int i = 0; i < 1000; i++) {
		Dictionary row;
		row["value"] = i;
		table->add_row(row);
	}
	DataTableGrid *grid = make_grid(table);
	Input::get_singleton()->set_emulate_touch_from_mouse(true);

	// Real touch input first, then the mouse events emulated from it.
	Ref<InputEventScreenTouch> touch;
	touch.instantiate();
	touch->set_pressed(true);
	static_cast<Control *>(grid)->gui_input(touch);
	const Vector2 position = grid->get_cell_rect(2, 0).get_center();
	auto send_button = [&](bool p_pressed, const Vector2 &p_position) {
		Ref<InputEventMouseButton> button;
		button.instantiate();
		button->set_device(InputEvent::DEVICE_ID_EMULATION);
		button->set_button_index(MouseButton::LEFT);
		button->set_pressed(p_pressed);
		button->set_position(p_position);
		static_cast<Control *>(grid)->gui_input(button);
	};
	auto send_motion = [&](const Vector2 &p_position) {
		Ref<InputEventMouseMotion> motion;
		motion.instantiate();
		motion->set_device(InputEvent::DEVICE_ID_EMULATION);
		motion->set_position(p_position);
		static_cast<Control *>(grid)->gui_input(motion);
	};

	// A tap selects on release.
	send_button(true, position);
	CHECK(grid->get_selected_rows().is_empty());
	send_button(false, position);
	CHECK(grid->get_selected_rows() == PackedInt32Array({ 2 }));

	// A drag past the dead zone scrolls and keeps the selection.
	const float top = grid->get_cell_rect(2, 0).position.y;
	send_button(true, position);
	send_motion(position - Vector2(0, 40));
	send_motion(position - Vector2(0, 120));
	send_button(false, position - Vector2(0, 120));
	CHECK(grid->get_cell_rect(2, 0).position.y == doctest::Approx(top - 120));
	CHECK(grid->get_selected_rows() == PackedInt32Array({ 2 }));

	// A swipe that starts on a title scrolls; only a tap sorts.
	const Vector2 title(grid->get_cell_rect(0, 0).get_center().x, 6);
	send_button(true, title);
	send_motion(title + Vector2(0, 60));
	send_button(false, title + Vector2(0, 60));
	CHECK_EQ(grid->get_sort_column(), DataTableGrid::SORT_COLUMN_NONE);
	send_button(true, title);
	send_button(false, title);
	CHECK_EQ(grid->get_sort_column(), 0);

	Input::get_singleton()->set_emulate_touch_from_mouse(false);
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] Script and focus-applying cell editors, cell hooks, own sorting") {
	SUBCASE("Enter takes the value an editor applies on focus loss") {
		Ref<DataTable> table = make_table();
		FocusApplyGrid *grid = memnew(FocusApplyGrid);
		grid->set_size(Size2(400, 300));
		grid->set_table(table);
		SceneTree::get_singleton()->get_root()->add_child(grid);
		grid->grab_focus();
		REQUIRE(grid->edit_cell(1, 0));
		grid->line->set_text("Paladin");
		SEND_GUI_KEY_EVENT(Key::ENTER);
		CHECK_FALSE(grid->is_editing());
		CHECK(table->get_cell(1, 0) == Variant("Paladin"));
		CHECK(grid->has_focus());

		// The tooltip hook wins over the cell text.
		CHECK(grid->get_tooltip(grid->get_cell_rect(2, 1).get_center()) == "hp of row 2");
		CHECK(grid->get_tooltip(grid->get_cell_rect(2, 0).get_center()) == "Mage");
		memdelete(grid);
	}

	SUBCASE("A table that sorts itself") {
		Ref<ReversedSortTable> table;
		table.instantiate();
		table->add_column("value", Variant::INT);
		for (int i = 0; i < 4; i++) {
			Dictionary row;
			row["value"] = i;
			table->add_row(row);
		}
		CHECK(table->get_sorted_rows(0) == PackedInt32Array({ 3, 2, 1, 0 }));
		DataTableGrid *grid = make_grid(table);
		grid->set_sort_column(0);
		CHECK_EQ(grid->get_table_row(0), 3);
		memdelete(grid);
	}
}

} // namespace TestDataTableGrid

#endif // ADVANCED_GUI_DISABLED
