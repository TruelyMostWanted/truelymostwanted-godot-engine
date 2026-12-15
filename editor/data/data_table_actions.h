/**************************************************************************/
/*  data_table_actions.h                                                  */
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

#include "core/io/data_operation.h"
#include "core/templates/hash_map.h"
#include "editor/data/data_file_table.h"
#include "editor/data/editor_data_document.h"

class Button;
class Control;
class DataTableContainer;
class DataTableView;
class DataTableViewEdit;
class TextEditorBase;
class UndoRedo;

// The edits of the data docks (#481) as undo actions: each edit of a DataTableGrid (a cell, a paste, a row added or
// removed, a column action) becomes one DataOperation (#555) and one action in the history of its file or database:
// do applies it, undo reverts it, so an action keeps only what it changes. Whole-file actions (a container edit of the
// Tree dock, Revert Edits of SQLite) are undone with the snapshot of the file (DataFileTable::get_undo_snapshot()). The docks run their grids with DataTableGrid.commit_edits off, so every edit goes through
// here. Also keeps the open Script tab of a text file in sync with the table, in both directions.
class DataTableActions {
	friend class EditorDataDocument; // Uses the text diff and splice of its undo steps.

	static inline int next_history_id = -1000; // Below the scene, global, remote and invalid histories.

	struct SharedHistory {
		int id = 0;
		int users = 0;
		Ref<EditorDataDocument> document; // Owns the history of a data text file; the Script tab shares it.
	};
	static inline HashMap<uint64_t, SharedHistory> shared_histories; // Resource instance id -> its history.

	// The last one-cell edit of each history, while it is the history's newest step: the next edit of the same cell
	// merges into it (one undo step for typing in one cell).
	struct LastCell {
		ObjectID operation; // The history's action holds the operation; a static Ref would outlive ObjectDB at exit.
		Array text_change; // The same Array the action holds (see _text_change()): a merge updates it.
		ObjectID table; // The DataFileTable it was applied to (a history can hold several tables of one file).
		uint64_t version = 0;
	};
	static inline HashMap<int, LastCell> last_cells;

	static Variant _pack(const Variant &p_snapshot);
	static void _restore(const Ref<DataFileTable> &p_table, const Variant &p_snapshot);
	static void _call(const Ref<DataFileTable> &p_table, const Callable &p_callable);
	// The text change of an edit of a text source as [from, old text, new text], only the part that differs (empty when
	// the source keeps no text; [whole text before] when the edit dropped the text). Undo and redo splice it in when the
	// patched text differs: a reverted cell or a row that comes back is written by the adapter in its own spelling, the
	// file gets its exact text back.
	static Array _text_change(const String &p_before, const String &p_after);
	static bool _splice_text(const String &p_text, const Array &p_change, bool p_redo, String &r_text);
	static void _apply(const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, const Array &p_text_change);
	// Reverts and gives removed rows their `origin` back (SQLite: a stored row comes back as stored, not as new).
	static void _revert(const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, const PackedInt32Array &p_origin, const Array &p_text_change);
	// An edit after which the source read the file again in another shape: undo and redo set the whole text (#729).
	static void _set_text(const Ref<DataFileTable> &p_table, const String &p_text);
	static bool _record_text(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const String &p_before, const String &p_after, const Callable &p_do_also = Callable(), const Callable &p_undo_also = Callable());
	static UndoRedo *_get_history(int p_history_id);
	static bool _merge(int p_history_id, const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation);

	// The undo cap (filesystem/data_tables/undo_confirm_mb): an edit that keeps more asks first in one shared dialog.
	static inline ObjectID confirm_dialog;
	static void _large_edit_confirmed();
	static void _apply_confirmed(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, const Callable &p_do_also, const Callable &p_undo_also);
	// True when the dialog asks (the edit is applied on OK); false when the edit stays below the cap or no editor runs.
	static bool _ask_large_edit(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, const Callable &p_do_also, const Callable &p_undo_also);

	// The edits of a paged file (#557): one DataTableViewEdit per action, applied to the view by row id.
	static void _view_apply(const Ref<DataTableViewEdit> &p_edit);
	static void _view_revert(const Ref<DataTableViewEdit> &p_edit);
	static bool _view_record(int p_history_id, const String &p_name, const Ref<DataTableViewEdit> &p_edit);

public:
	// Unit tests record into this UndoRedo instead of EditorUndoRedoManager (which the test runner does not create).
	static inline UndoRedo *test_undo_redo = nullptr;

