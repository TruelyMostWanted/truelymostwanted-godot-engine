/**************************************************************************/
/*  cheat_codes_settings_editor.h                                         */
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

#include "core/input/cheat_code.h"
#include "scene/gui/box_container.h"

class Button;
class CheckBox;
class InputEventConfigurationDialog;
class Label;
class LineEdit;
class SpinBox;
class Tree;
class TreeItem;

// Project Settings tab "Cheat Codes" (#647), built like the Input Map: one code per `cheat_codes/<name>` setting, a
// row for the hold step and one per step, one column per kind (Key, Mouse Button, Joypad Button, Joypad Motion). Events
// are recorded with the InputEventConfigurationDialog and shown with the glyphs of the InputIconServer.
class CheatCodesSettingsEditor : public VBoxContainer {
	GDCLASS(CheatCodesSettingsEditor, VBoxContainer);

	enum Column {
		COLUMN_NAME,
		COLUMN_KEY,
		COLUMN_MOUSE_BUTTON,
		COLUMN_JOYPAD_BUTTON,
		COLUMN_JOYPAD_MOTION,
		COLUMN_BUTTONS,
		COLUMN_MAX,
	};

	enum ButtonId {
		BUTTON_ADD_STEP,
		BUTTON_FILL_FROM_NAME,
		BUTTON_REMOVE,
		BUTTON_EDIT_EVENT,
		BUTTON_CLEAR_EVENT,
	};

	static constexpr int HOLD_ROW = -1;

	LineEdit *add_edit = nullptr;
	Button *add_button = nullptr;
	Tree *tree = nullptr;
	Label *empty_label = nullptr;
	HBoxContainer *properties = nullptr;
	LineEdit *command_line_edit = nullptr;
	SpinBox *step_time_spin = nullptr;
	CheckBox *once_check = nullptr;
	InputEventConfigurationDialog *event_dialog = nullptr;

	String selected_code;
	// The cell the event dialog edits.
	String editing_code;
	int editing_row = 0;
	int editing_column = 0;
	bool updating = false;

	static String _setting_name(const String &p_code);
	static Ref<CheatCode> _get_code(const String &p_code);
	static Ref<InputEvent> _get_cell_event(const Ref<CheatStep> &p_step, int p_column);
	static void _set_cell_event(const Ref<CheatStep> &p_step, int p_column, const Ref<InputEvent> &p_event);
	static Ref<CheatStep> _get_row_step(const Ref<CheatCode> &p_code, int p_row, bool p_create);
	String _validate_name(const String &p_name) const;

	void _commit(const String &p_code, const Ref<CheatCode> &p_new_code, const String &p_action);
	void _fill_row(TreeItem *p_item, const Ref<CheatStep> &p_step);
	void _update_properties();

	void _add_text_changed(const String &p_text);
	void _add_pressed();
	void _tree_button_clicked(Object *p_item, int p_column, int p_id, MouseButton p_button);
	void _tree_item_activated();
	void _tree_item_selected();
	void _tree_item_edited();
	void _edit_event(const String &p_code, int p_row, int p_column);
	void _event_confirmed();
	void _command_line_changed();
	void _step_time_changed(double p_value);
	void _once_toggled(bool p_pressed);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Reads the `cheat_codes/` settings again; called when the Project Settings dialog opens and after undo/redo.
	void update_cheat_codes();

	CheatCodesSettingsEditor();
};
