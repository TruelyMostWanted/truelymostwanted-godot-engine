/**************************************************************************/
/*  achievements_settings_editor.cpp                                      */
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

#include "achievements_settings_editor.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/inspector/editor_inspector.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/main/achievements_server.h"
#include "scene/main/timer.h"

static const char *const CATALOG_FILTERS[] = { "*.tres", "*.res", "*.json" };

void AchievementsSettingsEditor::_watch(const Ref<Resource> &p_resource) {
	if (p_resource.is_null() || watched.has(p_resource->get_instance_id())) {
		return;
	}
	watched.insert(p_resource->get_instance_id());
	p_resource->connect_changed(callable_mp(this, &AchievementsSettingsEditor::_resource_changed));
}

void AchievementsSettingsEditor::_unwatch_all() {
	for (const ObjectID &id : watched) {
		Resource *resource = ObjectDB::get_instance<Resource>(id);
		if (resource) {
			resource->disconnect_changed(callable_mp(this, &AchievementsSettingsEditor::_resource_changed));
		}
	}
	watched.clear();
}

void AchievementsSettingsEditor::_rewatch() {
	// Arrays may have new or removed entries: watch the current tree of resources.
	_unwatch_all();
	if (catalog.is_null()) {
		return;
	}
	_watch(catalog);
	for (const Variant &item : catalog->get_statistics()) {
		_watch(item);
	}
	for (const Variant &item : catalog->get_achievements()) {
		const Ref<Achievement> achievement = item;
		_watch(achievement);
		if (achievement.is_valid()) {
			for (const Variant &condition : achievement->get_conditions()) {
				_watch(condition);
			}
		}
	}
}

void AchievementsSettingsEditor::_resource_changed() {
	dirty = true;
	_rewatch();
	save_timer->start();
}

void AchievementsSettingsEditor::_save_catalog() {
	if (!dirty || catalog.is_null() || catalog_path.is_empty()) {
		return;
	}
	dirty = false;
	Error error;
	if (catalog_path.get_extension().to_lower() == "json") {
		Ref<FileAccess> file = FileAccess::open(catalog_path, FileAccess::WRITE, &error);
		if (file.is_valid()) {
			file->store_string(catalog->to_json());
			file->store_string("\n");
		}
	} else {
		error = ResourceSaver::save(catalog, catalog_path);
	}
	ERR_FAIL_COND_MSG(error != OK, vformat("Achievements: could not save the catalog \"%s\".", catalog_path));
	catalog_modified = FileAccess::get_modified_time(catalog_path);
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(catalog_path);
	}
}

void AchievementsSettingsEditor::_edit(const String &p_path) {
	_save_catalog();
	_unwatch_all();
	catalog_path = p_path;
	catalog.unref();
	catalog_modified = FileAccess::exists(p_path) ? FileAccess::get_modified_time(p_path) : 0;
	path_edit->set_text(p_path);
	if (!p_path.is_empty() && FileAccess::exists(p_path)) {
		if (p_path.get_extension().to_lower() == "json") {
			catalog.instantiate();
			if (catalog->parse_json(FileAccess::get_file_as_string(p_path), p_path.get_base_dir()) != OK) {
				catalog.unref();
			}
		} else {
			catalog = ResourceLoader::load(p_path);
		}
	}
	if (catalog.is_valid()) {
		inspector->edit(catalog.ptr());
		_rewatch();
	} else {
		inspector->edit(nullptr);
	}
	inspector->set_visible(catalog.is_valid());
	empty_label->set_visible(catalog.is_null());
	empty_label->set_text(p_path.is_empty() ? TTRC("Choose or create the catalog of the game: its statistics and achievements load when the game starts.") : TTRC("The catalog file cannot be read. Choose another file or create a new one."));
}

void AchievementsSettingsEditor::_set_catalog_setting(const String &p_path) {
	ProjectSettings::get_singleton()->set_setting(AchievementsServer::SETTING_CATALOG, p_path);
	emit_signal(SNAME("catalog_changed"));
	_edit(p_path);
}

