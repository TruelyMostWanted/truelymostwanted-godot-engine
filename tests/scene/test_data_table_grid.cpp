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
#include "core/io/data_operation.h"
#include "core/io/data_table.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/scroll_bar.h"
#include "scene/gui/spin_box.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/scene_string_names.h"
#include "scene/theme/theme_db.h"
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
		CHECK_EQ(grid->get_select_mode(), DataTableGrid::SELECTION_KIND_ROWS);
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
		grid->set_select_mode(DataTableGrid::SELECTION_KIND_ROW);
		grid->select_row(1);
		grid->select_row(3, false);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 3 }));
	}

	SUBCASE("Cells mode selects the rows of the cells") {
		grid->set_select_mode(DataTableGrid::SELECTION_KIND_CELLS);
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

// Removing a column of a large table touches the column only: the grid keeps no per-row state for it (#555).
TEST_CASE("[SceneTree][DataTableGrid] Removing a column of 100,000 rows takes no copy of the table and no re-measure of every row") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	table->add_column("name", Variant::STRING);
	table->add_column("price", Variant::FLOAT);
	const int rows = 100000;
	PackedInt64Array ids;
	PackedStringArray names;
	PackedFloat64Array prices;
	for (int i = 0; i < rows; i++) {
		ids.push_back(i);
		names.push_back("item " + itos(i));
		prices.push_back(i * 0.5);
	}
	REQUIRE(table->set_column_values(0, ids) == OK);
	REQUIRE(table->set_column_values(1, names) == OK);
	REQUIRE(table->set_column_values(2, prices) == OK);
	DataTableGrid *grid = make_grid(table);
	CHECK_EQ(grid->get_column_width(1) > 0, true);

	const Ref<DataOperation> remove = DataOperation::remove_column(0);
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	CHECK(table->apply_operation(remove) == OK);
	CHECK_GT(grid->get_column_width(0), 0); // The widths are measured again, from the first rows only.
	const uint64_t apply_usec = OS::get_singleton()->get_ticks_usec() - start;
	CHECK_EQ(table->get_column_count(), 2);
	const uint64_t undo_start = OS::get_singleton()->get_ticks_usec();
	CHECK(table->revert_operation(remove) == OK);
	CHECK_GT(grid->get_column_width(0), 0);
	const uint64_t undo_usec = OS::get_singleton()->get_ticks_usec() - undo_start;
	MESSAGE(vformat("Remove a column with the grid shown, 100,000 rows: %d us, undo %d us.", apply_usec, undo_usec));
	// The limits only catch work per row (a copy of the table, a re-measure of every row).
	CHECK_DURATION_BELOW(apply_usec, 5000.0);
	CHECK_DURATION_BELOW(undo_usec, 5000.0);
	CHECK_EQ(table->get_column_count(), 3);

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
		grid->set_select_mode(DataTableGrid::SELECTION_KIND_CELLS);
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
}

// A grid whose rows match when the name starts with the filter text.
class PrefixFilterGrid : public DataTableGrid {
protected:
	bool _filter_row(int p_row, const String &p_text, int p_column) const override {
		return String(get_table()->get_cell(p_row, 0)).begins_with(p_text);
	}
};

static void send_click(DataTableGrid *p_grid, const Vector2 &p_position, bool p_double = false, MouseButton p_index = MouseButton::LEFT) {
	for (const bool pressed : { true, false }) {
		Ref<InputEventMouseButton> button;
		button.instantiate();
		button->set_button_index(p_index);
		button->set_pressed(pressed);
		button->set_double_click(pressed && p_double);
		button->set_position(p_position);
		static_cast<Control *>(p_grid)->gui_input(button);
	}
}

template <typename T>
static T *find_internal_child(Node *p_parent) {
	for (int i = 0; i < p_parent->get_child_count(true); i++) {
		if (T *child = Object::cast_to<T>(p_parent->get_child(i, true))) {
			return child;
		}
	}
	return nullptr;
}

