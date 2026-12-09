/**************************************************************************/
/*  cheat_codes_settings_editor.cpp                                       */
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

#include "cheat_codes_settings_editor.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/settings/event_listener_line_edit.h"
#include "editor/settings/input_event_configuration_dialog.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/tree.h"
#include "scene/main/input_icon_server.h"

String CheatCodesSettingsEditor::_setting_name(const String &p_code) {
	return String(CheatCode::SETTING_PREFIX) + p_code;
}

Ref<CheatCode> CheatCodesSettingsEditor::_get_code(const String &p_code) {
	const String setting = _setting_name(p_code);
	if (p_code.is_empty() || !ProjectSettings::get_singleton()->has_setting(setting)) {
		return Ref<CheatCode>();
	}
	return CheatCode::from_dictionary(p_code, ProjectSettings::get_singleton()->get_setting(setting));
}

Ref<InputEvent> CheatCodesSettingsEditor::_get_cell_event(const Ref<CheatStep> &p_step, int p_column) {
	if (p_step.is_null()) {
		return Ref<InputEvent>();
	}
	switch (p_column) {
		case COLUMN_KEY:
			return p_step->get_key();
		case COLUMN_MOUSE_BUTTON:
			return p_step->get_mouse_button();
		case COLUMN_JOYPAD_BUTTON:
			return p_step->get_joypad_button();
		case COLUMN_JOYPAD_MOTION:
			return p_step->get_joypad_motion();
		default:
			return Ref<InputEvent>();
	}
}

void CheatCodesSettingsEditor::_set_cell_event(const Ref<CheatStep> &p_step, int p_column, const Ref<InputEvent> &p_event) {
	switch (p_column) {
		case COLUMN_KEY:
			p_step->set_key(p_event);
			break;
		case COLUMN_MOUSE_BUTTON:
			p_step->set_mouse_button(p_event);
			break;
		case COLUMN_JOYPAD_BUTTON:
			p_step->set_joypad_button(p_event);
			break;
		case COLUMN_JOYPAD_MOTION:
			p_step->set_joypad_motion(p_event);
			break;
		default:
			break;
	}
}

Ref<CheatStep> CheatCodesSettingsEditor::_get_row_step(const Ref<CheatCode> &p_code, int p_row, bool p_create) {
	if (p_row == HOLD_ROW) {
		Ref<CheatStep> hold = p_code->get_hold();
		if (hold.is_null() && p_create) {
			hold.instantiate();
			p_code->set_hold(hold);
		}
		return hold;
	}
	const TypedArray<CheatStep> steps = p_code->get_steps();
	return p_row >= 0 && p_row < steps.size() ? Ref<CheatStep>(steps[p_row]) : Ref<CheatStep>();
}

String CheatCodesSettingsEditor::_validate_name(const String &p_name) const {
	if (p_name.is_empty()) {
		return TTR("The name of a cheat code must not be empty.");
	}
	for (const char32_t c : { U'/', U':', U'=', U'"', U'\\' }) {
		if (p_name.contains_char(c)) {
			return TTR("The name of a cheat code must not contain '/', ':', '=', '\"' or '\\'.");
		}
	}
	if (ProjectSettings::get_singleton()->has_setting(_setting_name(p_name))) {
		return vformat(TTR("A cheat code named \"%s\" already exists."), p_name);
	}
	return String();
}

void CheatCodesSettingsEditor::_commit(const String &p_code, const Ref<CheatCode> &p_new_code, const String &p_action) {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const String setting = _setting_name(p_code);
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action);
	if (p_new_code.is_valid()) {
		undo_redo->add_do_method(settings, "set", setting, p_new_code->to_dictionary());
	} else {
		undo_redo->add_do_method(settings, "clear", setting);
	}
	if (settings->has_setting(setting)) {
		undo_redo->add_undo_method(settings, "set", setting, settings->get_setting(setting));
		undo_redo->add_undo_method(settings, "set_order", setting, settings->get_order(setting));
	} else {
		undo_redo->add_undo_method(settings, "clear", setting);
	}
	// Deferred: the tree is rebuilt, not while it still sends the signal of a button or an edit.
	undo_redo->add_do_method(this, "call_deferred", "update_cheat_codes");
	undo_redo->add_undo_method(this, "call_deferred", "update_cheat_codes");
	undo_redo->add_do_method(this, "emit_signal", "cheat_codes_changed");
	undo_redo->add_undo_method(this, "emit_signal", "cheat_codes_changed");
	undo_redo->commit_action();
}

