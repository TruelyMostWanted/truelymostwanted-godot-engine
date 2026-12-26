/**************************************************************************/
/*  large_file_notice.cpp                                                 */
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

#include "large_file_notice.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/io/text_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/settings/editor_settings.h"
#include "editor/settings/editor_settings_dialog.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/rich_text_label.h"
#include "scene/gui/texture_rect.h"
#include "scene/scene_string_names.h"
#include "servers/rendering/rendering_server.h"

// "52 MiB", "4.25 MiB": without decimals that say nothing.
static String _get_size_text(int64_t p_size) {
	return String::humanize_size(p_size).replace(".00 ", " ").replace(".0 ", " ");
}

bool LargeFileNotice::is_needed(const String &p_path) {
	if (p_path.is_empty() || p_path.contains("::") || !FileAccess::exists(p_path)) {
		return false;
	}
	const EditorDataFormats *formats = EditorDataFormats::get_singleton();
	const Ref<EditorDataFormat> format = formats ? formats->get_format_for_file(p_path) : Ref<EditorDataFormat>();
	if (format.is_null() || format->get_format_name() == "Markdown" || !format->get_layout_class().is_empty()) {
		return false;
	}
	const String type = ResourceLoader::get_resource_type(p_path); // Empty: no loader, opens as a plain TextFile.
	if (!type.is_empty() && type != JSON::get_class_static() && !ClassDB::is_parent_class(type, TextFile::get_class_static())) {
		return false;
	}
	return FileAccess::get_size(p_path) > EditorDataDocument::get_max_file_size(format->get_format_name());
}

void LargeFileNotice::show_in_tables_dock(const String &p_path) {
	FileDataTablesDock *dock = FileDataTablesDock::get_singleton();
	if (!dock) {
		return;
	}
	Ref<Resource> file = ResourceCache::get_ref(p_path);
	if (file.is_null() && EditorDataDocument::is_above_document_limit(p_path)) {
		// The dock takes only the path of a file above the limit: an empty file with that path, outside the resource cache, keeps
		// the text unread. It gets no document, so nothing can write it.
		Ref<TextFile> unread;
		unread.instantiate();
		unread->set_path_cache(p_path);
		file = unread;
	} else if (file.is_null()) {
		file = ResourceLoader::load(p_path);
	}
	dock->edit(file);
	dock->make_visible();
}

void LargeFileNotice::_update() {
	if (path.is_empty()) {
		return;
	}
	if (state != STATE_LOADING) {
		const FileDataTablesDock *dock = FileDataTablesDock::get_singleton();
		if (EditorDataDocument::get_unsaved_paths().has(path) || (dock && dock->get_unsaved_binary_paths().has(path))) { // The second: a file in pages.
			state = STATE_CHANGED;
		} else {
			state = EditorDataDocument::is_above_document_limit(path) ? STATE_TABLE : STATE_TEXT_ONLY;
		}
	}
	const String size = _get_size_text(FileAccess::exists(path) ? FileAccess::get_size(path) : 0);

	String title;
	String line;
	switch (state) {
		case STATE_TABLE: {
			title = vformat(TTR("This file is large (%s)."), size);
			line = TTR("It is open in the Tables dock.");
		} break;
		case STATE_TEXT_ONLY: {
			title = vformat(TTR("This file is large (%s)."), size);
			line = TTR("It can only be opened as text.");
		} break;
		case STATE_LOADING: {
			title = vformat(TTR("Loading %s of text."), size);
			line = TTR("The editor may not react for some seconds.");
		} break;
		case STATE_CHANGED: {
			title = TTR("Changed in the Tables dock, not saved.");
			line = TTR("Save or discard the changes there to open the text.");
		} break;
	}

	text->clear();
	text->push_bold();
	text->add_text(title);
	text->pop();
	text->add_text(state == STATE_CHANGED ? "\n" : " ");
	text->add_text(line);
	if (state == STATE_TABLE || state == STATE_TEXT_ONLY) {
		const String format = EditorDataDocument::get_limit_format_of_path(path);
		const String setting = EditorDataDocument::get_max_file_size_setting(format);
		const String limit = itos(EditorDataDocument::get_max_file_size(format) / (1024 * 1024)) + " " + RTR("MiB"); // The number of the setting.
		text->add_newline();
		if (EditorSettings::get_singleton() && EditorSettings::get_singleton()->has_setting(setting)) {
			text->add_text(vformat(TTR("The limit is %s:"), limit) + " ");
			text->push_color(get_theme_color(SNAME("type_name"), SNAME("FileData")));
			text->push_meta(setting, RichTextLabel::META_UNDERLINE_ALWAYS, TTR("Open this setting in the Editor Settings."));
			text->add_text(setting);
			text->pop();
			text->pop();
		} else { // A format of a plugin has no setting.
			text->add_text(vformat(TTR("The limit is %s."), limit));
		}
	}

	buttons->set_visible(state != STATE_LOADING);
	dock_button->set_visible(state != STATE_TEXT_ONLY);
	text_button->set_disabled(state == STATE_CHANGED);
	text_button->set_theme_type_variation(state == STATE_TEXT_ONLY ? SNAME("FileDataNoticePrimaryButton") : SNAME("FileDataNoticeButton"));
	text_button->set_tooltip_text(state == STATE_CHANGED ? TTR("Save or discard the changes in the Tables dock first.") : TTR("Load the whole text. The editor may not react for some seconds."));
}

