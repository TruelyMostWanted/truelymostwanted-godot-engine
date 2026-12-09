/**************************************************************************/
/*  test_project_settings_migration.cpp                                   */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_project_settings_migration)

#include "core/config/project_settings.h"
#include "core/config/project_settings_migration.h"
#include "core/templates/hash_set.h"

namespace TestProjectSettingsMigration {

TEST_CASE("[ProjectSettingsMigration] The table has unique old names and no chains") {
	HashSet<String> old_names;
	for (int i = 0; i < ProjectSettingsMigration::get_rename_count(); i++) {
		const ProjectSettingsMigration::Rename &rename = ProjectSettingsMigration::get_rename(i);
		const String old_name = rename.old_name;
		const String new_name = rename.new_name;
		INFO(old_name);
		CHECK(old_name != new_name);
		CHECK_FALSE(old_names.has(old_name));
		old_names.insert(old_name);
		// A wildcard stands for the same segment on both sides.
		CHECK(old_name.count("*") == new_name.count("*"));
		CHECK(rename.issue > 0);
	}
	// A new name is never renamed again: an old project moves in one step.
	for (int i = 0; i < ProjectSettingsMigration::get_rename_count(); i++) {
		const String new_name = String(ProjectSettingsMigration::get_rename(i).new_name).replace("*", "window");
		INFO(new_name);
		CHECK(ProjectSettingsMigration::get_new_name(new_name).is_empty());
	}
}

TEST_CASE("[ProjectSettingsMigration] get_new_name() maps names, feature overrides and domains") {
	CHECK(ProjectSettingsMigration::get_new_name("application/data_tables/document_limit_mb") == "filesystem/data_tables/document_limit_mb");
	CHECK(ProjectSettingsMigration::get_new_name("application/data_tables/memory_budget_mb.web") == "filesystem/data_tables/memory_budget_mb.web");
	CHECK(ProjectSettingsMigration::get_new_name("application/callable_server/names") == "application/callables/declared_names");
	CHECK(ProjectSettingsMigration::get_new_name("settings/startup/custom_servers") == "settings/general/custom_servers");
	CHECK(ProjectSettingsMigration::get_new_name("settings/defaults/window") == "settings/window/defaults");
	CHECK(ProjectSettingsMigration::get_new_name("settings/defaults/window.mobile") == "settings/window/defaults.mobile");
	CHECK(ProjectSettingsMigration::get_new_name("statistics/values") == "analytics/statistics/values");

	// Not renamed: Godot's settings, the new names, longer names with the same start, deeper paths.
	CHECK(ProjectSettingsMigration::get_new_name("application/config/name").is_empty());
	CHECK(ProjectSettingsMigration::get_new_name("filesystem/data_tables/document_limit_mb").is_empty());
	CHECK(ProjectSettingsMigration::get_new_name("application/data_tables/document_limit_mb_extra").is_empty());
	CHECK(ProjectSettingsMigration::get_new_name("settings/defaults/").is_empty());
	CHECK(ProjectSettingsMigration::get_new_name("settings/defaults/window/extra").is_empty());
}

TEST_CASE("[ProjectSettingsMigration] migrate() moves old values to the new names") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const String limit = "filesystem/data_tables/document_limit_mb";
	const String budget_web = "filesystem/data_tables/memory_budget_mb.web";
	const String layer = "navigation/path_graph/neighbors_data_layer";
	REQUIRE(settings->has_setting(limit));
	REQUIRE(settings->has_setting(budget_web));
	const Variant saved_limit = settings->get_setting(limit);
	const Variant saved_budget_web = settings->get_setting(budget_web);
	const Variant saved_layer = settings->get_setting(layer);

	// Like a project.godot of an earlier build: the registered new names still have their defaults.
	settings->set_setting(limit, settings->property_get_revert(limit));
	settings->set_setting(budget_web, settings->property_get_revert(budget_web));
	settings->set_setting("application/data_tables/document_limit_mb", 12);
	settings->set_setting("application/data_tables/memory_budget_mb.web", 7);
	settings->set_setting("settings/defaults/test_migration_domain", "res://defaults.tres");
	// A new name that is set in the project keeps its value.
	settings->set_setting(layer, "kept");
	settings->set_setting("tile_map/path_graph/neighbors_data_layer", "old");

	CHECK(ProjectSettingsMigration::migrate(settings) >= 4);
	CHECK(int(settings->get_setting(limit)) == 12);
	CHECK(int(settings->get_setting(budget_web)) == 7);
	CHECK(String(settings->get_setting("settings/test_migration_domain/defaults")) == "res://defaults.tres");
	CHECK(String(settings->get_setting(layer)) == "kept");
	CHECK_FALSE(settings->has_setting("application/data_tables/document_limit_mb"));
	CHECK_FALSE(settings->has_setting("application/data_tables/memory_budget_mb.web"));
	CHECK_FALSE(settings->has_setting("settings/defaults/test_migration_domain"));
	CHECK_FALSE(settings->has_setting("tile_map/path_graph/neighbors_data_layer"));

	// A second run finds nothing to move.
	CHECK(ProjectSettingsMigration::migrate(settings) == 0);

	settings->set_setting(limit, saved_limit);
	settings->set_setting(budget_web, saved_budget_web);
	settings->set_setting(layer, saved_layer); // Erased again if it was not registered (NIL).
	settings->set_setting("settings/test_migration_domain/defaults", Variant());
}

TEST_CASE("[ProjectSettingsMigration] Old names of an override file win over the project's new names") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const String layer = "navigation/path_graph/neighbors_data_layer";
	const Variant saved_layer = settings->get_setting(layer);

	// project.godot set the new name; override.cfg, loaded after it, still has the old one.
	settings->set_setting(layer, "from_project");
	settings->set_setting("tile_map/path_graph/neighbors_data_layer", "from_override");
	CHECK(ProjectSettingsMigration::migrate(settings, true) >= 1);
	CHECK(String(settings->get_setting(layer)) == "from_override");
	CHECK_FALSE(settings->has_setting("tile_map/path_graph/neighbors_data_layer"));

	// Within project.godot itself the new name still wins.
	settings->set_setting("tile_map/path_graph/neighbors_data_layer", "old");
	CHECK(ProjectSettingsMigration::migrate(settings) >= 1);
	CHECK(String(settings->get_setting(layer)) == "from_override");

	settings->set_setting(layer, saved_layer);
}

} // namespace TestProjectSettingsMigration