TEST_CASE("[SceneTree][DataTableGrid] Header actions follow column_edit and commit_edits") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	SIGNAL_WATCH(grid, "column_edit_requested");

	SUBCASE("Nothing is allowed by default") {
		CHECK_EQ(int(grid->get_column_edit()), int(DataTableGrid::COLUMN_PERMISSION_RESIZE));
		CHECK_FALSE(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_RENAME, "title"));
		CHECK_FALSE(grid->apply_column_edit(1, DataTableGrid::COLUMN_ACTION_RETYPE, int(Variant::FLOAT)));
		CHECK_FALSE(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_REMOVE));
		CHECK_FALSE(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_INSERT));
		CHECK(table->get_column_name(0) == StringName("name"));
		SIGNAL_CHECK_FALSE("column_edit_requested");
	}

	SUBCASE("Committed to the table") {
		grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME | DataTableGrid::COLUMN_PERMISSION_RETYPE | DataTableGrid::COLUMN_PERMISSION_STRUCTURE);

		CHECK(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_RENAME, "  title "));
		CHECK(table->get_column_name(0) == StringName("title"));
		Array args;
		args.push_back(Array({ 0, int(DataTableGrid::COLUMN_ACTION_RENAME), StringName("title") }));
		SIGNAL_CHECK("column_edit_requested", args);

		CHECK(grid->apply_column_edit(1, DataTableGrid::COLUMN_ACTION_RETYPE, int(Variant::FLOAT)));
		CHECK_EQ(table->get_column_type(1), Variant::FLOAT);
		CHECK(table->get_cell(1, 1) == Variant(55.0));
		SIGNAL_DISCARD("column_edit_requested");

		CHECK(grid->apply_column_edit(1, DataTableGrid::COLUMN_ACTION_INSERT));
		CHECK_EQ(table->get_column_count(), 4);
		CHECK(table->get_column_name(1) == StringName("column_1"));
		CHECK_EQ(table->get_column_type(1), Variant::NIL);
		Dictionary options;
		options["name"] = "mana";
		options["type"] = int(Variant::INT);
		CHECK(grid->apply_column_edit(4, DataTableGrid::COLUMN_ACTION_INSERT, options));
		CHECK(table->get_column_name(4) == StringName("mana"));
		CHECK_EQ(table->get_column_type(4), Variant::INT);

		CHECK(grid->apply_column_edit(1, DataTableGrid::COLUMN_ACTION_REMOVE));
		CHECK_EQ(table->get_column_count(), 4);
		CHECK(table->get_column_name(1) == StringName("hp"));
	}

	SUBCASE("Without commit_edits the request is only reported") {
		grid->set_commit_edits(false);
		grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME | DataTableGrid::COLUMN_PERMISSION_RETYPE | DataTableGrid::COLUMN_PERMISSION_STRUCTURE);
		CHECK(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_RENAME, "title"));
		CHECK(table->get_column_name(0) == StringName("name"));
		Array args;
		args.push_back(Array({ 0, int(DataTableGrid::COLUMN_ACTION_RENAME), StringName("title") }));
		SIGNAL_CHECK("column_edit_requested", args);
		CHECK(grid->apply_column_edit(1, DataTableGrid::COLUMN_ACTION_RETYPE, int(Variant::STRING)));
		CHECK_EQ(table->get_column_type(1), Variant::INT);
		CHECK(grid->apply_column_edit(2, DataTableGrid::COLUMN_ACTION_REMOVE));
		CHECK_EQ(table->get_column_count(), 3);
	}

	SUBCASE("A taken name is reported to the owner of the edits, which tells why it is refused") {
		grid->set_commit_edits(false);
		grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME);
		CHECK(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_RENAME, "hp"));
		CHECK(table->get_column_name(0) == StringName("name"));
		Array args;
		args.push_back(Array({ 0, int(DataTableGrid::COLUMN_ACTION_RENAME), StringName("hp") }));
		SIGNAL_CHECK("column_edit_requested", args);
	}

	SUBCASE("Invalid names, read-only grids and columns are refused") {
		grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME | DataTableGrid::COLUMN_PERMISSION_RETYPE | DataTableGrid::COLUMN_PERMISSION_STRUCTURE);
		CHECK_FALSE(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_RENAME, "hp")); // Exists.
		CHECK_FALSE(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_RENAME, " ")); // Empty.
		CHECK_FALSE(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_RENAME, "name")); // Unchanged.
		CHECK_FALSE(grid->apply_column_edit(1, DataTableGrid::COLUMN_ACTION_RETYPE, int(Variant::INT))); // Unchanged.
		grid->set_column_editable(2, false);
		CHECK_FALSE(grid->apply_column_edit(2, DataTableGrid::COLUMN_ACTION_RENAME, "alive2"));
		grid->set_editable(false);
		CHECK_FALSE(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_RENAME, "title"));
		CHECK_FALSE(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_INSERT));
		SIGNAL_CHECK_FALSE("column_edit_requested");
	}

	SIGNAL_UNWATCH(grid, "column_edit_requested");
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] A double click on a title renames the column") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	const Vector2 title(grid->get_cell_rect(0, 1).position.x + 8, 6);

	SUBCASE("Not without the rename bit") {
		send_click(grid, title, true);
		CHECK(find_internal_child<LineEdit>(grid) == nullptr);
	}

	SUBCASE("Enter applies, Escape cancels") {
		grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME);
		send_click(grid, title, true);
		LineEdit *editor = find_internal_child<LineEdit>(grid);
		REQUIRE(editor != nullptr);
		CHECK(editor->get_text() == "hp");
		editor->set_text("health");
		editor->emit_signal(SNAME("text_submitted"), "health");
		CHECK(table->get_column_name(1) == StringName("health"));

		CHECK(grid->begin_rename_column(0));
		editor = find_internal_child<LineEdit>(grid);
		REQUIRE(editor != nullptr);
		editor->set_text("title");
		editor->grab_focus();
		SEND_GUI_KEY_EVENT(Key::ESCAPE);
		CHECK(table->get_column_name(0) == StringName("name"));
		CHECK(grid->begin_rename_column(0));
		grid->cancel_cell_edit();
		CHECK(grid->begin_rename_column(0));
	}

	SUBCASE("F2 with Shift renames the column of the cursor") {
		grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME);
		grid->select_cell(1, 2);
		grid->grab_focus();
		SEND_GUI_KEY_EVENT(Key::F2 | KeyModifierMask::SHIFT);
		LineEdit *editor = find_internal_child<LineEdit>(grid);
		REQUIRE(editor != nullptr);
		CHECK(editor->get_text() == "alive");
	}

	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] An empty or taken column name colors the title editor with the theme color (#893)") {
	CHECK(ThemeDB::get_singleton()->get_default_theme()->get_color("title_invalid_color", "DataTableGrid") == Color(1, 0.45, 0.4));
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	const Color own(0.2, 0.9, 0.3);
	grid->add_theme_color_override("title_invalid_color", own);
	grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME);
	for (const String &name : { String(), String("name") }) {
		REQUIRE(grid->begin_rename_column(1));
		LineEdit *editor = find_internal_child<LineEdit>(grid);
		REQUIRE(editor != nullptr);
		editor->set_text(name);
		editor->emit_signal(SNAME("text_submitted"), name);
		CHECK(editor->get_theme_color(SNAME("font_color")) == own);
		CHECK_FALSE(editor->get_tooltip_text().is_empty());
		CHECK(table->get_column_name(1) == StringName("hp"));
		grid->cancel_cell_edit();
	}
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] Another table while a column name is edited in a scrolled grid (#3416)") {
	Ref<DataTable> fewer;
	fewer.instantiate();
	fewer->add_column("only", Variant::STRING);
	Ref<DataTable> more = make_table();
	more->add_column("speed", Variant::INT);
	for (const Ref<DataTable> &other : { fewer, make_table(), more, Ref<DataTable>() }) {
		Ref<DataTable> table = make_table();
		DataTableGrid *grid = make_grid(table);
		grid->set_size(Size2(120, 300)); // Narrower than the columns.
		grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME);
		REQUIRE(grid->begin_rename_column(2));
		HScrollBar *scroll = find_internal_child<HScrollBar>(grid);
		REQUIRE(scroll != nullptr);
		REQUIRE(scroll->get_value() > 0);
		LineEdit *editor = find_internal_child<LineEdit>(grid);
		REQUIRE(editor != nullptr);
		editor->set_text("awake");
		// Closing the editor focuses the grid; a script may answer that with a new editor.
		grid->connect(SceneStringName(focus_entered), callable_mp(grid, &DataTableGrid::begin_rename_column).bind(0));

		grid->set_table(other);
		CHECK(grid->has_focus()); // Not a second editor.
		CHECK(editor->is_queued_for_deletion());
		CHECK(table->get_column_name(2) == StringName("alive"));
		memdelete(grid);
	}

	// A signal changes the grid while the editor opens.
	DataTableGrid *grid = make_grid(make_table());
	grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME);
	SUBCASE("focus_exited closes the new editor") {
		grid->grab_focus();
		grid->connect(SceneStringName(focus_exited), callable_mp(grid, &DataTableGrid::set_editable).bind(false));
		CHECK_FALSE(grid->begin_rename_column(0));
		LineEdit *editor = find_internal_child<LineEdit>(grid);
		REQUIRE(editor != nullptr);
		CHECK(editor->is_queued_for_deletion());
	}
	SUBCASE("focus_entered of the old editor opens another one") {
		REQUIRE(grid->begin_rename_column(2));
		grid->connect(SceneStringName(focus_entered), callable_mp(grid, &DataTableGrid::begin_rename_column).bind(0));
		CHECK(grid->begin_rename_column(1));
		LineEdit *editor = Object::cast_to<LineEdit>(grid->get_viewport()->gui_get_focus_owner());
		REQUIRE(editor != nullptr);
		CHECK(editor->get_text() == "hp");
	}
	SUBCASE("focus_entered of the old editor takes the table away") {
		REQUIRE(grid->begin_rename_column(2));
		grid->connect(SceneStringName(focus_entered), callable_mp(grid, &DataTableGrid::set_table).bind(Ref<DataTable>()));
		CHECK_FALSE(grid->begin_rename_column(1));
	}
	SUBCASE("selection_changed takes the table away from edit_cell()") {
		grid->connect("selection_changed", callable_mp(grid, &DataTableGrid::set_table).bind(Ref<DataTable>()));
		CHECK_FALSE(grid->edit_cell(0, 1));
		CHECK_FALSE(grid->is_editing());
	}
	SUBCASE("selection_changed takes the table away from a click on a cell") {
		grid->connect("selection_changed", callable_mp(grid, &DataTableGrid::set_table).bind(Ref<DataTable>()));
		send_click(grid, grid->get_cell_rect(0, 1).get_center());
		CHECK(grid->get_table().is_null());
	}
	const Ref<DataTable> table = grid->get_table();
	const Callable no_table = callable_mp(grid, &DataTableGrid::set_table).bind(Ref<DataTable>());
	SUBCASE("row_range_changed takes the table away from edit_cell()") {
		grid->set_row_limit(2);
		grid->select_cell(4, 1);
		grid->set_row_offset(0);
		grid->connect("row_range_changed", no_table);
		CHECK_FALSE(grid->edit_cell(4, 1));
	}
	SUBCASE("focus_entered takes the table away from an applied edit") {
		REQUIRE(grid->edit_cell(0, 1));
		grid->connect(SceneStringName(focus_entered), no_table);
		grid->submit_cell_edit(99);
		CHECK(table->get_cell(0, 1) == Variant(40));
	}
	SUBCASE("A signal takes the table away from a paste") {
		grid->grab_focus();
		grid->select_cell(4, 0);
		SUBCASE("cells_changed") {
			table->connect("cells_changed", no_table.unbind(4));
			DisplayServer::get_singleton()->clipboard_set("Bard\t61");
		}
		SUBCASE("cells_pasted") {
			grid->connect("cells_pasted", no_table.unbind(3));
			DisplayServer::get_singleton()->clipboard_set("Bard\tabc");
		}
		SEND_GUI_KEY_EVENT(Key::V | KeyModifierMask::CMD_OR_CTRL);
		CHECK(table->get_cell(4, 0) == Variant("Bard"));
		CHECK(table->get_cell(4, 1) == Variant(50));
	}
	SUBCASE("cell_edited takes the grid out of the tree on Enter") {
		REQUIRE(grid->edit_cell(0, 0));
		grid->set_cell_edit_value("Bard");
		grid->connect("cell_edited", callable_mp(grid->get_parent(), &Node::remove_child).bind(grid).unbind(3));
		SEND_GUI_KEY_EVENT(Key::ENTER);
		CHECK_FALSE(grid->is_inside_tree());
		CHECK(table->get_cell(0, 0) == Variant("Bard"));
	}
	SUBCASE("Another cell at the same place is not edited") {
		grid->connect("selection_changed", callable_mp(table.ptr(), &DataTable::remove_column).bind(0));
		CHECK_FALSE(grid->edit_cell(0, 1));
		CHECK(table->get_cell(0, 1) == Variant(true)); // "alive" moved there.
	}
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] The type menu retypes a column and asks before cells are lost") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RETYPE);
	const Rect2 cell = grid->get_cell_rect(0, 0);
	const Vector2 type_position(cell.get_end().x - 10, 6);

	send_click(grid, type_position);
	PopupMenu *type_menu = find_internal_child<PopupMenu>(grid);
	REQUIRE(type_menu != nullptr);
	CHECK_EQ(grid->get_sort_column(), DataTableGrid::SORT_COLUMN_NONE); // The type does not sort.
	CHECK_GT(type_menu->get_item_count(), 10);
	CHECK(type_menu->is_item_checked(type_menu->get_item_index(Variant::STRING)));

	// Lossless: applied at once (the names are text, so to StringName).
	type_menu->emit_signal(SceneStringName(id_pressed), int(Variant::STRING_NAME));
	CHECK_EQ(table->get_column_type(0), Variant::STRING_NAME);
	CHECK(table->get_cell(0, 0) == Variant(StringName("Archer")));
	type_menu->emit_signal(SceneStringName(id_pressed), int(Variant::STRING));

	// Lossy: the grid asks, the table changes only after the confirmation.
	type_menu->emit_signal(SceneStringName(id_pressed), int(Variant::INT));
	CHECK_EQ(table->get_column_type(0), Variant::STRING);
	ConfirmationDialog *dialog = find_internal_child<ConfirmationDialog>(grid);
	REQUIRE(dialog != nullptr);
	dialog->emit_signal(SceneStringName(confirmed));
	CHECK_EQ(table->get_column_type(0), Variant::INT);
	CHECK_FALSE(table->has_cell(0, 0));

	memdelete(grid);
}

