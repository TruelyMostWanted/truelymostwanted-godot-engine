/**************************************************************************/
/*  tile_map_cell_statistics_editor.cpp                                   */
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

#include "tile_map_cell_statistics_editor.h"

#include "tiles_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/inspector/editor_resource_preview.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/option_button.h"
#include "scene/gui/progress_bar.h"
#include "scene/gui/texture_rect.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/placeholder_textures.h"
#include "scene/resources/style_box_flat.h"

static constexpr float DIMMED_ALPHA = 0.7f; // The names of the values and the hint.

// What a row is about, also after the list was built again.
static String _get_source_key(int p_source_id) {
	return vformat("source %d", p_source_id);
}

static String _get_tile_key(const TileMapCell &p_cell) {
	return vformat("tile %d %d %d %d", p_cell.source_id, p_cell.coord_x, p_cell.coord_y, p_cell.alternative_tile);
}

String EditorTileMapCellStatistics::ShownWith::get_text() const {
	return vformat("%s (%s)", get_tile_set_name(tile_set), String(", ").join(layer_names));
}

String EditorTileMapCellStatistics::format_number(int64_t p_number) {
	String digits = itos(Math::abs(p_number));
	for (int i = digits.length() - 3; i > 0; i -= 3) {
		digits = digits.insert(i, ",");
	}
	return p_number < 0 ? "-" + digits : digits;
}

String EditorTileMapCellStatistics::format_share(double p_share) {
	if (p_share > 0.0 && p_share < 0.0005) {
		return "< 0.1 %";
	}
	return vformat("%.1f %%", p_share * 100.0);
}

String EditorTileMapCellStatistics::get_tile_set_name(const Ref<TileSet> &p_tile_set) {
	if (p_tile_set.is_null()) {
		return String();
	}
	if (p_tile_set->get_path().is_resource_file()) {
		return p_tile_set->get_path().get_file();
	}
	return p_tile_set->get_name().is_empty() ? String("TileSet") : p_tile_set->get_name();
}

String EditorTileMapCellStatistics::get_source_name(const Ref<TileSet> &p_tile_set, int p_source_id) {
	if (p_tile_set.is_null() || !p_tile_set->has_source(p_source_id)) {
		return vformat(TTR("Source %d"), p_source_id);
	}
	// The names of the source list in the TileMap editor.
	const Ref<TileSetSource> source = p_tile_set->get_source(p_source_id);
	String source_name = source->get_name();
	const Ref<TileSetAtlasSource> atlas_source = source;
	if (source_name.is_empty() && atlas_source.is_valid()) {
		if (atlas_source->get_texture().is_null()) {
			return vformat(TTR("No Texture Atlas Source (ID: %d)"), p_source_id);
		}
		source_name = atlas_source->get_texture()->get_path().get_file();
	}
	if (source_name.is_empty()) {
		const Ref<TileSetScenesCollectionSource> scenes_source = source;
		return vformat(scenes_source.is_valid() ? TTR("Scene Collection Source (ID: %d)") : TTR("Unknown Type Source (ID: %d)"), p_source_id);
	}
	return vformat("%s (ID: %d)", source_name, p_source_id);
}

String EditorTileMapCellStatistics::get_tile_name(const Ref<TileSet> &p_tile_set, const TileMapCell &p_cell) {
	if (p_tile_set.is_valid() && p_tile_set->has_source(p_cell.source_id)) {
		const Ref<TileSetScenesCollectionSource> scenes_source = p_tile_set->get_source(p_cell.source_id);
		if (scenes_source.is_valid() && scenes_source->has_scene_tile_id(p_cell.alternative_tile)) {
			const Ref<PackedScene> scene = scenes_source->get_scene_tile_scene(p_cell.alternative_tile);
			return scene.is_valid() ? scene->get_path().get_file() : TTR("Tile with Invalid Scene");
		}
	}
	const String coords = vformat("(%d, %d)", p_cell.coord_x, p_cell.coord_y);
	return p_cell.alternative_tile == 0 ? coords : vformat(TTR("%s, alternative %d"), coords, p_cell.alternative_tile);
}

