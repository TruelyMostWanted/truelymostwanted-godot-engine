/**************************************************************************/
/*  text_editor.h                                                         */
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

#include "core/io/data_result.h"
#include "editor/data/editor_data_document.h"
#include "editor/script/script_editor_base.h"

class EditorDataFormat;
class FileDataLockBar;

class TextEditor : public TextEditorBase {
	GDCLASS(TextEditor, TextEditorBase);

	static ScriptEditorBase *create_editor(const Ref<Resource> &p_resource);

	static inline EditMenus *edit_menus = nullptr;

	// The text control of a `.json` file: JSONEdit, which checks and marks its text itself. Null for the other files and
	// without the json module: a plain CodeEdit, where this editor marks the line that the format of the file reports.
	CodeEdit *json_edit = nullptr;
	Color marked_color = Color(0, 0, 0, 0); // The color of the marks that are shown; transparent: none.

	// The document of a data file (#871): one text, one undo history and the mode, shared with the docks. Null for the other text
	// files. What is typed is committed to it after each typing pause; in Edit Mode this tab is read-only.
	Ref<EditorDataDocument> document;
	FileDataLockBar *lock_bar = nullptr;
	bool commit_pending = false;
	bool reloading = false;
	bool opening = false; // enable_editor() runs: the tab is shown for the first time.
	uint64_t checked_text = 0; // The text of the last live check (hash and length); 0: none.
	bool text_pending = false; // The text is shown when the editor enters the tree.

	void _text_typed();
	void _commit_pending();
	void _document_mode_changed(int p_mode);
	void _document_text_changed();
	bool _show_changed_lines(const String &p_text);
	void _document_saved();
	void _document_unsaved_changed();
	static CodeEdit *_create_text_edit(bool p_json);
	void _clear_marks();
	void _mark_line(int p_line);
	void _validate_markdown();
	void _validate_data();
	void _update_mark_color();
	bool _requires_space_indent() const;
	void _apply_space_indent();

protected:
	class EditMenusTEB : public EditMenus {
		GDCLASS(EditMenusTEB, EditMenus);

	public:
		virtual bool handles(ScriptEditorBase *p_seb) override { return Object::cast_to<TextEditor>(p_seb); }

		EditMenusTEB(DocumentEditorContainer *p_document_editor_container) : EditMenus(p_document_editor_container) {}
	};

	void _notification(int p_what);
	virtual void _show_edited_text() override;
	virtual void _validate_script() override;
	virtual void _text_edit_gui_input(const Ref<InputEvent> &p_ev) override;
	virtual bool _edit_option(int p_op) override;

public:
	virtual void reload_text() override;
	virtual void apply_code() override;
	virtual bool is_unsaved() override;
	virtual void tag_saved_version() override;
	virtual bool is_locked() const override;
	virtual void set_edited_resource(const Ref<Resource> &p_res) override;
	virtual void enable_editor() override;
	virtual void update_settings() override;
	virtual void convert_indent() override;

	virtual EditMenusBase *create_edit_menu(DocumentEditorContainer *p_document_editor_container) override { return memnew(EditMenusTEB(p_document_editor_container)); }

	static void register_editor();

	// `p_json`: the text control is a JSONEdit, if the json module is in the build.
	TextEditor(bool p_json = false);
};