class TextColumnsGrid : public DataTableGrid {
protected:
	PackedInt32Array _get_column_types(int p_column) const override {
		return PackedInt32Array({ Variant::STRING, Variant::INT });
	}
};

TEST_CASE("[SceneTree][DataTableGrid] The column menu and the offered types") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	PopupMenu *menu = grid->get_column_menu();
	REQUIRE(menu != nullptr);
	CHECK_EQ(grid->get_column_menu(), menu);
	CHECK_GT(menu->get_item_count(), 5);

	grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RENAME | DataTableGrid::COLUMN_PERMISSION_STRUCTURE);
	send_click(grid, Vector2(grid->get_cell_rect(0, 1).position.x + 8, 6), false, MouseButton::RIGHT);
	CHECK_EQ(grid->get_column_menu_column(), 1);
	// Insert left creates a column at the clicked place.
	menu->emit_signal(SceneStringName(id_pressed), 4);
	CHECK_EQ(table->get_column_count(), 4);
	CHECK(table->get_column_name(1) == StringName("column_1"));
	memdelete(grid);

	TextColumnsGrid *text_grid = memnew(TextColumnsGrid);
	text_grid->set_size(Size2(400, 300));
	text_grid->set_table(make_table());
	SceneTree::get_singleton()->get_root()->add_child(text_grid);
	text_grid->set_column_edit(DataTableGrid::COLUMN_PERMISSION_RETYPE);
	send_click(text_grid, Vector2(text_grid->get_cell_rect(0, 0).get_end().x - 10, 6));
	PopupMenu *type_menu = find_internal_child<PopupMenu>(text_grid);
	REQUIRE(type_menu != nullptr);
	CHECK_EQ(type_menu->get_item_count(), 2);
	memdelete(text_grid);
}

