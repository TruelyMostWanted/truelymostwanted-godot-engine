/**************************************************************************/
/*  data_serialize_as_dialog.h                                            */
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

#include "core/templates/local_vector.h"
#include "editor/data/data_serialize_backend.h"
#include "editor/data/data_transfer_request.h"
#include "scene/gui/dialogs.h"

class Button;
class CheckBox;
class DataSerializeLayoutDialog;
class DataSerializeSettingsPopup;
class EditorFileDialog;
class HBoxContainer;
class Label;
class LineEdit;
class OptionButton;
class PanelContainer;
class ScrollContainer;
class TextureRect;
class Tree;
class VBoxContainer;

// Serialize As > format (#868): the one dialog for arrays, dictionaries, resources and nodes in every format
// (`serialize-dialog.png`, `serialize-dialog-binary.png`, `nested-files-dialog.png`, `node-serialize-dialog.png`).
// Path, name, the files it will write, the checkboxes Data and DataLayout, Settings...; for nodes the picker on top.
// The write is the call of the format module; afterwards the files are selected in the FileSystem dock.
class DataSerializeAsDialog : public ConfirmationDialog {
	GDCLASS(DataSerializeAsDialog, ConfirmationDialog);

	DataTransferRequest request;
	DataSerializeBackend::Format format;
	Variant value; // The collection or resource; for nodes the records.
	Vector<DataSerializeBackend::PlannedFile> plan;
	ConfirmationDialog *overwrite_dialog = nullptr; // Asks before files that exist are written over (#868).
	bool building = false;
	Ref<Resource> custom_options; // The values of this export while Use Project Defaults is unticked.

	ScrollContainer *scroll = nullptr; // Holds `content`: a dialog with many planned files scrolls (#868).
	VBoxContainer *content = nullptr;
	LineEdit *source_edit = nullptr;
	LineEdit *path_edit = nullptr;
	Button *path_button = nullptr;
	Label *name_label = nullptr;
	LineEdit *name_edit = nullptr;
	Label *entry_label = nullptr;
	LineEdit *entry_edit = nullptr;
	Label *key_label = nullptr;
	LineEdit *key_edit = nullptr;
	Label *layout_label = nullptr;
	OptionButton *layout_choice = nullptr;
	CheckBox *data_check = nullptr;
	CheckBox *layout_check = nullptr;
	Label *flat_label = nullptr;
	PanelContainer *error_bar = nullptr; // Parquet: the red bar below the table, in place of `message_label`.
	TextureRect *error_icon = nullptr;
	Label *error_label = nullptr;
	Tree *files_tree = nullptr;
	Label *settings_label = nullptr;
	Label *message_label = nullptr;
	Label *ending_label = nullptr; // The ending is not one of the format: a hint, the write stays possible.
	Label *layout_note_label = nullptr; // A note that does not block the write (#869 M6).
	Button *settings_button = nullptr;
	EditorFileDialog *path_dialog = nullptr;
	EditorFileDialog *layout_dialog = nullptr;
	DataSerializeSettingsPopup *settings_popup = nullptr;
	DataSerializeLayoutDialog *layout_editor = nullptr;
	Button *layout_edit_button = nullptr;
	Label *size_hint_label = nullptr;
	Ref<Resource> working_layout; // `New from the class`: the layout the dialog builds once and `Edit...` changes.
	bool layout_edited = false;

	// The node picker (`node-serialize-dialog.png`).
	VBoxContainer *node_box = nullptr;
	CheckBox *children_radio = nullptr;
	CheckBox *below_radio = nullptr;
	CheckBox *self_check = nullptr;
	LineEdit *filter_edit = nullptr;
	Tree *class_tree = nullptr;
	Tree *variable_tree = nullptr;
	Tree *node_preview = nullptr;
	Label *node_preview_label = nullptr;
	Array node_records;
	// What was unticked the last time in this scene (`DataTransferMemory`, per scene file): used for the first fill only.
	Dictionary node_memory;
	bool use_memory_classes = false;
	bool use_memory_variables = false;
	String _get_scene_key() const;

