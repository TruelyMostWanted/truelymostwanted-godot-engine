/**************************************************************************/
/*  run_instances_dialog.cpp                                              */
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

#include "run_instances_dialog.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/application_parameter_server.h"
#include "core/os/os.h"
#include "editor/debugger/editor_debugger_node.h"
#include "editor/editor_string_names.h"
#include "editor/run/editor_run.h"
#include "editor/run/editor_run_bar.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "scene/resources/style_box_flat.h"
#include "servers/display/display_server.h"

void RunInstancesDialog::_fetch_main_args() {
	if (!main_args_edit->has_focus()) { // Only set the text if the user is not currently editing it.
		main_args_edit->set_text(GLOBAL_GET("editor/run/main_run_args"));
		_update_parameters();
	}
}

void RunInstancesDialog::_start_main_timer() {
	main_apply_timer->start();
}

void RunInstancesDialog::_start_instance_timer() {
	instance_apply_timer->start();
}

void RunInstancesDialog::_refresh_argument_count() {
	instance_tree->clear();
	instance_tree->create_item(); // Root.

	while (instance_count->get_value() > stored_data.size()) {
		stored_data.append(Dictionary());
	}

	instances_data.resize(instance_count->get_value());
	InstanceData *instances_write = instances_data.ptrw();

	for (int i = 0; i < instances_data.size(); i++) {
		InstanceData instance;
		const Dictionary &instance_data = stored_data[i];

		_create_instance(instance, instance_data, i + 1);
		instances_write[i] = instance;
	}

	chosen_instance = MIN(chosen_instance, (int)instances_data.size() - 1);
	_mark_chosen_instance();
	_update_parameters();
}

void RunInstancesDialog::_create_instance(InstanceData &p_instance, const Dictionary &p_data, int p_idx) {
	TreeItem *instance_item = instance_tree->create_item();
	p_instance.item = instance_item;

	instance_item->set_cell_mode(COLUMN_OVERRIDE_ARGS, TreeItem::CELL_MODE_CHECK);
	instance_item->set_editable(COLUMN_OVERRIDE_ARGS, true);
	instance_item->set_text(COLUMN_OVERRIDE_ARGS, TTR("Enabled"));
	instance_item->set_checked(COLUMN_OVERRIDE_ARGS, p_data.get("override_args", false));

	instance_item->set_editable(COLUMN_LAUNCH_ARGUMENTS, true);
	instance_item->set_text(COLUMN_LAUNCH_ARGUMENTS, p_data.get("arguments", String()));

	instance_item->set_cell_mode(COLUMN_OVERRIDE_FEATURES, TreeItem::CELL_MODE_CHECK);
	instance_item->set_editable(COLUMN_OVERRIDE_FEATURES, true);
	instance_item->set_text(COLUMN_OVERRIDE_FEATURES, TTR("Enabled"));
	instance_item->set_checked(COLUMN_OVERRIDE_FEATURES, p_data.get("override_features", false));

	instance_item->set_editable(COLUMN_FEATURE_TAGS, true);
	instance_item->set_text(COLUMN_FEATURE_TAGS, p_data.get("features", String()));
}

void RunInstancesDialog::_save_main_args() {
	ProjectSettings::get_singleton()->set_setting("editor/run/main_run_args", main_args_edit->get_text());
	ProjectSettings::get_singleton()->save();
	EditorSettings::get_singleton()->set_project_metadata("debug_options", "run_main_feature_tags", main_features_edit->get_text());
	EditorSettings::get_singleton()->set_project_metadata("debug_options", "multiple_instances_enabled", enable_multiple_instances_checkbox->is_pressed());
}

void RunInstancesDialog::_save_arguments() {
	for (int i = 0; i < instances_data.size(); i++) {
		const InstanceData &instance = instances_data[i];
		Dictionary dict;
		dict["override_args"] = instance.overrides_run_args();
		dict["arguments"] = instance.get_launch_arguments();
		dict["override_features"] = instance.overrides_features();
		dict["features"] = instance.get_feature_tags();
		stored_data[i] = dict;
	}
	EditorSettings::get_singleton()->set_project_metadata("debug_options", "run_instances_config", stored_data);
	EditorSettings::get_singleton()->set_project_metadata("debug_options", "run_instance_count", instance_count->get_value());
}

