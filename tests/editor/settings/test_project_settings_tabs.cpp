/**************************************************************************/
/*  test_project_settings_tabs.cpp                                        */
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

TEST_FORCE_LINK(test_project_settings_tabs)

#ifdef TOOLS_ENABLED

#include "core/config/project_settings.h"
#include "core/io/files_manifest.h"
#include "core/io/resource_saver.h"
#include "core/object/message_queue.h"
#include "core/string/localization_server.h"
#include "editor/settings/color_tokens_editor.h"
#include "editor/settings/localization_settings_editor.h"
#include "editor/settings/preloads_settings_editor.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/placeholder_textures.h"
#include "scene/resources/theme.h"
#include "scene/scene_string_names.h"
#include "servers/color_tokens/color_token_server.h"
#include "tests/test_utils.h"

namespace TestProjectSettingsTabs {

TEST_CASE("[ColorTokensEditor] A wrong or used name is refused with a message") {
	const Ref<ColorTokens> tokens = ColorTokens::create_default();
	CHECK(ColorTokensEditor::get_name_error(tokens, "ink").is_empty());
	CHECK(ColorTokensEditor::get_name_error(tokens, "text").contains("\"text\""));
	for (const char *wrong_name : { "", "paper dark", "2nd", "ink-2" }) {
		CHECK_FALSE(ColorTokensEditor::get_name_error(tokens, wrong_name).is_empty());
	}
}

TEST_CASE("[ColorTokensEditor] A cell without its own color says where the color comes from") {
	Ref<ColorTokens> tokens;
	tokens.instantiate();
	tokens->set_color("ink", ColorTokens::APPEARANCE_LIGHT, Color(1, 0, 0));
	tokens->set_color("edge", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(1, 1, 1));

	CHECK(ColorTokensEditor::get_automatic_reason(tokens, "ink", ColorTokens::APPEARANCE_DARK).contains("Light"));
	CHECK(ColorTokensEditor::get_automatic_reason(tokens, "ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_LIGHT).contains("Light"));
	CHECK(ColorTokensEditor::get_automatic_reason(tokens, "text", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK).contains("high contrast"));
	CHECK(ColorTokensEditor::get_automatic_reason(tokens, "text", ColorTokens::APPEARANCE_DARK).contains("default"));
	CHECK(ColorTokensEditor::has_automatic_color(tokens, "series_1", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK));
	CHECK_FALSE(ColorTokensEditor::has_automatic_color(tokens, "edge", ColorTokens::APPEARANCE_LIGHT));
}

TEST_CASE("[ColorTokensEditor] Undo brings a removed name back to its place") {
	const Ref<ColorTokens> tokens = ColorTokens::create_default();
	tokens->set_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK, Color(1, 1, 1));
	const PackedStringArray names = tokens->get_token_names();
	const Array colors = ColorTokensEditor::get_token_colors(tokens);

	tokens->remove_token("surface");
	tokens->rename_token("ink", "paper");
	ColorTokensEditor::set_token_colors(tokens, colors);
	CHECK(tokens->get_token_names() == names);
	CHECK(tokens->get_color("ink", ColorTokens::APPEARANCE_HIGH_CONTRAST_DARK) == Color(1, 1, 1));
	CHECK_FALSE(tokens->has_token("paper"));
}

TEST_CASE("[Editor][ColorTokensEditor] The message about a wrong new name goes when the text changes (#2882)") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	ColorTokenServer *server = ColorTokenServer::get_singleton();
	const Variant path_before = settings->get_setting(ColorTokenServer::SETTING_TOKENS);
	const Ref<ColorTokens> tokens_before = server->get_tokens();
	const Ref<ColorTokens> tokens = ColorTokens::create_default();
	const String path = TestUtils::get_temp_path("color_tokens_tab.tres");
	REQUIRE(ResourceSaver::save(tokens, path) == OK);
	settings->set_setting(ColorTokenServer::SETTING_TOKENS, path);

	ColorTokensEditor *editor = memnew(ColorTokensEditor);
	Ref<PlaceholderTexture2D> icon;
	icon.instantiate();
	Ref<Theme> theme;
	theme.instantiate();
	theme->set_icon("Remove", "EditorIcons", icon); // The table needs it for its rows.
	editor->set_theme(theme);
	SceneTree::get_singleton()->get_root()->add_child(editor);
	MessageQueue::get_singleton()->flush();

	LineEdit *name_edit = nullptr;
	for (const Variant &node : editor->find_children("*", "LineEdit", true, false)) {
		LineEdit *edit = Object::cast_to<LineEdit>(node);
		if (edit->get_placeholder() == "New name") {
			name_edit = edit;
		}
	}
	REQUIRE(name_edit);
	const String error = ColorTokensEditor::get_name_error(tokens, "2nd");
	const auto is_error_shown = [&]() {
		for (const Variant &node : editor->find_children("*", "Label", true, false)) {
			const Label *label = Object::cast_to<Label>(node);
			if (label->get_text() == error && label->get_parent_control()->is_visible()) {
				return true;
			}
		}
		return false;
	};

	CHECK_FALSE(is_error_shown());
	name_edit->set_text("2nd");
	name_edit->emit_signal(SceneStringName(text_submitted), "2nd");
	CHECK(is_error_shown());
	CHECK(name_edit->has_theme_stylebox_override("normal"));
	CHECK(name_edit->has_theme_stylebox_override("focus"));

	name_edit->clear();
	CHECK_FALSE(is_error_shown());
	CHECK_FALSE(name_edit->has_theme_stylebox_override("normal"));
	CHECK_FALSE(name_edit->has_theme_stylebox_override("focus"));

	memdelete(editor);
	settings->set_setting(ColorTokenServer::SETTING_TOKENS, path_before);
	server->set_tokens(tokens_before);
	server->flush();
	MessageQueue::get_singleton()->flush();
}

TEST_CASE("[PreloadsSettingsEditor] Preloads files move like autoloads") {
	const PackedStringArray paths = { "res://a.tres", "res://b.tres", "res://c.tres" };
	CHECK(PreloadsSettingsEditor::move_path(paths, 2, -1) == PackedStringArray({ "res://a.tres", "res://c.tres", "res://b.tres" }));
	CHECK(PreloadsSettingsEditor::move_path(paths, 0, 1) == PackedStringArray({ "res://b.tres", "res://a.tres", "res://c.tres" }));
	// Moves that leave the list change nothing.
	CHECK(PreloadsSettingsEditor::move_path(paths, 0, -1) == paths);
	CHECK(PreloadsSettingsEditor::move_path(paths, 2, 1) == paths);
	CHECK(PreloadsSettingsEditor::move_path(paths, 5, -1) == paths);
	CHECK(PreloadsSettingsEditor::move_path(paths, -1, 1) == paths);
}

TEST_CASE("[PreloadsSettingsEditor] Named manifests keep their order when moved or renamed") {
	Dictionary manifests;
	manifests["music"] = "res://music.tres";
	manifests["fonts"] = "res://fonts.tres";
	manifests["videos"] = "res://videos.tres";

	const Dictionary moved = PreloadsSettingsEditor::move_manifest(manifests, "videos", -1);
	CHECK(moved.keys() == Array({ "music", "videos", "fonts" }));
	CHECK(String(moved["videos"]) == "res://videos.tres");
	CHECK(PreloadsSettingsEditor::move_manifest(manifests, "music", -1).keys() == manifests.keys());
	CHECK(PreloadsSettingsEditor::move_manifest(manifests, "missing", 1).keys() == manifests.keys());

	const Dictionary renamed = PreloadsSettingsEditor::rename_manifest(manifests, "fonts", "menu_fonts");
	CHECK(renamed.keys() == Array({ "music", "menu_fonts", "videos" }));
	CHECK(String(renamed["menu_fonts"]) == "res://fonts.tres");
	// A taken or empty name is refused.
	CHECK(PreloadsSettingsEditor::rename_manifest(manifests, "fonts", "music").keys() == manifests.keys());
	CHECK(PreloadsSettingsEditor::rename_manifest(manifests, "fonts", " ").keys() == manifests.keys());
}

TEST_CASE("[PreloadsSettingsEditor] Manifest names are checked and made unique") {
	Dictionary manifests;
	manifests["music"] = "res://music.tres";
	CHECK_FALSE(PreloadsSettingsEditor::get_manifest_name_error(manifests, "").is_empty());
	CHECK_FALSE(PreloadsSettingsEditor::get_manifest_name_error(manifests, " music").is_empty());
	CHECK_FALSE(PreloadsSettingsEditor::get_manifest_name_error(manifests, "music").is_empty());
	CHECK(PreloadsSettingsEditor::get_manifest_name_error(manifests, "fonts").is_empty());

	CHECK(PreloadsSettingsEditor::get_unique_manifest_name(manifests, "res://audio/music.tres") == "music_2");
	CHECK(PreloadsSettingsEditor::get_unique_manifest_name(manifests, "res://fonts.tres") == "fonts");
	manifests["music_2"] = "res://other/music.tres";
	CHECK(PreloadsSettingsEditor::get_unique_manifest_name(manifests, "res://music.res") == "music_3");
}

TEST_CASE("[PreloadsSettingsEditor] Moved and removed files update the named manifests") {
	Dictionary manifests;
	manifests["music"] = "res://music.tres";
	manifests["fonts"] = "res://fonts.tres";
	const Dictionary moved = PreloadsSettingsEditor::replace_manifest_path(manifests, "res://fonts.tres", "res://ui/fonts.tres");
	CHECK(moved.keys() == manifests.keys());
	CHECK(String(moved["fonts"]) == "res://ui/fonts.tres");
	CHECK(PreloadsSettingsEditor::replace_manifest_path(manifests, "res://other.tres", "res://x.tres") == manifests);

	const Dictionary kept = PreloadsSettingsEditor::remove_manifest_path(manifests, "res://music.tres");
	CHECK(kept.keys() == Array({ "fonts" }));
}

TEST_CASE("[PreloadsSettingsEditor] The preload settings are hidden from the General tab") {
	PreloadsSettingsEditor::hide_settings_from_general();
	PreloadsSettingsEditor::hide_settings_from_general(); // Twice is harmless.
	List<PropertyInfo> infos;
	ProjectSettings::get_singleton()->get_property_list(&infos);
	int found = 0;
	for (const PropertyInfo &info : infos) {
		if (info.name == PreloadsSettingsEditor::SETTING_PRELOADS || info.name == PreloadsSettingsEditor::SETTING_MANIFESTS) {
			found++;
			// Still saved in project.godot, no longer shown in the inspector.
			CHECK((info.usage & PROPERTY_USAGE_STORAGE) != 0);
			CHECK((info.usage & PROPERTY_USAGE_EDITOR) == 0);
		}
	}
	CHECK(found == 2);

	// A feature override of a hidden setting stays visible in the General tab.
	const String override_name = String(PreloadsSettingsEditor::SETTING_PRELOADS) + ".web";
	ProjectSettings::get_singleton()->set_setting(override_name, PackedStringArray({ "res://web_preloads.tres" }));
	infos.clear();
	ProjectSettings::get_singleton()->get_property_list(&infos);
	bool override_visible = false;
	for (const PropertyInfo &info : infos) {
		if (info.name == override_name) {
			override_visible = (info.usage & PROPERTY_USAGE_EDITOR) != 0;
		}
	}
	CHECK(override_visible);
	ProjectSettings::get_singleton()->set_setting(override_name, Variant());
}

TEST_CASE("[LocalizationSettingsEditor] Moved files keep translations, POT files and remaps valid") {
	const PackedStringArray pot_files = { "res://a.tscn", "res://b.gd" };
	CHECK(LocalizationSettingsEditor::replace_path(pot_files, "res://a.tscn", "res://scenes/a.tscn") == PackedStringArray({ "res://scenes/a.tscn", "res://b.gd" }));
	CHECK(LocalizationSettingsEditor::replace_path(pot_files, "res://c.gd", "res://d.gd") == pot_files);

	Dictionary remaps;
	remaps["res://logo.png"] = PackedStringArray({ "res://logo_de.png:de", "res://logo_fr.png:fr" });
	remaps["res://intro.ogg"] = PackedStringArray({ "res://logo_de.png:de" });
	// A moved key keeps its remaps; a moved remapped file keeps its locale.
	Dictionary moved = LocalizationSettingsEditor::replace_remap_path(remaps, "res://logo.png", "res://ui/logo.png");
	CHECK_FALSE(moved.has("res://logo.png"));
	CHECK(PackedStringArray(moved["res://ui/logo.png"]) == PackedStringArray({ "res://logo_de.png:de", "res://logo_fr.png:fr" }));
	moved = LocalizationSettingsEditor::replace_remap_path(remaps, "res://logo_de.png", "res://de/logo.png");
	CHECK(PackedStringArray(moved["res://logo.png"]) == PackedStringArray({ "res://de/logo.png:de", "res://logo_fr.png:fr" }));
	CHECK(PackedStringArray(moved["res://intro.ogg"]) == PackedStringArray({ "res://de/logo.png:de" }));
	CHECK(LocalizationSettingsEditor::replace_remap_path(remaps, "res://none.png", "res://x.png") == remaps);
}

TEST_CASE("[LocalizationSettingsEditor] Translations and POT files reorder by drag like Godot's tab") {
	const PackedStringArray paths = { "res://a.po", "res://b.po", "res://c.po" };
	// Dropped below the last row.
	CHECK(LocalizationSettingsEditor::drop_path(paths, 0, 2, 1) == PackedStringArray({ "res://b.po", "res://c.po", "res://a.po" }));
	// Dropped above the first row.
	CHECK(LocalizationSettingsEditor::drop_path(paths, 2, 0, -1) == PackedStringArray({ "res://c.po", "res://a.po", "res://b.po" }));
	// Dropped on itself or right below itself: nothing moves.
	CHECK(LocalizationSettingsEditor::drop_path(paths, 1, 1, 0) == paths);
	CHECK(LocalizationSettingsEditor::drop_path(paths, 1, 0, 1) == paths);
	CHECK(LocalizationSettingsEditor::drop_path(paths, 5, 0, 0) == paths);
}

TEST_CASE("[LocalizationSettingsEditor] Resource remaps are edited like in Godot's tab") {
	Dictionary remaps = LocalizationSettingsEditor::add_remap_resources(Dictionary(), { "res://logo.png" });
	CHECK(remaps.has("res://logo.png"));
	CHECK(PackedStringArray(remaps["res://logo.png"]).is_empty());
	// An existing resource keeps its remaps.
	remaps = LocalizationSettingsEditor::add_remap_options(remaps, "res://logo.png", { "res://logo_de.png" });
	CHECK(PackedStringArray(LocalizationSettingsEditor::add_remap_resources(remaps, { "res://logo.png" })["res://logo.png"]).size() == 1);
	// New remaps start with `en`, like Godot's tab.
	CHECK(PackedStringArray(remaps["res://logo.png"]) == PackedStringArray({ "res://logo_de.png:en" }));
	remaps = LocalizationSettingsEditor::set_remap_locale(remaps, "res://logo.png", 0, "de");
	CHECK(PackedStringArray(remaps["res://logo.png"]) == PackedStringArray({ "res://logo_de.png:de" }));
	remaps = LocalizationSettingsEditor::remove_remap_option(remaps, "res://logo.png", 0);
	CHECK(PackedStringArray(remaps["res://logo.png"]).is_empty());
}

TEST_CASE("[LocalizationSettingsEditor] The tab reads catalogs, legacy translations and remaps") {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant saved_manifests = settings->get_setting(LocalizationServer::SETTING_CATALOG_MANIFESTS, Array());
	const Variant saved_translations = settings->get_setting(LocalizationSettingsEditor::SETTING_TRANSLATIONS, PackedStringArray());
	const Variant saved_remaps = settings->get_setting(LocalizationSettingsEditor::SETTING_TRANSLATION_REMAPS, Dictionary());

	// A manifest of a missing folder lists nothing (the preview creates no folder and reports nothing).
	Ref<FilesManifest> manifest;
	manifest.instantiate();
	manifest->set_folder_paths({ "res://test_project_settings_tabs_missing" });
	settings->set_setting(LocalizationServer::SETTING_CATALOG_MANIFESTS, Array({ manifest }));
	CHECK(LocalizationSettingsEditor::get_catalog_entries().is_empty());
	CHECK(LocalizationSettingsEditor::get_catalog_paths().is_empty());
	settings->set_setting(LocalizationServer::SETTING_CATALOG_MANIFESTS, Array());
	CHECK(LocalizationSettingsEditor::get_catalog_entries().is_empty());

	settings->set_setting(LocalizationSettingsEditor::SETTING_TRANSLATIONS, PackedStringArray({ "res://old.po" }));
	CHECK(LocalizationSettingsEditor::get_legacy_translations() == PackedStringArray({ "res://old.po" }));

	Dictionary remaps;
	remaps["res://logo.png"] = PackedStringArray({ "res://logo_de.png:de" });
	settings->set_setting(LocalizationSettingsEditor::SETTING_TRANSLATION_REMAPS, remaps);
	CHECK(LocalizationSettingsEditor::get_legacy_remaps().has("res://logo.png"));

	settings->set_setting(LocalizationServer::SETTING_CATALOG_MANIFESTS, saved_manifests);
	settings->set_setting(LocalizationSettingsEditor::SETTING_TRANSLATIONS, saved_translations);
	settings->set_setting(LocalizationSettingsEditor::SETTING_TRANSLATION_REMAPS, saved_remaps);
}

} // namespace TestProjectSettingsTabs

#endif // TOOLS_ENABLED
