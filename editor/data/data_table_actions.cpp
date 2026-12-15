/**************************************************************************/
/*  data_table_actions.cpp                                                */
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

#include "data_table_actions.h"

#include "core/config/project_settings.h"
#include "core/io/data_table_view.h"
#include "core/io/json.h"
#include "core/io/text_data_file.h"
#include "core/object/callable_mp.h"
#include "core/object/undo_redo.h"
#include "editor/data/data_file_table.h"
#include "editor/data/data_transfer_style.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_toaster.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_container.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/text_edit.h"
#include "scene/scene_string_names.h"

static String _data_table_actions_lf(const String &p_text) {
	return p_text.replace("\r\n", "\n");
}

// One edit of a DataTableView as an undo step (#557): cells, or rows removed or inserted, by row id. A row id is of the
// generation the edit was made in; the view translates it when the file was saved since (a row that was removed and saved
// comes back as a new row under a registered alias). Internal.
class DataTableViewEdit : public RefCounted {
	GDSOFTCLASS(DataTableViewEdit, RefCounted);

public:
	struct CellEdit {
		int32_t id = 0;
		int generation = 0;
		int column = 0;
		Variant old_value;
		bool old_present = true;
		Variant new_value;
		bool new_present = true;
	};
	struct RowEdit {
		int32_t id = 0;
		int generation = 0;
		int view_row = -1; // Where the row was, kept when it is removed.
		Dictionary values; // What it held, kept when it is removed: a saved removal gives it back as a new row.
	};
	struct RowLess {
		bool operator()(const RowEdit &p_a, const RowEdit &p_b) const { return p_a.view_row < p_b.view_row; }
	};

	Ref<DataTableView> view;
	LocalVector<CellEdit> cells;
	LocalVector<RowEdit> rows;
	bool is_removal = false; // Rows: apply() removes them (an insert reverts by removing them).
	Vector<bool> waiting; // Edits that wait for the end of an indexing pass (revert or apply), in order.

	void set_cells(bool p_revert) {
		for (const CellEdit &cell : cells) {
			const int id = view->translate_row_id(cell.id, cell.generation);
			if (id >= 0) {
				view->set_row_cell(id, cell.column, p_revert ? cell.old_value : cell.new_value, p_revert ? cell.old_present : cell.new_present);
			}
		}
	}

	void remove_rows() {
		// The ids of the rows in the view, then their view rows in one pass over the view.
		LocalVector<int> candidates;
		PackedInt32Array candidate_ids;
		for (uint32_t i = 0; i < rows.size(); i++) {
			const int id = view->translate_row_id(rows[i].id, rows[i].generation);
			if (id >= 0) {
				candidates.push_back(i);
				candidate_ids.push_back(id);
			}
		}
		const PackedInt32Array view_rows = view->find_view_rows(candidate_ids);
		PackedInt32Array ids;
		for (uint32_t i = 0; i < candidates.size(); i++) {
			if (view_rows[i] < 0) {
				continue; // Not in the view (a filter hides it, or it is gone already).
			}
			RowEdit &row = rows[candidates[i]];
			row.view_row = view_rows[i];
			row.values = view->get_row_values(candidate_ids[i]);
			ids.push_back(candidate_ids[i]);
		}
		view->remove_row_ids(ids);
	}

	// Gives the rows back, top to bottom, each at the view row it was removed from.
	void restore_rows() {
		rows.sort_custom<RowLess>();
		PackedInt32Array batch_ids;
		PackedInt32Array batch_rows;
		for (RowEdit &row : rows) {
			const int id = view->translate_row_id(row.id, row.generation);
			if (id >= 0 && view->is_row_removed(id)) {
				batch_ids.push_back(id);
				batch_rows.push_back(row.view_row);
			} else if (id < 0 && row.view_row >= 0) {
				// Removed and saved: the file has no such row any more; it comes back as a new one.
				if (!batch_ids.is_empty()) {
					view->restore_rows(batch_ids, batch_rows);
					batch_ids.clear();
					batch_rows.clear();
				}
				const int new_id = view->insert_row_at(row.view_row, row.values);
				if (new_id >= 0) {
					view->register_row_alias(row.id, row.generation, new_id);
				}
			}
		}
		if (!batch_ids.is_empty()) {
			view->restore_rows(batch_ids, batch_rows);
		}
	}

	void _run(bool p_revert) {
		if (!cells.is_empty()) {
			set_cells(p_revert);
		} else if (is_removal != p_revert) {
			remove_rows();
		} else {
			restore_rows();
		}
	}

