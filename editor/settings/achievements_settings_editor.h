/**************************************************************************/
/*  achievements_settings_editor.h                                        */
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
#include "scene/gui/box_container.h"
#include "scene/resources/achievement_catalog.h"

class Button;
class EditorFileDialog;
class EditorInspector;
class Label;
class LineEdit;
class Timer;

// Project Settings tab "Achievements" (#652): the catalog file of `application/achievements/catalog` with Browse and
// Create, and an Inspector for its statistics and achievements. Every change is saved to the file (`.tres`, `.res` or
// `achievements.json`) after a short delay and when the dialog closes.
class AchievementsSettingsEditor : public VBoxContainer {
	GDCLASS(AchievementsSettingsEditor, VBoxContainer);

	LineEdit *path_edit = nullptr;
	Button *browse_button = nullptr;
	Button *create_button = nullptr;
	EditorFileDialog *open_dialog = nullptr;
	EditorFileDialog *create_dialog = nullptr;
	Label *empty_label = nullptr;
	EditorInspector *inspector = nullptr;
	Timer *save_timer = nullptr;

	String catalog_path;
	uint64_t catalog_modified = 0;
	Ref<AchievementCatalog> catalog;
	HashSet<ObjectID> watched; // The catalog and its sub-resources whose `changed` signal is connected.
	bool dirty = false;

	void _watch(const Ref<Resource> &p_resource);
	void _unwatch_all();
	void _rewatch();
	void _resource_changed();
	void _save_catalog();
	void _edit(const String &p_path);
	void _set_catalog_setting(const String &p_path);
	void _browse_pressed();
	void _create_pressed();
	void _file_opened(const String &p_path);
	void _file_created(const String &p_path);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// Reads the setting again; called when the Project Settings dialog opens.
	void update_catalog();

	AchievementsSettingsEditor();
};