LocalVector<EditorTileMapCellStatistics::ShownWith> EditorTileMapCellStatistics::find_shown_with(const Ref<TileMapCells> &p_cells, const Vector<Node *> &p_scene_roots) {
	struct FoundLayer {
		const TileMapLayer *layer = nullptr;
		Vector<int> position; // The index of the scene, then the indices of the nodes from its root down to the layer.

		bool operator<(const FoundLayer &p_other) const {
			const int shared_size = MIN(position.size(), p_other.position.size());
			for (int i = 0; i < shared_size; i++) {
				if (position[i] != p_other.position[i]) {
					return position[i] < p_other.position[i];
				}
			}
			return position.size() < p_other.position.size();
		}
	};

	LocalVector<FoundLayer> found_layers;
	for (const ObjectID &id : p_cells->get_layers()) {
		FoundLayer found;
		found.layer = ObjectDB::get_instance<TileMapLayer>(id);
		if (!found.layer || found.layer->get_tile_set().is_null()) {
			continue;
		}
		const Node *node = found.layer;
		int scene_index = p_scene_roots.find(const_cast<Node *>(node));
		while (node && scene_index == -1) {
			found.position.push_back(node->get_index());
			node = node->get_parent();
			scene_index = p_scene_roots.find(const_cast<Node *>(node));
		}
		if (!node) {
			continue; // Not in an open scene.
		}
		found.position.push_back(scene_index);
		found.position.reverse();
		found_layers.push_back(found);
	}
	found_layers.sort();

	LocalVector<ShownWith> result;
	for (const FoundLayer &found : found_layers) {
		const Ref<TileSet> layer_tile_set = found.layer->get_tile_set();
		ShownWith *entry = nullptr;
		for (ShownWith &E : result) {
			if (E.tile_set == layer_tile_set) {
				entry = &E;
				break;
			}
		}
		if (!entry) {
			ShownWith new_entry;
			new_entry.tile_set = layer_tile_set;
			result.push_back(new_entry);
			entry = &result[result.size() - 1];
		}
		entry->layer_names.push_back(found.layer->get_name());
	}
	return result;
}

void EditorTileMapCellStatistics::_watch_cells(const Ref<TileMapCells> &p_cells) {
	if (cells == p_cells) {
		return;
	}
	const Callable queue_count = callable_mp(this, &EditorTileMapCellStatistics::_queue_count);
	if (cells.is_valid()) {
		cells->disconnect_changed(queue_count);
	}
	cells = p_cells;
	if (cells.is_valid()) {
		cells->connect_changed(queue_count);
	}
}

void EditorTileMapCellStatistics::_watch_tile_set(const Ref<TileSet> &p_tile_set) {
	if (tile_set == p_tile_set) {
		return;
	}
	const Callable queue_count = callable_mp(this, &EditorTileMapCellStatistics::_queue_count);
	if (tile_set.is_valid()) {
		tile_set->disconnect_changed(queue_count);
	}
	tile_set = p_tile_set;
	if (tile_set.is_valid()) {
		tile_set->connect_changed(queue_count);
	}
}

bool EditorTileMapCellStatistics::_is_shown() const {
	// The hint is the last child: once it is in the tree, all are.
	return !is_folded() && hint->is_inside_tree() && is_visible_in_tree();
}

void EditorTileMapCellStatistics::_queue_count() {
	outdated = true;
	if (!_is_shown() || !count_timer->is_stopped()) {
		return;
	}
	const uint64_t elapsed = count_total == 0 ? COUNT_INTERVAL_MSEC : OS::get_singleton()->get_ticks_msec() - last_count_msec;
	// At least a moment, so that the changes of one action are counted together.
	count_timer->start(elapsed + 50 < COUNT_INTERVAL_MSEC ? (COUNT_INTERVAL_MSEC - elapsed) / 1000.0 : 0.05);
}

void EditorTileMapCellStatistics::_count_if_shown() {
	if (!outdated || !_is_shown()) {
		return;
	}
	if (count_total > 0 && OS::get_singleton()->get_ticks_msec() - last_count_msec < COUNT_INTERVAL_MSEC) {
		_queue_count();
	} else {
		_count();
	}
}

void EditorTileMapCellStatistics::_count() {
	count_timer->stop();
	if (!_is_shown()) {
		return; // Stays outdated until it is shown again.
	}

	if (layer_id.is_valid()) {
		const TileMapLayer *layer = ObjectDB::get_instance<TileMapLayer>(layer_id);
		if (!layer) {
			return;
		}
		_watch_cells(layer->get_shared_cells());
		_watch_tile_set(layer->get_tile_set());
		statistics = TileMapCellStatistics::count_layer(layer, _can_select_cells());
	} else {
		_update_shown_with();
		statistics = TileMapCellStatistics::count_cells(cells, tile_set);
	}
	outdated = false;
	last_count_msec = OS::get_singleton()->get_ticks_msec();
	count_total++;

	_update_values();
	_update_list();
}