Vector<String> RunInstancesDialog::_split_cmdline_args(const String &p_arg_string, int *r_missing_quote) {
	Vector<String> split_args;
	int arg_start = 0;
	int quote_start = 0;
	bool is_quoted = false;
	char32_t quote_char = '-';
	char32_t arg_char;
	int arg_length;
	for (int i = 0; i < p_arg_string.length(); i++) {
		arg_char = p_arg_string[i];
		if (arg_char == '\"' || arg_char == '\'') {
			if (i == 0 || p_arg_string[i - 1] != '\\') {
				if (is_quoted) {
					if (arg_char == quote_char) {
						is_quoted = false;
						quote_char = '-';
					}
				} else {
					is_quoted = true;
					quote_start = i;
					quote_char = arg_char;
				}
			}
		} else if (!is_quoted && arg_char == ' ') {
			arg_length = i - arg_start;
			if (arg_length > 0) {
				split_args.push_back(p_arg_string.substr(arg_start, arg_length));
			}
			arg_start = i + 1;
		}
	}
	arg_length = p_arg_string.length() - arg_start;
	if (arg_length > 0) {
		split_args.push_back(p_arg_string.substr(arg_start, arg_length));
	}
	if (r_missing_quote && is_quoted) {
		*r_missing_quote = quote_start;
	}
	return split_args;
}

String RunInstancesDialog::remove_quotes(const String &p_word) {
	// Knows the same quotes as `_split_cmdline_args()`. They only hold a word together, the game must not get them.
	String result;
	char32_t quote_char = 0;
	for (int i = 0; i < p_word.length(); i++) {
		const char32_t character = p_word[i];
		if (character == '\"' || character == '\'') {
			if (i > 0 && p_word[i - 1] == '\\') {
				result = result.substr(0, result.length() - 1); // `\"` stands for the quote itself.
			} else if (quote_char == 0) {
				quote_char = character;
				continue;
			} else if (quote_char == character) {
				quote_char = 0;
				continue;
			}
		}
		result += character;
	}
	return result;
}

void RunInstancesDialog::_instance_menu_id_pressed(int p_option) {
	switch (p_option) {
		case CLEAR_ITEM: {
			int item_to_clear = popup_menu->get_item_metadata(0);
			if (item_to_clear >= 0 && item_to_clear < stored_data.size()) {
				stored_data[item_to_clear] = Dictionary();
			}
		} break;
		case CLEAR_ALL: {
			stored_data.clear();
			stored_data.resize(instance_count->get_value());
		} break;
	}

	_start_instance_timer();
	_refresh_argument_count();
}

void RunInstancesDialog::_instance_tree_rmb(const Vector2 &p_pos, MouseButton p_button) {
	if (p_button != MouseButton::RIGHT) {
		return;
	}

	popup_menu->clear();
	popup_menu->add_item(TTR("Clear"), CLEAR_ITEM);

	TreeItem *item = instance_tree->get_item_at_position(p_pos);
	if (item) {
		popup_menu->set_item_metadata(0, item->get_index());
	} else {
		popup_menu->set_item_disabled(0, true);
	}

	popup_menu->add_item(TTR("Clear All"), CLEAR_ALL);
	popup_menu->set_position(instance_tree->get_screen_position() + p_pos);
	popup_menu->reset_size();
	popup_menu->popup();
}

void RunInstancesDialog::popup_dialog() {
	popup_centered_clamped(Size2(1200, 700) * EDSCALE, 0.8);
}

int RunInstancesDialog::get_instance_count() const {
	if (enable_multiple_instances_checkbox->is_pressed()) {
		return instance_count->get_value();
	} else {
		return 1;
	}
}

String RunInstancesDialog::_get_typed_arguments(int p_idx, const String *p_row_text) const {
	bool override_args = instances_data[p_idx].overrides_run_args();
	bool use_multiple_instances = enable_multiple_instances_checkbox->is_pressed();

	if (use_multiple_instances) {
		const String row_text = p_row_text ? *p_row_text : instances_data[p_idx].get_launch_arguments();
		if (override_args) {
			return row_text;
		} else {
			return main_args_edit->get_text() + " " + row_text;
		}
	} else {
		return main_args_edit->get_text();
	}
}

