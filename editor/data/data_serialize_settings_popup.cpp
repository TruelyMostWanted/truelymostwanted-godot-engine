/**************************************************************************/
/*  data_serialize_settings_popup.cpp                                     */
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

#include "data_serialize_settings_popup.h"

#include "core/io/property_selection.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "editor/data/data_transfer_style.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"

static bool _is_shown_property(const PropertyInfo &p_info, bool p_mapping) {
	if (!(p_info.usage & PROPERTY_USAGE_EDITOR) || p_info.type == Variant::OBJECT) {
		return false;
	}
	// `check_counts` is only for loading (TOON).
	static const char *hidden[] = { "name", "record_name", "key", "check_counts", "build_on_worker", "resource_local_to_scene", "resource_name", "resource_path", nullptr };
	for (int i = 0; hidden[i]; i++) {
		if (p_info.name == hidden[i]) {
			return false;
		}
	}
	return p_info.type == Variant::STRING || p_info.type == Variant::BOOL || p_info.type == Variant::INT || p_info.type == Variant::FLOAT || p_mapping;
}

// The ticked flags of a menu that holds one flag per item.
static int64_t _get_ticked_flags(const MenuButton *p_button) {
	const PopupMenu *menu = p_button->get_popup();
	int64_t flags = 0;
	for (int i = 0; i < menu->get_item_count(); i++) {
		flags |= menu->is_item_checked(i) ? int64_t(menu->get_item_metadata(i)) : 0;
	}
	return flags;
}

static void _update_flags_text(MenuButton *p_button) {
	const PopupMenu *menu = p_button->get_popup();
	PackedStringArray names;
	for (int i = 0; i < menu->get_item_count(); i++) {
		if (menu->is_item_checked(i)) {
			names.push_back(menu->get_item_text(i));
		}
	}
	p_button->set_text(names.is_empty() ? TTR("None") : String(", ").join(names));
}

void DataSerializeSettingsPopup::_add_header(const String &p_title) {
	Label *label = DataTransferStyle::make_label(p_title, SNAME("FileDataTitleLabel"));
	fields_box->add_child(label);
}