	// The view takes an edit when it is ready. A scan of a sort or filter is cancelled (the view keeps its order from before);
	// an indexing pass after a save cannot be: the edit waits for it. The editor-wide Undo and Redo cannot refuse a step, so
	// the step is not lost.
	void _run_when_ready(bool p_revert) {
		if (view->get_state() == DataTableView::STATE_SCANNING && waiting.is_empty()) {
			view->cancel();
		}
		if (view->get_state() == DataTableView::STATE_READY && waiting.is_empty()) {
			_run(p_revert);
			return;
		}
		if (view->get_state() == DataTableView::STATE_CLOSED || view->get_state() == DataTableView::STATE_ERROR) {
			return;
		}
		if (waiting.is_empty()) {
			view->connect(SNAME("state_changed"), callable_mp(this, &DataTableViewEdit::_on_state));
		}
		waiting.push_back(p_revert);
	}

	void _on_state(int p_state) {
		if (p_state == DataTableView::STATE_INDEXING || p_state == DataTableView::STATE_SCANNING) {
			return;
		}
		view->disconnect(SNAME("state_changed"), callable_mp(this, &DataTableViewEdit::_on_state));
		const Vector<bool> queue = waiting;
		waiting.clear();
		if (p_state == DataTableView::STATE_READY) {
			for (const bool revert : queue) {
				_run(revert);
			}
		}
	}

	void apply() {
		_run_when_ready(false);
	}

	void revert() {
		_run_when_ready(true);
	}

	~DataTableViewEdit() {
		if (!waiting.is_empty() && view.is_valid()) {
			view->disconnect(SNAME("state_changed"), callable_mp(this, &DataTableViewEdit::_on_state));
		}
	}
};

Variant DataTableActions::_pack(const Variant &p_snapshot) {
	// A text costs 4 bytes per character as String, about 1 as UTF-8.
	return p_snapshot.get_type() == Variant::STRING ? Variant(String(p_snapshot).to_utf8_buffer()) : p_snapshot;
}

void DataTableActions::_restore(const Ref<DataFileTable> &p_table, const Variant &p_snapshot) {
	if (p_snapshot.get_type() == Variant::PACKED_BYTE_ARRAY) {
		const PackedByteArray bytes = p_snapshot;
		p_table->restore_undo_snapshot(String::utf8(reinterpret_cast<const char *>(bytes.ptr()), bytes.size()));
		return;
	}
	p_table->restore_undo_snapshot(p_snapshot);
}

Array DataTableActions::_text_change(const String &p_before, const String &p_after) {
	const int common = MIN(p_before.length(), p_after.length());
	int from = 0;
	while (from < common && p_before[from] == p_after[from]) {
		from++;
	}
	int tail = 0;
	while (tail < common - from && p_before[p_before.length() - 1 - tail] == p_after[p_after.length() - 1 - tail]) {
		tail++;
	}
	return Array{ from, p_before.substr(from, p_before.length() - from - tail), p_after.substr(from, p_after.length() - from - tail) };
}

bool DataTableActions::_splice_text(const String &p_text, const Array &p_change, bool p_redo, String &r_text) {
	if (p_change.size() != 3 || p_text.is_empty()) {
		return false;
	}
	const int from = p_change[0];
	const String remove = p_change[p_redo ? 1 : 2];
	const String insert = p_change[p_redo ? 2 : 1];
	if (from + remove.length() > p_text.length() || p_text.substr(from, remove.length()) != remove) {
		return false; // The text is not the one the change was made on.
	}
	r_text = p_text.substr(0, from) + insert + p_text.substr(from + remove.length());
	return !r_text.is_empty();
}

void DataTableActions::_apply(const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, const Array &p_text_change) {
	p_table->flush();
	String text;
	const bool exact = _splice_text(p_table->get_kept_text(), p_text_change, true, text);
	if (p_table->get_table()->apply_operation(p_operation) != OK) {
		return;
	}
	p_table->flush();
	if (exact && p_table->get_kept_text() != text) {
		p_table->set_kept_text(text);
	}
}