void RunInstancesDialog::get_argument_list_for_instance(int p_idx, List<String> &r_list, Vector<String> *r_program) const {
	add_typed_arguments(_get_typed_arguments(p_idx), r_list, r_program);
}

void RunInstancesDialog::add_typed_arguments(const String &p_typed, List<String> &r_list, Vector<String> *r_program, int *r_missing_quote) {
	// Allow the user to specify a command to run, similar to Steam's launch options.
	// In this case, Godot will no longer be run directly; it's up to the underlying command
	// to run it. For instance, this can be used on Linux to force a running project
	// to use Optimus using `prime-run` or similar.
	// Example: `prime-run %command% --time-scale 0.5`
	const int placeholder_pos = p_typed.find("%command%");
	int args_start = 0;
	int missing_quote = -1;

	if (placeholder_pos != -1) {
		// If nothing is placed before `%command%`, behave as if no placeholder was specified.
		Vector<String> program = _split_cmdline_args(p_typed.substr(0, placeholder_pos), &missing_quote);
		for (String &word : program) {
			word = remove_quotes(word);
		}
		if (r_program) {
			*r_program = program;
		}
		args_start = placeholder_pos + String("%command%").size();
	}

	// Append Godot-specific custom arguments. Only the engine turns `%20` back into a space, not the program in front.
	int args_missing_quote = -1;
	for (const String &word : _split_cmdline_args(p_typed.substr(args_start), &args_missing_quote)) {
		r_list.push_back(remove_quotes(word).replace(" ", "%20"));
	}

	if (missing_quote < 0 && args_missing_quote >= 0) {
		missing_quote = args_start + args_missing_quote;
	}
	if (r_missing_quote && missing_quote >= 0) {
		*r_missing_quote = missing_quote;
	}
}

void RunInstancesDialog::apply_custom_features(int p_instance_idx) {
	const InstanceData &instance = instances_data[p_instance_idx];

	String raw_text;
	if (enable_multiple_instances_checkbox->is_pressed()) {
		if (instance.overrides_features()) {
			raw_text = instance.get_feature_tags();
		} else {
			raw_text = main_features_edit->get_text() + "," + instance.get_feature_tags();
		}
	} else {
		raw_text = main_features_edit->get_text();
	}

	const Vector<String> raw_list = raw_text.split(",");
	Vector<String> stripped_features;

	for (int i = 0; i < raw_list.size(); i++) {
		String f = raw_list[i].strip_edges();
		if (!f.is_empty()) {
			stripped_features.push_back(f);
		}
	}
	OS::get_singleton()->set_environment("GODOT_EDITOR_CUSTOM_FEATURES", String(",").join(stripped_features));
}

RunInstancesDialog::MissingQuote RunInstancesDialog::_create_missing_quote(Control *p_parent) {
	MissingQuote missing_quote;
	missing_quote.hb = memnew(HBoxContainer);
	missing_quote.hb->hide();
	p_parent->add_child(missing_quote.hb);

	missing_quote.icon = memnew(TextureRect);
	missing_quote.icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	missing_quote.hb->add_child(missing_quote.icon);

	missing_quote.label = memnew(Label);
	missing_quote.label->set_text(TTRC("Missing closing quote."));
	missing_quote.hb->add_child(missing_quote.label);
	return missing_quote;
}

void RunInstancesDialog::_update_theme() {
	const Color warning_color = get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
	for (const MissingQuote &missing_quote : { main_missing_quote, row_missing_quote }) {
		missing_quote.icon->set_texture(get_editor_theme_icon(SNAME("StatusWarning")));
		missing_quote.label->add_theme_color_override(SceneStringName(font_color), warning_color);
	}
	copy_button->set_button_icon(get_editor_theme_icon(SNAME("ActionCopy")));

	// Read only, but as easy to read as the fields above.
	command_line_edit->add_theme_font_override(SceneStringName(font), get_theme_font(SNAME("source"), EditorStringName(EditorFonts)));
	command_line_edit->add_theme_font_size_override(SceneStringName(font_size), get_theme_font_size(SNAME("source_size"), EditorStringName(EditorFonts)));
	command_line_edit->add_theme_color_override("font_uneditable_color", get_theme_color(SceneStringName(font_color), SNAME("LineEdit")));
	command_line_edit->add_theme_style_override("read_only", get_theme_stylebox(SNAME("normal"), SNAME("LineEdit")));
}

