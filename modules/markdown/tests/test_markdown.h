/**************************************************************************/
/*  test_markdown.h                                                       */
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

#include "../markdown.h"
#include "../markdown_edit.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/os/os.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

#ifdef TOOLS_ENABLED
#include "../editor/markdown_tree_adapter.h"
#endif

namespace TestMarkdown {

static Ref<Markdown> make(const String &p_text) {
	Ref<Markdown> markdown;
	markdown.instantiate();
	markdown->set_text(p_text);
	return markdown;
}

static int count_kind(const Ref<DataTableValidation> &p_validation, DataTableValidation::IssueKind p_kind) {
	int count = 0;
	for (int i = 0; i < p_validation->get_issue_count(); i++) {
		if (p_validation->get_issue_kind(i) == p_kind) {
			count++;
		}
	}
	return count;
}

static int first_line(const Ref<DataTableValidation> &p_validation, DataTableValidation::IssueKind p_kind) {
	for (int i = 0; i < p_validation->get_issue_count(); i++) {
		if (p_validation->get_issue_kind(i) == p_kind) {
			return p_validation->get_issue_line(i);
		}
	}
	return -1;
}

TEST_CASE("[Markdown] Outline of headings, fences and front matter") {
	const Ref<Markdown> markdown = make(
			"---\ntitle: x\n---\n"
			"# A\ntext\n"
			"## B\n```\n# not a heading\n```\n"
			"## C ##\n"
			"# D\n"
			"#hash is no heading\n"
			"####### seven is none\n");
	CHECK(markdown->get_section_count() == 4);
	CHECK(markdown->get_front_matter() == "title: x\n");

	const TypedArray<MarkdownSection> sections = markdown->get_sections();
	REQUIRE(sections.size() == 4);
	const Ref<MarkdownSection> a = sections[0];
	const Ref<MarkdownSection> b = sections[1];
	const Ref<MarkdownSection> c = sections[2];
	const Ref<MarkdownSection> d = sections[3];
	CHECK(a->get_title() == "A");
	CHECK(a->get_level() == 1);
	CHECK(a->get_parent() == -1);
	CHECK(a->get_line_start() == 4);
	CHECK(a->get_line_end() == 10);
	CHECK(a->get_text() == "text\n");
	CHECK(b->get_parent() == 0);
	CHECK(b->get_line_start() == 6);
	CHECK(b->get_line_end() == 9);
	CHECK(b->get_text() == "```\n# not a heading\n```\n");
	CHECK(c->get_title() == "C");
	CHECK(c->get_level() == 2);
	CHECK(d->get_parent() == -1);
	CHECK(d->get_line_end() == 13);

	CHECK(markdown->find_section_at_line(1) == -1);
	CHECK(markdown->find_section_at_line(5) == 0);
	CHECK(markdown->find_section_at_line(8) == 1);
	CHECK(markdown->find_section_at_line(11) == 3);
	PackedStringArray path;
	path.push_back("A");
	path.push_back("C");
	CHECK(markdown->get_section(path)->get_line_start() == 10);
	path.set(1, "X");
	CHECK(markdown->get_section(path).is_null());
}

TEST_CASE("[Markdown] The outline follows the text") {
	const Ref<Markdown> markdown = make("# A\n");
	CHECK(markdown->get_section_count() == 1);
	markdown->set_text("# A\n## B\n");
	CHECK(markdown->get_section_count() == 2);
	markdown->set_text(String());
	CHECK(markdown->get_section_count() == 0);
	CHECK(markdown->get_sections().is_empty());
}

TEST_CASE("[Markdown] Edits change only the lines they touch") {
	SUBCASE("rename keeps everything else") {
		const String text = "# One\n\nintro  \n\n| a | b |\n|---|---|\n| 1 | 2 |\n\n## Two ##\n<!-- keep -->\n";
		const Ref<Markdown> markdown = make(text);
		CHECK(markdown->rename_section(1, "Deux") == OK);
		CHECK(markdown->get_text() == text.replace("Two", "Deux"));
		CHECK(markdown->rename_section(1, "") == ERR_INVALID_PARAMETER);
		CHECK(markdown->rename_section(1, "a\nb") == ERR_INVALID_PARAMETER);
	}
	SUBCASE("set_section_level shifts the subtree") {
		const Ref<Markdown> markdown = make("# A\n## B\n### C\n# D\n");
		CHECK(markdown->set_section_level(0, 2) == OK);
		CHECK(markdown->get_text() == "## A\n### B\n#### C\n# D\n");
		CHECK(markdown->set_section_level(2, 9) == OK); // Clamped to 6.
		CHECK(markdown->get_section_level(2) == 6);
	}
	SUBCASE("move_section reorders") {
		const Ref<Markdown> markdown = make("# A\na\n# B\nb\n# C\nc\n");
		CHECK(markdown->move_section(2, -1, 0) == OK);
		CHECK(markdown->get_text() == "# C\nc\n# A\na\n# B\nb\n");
		CHECK(markdown->move_section(0, -1, 5) == OK);
		CHECK(markdown->get_text() == "# A\na\n# B\nb\n# C\nc\n");
		CHECK(markdown->move_section(0, -1, 0) == OK); // Already there.
		CHECK(markdown->get_text() == "# A\na\n# B\nb\n# C\nc\n");
	}
	SUBCASE("move_section into a parent changes the levels") {
		const Ref<Markdown> markdown = make("# A\na\n# B\nb\n# C\nc\n");
		CHECK(markdown->move_section(2, 0, 0) == OK);
		CHECK(markdown->get_text() == "# A\na\n## C\nc\n# B\nb\n");
		const Ref<Markdown> nested = make("# A\n## A1\n# B\n");
		CHECK(nested->move_section(2, 0, 0) == OK);
		CHECK(nested->get_text() == "# A\n## B\n## A1\n");
	}
	SUBCASE("move_section refuses its own subtree") {
		const Ref<Markdown> markdown = make("# A\n## B\n");
		CHECK(markdown->move_section(0, 1, 0) == ERR_INVALID_PARAMETER);
		CHECK(markdown->move_section(0, 0, 0) == ERR_INVALID_PARAMETER);
		CHECK(markdown->get_text() == "# A\n## B\n");
	}
	SUBCASE("a last line without a line break") {
		const Ref<Markdown> markdown = make("# A\n# B");
		CHECK(markdown->move_section(1, -1, 0) == OK);
		CHECK(markdown->get_text() == "# B\n# A\n");
	}
	SUBCASE("add_section and remove_section") {
		const Ref<Markdown> markdown = make("# A\nbody\n");
		CHECK(markdown->add_section("B") == 1);
		CHECK(markdown->get_text() == "# A\nbody\n# B\n\n");
		CHECK(markdown->add_section("Sub", 0) == 1);
		CHECK(markdown->get_text() == "# A\nbody\n## Sub\n\n# B\n\n");
		CHECK(markdown->remove_section(0) == OK);
		CHECK(markdown->get_text() == "# B\n\n");
	}
	SUBCASE("the line ending of the file stays") {
		const Ref<Markdown> markdown = make("# A\r\ntext\r\n# B\r\n");
		CHECK(markdown->add_section("C") == 2);
		CHECK(markdown->get_text() == "# A\r\ntext\r\n# B\r\n# C\r\n\r\n");
	}
}

TEST_CASE("[Markdown] Edits emit changed") {
	const Ref<Markdown> markdown = make("# A\n");
	Array once;
	once.push_back(Array());
	SIGNAL_WATCH(markdown.ptr(), CoreStringName(changed));
	markdown->rename_section(0, "B");
	SIGNAL_CHECK("changed", once);
	SIGNAL_UNWATCH(markdown.ptr(), CoreStringName(changed));
}

TEST_CASE("[Markdown] validate reports the rules of the concept") {
	const String dir = TestUtils::get_temp_path("markdown_check");
	DirAccess::make_dir_recursive_absolute(dir);
	{
		Ref<FileAccess> file = FileAccess::open(dir.path_join("exists.md"), FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("# Exists\n");
	}
	const Ref<Markdown> markdown = make(
			"# T\n" // 1
			"### Skipped\n" // 2
			"## Dup\n" // 3
			"hard break  \n" // 4: allowed
			"trailing   \n" // 5
			"## Dup\n" // 6
			"| a | b |\n" // 7
			"|---|---|\n" // 8
			"| 1 |\n" // 9
			"| 1 | 2 |\n" // 10
			"[ok](exists.md) and [bad](missing.md)\n" // 11
			"![img](missing.png)\n" // 12
			"[here](#t) [there](#nothing) [web](https://example.com/x)\n" // 13
			"`[code](missing.md)`\n" // 14
			"~~~\n" // 15
			"code  \n" // 16: literal
			"~~~\n" // 17
			"```\n" // 18: never closed
			"x\n");
	markdown->set_file_path(dir.path_join("doc.md"));
	const Ref<DataTableValidation> result = markdown->validate();
	CHECK(count_kind(result, DataTableValidation::ISSUE_KIND_HEADING_LEVEL_SKIPPED) == 1);
	CHECK(first_line(result, DataTableValidation::ISSUE_KIND_HEADING_LEVEL_SKIPPED) == 2);
	CHECK(count_kind(result, DataTableValidation::ISSUE_KIND_HEADING_DUPLICATE) == 1);
	CHECK(first_line(result, DataTableValidation::ISSUE_KIND_HEADING_DUPLICATE) == 6);
	CHECK(count_kind(result, DataTableValidation::ISSUE_KIND_TRAILING_SPACES) == 1);
	CHECK(first_line(result, DataTableValidation::ISSUE_KIND_TRAILING_SPACES) == 5);
	CHECK(count_kind(result, DataTableValidation::ISSUE_KIND_TABLE_COLUMN_COUNT) == 1);
	CHECK(first_line(result, DataTableValidation::ISSUE_KIND_TABLE_COLUMN_COUNT) == 9);
	CHECK(count_kind(result, DataTableValidation::ISSUE_KIND_LINK_BROKEN) == 2);
	CHECK(count_kind(result, DataTableValidation::ISSUE_KIND_IMAGE_BROKEN) == 1);
	CHECK(first_line(result, DataTableValidation::ISSUE_KIND_IMAGE_BROKEN) == 12);
	CHECK(count_kind(result, DataTableValidation::ISSUE_KIND_CODE_FENCE_UNCLOSED) == 1);
	CHECK(first_line(result, DataTableValidation::ISSUE_KIND_CODE_FENCE_UNCLOSED) == 18);
	CHECK(result->get_issue_count() == 8);

	TypedArray<int> disabled;
	disabled.push_back(DataTableValidation::ISSUE_KIND_LINK_BROKEN);
	disabled.push_back(DataTableValidation::ISSUE_KIND_IMAGE_BROKEN);
	CHECK(markdown->validate(Ref<DataTableValidationOptions>(), disabled)->get_issue_count() == 5);

	Ref<DataTableValidationOptions> options;
	options.instantiate();
	options->set_stop_on_first(true);
	const Ref<DataTableValidation> first = markdown->validate(options);
	CHECK(first->get_issue_count() == 1);
	CHECK(first->get_issue_line(0) == 2);

	CHECK(make("# A\n## B\ntext\n")->validate()->is_valid());
	DirAccess::remove_absolute(dir.path_join("exists.md"));
	DirAccess::remove_absolute(dir);
}

TEST_CASE("[Markdown] to_bbcode maps the blocks and escapes brackets") {
	const Ref<Markdown> markdown = make(
			"# Title\n\n"
			"Some **bold** and *it* and ~~gone~~ and `code[1]` [link](a.md) [^1] <b>html</b>.\n\n"
			"- one\n- two\n\n"
			"1. first\n2. second\n\n"
			"> quote\n\n"
			"| a | b |\n|---|---|\n| 1 | 2 |\n\n"
			"---\n\n"
			"```\n[x]\n```\n"
			"A [bracket] stays.\n");
	const String bbcode = markdown->to_bbcode(20);
	CHECK(bbcode.contains("[font_size=40][b]Title[/b][/font_size]"));
	CHECK(bbcode.contains("[b]bold[/b]"));
	CHECK(bbcode.contains("[i]it[/i]"));
	CHECK(bbcode.contains("[s]gone[/s]"));
	CHECK(bbcode.contains("[code][otf=liga=0,calt=0,dlig=0]code[lb]1[rb][/otf][/code]"));
	CHECK(bbcode.contains("[url=a.md]link[/url]"));
	CHECK(bbcode.contains("html."));
	CHECK_FALSE(bbcode.contains("<b>"));
	CHECK_FALSE(bbcode.contains("[^1]"));
	CHECK(bbcode.contains("[ul]one\ntwo[/ul]"));
	CHECK(bbcode.contains("[ol type=1]first\nsecond[/ol]"));
	CHECK(bbcode.contains("[indent][color=#9aa0a6]quote[/color][/indent]"));
	CHECK(bbcode.contains("[table=2][cell][b]a[/b][/cell][cell][b]b[/b][/cell][cell]1[/cell][cell]2[/cell][/table]"));
	CHECK(bbcode.contains("[hr]"));
	CHECK(bbcode.contains("[code][otf=liga=0,calt=0,dlig=0][lb]x[rb][/otf][/code]"));
	CHECK(bbcode.contains("A [lb]bracket[rb] stays."));
	CHECK(make("")->to_bbcode().is_empty());
}

TEST_CASE("[Markdown] to_bbcode resolves images and keeps headings after a table") {
	Ref<Markdown> markdown = make("# A\n| a | b |\n|---|---|\n# B | x\n![logo](img/logo.png) ![web](https://example.com/a.png)\n## C\n");
	String bbcode = markdown->to_bbcode(10);
	CHECK(bbcode.contains("[font_size=16][b]C[/b][/font_size]"));
	CHECK(bbcode.contains("logo"));
	CHECK_FALSE(bbcode.contains("[img]"));
	CHECK(bbcode.contains("[url=https://example.com/a.png]web[/url]"));
	// A missing file stays the alt text (an [img] of it would be an error in the RichTextLabel); an existing one is an [img].
	markdown->set_path_cache("res://docs/guide.md");
	bbcode = markdown->to_bbcode(10);
	CHECK_FALSE(bbcode.contains("[img]"));
	CHECK(bbcode.contains("logo"));

	const String dir = TestUtils::get_temp_path("markdown_images");
	DirAccess::make_dir_recursive_absolute(dir);
	{
		Ref<FileAccess> file = FileAccess::open(dir.path_join("here.png"), FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string("x");
	}
	markdown = make("![here](here.png) ![gone](gone.png)\n");
	markdown->set_path_cache(dir.path_join("guide.md"));
	bbcode = markdown->to_bbcode(10);
	CHECK(bbcode.contains("[img]" + dir.path_join("here.png") + "[/img]"));
	CHECK(bbcode.contains(" gone"));
	CHECK_FALSE(bbcode.contains("gone.png"));
	DirAccess::remove_absolute(dir.path_join("here.png"));
	DirAccess::remove_absolute(dir);
}

TEST_CASE("[Markdown] to_bbcode keeps the dashes of an option in code together") {
	const String bbcode = make("Run `godot --editor` now.\n\n```\ngodot --headless\n```\n")->to_bbcode(10);
	CHECK_FALSE(bbcode.contains(String::chr(0x2060)));
	CHECK(bbcode.contains("[code][otf=liga=0,calt=0,dlig=0]godot --editor[/otf][/code]"));
	CHECK(bbcode.contains("[code][otf=liga=0,calt=0,dlig=0]godot --headless[/otf][/code]"));
}

TEST_CASE("[Markdown] Loader and saver take .md only") {
	const String path = TestUtils::get_temp_path("markdown_file.md");
	const String text = "# Guide\r\n\r\ntext  \r\n## Part\r\n";
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_string(text);
	}
	const Ref<Markdown> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_text() == text);
	CHECK(loaded->get_section_count() == 2);

	const String copy = TestUtils::get_temp_path("markdown_copy.md");
	CHECK(ResourceSaver::save(loaded, copy) == OK);
	CHECK(FileAccess::get_file_as_string(copy) == text);
	ERR_PRINT_OFF;
	CHECK(ResourceSaver::save(loaded, TestUtils::get_temp_path("markdown_copy.tres")) == ERR_FILE_UNRECOGNIZED);
	ERR_PRINT_ON;
	CHECK(ResourceLoader::get_resource_type(path) == "Markdown");
	DirAccess::remove_absolute(path);
	DirAccess::remove_absolute(copy);
}

TEST_CASE("[Markdown] Subclasses of Markdown keep working") {
	CHECK(ClassDB::is_parent_class("Markdown", "TextFile"));
	CHECK(ClassDB::can_instantiate("Markdown"));
	CHECK(ClassDB::is_parent_class("MarkdownEdit", "CodeEdit"));
}

TEST_CASE("[SceneTree][Markdown] MarkdownEdit marks the lines of the checks") {
	MarkdownEdit *edit = memnew(MarkdownEdit);
	Array once;
	once.push_back(Array());
	SIGNAL_WATCH(edit, "outline_changed");
	edit->set_text("# A\n### B\ntext   \n");
	CHECK(edit->get_validation()->get_issue_count() == 2);
	CHECK(edit->get_line_gutter_text(1, edit->get_gutter_count() - 1) == "!");
	CHECK(edit->get_line_gutter_text(2, edit->get_gutter_count() - 1) == "!");
	CHECK(edit->get_line_gutter_text(0, edit->get_gutter_count() - 1).is_empty());
	CHECK(edit->get_sections().size() == 2);
	SIGNAL_CHECK("outline_changed", once);

	Ref<Markdown> markdown = make("# X\n");
	edit->set_markdown(markdown);
	CHECK(edit->get_text() == "# X\n");
	markdown->set_text("# Y\n## Z\n");
	CHECK(edit->get_text() == "# Y\n## Z\n");
	edit->set_text("# Q\n");
	edit->check_now();
	CHECK(edit->get_markdown()->get_text() == "# Q\n");
	CHECK(edit->get_validation()->is_valid());

	edit->set_live_checks(false);
	edit->set_text("# A\n### B\n");
	CHECK(edit->get_line_gutter_text(1, edit->get_gutter_count() - 1).is_empty());
	SIGNAL_UNWATCH(edit, "outline_changed");
	memdelete(edit);
}

TEST_CASE("[Markdown] Measurements of a 1 MB file") {
	// About 117 bytes per section: 9000 sections are about 1 MB.
	const int sections = 9000;
	String text;
	for (int i = 0; i < sections; i++) {
		text += vformat("## Section %d\n\nSome text with **bold**, *italic* and `code` in a line of the paragraph %d.\n- item one\n- item two\n\n", i, i);
	}
	const int64_t bytes = text.utf8().length();
	const Ref<Markdown> markdown = make(text);
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const int count = markdown->get_section_count();
	const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
	const Ref<DataTableValidation> result = markdown->validate();
	const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
	const String bbcode = markdown->to_bbcode();
	const uint64_t t3 = OS::get_singleton()->get_ticks_usec();
	CHECK(count == sections);
	CHECK(bytes >= 1000000);
	CHECK(result->get_issue_count() == 0);
	CHECK(!bbcode.is_empty());
	MESSAGE(vformat("Markdown %d bytes, %d lines: sections %.1f ms, validate %.1f ms, to_bbcode %.1f ms", bytes, text.count("\n") + 1, (t1 - t0) / 1000.0, (t2 - t1) / 1000.0, (t3 - t2) / 1000.0));
	const uint64_t moved_from = OS::get_singleton()->get_ticks_usec();
	CHECK(markdown->move_section(sections - 1, -1, 0) == OK);
	MESSAGE(vformat("move_section %.1f ms", (OS::get_singleton()->get_ticks_usec() - moved_from) / 1000.0));
}

#ifdef TOOLS_ENABLED
TEST_CASE("[Markdown][Editor] MarkdownTreeAdapter edits the sections") {
	const Ref<Markdown> markdown = make("# A\nbody\n## A1\n## A1\n# B\n");
	Ref<DataTreeAdapter> adapter = DataTreeAdapter::create_for(markdown);
	REQUIRE(adapter.is_valid());
	CHECK(adapter->get_child_count(PackedStringArray()) == 2);

	LocalVector<DataTreeAdapter::Entry> entries;
	PackedStringArray path;
	path.push_back("A");
	adapter->get_children(path, 0, -1, entries);
	REQUIRE(entries.size() == 2);
	CHECK(entries[0].segment == "A1");
	CHECK(entries[1].segment == "A1 (2)");
	CHECK(entries[1].key == "A1");
	CHECK(entries[0].kind == DataTreeAdapter::NODE_KIND_NAMED);
	CHECK(adapter->format_path(path) == "A");

	path.push_back("A1 (2)");
	CHECK(adapter->rename(path, "Second") == OK);
	CHECK(markdown->get_text() == "# A\nbody\n## A1\n## Second\n# B\n");
	path.set(1, "Second");
	CHECK(adapter->move(path, 0) == OK);
	CHECK(markdown->get_text() == "# A\nbody\n## Second\n## A1\n# B\n");
	CHECK(adapter->remove(path) == OK);
	CHECK(markdown->get_text() == "# A\nbody\n## A1\n# B\n");
	PackedStringArray parent;
	parent.push_back("B");
	CHECK(adapter->add_container(parent, "New", DataTreeAdapter::NODE_KIND_NAMED) == OK);
	CHECK(markdown->get_text() == "# A\nbody\n## A1\n# B\n## New\n\n");
	path.set(1, "Missing");
	CHECK(adapter->rename(path, "X") == ERR_DOES_NOT_EXIST);
	CHECK(adapter->set_value(parent, 1) == ERR_UNAVAILABLE);
}
#endif // TOOLS_ENABLED

} // namespace TestMarkdown
