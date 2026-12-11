/**************************************************************************/
/*  data_deserialize_from_dialog.h                                        */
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

#include "core/templates/hash_set.h"
#include "editor/data/data_serialize_backend.h"
#include "editor/data/data_transfer_request.h"
#include "scene/gui/dialogs.h"

class Button;
class CheckBox;
class EditorFileDialog;
class Label;
class LineEdit;
class OptionButton;
class Tree;

// Deserialize From... (#868): pick a file, see what arrives, then confirm (`deserialize-preview.png`,
// `node-deserialize-preview.png`, `resource-menu.png`). One preview for arrays, dictionaries, resources and nodes. A value that
// does not fit blocks the button and nothing changes; an unknown name is only a note; node trees never create nodes. Replace is
// the default (never remembered), Append the other choice; the change is one undo step.
class DataDeserializeFromDialog : public ConfirmationDialog {
	GDCLASS(DataDeserializeFromDialog, ConfirmationDialog);

	struct Pending {
		Variant new_value; // Collections: the value for the property (replace or append applied).
		Vector<NodeRecords::Change> changes; // Resources and nodes.
		bool valid = false;
	};

	DataTransferRequest request;
	DataSerializeBackend::Format format;
	bool has_format = false;
	Pending pending;

	LineEdit *file_edit = nullptr;
	Button *file_button = nullptr;
	Label *mode_label = nullptr;
	CheckBox *replace_radio = nullptr;
	CheckBox *append_radio = nullptr;
	Label *preview_label = nullptr;
	Tree *preview_tree = nullptr;
	Tree *notes_tree = nullptr;
	Label *footer_label = nullptr;
	EditorFileDialog *file_dialog = nullptr;
	bool updating = false;

	// A file with several named lists (JSON, YAML, TOML, XML, INI): the List picker chooses one; it is the `name` option.
	Label *list_label = nullptr;
	OptionButton *list_choice = nullptr;
	String chosen_list;

	// A value of a record that does not fit its variable, found by reading the records one by one.
	struct BadValue {
		int record = 0;
		String variable;
		String message;
	};

	void _load();
	void _show_failure(const String &p_message, int p_line, const String &p_variable);
	void _add_note(int p_line, const String &p_where, const String &p_note, bool p_bad);
	void _pick_list(const Ref<Resource> &p_options);
	void _list_selected(int p_index);
	void _collect_bad(const Array &p_records, const Variant &p_type, const Ref<Resource> &p_options, Vector<BadValue> &r_bad, HashSet<String> &r_unknown) const;
	void _load_collection(const Ref<Resource> &p_options);
	void _load_resource(const Ref<Resource> &p_options);
	void _load_nodes(const Ref<Resource> &p_options);
	void _set_blocked(const String &p_message);
	Ref<Resource> _get_binary_layout(const String &p_path) const;
	void _file_selected(const String &p_path);
	void _file_text_submitted(const String &p_path);
	void _mode_toggled(bool p_on, int p_which);
	void _browse();
	void _confirmed();

public:
	// Opens the file dialog first; the dialog shows after a file is picked.
	// `p_path` set: that file is read at once, no file dialog (also the entry for scripted checks).
	void popup_for(const DataTransferRequest &p_request, const String &p_path = String());

	DataDeserializeFromDialog();
};