void DataSerializeSettingsPopup::_add_group(const String &p_title, Object *p_object, const Ref<Resource> &p_shown, bool p_mapping) {
	if (!p_object || p_shown.is_null()) {
		return;
	}
	List<PropertyInfo> properties;
	p_shown->get_property_list(&properties);
	bool header_added = false;
	for (const PropertyInfo &info : properties) {
		if (!_is_shown_property(info, p_mapping) || info.name == "selection") {
			continue;
		}
		if (!header_added) {
			_add_header(p_title);
			header_added = true;
		}
		HBoxContainer *row = memnew(HBoxContainer);
		// Grayed out with the fields while Use Project Defaults is ticked (`serialize-settings-popup.png`).
		row->add_child(DataTransferStyle::make_label(String(info.name).capitalize(), use_defaults ? DataTransferStyle::label_dim() : DataTransferStyle::label_head(), 150));
		Control *control = nullptr;
		const int index = fields.size();
		const Variant value = p_shown->get(info.name);
		if (info.type == Variant::BOOL) {
			CheckBox *check = memnew(CheckBox);
			check->set_text(value ? TTR("On") : TTR("Off"));
			check->set_pressed_no_signal(value);
			check->connect(SceneStringName(toggled), callable_mp(this, &DataSerializeSettingsPopup::_field_changed).bind(index));
			control = check;
		} else if (info.type == Variant::INT && info.hint == PROPERTY_HINT_ENUM) {
			OptionButton *option = memnew(OptionButton);
			const Vector<String> names = info.hint_string.split(",");
			for (int i = 0; i < names.size(); i++) {
				option->add_item(names[i], i);
			}
			option->select((int)value);
			option->connect(SceneStringName(item_selected), callable_mp(this, &DataSerializeSettingsPopup::_field_changed).bind(index));
			control = option;
		} else if (info.type == Variant::INT && info.hint == PROPERTY_HINT_FLAGS) {
			// One tick per flag, as the Selection row.
			MenuButton *button = memnew(MenuButton);
			button->set_flat(false);
			button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
			button->set_clip_text(true); // All names together are wider than the popup.
			PopupMenu *menu = button->get_popup();
			menu->set_hide_on_checkable_item_selection(false);
			const Vector<String> names = info.hint_string.split(",");
			for (int i = 0; i < names.size(); i++) {
				const int64_t flag = names[i].contains_char(':') ? names[i].get_slicec(':', 1).to_int() : int64_t(1) << i;
				menu->add_check_item(names[i].get_slicec(':', 0), i);
				menu->set_item_metadata(i, flag);
				menu->set_item_checked(i, flag != 0 && (int64_t(value) & flag) == flag);
			}
			_update_flags_text(button);
			menu->connect("id_pressed", callable_mp(this, &DataSerializeSettingsPopup::_flag_pressed).bind(index));
			control = button;
		} else if (info.type == Variant::STRING && String(info.name).contains("indent")) {
			// Indent as a choice, not the raw "\t" (`serialize-settings-popup.png`: Tab).
			OptionButton *option = memnew(OptionButton);
			const String indents[] = { "\t", "  ", "    ", "" };
			const String names[] = { TTR("Tab"), TTR("2 Spaces"), TTR("4 Spaces"), TTR("None") };
			int selected = -1;
			for (int i = 0; i < 4; i++) {
				option->add_item(names[i], i);
				option->set_item_metadata(i, indents[i]);
				selected = String(value) == indents[i] ? i : selected;
			}
			if (selected < 0) {
				option->add_item(String(value).c_escape(), 4);
				option->set_item_metadata(4, String(value));
				selected = 4;
			}
			option->select(selected);
			option->connect(SceneStringName(item_selected), callable_mp(this, &DataSerializeSettingsPopup::_field_changed).bind(index));
			control = option;
		} else if (info.type == Variant::INT && info.hint == PROPERTY_HINT_RANGE) {
			SpinBox *spin = memnew(SpinBox);
			const Vector<String> range = info.hint_string.split(",");
			spin->set_min(range[0].to_float());
			spin->set_max(range.size() > 1 ? range[1].to_float() : double(INT32_MAX));
			spin->set_step(1);
			spin->set_update_on_text_changed(true); // OK takes a number that is typed and not confirmed yet.
			DataTransferStyle::apply_input(spin->get_line_edit());
			spin->set_value_no_signal(value);
			spin->connect(SceneStringName(value_changed), callable_mp(this, &DataSerializeSettingsPopup::_field_changed).bind(index));
			control = spin;
		} else {
			LineEdit *edit = memnew(LineEdit);
			edit->set_text(String(value).c_escape());
			DataTransferStyle::apply_input(edit);
			edit->set_placeholder(info.hint == PROPERTY_HINT_PLACEHOLDER_TEXT ? info.hint_string : String());
			edit->connect(SceneStringName(text_changed), callable_mp(this, &DataSerializeSettingsPopup::_field_changed).bind(index));
			control = edit;
		}
		control->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		row->add_child(control);
		fields_box->add_child(row);
		Field field;
		field.owner = p_object;
		field.property = info.name;
		field.control = control;
		fields.push_back(field);
		if (use_defaults) {
			if (Button *button = Object::cast_to<Button>(control)) {
				button->set_disabled(true);
			} else if (LineEdit *edit = Object::cast_to<LineEdit>(control)) {
				edit->set_editable(false);
			} else if (SpinBox *spin = Object::cast_to<SpinBox>(control)) {
				spin->set_editable(false);
				spin->get_line_edit()->set_theme_type_variation(SNAME("FileDataLockableLineEdit")); // Gray, as the other fields.
			}
		}
	}
	if (p_mapping && !variables.is_empty()) {
		if (!header_added) {
			_add_header(p_title);
		}
		_add_selection_row(p_shown);
	}
}

void DataSerializeSettingsPopup::_update_selection_text() {
	const Ref<PropertySelection> selection = selection_owner.is_valid() ? Ref<PropertySelection>(selection_owner->get("selection")) : Ref<PropertySelection>();
	const int total = variables.size();
	const int count = (selection.is_valid() && !selection->is_empty()) ? selection->get_properties().size() : total;
	selection_button->set_text(count >= total ? vformat(TTR("All %d variables"), total) : vformat(TTR("%d of %d variables"), count, total));
}

