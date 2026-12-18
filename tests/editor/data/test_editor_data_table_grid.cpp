/**************************************************************************/
/*  test_editor_data_table_grid.cpp                                       */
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

TEST_FORCE_LINK(test_editor_data_table_grid)

#ifdef TOOLS_ENABLED

#include "core/io/text_file.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/message_queue.h"
#include "core/object/undo_redo.h"
#include "core/string/localization_catalog.h"
#include "editor/data/editor_data_document.h"
#include "editor/data/file_data_tables_dock.h"
#include "editor/gui/editor_data_table_grid.h"
#include "editor/inspector/editor_property_name_processor.h"
#include "editor/themes/data_file_styles.h"
#include "editor/themes/editor_scale.h"
#include "editor/themes/editor_theme.h"
#include "editor/themes/theme_classic.h"
#include "editor/themes/theme_modern.h"
#include "editor/themes/theme_truely.h"
#include "scene/gui/box_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/style_box_flat.h"
#include "servers/subtitle/subtitle.h"
#include "tests/display_server_mock.h"
#include "tests/signal_watcher.h"

#include "modules/modules_enabled.gen.h" // For csv, ini, json, xml.

#ifdef MODULE_CSV_ENABLED
namespace TestEditorDataTableGrid {

// A CSV file with a text; null when the module is off.
static Ref<TextFile> make_csv(const String &p_text) {
	const Ref<TextFile> csv = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate("CSV")));
	if (csv.is_valid()) {
		csv->set_text(p_text);
		REQUIRE(csv->get_error_message().is_empty());
	}
	return csv;
}

static String get_csv_cell(const Ref<TextFile> &p_csv, int p_row, const String &p_column) {
	return Dictionary(Array(p_csv->get("data"))[p_row])[p_column];
}

// name, hp: Archer 40, Knight 55, Mage 30, Rogue 35, Monk 50.
static Ref<FileDataTable> make_table(Ref<TextFile> &r_csv) {
	r_csv = make_csv("name,hp\nArcher,40\nKnight,55\nMage,30\nRogue,35\nMonk,50\n");
	const Vector<FileDataTable::Location> locations = FileDataTable::find(r_csv);
	CHECK_FALSE(locations.is_empty());
	return locations.is_empty() ? Ref<FileDataTable>() : FileDataTable::create(r_csv, locations[0]);
}

static EditorDataTableGrid *make_grid(const Ref<DataTable> &p_table) {
	EditorDataTableGrid *grid = memnew(EditorDataTableGrid);
	grid->set_size(Size2(400, 300));
	grid->set_table(p_table);
	SceneTree::get_singleton()->get_root()->add_child(grid);
	return grid;
}

static EditorDataTableGrid *make_grid(const Ref<FileDataTable> &p_file) {
	EditorDataTableGrid *grid = make_grid(p_file->get_table());
	grid->set_source(p_file);
	return grid;
}

// Exposes the drawn column title.
class TitledEditorDataTableGrid : public EditorDataTableGrid {
public:
	using EditorDataTableGrid::_get_column_title;
};

// The title of a column of the first table of a resource.
static String column_title(const Ref<Resource> &p_resource, const StringName &p_column) {
	const Vector<FileDataTable::Location> locations = FileDataTable::find(p_resource);
	CHECK_FALSE(locations.is_empty());
	if (locations.is_empty()) {
		return String();
	}
	const Ref<FileDataTable> file = FileDataTable::create(p_resource, locations[0]);
	TitledEditorDataTableGrid *grid = memnew(TitledEditorDataTableGrid);
	grid->set_source(file);
	const String title = grid->_get_column_title(file->find_column(p_column));
	memdelete(grid);
	return title;
}

TEST_CASE("[SceneTree][EditorDataTableGrid] Resource tables show the Inspector names as titles, files and catalogs their column names") {
	EditorPropertyNameProcessor *names = EditorPropertyNameProcessor::get_singleton() ? nullptr : memnew(EditorPropertyNameProcessor);
	Ref<Subtitle> subtitle;
	subtitle.instantiate();
	CHECK(column_title(subtitle, "start_time") == "Start Time");
	CHECK(column_title(subtitle, "translation_context") == "Translation Context");

	Ref<TextLocalizationCatalog> catalog;
	catalog.instantiate();
	catalog->set_text("menu.start", "en", "Start");
	CHECK(column_title(catalog, "key") == "key");
	CHECK(column_title(catalog, "en") == "en");
	if (names) {
		memdelete(names);
	}
	const Ref<TextFile> csv = make_csv("display_name,hp\nArcher,40\n");
	CHECK(column_title(csv, "display_name") == "display_name");
}

