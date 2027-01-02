/**************************************************************************/
/*  editor_data_document.h                                                */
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

#include "core/io/text_file.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "editor/data/editor_data_format.h"

class TextEditorBase;
class UndoRedo;

// One data file of the editor (#810, #871): the text of a TextFile (JSON, CSV, INI, XML, YAML, TOML, RON) with a mode, shared
// by the Script tab and the data docks. Editor only, main thread, not bound to scripts.
//
// - The unsaved text lives in the TextFile (`file.text`): the Script tab commits what is typed after each typing pause
//   with commit_text(), a dock edit changes the file through the Tables dock on the same history. Disk is written only on
//   Ctrl+S and Save All.
// - The mode belongs to the file, so every dock agrees. MODE_VIEW (default): the Script tab edits the text, the docks show it
//   read-only. MODE_EDIT: the Script tab is locked, the docks edit and the text follows.
// - One undo history (`history_id`) for the text and the docks: Ctrl+Z, `(*)` and Save read it.
// - Registry: one document per TextFile instance (get_for()); users keep a Ref, the last one frees it and the history goes
//   with it. A moved file keeps its document. SQLite, binary and Parquet files and CSV and JSON files above their size limit have
//   none.
// - A table resource (is_table_resource(): a localization catalog, Achievements, ...) has a document without a text: its mode,
//   history and save work as for a text file, no Script tab is locked. Without a path of its own it is saved with its scene.
class EditorDataDocument : public RefCounted {
	GDCLASS(EditorDataDocument, RefCounted);

public:
	enum Mode {
		MODE_VIEW,
		MODE_EDIT,
	};

private:
	static inline HashMap<ObjectID, EditorDataDocument *> registry; // TextFile instance -> its document (no reference held).
	// The histories of the data docks: one id per file or database, shared by every dock that has it open (#456).
	struct SharedHistory {
		int id = 0;
		int users = 0;
		Ref<EditorDataDocument> document; // Owns the history of a data text file; the Script tab shares it.
	};
	static inline int next_history_id = -1000; // Below the scene, global, remote and invalid histories.
	static inline HashMap<uint64_t, SharedHistory> shared_histories; // Resource instance id -> its history.
	static TextEditorBase *_get_text_editor(const Ref<Resource> &p_resource);

	static inline ObjectID reload_dialog; // ask_reload_from_disk(): one dialog for every file it waits for.
	static inline Vector<String> reload_pending;

	Ref<Resource> file; // A TextFile or a JSON.
	// The error of `checked_text` (see _check_error()).
	mutable String checked_text;
	mutable String checked_error;
	mutable int checked_error_line = 0;
	mutable bool error_checked = false;
	Mode mode = MODE_VIEW;
	int history_id = 0;
	StringName edited_in;
	uint64_t saved_version = 0; // Only without the EditorUndoRedoManager (unit tests).
	bool last_unsaved = false; // What `unsaved_changed` announced last.
	bool stepping = false; // An undo or redo step of the history is changing the text.
	bool missing = false; // Deleted on disk by another program; see check_missing().
	bool comment_loss_accepted = false; // Asked once per document: a dock edit may drop the comments.

	UndoRedo *_get_history() const;
	void _apply_change(const Array &p_change, bool p_redo, uint32_t p_text_hash);
	static void _apply_change_step(uint64_t p_document_id, const Array &p_change, bool p_redo, uint32_t p_text_hash);
	void _check_error() const;
	void _after_text_step();
	void _update_unsaved();
	void _filesystem_changed();
	bool _has_own_path() const;
	static void _reload_confirmed();
	static void _reload_canceled();

protected:
	static void _bind_methods();

public:
	// Unit tests record into this UndoRedo instead of EditorUndoRedoManager (which the test runner does not create).
	static inline UndoRedo *test_undo_redo = nullptr;

