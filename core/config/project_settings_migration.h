/**************************************************************************/
/*  project_settings_migration.h                                          */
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

#include "core/string/ustring.h"

class ProjectSettings;

// Truely (#756): the one table of project settings our fork renamed. A project.godot of an earlier build is read
// with the old names; ProjectSettings moves each value to its new name when the file is loaded, and the next save
// writes only the new name. Godot's own settings are never in this table.
class ProjectSettingsMigration {
public:
	struct Rename {
		// A `*` stands for one name segment (a settings domain): `settings/defaults/*` -> `settings/*/defaults`.
		const char *old_name;
		const char *new_name;
		int issue; // The issue that renamed the setting.
	};

	static int get_rename_count();
	static const Rename &get_rename(int p_index);
	// The new name of `p_name` (feature tags such as `.web` are kept), or an empty string if it was not renamed.
	static String get_new_name(const String &p_name);
	// Moves every old setting of `p_settings` to its new name and erases the old one. A new name that is set in the
	// project to something other than its registered default keeps its value, unless `p_old_names_win` (an override
	// file loaded after project.godot: its values win). Returns the number of moved settings.
	static int migrate(ProjectSettings *p_settings, bool p_old_names_win = false);
};
