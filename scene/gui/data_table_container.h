/**************************************************************************/
/*  data_table_container.h                                                */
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

#include "core/io/data_table_view.h"
#include "core/object/object_id.h"
#include "scene/gui/container.h"

class Button;
class DataTable;
class DataTableGrid;
class DataTableLoadTask;
class DataTableSchema;
class SerializerOptions;
class HBoxContainer;
class HFlowContainer;
class Label;
class LineEdit;
class OptionButton;
class Timer;
class UndoRedo;

// A DataTableGrid with a toolbar, a search field, a status bar and an empty-state text around it. The parts are
// internal children (not saved in scenes), as in TabContainer.
class DataTableContainer : public Container {
	GDCLASS(DataTableContainer, Container);

public:
	static constexpr int DEFAULT_PAGE_SIZE = 100;

	enum ToolbarButton {
		TOOLBAR_ADD_ROW = 1,
		TOOLBAR_REMOVE_ROWS = 2,
		TOOLBAR_UNDO = 4,
		TOOLBAR_REDO = 8,
	};

private:
	DataTableGrid *grid = nullptr;
	HFlowContainer *toolbar = nullptr;
	Button *add_button = nullptr;
	Button *remove_button = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	LineEdit *search = nullptr;
	HBoxContainer *status_bar = nullptr;
	Label *status_label = nullptr;
	Label *message_label = nullptr;
	String refusal_message; // The shown message is a refusal: the next accepted edit clears it.
	LineEdit *goto_edit = nullptr;
	Label *empty_label = nullptr;

	// The paging bar in the status bar: first, previous, "101-200 / 100,000", next, last, and the page size.
	HBoxContainer *page_bar = nullptr;
	Button *page_first_button = nullptr;
	Button *page_prev_button = nullptr;
	Label *page_label = nullptr;
	Button *page_next_button = nullptr;
	Button *page_last_button = nullptr;
	OptionButton *page_size_button = nullptr;
	int page_size = DEFAULT_PAGE_SIZE;
	float status_text_width = 0; // The width of the status text, measured when the text or the theme changes.

	bool toolbar_visible = true;
	bool search_visible = true;
	bool status_bar_visible = true;
	BitField<ToolbarButton> toolbar_buttons = TOOLBAR_ADD_ROW | TOOLBAR_REMOVE_ROWS;
	ObjectID undo_redo_id;
	bool took_commit = false; // The grid's commit_edits was turned off because undo_redo is set.
	String empty_text;

	// load_table(): the running load, the file it reads and the editable state to give back at the end.
	Ref<DataTable> connected_table; // The table whose rows_inserted/rows_removed this container listens to.
	Ref<DataTableLoadTask> load_task;
	String load_file;
	bool editable_before_load = true;
	bool sortable_before_load = true;
	// load_table() of a file above the memory budget (#557): the grid shows one page of the view.
	Ref<DataTableView> view;
	Timer *filter_timer = nullptr;
	bool editable_before_view = true;
	int column_edit_before_view = 0;
	bool view_load_signaled = false;
	int64_t view_estimate = 0; // What the file costs as a DataTable, read once when the view is attached.
	bool setting_view = false; // _setup_view() sets the view's table, which may still be null while indexing.
	bool view_owned = true; // False: the Tables dock owns the view (attach_view()); closing the container only lets go.
	void _setup_view(const Ref<DataTableView> &p_view);
	Error _open_view(const String &p_path, const Ref<DataTableSchema> &p_schema, const Ref<SerializerOptions> &p_options);
	void _close_view();
	void _view_state_changed(int p_state);
	void _view_progressed(float p_progress);
	void _filter_timeout();
	void _title_clicked(int p_column, const Vector2 &p_position, int p_button);
	void _load_chunk(int p_rows);
	void _load_end(Error p_error);

	struct ThemeCache {
		Ref<StyleBox> panel_style;
		int separation = 0;
	} theme_cache;

	UndoRedo *_get_undo_redo() const;
	bool _applies_edits() const;
	bool _sync_commit();
	void _update_parts();
	void _update_status();
	void _table_rows_changed(int p_row, int p_count);
	void _update_history_buttons();
	void _keep_search_last();
	void _search_changed(const String &p_text);
	void _show_goto();
	void _goto_submitted(const String &p_text);
	void _goto_closed();