void EditorTileMapCellStatistics::_update_shown_with() {
	Vector<Node *> scene_roots;
	if (EditorNode::get_singleton()) { // Not in unit tests.
		EditorData &editor_data = EditorNode::get_editor_data();
		const int current = editor_data.get_edited_scene();
		if (current >= 0 && editor_data.get_edited_scene_root(current)) {
			scene_roots.push_back(editor_data.get_edited_scene_root(current));
		}
		for (int i = 0; i < editor_data.get_edited_scene_count(); i++) {
			Node *root = editor_data.get_edited_scene_root(i);
			if (i != current && root) {
				scene_roots.push_back(root);
			}
		}
	}
	shown_with = find_shown_with(cells, scene_roots);

	int selected = 0;
	for (uint32_t i = 0; i < shown_with.size(); i++) {
		if (shown_with[i].tile_set->get_instance_id() == chosen_tile_set_id) {
			selected = i;
		}
	}
	bool same_items = shown_with_button->get_item_count() == int(shown_with.size());
	for (uint32_t i = 0; same_items && i < shown_with.size(); i++) {
		same_items = shown_with_button->get_item_text(i) == shown_with[i].get_text();
	}
	if (!same_items) {
		shown_with_button->clear();
		for (const ShownWith &entry : shown_with) {
			shown_with_button->add_item(entry.get_text());
		}
	}
	if (shown_with.is_empty()) {
		_watch_tile_set(Ref<TileSet>());
	} else {
		shown_with_button->select(selected);
		_watch_tile_set(shown_with[selected].tile_set);
	}
}

void EditorTileMapCellStatistics::_update_values() {
	const bool has_cells = statistics.cell_count > 0;
	const Rect2i &rect = statistics.used_rect;
	const Vector2i largest = rect.get_end() - Vector2i(1, 1);

	cells_value->set_text(format_number(statistics.cell_count));
	smallest_value->set_text(vformat("(%d, %d)", rect.position.x, rect.position.y));
	largest_value->set_text(vformat("(%d, %d)", largest.x, largest.y));
	filled_bar->set_value(statistics.get_filled_share());
	filled_value->set_text(vformat(TTR("%s of %s x %s"), format_share(statistics.get_filled_share()), format_number(rect.size.x), format_number(rect.size.y)));
	filled_bar->set_custom_minimum_size(filled_value->get_combined_minimum_size() + Size2(2, 2) * FILLED_MARGIN * EDSCALE);
	path_exits_value->set_text(vformat(TTRN("%s cell", "%s cells", statistics.path_exit_count), format_number(statistics.path_exit_count)));

	_show_value(smallest_value, has_cells);
	_show_value(largest_value, has_cells);
	_show_value(filled_bar, has_cells);
	_show_value(path_exits_value, statistics.path_exit_count > 0);
	_show_value(shown_with_button, has_cells && !shown_with.is_empty());
	tree->set_visible(has_cells);

	const bool can_switch = has_cells && tile_set.is_valid();
	pictures_button->set_disabled(!can_switch);
	names_button->set_disabled(!can_switch);

	if (!has_cells) {
		hint_text->set_text(TTR("No painted cells."));
	} else if (layer_id.is_null() && tile_set.is_null()) {
		hint_text->set_text(TTR("No open scene shows these cells. Open one to see pictures and names."));
	} else {
		hint_text->set_text(String());
	}
	hint->set_visible(!hint_text->get_text().is_empty());
}

EditorTileMapCellStatistics::Picture EditorTileMapCellStatistics::_get_picture(const TileMapCell &p_cell) {
	Picture picture;
	const Ref<TileSetSource> source = tile_set->get_source(p_cell.source_id);
	const Ref<TileSetAtlasSource> atlas_source = source;
	if (atlas_source.is_valid()) {
		picture.texture = atlas_source->get_texture();
		picture.region = atlas_source->get_tile_texture_region(p_cell.get_atlas_coords());
		return picture;
	}

	const Ref<TileSetScenesCollectionSource> scenes_source = source;
	const Ref<PackedScene> scene = scenes_source.is_valid() ? scenes_source->get_scene_tile_scene(p_cell.alternative_tile) : Ref<PackedScene>();
	if (scene.is_valid()) {
		const ObjectID scene_id = scene->get_instance_id();
		if (!scene_previews.has(scene_id)) {
			scene_previews.insert(scene_id, Ref<Texture2D>());
			// A cached preview calls back at once, before the next line that reads it.
			const Callable preview_done = callable_mp(this, &EditorTileMapCellStatistics::_scene_preview_done).bind(scene_id);
			if (preview_request.is_valid()) {
				preview_request.call(scene, preview_done);
			} else if (EditorResourcePreview::get_singleton()) {
				EditorResourcePreview::get_singleton()->queue_edited_resource_preview(scene, preview_done);
			}
		}
		picture.texture = scene_previews[scene_id];
	}
	if (picture.texture.is_null()) {
		picture.texture = get_editor_theme_icon(SNAME("PackedScene"));
	}
	picture.region = Rect2(Point2(), picture.texture->get_size());
	return picture;
}