void RunInstancesDialog::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_update_theme();
			_mark_chosen_instance();
			_update_parameters();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED:
		case NOTIFICATION_VISIBILITY_CHANGED: {
			_update_parameters();
		} break;
	}
}

void RunInstancesDialog::_choose_instance() {
	TreeItem *item = instance_tree->get_selected();
	if (item) {
		chosen_instance = item->get_index();
		_mark_chosen_instance();
		_update_parameters();
	}
}

void RunInstancesDialog::_mark_chosen_instance() {
	if (!is_inside_tree()) {
		return; // No theme yet, it is called again with one.
	}

	// The table selects single cells, so that the arrow keys reach each of them. The color shows the whole row.
	const Ref<StyleBoxFlat> selected_style = get_theme_stylebox(SNAME("selected"), SNAME("Tree"));
	const bool use_multiple_instances = enable_multiple_instances_checkbox->is_pressed();
	for (int i = 0; i < instances_data.size(); i++) {
		for (int j = 0; j < instance_tree->get_columns(); j++) {
			if (use_multiple_instances && i == chosen_instance && selected_style.is_valid()) {
				instances_data[i].item->set_custom_bg_color(j, selected_style->get_bg_color());
			} else {
				instances_data[i].item->clear_custom_bg_color(j);
			}
		}
	}
}

void RunInstancesDialog::_row_text_changed(const String &p_text) {
	if (instance_tree->get_selected_column() == COLUMN_LAUNCH_ARGUMENTS) {
		_show_parameters(&p_text);
	}
}

void RunInstancesDialog::_update_parameters() {
	_show_parameters(nullptr);
}