void DataTableActions::_revert(const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, const PackedInt32Array &p_origin, const Array &p_text_change) {
	p_table->flush();
	String text;
	// An edit that dropped the text keeps the whole text before it: undo gives it back and clears the notice (#581).
	const bool dropped = p_text_change.size() == 1;
	if (dropped) {
		text = p_text_change[0];
	}
	const bool exact = dropped ? !text.is_empty() : _splice_text(p_table->get_kept_text(), p_text_change, false, text);
	if (p_table->get_table()->revert_operation(p_operation) != OK) {
		return; // Nothing changed: the origins and the file stay as they are.
	}
	const LocalVector<int32_t> &rows = p_operation->get_rows();
	for (int i = 0; i < p_origin.size() && i < (int)rows.size(); i++) {
		p_table->set_row_origin(rows[i], p_origin[i]);
	}
	p_table->flush();
	if (exact && p_table->get_kept_text() != text) {
		p_table->set_kept_text(text);
	}
	if (dropped && exact) {
		p_table->clear_text_notice();
	}
}

void DataTableActions::_set_text(const Ref<DataFileTable> &p_table, const String &p_text) {
	p_table->flush();
	if (p_table->get_kept_text() != p_text) {
		p_table->set_kept_text(p_text);
	}
}

bool DataTableActions::_record_text(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const String &p_before, const String &p_after, const Callable &p_do_also, const Callable &p_undo_also) {
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = test_undo_redo;
	if (undo_redo) {
		undo_redo->create_action_for_history(p_name, p_history_id);
		undo_redo->force_fixed_history();
		history = undo_redo->get_history_undo_redo(p_history_id);
	} else {
		ERR_FAIL_NULL_V(history, false);
		history->create_action(p_name);
	}
	if (p_do_also.is_valid()) {
		history->add_do_method(p_do_also);
		history->add_undo_method(p_undo_also);
	}
	history->add_do_method(callable_mp_static(&DataTableActions::_set_text).bind(p_table, p_after));
	history->add_undo_method(callable_mp_static(&DataTableActions::_set_text).bind(p_table, p_before));
	if (undo_redo) {
		undo_redo->commit_action(false);
	} else {
		history->commit_action(false);
	}
	last_cells.erase(p_history_id);
	return true;
}

UndoRedo *DataTableActions::_get_history(int p_history_id) {
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (!undo_redo) {
		return test_undo_redo;
	}
	return undo_redo->has_history(p_history_id) ? undo_redo->get_history_undo_redo(p_history_id) : nullptr;
}

bool DataTableActions::_merge(int p_history_id, const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation) {
	LastCell *last = last_cells.getptr(p_history_id);
	const UndoRedo *history = _get_history(p_history_id);
	if (!last || !history || last->table != p_table->get_instance_id() || history->get_version() != last->version) {
		return false;
	}
	const Ref<DataOperation> last_operation = Object::cast_to<DataOperation>(ObjectDB::get_instance(last->operation));
	if (last_operation.is_null() || !last_operation->is_applied() || !last_operation->can_merge(p_operation)) {
		return false;
	}
	// A saved step stays as it was saved: the edit after a save is a step of its own.
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	if (undo_redo && !undo_redo->is_history_unsaved(p_history_id)) {
		return false;
	}
	// Apply first: the step changes only once the table has the new value. A refused value goes to apply() (a toast).
	p_table->flush();
	if (p_operation->check(p_table->get_table().ptr()) != OK) {
		return false;
	}
	String before;
	const bool has_text = _splice_text(p_table->get_kept_text(), last->text_change, false, before);
	const Error err_before = p_table->get_last_error();
	if (p_table->get_table()->apply_operation(p_operation) != OK) {
		return false;
	}
	p_table->flush();
	if (err_before == OK && p_table->get_last_error() != OK) {
		return false; // The source refused the value and read the file again; the step stays as it was.
	}
	if (!last_operation->merge(p_operation)) {
		p_table->get_table()->revert_operation(p_operation);
		p_table->flush();
		return false;
	}
	if (has_text) {
		// The action holds the same Array: it is updated in place ([whole text before] when the source dropped its text).
		const String after = p_table->get_kept_text();
		const Array change = after.is_empty() ? Array{ before } : _text_change(before, after);
		last->text_change.resize(change.size());
		for (int i = 0; i < change.size(); i++) {
			last->text_change[i] = change[i];
		}
	}
	return true;
}

int DataTableActions::acquire_history(const Ref<Resource> &p_resource) {
	ERR_FAIL_COND_V(p_resource.is_null(), create_history_id());
	const uint64_t key = p_resource->get_instance_id();
	SharedHistory *history = shared_histories.getptr(key);
	if (!history) {
		// A data text file has one history with its Script tab: the one of its document (#871).
		Ref<EditorDataDocument> document = EditorDataDocument::get_for(p_resource);
		history = &shared_histories.insert(key, SharedHistory{ document.is_valid() ? document->get_history_id() : create_history_id(), 0, document })->value;
	}
	history->users++;
	return history->id;
}