TEST_CASE("[SceneTree][DataTableGrid] The filter maps the shown rows to the table rows") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	SIGNAL_WATCH(grid, "filter_changed");

	SUBCASE("Text matches case-insensitively in every column") {
		grid->set_filter_text("K"); // Knight, Monk.
		CHECK_EQ(grid->get_shown_row_count(), 2);
		CHECK_EQ(grid->get_table_row(0), 1);
		CHECK_EQ(grid->get_table_row(1), 4);
		CHECK_EQ(grid->get_view_row(4), 1);
		CHECK_EQ(grid->get_view_row(0), -1);
		CHECK_FALSE(grid->edit_cell(0, 0));
		Array args;
		args.push_back(Array());
		SIGNAL_CHECK("filter_changed", args);

		grid->set_filter_text("5"); // 55, 35, 50 in hp.
		CHECK_EQ(grid->get_shown_row_count(), 3);
	}

	SUBCASE("One column, and case") {
		grid->set_filter("5", 0);
		CHECK_EQ(grid->get_filter_column(), 0);
		CHECK_EQ(grid->get_shown_row_count(), 0);
		grid->set_filter("5", 1);
		CHECK_EQ(grid->get_shown_row_count(), 3);
		grid->set_filter("k", DataTableGrid::FILTER_ALL_COLUMNS);
		CHECK_EQ(grid->get_shown_row_count(), 2);
		grid->set_filter_case_sensitive(true); // Only Monk has a lower-case k.
		CHECK_EQ(grid->get_shown_row_count(), 1);
		CHECK_EQ(grid->get_table_row(0), 4);
		grid->set_filter("K");
		CHECK_EQ(grid->get_shown_row_count(), 1);
		CHECK_EQ(grid->get_table_row(0), 1);
	}

	SUBCASE("Sorting orders the shown rows, clearing shows every row") {
		grid->set_filter_text("5");
		grid->set_sort_column(1);
		grid->set_sort_order(DataTable::SORT_ORDER_DESCENDING);
		CHECK_EQ(grid->get_table_row(0), 1); // 55
		CHECK_EQ(grid->get_table_row(1), 4); // 50
		CHECK_EQ(grid->get_table_row(2), 3); // 35
		grid->set_filter_text(String());
		CHECK_EQ(grid->get_shown_row_count(), 5);
	}

	SUBCASE("New rows stay shown, a reload filters again") {
		grid->set_filter_text("Mage");
		CHECK_EQ(grid->get_shown_row_count(), 1);
		Dictionary row;
		row["name"] = "Bard";
		table->add_row(row);
		CHECK_EQ(grid->get_shown_row_count(), 2);
		table->add_column("mana", Variant::INT); // columns_changed.
		CHECK_EQ(grid->get_shown_row_count(), 1);
		table->remove_rows(2, 1);
		CHECK_EQ(grid->get_shown_row_count(), 0);
	}

	SUBCASE("The filter column follows its column, and falls back to all columns when it is removed") {
		grid->set_filter("5", 1);
		CHECK_EQ(grid->get_shown_row_count(), 3);
		table->add_column("mana", Variant::INT, 0);
		CHECK_EQ(grid->get_filter_column(), 2);
		CHECK_EQ(grid->get_shown_row_count(), 3);
		table->remove_column(0);
		CHECK_EQ(grid->get_filter_column(), 1);
		table->remove_column(1);
		CHECK_EQ(grid->get_filter_column(), DataTableGrid::FILTER_ALL_COLUMNS);
		CHECK_EQ(grid->get_shown_row_count(), 0);
	}

	SUBCASE("A filter set before the table applies to it") {
		DataTableGrid *other = memnew(DataTableGrid);
		other->set_filter("rogue");
		other->set_table(table);
		CHECK_EQ(other->get_shown_row_count(), 1);
		memdelete(other);
	}

	SIGNAL_UNWATCH(grid, "filter_changed");
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] A script or subclass decides which rows match") {
	Ref<DataTable> table = make_table();
	PrefixFilterGrid *grid = memnew(PrefixFilterGrid);
	grid->set_size(Size2(400, 300));
	grid->set_table(table);
	SceneTree::get_singleton()->get_root()->add_child(grid);
	grid->set_filter_text("M"); // Mage, Monk by their prefix; "Knight" has no M prefix.
	CHECK_EQ(grid->get_shown_row_count(), 2);
	CHECK_EQ(grid->get_table_row(0), 2);
	CHECK_EQ(grid->get_table_row(1), 4);
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] SELECTION_KIND_NONE selects nothing") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	grid->select_row(1);
	CHECK_EQ(grid->get_selected_rows().size(), 1);
	grid->set_select_mode(DataTableGrid::SELECTION_KIND_NONE);
	CHECK(grid->get_selected_rows().is_empty());
	CHECK_EQ(grid->get_selected_cell(), Vector2i(-1, -1));

	SIGNAL_WATCH(grid, "selection_changed");
	grid->select_row(2);
	grid->select_cell(2, 1);
	send_click(grid, grid->get_cell_rect(2, 1).get_center());
	CHECK(grid->get_selected_rows().is_empty());
	CHECK_FALSE(grid->is_row_selected(2));
	SIGNAL_CHECK_FALSE("selection_changed");
	grid->grab_focus();
	SEND_GUI_KEY_EVENT(Key::A | KeyModifierMask::CMD_OR_CTRL);
	SEND_GUI_KEY_EVENT(Key::DOWN);
	CHECK(grid->get_selected_rows().is_empty());
	SIGNAL_CHECK_FALSE("selection_changed");
	SIGNAL_UNWATCH(grid, "selection_changed");

	// A cell can still be edited from code.
	CHECK(grid->edit_cell(0, 1));
	grid->submit_cell_edit(41);
	CHECK(table->get_cell(0, 1) == Variant(41));
	memdelete(grid);
}

static void _ignore_row_drop(int p_row, int p_column, const Variant &p_value) {}

static Ref<DataTable> make_drop_table() {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("any", Variant::STRING);
	table->add_column("image", Variant::STRING);
	table->add_column("tex", Variant::STRING);
	table->add_column("count", Variant::INT);
	table->add_column("kind", Variant::INT);
	const Ref<DataLayout> schema = table->get_layout();
	schema->get_column("image")->set_kind(DataLayoutColumn::KIND_RESOURCE_PATH);
	schema->get_column("tex")->set_value_type(Variant::OBJECT);
	schema->get_column("tex")->set_kind(DataLayoutColumn::KIND_RESOURCE_PATH);
	schema->get_column("tex")->set_object_class("Texture2D");
	schema->get_column("kind")->set_kind(DataLayoutColumn::KIND_ENUM);
	schema->get_column("kind")->set_enum_names(String("Speaker:0,Dialogue:1,Narrative:5").split(","));
	Dictionary row;
	row["kind"] = 1;
	table->add_row(row);
	table->add_row(row);
	return table;
}

