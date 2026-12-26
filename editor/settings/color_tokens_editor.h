/**************************************************************************/
/*  color_tokens_editor.h                                                 */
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
#include "scene/gui/box_container.h"
#include "servers/color_tokens/color_tokens.h"

class Button;
class ColorPicker;
class EditorFileDialog;
class InputEvent;
class Label;
class LineEdit;
class Popup;
class PopupMenu;
class PopupPanel;
class StyleBoxFlat;
class Tree;
class TreeItem;

// Fork (#938): the tab "Colors" of the Project Settings. It chooses the ColorTokens file of the project
// (`gui/colors/tokens`) and edits its names. Every change is one undo step, the file is saved with the project settings.
class ColorTokensEditor : public VBoxContainer {
	GDCLASS(ColorTokensEditor, VBoxContainer);

public:
	// Why a token of `p_tokens` cannot get the name `p_name`, or an empty string if it can.
	static String get_name_error(const Ref<ColorTokens> &p_tokens, const String &p_name);
	// One dictionary per look, in the order of ColorTokens::Appearance.
	static Array get_token_colors(const Ref<ColorTokens> &p_tokens);
	// Replaces all colors. The names get the order of a loaded file, so an undo brings a row back to its place.
	static void set_token_colors(const Ref<ColorTokens> &p_tokens, const Array &p_colors);

	// Why a cell without its own color has the color it has, as text for its tooltip.
	static String get_automatic_reason(const Ref<ColorTokens> &p_tokens, const StringName &p_token, ColorTokens::Appearance p_appearance);
	// False for an own name that has only colors for high contrast: get_color() would print an error.
	static bool has_automatic_color(const Ref<ColorTokens> &p_tokens, const StringName &p_token, ColorTokens::Appearance p_appearance);

private:
	enum TreeButton {
		BUTTON_REMOVE,
	};

	LineEdit *path_edit = nullptr;
	EditorFileDialog *file_dialog = nullptr;

	VBoxContainer *empty_box = nullptr; // No resource yet.
	Button *create_button = nullptr;
	Button *browse_button = nullptr;
	HBoxContainer *missing_row = nullptr;

	HBoxContainer *preview_row = nullptr;
	LocalVector<Button *> preview_buttons; // As the Game, then one for each look.

	Tree *table = nullptr;
	TreeItem *rename_error_item = nullptr; // The message below the name that is edited.
	Popup *rename_popup = nullptr;
	LineEdit *rename_edit = nullptr;
	StringName renamed_token; // Empty if no name is edited.

	PopupPanel *picker_popup = nullptr;
	ColorPicker *picker = nullptr;
	StringName picked_token; // Empty if no color is chosen.
	ColorTokens::Appearance picked_appearance = ColorTokens::APPEARANCE_LIGHT;
	Array colors_before_pick;
	PopupMenu *cell_menu = nullptr;
	Ref<StyleBoxFlat> cell_style; // Reused for every cell while drawing.

	HBoxContainer *new_name_row = nullptr;
	LineEdit *new_name_edit = nullptr;
	Button *add_button = nullptr;
	HBoxContainer *new_name_error = nullptr;

	Ref<ColorTokens> tokens; // Null without a path or without the file.
	String tokens_path;
	LocalVector<Ref<ColorTokens>> unsaved_tokens;
	StringName selected_token; // Selected again after the table was built.
	bool table_queued = false;

	static HBoxContainer *_create_error_row();
	static void _set_error(HBoxContainer *p_row, const String &p_text);
	static void _set_error_border(LineEdit *p_edit, bool p_enabled);
	void _clear_new_name_error();

	void _popup_file_dialog(bool p_create);
	void _file_selected(const String &p_path);
	void _choose_path(const String &p_path);
	void _commit_path(const String &p_path, const String &p_action);
	void _commit_tokens(const Ref<ColorTokens> &p_changed, const String &p_action);
	void _commit_colors(const Array &p_before, const Array &p_after, const String &p_action);
	void _apply_token_colors(const Ref<ColorTokens> &p_tokens, const Array &p_colors);

	void _add_token();
	void _button_clicked(Object *p_item, int p_column, int p_id, MouseButton p_button);
	void _cell_selected();
	void _item_activated();
	void _table_gui_input(const Ref<InputEvent> &p_event);

	void _preview_pressed(int p_appearance);
	void _cell_mouse_selected(const Vector2 &p_position, MouseButton p_button);
	void _draw_cell(Object *p_item, const Rect2 &p_rect, int p_column);
	void _open_picker();
	void _color_picked(const Color &p_color);
	void _picker_hidden();
	void _clear_selected_color();

	void _start_rename(TreeItem *p_item);
	void _place_rename_popup();
	void _rename_submitted(const String &p_text);
	void _rename_popup_hidden();
	void _finish_rename();

	void _update_look();
	void _queue_update_table();
	void _update_table();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Reads the path again and loads the file. Called when the dialog opens, after undo and when files change.
	void update_tokens();
	// Writes the changed files. Called when the project settings are saved.
	void save_tokens();

	ColorTokensEditor();
};