bool DataTableActions::release_history(int p_history_id) {
	for (KeyValue<uint64_t, SharedHistory> &kv : shared_histories) {
		if (kv.value.id == p_history_id) {
			if (--kv.value.users > 0) {
				return false;
			}
			const Ref<EditorDataDocument> document = kv.value.document;
			shared_histories.erase(kv.key);
			last_cells.erase(p_history_id);
			// The Script tab may still have the document: it keeps the history (its last user discards it).
			return document.is_null() || document->get_reference_count() <= 1;
		}
	}
	return true;
}

int DataTableActions::get_history_users(int p_history_id) {
	for (const KeyValue<uint64_t, SharedHistory> &kv : shared_histories) {
		if (kv.value.id == p_history_id) {
			return kv.value.users;
		}
	}
	return 0;
}

bool DataTableActions::has_step(int p_history_id, bool p_redo) {
	const UndoRedo *history = _get_history(p_history_id);
	return history && (p_redo ? history->has_redo() : history->has_undo());
}

String DataTableActions::step_history(int p_history_id, bool p_redo) {
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = test_undo_redo;
	if (undo_redo) {
		history = undo_redo->has_history(p_history_id) ? undo_redo->get_history_undo_redo(p_history_id) : nullptr;
	}
	if (!history || (p_redo ? !history->has_redo() : !history->has_undo())) {
		return String();
	}
	const String action = p_redo ? history->get_action_name(history->get_current_action() + 1) : history->get_current_action_name();
	bool done = false;
	if (undo_redo) {
		done = p_redo ? undo_redo->redo_history(p_history_id) : undo_redo->undo_history(p_history_id);
	} else {
		done = p_redo ? history->redo() : history->undo();
	}
	return done ? action : String();
}

bool DataTableActions::run(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const Callable &p_do, const Callable &p_undo) {
	ERR_FAIL_COND_V(p_table.is_null(), false);
	const Variant before = p_table->get_undo_snapshot();
	p_do.call();
	p_table->flush();
	const Variant after = before.get_type() != Variant::NIL ? p_table->get_undo_snapshot() : Variant();
	if (before.get_type() != Variant::NIL && after == before) {
		return false; // Nothing changed: no action in the history.
	}
	// Each file has its own history: undo in a dock never undoes an edit of another file or of the scene.
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = test_undo_redo;
	if (undo_redo) {
		undo_redo->create_action_for_history(p_name, p_history_id);
		undo_redo->force_fixed_history();
		history = undo_redo->get_history_undo_redo(p_history_id);
	} else {
		ERR_FAIL_NULL_V(history, false);
		history->create_action(p_name);
	}
	// The bound Ref keeps the table alive while the history refers to it.
	if (before.get_type() != Variant::NIL) {
		history->add_do_method(callable_mp_static(&DataTableActions::_restore).bind(p_table, _pack(after)));
		history->add_undo_method(callable_mp_static(&DataTableActions::_restore).bind(p_table, _pack(before)));
	} else {
		history->add_do_method(callable_mp_static(&DataTableActions::_call).bind(p_table, p_do));
		history->add_undo_method(callable_mp_static(&DataTableActions::_call).bind(p_table, p_undo));
	}
	if (undo_redo) {
		undo_redo->commit_action(false);
	} else {
		history->commit_action(false);
	}
	return true;
}

void DataTableActions::_call(const Ref<DataFileTable> &p_table, const Callable &p_callable) {
	p_callable.call();
	p_table->flush();
}

void DataTableActions::_large_edit_confirmed() {
	ConfirmationDialog *dialog = Object::cast_to<ConfirmationDialog>(ObjectDB::get_instance(confirm_dialog));
	if (!dialog) {
		return;
	}
	const Callable edit = dialog->get_meta(SNAME("_pending_edit"), Callable());
	dialog->remove_meta(SNAME("_pending_edit"));
	edit.call();
}

void DataTableActions::_apply_confirmed(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, const Callable &p_do_also, const Callable &p_undo_also) {
	apply(p_history_id, p_name, p_table, p_operation, false, p_do_also, p_undo_also);
}