TEST_CASE("[SceneTree][EditorDataTableGrid] The filter maps the shown rows to the table rows") {
	Ref<TextFile> csv;
	Ref<FileDataTable> table = make_table(csv);
	EditorDataTableGrid *grid = make_grid(table);

	grid->set_filter_text("K"); // Case-insensitive: Knight, Monk.
	CHECK_EQ(grid->get_shown_row_count(), 2);
	CHECK_EQ(grid->get_table_row(0), 1);
	CHECK_EQ(grid->get_table_row(1), 4);
	CHECK_EQ(grid->get_view_row(4), 1);
	CHECK_EQ(grid->get_view_row(0), -1); // Hidden.
	CHECK_FALSE(grid->edit_cell(0, 0));

	grid->set_filter_text("5"); // All columns: 55, 35, 50.
	CHECK_EQ(grid->get_shown_row_count(), 3);
	grid->set_filter("5", 0); // One column: no name contains a 5.
	CHECK_EQ(grid->get_shown_row_count(), 0);
	grid->set_filter("5", 1);
	CHECK_EQ(grid->get_shown_row_count(), 3);

	SUBCASE("Sorting orders the shown rows") {
		grid->set_sort_column(1);
		grid->set_sort_order(DataTable::SORT_ORDER_DESCENDING);
		CHECK_EQ(grid->get_table_row(0), 1); // 55
		CHECK_EQ(grid->get_table_row(1), 4); // 50
		CHECK_EQ(grid->get_table_row(2), 3); // 35
	}

	SUBCASE("Selection and paste use the shown rows") {
		grid->set_select_mode(DataTableGrid::SELECTION_KIND_CELLS);
		grid->select_cell(0, 0); // Hidden: no selection.
		CHECK(grid->get_selected_rows().is_empty());
		grid->select_cell(1, 0);
		DisplayServer::get_singleton()->clipboard_set("Paladin\nBard\nMonk2");
		grid->grab_focus();
		SEND_GUI_KEY_EVENT(Key::V | KeyModifierMask::CMD_OR_CTRL);
		CHECK(table->get_cell(1, 0) == Variant("Paladin"));
		CHECK(table->get_cell(2, 0) == Variant("Mage")); // Hidden rows are skipped.
		CHECK(table->get_cell(3, 0) == Variant("Bard"));
		CHECK(table->get_cell(4, 0) == Variant("Monk2"));
		CHECK_EQ(grid->get_shown_row_count(), 3); // Edited rows stay shown.
	}

	SUBCASE("Clearing shows every row") {
		grid->set_filter_text(String());
		CHECK_EQ(grid->get_shown_row_count(), 5);
		CHECK_EQ(grid->get_view_row(2), 2);
	}

	memdelete(grid);
}

TEST_CASE("[SceneTree][EditorDataTableGrid] Edits and undo in a filtered view hit the table rows") {
	UndoRedo *undo_redo = memnew(UndoRedo);
	EditorDataDocument::test_undo_redo = undo_redo;
	Ref<TextFile> csv;
	Ref<FileDataTable> table = make_table(csv);
	EditorDataTableGrid *grid = make_grid(table);
	grid->set_filter_text("m"); // Mage, Monk.
	REQUIRE_EQ(grid->get_shown_row_count(), 2);

	// The dock edits the table row of the shown row.
	const int row = grid->get_table_row(1);
	CHECK_EQ(row, 4);
	FileDataTablesDock::edit_set_cells(0, table, PackedInt32Array({ row }), PackedInt32Array({ 1 }), Array{ "51" });
	CHECK(get_csv_cell(csv, 4, "hp") == "51");
	CHECK(get_csv_cell(csv, 1, "hp") == "55");

	// A removed row comes back shown, at its place.
	FileDataTablesDock::edit_remove_rows(0, table, PackedInt32Array({ 2 }));
	CHECK_EQ(grid->get_shown_row_count(), 1);
	CHECK_EQ(grid->get_table_row(0), 3);
	CHECK(undo_redo->undo());
	CHECK_EQ(grid->get_shown_row_count(), 2);
	CHECK_EQ(grid->get_table_row(0), 2);
	CHECK(undo_redo->undo());
	CHECK(get_csv_cell(csv, 4, "hp") == "50");

	// Another table starts without a filter.
	Ref<TextFile> other_csv;
	grid->set_source(make_table(other_csv));
	CHECK(grid->get_filter_text().is_empty());
	CHECK_EQ(grid->get_shown_row_count(), 5);

	memdelete(grid);
	EditorDataDocument::test_undo_redo = nullptr;
	memdelete(undo_redo);
}