void RunInstancesDialog::_show_parameters(const String *p_row_text) {
	if (!is_visible()) {
		return; // Filled when it opens.
	}

	const bool use_multiple_instances = enable_multiple_instances_checkbox->is_pressed();
	const int index = use_multiple_instances ? chosen_instance : 0;

	// The same words as for "Run Project".
	const String debug_uri = EditorDebuggerNode::get_singleton()->get_server_uri();
	const String movie_file = EditorRunBar::get_singleton()->is_movie_maker_enabled() ? String(GLOBAL_GET("editor/movie_writer/movie_file")) : String();
	List<String> words = EditorRun::get_editor_arguments(debug_uri.is_empty() ? String("...") : debug_uri, GLOBAL_GET("application/run/main_scene"), movie_file);

	LocalVector<Ref<ApplicationParameter>> parameters;
	ApplicationParameterServer::parse(words, parameters);
	const uint32_t editor_count = parameters.size();

	Vector<String> program;
	int missing_quote = -1;
	add_typed_arguments(_get_typed_arguments(index, p_row_text), words, &program, &missing_quote);
	ApplicationParameterServer::parse(words, parameters);

	// The text of the row follows the one of the field, unless it replaces it.
	const bool is_main_used = !use_multiple_instances || !instances_data[index].overrides_run_args();
	const bool is_missing_in_main = is_main_used && missing_quote < main_args_edit->get_text().length();
	main_missing_quote.hb->set_visible(missing_quote >= 0 && is_missing_in_main);
	row_missing_quote.hb->set_visible(missing_quote >= 0 && !is_missing_in_main);
	parameters_title->set_text(use_multiple_instances ? vformat(TTR("Parameters of Instance %d"), index + 1) : TTR("Parameters"));

	parameter_tree->clear();
	TreeItem *root = parameter_tree->create_item();
	const Color dimmed_color = get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor));

	if (parameters.size() == editor_count) {
		TreeItem *empty_item = parameter_tree->create_item(root);
		empty_item->set_text(PARAMETER_COLUMN_NAME, TTRC("No parameters. The game only gets those of the editor."));
		empty_item->set_text_alignment(PARAMETER_COLUMN_NAME, HORIZONTAL_ALIGNMENT_CENTER);
		empty_item->set_expand_right(PARAMETER_COLUMN_NAME, true);
		empty_item->set_custom_color(PARAMETER_COLUMN_NAME, dimmed_color);
		empty_item->set_custom_minimum_height(60 * EDSCALE);
		for (int i = 0; i < PARAMETER_COLUMN_MAX; i++) {
			empty_item->set_selectable(i, false);
		}
	}

	TreeItem *editor_group = nullptr;
	for (uint32_t i = 0; i < parameters.size(); i++) {
		// Those of the editor come first in the line, but last in the table.
		const uint32_t source_index = (i + editor_count) % parameters.size();
		const Ref<ApplicationParameter> &parameter = parameters[source_index];
		const bool is_from_editor = source_index < editor_count;

		if (is_from_editor && !editor_group) {
			editor_group = parameter_tree->create_item(root);
			editor_group->set_auto_translate_mode(PARAMETER_COLUMN_NAME, Node::AUTO_TRANSLATE_MODE_DISABLED);
			editor_group->set_text(PARAMETER_COLUMN_NAME, vformat(TTR("Added by the Editor (%d)"), editor_count));
			editor_group->set_expand_right(PARAMETER_COLUMN_NAME, true);
			editor_group->set_custom_color(PARAMETER_COLUMN_NAME, dimmed_color);
		}

		TreeItem *item = parameter_tree->create_item(is_from_editor ? editor_group : root);
		item->set_auto_translate_mode(PARAMETER_COLUMN_NAME, Node::AUTO_TRANSLATE_MODE_DISABLED);
		item->set_text(PARAMETER_COLUMN_NAME, parameter->get_name());
		if (is_from_editor && debug_uri.is_empty() && parameter->get_name() == "remote-debug") {
			item->set_text(PARAMETER_COLUMN_VALUE, TTRC("(set when the game starts)"));
		} else {
			item->set_auto_translate_mode(PARAMETER_COLUMN_VALUE, Node::AUTO_TRANSLATE_MODE_DISABLED);
			item->set_text(PARAMETER_COLUMN_VALUE, parameter->get_value());
		}

		switch (parameter->get_kind()) {
			case ApplicationParameter::KIND_ENGINE: {
				item->set_text(PARAMETER_COLUMN_USED_BY, TTRC("Engine"));
			} break;
			case ApplicationParameter::KIND_EDITOR: {
				item->set_text(PARAMETER_COLUMN_USED_BY, TTRC("Editor"));
			} break;
			default: {
				item->set_text(PARAMETER_COLUMN_USED_BY, TTRC("Game"));
			} break;
		}

		// What Ctrl+C copies: the parameter as it stands in the line, with its real value.
		LocalVector<Ref<ApplicationParameter>> single;
		single.push_back(parameter);
		item->set_metadata(PARAMETER_COLUMN_NAME, ApplicationParameterServer::join_command_line(ApplicationParameterServer::format_arguments(single, ApplicationParameter::KIND_ALL)).trim_prefix("-- "));

		if (is_from_editor) {
			for (int j = 0; j < PARAMETER_COLUMN_MAX; j++) {
				item->set_custom_color(j, dimmed_color);
			}
		}
	}
	if (editor_group) {
		editor_group->set_collapsed(editor_parameters_folded);
	}

	// Nothing is hidden here: the copied line starts the same game.
	PackedStringArray line_words = program;
	line_words.push_back(OS::get_singleton()->get_executable_path());
	line_words.append_array(ApplicationParameterServer::format_arguments(parameters, ApplicationParameter::KIND_ALL));
	command_line_edit->set_text(ApplicationParameterServer::join_command_line(line_words));
}

void RunInstancesDialog::_parameter_group_folded(TreeItem *p_item) {
	editor_parameters_folded = p_item->is_collapsed();
}

void RunInstancesDialog::_parameter_tree_activated() {
	TreeItem *item = parameter_tree->get_selected();
	if (item && item->get_first_child()) {
		item->set_collapsed(!item->is_collapsed());
	}
}

void RunInstancesDialog::_parameter_tree_input(const Ref<InputEvent> &p_event) {
	if (!p_event->is_action_pressed("ui_copy", false, true)) {
		return;
	}
	TreeItem *item = parameter_tree->get_selected();
	if (item && !item->get_first_child()) {
		DisplayServer::get_singleton()->clipboard_set(item->get_metadata(PARAMETER_COLUMN_NAME));
		parameter_tree->accept_event();
	}
}