void CheatCodesSettingsEditor::_fill_row(TreeItem *p_item, const Ref<CheatStep> &p_step) {
	const int icon_size = get_theme_constant(SNAME("class_icon_size"), EditorStringName(Editor));
	for (int column = COLUMN_KEY; column <= COLUMN_JOYPAD_MOTION; column++) {
		const Ref<InputEvent> event = _get_cell_event(p_step, column);
		if (event.is_valid()) {
			p_item->set_text(column, EventListenerLineEdit::get_event_text(event, false));
			// The glyph of the project's InputIconTheme (#198), limited to the editor icon size.
			const Ref<Texture2D> icon = InputIconServer::get_singleton() ? InputIconServer::get_singleton()->get_icon(event) : Ref<Texture2D>();
			if (icon.is_valid()) {
				p_item->set_icon(column, icon);
				p_item->set_icon_max_width(column, icon_size);
			}
			p_item->add_button(column, get_editor_theme_icon(SNAME("Edit")), BUTTON_EDIT_EVENT, false, TTR("Edit Event"));
			p_item->add_button(column, get_editor_theme_icon(SNAME("Remove")), BUTTON_CLEAR_EVENT, false, TTR("Remove Event"));
		} else {
			p_item->add_button(column, get_editor_theme_icon(SNAME("Add")), BUTTON_EDIT_EVENT, false, TTR("Add Event"));
		}
	}
}

void CheatCodesSettingsEditor::update_cheat_codes() {
	if (!tree) {
		return;
	}
	updating = true;
	tree->clear();
	TreeItem *root = tree->create_item();

	List<PropertyInfo> properties_list;
	ProjectSettings::get_singleton()->get_property_list(&properties_list);
	bool has_selected = false;
	int count = 0;
	for (const PropertyInfo &property : properties_list) {
		if (!property.name.begins_with(CheatCode::SETTING_PREFIX)) {
			continue;
		}
		const String name = property.name.trim_prefix(CheatCode::SETTING_PREFIX);
		const Ref<CheatCode> code = _get_code(name);
		if (code.is_null()) {
			continue;
		}
		count++;
		TreeItem *code_item = tree->create_item(root);
		code_item->set_text(COLUMN_NAME, name);
		code_item->set_editable(COLUMN_NAME, true);
		code_item->set_metadata(COLUMN_NAME, name);
		for (int column = 0; column < COLUMN_MAX; column++) {
			code_item->set_custom_bg_color(column, get_theme_color(SNAME("prop_subsection"), EditorStringName(Editor)));
		}
		code_item->set_tooltip_text(COLUMN_NAME, code->get_command_line());
		code_item->add_button(COLUMN_BUTTONS, get_editor_theme_icon(SNAME("Add")), BUTTON_ADD_STEP, false, TTR("Add Step"));
		code_item->add_button(COLUMN_BUTTONS, get_editor_theme_icon(SNAME("Keyboard")), BUTTON_FILL_FROM_NAME, false, TTR("Fill From Name: one key step per character of the name."));
		code_item->add_button(COLUMN_BUTTONS, get_editor_theme_icon(SNAME("Remove")), BUTTON_REMOVE, false, TTR("Remove Cheat Code"));

		TreeItem *hold_item = tree->create_item(code_item);
		hold_item->set_text(COLUMN_NAME, TTR("Hold"));
		hold_item->set_tooltip_text(COLUMN_NAME, TTR("Pressed for the whole code (for example Ctrl); releasing it starts over."));
		hold_item->set_metadata(COLUMN_NAME, HOLD_ROW);
		_fill_row(hold_item, code->get_hold());
		if (code->get_hold().is_valid() && !code->get_hold()->is_empty()) {
			hold_item->add_button(COLUMN_BUTTONS, get_editor_theme_icon(SNAME("Remove")), BUTTON_REMOVE, false, TTR("Remove Hold"));
		}

		const TypedArray<CheatStep> steps = code->get_steps();
		for (int i = 0; i < steps.size(); i++) {
			TreeItem *step_item = tree->create_item(code_item);
			step_item->set_text(COLUMN_NAME, vformat(TTR("Step %d"), i + 1));
			step_item->set_metadata(COLUMN_NAME, i);
			_fill_row(step_item, steps[i]);
			step_item->add_button(COLUMN_BUTTONS, get_editor_theme_icon(SNAME("Remove")), BUTTON_REMOVE, false, TTR("Remove Step"));
		}
		if (name == selected_code) {
			code_item->select(COLUMN_NAME);
			has_selected = true;
		}
	}
	if (!has_selected) {
		selected_code = String();
	}
	empty_label->set_visible(count == 0);
	tree->set_visible(count > 0);
	updating = false;
	_update_properties();
}