TEST_CASE("[SceneTree][EditorDataTableGrid] Drops from the FileSystem dock and the Inspector write the path") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("path", Variant::STRING);
	table->add_column("image", Variant::STRING);
	table->get_layout()->get_column("image")->set_kind(DataLayoutColumn::KIND_RESOURCE_PATH);
	table->add_row(Dictionary());
	EditorDataTableGrid *grid = make_grid(table);
	const Point2 path_cell = grid->get_cell_rect(0, 0).get_center();
	const Point2 image_cell = grid->get_cell_rect(0, 1).get_center();

	Dictionary files;
	files["type"] = "files";
	files["files"] = PackedStringArray({ "res://a/b.tres", "res://c.png" });
	CHECK(grid->can_drop_data(path_cell, files));
	grid->drop_data(path_cell, files);
	CHECK(table->get_cell(0, 0) == Variant("res://a/b.tres"));

	files["files"] = PackedStringArray({ "res://c.png" });
	grid->drop_data(image_cell, files);
	CHECK(table->get_cell(0, 1) == Variant("res://c.png"));

	// A resource of the Inspector: its path; an embedded one has none.
	Ref<Resource> saved;
	saved.instantiate();
	saved->set_path("res://saved.tres");
	Dictionary resource;
	resource["type"] = "resource";
	resource["resource"] = saved;
	CHECK(grid->can_drop_data(path_cell, resource));
	grid->drop_data(path_cell, resource);
	CHECK(table->get_cell(0, 0) == Variant("res://saved.tres"));
	Ref<Resource> embedded;
	embedded.instantiate();
	resource["resource"] = embedded;
	CHECK_FALSE(grid->can_drop_data(path_cell, resource));
	saved->set_path(String());
	memdelete(grid);
}

class SceneRootGrid : public EditorDataTableGrid {
public:
	Node *scene_root = nullptr;

protected:
	Node *_get_scene_root() const override { return scene_root; }
};

TEST_CASE("[SceneTree][EditorDataTableGrid] Nodes of the Scene dock write their path or their text") {
	Node *root = memnew(Node);
	root->set_name("Level");
	Node *hud = memnew(Node);
	hud->set_name("Hud");
	root->add_child(hud);
	Label *title = memnew(Label("Hello"));
	title->set_name("Title");
	hud->add_child(title);
	Node *plain = memnew(Node);
	plain->set_name("Plain");
	root->add_child(plain);
	SceneTree::get_singleton()->get_root()->add_child(root);

	Ref<DataTable> table;
	table.instantiate();
	table->add_column("target", Variant::NODE_PATH);
	table->add_column("text", Variant::STRING);
	table->add_column("count", Variant::INT);
	table->add_row(Dictionary());
	SceneRootGrid *grid = memnew(SceneRootGrid);
	grid->scene_root = root;
	grid->set_size(Size2(400, 300));
	grid->set_table(table);
	SceneTree::get_singleton()->get_root()->add_child(grid);
	const Point2 path_cell = grid->get_cell_rect(0, 0).get_center();
	const Point2 text_cell = grid->get_cell_rect(0, 1).get_center();

	auto drag = [](Node *p_node) {
		Dictionary data;
		data["type"] = "nodes";
		data["nodes"] = Array({ p_node->get_path() });
		return data;
	};

	CHECK(grid->can_drop_data(path_cell, drag(title)));
	grid->drop_data(path_cell, drag(title));
	CHECK(table->get_cell(0, 0) == Variant(NodePath("Hud/Title"))); // Relative to the scene root.
	grid->drop_data(text_cell, drag(title));
	CHECK(table->get_cell(0, 1) == Variant("Hello")); // The text property.
	grid->drop_data(text_cell, drag(plain));
	CHECK(table->get_cell(0, 1) == Variant("Plain")); // No text: the path.
	CHECK_FALSE(grid->can_drop_data(grid->get_cell_rect(0, 2).get_center(), drag(title))); // An int column.

	// A node outside of the scene is refused.
	Node *outside = memnew(Node);
	SceneTree::get_singleton()->get_root()->add_child(outside);
	CHECK_FALSE(grid->can_drop_data(path_cell, drag(outside)));
	memdelete(outside);
	memdelete(grid);
	memdelete(root);
}