bool DataTableActions::_ask_large_edit(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, const Callable &p_do_also, const Callable &p_undo_also) {
	const int64_t limit = int64_t(int(GLOBAL_GET("filesystem/data_tables/undo_confirm_mb"))) * 1024 * 1024;
	if (limit <= 0 || !EditorNode::get_singleton()) {
		return false;
	}
	const int64_t bytes = p_operation->estimate_kept_bytes(p_table->get_table().ptr());
	if (bytes < limit) {
		return false;
	}
	ConfirmationDialog *dialog = Object::cast_to<ConfirmationDialog>(ObjectDB::get_instance(confirm_dialog));
	if (!dialog) {
		dialog = memnew(ConfirmationDialog);
		dialog->set_title(TTR("Large Edit"));
		dialog->set_ok_button_text(TTR("Continue"));
		dialog->connect(SceneStringName(confirmed), callable_mp_static(&DataTableActions::_large_edit_confirmed));
		EditorNode::get_singleton()->get_gui_base()->add_child(dialog);
		confirm_dialog = dialog->get_instance_id();
	}
	// The dialog holds the edit until OK: a static Ref would outlive ObjectDB at exit.
	dialog->set_meta(SNAME("_pending_edit"), callable_mp_static(&DataTableActions::_apply_confirmed).bind(p_history_id, p_name, p_table, p_operation, p_do_also, p_undo_also));
	dialog->set_text(vformat(TTR("\"%s\" keeps %s for undo, more than %s (filesystem/data_tables/undo_confirm_mb).\nContinue?"), p_name, String::humanize_size(bytes), String::humanize_size(limit)));
	DataTransferStyle::popup_in_editor(dialog, Size2());
	return true;
}

bool DataTableActions::apply(int p_history_id, const String &p_name, const Ref<DataFileTable> &p_table, const Ref<DataOperation> &p_operation, bool p_ask, const Callable &p_do_also, const Callable &p_undo_also) {
	ERR_FAIL_COND_V(p_table.is_null() || p_operation.is_null(), false);
	p_table->flush();
	// A refused edit of the user is told in a toast, not printed (scripts calling DataTable.apply_operation() get the error).
	String message;
	if (p_operation->check(p_table->get_table().ptr(), &message) != OK) {
		if (EditorToaster::get_singleton()) {
			EditorToaster::get_singleton()->popup_str(message, EditorToaster::SEVERITY_WARNING);
		}
		return false;
	}
	if (p_ask && _ask_large_edit(p_history_id, p_name, p_table, p_operation, p_do_also, p_undo_also)) {
		return false; // Applied when the user confirms.
	}
	// Removed rows keep their origin in the action, next to the operation (the operation knows no origin).
	PackedInt32Array origin;
	if (p_operation->get_kind() == DataOperation::KIND_ROWS && p_operation->is_removal()) {
		for (int row : p_operation->get_rows()) {
			origin.push_back(p_table->get_row_origin(row));
		}
	}
	const String text_before = p_table->get_kept_text();
	const Error error_before = p_table->get_last_error();
	if (p_do_also.is_valid()) {
		p_do_also.call();
	}
	if (p_table->get_table()->apply_operation(p_operation) != OK) {
		if (p_undo_also.is_valid()) {
			p_undo_also.call();
		}
		return false;
	}
	const int rows_applied = p_table->get_row_count();
	const int columns_applied = p_table->get_column_count();
	p_table->flush();
	if (error_before == OK && p_table->get_last_error() != OK) {
		if (p_undo_also.is_valid()) {
			p_undo_also.call();
		}
		return false; // The source refused the edit (a taken Key) and read the file again: nothing to record.
	}
	if (!text_before.is_empty() && (p_table->get_row_count() != rows_applied || p_table->get_column_count() != columns_applied)) {
		// The source read the file again in another shape (an INI section without keys is no row): the operation
		// cannot be reverted on this table any more, so the action keeps the text before and after it (#729).
		return _record_text(p_history_id, p_name, p_table, text_before, p_table->get_kept_text(), p_do_also, p_undo_also);
	}
	// Only while the source keeps its text (a format without it encodes its data on save). An edit that drops the text
	// keeps the whole text before it, [text], so undo restores it exactly.
	const String text_after = text_before.is_empty() ? String() : p_table->get_kept_text();
	const Array text_change = text_before.is_empty() ? Array() : (text_after.is_empty() ? Array{ text_before } : _text_change(text_before, text_after));
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = test_undo_redo;
	if (undo_redo) {
		undo_redo->create_action_for_history(p_name, p_history_id);
		undo_redo->force_fixed_history();
		history = undo_redo->get_history_undo_redo(p_history_id);
	} else {
		ERR_FAIL_NULL_V(history, false);
		history->create_action(p_name);
	}
	// The bound Refs keep the table and the operation alive while the history refers to them.
	if (p_do_also.is_valid()) {
		history->add_do_method(p_do_also);
		history->add_undo_method(p_undo_also);
	}
	history->add_do_method(callable_mp_static(&DataTableActions::_apply).bind(p_table, p_operation, text_change));
	history->add_undo_method(callable_mp_static(&DataTableActions::_revert).bind(p_table, p_operation, origin, text_change));
	if (undo_redo) {
		undo_redo->commit_action(false);
	} else {
		history->commit_action(false);
	}
	if (p_operation->get_kind() == DataOperation::KIND_CELLS && p_operation->get_rows().size() == 1) {
		last_cells[p_history_id] = LastCell{ p_operation->get_instance_id(), text_change, p_table->get_instance_id(), history->get_version() };
	} else {
		last_cells.erase(p_history_id);
	}
	return true;
}