TreeItem *EditorTileMapCellStatistics::_add_row(TreeItem *p_parent, const String &p_key, const String &p_text, int p_cell_count, bool p_bold, bool p_missing) {
	const double share = statistics.get_share(p_cell_count);
	TreeItem *item = tree->create_item(p_parent);
	item->set_metadata(0, p_key);
	item->set_text(0, p_text);
	item->set_text_overrun_behavior(0, TextServer::OVERRUN_TRIM_ELLIPSIS_FORCE); // Without FORCE a short name is cut without "...".
	item->set_text(1, format_number(p_cell_count));
	item->set_text_overrun_behavior(1, TextServer::OVERRUN_NO_TRIMMING); // Trimmed text does not count for the width of its column.
	item->set_text_alignment(1, HORIZONTAL_ALIGNMENT_RIGHT);
	item->set_cell_mode(2, TreeItem::CELL_MODE_CUSTOM);
	item->set_custom_draw_callback(2, callable_mp(this, &EditorTileMapCellStatistics::_draw_share));
	item->set_metadata(2, share);
	item->set_text(2, format_share(share));
	item->set_text_overrun_behavior(2, TextServer::OVERRUN_NO_TRIMMING);
	item->set_text_alignment(2, HORIZONTAL_ALIGNMENT_RIGHT);

	const Color warning_color = get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
	const Ref<Font> bold_font = get_theme_font(SNAME("bold"), EditorStringName(EditorFonts));
	for (int i = 0; i < tree->get_columns(); i++) {
		if (p_bold) {
			item->set_custom_font(i, bold_font);
		}
		if (p_missing) {
			item->set_custom_color(i, warning_color);
		}
	}
	return item;
}

void EditorTileMapCellStatistics::_add_tile_row(TreeItem *p_parent, const TileMapCellStatistics::Tile &p_tile, bool p_missing) {
	const TileMapCell &cell = p_tile.cell;
	const String key = _get_tile_key(cell);
	const String source_name = get_source_name(p_missing ? Ref<TileSet>() : tile_set, cell.source_id);
	const String tile_name = get_tile_name(p_missing ? Ref<TileSet>() : tile_set, cell);

	Picture picture;
	if (!p_missing && tile_set.is_valid() && pictures_button->is_pressed()) {
		picture = _get_picture(cell);
	}

	TreeItem *item = _add_row(p_parent, key, p_missing ? source_name + ", " + tile_name : tile_name, p_tile.cell_count, false, p_missing);
	if (picture.texture.is_valid()) {
		pictures.insert(key, picture);
		// Tree only makes icons smaller, but the tiles of a 16 px atlas have to grow. So an invisible icon keeps the
		// room, and _draw_picture() fills it.
		Ref<PlaceholderTexture2D> room;
		room.instantiate();
		room->set_size(Size2(PICTURE_SIZE, PICTURE_SIZE) * EDSCALE);
		item->set_cell_mode(0, TreeItem::CELL_MODE_CUSTOM);
		item->set_custom_draw_callback(0, callable_mp(this, &EditorTileMapCellStatistics::_draw_picture));
		item->set_icon(0, room);
		item->set_icon_modulate(0, Color(1, 1, 1, 0));
		const Ref<TileSetAtlasSource> atlas_source = tile_set->get_source(cell.source_id);
		const bool is_alternative = atlas_source.is_valid() && cell.alternative_tile != 0;
		item->set_text(0, is_alternative ? vformat(TTR("alternative %d"), cell.alternative_tile) : String());
		item->set_description(0, tile_name);
	}

	String tooltip = vformat(TTR("%s, tile %s"), source_name, tile_name) + "\n" +
			vformat(TTRN("%s cell, %s", "%s cells, %s", p_tile.cell_count), format_number(p_tile.cell_count), format_share(statistics.get_share(p_tile.cell_count)));
	if (_can_select_cells()) {
		tooltip += "\n" + TTR("Click to select these cells in the map.");
	}
	for (int i = 0; i < tree->get_columns(); i++) {
		item->set_tooltip_text(i, tooltip);
	}
}