void LargeFileNotice::refresh() {
	if (state != STATE_LOADING) {
		_update();
	}
}

void LargeFileNotice::set_file(const String &p_path, const Callable &p_open_request) {
	path = p_path;
	open_request = p_open_request;
	refresh();
}

void LargeFileNotice::focus_main_button() {
	if (state != STATE_LOADING) {
		(state == STATE_TEXT_ONLY ? text_button : dock_button)->grab_focus();
	}
}

void LargeFileNotice::_link_clicked(const Variant &p_setting) {
	if (EditorSettingsDialog::get_singleton()) {
		EditorSettingsDialog::get_singleton()->popup_edit_setting(p_setting);
	}
}

void LargeFileNotice::_dock_pressed() {
	show_in_tables_dock(path);
}

void LargeFileNotice::_text_pressed() {
	refresh(); // The dock may have changed the file since.
	if (state == STATE_LOADING || state == STATE_CHANGED) {
		return;
	}
	state = STATE_LOADING;
	_update();
	// Loading blocks the editor: the frame that says so is drawn first.
	RenderingServer::get_singleton()->connect(SNAME("frame_post_draw"), callable_mp(this, &LargeFileNotice::_loading_drawn), CONNECT_ONE_SHOT);
}

void LargeFileNotice::_loading_drawn() {
	open_request.call_deferred(); // Deferred: it frees this notice.
}

void LargeFileNotice::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Every edit, undo, save and discard of a dock goes through here.
			if (EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton()) {
				undo_redo->connect(SNAME("history_changed"), callable_mp(this, &LargeFileNotice::refresh), CONNECT_DEFERRED);
				undo_redo->connect(SNAME("version_changed"), callable_mp(this, &LargeFileNotice::refresh), CONNECT_DEFERRED);
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton()) {
				undo_redo->disconnect(SNAME("history_changed"), callable_mp(this, &LargeFileNotice::refresh));
				undo_redo->disconnect(SNAME("version_changed"), callable_mp(this, &LargeFileNotice::refresh));
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			icon->set_texture(get_editor_theme_icon(SNAME("NodeWarning")));
			_update();
		} break;
		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update();
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible_in_tree()) {
				refresh();
			}
		} break;
		case EditorSettings::NOTIFICATION_EDITOR_SETTINGS_CHANGED: {
			refresh();
		} break;
	}
}

LargeFileNotice::LargeFileNotice() {
	set_theme_type_variation(SNAME("FileDataNoticePanel"));

	HBoxContainer *row = memnew(HBoxContainer);
	row->set_theme_type_variation(SNAME("FileDataNoticeRow"));
	add_child(row);

	icon = memnew(TextureRect);
	icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	icon->set_v_size_flags(SIZE_SHRINK_BEGIN);
	row->add_child(icon);

	VBoxContainer *column = memnew(VBoxContainer);
	column->set_theme_type_variation(SNAME("FileDataEmptyBox"));
	column->set_h_size_flags(SIZE_EXPAND_FILL);
	row->add_child(column);

	text = memnew(RichTextLabel);
	text->set_theme_type_variation(SNAME("FileDataNoticeText"));
	text->set_fit_content(true);
	text->set_scroll_active(false);
	text->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	text->set_custom_minimum_size(Size2(100, 0) * EDSCALE); // Wraps in a narrow editor, as the notice bar of the Tables dock.
	text->connect("meta_clicked", callable_mp(this, &LargeFileNotice::_link_clicked));
	column->add_child(text);

	buttons = memnew(HBoxContainer);
	buttons->set_theme_type_variation(SNAME("FileDataFieldRow"));
	column->add_child(buttons);

	dock_button = memnew(Button);
	dock_button->set_theme_type_variation(SNAME("FileDataNoticePrimaryButton"));
	dock_button->set_text(TTRC("Show in Tables dock"));
	dock_button->set_tooltip_text(TTRC("Show the file in the Tables dock."));
	dock_button->connect(SceneStringName(pressed), callable_mp(this, &LargeFileNotice::_dock_pressed));
	buttons->add_child(dock_button);

	text_button = memnew(Button);
	text_button->set_text(TTRC("Open as text anyway"));
	text_button->connect(SceneStringName(pressed), callable_mp(this, &LargeFileNotice::_text_pressed));
	buttons->add_child(text_button);
}
