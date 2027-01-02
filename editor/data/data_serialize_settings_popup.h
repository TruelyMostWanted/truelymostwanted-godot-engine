/**************************************************************************/
/*  data_serialize_settings_popup.h                                       */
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

#include "core/io/resource.h"
#include "editor/data/data_serialize_backend.h"
#include "scene/gui/dialogs.h"

class CheckBox;
class EditorFileDialog;
class GridContainer;
class Label;
class MenuButton;
class VBoxContainer;

// `Settings...` of Serialize As (#868, `serialize-settings-popup.png`): the options of one export. Use Project Defaults is ticked at
// first: the fields are grayed out and show the Project Settings. Unticked, they are editable and the dialog remembers them.
// Save As... writes the options resource, Load... reads one. The Project Settings are never changed.
class DataSerializeSettingsPopup : public ConfirmationDialog {
	GDCLASS(DataSerializeSettingsPopup, ConfirmationDialog);

	struct Field {
		Object *owner = nullptr; // The options object or its `mapping`.
		StringName property;
		Control *control = nullptr;
		bool refused = false; // The options do not take the value of the control.
	};

	DataSerializeBackend::Format format;
	String scope_text;
	Ref<Resource> target; // The options of the dialog: they receive the values on OK.
	Ref<Resource> custom; // A copy of them, which the fields edit; `use_defaults` ticked keeps it but shows the defaults.
	Ref<Resource> defaults;
	Ref<Resource> result;
	String data_path; // The file of the export: Save As... starts next to it.
	Ref<Resource> resolved; // The options of the write with the dialog fields: Save As... saves those fields too.
	bool use_defaults = true;

	CheckBox *defaults_check = nullptr;
	VBoxContainer *fields_box = nullptr;
	Label *note_label = nullptr;
	Label *error_label = nullptr;
	Button *load_button = nullptr;
	Button *save_button = nullptr;
	EditorFileDialog *save_dialog = nullptr;
	EditorFileDialog *load_dialog = nullptr;
	Vector<Field> fields;
	Vector<String> variables; // The variables of the record class: the entries of the Selection menu.
	MenuButton *selection_button = nullptr;
	Ref<Resource> selection_owner; // The mapping whose `selection` the menu edits.

	void _rebuild();
	void _add_group(const String &p_title, Object *p_object, const Ref<Resource> &p_shown, bool p_mapping);
	void _add_header(const String &p_title);
	void _add_selection_row(const Ref<Resource> &p_mapping);
	void _update_selection_text();
	void _selection_pressed(int p_index);
	void _flag_pressed(int p_item, int p_index);
	void _defaults_toggled(bool p_on);
	void _field_changed(const Variant &p_signal_value, int p_index);
	// The error line shows the message and names a refused value; OK waits until that one is corrected.
	void _update_refused(const String &p_message = String());
	void _custom_action(const String &p_action);
	void _save_as_selected(const String &p_path);
	void _load_selected(const String &p_path);
	void _confirmed();

protected:
	static void _bind_methods();

public:
	// Save As... starts with `<data file name>_options.tres` next to the data (#810 M11).
	static String get_default_save_path(const String &p_data_path);
	// What Save As... writes: a deep copy of the shown options with the dialog fields (`name`, `record_name`, `key`, `layout`)
	// of the write; an unsaved layout is embedded.
	static Ref<Resource> make_saved(const Ref<Resource> &p_shown, const Ref<Resource> &p_resolved);
	// Load...: the options of the file as a deep copy into `p_custom` (nothing stays linked to the file); dialog fields are not
	// taken. A resource of another class changes nothing and gives the message.
	static Error load_into(const Ref<Resource> &p_custom, const String &p_path, String &r_message);

	// `p_custom` are the options of the dialog; they receive the values on OK, Cancel leaves them as they are. `p_use_defaults` is the tick.
	void popup_for(const DataSerializeBackend::Format &p_format, const Ref<Resource> &p_custom, bool p_use_defaults, const String &p_scope_text, const Vector<String> &p_variables = Vector<String>(), const String &p_data_path = String(), const Ref<Resource> &p_resolved = Ref<Resource>());
	bool get_use_defaults() const { return use_defaults; }

	DataSerializeSettingsPopup();
};