void CheatCodesSettingsEditor::_update_properties() {
	const Ref<CheatCode> code = _get_code(selected_code);
	properties->set_visible(code.is_valid());
	if (code.is_null()) {
		return;
	}
	updating = true;
	command_line_edit->set_text(code->get_command_line());
	step_time_spin->set_value(code->get_step_time());
	once_check->set_pressed(code->is_once());
	updating = false;
}

void CheatCodesSettingsEditor::_add_text_changed(const String &p_text) {
	const String error = _validate_name(p_text.strip_edges());
	add_button->set_disabled(!error.is_empty());
	add_button->set_tooltip_text(p_text.strip_edges().is_empty() ? String() : error);
}

void CheatCodesSettingsEditor::_add_pressed() {
	const String name = add_edit->get_text().strip_edges();
	if (!_validate_name(name).is_empty()) {
		return;
	}
	Ref<CheatCode> code;
	code.instantiate();
	code->set_code_name(name);
	code->fill_keys_from_name();
	selected_code = name;
	_commit(name, code, TTR("Add Cheat Code"));
	add_edit->clear();
	_add_text_changed(String());
}

void CheatCodesSettingsEditor::_tree_button_clicked(Object *p_item, int p_column, int p_id, MouseButton p_button) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item || p_button != MouseButton::LEFT) {
		return;
	}
	const bool is_code_row = item->get_parent() == tree->get_root();
	const String name = is_code_row ? String(item->get_metadata(COLUMN_NAME)) : String(item->get_parent()->get_metadata(COLUMN_NAME));
	const int row = is_code_row ? 0 : int(item->get_metadata(COLUMN_NAME));
	const Ref<CheatCode> code = _get_code(name);
	if (code.is_null()) {
		return;
	}
	switch (p_id) {
		case BUTTON_ADD_STEP: {
			TypedArray<CheatStep> steps = code->get_steps();
			Ref<CheatStep> step;
			step.instantiate();
			steps.push_back(step);
			code->set_steps(steps);
			_commit(name, code, TTR("Add Cheat Code Step"));
		} break;
		case BUTTON_FILL_FROM_NAME: {
			code->fill_keys_from_name();
			_commit(name, code, TTR("Fill Cheat Code From Name"));
		} break;
		case BUTTON_REMOVE: {
			if (is_code_row) {
				_commit(name, Ref<CheatCode>(), TTR("Remove Cheat Code"));
			} else if (row == HOLD_ROW) {
				code->set_hold(Ref<CheatStep>());
				_commit(name, code, TTR("Remove Cheat Code Hold"));
			} else {
				TypedArray<CheatStep> steps = code->get_steps();
				steps.remove_at(row);
				code->set_steps(steps);
				_commit(name, code, TTR("Remove Cheat Code Step"));
			}
		} break;
		case BUTTON_EDIT_EVENT: {
			_edit_event(name, row, p_column);
		} break;
		case BUTTON_CLEAR_EVENT: {
			const Ref<CheatStep> step = _get_row_step(code, row, false);
			if (step.is_valid()) {
				_set_cell_event(step, p_column, Ref<InputEvent>());
				_commit(name, code, TTR("Remove Cheat Code Event"));
			}
		} break;
		default:
			break;
	}
}

void CheatCodesSettingsEditor::_tree_item_activated() {
	TreeItem *item = tree->get_selected();
	const int column = tree->get_selected_column();
	if (!item || item->get_parent() == tree->get_root() || column < COLUMN_KEY || column > COLUMN_JOYPAD_MOTION) {
		return;
	}
	_edit_event(item->get_parent()->get_metadata(COLUMN_NAME), item->get_metadata(COLUMN_NAME), column);
}

void CheatCodesSettingsEditor::_tree_item_selected() {
	if (updating) {
		return;
	}
	TreeItem *item = tree->get_selected();
	if (item && item->get_parent() != tree->get_root()) {
		item = item->get_parent();
	}
	selected_code = item ? String(item->get_metadata(COLUMN_NAME)) : String();
	_update_properties();
}