void DataSerializeSettingsPopup::_add_selection_row(const Ref<Resource> &p_mapping) {
	selection_owner = p_mapping;
	const Ref<PropertySelection> selection = p_mapping->get("selection");
	const PackedStringArray chosen = selection.is_valid() ? selection->get_properties() : PackedStringArray();
	HBoxContainer *row = memnew(HBoxContainer);
	row->add_child(DataTransferStyle::make_label(TTR("Selection"), use_defaults ? DataTransferStyle::label_dim() : DataTransferStyle::label_head(), 150));
	selection_button = memnew(MenuButton);
	selection_button->set_flat(false);
	selection_button->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	selection_button->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
	selection_button->set_tooltip_text(TTR("Which variables are written. Untick a variable to leave it out."));
	PopupMenu *menu = selection_button->get_popup();
	menu->set_hide_on_checkable_item_selection(false);
	for (int i = 0; i < variables.size(); i++) {
		menu->add_check_item(variables[i], i);
		menu->set_item_checked(i, chosen.is_empty() || chosen.has(variables[i]));
	}
	menu->connect("id_pressed", callable_mp(this, &DataSerializeSettingsPopup::_selection_pressed));
	selection_button->set_disabled(use_defaults);
	row->add_child(selection_button);
	fields_box->add_child(row);
	_update_selection_text();
}

void DataSerializeSettingsPopup::_selection_pressed(int p_index) {
	if (use_defaults || selection_owner.is_null() || !selection_button) {
		return;
	}
	PopupMenu *menu = selection_button->get_popup();
	menu->set_item_checked(p_index, !menu->is_item_checked(p_index));
	PackedStringArray chosen;
	for (int i = 0; i < variables.size(); i++) {
		if (menu->is_item_checked(i)) {
			chosen.push_back(variables[i]);
		}
	}
	Ref<PropertySelection> selection = selection_owner->get("selection");
	if (selection.is_null()) {
		selection.instantiate();
		selection_owner->set("selection", selection);
	}
	// All ticked means no selection (every stored variable), as in code.
	selection->set_properties(chosen.size() == variables.size() ? PackedStringArray() : chosen);
	_update_selection_text();
}

void DataSerializeSettingsPopup::_rebuild() {
	for (int i = fields_box->get_child_count() - 1; i >= 0; i--) {
		Node *child = fields_box->get_child(i);
		fields_box->remove_child(child);
		child->queue_free();
	}
	fields.clear();
	selection_button = nullptr;
	selection_owner.unref();
	// Grayed out: the Project Settings; editable: the values of this export.
	const Ref<Resource> shown = use_defaults ? defaults : custom;
	_add_group(format.name, shown.ptr(), shown, false);
	if (shown.is_valid()) {
		const Ref<Resource> mapping = shown->get("mapping");
		_add_group(TTR("Mapping"), mapping.ptr(), mapping, true);
	}
	note_label->set_text(use_defaults ? TTR("The fields show the current Project Settings (Data Files). Untick the box to edit them.") : TTR("The values are remembered for this file and this format. The Project Settings stay as they are."));
	load_button->set_disabled(use_defaults);
	save_button->set_disabled(false);
	_update_refused();
}

void DataSerializeSettingsPopup::_flag_pressed(int p_item, int p_index) {
	ERR_FAIL_INDEX(p_index, fields.size());
	MenuButton *button = Object::cast_to<MenuButton>(fields[p_index].control);
	if (use_defaults || !button) {
		return;
	}
	PopupMenu *menu = button->get_popup();
	menu->set_item_checked(p_item, !menu->is_item_checked(p_item));
	_update_flags_text(button);
	_field_changed(Variant(), p_index);
}

void DataSerializeSettingsPopup::_field_changed(const Variant &, int p_index) {
	// The signal argument is ignored: the value is read from the control itself.
	ERR_FAIL_INDEX(p_index, fields.size());
	if (use_defaults) {
		return;
	}
	Field &field = fields.write[p_index];
	Variant value;
	if (CheckBox *check = Object::cast_to<CheckBox>(field.control)) {
		value = check->is_pressed();
		check->set_text(check->is_pressed() ? TTR("On") : TTR("Off"));
	} else if (OptionButton *option = Object::cast_to<OptionButton>(field.control)) {
		const Variant text = option->get_item_metadata(option->get_selected());
		value = text.get_type() == Variant::STRING ? text : Variant(option->get_selected_id());
	} else if (const MenuButton *button = Object::cast_to<MenuButton>(field.control)) {
		value = _get_ticked_flags(button);
	} else if (LineEdit *edit = Object::cast_to<LineEdit>(field.control)) {
		value = edit->get_text().c_unescape();
	} else if (const SpinBox *spin = Object::cast_to<SpinBox>(field.control)) {
		value = int64_t(spin->get_value());
	}
	field.owner->set(field.property, value);
	field.refused = field.owner->get(field.property) != value; // The setter keeps the old value then.
	_update_refused();
}