bool DataTableActions::set_cells(int p_history_id, const Ref<DataFileTable> &p_table, const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values, const String &p_name) {
	ERR_FAIL_COND_V(p_table.is_null() || p_rows.size() != p_columns.size() || p_rows.size() != p_values.size(), false);
	// Only the cells whose value (or type) changes.
	PackedInt32Array rows;
	PackedInt32Array columns;
	Array values;
	for (int i = 0; i < p_rows.size(); i++) {
		const Variant old_value = p_table->has_cell(p_rows[i], p_columns[i]) ? p_table->get_cell(p_rows[i], p_columns[i]) : Variant();
		if (old_value.get_type() != p_values[i].get_type() || old_value != p_values[i]) {
			rows.push_back(p_rows[i]);
			columns.push_back(p_columns[i]);
			values.push_back(p_values[i]);
		}
	}
	if (rows.is_empty()) {
		return false;
	}
	const Ref<DataOperation> operation = DataOperation::set_cells(rows, columns, values);
	if (rows.size() == 1 && _merge(p_history_id, p_table, operation)) {
		return true;
	}
	if (operation->is_applied()) {
		return false; // The merge applied it and the source refused it (take_last_error()).
	}
	const String action = p_name.is_empty() ? (rows.size() == 1 ? TTR("Set Cell") : TTR("Paste Cells")) : p_name;
	return apply(p_history_id, action, p_table, operation, rows.size() > 1);
}

int DataTableActions::insert_row(int p_history_id, const Ref<DataFileTable> &p_table, int p_row, const Dictionary &p_values) {
	ERR_FAIL_COND_V(p_table.is_null(), -1);
	const int row = CLAMP(p_row, 0, p_table->get_row_count());
	TypedArray<Dictionary> rows;
	rows.push_back(p_values);
	apply(p_history_id, TTR("Insert Row"), p_table, DataOperation::insert_rows(row, rows));
	return row;
}

void DataTableActions::remove_rows(int p_history_id, const Ref<DataFileTable> &p_table, const PackedInt32Array &p_rows) {
	ERR_FAIL_COND(p_table.is_null());
	PackedInt32Array rows;
	for (int row : p_rows) {
		if (row >= 0 && row < p_table->get_row_count()) {
			rows.push_back(row);
		}
	}
	if (rows.is_empty()) {
		return;
	}
	const Ref<DataOperation> operation = DataOperation::remove_rows(rows);
	apply(p_history_id, operation->get_rows().size() == 1 ? TTR("Remove Row") : TTR("Remove Rows"), p_table, operation, true);
}

void DataTableActions::_view_apply(const Ref<DataTableViewEdit> &p_edit) {
	p_edit->apply();
}

void DataTableActions::_view_revert(const Ref<DataTableViewEdit> &p_edit) {
	p_edit->revert();
}

// Records an edit that is applied already as one action of the history (like apply()).
bool DataTableActions::_view_record(int p_history_id, const String &p_name, const Ref<DataTableViewEdit> &p_edit) {
	EditorUndoRedoManager *undo_redo = test_undo_redo ? nullptr : EditorUndoRedoManager::get_singleton();
	UndoRedo *history = test_undo_redo;
	if (undo_redo) {
		undo_redo->create_action_for_history(p_name, p_history_id);
		undo_redo->force_fixed_history();
		history = undo_redo->get_history_undo_redo(p_history_id);
	} else {
		ERR_FAIL_NULL_V(history, false);
		history->create_action(p_name);
	}
	// The bound Ref keeps the edit (and the view) alive while the history refers to it.
	history->add_do_method(callable_mp_static(&DataTableActions::_view_apply).bind(p_edit));
	history->add_undo_method(callable_mp_static(&DataTableActions::_view_revert).bind(p_edit));
	if (undo_redo) {
		undo_redo->commit_action(false);
	} else {
		history->commit_action(false);
	}
	last_cells.erase(p_history_id);
	return true;
}

