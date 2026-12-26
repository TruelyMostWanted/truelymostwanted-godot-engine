/**************************************************************************/
/*  tile_map_cell_statistics_editor.h                                     */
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

#include "../tile_map_cells.h"
#include "tile_map_cell_statistics.h"

#include "scene/gui/foldable_container.h"

class Button;
class GridContainer;
class HBoxContainer;
class Label;
class OptionButton;
class ProgressBar;
class TextureRect;
class Timer;
class Tree;
class TreeItem;

// The read-only section "Cell Statistics" in the inspector of a TileMapLayer or of a TileMapCells file (#2729).
class EditorTileMapCellStatistics : public FoldableContainer {
	GDCLASS(EditorTileMapCellStatistics, FoldableContainer);

public:
	// One TileSet and the layers of the open scenes that show the cells with it.
	struct ShownWith {
		Ref<TileSet> tile_set;
		Vector<String> layer_names;

		String get_text() const;
	};

private:
	enum Display {
		DISPLAY_PICTURES,
		DISPLAY_NAMES,
	};

	static constexpr uint64_t COUNT_INTERVAL_MSEC = 500;
	static constexpr int MAX_VISIBLE_ROWS = 12;
	static constexpr int PICTURE_SIZE = 32;
	static constexpr int FILLED_MARGIN = 4; // Around the text on the bar.

	struct Picture {
		Ref<Texture2D> texture;
		Rect2 region;
	};

	// What is counted: a layer, or cells that were opened alone.
	ObjectID layer_id;
	Ref<TileMapCells> cells;
	Ref<TileSet> tile_set;
	LocalVector<ShownWith> shown_with;
	ObjectID chosen_tile_set_id;
	Control *header = nullptr;
	Callable select_callback;

	TileMapCellStatistics statistics;
	bool outdated = true;
	uint64_t last_count_msec = 0;
	int count_total = 0;
	Timer *count_timer = nullptr;

	Button *pictures_button = nullptr;
	Button *names_button = nullptr;
	GridContainer *values = nullptr;
	Label *cells_value = nullptr;
	Label *smallest_value = nullptr;
	Label *largest_value = nullptr;
	ProgressBar *filled_bar = nullptr;
	Label *filled_value = nullptr;
	Label *path_exits_value = nullptr;
	OptionButton *shown_with_button = nullptr;
	Tree *tree = nullptr;
	HBoxContainer *hint = nullptr;
	TextureRect *hint_icon = nullptr;
	Label *hint_text = nullptr;

	bool building_list = false;
	HashSet<String> collapsed_keys;
	HashMap<String, Picture> pictures; // By the key of the row.
	HashMap<ObjectID, Ref<Texture2D>> scene_previews; // By the scene.
	Callable preview_request;

	void _add_value(const String &p_name, Control *p_value, const String &p_tooltip = String());
	Label *_add_text_value(const String &p_name);
	void _show_value(Control *p_value, bool p_shown);

	void _watch_cells(const Ref<TileMapCells> &p_cells);
	void _watch_tile_set(const Ref<TileSet> &p_tile_set);
	bool _is_shown() const;
	void _queue_count();
	void _count_if_shown();
	void _count();

	void _update_shown_with();
	void _update_values();
	void _update_list();
	void _update_list_height();
	void _list_resized();
	void _add_tile_row(TreeItem *p_parent, const TileMapCellStatistics::Tile &p_tile, bool p_missing);
	TreeItem *_add_row(TreeItem *p_parent, const String &p_key, const String &p_text, int p_cell_count, bool p_bold, bool p_missing);
	Picture _get_picture(const TileMapCell &p_cell);

	void _draw_picture(TreeItem *p_item, const Rect2 &p_rect);
	void _draw_share(TreeItem *p_item, const Rect2 &p_rect);
	void _scene_preview_done(const String &p_path, const Ref<Texture2D> &p_preview, const Ref<Texture2D> &p_small_preview, ObjectID p_scene_id);
	void _display_pressed(int p_display);
	void _folding_changed(bool p_folded);
	void _shown_with_selected(int p_index);
	void _item_collapsed(TreeItem *p_item);
	bool _can_select_cells() const;
	void _row_clicked(const Vector2 &p_position, MouseButton p_button);
	void _row_activated();

protected:
	void _notification(int p_what);

public:
	void edit_layer(TileMapLayer *p_layer);
	// `p_header` is hidden together with the section inside the unfolded Shared Cells of a layer.
	void edit_cells(const Ref<TileMapCells> &p_cells, Control *p_header);

	// Gets the cells of a clicked row. Only for a layer: with cells that were opened alone nothing is edited.
	void set_select_callback(const Callable &p_callback) { select_callback = p_callback; }
	TypedArray<Vector2i> get_row_cells(const String &p_key) const;

	Ref<Texture2D> get_row_picture(const String &p_key) const;

	// Gets a scene and the callback for its preview, which may be called at once. Unit tests have no EditorResourcePreview.
	void set_preview_request(const Callable &p_request) { preview_request = p_request; }

	int get_count_total() const { return count_total; }

	// `p_scene_roots`: the open scenes, the one in front first.
	static LocalVector<ShownWith> find_shown_with(const Ref<TileMapCells> &p_cells, const Vector<Node *> &p_scene_roots);
	static String format_number(int64_t p_number);
	static String format_share(double p_share);
	static String get_tile_set_name(const Ref<TileSet> &p_tile_set);
	static String get_source_name(const Ref<TileSet> &p_tile_set, int p_source_id);
	static String get_tile_name(const Ref<TileSet> &p_tile_set, const TileMapCell &p_cell);

	EditorTileMapCellStatistics();
};