void DataSerializeSettingsPopup::_update_refused(const String &p_message) {
	String refused;
	for (const Field &field : fields) {
		if (field.refused) {
			refused = vformat(TTR("%s does not take this value."), String(field.property).capitalize());
			break;
		}
	}
	error_label->set_text(p_message.is_empty() || refused.is_empty() ? p_message + refused : p_message + "\n" + refused);
	error_label->set_visible(!error_label->get_text().is_empty());
	get_ok_button()->set_disabled(!refused.is_empty());
}

void DataSerializeSettingsPopup::_defaults_toggled(bool p_on) {
	use_defaults = p_on;
	_rebuild();
}

static bool _is_dialog_field(const String &p_name) {
	return p_name == "name" || p_name == "record_name" || p_name == "key" || p_name == "layout";
}

String DataSerializeSettingsPopup::get_default_save_path(const String &p_data_path) {
	return p_data_path.is_empty() ? String() : p_data_path.get_basename() + "_options.tres";
}

Ref<Resource> DataSerializeSettingsPopup::make_saved(const Ref<Resource> &p_shown, const Ref<Resource> &p_resolved) {
	ERR_FAIL_COND_V(p_shown.is_null(), Ref<Resource>());
	Ref<Resource> saved = p_shown->duplicate(true);
	if (p_resolved.is_valid() && p_resolved->get_class() == saved->get_class()) {
		List<PropertyInfo> properties;
		saved->get_property_list(&properties);
		for (const PropertyInfo &info : properties) {
			if (_is_dialog_field(info.name)) {
				const Variant field = p_resolved->get(info.name);
				saved->set(info.name, field.get_type() == Variant::OBJECT ? Variant(Ref<Resource>(field).is_valid() ? Ref<Resource>(field)->duplicate(true) : Ref<Resource>()) : field);
			}
		}
	}
	return saved;
}

// The values of `p_from` as a deep copy, without the fields of the dialog.
static void _copy_values(const Ref<Resource> &p_from, const Ref<Resource> &p_to) {
	const Ref<Resource> copy = p_from->duplicate(true);
	List<PropertyInfo> properties;
	copy->get_property_list(&properties);
	for (const PropertyInfo &info : properties) {
		if ((info.usage & PROPERTY_USAGE_STORAGE) && info.name != "resource_path" && !_is_dialog_field(info.name)) {
			p_to->set(info.name, copy->get(info.name));
		}
	}
}

Error DataSerializeSettingsPopup::load_into(const Ref<Resource> &p_custom, const String &p_path, String &r_message) {
	ERR_FAIL_COND_V(p_custom.is_null(), ERR_INVALID_PARAMETER);
	const Ref<Resource> loaded = ResourceLoader::load(p_path);
	if (loaded.is_null() || loaded->get_class() != p_custom->get_class()) {
		r_message = vformat(TTR("\"%s\" is not a %s resource."), p_path.get_file(), p_custom->get_class());
		return ERR_INVALID_DATA;
	}
	_copy_values(loaded, p_custom);
	r_message = String();
	return OK;
}

void DataSerializeSettingsPopup::_save_as_selected(const String &p_path) {
	const Ref<Resource> shown = use_defaults ? defaults : custom;
	ERR_FAIL_COND(shown.is_null());
	const Error err = ResourceSaver::save(make_saved(shown, resolved), p_path);
	_update_refused(err == OK ? String() : vformat(TTR("Cannot save \"%s\"."), p_path.get_file()));
}

void DataSerializeSettingsPopup::_load_selected(const String &p_path) {
	String message;
	const Error err = load_into(custom, p_path, message);
	_update_refused(message);
	if (err != OK) {
		return;
	}
	use_defaults = false;
	defaults_check->set_pressed_no_signal(false);
	_rebuild();
}