void CheatCodesSettingsEditor::_tree_item_edited() {
	TreeItem *item = tree->get_edited();
	if (!item || item->get_parent() != tree->get_root()) {
		return;
	}
	const String old_name = item->get_metadata(COLUMN_NAME);
	const String new_name = item->get_text(COLUMN_NAME).strip_edges();
	if (new_name == old_name) {
		return;
	}
	const String error = _validate_name(new_name);
	if (!error.is_empty()) {
		item->set_text(COLUMN_NAME, old_name);
		EditorNode::get_singleton()->show_warning(error);
		return;
	}
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const String old_setting = _setting_name(old_name);
	const String new_setting = _setting_name(new_name);
	const Variant value = settings->get_setting(old_setting);
	const int order = settings->get_order(old_setting);
	selected_code = new_name;

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Rename Cheat Code"));
	undo_redo->add_do_method(settings, "clear", old_setting);
	undo_redo->add_do_method(settings, "set", new_setting, value);
	undo_redo->add_do_method(settings, "set_order", new_setting, order);
	undo_redo->add_undo_method(settings, "clear", new_setting);
	undo_redo->add_undo_method(settings, "set", old_setting, value);
	undo_redo->add_undo_method(settings, "set_order", old_setting, order);
	// Deferred: the tree is rebuilt, not while it still sends the signal of a button or an edit.
	undo_redo->add_do_method(this, "call_deferred", "update_cheat_codes");
	undo_redo->add_undo_method(this, "call_deferred", "update_cheat_codes");
	undo_redo->add_do_method(this, "emit_signal", "cheat_codes_changed");
	undo_redo->add_undo_method(this, "emit_signal", "cheat_codes_changed");
	undo_redo->commit_action();
}

void CheatCodesSettingsEditor::_edit_event(const String &p_code, int p_row, int p_column) {
	const Ref<CheatCode> code = _get_code(p_code);
	if (code.is_null()) {
		return;
	}
	editing_code = p_code;
	editing_row = p_row;
	editing_column = p_column;
	static const int types[COLUMN_MAX] = { 0, INPUT_KEY, INPUT_MOUSE_BUTTON, INPUT_JOY_BUTTON, INPUT_JOY_MOTION, 0 };
	event_dialog->set_allowed_input_types(types[p_column]);
	event_dialog->popup_and_configure(_get_cell_event(_get_row_step(code, p_row, false), p_column), p_code);
}

void CheatCodesSettingsEditor::_event_confirmed() {
	const Ref<InputEvent> event = event_dialog->get_event();
	const Ref<CheatCode> code = _get_code(editing_code);
	if (event.is_null() || code.is_null()) {
		return;
	}
	const Ref<CheatStep> step = _get_row_step(code, editing_row, true);
	if (step.is_null()) {
		return;
	}
	_set_cell_event(step, editing_column, event);
	_commit(editing_code, code, TTR("Edit Cheat Code Event"));
}

void CheatCodesSettingsEditor::_command_line_changed() {
	const Ref<CheatCode> code = _get_code(selected_code);
	if (updating || code.is_null() || code->get_command_line() == command_line_edit->get_text()) {
		return;
	}
	code->set_command_line(command_line_edit->get_text());
	_commit(selected_code, code, TTR("Change Cheat Code Command Line"));
}

void CheatCodesSettingsEditor::_step_time_changed(double p_value) {
	const Ref<CheatCode> code = _get_code(selected_code);
	if (updating || code.is_null()) {
		return;
	}
	code->set_step_time(p_value);
	_commit(selected_code, code, TTR("Change Cheat Code Step Time"));
}

void CheatCodesSettingsEditor::_once_toggled(bool p_pressed) {
	const Ref<CheatCode> code = _get_code(selected_code);
	if (updating || code.is_null()) {
		return;
	}
	code->set_once(p_pressed);
	_commit(selected_code, code, TTR("Change Cheat Code Once"));
}

void CheatCodesSettingsEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
			if (is_inside_tree()) {
				update_cheat_codes();
			}
		} break;
	}
}

void CheatCodesSettingsEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("update_cheat_codes"), &CheatCodesSettingsEditor::update_cheat_codes);
	ADD_SIGNAL(MethodInfo("cheat_codes_changed"));
}