static void _ignore_row_drop(int p_row, int p_column, const Variant &p_value) {}

TEST_CASE("[SceneTree][EditorDataTableGrid] A node of the Scene dock dropped below the rows asks for a new row") {
	Node *root = memnew(Node);
	root->set_name("Level");
	Node *hud = memnew(Node);
	hud->set_name("Hud");
	root->add_child(hud);
	SceneTree::get_singleton()->get_root()->add_child(root);

	Ref<DataTable> table;
	table.instantiate();
	table->add_column("key", Variant::STRING);
	table->add_column("count", Variant::INT);
	SceneRootGrid *grid = memnew(SceneRootGrid);
	grid->scene_root = root;
	grid->set_size(Size2(400, 300));
	grid->set_table(table);
	SceneTree::get_singleton()->get_root()->add_child(grid);
	grid->connect("row_drop_requested", callable_mp_static(&_ignore_row_drop));
	SIGNAL_WATCH(grid, "row_drop_requested");

	Dictionary data;
	data["type"] = "nodes";
	data["nodes"] = Array({ hud->get_path() });

	// An empty table: the row is requested, the path is relative to the scene root.
	CHECK(grid->can_drop_data(Point2(20, 60), data));
	grid->drop_data(Point2(20, 60), data);
	Array args;
	args.push_back(Array({ 0, 0, "Hud" }));
	SIGNAL_CHECK("row_drop_requested", args);

	// A filled table: below the rows, but a cell that refuses the node adds nothing.
	table->add_row(Dictionary());
	CHECK(grid->can_drop_data(grid->get_cell_rect(0, 0).get_center() + Point2(0, 150), data));
	grid->drop_data(grid->get_cell_rect(0, 0).get_center() + Point2(0, 150), data);
	args.clear();
	args.push_back(Array({ 1, 0, "Hud" }));
	SIGNAL_CHECK("row_drop_requested", args);
	CHECK_FALSE(grid->can_drop_data(grid->get_cell_rect(0, 1).get_center(), data));
	CHECK(table->get_row_count() == 1);

	SIGNAL_UNWATCH(grid, "row_drop_requested");
	memdelete(grid);
	memdelete(root);
}

TEST_CASE("[SceneTree][EditorDataTableGrid] An enum column edits with an OptionButton and stores the value") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("kind", Variant::INT);
	table->get_layout()->get_column("kind")->set_kind(DataLayoutColumn::KIND_ENUM);
	table->get_layout()->get_column("kind")->set_enum_names(String("Speaker:0,Dialogue:1,Narrative:5").split(","));
	Dictionary row;
	row["kind"] = 1;
	table->add_row(row);
	EditorDataTableGrid *grid = make_grid(table);
	CHECK(grid->get_tooltip(grid->get_cell_rect(0, 0).get_center()) == "Dialogue");
	CHECK(grid->edit_cell(0, 0));
	TypedArray<Node> lists = grid->find_children("*", "OptionButton", true, false);
	REQUIRE_EQ(lists.size(), 1);
	OptionButton *list = Object::cast_to<OptionButton>(lists[0]);
	CHECK_EQ(list->get_item_count(), 3);
	CHECK(list->get_item_text(2) == "Narrative");
	list->select(2);
	list->emit_signal(SNAME("item_selected"), 2);
	CHECK_FALSE(grid->is_editing());
	CHECK(table->get_cell(0, 0) == Variant(5));
	memdelete(grid);
}

