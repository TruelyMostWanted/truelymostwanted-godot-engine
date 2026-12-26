/**************************************************************************/
/*  test_large_file_notice.cpp                                            */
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

TEST_FORCE_LINK(test_large_file_notice)

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/object/undo_redo.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/large_file_notice.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/data_file_styles.h"
#include "editor/themes/editor_scale.h"
#include "editor/themes/editor_theme.h"
#include "scene/gui/button.h"
#include "scene/gui/rich_text_label.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/style_box_flat.h"
#include "scene/scene_string_names.h"
#include "servers/rendering/rendering_server.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For csv, ini, json, toml, xml, yaml.

namespace TestLargeFileNotice {

constexpr int64_t MIB = 1024 * 1024;

// A file of a size whose bytes are never read, and the limit of its format at 4 MiB; both are put back at the end.
struct LargeFile {
	String path;
	String setting;
	Variant old_limit;

	LargeFile(const String &p_name, int64_t p_size) {
		path = TestUtils::get_temp_path(p_name);
		const Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		REQUIRE(file->resize(p_size) == OK);
		setting = EditorDataDocument::get_max_file_size_setting(EditorDataDocument::get_limit_format_of_path(path));
		if (EditorSettings::get_singleton()->has_setting(setting)) {
			old_limit = EditorSettings::get_singleton()->get_setting(setting);
			set_limit(4);
		}
	}
	~LargeFile() {
		if (old_limit.get_type() != Variant::NIL) {
			EditorSettings::get_singleton()->set_setting(setting, old_limit);
		}
		DirAccess::remove_absolute(path);
	}
	void set_limit(int p_megabytes) const { EditorSettings::get_singleton()->set_setting(setting, p_megabytes); }
};

static int open_requests = 0;
static void count_open_request() {
	open_requests++;
}

// The notice in the tree, with its controls.
struct ShownNotice {
	LargeFileNotice *notice = memnew(LargeFileNotice);
	RichTextLabel *text = nullptr;
	Button *dock_button = nullptr;
	Button *text_button = nullptr;

	explicit ShownNotice(const String &p_path) {
		open_requests = 0;
		SceneTree::get_singleton()->get_root()->add_child(notice);
		notice->set_file(p_path, callable_mp_static(&count_open_request));
		text = Object::cast_to<RichTextLabel>(notice->find_children("*", "RichTextLabel", true, false)[0]);
		const TypedArray<Node> buttons = notice->find_children("*", "Button", true, false);
		REQUIRE(buttons.size() == 2);
		dock_button = Object::cast_to<Button>(buttons[0]);
		text_button = Object::cast_to<Button>(buttons[1]);
	}
	~ShownNotice() { memdelete(notice); }
};

#ifdef MODULE_CSV_ENABLED
TEST_CASE("[LargeFileNotice][Editor][SceneTree] REQ-7: a CSV file above its limit shows the notice with its size, limit and setting instead of the text") {
	const LargeFile file("notice_shop_items.csv", 52 * MIB);
	REQUIRE(LargeFileNotice::is_needed(file.path));
	const ShownNotice shown(file.path);
	CHECK(shown.notice->get_state() == LargeFileNotice::STATE_TABLE);
	CHECK(shown.text->get_parsed_text() == "This file is large (52 MiB). It is open in the Tables dock.\nThe limit is 4 MiB: data_files/csv/max_file_size_mb");
	CHECK(shown.dock_button->is_visible_in_tree());
	CHECK(shown.dock_button->get_text() == "Show in Tables dock");
	CHECK(shown.dock_button->get_theme_type_variation() == StringName("FileDataNoticePrimaryButton"));
	CHECK(shown.text_button->is_visible_in_tree());
	CHECK(shown.text_button->get_text() == "Open as text anyway");
	CHECK(shown.text_button->get_theme_type_variation() == StringName("FileDataNoticeButton"));
	CHECK_FALSE(shown.text_button->is_disabled());
	CHECK(open_requests == 0); // Nothing loads by itself.

	// The notice follows the Editor Setting.
	file.set_limit(32);
	shown.notice->refresh();
	CHECK(shown.text->get_parsed_text().contains("The limit is 32 MiB:"));
}
#endif // MODULE_CSV_ENABLED

TEST_CASE("[LargeFileNotice][Editor] REQ-7: only a data file above the limit of its format gets the notice") {
#ifdef MODULE_JSON_ENABLED
	{
		const LargeFile exact("notice_exact.json", 4 * MIB);
		CHECK_FALSE(LargeFileNotice::is_needed(exact.path));
		const LargeFile above("notice_above.json", 4 * MIB + 1);
		CHECK(LargeFileNotice::is_needed(above.path));
		above.set_limit(5);
		CHECK_FALSE(LargeFileNotice::is_needed(above.path));
	}
#endif
	// Text files that are no data files open as today.
	for (const char *name : { "notice_log.txt", "notice_readme.md" }) {
		const LargeFile other(name, 5 * MIB);
		CHECK_FALSE_MESSAGE(LargeFileNotice::is_needed(other.path), name);
	}
	CHECK_FALSE(LargeFileNotice::is_needed(TestUtils::get_temp_path("notice_missing.json")));
	CHECK_FALSE(LargeFileNotice::is_needed("res://scene.tscn::JSON_1"));
	CHECK_FALSE(LargeFileNotice::is_needed(String()));
}

TEST_CASE("[LargeFileNotice][Editor][SceneTree] REQ-11: a YAML, TOML, INI or XML file above its limit opens only as text") {
	const char *endings[] = {
#ifdef MODULE_YAML_ENABLED
		"yaml",
#endif
#ifdef MODULE_TOML_ENABLED
		"toml",
#endif
#ifdef MODULE_INI_ENABLED
		"ini",
#endif
#ifdef MODULE_XML_ENABLED
		"xml",
#endif
		nullptr
	};
	for (const char *ending : endings) {
		if (!ending) {
			break;
		}
		CAPTURE(ending);
		const LargeFile file(String("notice_world.") + ending, 9 * MIB);
		CHECK(LargeFileNotice::is_needed(file.path));
		const ShownNotice shown(file.path);
		CHECK(shown.notice->get_state() == LargeFileNotice::STATE_TEXT_ONLY);
		CHECK(shown.text->get_parsed_text() == vformat("This file is large (9 MiB). It can only be opened as text.\nThe limit is 4 MiB: data_files/%s/max_file_size_mb", ending));
		CHECK_FALSE(shown.dock_button->is_visible());
		CHECK(shown.text_button->is_visible_in_tree());
		CHECK(shown.text_button->get_theme_type_variation() == StringName("FileDataNoticePrimaryButton"));
	}
}

#ifdef MODULE_JSON_ENABLED
TEST_CASE("[LargeFileNotice][Editor][SceneTree] REQ-8: Open as text anyway says that it loads, then asks once for the text") {
	const LargeFile file("notice_world.json", 9 * MIB);
	const ShownNotice shown(file.path);
	shown.text_button->emit_signal(SceneStringName(pressed));
	CHECK(shown.notice->get_state() == LargeFileNotice::STATE_LOADING);
	CHECK(shown.text->get_parsed_text() == "Loading 9 MiB of text. The editor may not react for some seconds.");
	CHECK_FALSE(shown.dock_button->is_visible_in_tree());
	CHECK_FALSE(shown.text_button->is_visible_in_tree());
	shown.notice->refresh();
	CHECK(shown.notice->get_state() == LargeFileNotice::STATE_LOADING);
	MessageQueue::get_singleton()->flush();
	CHECK(open_requests == 0); // Not before the state was drawn.

	RenderingServer::get_singleton()->emit_signal(SNAME("frame_post_draw"));
	MessageQueue::get_singleton()->flush();
	CHECK(open_requests == 1);
	RenderingServer::get_singleton()->emit_signal(SNAME("frame_post_draw"));
	MessageQueue::get_singleton()->flush();
	CHECK(open_requests == 1);
}

TEST_CASE("[LargeFileNotice][Editor][SceneTree] REQ-8: unsaved changes of the Tables dock hold back the text until they are saved") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	const LargeFile file("notice_changed.json", 2 * MIB);
	Ref<JSON> json;
	json.instantiate();
	REQUIRE(json->parse(R"([{"id": 1}])", true) == OK);
	json->set_path_cache(file.path);
	const Ref<EditorDataDocument> document = EditorDataDocument::get_for(json); // Within its limit.
	REQUIRE(document.is_valid());
	document->mark_unsaved();
	file.set_limit(1);