void EditorTileMapCellStatistics::_update_list() {
	building_list = true;
	const TreeItem *old_selected = tree->get_selected();
	const String selected_key = old_selected ? String(old_selected->get_metadata(0)) : String();

	tree->clear();
	pictures.clear();
	tree->set_column_title(0, TTR("Tile"));
	tree->set_column_title(1, TTR("Cells"));
	tree->set_column_title(2, TTR("Share"));
	TreeItem *root = tree->create_item();

	if (!statistics.missing.is_empty()) {
		const String tile_set_name = get_tile_set_name(tile_set);
		TreeItem *group = _add_row(root, "missing", vformat(TTR("Not in %s"), tile_set_name), statistics.missing_cell_count, true, true);
		group->set_icon(0, get_editor_theme_icon(SNAME("StatusWarning")));
		const String tooltip = vformat(TTRN("%s cell uses a tile that %s does not have. It is saved, but the layer shows nothing there.", "%s cells use a tile that %s does not have. They are saved, but the layer shows nothing there.", statistics.missing_cell_count), format_number(statistics.missing_cell_count), tile_set_name);
		for (int i = 0; i < tree->get_columns(); i++) {
			group->set_tooltip_text(i, tooltip);
		}
		for (const TileMapCellStatistics::Tile &tile : statistics.missing) {
			_add_tile_row(group, tile, true);
		}
	}
	for (const TileMapCellStatistics::Source &source : statistics.sources) {
		const String source_name = get_source_name(tile_set, source.source_id);
		TreeItem *group = _add_row(root, _get_source_key(source.source_id), source_name, source.cell_count, true, false);
		group->set_icon(0, get_editor_theme_icon(SNAME("TileSet")));
		String tooltip = source_name + "\n" +
				vformat(TTRN("%s cell, %s", "%s cells, %s", source.cell_count), format_number(source.cell_count), format_share(statistics.get_share(source.cell_count)));
		if (_can_select_cells()) {
			tooltip += "\n" + TTR("Click to select these cells in the map.");
		}
		for (int i = 0; i < tree->get_columns(); i++) {
			group->set_tooltip_text(i, tooltip);
		}
		for (const TileMapCellStatistics::Tile &tile : source.tiles) {
			_add_tile_row(group, tile, false);
		}
	}

	for (TreeItem *item = root->get_first_child(); item; item = item->get_next_in_tree()) {
		const String key = item->get_metadata(0);
		if (!selected_key.is_empty() && key == selected_key) {
			item->select(0);
		}
		if (collapsed_keys.has(key)) {
			item->set_collapsed(true);
		}
	}
	building_list = false;
	_update_list_height();
}

void EditorTileMapCellStatistics::_update_list_height() {
	int rows_height = 0;
	TreeItem *item = tree->get_root() ? tree->get_root()->get_first_child() : nullptr;
	for (int i = 0; i < MAX_VISIBLE_ROWS && item; i++) {
		rows_height += tree->get_item_rect(item).size.height;
		item = item->get_next_visible();
	}
	// A short list is as high as its rows, a longer one scrolls.
	tree->set_v_scroll_enabled(true);
	tree->set_custom_minimum_size(Size2(0, tree->get_minimum_size().height + rows_height));
	tree->set_v_scroll_enabled(item != nullptr);
}

void EditorTileMapCellStatistics::_list_resized() {
	// Narrow: Share only takes the width of its text, so that names have room. Wide: its bar grows.
	tree->set_column_custom_minimum_width(2, MIN(tree->get_size().width * 0.28, 112 * EDSCALE));
}

void EditorTileMapCellStatistics::_draw_picture(TreeItem *p_item, const Rect2 &p_rect) {
	const Picture *picture = pictures.getptr(p_item->get_metadata(0));
	if (!picture || picture->region.size.x <= 0 || picture->region.size.y <= 0) {
		return;
	}
	const real_t room = PICTURE_SIZE * EDSCALE;
	const Size2 size = picture->region.size * (room / MAX(picture->region.size.x, picture->region.size.y));
	Rect2 rect(p_rect.position + Vector2((room - size.x) / 2.0, (p_rect.size.y - size.y) / 2.0), size);
	if (tree->is_layout_rtl()) {
		rect.position.x = p_rect.get_end().x - (rect.position.x - p_rect.position.x) - size.x;
	}
	picture->texture->draw_rect_region(tree->get_custom_drawing_canvas_item(), rect, picture->region);
}

void EditorTileMapCellStatistics::_draw_share(TreeItem *p_item, const Rect2 &p_rect) {
	const RID ci = tree->get_custom_drawing_canvas_item();
	const real_t height = MIN(p_rect.size.y, tree->get_theme_font(SceneStringName(font))->get_height(tree->get_theme_font_size(SceneStringName(font_size))));
	Rect2 bar(p_rect.position.x, p_rect.position.y + (p_rect.size.y - height) / 2.0, p_rect.size.x, height);
	filled_bar->get_theme_stylebox(SNAME("background"))->draw(ci, bar);

	const real_t width = Math::round(bar.size.x * double(p_item->get_metadata(2)));
	if (width >= 1.0) {
		if (tree->is_layout_rtl()) {
			bar.position.x += bar.size.x - width;
		}
		bar.size.x = width;
		filled_bar->get_theme_stylebox(SNAME("fill"))->draw(ci, bar);
	}
}

