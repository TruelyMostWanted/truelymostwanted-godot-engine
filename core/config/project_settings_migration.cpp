/**************************************************************************/
/*  project_settings_migration.cpp                                        */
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

#include "project_settings_migration.h"

#include "core/config/project_settings.h"
#include "core/templates/local_vector.h"

// Old name -> new name, in the order of the issues. Add new renames at the end; never remove an entry.
static const ProjectSettingsMigration::Rename project_settings_renames[] = {
	// #599: the declared names of CallableServer.
	{ "application/callable_server/names", "application/callables/declared_names", 599 },
	// #638: statistics and achievements moved under analytics/.
	{ "statistics/values", "analytics/statistics/values", 638 },
	{ "statistics/enabled", "analytics/statistics/enabled", 638 },
	{ "statistics/definitions", "analytics/statistics/definitions", 638 },
	{ "statistics/auto_save", "analytics/statistics/auto_save", 638 },
	{ "statistics/auto_save_interval", "analytics/statistics/auto_save_interval", 638 },
	{ "statistics/auto_load_packs", "analytics/statistics/auto_load_packs", 638 },
	{ "achievements/states", "analytics/achievements/states", 638 },
	{ "achievements/enabled", "analytics/achievements/enabled", 638 },
	{ "achievements/definitions", "analytics/achievements/definitions", 638 },
	{ "achievements/auto_save", "analytics/achievements/auto_save", 638 },
	{ "achievements/auto_save_interval", "analytics/achievements/auto_save_interval", 638 },
	{ "achievements/auto_load_packs", "analytics/achievements/auto_load_packs", 638 },
	// #756: our settings in Godot's sections, without class names, one group per feature.
	{ "application/callable_server/declared_call_names", "application/callables/declared_names", 756 },
	{ "application/data_tables/document_limit_mb", "filesystem/data_tables/document_limit_mb", 756 },
	{ "application/data_tables/undo_confirm_mb", "filesystem/data_tables/undo_confirm_mb", 756 },
	{ "application/data_tables/memory_budget_mb", "filesystem/data_tables/memory_budget_mb", 756 },
	{ "filesystem/data/schema_files", "filesystem/data_tables/schema_files", 756 },
	{ "audio/info/read_file_tags", "audio/general/read_file_tags", 756 },
	{ "flow_graph/export/convert_text_to_binary", "editor/export/convert_flow_graphs_to_binary", 756 },
	{ "tile_map/path_graph/neighbors_data_layer", "navigation/path_graph/neighbors_data_layer", 756 },
	{ "settings/startup/apply_on_startup", "settings/general/apply_on_startup", 756 },
	{ "settings/startup/custom_servers", "settings/general/custom_servers", 756 },
	{ "settings/defaults/*", "settings/*/defaults", 756 },
};

int ProjectSettingsMigration::get_rename_count() {
	return int(std_size(project_settings_renames));
}

const ProjectSettingsMigration::Rename &ProjectSettingsMigration::get_rename(int p_index) {
	CRASH_BAD_INDEX(p_index, get_rename_count());
	return project_settings_renames[p_index];
}

String ProjectSettingsMigration::get_new_name(const String &p_name) {
	for (const Rename &rename : project_settings_renames) {
		const String old_name = rename.old_name;
		const int wildcard = old_name.find_char('*');
		if (wildcard < 0) {
			// The setting itself, or one of its feature overrides (`name.web`).
			if (p_name == old_name || (p_name.begins_with(old_name) && p_name[old_name.length()] == '.')) {
				return String(rename.new_name) + p_name.substr(old_name.length());
			}
			continue;
		}
		const String prefix = old_name.substr(0, wildcard);
		const String suffix = old_name.substr(wildcard + 1);
		if (!p_name.begins_with(prefix)) {
			continue;
		}
		String segment = p_name.substr(prefix.length());
		String feature;
		const int dot = segment.find_char('.');
		if (dot >= 0) {
			feature = segment.substr(dot);
			segment = segment.substr(0, dot);
		}
		if (!suffix.is_empty()) {
			if (!segment.ends_with(suffix)) {
				continue;
			}
			segment = segment.substr(0, segment.length() - suffix.length());
		}
		if (segment.is_empty() || segment.contains_char('/')) {
			continue;
		}
		return String(rename.new_name).replace("*", segment) + feature;
	}
	return String();
}

int ProjectSettingsMigration::migrate(ProjectSettings *p_settings, bool p_old_names_win) {
	ERR_FAIL_NULL_V(p_settings, 0);
	// Collect first: moving a setting changes the map that is iterated.
	LocalVector<String> old_names;
	for (const KeyValue<StringName, ProjectSettings::VariantContainer> &E : p_settings->props) {
		const String name = E.key;
		if (!get_new_name(name).is_empty()) {
			old_names.push_back(name);
		}
	}
	for (const String &old_name : old_names) {
		const String new_name = get_new_name(old_name);
		// A new name that only has the default of its registration (GLOBAL_DEF) takes the old value.
		if (p_old_names_win || !p_settings->has_setting(new_name) || p_settings->get_setting(new_name) == p_settings->property_get_revert(new_name)) {
			p_settings->set_setting(new_name, p_settings->get_setting(old_name));
		}
		p_settings->set_setting(old_name, Variant());
	}
	return int(old_names.size());
}