TEST_CASE("[SceneTree][DataTableGrid] A drop that no cell takes requests a new row") {
	Ref<DataTable> table = make_drop_table();
	DataTableGrid *grid = make_grid(table);
	grid->set_size(Size2(1500, 300)); // At 400 px the count column lies right of the grid, where no cell is.
	const Rect2 last_row = grid->get_cell_rect(1, 0);
	const Point2 below_rows = last_row.get_center() + Point2(0, last_row.size.y * 2);
	const Point2 count_cell = grid->get_cell_rect(1, 3).get_center();
	REQUIRE(Rect2(Point2(), grid->get_size()).has_point(below_rows));
	REQUIRE(Rect2(Point2(), grid->get_size()).has_point(count_cell));

	// Without a connection the drop is refused, as before.
	CHECK_FALSE(grid->can_drop_data(below_rows, "res://a/b.tres"));
	CHECK_FALSE(grid->can_drop_data(count_cell, "res://a/b.tres"));

	SIGNAL_WATCH(grid, "row_drop_requested");
	grid->connect("row_drop_requested", callable_mp_static(&_ignore_row_drop));
	// A cell that refuses the data does not add a row.
	CHECK_FALSE(grid->can_drop_data(count_cell, "res://a/b.tres"));
	CHECK_FALSE(grid->can_drop_data(below_rows, "plain text"));
	// A row number takes no data, so the drop adds a row.
	CHECK(grid->can_drop_data(Point2(grid->get_cell_rect(1, 0).position.x - 4, grid->get_cell_rect(1, 0).get_center().y), "res://a/b.tres"));
	grid->drop_data(below_rows, "res://a/b.tres");
	Array args;
	args.push_back(Array({ 2, 0, "res://a/b.tres" }));
	SIGNAL_CHECK("row_drop_requested", args);
	CHECK(table->get_row_count() == 2); // The grid does not add the row itself.
	SIGNAL_UNWATCH(grid, "row_drop_requested");
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] A dropped path is written to the cell if the column takes it") {
	Ref<DataTable> table = make_drop_table();
	DataTableGrid *grid = make_grid(table);
	grid->set_size(Size2(1500, 300)); // The count column lies inside the grid.
	SIGNAL_WATCH(grid, "cell_edited");
	const Point2 any_cell = grid->get_cell_rect(1, 0).get_center();
	const Point2 image_cell = grid->get_cell_rect(1, 1).get_center();

	CHECK(grid->can_drop_data(any_cell, "res://a/b.tres"));
	CHECK(grid->can_drop_data(any_cell, PackedStringArray({ "res://a/c.png", "res://x.png" })));
	grid->drop_data(any_cell, PackedStringArray({ "res://a/c.png", "res://x.png" }));
	CHECK(table->get_cell(1, 0) == Variant("res://a/c.png"));
	Array args;
	args.push_back(Array({ 1, 0, "res://a/c.png" }));
	SIGNAL_CHECK("cell_edited", args);
	CHECK_FALSE(table->has_cell(0, 0));

	// Not a resource path, and a column of another type.
	CHECK_FALSE(grid->can_drop_data(any_cell, "plain text"));
	CHECK_FALSE(grid->can_drop_data(any_cell, 5));
	CHECK_FALSE(grid->can_drop_data(grid->get_cell_rect(1, 3).get_center(), "res://a/b.tres"));
	// Between the cells and over a title nothing is dropped.
	CHECK_FALSE(grid->can_drop_data(Point2(2, 2), "res://a/b.tres"));

	SUBCASE("File hint: only the listed extensions") {
		CHECK(grid->can_drop_data(image_cell, "res://pic.PNG"));
		CHECK(grid->can_drop_data(image_cell, "res://pic.jpg"));
	}

	SUBCASE("Resource type hint: only resources of the type") {
		// A path that is no file has no resource type.
		CHECK_FALSE(grid->can_drop_data(grid->get_cell_rect(1, 2).get_center(), "res://missing_texture.tres"));
	}

	SUBCASE("Read-only grids and columns take no drop") {
		grid->set_column_editable(0, false);
		CHECK_FALSE(grid->can_drop_data(any_cell, "res://a/b.tres"));
		grid->set_column_editable(0, true);
		grid->set_editable(false);
		CHECK_FALSE(grid->can_drop_data(any_cell, "res://a/b.tres"));
	}

	SUBCASE("Without commit_edits the drop is only reported") {
		grid->set_commit_edits(false);
		grid->drop_data(any_cell, "res://only.tres");
		CHECK(table->get_cell(1, 0) == Variant("res://a/c.png")); // Reported by cell_edited; the owner writes it.
	}

	SIGNAL_UNWATCH(grid, "cell_edited");
	memdelete(grid);
}

class StringDropGrid : public DataTableGrid {
protected:
	Variant _get_drop_value(int p_row, int p_column, const Variant &p_data) const override {
		return p_data.get_type() == Variant::DICTIONARY ? Variant(String(Dictionary(p_data).get("name", ""))) : Variant();
	}
};

TEST_CASE("[SceneTree][DataTableGrid] A subclass decides what a drop writes") {
	Ref<DataTable> table = make_drop_table();
	StringDropGrid *grid = memnew(StringDropGrid);
	grid->set_size(Size2(400, 300));
	grid->set_table(table);
	SceneTree::get_singleton()->get_root()->add_child(grid);
	Dictionary data;
	data["name"] = "dropped";
	const Point2 cell = grid->get_cell_rect(0, 0).get_center();
	CHECK(grid->can_drop_data(cell, data));
	CHECK_FALSE(grid->can_drop_data(cell, "res://a.tres"));
	grid->drop_data(cell, data);
	CHECK(table->get_cell(0, 0) == Variant("dropped"));
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] An enum column edits with a list of names and stores the values") {
	Ref<DataTable> table = make_drop_table();
	DataTableGrid *grid = make_grid(table);
	grid->set_size(Size2(1500, 300));
	const Point2 cell = grid->get_cell_rect(0, 4).get_center();
	CHECK(grid->get_tooltip(cell) == "Dialogue"); // The cell shows the name of the value 1.

	CHECK(grid->edit_cell(0, 4));
	OptionButton *list = find_internal_child<OptionButton>(grid);
	REQUIRE(list != nullptr);
	REQUIRE_EQ(list->get_item_count(), 3);
	CHECK(list->get_item_text(0) == "Speaker");
	CHECK(list->get_item_text(2) == "Narrative");
	CHECK_EQ(list->get_selected(), 1);
	list->select(2);
	list->emit_signal(SceneStringName(item_selected), 2);
	CHECK_FALSE(grid->is_editing());
	CHECK(table->get_cell(0, 4) == Variant(5));
	CHECK(grid->get_tooltip(cell) == "Narrative");
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] Plural forms are text, never PackedStringArray(...)") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("key", Variant::STRING);
	table->add_column("en", Variant::NIL);
	table->add_row(Dictionary{ { "key", "apple" }, { "en", PackedStringArray({ "apple", "apples" }) } });
	DataTableGrid *grid = make_grid(table);
	grid->set_size(Size2(600, 300));
	grid->set_select_mode(DataTableGrid::SELECTION_KIND_CELLS);
	CHECK(grid->get_tooltip(grid->get_cell_rect(0, 1).get_center()) == "apple\napples");

	grid->grab_focus();
	grid->select_cell(0, 1);
	SEND_GUI_KEY_EVENT(Key::C | KeyModifierMask::CMD_OR_CTRL);
	const String copied = DisplayServer::get_singleton()->clipboard_get();
	CHECK_FALSE(copied.contains("PackedStringArray"));
	CHECK(copied.replace("\r\n", "\n").strip_edges() == "\"apple\napples\"");

	DisplayServer::get_singleton()->clipboard_set("\"one\ntwo\ntwos\"");
	SEND_GUI_KEY_EVENT(Key::V | KeyModifierMask::CMD_OR_CTRL);
	CHECK(table->get_cell(0, 1) == Variant(PackedStringArray({ "one", "two", "twos" })));
	memdelete(grid);
}

class PluralTextGrid : public DataTableGrid {
public:
	String get_text(int p_row, int p_column) const { return _get_cell_text(p_row, p_column); }
};