	void _update_paging();
	void _update_page_bar();
	void _update_page_size_items();
	void _update_status_text_width();
	void _filter_changed();
	float _get_page_bar_width(int p_level) const;
	void _update_status_widths(float p_width);
	void _page_pressed(int p_which);
	void _page_size_selected(int p_index);

	void _undo();
	void _redo();
	void _add_pressed();
	void _remove_pressed();

	void _cell_edited(int p_row, int p_column, const Variant &p_value);
	void _cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	void _cells_refused(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const PackedStringArray &p_texts, const String &p_message);
	void _clear_refusal();
	void _row_add_requested(int p_row);
	void _rows_removal_requested(const PackedInt32Array &p_rows);
	void _column_edit_requested(int p_column, int p_action, const Variant &p_value);

protected:
	void _notification(int p_what);
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;

	// The text on the left of the status bar; the default is "12 / 340 rows, 2 selected".
	virtual String _get_status_text() const;
	GDVIRTUAL0RC(String, _get_status_text)

public:
	void set_table(const Ref<DataTable> &p_table);
	Ref<DataTable> get_table() const;
	// Shows a new table and fills it from the file off the main thread (on the Web, a few milliseconds per frame).
	// The table is read-only until load_finished.
	Error load_table(const String &p_path, const Ref<DataTableSchema> &p_schema = Ref<DataTableSchema>(), const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>());
	bool is_loading() const;
	// True when load_table() opened the file as a DataTableView (it is above the memory budget).
	bool is_paged() const { return view.is_valid(); }
	Ref<DataTableView> get_view() const { return view; }
	// Shows the page table of a view that another owner opened (the Tables dock, #557): the paging bar, the search and the
	// column titles scan the file; the edits are the owner's (commit_edits off: the grid's signals only report them).
	void attach_view(const Ref<DataTableView> &p_view);
	void cancel_load();
	float get_load_progress() const;
	void set_editable(bool p_editable);
	bool is_editable() const;
	void set_toolbar_visible(bool p_visible);
	bool is_toolbar_visible() const { return toolbar_visible; }
	void set_search_visible(bool p_visible);
	bool is_search_visible() const { return search_visible; }
	void set_status_bar_visible(bool p_visible);
	bool is_status_bar_visible() const { return status_bar_visible; }
	void set_toolbar_buttons(BitField<ToolbarButton> p_buttons);
	BitField<ToolbarButton> get_toolbar_buttons() const { return toolbar_buttons; }
	void set_page_size(int p_size);
	void reset_page_size(); // Back to 100 rows; a host calls it when it shows another source. C++ only.
	int get_page_size() const { return view.is_valid() ? view->get_page_size() : page_size; }
	void set_page(int p_page);
	int get_page() const;
	int get_page_count() const;
	// The pages of p_rows rows (at least 1); p_page_size 0 is one page with all rows. C++ only.
	static int calculate_page_count(int p_rows, int p_page_size);
	void set_undo_redo(UndoRedo *p_undo_redo);
	UndoRedo *get_undo_redo() const { return _get_undo_redo(); }

	DataTableGrid *get_grid() const { return grid; }
	HFlowContainer *get_toolbar() const { return toolbar; }
	// The toolbar buttons (not bound): a host can give them icons and tooltips.
	Button *get_add_button() const { return add_button; }
	Button *get_remove_button() const { return remove_button; }
	Button *get_undo_button() const { return undo_button; }
	Button *get_redo_button() const { return redo_button; }
	HBoxContainer *get_status_bar() const { return status_bar; }
	void update_status();
	void set_status_message(const String &p_text);
	void set_empty_text(const String &p_text);
	void set_undo_enabled(bool p_enabled);
	void set_redo_enabled(bool p_enabled);

	virtual Size2 get_minimum_size() const override;

	// C++ only: p_grid is a subclass of DataTableGrid (own cell text, colors, editors) that the container owns; null
	// creates a plain DataTableGrid. Scripts get the same with the virtual methods of DataTableGrid.
	DataTableContainer();
	explicit DataTableContainer(DataTableGrid *p_grid);
};

VARIANT_BITFIELD_CAST(DataTableContainer::ToolbarButton);