void DataSerializeSettingsPopup::_custom_action(const String &p_action) {
	if (p_action == "save_as") {
		const String path = get_default_save_path(data_path);
		save_dialog->set_current_dir(path.is_empty() ? String("res://") : path.get_base_dir());
		save_dialog->set_current_file(path.is_empty() ? format.ending + "_options.tres" : path.get_file());
		save_dialog->popup_file_dialog();
	} else if (p_action == "load") {
		load_dialog->popup_file_dialog();
	}
}

void DataSerializeSettingsPopup::_confirmed() {
	if (target.is_valid()) {
		_copy_values(custom, target);
	}
	emit_signal(SNAME("settings_confirmed"), use_defaults);
}

void DataSerializeSettingsPopup::popup_for(const DataSerializeBackend::Format &p_format, const Ref<Resource> &p_custom, bool p_use_defaults, const String &p_scope_text, const Vector<String> &p_variables, const String &p_data_path, const Ref<Resource> &p_resolved) {
	format = p_format;
	data_path = p_data_path;
	resolved = p_resolved;
	variables = p_variables;
	target = p_custom;
	custom = p_custom.is_valid() ? p_custom->duplicate(true) : Ref<Resource>();
	defaults = DataSerializeBackend::create_options(p_format);
	use_defaults = p_use_defaults;
	scope_text = p_scope_text;
	set_title(vformat(TTR(U"Settings · %s · %s"), p_format.name, p_scope_text));
	defaults_check->set_pressed_no_signal(use_defaults);
	_rebuild();
	DataTransferStyle::popup_in_editor(this, Size2(560, 0) * EDSCALE);
}

void DataSerializeSettingsPopup::_bind_methods() {
	ADD_SIGNAL(MethodInfo("settings_confirmed", PropertyInfo(Variant::BOOL, "use_project_defaults")));
}

DataSerializeSettingsPopup::DataSerializeSettingsPopup() {
	set_ok_button_text(TTR("OK"));
	DataTransferStyle::apply_dialog(this);
	connect(SceneStringName(confirmed), callable_mp(this, &DataSerializeSettingsPopup::_confirmed));

	VBoxContainer *root = memnew(VBoxContainer);
	root->set_theme_type_variation(SNAME("FileDataDialogBody"));
	add_child(root);

	defaults_check = memnew(CheckBox);
	defaults_check->set_text(TTR("Use Project Defaults"));
	defaults_check->set_tooltip_text(TTR("Ticked: the fields are grayed out and show the current Project Settings data_files/mapping/* and data_files/<format>/*. Unticked: the fields are editable; the values are remembered per file and per format."));
	defaults_check->set_theme_type_variation(SNAME("FileDataCheckBox"));
	defaults_check->connect(SceneStringName(toggled), callable_mp(this, &DataSerializeSettingsPopup::_defaults_toggled));
	root->add_child(defaults_check);

	fields_box = memnew(VBoxContainer);
	fields_box->set_theme_type_variation(SNAME("FileDataDialogBody"));
	fields_box->set_custom_minimum_size(Size2(0, 150) * EDSCALE);
	root->add_child(fields_box);

	note_label = DataTransferStyle::make_wrap_label(String(), DataTransferStyle::label_dim());
	root->add_child(note_label);
	error_label = DataTransferStyle::make_label(String(), DataTransferStyle::label_warning());
	error_label->hide(); // Shown with a message only: an empty line would leave a gap above the footer.
	root->add_child(error_label);

	// Left of Cancel: Load... and Save As... (the mock-up draws them as one pair).
	load_button = add_button(TTR("Load..."), false, "load");
	save_button = add_button(TTR("Save As..."), false, "save_as");
	DataTransferStyle::apply_button(load_button);
	DataTransferStyle::apply_button(save_button);
	connect("custom_action", callable_mp(this, &DataSerializeSettingsPopup::_custom_action));
	DataTransferStyle::arrange_footer(this);
	load_button->get_parent()->move_child(load_button, 0);

	save_dialog = memnew(EditorFileDialog);
	save_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	save_dialog->add_filter("*.tres", TTR("Options resource"));
	save_dialog->connect("file_selected", callable_mp(this, &DataSerializeSettingsPopup::_save_as_selected));
	add_child(save_dialog);
	load_dialog = memnew(EditorFileDialog);
	load_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	load_dialog->add_filter("*.tres,*.res", TTR("Options resource"));
	load_dialog->connect("file_selected", callable_mp(this, &DataSerializeSettingsPopup::_load_selected));
	add_child(load_dialog);
}