	const ShownNotice shown(file.path);
	CHECK(shown.notice->get_state() == LargeFileNotice::STATE_CHANGED);
	CHECK(shown.text->get_parsed_text() == "Changed in the Tables dock, not saved.\nSave or discard the changes there to open the text.");
	CHECK(shown.dock_button->is_visible_in_tree());
	CHECK(shown.text_button->is_visible_in_tree());
	CHECK(shown.text_button->is_disabled());

	document->mark_saved();
	shown.notice->refresh();
	CHECK(shown.notice->get_state() == LargeFileNotice::STATE_TABLE);
	CHECK_FALSE(shown.text_button->is_disabled());

	// Changed after the notice was shown: the press sees it.
	document->mark_unsaved();
	shown.text_button->emit_signal(SceneStringName(pressed));
	CHECK(shown.notice->get_state() == LargeFileNotice::STATE_CHANGED);

	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}
#endif // MODULE_JSON_ENABLED

TEST_CASE("[LargeFileNotice][Editor] REQ-7: the notice has the colors of the notice bar and the room of the mock-up") {
	EditorThemeManager::ThemeConfiguration config;
	DataFileStyles::Palette palette;
	DataFileStyles::fill_state_colors(palette, config);
	palette.notice_background = Color::html("4a3d1f");
	palette.notice_text = Color::html("ffd98a");
	Ref<EditorTheme> theme;
	theme.instantiate();
	DataFileStyles::populate(theme, config, palette);
	const Ref<StyleBoxFlat> panel = theme->get_stylebox("panel", "FileDataNoticePanel");
	REQUIRE(panel.is_valid());
	CHECK(panel->get_bg_color() == palette.notice_background);
	CHECK(panel->get_margin(SIDE_LEFT) == EDSCALE_RND(14));
	CHECK(panel->get_margin(SIDE_TOP) == EDSCALE_RND(12));
	CHECK(theme->get_color("default_color", "FileDataNoticeText") == palette.notice_text);
	for (const char *button : { "FileDataNoticeButton", "FileDataNoticePrimaryButton" }) {
		CHECK(theme->get_stylebox("normal", button)->get_margin(SIDE_LEFT) == EDSCALE_RND(10));
	}
}

} // namespace TestLargeFileNotice

#endif // TOOLS_ENABLED