void EditorTileMapCellStatistics::_scene_preview_done(const String &p_path, const Ref<Texture2D> &p_preview, const Ref<Texture2D> &p_small_preview, ObjectID p_scene_id) {
	if (p_preview.is_null()) {
		return; // Keeps the icon.
	}
	scene_previews.insert(p_scene_id, p_preview);
	// While the list is built, the row that asked reads the preview itself. Clearing the list here would free its items.
	if (!building_list && !outdated) {
		_update_list();
	}
}

void EditorTileMapCellStatistics::_display_pressed(int p_display) {
	EditorSettings::get_singleton()->set_project_metadata("editor_metadata", "tile_cell_statistics_display", p_display);
	if (!outdated) { // Otherwise the next count builds the list, the old one can have tiles that are removed by now.
		_update_list();
	}
}

void EditorTileMapCellStatistics::_folding_changed(bool p_folded) {
	EditorSettings::get_singleton()->set_project_metadata("editor_metadata", "tile_cell_statistics_folded", p_folded);
	_count_if_shown();
}

void EditorTileMapCellStatistics::_shown_with_selected(int p_index) {
	ERR_FAIL_UNSIGNED_INDEX(uint32_t(p_index), shown_with.size());
	chosen_tile_set_id = shown_with[p_index].tile_set->get_instance_id();
	outdated = true;
	_count_if_shown();
}

void EditorTileMapCellStatistics::_item_collapsed(TreeItem *p_item) {
	if (building_list) {
		return;
	}
	const String key = p_item->get_metadata(0);
	if (p_item->is_collapsed()) {
		collapsed_keys.insert(key);
	} else {
		collapsed_keys.erase(key);
	}
	_update_list_height();
}

bool EditorTileMapCellStatistics::_can_select_cells() const {
	// Without a TileSet, and for cells of another scene, the TileMap editor selects nothing by hand either.
	return select_callback.is_valid() && layer_id.is_valid() && tile_set.is_valid() &&
			!(cells.is_valid() && EditorNode::get_singleton() && EditorNode::get_singleton()->is_resource_read_only(cells));
}

TypedArray<Vector2i> EditorTileMapCellStatistics::get_row_cells(const String &p_key) const {
	TypedArray<Vector2i> result;
	const auto add_tiles = [&](const LocalVector<TileMapCellStatistics::Tile> &p_tiles, bool p_all) {
		for (const TileMapCellStatistics::Tile &tile : p_tiles) {
			if (p_all || _get_tile_key(tile.cell) == p_key) {
				for (const Vector2i &coords : tile.coords) {
					result.push_back(coords);
				}
			}
		}
	};
	add_tiles(statistics.missing, p_key == "missing");
	for (const TileMapCellStatistics::Source &source : statistics.sources) {
		add_tiles(source.tiles, p_key == _get_source_key(source.source_id));
	}
	return result;
}

Ref<Texture2D> EditorTileMapCellStatistics::get_row_picture(const String &p_key) const {
	const Picture *picture = pictures.getptr(p_key);
	return picture ? picture->texture : Ref<Texture2D>();
}

void EditorTileMapCellStatistics::_row_clicked(const Vector2 &p_position, MouseButton p_button) {
	if (p_button == MouseButton::LEFT) {
		_row_activated();
	}
}

void EditorTileMapCellStatistics::_row_activated() {
	const TreeItem *item = tree->get_selected();
	if (item && _can_select_cells()) {
		// Later, because the list still handles the click, and the map takes the focus.
		select_callback.call_deferred(get_row_cells(item->get_metadata(0)));
	}
}

void EditorTileMapCellStatistics::_add_value(const String &p_name, Control *p_value, const String &p_tooltip) {
	Label *name_label = memnew(Label(p_name));
	name_label->set_h_size_flags(SIZE_EXPAND_FILL);
	name_label->set_clip_text(true);
	name_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	name_label->set_self_modulate(Color(1, 1, 1, DIMMED_ALPHA));
	p_value->set_h_size_flags(SIZE_EXPAND_FILL);
	p_value->set_v_size_flags(SIZE_FILL); // A ProgressBar shrinks by default.
	p_value->set_accessibility_name(p_name);
	if (!p_tooltip.is_empty()) {
		name_label->set_tooltip_text(p_tooltip);
		name_label->set_mouse_filter(MOUSE_FILTER_PASS);
		p_value->set_tooltip_text(p_tooltip);
	}
	values->add_child(name_label);
	values->add_child(p_value);
}

Label *EditorTileMapCellStatistics::_add_text_value(const String &p_name) {
	Label *value = memnew(Label);
	value->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	_add_value(p_name, value);
	return value;
}