// The property editor reads the cell while it is created, before the grid counts as editing: it showed "<null>".
TEST_CASE("[SceneTree][EditorDataTableGrid] The cell editor shows the value of the cell") {
	Ref<DataTable> table;
	table.instantiate();
	table->add_column("note", Variant::STRING);
	Dictionary row;
	row["note"] = "Note 5";
	table->add_row(row);
	EditorDataTableGrid *grid = make_grid(table);
	CHECK(grid->edit_cell(0, 0));
	CHECK(grid->get("cell") == Variant("Note 5"));
	TypedArray<Node> lines = grid->find_children("*", "LineEdit", true, false);
	REQUIRE_EQ(lines.size(), 1);
	CHECK(Object::cast_to<LineEdit>(lines[0])->get_text() == "Note 5");
	grid->cancel_cell_edit();
	memdelete(grid);

	Ref<TextFile> csv;
	Ref<FileDataTable> file = make_table(csv);
	grid = make_grid(file);
	CHECK(grid->edit_cell(2, 0));
	lines = grid->find_children("*", "LineEdit", true, false);
	REQUIRE_EQ(lines.size(), 1);
	CHECK(Object::cast_to<LineEdit>(lines[0])->get_text() == "Mage");
	grid->cancel_cell_edit();
	memdelete(grid);
}

TEST_CASE("[SceneTree][EditorDataTableGrid] A reload with fewer rows keeps the cursor on a row") {
	Ref<TextFile> csv;
	Ref<FileDataTable> table = make_table(csv);
	EditorDataTableGrid *grid = make_grid(table);
	grid->set_select_mode(DataTableGrid::SELECTION_KIND_CELLS);
	grid->select_cell(4, 1);
	CHECK_EQ(grid->get_selected_cell(), Vector2i(1, 4));
	// The Script tab parses a shorter text: the table reloads without rows_removed.
	csv->set_text("name,hp\nArcher,40\nKnight,55\n");
	CHECK_EQ(table->get_row_count(), 2);
	CHECK(grid->get_selected_cell().y < table->get_row_count());
	memdelete(grid);
}

TEST_CASE("[Editor][DataFileStyles] The data grid colors an invalid column title with the bad text of the editor theme (#893)") {
	// Modern and Classic take the error color of the editor; Truely sets its own bad text; all go through populate().
	EditorThemeManager::ThemeConfiguration config;
	config.error_color = Color(0.9, 0.1, 0.2);
	DataFileStyles::Palette palette;
	DataFileStyles::fill_state_colors(palette, config);
	CHECK(palette.bad_text == config.error_color);
	Ref<EditorTheme> theme;
	theme.instantiate();
	DataFileStyles::populate(theme, config, palette);
	CHECK(theme->get_color("title_invalid_color", "FileDataGrid") == config.error_color);
	palette.bad_text = Color::html("ffb4b4");
	DataFileStyles::populate(theme, config, palette);
	CHECK(theme->get_color("title_invalid_color", "FileDataGrid") == Color::html("ffb4b4"));
}