	// A new history id for a file or database. One counter for all data docks, so their histories never mix.
	static int create_history_id() { return next_history_id--; }
	// The history of a file, shared by every dock that has it open: an edit in Data Tables and one in the Tree dock are steps
	// of one history, so undo, `(*)` and Save agree. Keyed by the resource instance: a moved or renamed file keeps its
	// history, a new file at the old path gets a new one. A data text file shares the history of its document. Each call is
	// one user; release it with release_history().
	static int acquire_history(const Ref<Resource> &p_resource);
	// Ends one use of the history; true when it was the last one (then the dock discards the history).
	static bool release_history(int p_history_id);
	// How many docks have the history open (0 for an unknown id).
	static int get_history_users(int p_history_id);
	// Undoes or redoes one step of a history; returns the action's name, empty when there was nothing to undo or redo
	// (EditorUndoRedoManager::undo_history() must not be called on an empty history).
	static String step_history(int p_history_id, bool p_redo);
	// The UndoRedo of a history, null when it has none yet.
	static UndoRedo *get_history(int p_history_id);

	// The text change of an edit of a text source as [from, old text, new text], only the part that differs. Undo and redo
	// splice it in when the text is the one it was made on, so the file gets its exact text back.
	static Array text_change(const String &p_before, const String &p_after);
	static bool splice_text(const String &p_text, const Array &p_change, bool p_redo, String &r_text);
	// What the docks, the Script tab and the Inspector know about a data file: a JSON (Godot's class, a Resource) or a TextFile.
	// Its format comes from the ending of its file, so a new format needs no class here.
	static bool is_text_resource(const Object *p_object);
	// A resource that is a table itself: it has to_data_table() and set_from_data_table() (catalogs, Achievements, Statistics,
	// text insertion values, pack lists, a script resource of the user). The Tables dock edits it.
	static bool is_table_resource(const Object *p_object);
	// While one lives, a data file is written and show_save_error() names a failed write: the editor's own "Unable to write
	// to file" dialog (FileAccess close notification) stays closed, so one failure gives one message (#879).
	struct OwnSaveErrors {
		static inline int depth = 0;
		explicit OwnSaveErrors(bool p_active = true) :
				active(p_active) { depth += active ? 1 : 0; }
		~OwnSaveErrors() { depth -= active ? 1 : 0; }
		bool active;
	};
	static bool has_own_save_errors() { return OwnSaveErrors::depth > 0; }
	// The path of the file; for a TextFile that is not in the resource cache the path it was read from.
	static String get_path_of(const Resource *p_resource);
	// The format by the ending, without a known ending by the name of the class (a file that is not saved yet). Null: none, or
	// a format without text (binary, Parquet).
	static Ref<EditorDataFormat> get_format_of(const Ref<Resource> &p_resource);
	// True when get_format_of() gives a data format; Markdown is a text document.
	static bool is_data_file(const Ref<Resource> &p_resource);
	static String get_text_of(const Resource *p_resource);
	// Gives the file a new text, with exactly one `changed`. ERR_PARSE_ERROR when the text has an error (it is kept).
	static Error set_text_of(const Ref<Resource> &p_resource, const String &p_text);
	// True when the file holds bytes that are no UTF-8. Reads the bytes only: nothing goes to the console.
	static bool is_not_utf8(const String &p_path);
	// The error of the text with its line (1-based, 0 = unknown); empty when there is none.
	static String get_error_of(const Ref<Resource> &p_resource, int &r_line);
	// Before a table edit: parses the text typed in the open Script tab since its last idle parse, so the edit works on the
	// current text. Returns the parse error of the resource, or an empty String.
	static String take_over_text(const Ref<Resource> &p_resource);
	// After a table edit, an undo or a redo: shows the resource's text in the open Script tab right away.
	static void push_text(const Ref<Resource> &p_resource);