void AchievementsSettingsEditor::_browse_pressed() {
	open_dialog->popup_file_dialog();
}

void AchievementsSettingsEditor::_create_pressed() {
	create_dialog->popup_file_dialog();
}

void AchievementsSettingsEditor::_file_opened(const String &p_path) {
	_set_catalog_setting(p_path);
}

void AchievementsSettingsEditor::_file_created(const String &p_path) {
	Ref<AchievementCatalog> new_catalog;
	new_catalog.instantiate();
	Error error;
	if (p_path.get_extension().to_lower() == "json") {
		Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &error);
		if (file.is_valid()) {
			file->store_string(new_catalog->to_json());
			file->store_string("\n");
		}
	} else {
		error = ResourceSaver::save(new_catalog, p_path);
	}
	ERR_FAIL_COND_MSG(error != OK, vformat("Achievements: could not create the catalog \"%s\".", p_path));
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	_set_catalog_setting(p_path);
}

void AchievementsSettingsEditor::update_catalog() {
	const String path = GLOBAL_GET(AchievementsServer::SETTING_CATALOG);
	// Also reload when the file changed on disk (version control, another editor).
	if (path != catalog_path || catalog.is_null() || (!dirty && !path.is_empty() && FileAccess::exists(path) && FileAccess::get_modified_time(path) != catalog_modified)) {
		_edit(path);
	}
}

void AchievementsSettingsEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!is_visible_in_tree()) {
				_save_catalog(); // The tab or the dialog closes.
			}
		} break;
		case NOTIFICATION_PREDELETE: {
			_save_catalog();
			_unwatch_all();
		} break;
	}
}

void AchievementsSettingsEditor::_bind_methods() {
	ADD_SIGNAL(MethodInfo("catalog_changed"));
}

AchievementsSettingsEditor::AchievementsSettingsEditor() {
	HBoxContainer *path_row = memnew(HBoxContainer);
	add_child(path_row);

	Label *path_label = memnew(Label(TTRC("Catalog:")));
	path_row->add_child(path_label);

	path_edit = memnew(LineEdit);
	path_edit->set_editable(false);
	path_edit->set_h_size_flags(SIZE_EXPAND_FILL);
	path_edit->set_accessibility_name(TTRC("Catalog Path"));
	path_row->add_child(path_edit);

	browse_button = memnew(Button(TTRC("Browse...")));
	browse_button->connect(SceneStringName(pressed), callable_mp(this, &AchievementsSettingsEditor::_browse_pressed));
	path_row->add_child(browse_button);

	create_button = memnew(Button(TTRC("Create...")));
	create_button->connect(SceneStringName(pressed), callable_mp(this, &AchievementsSettingsEditor::_create_pressed));
	path_row->add_child(create_button);

	empty_label = memnew(Label);
	empty_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	empty_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	empty_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	empty_label->set_v_size_flags(SIZE_EXPAND_FILL);
	add_child(empty_label);

	inspector = memnew(EditorInspector);
	inspector->set_v_size_flags(SIZE_EXPAND_FILL);
	inspector->set_use_doc_hints(true);
	inspector->hide();
	add_child(inspector);

	open_dialog = memnew(EditorFileDialog);
	open_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	create_dialog = memnew(EditorFileDialog);
	create_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	create_dialog->set_current_file("achievements.tres");
	for (const char *filter : CATALOG_FILTERS) {
		open_dialog->add_filter(filter);
		create_dialog->add_filter(filter);
	}
	open_dialog->connect("file_selected", callable_mp(this, &AchievementsSettingsEditor::_file_opened));
	create_dialog->connect("file_selected", callable_mp(this, &AchievementsSettingsEditor::_file_created));
	add_child(open_dialog);
	add_child(create_dialog);

	save_timer = memnew(Timer);
	save_timer->set_wait_time(1.5);
	save_timer->set_one_shot(true);
	save_timer->connect("timeout", callable_mp(this, &AchievementsSettingsEditor::_save_catalog));
	add_child(save_timer);
}