void EditorTileMapCellStatistics::_show_value(Control *p_value, bool p_shown) {
	p_value->set_visible(p_shown);
	Object::cast_to<Control>(values->get_child(p_value->get_index() - 1))->set_visible(p_shown); // Its name.
}

void EditorTileMapCellStatistics::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Inside the unfolded Shared Cells of a layer: the layer has the section already, below that field.
			for (Node *parent = get_parent(); parent; parent = parent->get_parent()) {
				if (Object::cast_to<EditorPropertyTileMapCells>(parent)) {
					hide();
					if (header) {
						header->hide();
					}
					break;
				}
			}
			// The own cells of a layer have no signal, but every edit in the editor is an undo step.
			const Callable queue_count = callable_mp(this, &EditorTileMapCellStatistics::_queue_count);
			EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
			if (undo_redo && !undo_redo->is_connected("history_changed", queue_count)) {
				undo_redo->connect("history_changed", queue_count);
				undo_redo->connect("version_changed", queue_count);
			}
			if (EditorNode::get_singleton() && !EditorNode::get_singleton()->is_connected("scene_changed", queue_count)) {
				EditorNode::get_singleton()->connect("scene_changed", queue_count);
			}
		} break;

		case NOTIFICATION_POST_ENTER_TREE:
		case NOTIFICATION_VISIBILITY_CHANGED: {
			_count_if_shown();
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			pictures_button->set_button_icon(get_editor_theme_icon(SNAME("FileThumbnail")));
			names_button->set_button_icon(get_editor_theme_icon(SNAME("FileList")));
			hint_icon->set_texture(get_editor_theme_icon(SNAME("NodeInfo")));
			// The icon has the height of the first line, which centers it there.
			const real_t line_height = get_theme_font(SceneStringName(font), SNAME("Label"))->get_height(get_theme_font_size(SceneStringName(font_size), SNAME("Label")));
			const Ref<StyleBox> label_style = get_theme_stylebox(CoreStringName(normal), SNAME("Label"));
			hint_icon->set_custom_minimum_size(Size2(0, line_height + 2 * label_style->get_margin(SIDE_TOP)));
			// The icon starts where the names of the values start.
			hint_icon->get_parent_control()->add_theme_constant_override("margin_left", label_style->get_margin(SIDE_LEFT));

			const Ref<StyleBoxFlat> theme_fill = get_theme_stylebox(SNAME("fill"), SNAME("ProgressBar"));
			Ref<StyleBoxFlat> fill;
			if (theme_fill.is_valid()) {
				fill = theme_fill->duplicate();
			} else {
				fill.instantiate(); // The classic theme has a texture.
			}
			// Translucent, so that the text on the bar can be read in a light and in a dark theme.
			fill->set_bg_color(get_theme_color(SNAME("accent_color"), EditorStringName(Editor)) * Color(1, 1, 1, 0.45));
			filled_bar->add_theme_style_override("fill", fill);
			_queue_count(); // Icons, fonts and colors of the rows.
		} break;
	}
}

void EditorTileMapCellStatistics::edit_layer(TileMapLayer *p_layer) {
	ERR_FAIL_NULL(p_layer);
	ERR_FAIL_COND_MSG(layer_id.is_valid() || cells.is_valid(), "The section shows something already.");
	layer_id = p_layer->get_instance_id();
	p_layer->connect(CoreStringName(changed), callable_mp(this, &EditorTileMapCellStatistics::_queue_count));
}

void EditorTileMapCellStatistics::edit_cells(const Ref<TileMapCells> &p_cells, Control *p_header) {
	ERR_FAIL_COND(p_cells.is_null());
	ERR_FAIL_COND_MSG(layer_id.is_valid() || cells.is_valid(), "The section shows something already.");
	header = p_header;
	_watch_cells(p_cells);
}