TEST_CASE("[Editor][SceneTree][DataFileStyles] The header of the Tables grid and of the attribute table has room above and below the names (#879)") {
	EditorThemeManager::ThemeConfiguration config;
	DataFileStyles::Palette palette;
	Ref<EditorTheme> theme;
	theme.instantiate();
	DataFileStyles::populate(theme, config, palette);
	const Ref<StyleBox> grid_title = theme->get_stylebox("title_button_normal", "FileDataGrid");
	CHECK(grid_title->get_margin(SIDE_TOP) == EDSCALE_RND(2));
	CHECK(grid_title->get_margin(SIDE_BOTTOM) == EDSCALE_RND(2));
	for (const char *title : { "title_button_normal", "title_button_hover", "title_button_pressed" }) {
		// 4 px more than the table of a dialog.
		CHECK(theme->get_stylebox(title, "FileDataAttributeTable")->get_minimum_size().y == theme->get_stylebox(title, "FileDataDialogTable")->get_minimum_size().y + 2 * EDSCALE_RND(2));
	}

	// The grid takes the margins into its header; the rows keep their height.
	DataTableGrid *grid = memnew(DataTableGrid);
	SceneTree::get_singleton()->get_root()->add_child(grid);
	grid->set_table(DataTable::create_from_array(Array{ Dictionary{ { "name", "sword" } } }));
	grid->set_size(Size2(300, 200));
	Ref<StyleBoxFlat> flat;
	flat.instantiate();
	flat->set_content_margin_all(0);
	grid->add_theme_style_override("title_button_normal", flat);
	MessageQueue::get_singleton()->flush();
	const Rect2 before = grid->get_cell_rect(0, 0);
	grid->add_theme_style_override("title_button_normal", grid_title);
	MessageQueue::get_singleton()->flush();
	const Rect2 after = grid->get_cell_rect(0, 0);
	CHECK(after.position.y == before.position.y + 2 * EDSCALE_RND(2));
	CHECK(after.size.y == before.size.y);
	memdelete(grid);
}

TEST_CASE("[Editor][DataFileStyles] Every text of the data docks is readable in every theme, dark and light (#879)") {
	struct Preset {
		const char *name;
		Color base;
		Color accent;
		float contrast;
		bool dark;
	};
	const Preset presets[] = {
		{ "Default", Color(0.161, 0.161, 0.161), Color(0.337, 0.62, 1.0), 0.3, true },
		{ "Godot 3", Color(0.21, 0.24, 0.29), Color(0.44, 0.73, 0.98), 0.3, true },
		{ "Solarized (Dark)", Color(0.03, 0.21, 0.26), Color(0.15, 0.55, 0.82), 0.23, true },
		{ "Light", Color(0.9, 0.9, 0.9), Color(0.18, 0.50, 1.00), -0.06, false },
		{ "Solarized (Light)", Color(0.89, 0.86, 0.79), Color(0.15, 0.55, 0.82), -0.06, false },
	};
	for (const char *style : { "Classic", "Modern", "Truely" }) {
		for (const Preset &preset : presets) {
			const bool truely = String(style) == ThemeTruely::STYLE_NAME;
			if (truely && &preset != presets) {
				break; // One look for every preset.
			}
			EditorThemeManager::ThemeConfiguration config;
			config.style = style;
			config.base_color = preset.base;
			config.accent_color = preset.accent;
			config.contrast = preset.contrast;
			config.dark_theme = preset.dark;
			config.dark_icon_and_font = preset.dark;
			Ref<EditorTheme> theme;
			theme.instantiate();
			DataFileStyles::Palette palette;
			if (truely) {
				palette = ThemeTruely::make_data_file_palette(config);
			} else if (String(style) == "Modern") {
				ThemeModern::populate_shared_styles(theme, config);
				palette = ThemeModern::make_data_file_palette(config);
			} else {
				ThemeClassic::populate_shared_styles(theme, config);
				palette = ThemeClassic::make_data_file_palette(config);
			}
			const struct {
				const char *name;
				Color color;
				float contrast;
			} texts[] = {
				{ "text", palette.text, DataFileStyles::MIN_CONTRAST },
				{ "text_strong", palette.text_strong, DataFileStyles::MIN_CONTRAST },
				{ "text_head", palette.text_head, DataFileStyles::MIN_CONTRAST },
				{ "text_dim", palette.text_dim, DataFileStyles::MIN_CONTRAST },
				{ "number", palette.number, DataFileStyles::MIN_CONTRAST },
				{ "type_name", palette.type_name, DataFileStyles::MIN_CONTRAST },
				{ "text_faint", palette.text_faint, DataFileStyles::MIN_FAINT_CONTRAST },
			};
			for (const auto &text : texts) {
				const float contrast = DataFileStyles::get_lowest_contrast(palette, text.color);
				const String line = vformat("%s, %s: %s %.2f (%s)", style, preset.name, text.name, contrast, text.color.to_html());
				CHECK_MESSAGE(contrast >= text.contrast, line);
			}
		}
	}
}

} // namespace TestEditorDataTableGrid

#endif // MODULE_CSV_ENABLED

#endif // TOOLS_ENABLED