bool DataTableActions::view_set_cells(int p_history_id, const Ref<DataTableView> &p_view, const PackedInt32Array &p_page_rows, const PackedInt32Array &p_columns, const Array &p_values, const String &p_name) {
	ERR_FAIL_COND_V(p_view.is_null() || p_page_rows.size() != p_columns.size() || p_page_rows.size() != p_values.size(), false);
	const Ref<DataTable> page = p_view->get_table();
	Ref<DataTableViewEdit> edit;
	edit.instantiate();
	edit->view = p_view;
	for (int i = 0; i < p_page_rows.size(); i++) {
		const int id = p_view->get_row_id(p_page_rows[i]);
		if (id < 0 || p_columns[i] < 0 || p_columns[i] >= page->get_column_count() || p_page_rows[i] >= page->get_row_count()) {
			continue;
		}
		DataTableViewEdit::CellEdit cell;
		cell.id = id;
		cell.generation = p_view->get_generation();
		cell.column = p_columns[i];
		cell.old_present = page->has_cell(p_page_rows[i], p_columns[i]);
		cell.old_value = cell.old_present ? page->get_cell(p_page_rows[i], p_columns[i]) : Variant();
		cell.new_value = p_values[i];
		cell.new_present = p_values[i].get_type() != Variant::NIL;
		// Only the cells whose value (or type) changes.
		if (cell.old_present == cell.new_present && cell.old_value.get_type() == cell.new_value.get_type() && cell.old_value == cell.new_value) {
			continue;
		}
		edit->cells.push_back(cell);
	}
	if (edit->cells.is_empty()) {
		return false;
	}
	edit->apply();
	return _view_record(p_history_id, p_name.is_empty() ? (edit->cells.size() == 1 ? TTR("Set Cell") : TTR("Paste Cells")) : p_name, edit);
}

int DataTableActions::view_insert_row(int p_history_id, const Ref<DataTableView> &p_view, int p_page_row, const Dictionary &p_values) {
	ERR_FAIL_COND_V(p_view.is_null(), -1);
	const int id = p_view->insert_row(CLAMP(p_page_row, 0, p_view->get_table()->get_row_count()));
	if (id < 0) {
		return -1;
	}
	// The values belong to the insert: removing the row on undo takes them along, so one action is enough.
	for (const KeyValue<Variant, Variant> &kv : p_values) {
		const int column = p_view->get_table()->find_column(StringName(kv.key));
		if (column >= 0) {
			p_view->set_row_cell(id, column, kv.value, true);
		}
	}
	Ref<DataTableViewEdit> edit;
	edit.instantiate();
	edit->view = p_view;
	DataTableViewEdit::RowEdit row;
	row.id = id;
	row.generation = p_view->get_generation();
	row.view_row = p_view->find_view_row(id);
	edit->rows.push_back(row);
	_view_record(p_history_id, TTR("Insert Row"), edit);
	return row.view_row - p_view->get_page() * p_view->get_page_size();
}

void DataTableActions::view_remove_rows(int p_history_id, const Ref<DataTableView> &p_view, const PackedInt32Array &p_page_rows) {
	ERR_FAIL_COND(p_view.is_null());
	Ref<DataTableViewEdit> edit;
	edit.instantiate();
	edit->view = p_view;
	edit->is_removal = true;
	HashSet<int> seen;
	for (const int page_row : p_page_rows) {
		const int id = p_view->get_row_id(page_row);
		if (id >= 0 && !seen.has(id)) {
			seen.insert(id);
			DataTableViewEdit::RowEdit row;
			row.id = id;
			row.generation = p_view->get_generation();
			edit->rows.push_back(row);
		}
	}
	if (edit->rows.is_empty()) {
		return;
	}
	edit->apply();
	_view_record(p_history_id, edit->rows.size() == 1 ? TTR("Remove Row") : TTR("Remove Rows"), edit);
}

void DataTableActions::add_column(int p_history_id, const Ref<DataFileTable> &p_table, const StringName &p_name, Variant::Type p_type, int p_at) {
	ERR_FAIL_COND(p_table.is_null() || p_name.is_empty());
	const int at = p_at < 0 ? p_table->get_column_count() : MIN(p_at, p_table->get_column_count());
	apply(p_history_id, TTR("Add Column"), p_table, DataOperation::insert_column(p_name, p_type, at));
}

void DataTableActions::remove_column(int p_history_id, const Ref<DataFileTable> &p_table, int p_column) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	apply(p_history_id, TTR("Remove Column"), p_table, DataOperation::remove_column(p_column), true);
}