	Ref<Resource> _resolve_options() const;
	Dictionary _get_fields() const;
	String _make_default_path() const;
	String _get_path() const;
	String _get_layout_saved_as() const;
	void _refresh();
	void _update_plan();
	void _update_size_hint();
	void _edit_layout();
	String _get_defaults_summary() const;
	void _fill_files();
	void _remember();
	Ref<Resource> _get_binary_layout() const;
	void _build_nodes_picker();
	void _refresh_node_classes();
	void _refresh_node_variables();
	void _refresh_node_records();
	NodeRecords::Scope _get_scope() const;

	void _text_changed(const String &p_text);
	void _field_toggled(bool p_on);
	void _browse_path();
	void _path_selected(const String &p_path);
	void _layout_choice_selected(int p_index);
	void _layout_file_selected(const String &p_path);
	void _popup_settings();
	void _settings_confirmed(bool p_use_defaults);
	void _scope_toggled(bool p_on, int p_which);
	void _node_item_edited();
	void _node_variable_edited();
	void _confirmed();
	void _write();

protected:
	void _notification(int p_what);

public:
	// What the dialog starts with for a file (#869 S11, M1-M3): Data and DataLayout from the format memory (both ticked at
	// first); Use Project Defaults ticked unless the file remembers it unticked; r_custom gets the own values remembered for
	// the file (else for the format), also while the tick is set, so unticking brings them back. Null for a format without options.
	static void load_start(const DataSerializeBackend::Format &p_format, const String &p_path, DataTransferRequest &r_request, Ref<Resource> &r_custom, Dictionary &r_file_memory);
	// The options of a write: fresh from the Project Settings, the own values unless the tick is set, then the dialog fields
	// (`name`, `record_name`, `key`) found by property name, which the tick never covers. The Project Settings are never written.
	static Ref<Resource> resolve_options(const DataSerializeBackend::Format &p_format, bool p_use_defaults, const Ref<Resource> &p_custom, const Dictionary &p_fields);
	// The FileMemory a write leaves: the dialog fields, the tick, the own values (kept while ticked) and the path of the layout.
	// A layout that is not saved and not written next to the data (`p_saved_as` empty) gives `layout = ""`, without a console
	// warning: the dialog shows get_layout_note() instead (#869 M6, decision of 2026-12-15 in #821).
	static Dictionary make_file_memory(bool p_use_defaults, const Ref<Resource> &p_custom, const Dictionary &p_fields, const Ref<Resource> &p_layout, const String &p_saved_as);
	// The note of the dialog for such a layout; empty when the layout is saved, written next to the data or absent.
	static String get_layout_note(const Ref<Resource> &p_layout, const String &p_saved_as);
	// The file a text of `Save to` means: without an ending it gets the one of the format. Empty when it names no file.
	static String get_target_path(const DataSerializeBackend::Format &p_format, const String &p_text);
	// The hint for an ending that is not one of the format; empty when it fits.
	static String get_ending_note(const DataSerializeBackend::Format &p_format, const String &p_path);
	// The text of a refused write: a list of objects in Parquet names the ways out of the dialog, else the message of the call.
	static String get_refusal(const DataSerializeBackend::Format &p_format, const String &p_message);
	// The fields the dialog shows for a format (#869 S15, S16, M12).
	static bool shows_name(const DataSerializeBackend::Format &p_format);
	static bool shows_entry_name(const DataSerializeBackend::Format &p_format, DataTransferRequest::TargetKind p_kind);
	static bool shows_key(const DataSerializeBackend::Format &p_format);
	static bool shows_settings(const DataSerializeBackend::Format &p_format);

	void popup_for(const DataTransferRequest &p_request, const String &p_format);

	DataSerializeAsDialog();
};