EditorTileMapCellStatistics::EditorTileMapCellStatistics() {
	set_title(TTRC("Cell Statistics"));
	set_folded(EditorSettings::get_singleton()->get_project_metadata("editor_metadata", "tile_cell_statistics_folded", false));
	connect("folding_changed", callable_mp(this, &EditorTileMapCellStatistics::_folding_changed));

	count_timer = memnew(Timer);
	count_timer->set_one_shot(true);
	count_timer->set_ignore_time_scale(true);
	count_timer->connect("timeout", callable_mp(this, &EditorTileMapCellStatistics::_count));
	add_child(count_timer, false, INTERNAL_MODE_FRONT);

	HBoxContainer *display_switch = memnew(HBoxContainer);
	add_title_bar_control(display_switch);
	Ref<ButtonGroup> display_group;
	display_group.instantiate();
	const int display = EditorSettings::get_singleton()->get_project_metadata("editor_metadata", "tile_cell_statistics_display", DISPLAY_PICTURES);
	Button **buttons[] = { &pictures_button, &names_button };
	const String tooltips[] = { TTRC("Show tiles as pictures"), TTRC("Show tiles as names") };
	for (int i = 0; i < 2; i++) {
		Button *button = memnew(Button);
		button->set_theme_type_variation(SceneStringName(FlatButton));
		button->set_toggle_mode(true);
		button->set_button_group(display_group);
		button->set_pressed_no_signal(i == (display == DISPLAY_NAMES ? DISPLAY_NAMES : DISPLAY_PICTURES));
		button->set_tooltip_text(tooltips[i]);
		button->set_accessibility_name(tooltips[i]);
		button->connect(SceneStringName(pressed), callable_mp(this, &EditorTileMapCellStatistics::_display_pressed).bind(i));
		display_switch->add_child(button);
		*buttons[i] = button;
	}

	VBoxContainer *content = memnew(VBoxContainer);
	add_child(content);

	values = memnew(GridContainer);
	values->set_columns(2);
	content->add_child(values);
	cells_value = _add_text_value(TTRC("Cells"));
	smallest_value = _add_text_value(TTRC("Smallest Coords"));
	largest_value = _add_text_value(TTRC("Largest Coords"));
	filled_bar = memnew(ProgressBar);
	filled_bar->set_max(1.0);
	filled_bar->set_step(0.0);
	filled_bar->set_show_percentage(false);
	_add_value(TTRC("Filled"), filled_bar, TTRC("Painted cells against all cells of the rectangle from Smallest Coords to Largest Coords."));
	filled_value = memnew(Label);
	filled_value->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	filled_value->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
	filled_value->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	filled_value->set_theme_type_variation("LabelNoMargin");
	filled_bar->add_child(filled_value);
	filled_value->set_anchors_and_offsets_preset(PRESET_FULL_RECT, PRESET_MODE_MINSIZE, FILLED_MARGIN * EDSCALE);
	path_exits_value = _add_text_value(TTRC("Path Exits"));
	shown_with_button = memnew(OptionButton);
	shown_with_button->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	shown_with_button->set_fit_to_longest_item(false);
	shown_with_button->set_clip_text(true);
	shown_with_button->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS_FORCE);
	shown_with_button->connect(SceneStringName(item_selected), callable_mp(this, &EditorTileMapCellStatistics::_shown_with_selected));
	_add_value(TTRC("Shown With"), shown_with_button, TTRC("The TileSet that gives pictures and names. Each layer that shows these cells can have its own."));
	_show_value(shown_with_button, false);

	tree = memnew(Tree);
	tree->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	tree->set_accessibility_name(TTRC("Cell Statistics"));
	tree->set_columns(3);
	tree->set_hide_root(true);
	tree->set_select_mode(Tree::SELECT_ROW);
	tree->set_h_scroll_enabled(false);
	tree->set_column_titles_visible(true);
	tree->set_column_title_alignment(0, HORIZONTAL_ALIGNMENT_LEFT);
	tree->set_column_title_alignment(1, HORIZONTAL_ALIGNMENT_RIGHT);
	tree->set_column_title_alignment(2, HORIZONTAL_ALIGNMENT_LEFT);
	tree->set_column_clip_content(0, true);
	tree->set_column_expand(1, false);
	tree->set_column_expand(2, false);
	tree->set_texture_filter(TEXTURE_FILTER_NEAREST);
	tree->connect(SceneStringName(resized), callable_mp(this, &EditorTileMapCellStatistics::_list_resized));
	tree->connect("item_collapsed", callable_mp(this, &EditorTileMapCellStatistics::_item_collapsed));
	tree->connect("item_mouse_selected", callable_mp(this, &EditorTileMapCellStatistics::_row_clicked));
	tree->connect("item_activated", callable_mp(this, &EditorTileMapCellStatistics::_row_activated)); // Enter.
	content->add_child(tree);

	hint = memnew(HBoxContainer);
	content->add_child(hint);
	MarginContainer *icon_margin = memnew(MarginContainer);
	hint->add_child(icon_margin);
	hint_icon = memnew(TextureRect);
	hint_icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	hint_icon->set_v_size_flags(SIZE_SHRINK_BEGIN);
	icon_margin->add_child(hint_icon);
	hint_text = memnew(Label);
	hint_text->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	hint_text->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	hint_text->set_h_size_flags(SIZE_EXPAND_FILL);
	hint_text->set_self_modulate(Color(1, 1, 1, DIMMED_ALPHA));
	hint->add_child(hint_text);
	hint->hide();
}