void RunInstancesDialog::_copy_command_line() {
	DisplayServer::get_singleton()->clipboard_set(command_line_edit->get_text());
}

RunInstancesDialog::RunInstancesDialog() {
	singleton = this;
	set_title(TTR("Run Instances"));

	main_apply_timer = memnew(Timer);
	main_apply_timer->set_wait_time(0.5);
	main_apply_timer->set_one_shot(true);
	add_child(main_apply_timer);
	main_apply_timer->connect("timeout", callable_mp(this, &RunInstancesDialog::_save_main_args));

	instance_apply_timer = memnew(Timer);
	instance_apply_timer->set_wait_time(0.5);
	instance_apply_timer->set_one_shot(true);
	add_child(instance_apply_timer);
	instance_apply_timer->connect("timeout", callable_mp(this, &RunInstancesDialog::_save_arguments));

	VBoxContainer *main_vb = memnew(VBoxContainer);
	add_child(main_vb);

	GridContainer *main_gc = memnew(GridContainer);
	main_gc->set_columns(2);
	main_vb->add_child(main_gc);

	{
		Label *l = memnew(Label);
		l->set_text(TTR("Main Run Args:"));
		main_gc->add_child(l);
	}

	{
		Label *l = memnew(Label);
		l->set_text(TTR("Main Feature Tags:"));
		main_gc->add_child(l);
	}

	stored_data = TypedArray<Dictionary>(EditorSettings::get_singleton()->get_project_metadata("debug_options", "run_instances_config", TypedArray<Dictionary>()));

	main_args_edit = memnew(LineEdit);
	main_args_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	main_args_edit->set_placeholder(TTR("Space-separated arguments, example: host player1 blue"));
	main_args_edit->set_accessibility_name(TTRC("Main Run Args:"));
	main_gc->add_child(main_args_edit);
	_fetch_main_args();
	ProjectSettings::get_singleton()->connect("settings_changed", callable_mp(this, &RunInstancesDialog::_fetch_main_args));
	main_args_edit->connect(SceneStringName(text_changed), callable_mp(this, &RunInstancesDialog::_start_main_timer).unbind(1));

	main_features_edit = memnew(LineEdit);
	main_features_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	main_features_edit->set_placeholder(TTR("Comma-separated tags, example: demo, steam, event"));
	main_features_edit->set_text(EditorSettings::get_singleton()->get_project_metadata("debug_options", "run_main_feature_tags", ""));
	main_features_edit->set_accessibility_name(TTRC("Main Feature Tags:"));
	main_gc->add_child(main_features_edit);
	main_features_edit->connect(SceneStringName(text_changed), callable_mp(this, &RunInstancesDialog::_start_main_timer).unbind(1));

	main_missing_quote = _create_missing_quote(main_gc);

	main_vb->add_child(memnew(HSeparator));

	HBoxContainer *instance_hb = memnew(HBoxContainer);
	instance_hb->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	main_vb->add_child(instance_hb);

	enable_multiple_instances_checkbox = memnew(CheckBox);
	enable_multiple_instances_checkbox->set_text(TTRC("Enable Multiple Instances"));
	enable_multiple_instances_checkbox->set_pressed(EditorSettings::get_singleton()->get_project_metadata("debug_options", "multiple_instances_enabled", false));
	instance_hb->add_child(enable_multiple_instances_checkbox);
	enable_multiple_instances_checkbox->connect(SceneStringName(pressed), callable_mp(this, &RunInstancesDialog::_start_main_timer));
#ifdef ANDROID_ENABLED
	// On Android, multiple instances are only supported on XR devices.
	bool is_xr_editor = OS::get_singleton()->has_feature("xr_editor");
	enable_multiple_instances_checkbox->set_visible(is_xr_editor);
	enable_multiple_instances_checkbox->set_disabled(!is_xr_editor);
#endif

	instance_count = memnew(SpinBox);
	instance_count->set_min(1);
#ifdef ANDROID_ENABLED
	// Multi-instance support is limited on Android.
	instance_count->set_max(2);
	instance_count->set_visible(is_xr_editor);
#else
	instance_count->set_max(20);
#endif
	instance_count->set_value(EditorSettings::get_singleton()->get_project_metadata("debug_options", "run_instance_count", stored_data.size()));
	instance_count->set_accessibility_name(TTRC("Number of Instances"));

	instance_hb->add_child(instance_count);
	instance_count->connect(SceneStringName(value_changed), callable_mp(this, &RunInstancesDialog::_start_instance_timer).unbind(1));
	instance_count->connect(SceneStringName(value_changed), callable_mp(this, &RunInstancesDialog::_refresh_argument_count).unbind(1));
	enable_multiple_instances_checkbox->connect(SceneStringName(toggled), callable_mp(instance_count, &SpinBox::set_editable));
	instance_count->set_editable(enable_multiple_instances_checkbox->is_pressed());

	MarginContainer *mc = memnew(MarginContainer);
	mc->set_theme_type_variation("NoBorderHorizontalWindow");
	mc->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	main_vb->add_child(mc);

	instance_tree = memnew(Tree);
	instance_tree->set_h_scroll_enabled(false);
	instance_tree->set_theme_type_variation("TreeTable");
	instance_tree->set_hide_folding(true);
	instance_tree->set_columns(4);
	instance_tree->set_column_titles_visible(true);
	instance_tree->set_column_title(COLUMN_OVERRIDE_ARGS, TTR("Override Main Run Args"));
	instance_tree->set_column_expand(COLUMN_OVERRIDE_ARGS, false);
	instance_tree->set_column_title(COLUMN_LAUNCH_ARGUMENTS, TTR("Launch Arguments"));
	instance_tree->set_column_title(COLUMN_OVERRIDE_FEATURES, TTR("Override Main Tags"));
	instance_tree->set_column_expand(COLUMN_OVERRIDE_FEATURES, false);
	instance_tree->set_column_title(COLUMN_FEATURE_TAGS, TTR("Feature Tags"));
	instance_tree->set_hide_root(true);
	instance_tree->set_allow_rmb_select(true);
	instance_tree->set_scroll_hint_mode(Tree::SCROLL_HINT_MODE_BOTTOM);

	popup_menu = memnew(PopupMenu);
	popup_menu->connect(SceneStringName(id_pressed), callable_mp(this, &RunInstancesDialog::_instance_menu_id_pressed));
	instance_tree->add_child(popup_menu);

	instance_tree->connect("item_mouse_selected", callable_mp(this, &RunInstancesDialog::_instance_tree_rmb));
	instance_tree->connect("empty_clicked", callable_mp(this, &RunInstancesDialog::_instance_tree_rmb));
	mc->add_child(instance_tree);

	// The Tree has no signal for the text while it is typed, so ask the field inside its popup.
	bool is_row_edit_found = false;
	const TypedArray<Node> line_edits = instance_tree->find_children("*", "LineEdit", true, false);
	for (const Variant &variant : line_edits) {
		LineEdit *line_edit = Object::cast_to<LineEdit>(variant);
		Node *popup_node = line_edit->get_parent();
		while (popup_node != instance_tree && !Object::cast_to<Popup>(popup_node)) {
			popup_node = popup_node->get_parent();
		}
		if (popup_node != instance_tree && !Object::cast_to<PopupMenu>(popup_node)) {
			line_edit->connect(SceneStringName(text_changed), callable_mp(this, &RunInstancesDialog::_row_text_changed));
			popup_node->connect("popup_hide", callable_mp(this, &RunInstancesDialog::_update_parameters)); // Also after Escape.
			is_row_edit_found = true;
		}
	}
	if (!is_row_edit_found) {
		ERR_PRINT("Run Instances: the Tree has no LineEdit in a popup any more. The parameters of a row only change after Enter, not while typing.");
	}

	row_missing_quote = _create_missing_quote(main_vb);

	parameters_title = memnew(Label);
	main_vb->add_child(parameters_title);

	MarginContainer *parameter_mc = memnew(MarginContainer);
	parameter_mc->set_theme_type_variation("NoBorderHorizontalWindow");
	parameter_mc->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	parameter_mc->set_stretch_ratio(2.0);
	main_vb->add_child(parameter_mc);

	parameter_tree = memnew(Tree);
	parameter_tree->set_custom_minimum_size(Size2(0, 100) * EDSCALE);
	parameter_tree->set_h_scroll_enabled(false);
	parameter_tree->set_theme_type_variation("TreeTable");
	parameter_tree->set_select_mode(Tree::SELECT_ROW);
	parameter_tree->set_columns(PARAMETER_COLUMN_MAX);
	parameter_tree->set_column_titles_visible(true);
	parameter_tree->set_column_title(PARAMETER_COLUMN_NAME, TTRC("Parameter"));
	parameter_tree->set_column_expand(PARAMETER_COLUMN_NAME, false);
	parameter_tree->set_column_custom_minimum_width(PARAMETER_COLUMN_NAME, 240 * EDSCALE);
	parameter_tree->set_column_title(PARAMETER_COLUMN_VALUE, TTRC("Value"));
	parameter_tree->set_column_title(PARAMETER_COLUMN_USED_BY, TTRC("Used By"));
	parameter_tree->set_column_expand(PARAMETER_COLUMN_USED_BY, false);
	parameter_tree->set_column_custom_minimum_width(PARAMETER_COLUMN_USED_BY, 130 * EDSCALE);
	parameter_tree->set_hide_root(true);
	parameter_tree->set_scroll_hint_mode(Tree::SCROLL_HINT_MODE_BOTTOM);
	parameter_tree->set_accessibility_name(TTRC("Parameters"));
	parameter_tree->connect("item_activated", callable_mp(this, &RunInstancesDialog::_parameter_tree_activated));
	parameter_tree->connect("item_collapsed", callable_mp(this, &RunInstancesDialog::_parameter_group_folded));
	parameter_tree->connect(SceneStringName(gui_input), callable_mp(this, &RunInstancesDialog::_parameter_tree_input));
	parameter_mc->add_child(parameter_tree);

	Label *command_line_label = memnew(Label);
	command_line_label->set_text(TTRC("Command Line"));
	main_vb->add_child(command_line_label);

	HBoxContainer *command_line_hb = memnew(HBoxContainer);
	main_vb->add_child(command_line_hb);

	command_line_edit = memnew(LineEdit);
	command_line_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	command_line_edit->set_editable(false);
	command_line_edit->set_select_all_on_focus(true);
	command_line_edit->set_tooltip_text(TTRC("\"Run Project\" and \"Run Current Scene\" add --scene. The Game tab adds its window."));
	command_line_edit->set_accessibility_name(TTRC("Command Line"));
	command_line_hb->add_child(command_line_edit);

	copy_button = memnew(Button);
	copy_button->set_tooltip_text(TTRC("Copy the command line."));
	copy_button->set_accessibility_name(TTRC("Copy the command line."));
	copy_button->connect(SceneStringName(pressed), callable_mp(this, &RunInstancesDialog::_copy_command_line));
	command_line_hb->add_child(copy_button);

	_refresh_argument_count();
	instance_tree->connect("item_edited", callable_mp(this, &RunInstancesDialog::_start_instance_timer));
	instance_tree->connect("item_edited", callable_mp(this, &RunInstancesDialog::_update_parameters));
	instance_tree->connect(SceneStringName(item_selected), callable_mp(this, &RunInstancesDialog::_choose_instance));
	main_args_edit->connect(SceneStringName(text_changed), callable_mp(this, &RunInstancesDialog::_update_parameters).unbind(1));
	enable_multiple_instances_checkbox->connect(SceneStringName(toggled), callable_mp(this, &RunInstancesDialog::_mark_chosen_instance).unbind(1));
	enable_multiple_instances_checkbox->connect(SceneStringName(toggled), callable_mp(this, &RunInstancesDialog::_update_parameters).unbind(1));
}

bool RunInstancesDialog::InstanceData::overrides_run_args() const {
	return item->is_checked(COLUMN_OVERRIDE_ARGS);
}

String RunInstancesDialog::InstanceData::get_launch_arguments() const {
	return item->get_text(COLUMN_LAUNCH_ARGUMENTS);
}

bool RunInstancesDialog::InstanceData::overrides_features() const {
	return item->is_checked(COLUMN_OVERRIDE_FEATURES);
}

String RunInstancesDialog::InstanceData::get_feature_tags() const {
	return item->get_text(COLUMN_FEATURE_TAGS);
}