	// A new history id for a file or database. One counter for all data docks, so their histories never mix.
	static int create_history_id() { return next_history_id--; }
	// The history of a file, shared by every dock that has it open (#456): an edit in Data Tables and one in the
	// Tree dock are steps of one history, so undo, `(*)` and Save agree. Keyed by the resource instance: a moved or
	// renamed file keeps its history, a new file at the old path gets a new one. Each call is one user; release it
	// with release_history().
	static int acquire_history(const Ref<Resource> &p_resource);
	// Ends one use of the history; true when it was the last one (then the dock discards the history).
	static bool release_history(int p_history_id);
	// How many docks have the history open (0 for an unknown id).
	static int get_history_users(int p_history_id);
	// Undoes or redoes one step of a dock's history; returns the action's name, empty when there was nothing to
	// undo or redo (EditorUndoRedoManager::undo_history() must not be called on an empty history).
	static String step_history(int p_history_id, bool p_redo);
	// True when the history has a step to undo (or to redo); for a file without a document (a binary file).
	static bool has_step(int p_history_id, bool p_redo);
	// Applies `p_operation` to the table and records it as one action of the history. False (nothing recorded) when the
	// operation does not apply (the reason shows in a toast), when the source refuses it (take_last_error()) or, with
	// `p_ask`, when it keeps more than filesystem/data_tables/undo_confirm_mb for undo: then a dialog asks and OK
	// applies it. Without an editor (unit tests) nothing asks. `p_do_also` runs before the operation and `p_undo_also`
	// after a refused one; both join the same action (a DataLayout column that follows Change Type, #823).
	static bool apply(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, bool p_ask = false, const Callable &p_do_also = Callable(), const Callable &p_undo_also = Callable());
	// A whole-file action: runs `p_do` on the table and records it with snapshots of the file when the source has them,
	// else with `p_undo` (Tree dock container edits, SQLite Revert Edits). Records nothing and returns false when a
	// snapshot shows that nothing changed.
	static bool run(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const Callable &p_do, const Callable &p_undo);

	// A value of Variant() erases the cell (absent). Only cells whose value or type changes are set; returns false
	// (and records nothing) when there are none, so the dock can tell the user. A one-cell edit of the cell of the
	// newest step of the history merges into that step.
	static bool set_cells(int p_history_id, const Ref<DataFileTable> &p_table, const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values, const String &p_name = String());
	// The edits of a file above the memory budget, shown as a DataTableView (#557): the rows are page rows of the view's
	// table. The actions keep row ids and the generation of the view, so undo and redo work on rows of other pages, after
	// a sort or a filter and after a save of the file (the view translates the ids). A value of Variant() erases the cell.
	static bool view_set_cells(int p_history_id, const Ref<DataTableView> &p_view, const PackedInt32Array &p_page_rows, const PackedInt32Array &p_columns, const Array &p_values, const String &p_name = String());
	// Inserts a row before a page row (empty, or with `p_values` by column name, in the same history action); returns the
	// page row of the new row, -1 when the view refused it.
	static int view_insert_row(int p_history_id, const Ref<DataTableView> &p_view, int p_page_row, const Dictionary &p_values = Dictionary());
	static void view_remove_rows(int p_history_id, const Ref<DataTableView> &p_view, const PackedInt32Array &p_page_rows);

	// Inserts a row before `p_row` (empty, or with `p_values` by column name); returns the row added.
	static int insert_row(int p_history_id, const Ref<DataFileTable> &p_table, int p_row, const Dictionary &p_values = Dictionary());
	static void remove_rows(int p_history_id, const Ref<DataFileTable> &p_table, const PackedInt32Array &p_rows);
	static void add_column(int p_history_id, const Ref<DataFileTable> &p_table, const StringName &p_name, Variant::Type p_type, int p_at);
	static void remove_column(int p_history_id, const Ref<DataFileTable> &p_table, int p_column);
	static void rename_column(int p_history_id, const Ref<DataFileTable> &p_table, int p_column, const StringName &p_name);
	// `p_do_also` and `p_undo_also`: see apply().
	static void retype_column(int p_history_id, const Ref<DataFileTable> &p_table, int p_column, Variant::Type p_type, const Callable &p_do_also = Callable(), const Callable &p_undo_also = Callable());

	// The text of a JSON or TextDataFile resource (CSV included): the kept text, or the encoded data.
	static String get_text(const Resource *p_resource);
	static TextEditorBase *get_text_editor(const Ref<Resource> &p_resource);
	// Before a table edit: parses the text typed in the open Script tab since its last idle parse, so the edit works
	// on the current text. Returns the parse error of the resource, or an empty String.
	static String take_over_text(const Ref<Resource> &p_resource);
	// After a table edit, an undo or a redo: shows the resource's text in the open Script tab right away.
	static void push_text(const Ref<Resource> &p_resource);

	// A toolbar button of the data docks, like the Subtitles dock's: flat, an icon (set on theme changes), a tooltip,
	// no keyboard focus (the keys stay with the table).
	static Button *make_tool_button(const String &p_tooltip);
	// The add, remove, undo and redo buttons of a container's toolbar as flat icon buttons whose tooltip names the key
	// (the same look as the other toolbar buttons of the data docks). Call it again when the theme changes.
	static void style_toolbar(DataTableContainer *p_container, const Control *p_theme_owner);
};