TEST_CASE("[SceneTree][DataTableGrid] Plural forms show as one line with a middle dot") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("key", Variant::STRING);
	table->add_column("en", Variant::NIL);
	table->add_row(Dictionary{ { "key", "apple" }, { "en", PackedStringArray({ "an apple", "apples" }) } });
	table->add_row(Dictionary{ { "key", "pear" }, { "en", PackedStringArray() } });
	PluralTextGrid *grid = memnew(PluralTextGrid);
	grid->set_table(table);
	CHECK(grid->get_text(0, 1) == String(U"an apple \u00B7 apples"));
	CHECK(grid->get_text(1, 1).is_empty());
	memdelete(grid);
}

class MillisecondGrid : public DataTableGrid {
protected:
	String _get_cell_text(int p_row, int p_column) const override {
		return p_column == 0 ? itos(int(double(get_table()->get_cell(p_row, p_column)) * 1000.0)) + "ms" : DataTableGrid::_get_cell_text(p_row, p_column);
	}

	Variant _parse_cell_text(int p_row, int p_column, const String &p_text) const override {
		return p_column == 0 && p_text.ends_with("ms") ? Variant(p_text.trim_suffix("ms").to_float() / 1000.0) : Variant();
	}

	// The float column is shown in milliseconds: it is edited as text, not in a SpinBox.
	bool _has_own_float_text(int p_column) const override {
		return p_column == 0;
	}
};

TEST_CASE("[SceneTree][DataTableGrid] A subclass shows and reads cell values in its own text format") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("time", Variant::FLOAT);
	table->add_column("name", Variant::STRING);
	Dictionary row;
	row["time"] = 1.5;
	row["name"] = "a";
	table->add_row(row);
	table->add_row(row);
	MillisecondGrid *grid = memnew(MillisecondGrid);
	grid->set_size(Size2(400, 300));
	grid->set_table(table);
	SceneTree::get_singleton()->get_root()->add_child(grid);
	CHECK(grid->get_tooltip(grid->get_cell_rect(0, 0).get_center()) == "1500ms");
	CHECK(grid->get_tooltip(grid->get_cell_rect(0, 1).get_center()) == "a");

	CHECK(grid->edit_cell(0, 0));
	LineEdit *editor = find_internal_child<LineEdit>(grid);
	REQUIRE(editor != nullptr);
	CHECK(editor->get_text() == "1500ms");
	editor->set_text("2500ms");
	editor->emit_signal(SceneStringName(text_changed), "2500ms");
	CHECK(grid->edit_cell(1, 1)); // Applies the edit of the first cell.
	CHECK(double(table->get_cell(0, 0)) == doctest::Approx(2.5));
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] A float column without a range edits in a SpinBox") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("speed", Variant::FLOAT);
	Dictionary row;
	row["speed"] = 1.23456;
	table->add_row(row);
	DataTableGrid *grid = memnew(DataTableGrid);
	grid->set_size(Size2(400, 300));
	grid->set_table(table);
	SceneTree::get_singleton()->get_root()->add_child(grid);
	CHECK(grid->edit_cell(0, 0));
	SpinBox *spin = find_internal_child<SpinBox>(grid);
	REQUIRE(spin != nullptr);
	CHECK(spin->get_value() == doctest::Approx(1.23456)); // Not rounded to the arrow step.
	CHECK(spin->get_line_edit()->get_text() == "1.23456"); // All decimals shown, none added.
	CHECK(spin->get_custom_arrow_step() == doctest::Approx(0.001));
	CHECK(spin->is_greater_allowed());
	CHECK(spin->is_lesser_allowed());
	memdelete(grid);
}

// A table with one INT column "id" (rows, rows - 1, ... 1), so sorting by id reverses the table rows.
static Ref<DataTable> make_big_table(int p_rows) {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("id", Variant::INT);
	TypedArray<Dictionary> rows;
	for (int i = 0; i < p_rows; i++) {
		Dictionary row;
		row["id"] = p_rows - i;
		rows.push_back(row);
	}
	table->add_rows(rows);
	return table;
}