CheatCodesSettingsEditor::CheatCodesSettingsEditor() {
	ProjectSettings::get_singleton()->add_hidden_prefix(CheatCode::SETTING_PREFIX);

	HBoxContainer *add_row = memnew(HBoxContainer);
	add_child(add_row);
	add_edit = memnew(LineEdit);
	add_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	add_edit->set_placeholder(TTR("Add New Cheat Code"));
	add_edit->set_accessibility_name(TTRC("Add New Cheat Code"));
	add_edit->set_clear_button_enabled(true);
	add_edit->connect(SceneStringName(text_changed), callable_mp(this, &CheatCodesSettingsEditor::_add_text_changed));
	add_edit->connect(SceneStringName(text_submitted), callable_mp(this, &CheatCodesSettingsEditor::_add_pressed).unbind(1));
	add_row->add_child(add_edit);
	add_button = memnew(Button);
	add_button->set_text(TTR("Add"));
	add_button->set_disabled(true);
	add_button->connect(SceneStringName(pressed), callable_mp(this, &CheatCodesSettingsEditor::_add_pressed));
	add_row->add_child(add_button);

	empty_label = memnew(Label);
	empty_label->set_text(TTR("No cheat codes yet. Type a name like IDDQD and press Add: the name fills the Key column, one step per character."));
	empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	// A wrapping Label without a minimum width would make the dialog thousands of pixels tall.
	empty_label->set_custom_minimum_size(Size2(300 * EDSCALE, 0));
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_v_size_flags(SIZE_EXPAND_FILL);
	empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	add_child(empty_label);

	tree = memnew(Tree);
	tree->set_v_size_flags(SIZE_EXPAND_FILL);
	tree->set_columns(COLUMN_MAX);
	tree->set_hide_root(true);
	tree->set_column_titles_visible(true);
	tree->set_column_title(COLUMN_NAME, TTR("Cheat Code"));
	tree->set_column_title(COLUMN_KEY, TTR("Key"));
	tree->set_column_title(COLUMN_MOUSE_BUTTON, TTR("Mouse Button"));
	tree->set_column_title(COLUMN_JOYPAD_BUTTON, TTR("Joypad Button"));
	tree->set_column_title(COLUMN_JOYPAD_MOTION, TTR("Joypad Motion"));
	tree->set_column_expand(COLUMN_BUTTONS, false);
	tree->set_select_mode(Tree::SELECT_SINGLE);
	tree->set_accessibility_name(TTRC("Cheat Codes"));
	tree->connect("button_clicked", callable_mp(this, &CheatCodesSettingsEditor::_tree_button_clicked));
	tree->connect("item_activated", callable_mp(this, &CheatCodesSettingsEditor::_tree_item_activated));
	tree->connect("item_selected", callable_mp(this, &CheatCodesSettingsEditor::_tree_item_selected));
	tree->connect("item_edited", callable_mp(this, &CheatCodesSettingsEditor::_tree_item_edited));
	add_child(tree);

	properties = memnew(HBoxContainer);
	add_child(properties);
	Label *command_label = memnew(Label(TTR("Command Line")));
	properties->add_child(command_label);
	command_line_edit = memnew(LineEdit);
	command_line_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	command_line_edit->set_placeholder("/cheats enable");
	command_line_edit->set_accessibility_name(TTRC("Command Line"));
	command_line_edit->connect(SceneStringName(text_submitted), callable_mp(this, &CheatCodesSettingsEditor::_command_line_changed).unbind(1));
	command_line_edit->connect(SceneStringName(focus_exited), callable_mp(this, &CheatCodesSettingsEditor::_command_line_changed));
	properties->add_child(command_line_edit);
	Label *step_time_label = memnew(Label(TTR("Step Time")));
	properties->add_child(step_time_label);
	step_time_spin = memnew(SpinBox);
	step_time_spin->set_min(0);
	step_time_spin->set_max(10);
	step_time_spin->set_step(0.05);
	step_time_spin->set_allow_greater(true);
	step_time_spin->set_suffix("s");
	step_time_spin->set_tooltip_text(TTR("The longest pause between two steps; 0 waits forever."));
	step_time_spin->set_accessibility_name(TTRC("Step Time"));
	step_time_spin->connect(SceneStringName(value_changed), callable_mp(this, &CheatCodesSettingsEditor::_step_time_changed));
	properties->add_child(step_time_spin);
	once_check = memnew(CheckBox);
	once_check->set_text(TTR("Once"));
	once_check->set_tooltip_text(TTR("The code works once per run."));
	once_check->connect(SceneStringName(toggled), callable_mp(this, &CheatCodesSettingsEditor::_once_toggled));
	properties->add_child(once_check);
	properties->hide();

	event_dialog = memnew(InputEventConfigurationDialog);
	event_dialog->connect(SceneStringName(confirmed), callable_mp(this, &CheatCodesSettingsEditor::_event_confirmed));
	add_child(event_dialog);
}