	// The size limit of a data file (#919): one Editor Setting per format, `data_files/<format>/max_file_size_mb`, in MiB.
	static constexpr int DEFAULT_MAX_FILE_SIZE_MB = 4;
	// The format that decides the limit of a file: the name of the format of its ending (`JSON`, `Binary`), without one the ending.
	static String get_limit_format_of_path(const String &p_path);
	// The same for a resource; one that is not saved yet has the format of its class (get_format_of()).
	static String get_limit_format_of(const Ref<Resource> &p_resource);
	// The Editor Setting of a format; CFG has the one of INI.
	static String get_max_file_size_setting(const String &p_format);
	// The largest file of a format that is loaded as a whole, in bytes: its Editor Setting, at least 1 MiB; 4 MiB for a format
	// without one.
	static int64_t get_max_file_size(const String &p_format);
	// A text data file above the limit of its format (its kept text or its file on disk): the docks show a notice instead of
	// reading it into a table or a tree, which would block the editor (#873).
	static bool is_too_large(const Ref<Resource> &p_resource);
	// The text of the docks for a file that is too large: its size, its limit and the Editor Setting that sets it.
	static String get_too_large_hint(const String &p_format, int64_t p_file_size);
	// A data file that has no document because of its size. The docks and the Script tab say so (LargeFileNotice).
	static bool is_above_document_limit(const String &p_path);
	// Opened with the file on double-click in the Tables dock (#436, #810): every CSV (also a path CSV), INI files with numbered
	// sections, a record with plain values (a table of one row), a list of records with a shared key, at least two XML elements
	// of one tag; not .cfg and not too large.
	static bool can_open_automatically(const Ref<Resource> &p_resource);

	// The names of `edited_in`: the docks that can switch to MODE_EDIT.
	static const StringName &tables_dock();
	static const StringName &tree_dock();

	// True for a text file with a format (get_format_of()) that is not above the document limit, and for a table resource. False
	// for SQLite, binary and Parquet files, large CSV and JSON files.
	static bool is_supported(const Ref<Resource> &p_resource);
	// The document of a file; created on first use. Null when !is_supported().
	static Ref<EditorDataDocument> get_for(const Ref<Resource> &p_resource);

	Ref<Resource> get_file() const { return file; }
	String get_text() const;
	int get_history_id() const { return history_id; }

	Mode get_mode() const { return mode; }
	// Switches the mode. MODE_EDIT is refused (nothing changes) while can_edit() is not empty. MODE_VIEW clears `edited_in`.
	void set_mode(Mode p_mode);
	// Empty when Edit Mode can start, else why not (the text has an error).
	String can_edit() const;
	// Signals: `mode_changed(mode)`; `text_changed` when a commit, an undo or a redo changed the text (the Script tab shows it);
	// `flush_requested` before the mode goes to MODE_EDIT and before an undo or redo (the Script tab commits what it has typed).

	// The dock that is the editor in MODE_EDIT (tables_dock(), tree_dock()), for the lock bar of the Script tab.
	StringName get_edited_in() const { return edited_in; }
	void set_edited_in(const StringName &p_dock) { edited_in = p_dock; }

	// Comments in the text that a dock edit drops, because the writer of the format rewrites the whole file (YAML, TOML,
	// XML). 0 for formats whose writer keeps comments (JSON, INI, CSV, RON) and once accept_comment_loss() was called.
	int get_comments_lost_by_dock_edit() const;
	void accept_comment_loss() { comment_loss_accepted = true; }
	// Counts `#` comments (YAML, TOML), `//` and `/*` comments (RON) or `<!--` comments (XML) of a text; quoted ones do not count.
	static int count_comments(const String &p_text, const String &p_extension);

	// The text has a parse error (one error source for the Script tab and the docks).
	bool has_error() const;
	String get_error_message() const;
	// 1-based; 0 when unknown.
	int get_error_line() const;