TEST_CASE("[SceneTree][DataTableGrid] Select all is one range and counts without a row list") {
	const int rows = 20000;
	Ref<DataTable> table = make_big_table(rows);
	DataTableGrid *grid = make_grid(table);
	grid->grab_focus();
	grid->select_cell(0, 0);
	CHECK(grid->get_selected_row_count() == 1);

	SUBCASE("Ctrl+A selects every row") {
		SEND_GUI_KEY_EVENT(Key::A | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_selected_row_count() == rows);
		CHECK(grid->is_row_selected(0));
		CHECK(grid->is_row_selected(rows - 1));
		CHECK(grid->get_selected_rows().size() == rows);
		SEND_GUI_KEY_EVENT(Key::DOWN);
		CHECK(grid->get_selected_row_count() == 1);
	}

	SUBCASE("The filter takes the hidden rows out and select all skips them") {
		grid->set_filter_text("1");
		const int shown = grid->get_shown_row_count();
		CHECK(shown < rows);
		SEND_GUI_KEY_EVENT(Key::A | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_selected_row_count() == shown);
		CHECK(grid->get_selected_rows().size() == shown);
		grid->set_filter_text("");
		CHECK(grid->get_selected_row_count() == shown); // Rows shown again are not selected.
	}

	SUBCASE("A shift selection in a sorted view selects the rows it shows") {
		grid->set_sort_column(0); // Row rows - 1 is the first view row.
		grid->select_cell(rows - 1, 0);
		SEND_GUI_KEY_EVENT(Key::DOWN | KeyModifierMask::SHIFT);
		SEND_GUI_KEY_EVENT(Key::DOWN | KeyModifierMask::SHIFT);
		CHECK(grid->get_selected_row_count() == 3);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ rows - 3, rows - 2, rows - 1 }));
	}

	SUBCASE("Rows removed and inserted keep the count") {
		SEND_GUI_KEY_EVENT(Key::A | KeyModifierMask::CMD_OR_CTRL);
		table->remove_rows(10, 5);
		CHECK(grid->get_selected_row_count() == rows - 5);
		table->insert_row(0);
		CHECK(grid->get_selected_row_count() == rows - 5); // The new row is not selected.
		CHECK_FALSE(grid->is_row_selected(0));
		CHECK(grid->is_row_selected(1));
	}

	SUBCASE("Cells mode counts the rows of the rectangle") {
		grid->set_select_mode(DataTableGrid::SELECTION_KIND_CELLS);
		grid->select_cell(5, 0);
		SEND_GUI_KEY_EVENT(Key::DOWN | KeyModifierMask::SHIFT);
		SEND_GUI_KEY_EVENT(Key::DOWN | KeyModifierMask::SHIFT);
		CHECK(grid->get_selected_row_count() == 3);
		SEND_GUI_KEY_EVENT(Key::A | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_selected_row_count() == rows);
	}
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] row_offset and row_limit show a page of the view") {
	Ref<DataTable> table = make_table(); // 5 rows.
	DataTableGrid *grid = make_grid(table);
	grid->grab_focus();
	CHECK(grid->get_row_offset() == 0);
	CHECK(grid->get_row_limit() == 0);
	const float top = grid->get_cell_rect(0, 0).position.y;

	SUBCASE("A page starts at the top and the table keeps all its rows") {
		grid->set_row_limit(2);
		grid->set_row_offset(2);
		CHECK(grid->get_cell_rect(2, 0).position.y == doctest::Approx(top));
		CHECK(grid->get_cell_rect(3, 0).position.y > grid->get_cell_rect(2, 0).position.y);
		CHECK(grid->get_shown_row_count() == 5);
		CHECK(grid->get_table_row(4) == 4);
	}

	SUBCASE("Sorting covers the whole table, the page is a window of the sorted order") {
		grid->set_sort_column(1); // hp: 30 (row 2), 35 (3), 40 (0), 50 (4), 55 (1).
		grid->set_row_limit(2);
		grid->set_row_offset(2);
		CHECK(grid->get_table_row(2) == 0);
		CHECK(grid->get_cell_rect(0, 0).position.y == doctest::Approx(top)); // Table row 0 is the first row of the page.
	}

	SUBCASE("Keys stay on the page and Ctrl+PageDown and Ctrl+PageUp step pages") {
		grid->set_row_limit(2);
		grid->select_cell(1, 0);
		SEND_GUI_KEY_EVENT(Key::DOWN);
		CHECK(grid->get_selected_cell().y == 1); // Last row of the page.
		SEND_GUI_KEY_EVENT(Key::PAGEDOWN | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_row_offset() == 2);
		SEND_GUI_KEY_EVENT(Key::DOWN);
		CHECK(grid->get_selected_cell().y == 2); // First row of the new page.
		SEND_GUI_KEY_EVENT(Key::PAGEDOWN | KeyModifierMask::CMD_OR_CTRL);
		SEND_GUI_KEY_EVENT(Key::PAGEDOWN | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_row_offset() == 4);
		SEND_GUI_KEY_EVENT(Key::PAGEUP | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_row_offset() == 2);
		SEND_GUI_KEY_EVENT(Key::END);
		CHECK(grid->get_selected_cell().y == 3);
		SEND_GUI_KEY_EVENT(Key::HOME);
		CHECK(grid->get_selected_cell().y == 2);
	}

	SUBCASE("Ctrl+PageDown stops on the last page") {
		grid->set_row_limit(3); // Pages 0-2 and 3-4.
		SEND_GUI_KEY_EVENT(Key::PAGEDOWN | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_row_offset() == 3);
		SEND_GUI_KEY_EVENT(Key::PAGEDOWN | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_row_offset() == 3); // Not 4 (the last row).
		SEND_GUI_KEY_EVENT(Key::PAGEUP | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_row_offset() == 0);
		grid->set_row_limit(5); // One page: nothing to step to.
		SEND_GUI_KEY_EVENT(Key::PAGEDOWN | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_row_offset() == 0);
	}

	SUBCASE("Ctrl+PageUp and Ctrl+PageDown snap to the grid of pages") {
		grid->set_row_limit(2);
		grid->set_row_range(1, 2); // A script set an offset between the pages.
		SEND_GUI_KEY_EVENT(Key::PAGEDOWN | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_row_offset() == 2);
		grid->set_row_offset(3);
		SEND_GUI_KEY_EVENT(Key::PAGEUP | KeyModifierMask::CMD_OR_CTRL);
		CHECK(grid->get_row_offset() == 2);
	}

	SUBCASE("The page follows rows removed from under it") {
		grid->set_row_limit(2);
		grid->set_row_offset(4); // The last page holds one row.
		table->remove_rows(3, 2);
		CHECK(grid->get_shown_row_count() == 3);
		CHECK(grid->get_row_offset() == 2); // The new last page.
		table->remove_rows(0, 3);
		CHECK(grid->get_row_offset() == 0);
		CHECK(grid->get_row_limit() == 2);
	}

	SUBCASE("An empty page does not move the cursor") {
		grid->set_row_limit(2);
		grid->select_cell(0, 0);
		grid->set_row_offset(4);
		grid->set_row_limit(1);
		grid->set_row_range(9, 1); // Past the last row (a script).
		SEND_GUI_KEY_EVENT(Key::DOWN);
		SEND_GUI_KEY_EVENT(Key::END);
		CHECK(grid->get_selected_cell().y == 0);
		CHECK(grid->get_row_offset() == 9);
	}

	SUBCASE("Shift steps in a sorted view extend and shrink the range") {
		grid->set_sort_column(1); // By hp: table rows 2, 3, 0, 4, 1.
		const auto rows_of_view = [&](int p_first, int p_last) {
			PackedInt32Array rows;
			for (int view_row = p_first; view_row <= p_last; view_row++) {
				rows.push_back(grid->get_table_row(view_row));
			}
			rows.sort();
			return rows;
		};
		const auto selected = [&]() {
			PackedInt32Array rows = grid->get_selected_rows();
			rows.sort();
			return rows;
		};
		grid->select_cell(grid->get_table_row(1), 0);
		SEND_GUI_KEY_EVENT(Key::DOWN | KeyModifierMask::SHIFT);
		SEND_GUI_KEY_EVENT(Key::DOWN | KeyModifierMask::SHIFT);
		CHECK(selected() == rows_of_view(1, 3));
		SEND_GUI_KEY_EVENT(Key::UP | KeyModifierMask::SHIFT);
		CHECK(selected() == rows_of_view(1, 2));
		SEND_GUI_KEY_EVENT(Key::UP | KeyModifierMask::SHIFT);
		SEND_GUI_KEY_EVENT(Key::UP | KeyModifierMask::SHIFT); // Crosses the anchor.
		CHECK(selected() == rows_of_view(0, 1));
		SEND_GUI_KEY_EVENT(Key::END | KeyModifierMask::SHIFT);
		CHECK(selected() == rows_of_view(1, 4));
		grid->select_row(grid->get_table_row(2), false); // Another way to change the selection: the next step starts afresh.
		SEND_GUI_KEY_EVENT(Key::UP | KeyModifierMask::SHIFT);
		CHECK(grid->get_selected_row_count() == selected().size());
		CHECK(grid->get_selected_row_count() >= 2);
	}

	SUBCASE("The selected rows of the page in a sorted view") {
		grid->set_sort_column(1);
		grid->set_sort_order(DataTable::SORT_ORDER_DESCENDING);
		grid->set_row_limit(2);
		grid->select_row(0);
		grid->select_row(1, false);
		grid->select_row(4, false);
		int expected = 0;
		for (const int row : { 0, 1, 4 }) {
			expected += grid->get_view_row(row) < 2 ? 1 : 0;
		}
		CHECK(grid->get_selected_row_count_on_page() == expected);
		grid->set_row_offset(2);
		CHECK(grid->get_selected_row_count_on_page() == 3 - expected - (grid->get_view_row(0) >= 4 || grid->get_view_row(1) >= 4 || grid->get_view_row(4) >= 4 ? 1 : 0));
	}

	SUBCASE("The selected rows of the page") {
		grid->set_row_limit(2);
		CHECK(grid->get_selected_row_count_on_page() == 0);
		grid->select_row(0);
		grid->select_row(3, false);
		CHECK(grid->get_selected_row_count() == 2);
		CHECK(grid->get_selected_row_count_on_page() == 1);
		grid->set_row_offset(2);
		CHECK(grid->get_selected_row_count_on_page() == 1);
		grid->set_row_range(0, 0);
		CHECK(grid->get_selected_row_count_on_page() == 2);
	}

	SUBCASE("Selecting a row on another page shows its page") {
		grid->set_row_limit(2);
		grid->select_row(4);
		grid->ensure_cell_visible(4, 0);
		CHECK(grid->get_row_offset() == 4);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 4 }));
	}

	SUBCASE("The selection stays in table rows across pages") {
		grid->set_row_limit(2);
		grid->select_row(0);
		grid->select_row(1, false);
		grid->set_row_offset(2);
		CHECK(grid->get_selected_row_count() == 2);
		grid->select_row(3, false);
		grid->set_row_offset(0);
		CHECK(grid->get_selected_rows() == PackedInt32Array({ 0, 1, 3 }));
	}

	SUBCASE("An offset after the last row shows no rows") {
		grid->set_row_limit(2);
		grid->set_row_offset(10);
		CHECK(grid->get_shown_row_count() == 5);
		CHECK(grid->get_selected_row_count() == 0);
	}
	memdelete(grid);
}