void DataTableActions::rename_column(int p_history_id, const Ref<DataFileTable> &p_table, int p_column, const StringName &p_name) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	if (p_name.is_empty() || p_name == p_table->get_column_name(p_column)) {
		return;
	}
	apply(p_history_id, TTR("Rename Column"), p_table, DataOperation::rename_column(p_column, p_name));
}

void DataTableActions::retype_column(int p_history_id, const Ref<DataFileTable> &p_table, int p_column, Variant::Type p_type, const Callable &p_do_also, const Callable &p_undo_also) {
	ERR_FAIL_COND(p_table.is_null());
	ERR_FAIL_INDEX(p_column, p_table->get_column_count());
	if (p_type == p_table->get_column_type(p_column)) {
		return;
	}
	apply(p_history_id, TTR("Change Column Type"), p_table, DataOperation::set_column_type(p_column, p_type), true, p_do_also, p_undo_also);
}

String DataTableActions::get_text(const Resource *p_resource) {
	if (const TextDataFile *format = Object::cast_to<TextDataFile>(p_resource)) {
		const String text = format->get_parsed_text();
		return text.is_empty() ? format->encode_to_text() : text;
	}
	if (const TextFile *file = Object::cast_to<TextFile>(p_resource)) {
		return file->get_text(); // Markdown (#617).
	}
	return String();
}

TextEditorBase *DataTableActions::get_text_editor(const Ref<Resource> &p_resource) {
	if (p_resource.is_null() || !ScriptEditor::get_singleton()) {
		return nullptr;
	}
	return Object::cast_to<TextEditorBase>(ScriptEditor::get_singleton()->get_script_container()->get_resource_editor(p_resource));
}

String DataTableActions::take_over_text(const Ref<Resource> &p_resource) {
	TextEditorBase *text_editor = get_text_editor(p_resource);
	const TextEdit *text_edit = text_editor ? Object::cast_to<TextEdit>(text_editor->get_base_editor()) : nullptr;
	TextDataFile *format = Object::cast_to<TextDataFile>(p_resource.ptr());
	if (text_edit && text_edit->get_text() != _data_table_actions_lf(get_text(p_resource.ptr()))) {
		if (format) {
			format->parse(text_edit->get_text(), true); // Emits `changed`.
		}
	}
	if (text_edit && !format) {
		TextFile *file = Object::cast_to<TextFile>(p_resource.ptr());
		if (file && text_edit->get_text() != file->get_text()) {
			file->set_text(text_edit->get_text()); // Markdown (#617): the text typed since the last idle check.
		}
	}
	return format ? format->get_error_message() : String();
}

void DataTableActions::push_text(const Ref<Resource> &p_resource) {
	TextEditorBase *text_editor = get_text_editor(p_resource);
	const TextEdit *text_edit = text_editor ? Object::cast_to<TextEdit>(text_editor->get_base_editor()) : nullptr;
	// Reloading the same text would parse it again and emit `changed`: only a different text is pushed.
	if (text_edit && text_edit->get_text() != _data_table_actions_lf(get_text(p_resource.ptr()))) {
		text_editor->reload_text();
	}
}

void DataTableActions::style_toolbar(DataTableContainer *p_container, const Control *p_theme_owner) {
	struct ToolbarButton {
		Button *button;
		const char *icon;
		String tooltip;
	};
	const ToolbarButton buttons[] = {
		{ p_container->get_add_button(), "Add", TTR("Add a row after the selected one (Insert).") },
		{ p_container->get_remove_button(), "Remove", TTR("Remove the selected rows (Delete).") },
		{ p_container->get_undo_button(), "RotateLeft", vformat(TTR("Undo (%s)."), ED_GET_SHORTCUT("ui_undo")->get_as_text()) },
		{ p_container->get_redo_button(), "RotateRight", vformat(TTR("Redo (%s)."), ED_GET_SHORTCUT("ui_redo")->get_as_text()) },
	};
	for (const ToolbarButton &entry : buttons) {
		entry.button->set_theme_type_variation(SceneStringName(FlatButton));
		entry.button->set_button_icon(p_theme_owner->get_editor_theme_icon(entry.icon));
		entry.button->set_text(String());
		entry.button->set_tooltip_text(entry.tooltip);
	}
}

Button *DataTableActions::make_tool_button(const String &p_tooltip) {
	Button *button = memnew(Button);
	button->set_theme_type_variation(SceneStringName(FlatButton));
	button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	button->set_tooltip_text(p_tooltip);
	return button;
}