	// Takes the text of the Script tab as the text of the file and records one undo step named `p_name`. False when it did
	// not change. Call after a typing pause; in MODE_EDIT the Script tab is read-only and does not call it.
	bool commit_text(const String &p_text, const String &p_name = String());
	// Undoes or redoes one step of the history wherever the focus is; returns the name of the step, empty when there was none.
	// An undo that lands on a text with an error leaves MODE_EDIT.
	String undo();
	String redo();
	bool has_undo() const;
	bool has_redo() const;

	// Unsaved changes: the history is not at the saved step, or the file was deleted on disk. The one answer for `(*)` in the
	// Script tab and the docks; `unsaved_changed` is emitted when it changes. Whoever wrote the file calls mark_saved(), which
	// emits `saved`.
	bool is_unsaved() const;
	// is_unsaved() without a file that was deleted on disk: steps of the history that are not saved.
	bool has_unsaved_edits() const;
	// Whether a dock must not close the file now: its unsaved edits are nowhere else.
	bool loses_edits_on_close() const;
	// The file differs from the disk whatever step the history is at: an undo step was dropped.
	void mark_unsaved();
	// The scene a built-in resource lies in, else an empty String; an edit of the resource marks that scene as unsaved.
	static String get_scene_path_of(const Ref<Resource> &p_resource);
	static void mark_scene_unsaved(const Ref<Resource> &p_resource);
	void mark_saved();
	// True while the file is deleted on disk (not through the FileSystem dock, which closes the file): the text stays open as
	// unsaved, a toast says so once, and saving writes the file again.
	bool check_missing();
	// Ctrl+S and Save All for a file open only in a dock (U7, U9): emits `flush_requested` (the Script tab and the docks
	// commit what they hold), writes the text to the path of the file and calls mark_saved(). Refused without a path.
	Error save();
	// Why `p_path` must not be overwritten with the text: it holds a file that could not be read. Empty when it can be saved.
	static String get_save_refusal(const Ref<Resource> &p_resource, const String &p_path);
	// Shows get_save_refusal(). False when that is not the reason.
	static bool show_save_refusal(const Ref<Resource> &p_resource, const String &p_path);
	// True when the file on disk holds the text of the resource. The safe save of the editor replaces the file when it is closed
	// and reports a locked one to nobody, so every save of a text file asks here before `(*)` goes.
	static bool is_written(const Ref<Resource> &p_resource, const String &p_path);
	static void show_save_error(const String &p_path);
	// True from the moment the editor quits; nothing unsaved is written then.
	static bool is_quitting();
	// Saves every document with unsaved edits and a path; returns how many were written.
	static int save_all();
	// The paths of the documents with unsaved edits, for the question before quitting.
	static PackedStringArray get_unsaved_paths();
	// The file was read from disk again (an external change, D9): the history ends, the text is saved, the Script tab shows it.
	// Emits `reloaded` (the docks build their tables again) and `text_changed`.
	void reloaded();
	// Reads the file from disk again and calls reloaded() on its document.
	static void reload_from_disk(const Ref<Resource> &p_resource);
	// An external change of a file with unsaved dock edits and no Script tab: asks before reload_from_disk().
	static void ask_reload_from_disk(const Ref<Resource> &p_resource);
	// The file of a loaded resource has other bytes now: reads it again, or asks first when it has unsaved edits.
	static void file_changed_on_disk(const Ref<Resource> &p_resource);
	// True when an external change of a file not open in the Script tab must ask first: its document has unsaved edits.
	static bool must_ask_before_reload(const Ref<Resource> &p_resource);
	// The document of a file if one exists; never creates one.
	static Ref<EditorDataDocument> find(const Ref<Resource> &p_resource);
	// A data dock holds the file (it took the history with acquire_history()). Closing the Script tab
	// then asks nothing and keeps the unsaved text: only the last user asks (D5).
	bool is_held_by_dock() const;

	EditorDataDocument(const Ref<Resource> &p_file);
	~EditorDataDocument();
};

VARIANT_ENUM_CAST(EditorDataDocument::Mode);