TEST_CASE("[SceneTree][DataTableGrid] The row header column: menu action, hidden cursor column, duplicate key tooltip") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	grid->grab_focus();

	CHECK(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_ROW_HEADER, true));
	CHECK(table->get_key_column() == StringName("name"));
	CHECK_FALSE(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_ROW_HEADER, true)); // Already the key.
	CHECK_FALSE(grid->apply_column_edit(2, DataTableGrid::COLUMN_ACTION_ROW_HEADER, true)); // bool: not a key type.

	SUBCASE("The cursor skips the key column") {
		grid->select_cell(0, 1);
		SEND_GUI_KEY_EVENT(Key::LEFT);
		CHECK(grid->get_selected_cell().x == 1);
		SEND_GUI_KEY_EVENT(Key::HOME);
		CHECK(grid->get_selected_cell().x == 1);
	}

	SUBCASE("A cursor on the new key column moves off it") {
		grid->select_cell(0, 1);
		CHECK(grid->apply_column_edit(1, DataTableGrid::COLUMN_ACTION_ROW_HEADER, true));
		CHECK(grid->get_selected_cell().x != 1);
	}

	SUBCASE("A key of an earlier row has a tooltip in the gutter") {
		table->set_cell(3, 0, "Archer");
		const Point2 gutter(grid->get_cell_rect(3, 1).position.x - 4, grid->get_cell_rect(3, 1).get_center().y);
		CHECK(grid->get_tooltip(gutter).contains("Archer"));
	}

	CHECK(grid->apply_column_edit(0, DataTableGrid::COLUMN_ACTION_ROW_HEADER, false));
	CHECK(table->get_key_column() == StringName());
	memdelete(grid);
}

// Records each cells_refused of a grid.
class RefusalRecorder : public Object {
public:
	int count = 0;
	PackedInt32Array rows;
	PackedInt32Array columns;
	PackedStringArray texts;
	String message;
	void record(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const PackedStringArray &p_texts, const String &p_message) {
		count++;
		rows = p_rows;
		columns = p_columns;
		texts = p_texts;
		message = p_message;
	}
};

TEST_CASE("[SceneTree][DataTableGrid] A text that is no value of a typed column is refused with the reason (#877 R7)") {
	Ref<DataTable> table = make_table();
	DataTableGrid *grid = make_grid(table);
	grid->grab_focus();
	RefusalRecorder refusals;
	grid->connect("cells_refused", callable_mp(&refusals, &RefusalRecorder::record));
	SIGNAL_WATCH(grid, "cell_edited");

	SUBCASE("A typed text: the cell keeps its value, the owner is told why") {
		grid->select_cell(0, 1);
		SEND_GUI_KEY_EVENT(Key::ENTER);
		LineEdit *line = Object::cast_to<LineEdit>(grid->get_viewport()->gui_get_focus_owner()); // The text of the SpinBox.
		REQUIRE(line != nullptr);
		line->set_text("abc");
		line->emit_signal(SceneStringName(text_changed), "abc");
		SEND_GUI_KEY_EVENT(Key::ENTER);
		CHECK_FALSE(grid->is_editing());
		CHECK(table->get_cell(0, 1) == Variant(40));
		CHECK(refusals.count == 1);
		CHECK(refusals.rows == PackedInt32Array({ 0 }));
		CHECK(refusals.columns == PackedInt32Array({ 1 }));
		CHECK(refusals.texts == PackedStringArray({ "abc" }));
		CHECK_MESSAGE(refusals.message == "\"abc\" is not a value of the column \"hp\" (int). Nothing was changed.", refusals.message);
		SIGNAL_CHECK_FALSE("cell_edited");
	}

	SUBCASE("The value the cell already holds is no refusal") {
		grid->select_cell(0, 1);
		SEND_GUI_KEY_EVENT(Key::ENTER);
		LineEdit *line = Object::cast_to<LineEdit>(grid->get_viewport()->gui_get_focus_owner());
		REQUIRE(line != nullptr);
		line->set_text("40");
		line->emit_signal(SceneStringName(text_changed), "40");
		SEND_GUI_KEY_EVENT(Key::ENTER);
		CHECK(table->get_cell(0, 1) == Variant(40));
		CHECK(refusals.count == 0);
	}

	SUBCASE("Escape cancels without a message") {
		grid->select_cell(0, 1);
		SEND_GUI_KEY_EVENT(Key::ENTER);
		LineEdit *line = Object::cast_to<LineEdit>(grid->get_viewport()->gui_get_focus_owner());
		REQUIRE(line != nullptr);
		line->set_text("abc");
		line->emit_signal(SceneStringName(text_changed), "abc");
		SEND_GUI_KEY_EVENT(Key::ESCAPE);
		CHECK(table->get_cell(0, 1) == Variant(40));
		CHECK(refusals.count == 0);
	}

	SUBCASE("A paste keeps the values that fit and names the refused ones once") {
		SIGNAL_WATCH(grid, "cells_pasted");
		DisplayServer::get_singleton()->clipboard_set("Bard\tabc\nDruid\txyz");
		grid->set_select_mode(DataTableGrid::SELECTION_KIND_CELLS);
		grid->select_cell(3, 0);
		SEND_GUI_KEY_EVENT(Key::V | KeyModifierMask::CMD_OR_CTRL);
		CHECK(table->get_cell(3, 0) == Variant("Bard"));
		CHECK(table->get_cell(4, 0) == Variant("Druid"));
		CHECK(table->get_cell(3, 1) == Variant(35));
		CHECK(table->get_cell(4, 1) == Variant(50));
		CHECK(refusals.count == 1); // Once per paste.
		CHECK(refusals.rows == PackedInt32Array({ 3, 4 }));
		CHECK(refusals.columns == PackedInt32Array({ 1, 1 }));
		CHECK(refusals.texts == PackedStringArray({ "abc", "xyz" }));
		CHECK_MESSAGE(refusals.message == "2 values do not fit their column and were left out; the first: \"abc\" in \"hp\" (int).", refusals.message);
		SIGNAL_DISCARD("cells_pasted");
		SIGNAL_UNWATCH(grid, "cells_pasted");
	}

	SIGNAL_UNWATCH(grid, "cell_edited");
	memdelete(grid);
}

} // namespace TestDataTableGrid

#endif // ADVANCED_GUI_DISABLED
