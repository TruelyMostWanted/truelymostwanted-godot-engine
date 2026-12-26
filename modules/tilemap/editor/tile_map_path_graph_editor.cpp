/**************************************************************************/
/*  tile_map_path_graph_editor.cpp                                        */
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

#include "tile_map_path_graph_editor.h"

#include "../tile_map_cells.h"
#include "../tile_map_layer.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/inspector/editor_resource_picker.h"
#include "editor/scene/canvas_item_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/2d/path_graph_style.h"
#include "scene/gui/button.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/font.h"

void TileMapPathGraphExitStyleMenu::_id_pressed(int p_id) {
	EditorSettings::get_singleton()->set(TileMapPathGraphStyle::get_exit_style_setting(), p_id);
	_update_checks();
	CanvasItemEditor::get_singleton()->update_viewport();
}

void TileMapPathGraphExitStyleMenu::_update_checks() {
	const int style = TileMapPathGraphStyle::get_exit_style_from_value(EDITOR_GET(TileMapPathGraphStyle::get_exit_style_setting()));
	PopupMenu *style_popup = get_popup();
	for (int i = 0; i < style_popup->get_item_count(); i++) {
		style_popup->set_item_checked(i, style_popup->get_item_id(i) == style);
	}
}

void TileMapPathGraphExitStyleMenu::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			set_button_icon(get_editor_theme_icon(SNAME("GuiTabMenuHl")));
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (is_visible()) {
				_update_checks();
			}
		} break;
	}
}

TileMapPathGraphExitStyleMenu::TileMapPathGraphExitStyleMenu() {
	set_flat(false);
	set_theme_type_variation(SceneStringName(FlatButton));
	set_tooltip_text(TTRC("Exit style of the path graph: Arrows, Edges or Points. Arrows are hidden on tiles smaller than 12 px on screen, Edges and Points stay."));
	PopupMenu *style_popup = get_popup();
	style_popup->add_radio_check_item(TTRC("Arrows"), TileMapPathGraphStyle::EXIT_STYLE_ARROWS);
	style_popup->add_radio_check_item(TTRC("Edges"), TileMapPathGraphStyle::EXIT_STYLE_EDGES);
	style_popup->add_radio_check_item(TTRC("Points"), TileMapPathGraphStyle::EXIT_STYLE_POINTS);
	style_popup->connect(SceneStringName(id_pressed), callable_mp(this, &TileMapPathGraphExitStyleMenu::_id_pressed));
	_update_checks();
}

void TileMapPathGraphEditor::_toggled(bool p_pressed) {
	options_picker->set_visible(p_pressed);
	neighbors_button->set_visible(p_pressed);
	exit_style_menu->set_visible(p_pressed);
	left_press_consumed = false;
	path_cell_count = 0;
	graph_dirty = true;
	CanvasItemEditor::get_singleton()->update_viewport();
}

void TileMapPathGraphEditor::_options_picked(const Ref<Resource> &p_options) {
	const Callable rebuild = callable_mp(this, &TileMapPathGraphEditor::queue_rebuild);
	if (options.is_valid()) {
		options->disconnect_changed(rebuild);
	}
	options = p_options;
	if (options.is_valid()) {
		options->connect_changed(rebuild);
	}
	queue_rebuild();
}

Ref<TileMapPathGraphOptions> TileMapPathGraphEditor::_get_graph_options(const TileMapLayer *p_layer) const {
	// The overlay follows the layer while painting: a copy with auto_update, so the picked resource stays as it is.
	Ref<TileMapPathGraphOptions> graph_options;
	if (options.is_valid()) {
		graph_options = options->duplicate();
	} else {
		graph_options.instantiate();
		// Without picked options the overlay works on its own: it uses the custom data layers named "blocked" (bool) and
		// "cost" (float) of the TileSet when it has them, so blocked cells and costs show without any setup (#785).
		const Ref<TileSet> tile_set = p_layer ? p_layer->get_tile_set() : Ref<TileSet>();
		if (tile_set.is_valid()) {
			const int blocked_index = tile_set->get_custom_data_layer_by_name("blocked");
			if (blocked_index >= 0 && tile_set->get_custom_data_layer_type(blocked_index) == Variant::BOOL) {
				graph_options->set_blocked_data_layer("blocked");
			}
			const int cost_index = tile_set->get_custom_data_layer_by_name("cost");
			if (cost_index >= 0 && (tile_set->get_custom_data_layer_type(cost_index) == Variant::FLOAT || tile_set->get_custom_data_layer_type(cost_index) == Variant::INT)) {
				graph_options->set_cost_data_layer("cost");
			}
		}
	}
	graph_options->set_auto_update(true);
	return graph_options;
}

void TileMapPathGraphEditor::_graph_updated() {
	if (toggle_button->is_pressed()) {
		CanvasItemEditor::get_singleton()->update_viewport();
	}
}

void TileMapPathGraphEditor::queue_rebuild() {
	graph_dirty = true;
	CanvasItemEditor::get_singleton()->update_viewport(); // Also for the layer's Debug properties, which change with undo/redo.
}

int TileMapPathGraphEditor::_get_edges(const Vector2i &p_cell, Vector2i *r_neighbor_cells, int *r_bits) const {
	// The edges the graph connects: every neighbor of the shape, without corners in the sides mode.
	const bool corners = graph->get_options()->get_neighbor_mode() == TileMapPathGraphOptions::NEIGHBOR_MODE_SIDES_AND_CORNERS;
	const Ref<TileSet> tile_set = graph->get_layer()->get_tile_set();
	int count = 0;
	for (int i = 0; i < 8; i++) {
		const TileSet::CellNeighbor neighbor = graph->get_bit_neighbor(1 << i);
		if (neighbor == TileSet::CELL_NEIGHBOR_MAX) {
			break;
		}
		const Vector2i neighbor_cell = tile_set->get_neighbor_cell(p_cell, neighbor);
		if ((corners || neighbor % 2 == 0) && graph->get_region().has_point(neighbor_cell)) {
			r_neighbor_cells[count] = neighbor_cell;
			r_bits[count] = 1 << i;
			count++;
		}
	}
	return count;
}

bool TileMapPathGraphEditor::_toggle_exit(TileMapLayer *p_layer, const Vector2 &p_local, bool p_both_sides) {
	if (graph.is_null() || graph->get_layer() != p_layer) {
		return false; // Not drawn yet, so no arrows to click.
	}
	if (graph_dirty) {
		graph->set_options(_get_graph_options(p_layer));
		graph->update_all();
		graph_dirty = false;
	}
	const Ref<TileSet> tile_set = p_layer->get_tile_set();
	const Vector2i cell = tile_set->local_to_map(p_local);
	if (!graph->get_region().has_point(cell) || graph->is_cell_blocked(cell)) {
		return false; // Blocked cells show no arrows, so they have no exits to toggle.
	}
	// The exit is the edge whose direction is closest to the click, seen from the cell center.
	const Vector2 center = tile_set->map_to_local(cell);
	const Vector2 direction = (p_local - center).normalized();
	Vector2i neighbor_cells[8];
	int bits[8];
	const int count = _get_edges(cell, neighbor_cells, bits);
	int best = -1;
	real_t best_dot = -2;
	for (int i = 0; i < count; i++) {
		const real_t dot = direction.dot((tile_set->map_to_local(neighbor_cells[i]) - center).normalized());
		if (dot > best_dot) {
			best_dot = dot;
			best = i;
		}
	}
	if (best < 0 || direction.is_zero_approx()) {
		return true; // A click in the middle of a cell toggles nothing, but does not paint either.
	}

	// The cells to change: the clicked one and, for both sides, the neighbor's edge back.
	Vector2i changed_cells[2] = { cell, Vector2i() };
	int changed_masks[2];
	const int mask = int(graph->get_cell_neighbors(cell));
	const bool open = !(mask & bits[best]);
	changed_masks[0] = open ? (mask | bits[best]) : (mask & ~bits[best]);
	int changed_count = 1;
	if (p_both_sides) {
		const Vector2i other = neighbor_cells[best];
		Vector2i other_neighbor_cells[8];
		int other_bits[8];
		const int other_count = _get_edges(other, other_neighbor_cells, other_bits);
		for (int i = 0; i < other_count; i++) {
			if (other_neighbor_cells[i] == cell) {
				const int other_mask = int(graph->get_cell_neighbors(other));
				changed_cells[1] = other;
				changed_masks[1] = open ? (other_mask | other_bits[i]) : (other_mask & ~other_bits[i]);
				changed_count = 2;
			}
		}
	}

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_both_sides ? TTR("Toggle Path Graph Edge") : TTR("Toggle Path Graph Exit"), UndoRedo::MERGE_DISABLE, p_layer);
	for (int i = 0; i < changed_count; i++) {
		// A mask like the tile's own is not stored, so the metadata only holds what differs.
		const int new_value = changed_masks[i] == int(graph->get_tile_neighbors(changed_cells[i])) ? -1 : changed_masks[i];
		undo_redo->add_do_method(this, "_set_painted_mask", p_layer, changed_cells[i], new_value);
		undo_redo->add_undo_method(this, "_set_painted_mask", p_layer, changed_cells[i], _get_painted_mask(p_layer, changed_cells[i]));
	}
	undo_redo->commit_action(); // Do, undo and redo all go through _set_painted_mask(), which marks the graph dirty.
	return true;
}

int TileMapPathGraphEditor::_get_painted_mask(const TileMapLayer *p_layer, const Vector2i &p_cell) const {
	const Dictionary painted = TileMapPathGraph::get_painted_neighbors(p_layer);
	const Variant *value = painted.getptr(p_cell);
	return value ? int(*value) : -1;
}

void TileMapPathGraphEditor::_set_painted_mask(Object *p_layer, const Vector2i &p_cell, int p_mask) {
	// Undo/redo of one cell: -1 removes the painted mask, and an empty metadata is removed.
	// A layer with shared cells writes into them, never into its metadata (#786).
	TileMapLayer *layer = Object::cast_to<TileMapLayer>(p_layer);
	ERR_FAIL_NULL(layer);
	const StringName key = TileMapPathGraph::PAINTED_NEIGHBORS_META;
	Dictionary painted = TileMapPathGraph::get_painted_neighbors(layer);
	if (p_mask < 0) {
		painted.erase(p_cell);
	} else {
		painted[p_cell] = p_mask;
	}
	const Ref<TileMapCells> cells = layer->get_shared_cells();
	if (cells.is_valid()) {
		cells->set_path_graph_neighbors(painted);
		cells->set_edited(true); // The undo step holds the editor, not the cells: mark them so that their file is saved.
	} else if (painted.is_empty()) {
		layer->remove_meta(key);
	} else {
		layer->set_meta(key, painted);
	}
	queue_rebuild(); // version_changed only comes with undo and redo, not with the commit of the action.
}

void TileMapPathGraphEditor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_set_painted_mask", "layer", "cell", "mask"), &TileMapPathGraphEditor::_set_painted_mask);
}

bool TileMapPathGraphEditor::forward_canvas_gui_input(TileMapLayer *p_layer, const Ref<InputEvent> &p_event) {
	// A consumed press takes its motion and release too, so the tile tools never see a release or a drag without their press.
	const Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		return left_press_consumed && bool(mm->get_button_mask().has_flag(MouseButtonMask::LEFT));
	}
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || mb->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	if (!mb->is_pressed()) {
		const bool consumed = left_press_consumed;
		left_press_consumed = false;
		return consumed;
	}
	if (!toggle_button->is_pressed() || !p_layer || p_layer->get_tile_set().is_null()) {
		return false;
	}
	const bool neighbors_mode = neighbors_button->is_pressed() && !mb->is_alt_pressed();
	const Transform2D xform = CanvasItemEditor::get_singleton()->get_canvas_transform() * p_layer->get_global_transform_with_canvas();
	const Vector2 local = xform.affine_inverse().xform(mb->get_position());
	if (neighbors_mode) {
		// Neighbors mode: a click toggles the exit towards the clicked edge, Shift+click both directions.
		// Every left click is consumed here, so the tile tools do not paint while the mode is on.
		if (!exits_locked) {
			_toggle_exit(p_layer, local, mb->is_shift_pressed());
		}
		left_press_consumed = true;
		return true;
	}
	if (!mb->is_alt_pressed()) {
		return false;
	}
	// Alt+click: the first click sets the start cell, the second the end cell, a third starts a new path.
	path_cell_count = path_cell_count % 2 + 1;
	path_cells[path_cell_count - 1] = p_layer->get_tile_set()->local_to_map(local);
	CanvasItemEditor::get_singleton()->update_viewport();
	left_press_consumed = true;
	return true;
}

void TileMapPathGraphEditor::draw(Control *p_overlay, TileMapLayer *p_layer, const Transform2D &p_xform) {
	// The toolbar toggles switch the overlay for the edited layer, the layer's Debug properties for that layer only (#785).
	if (!p_layer) {
		return;
	}
	const bool toolbar_on = toggle_button->is_pressed();
	const bool draw_cells = toolbar_on || p_layer->is_debug_show_path();
	const bool draw_neighbors = (toolbar_on && neighbors_button->is_pressed()) || p_layer->is_debug_show_neighbors();
	if (!draw_cells && !draw_neighbors) {
		return;
	}
	if (graph.is_null() || graph->get_layer() != p_layer) {
		graph = TileMapPathGraph::create(p_layer, _get_graph_options(p_layer));
		graph->connect("updated", callable_mp(this, &TileMapPathGraphEditor::_graph_updated));
		path_cell_count = 0;
	} else if (graph_dirty) {
		graph->set_options(_get_graph_options(p_layer));
		graph->update_all();
	}
	graph_dirty = false;

	// Only the cells on screen.
	const Ref<TileSet> tile_set = p_layer->get_tile_set();
	const Transform2D xform_inv = p_xform.affine_inverse();
	const Size2 screen_size = p_overlay->get_size();
	Rect2i screen_rect(tile_set->local_to_map(xform_inv.xform(Vector2())), Size2i());
	screen_rect.expand_to(tile_set->local_to_map(xform_inv.xform(Vector2(0, screen_size.height))));
	screen_rect.expand_to(tile_set->local_to_map(xform_inv.xform(Vector2(screen_size.width, 0))));
	screen_rect.expand_to(tile_set->local_to_map(xform_inv.xform(screen_size)));

	p_overlay->draw_set_transform_matrix(p_xform);
	if (draw_cells) {
		// Blocked cells are a strong red, walkable cells a light green that gets deeper with the cost.
		graph->draw_debug(p_overlay->get_canvas_item(), screen_rect.grow(1), Color(TileMapPathGraphStyle::get_blocked_color(), 0.7), Color(TileMapPathGraphStyle::get_walkable_color(), 0.6), Color(TileMapPathGraphStyle::get_walkable_color(), 0.2));
	}
	p_overlay->draw_set_transform_matrix(Transform2D());

	// Neighbors mode: one arrow per open exit of each cell on screen, in the cell's half of the edge.
	// A closed exit is a red bar across the edge, an open one a green arrow, both with a black outline (#785).
	if (draw_neighbors) {
		const Rect2i arrow_rect = graph->get_region().intersection(screen_rect.grow(1));
		if (arrow_rect.get_area() > MAX_ARROW_CELLS) {
			const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
			const int font_size = get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
			const String hint = TTR("Zoom in to see the neighbor arrows.");
			const Vector2 hint_pos = Vector2(8, 80) * EDSCALE + Vector2(0, font->get_ascent(font_size));
			p_overlay->draw_string(font, hint_pos + Vector2(1, 1), hint, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(0, 0, 0, 0.8));
			p_overlay->draw_string(font, hint_pos, hint, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1, 1));
		} else {
			// The tile as it is on screen: the sizes of the exits follow the tile size and the zoom.
			const real_t tile_px = TileMapPathGraphStyle::get_tile_px(tile_set->get_tile_size(), p_xform);
			const TileMapPathGraphStyle::ExitStyle exit_style = TileMapPathGraphStyle::get_exit_style_from_value(EDITOR_GET(TileMapPathGraphStyle::get_exit_style_setting()));
			const Vector2i arrow_end = arrow_rect.get_end();
			for (int y = arrow_rect.position.y; y < arrow_end.y; y++) {
				for (int x = arrow_rect.position.x; x < arrow_end.x; x++) {
					const Vector2i cell(x, y);
					if (graph->is_cell_blocked(cell)) {
						continue;
					}
					const int mask = int(graph->get_cell_neighbors(cell));
					const Vector2 center = tile_set->map_to_local(cell);
					Vector2i neighbor_cells[8];
					int bits[8];
					const int count = _get_edges(cell, neighbor_cells, bits);
					for (int i = 0; i < count; i++) {
						const Vector2 to_neighbor = tile_set->map_to_local(neighbor_cells[i]) - center;
						TileMapPathGraphStyle::draw_exit(p_overlay, exit_style, p_xform.xform(center), p_xform.basis_xform(to_neighbor), (mask & bits[i]) != 0, tile_px, EDSCALE);
					}
				}
			}
		}
	}

	if (!toolbar_on) {
		return; // The path preview belongs to the toolbar toggle.
	}

	// The path preview, with the same query as at runtime.
	const Color path_color = SceneTree::get_singleton()->get_debug_paths_color();
	const real_t path_width = SceneTree::get_singleton()->get_debug_paths_width() * EDSCALE;
	for (int i = 0; i < path_cell_count; i++) {
		p_overlay->draw_circle(p_xform.xform(tile_set->map_to_local(path_cells[i])), 3 * path_width, path_color);
	}
	if (path_cell_count == 2) {
		PackedVector2Array points = graph->get_point_path(path_cells[0], path_cells[1]);
		for (int i = 0; i < points.size(); i++) {
			points.set(i, p_xform.xform(points[i]));
		}
		if (points.size() > 1) {
			p_overlay->draw_polyline(points, path_color, path_width);
		}
	}
}

void TileMapPathGraphEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Painted cells and TileSet data edits go through undo/redo; TileMapLayer has no signal for cell changes.
			EditorUndoRedoManager::get_singleton()->connect("version_changed", callable_mp(this, &TileMapPathGraphEditor::queue_rebuild));
		} break;
		case NOTIFICATION_EXIT_TREE: {
			EditorUndoRedoManager::get_singleton()->disconnect("version_changed", callable_mp(this, &TileMapPathGraphEditor::queue_rebuild));
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			toggle_button->set_button_icon(get_editor_theme_icon(SNAME("NavigationAgent2D")));
			neighbors_button->set_button_icon(get_editor_theme_icon(SNAME("OneWayTile")));
		} break;
	}
}

TileMapPathGraphEditor::TileMapPathGraphEditor() {
	toggle_button = memnew(Button);
	toggle_button->set_theme_type_variation(SceneStringName(FlatButton));
	toggle_button->set_toggle_mode(true);
	toggle_button->set_tooltip_text(TTRC("Show the TileMapPathGraph of the layer: blocked cells and cost shading. Alt+click two cells to preview the path between them."));
	toggle_button->connect(SceneStringName(toggled), callable_mp(this, &TileMapPathGraphEditor::_toggled));
	add_child(toggle_button);

	options_picker = memnew(EditorResourcePicker);
	options_picker->set_base_type("TileMapPathGraphOptions");
	options_picker->set_custom_minimum_size(Size2(120 * EDSCALE, 0));
	options_picker->set_tooltip_text(TTRC("Options of the previewed TileMapPathGraph. Empty uses the default options, with the custom data layers \"blocked\" and \"cost\" of the TileSet if it has them."));
	options_picker->connect("resource_changed", callable_mp(this, &TileMapPathGraphEditor::_options_picked));
	options_picker->hide();
	add_child(options_picker);

	neighbors_button = memnew(Button);
	neighbors_button->set_theme_type_variation(SceneStringName(FlatButton));
	neighbors_button->set_toggle_mode(true);
	neighbors_button->set_tooltip_text(TTRC("Neighbors: show the exits of each cell as arrows (green arrows are open exits, red bars are closed exits). Tile painting is off while this is on. Click near an edge of a cell to toggle the exit towards that neighbor, Shift+click to toggle both directions of the edge. Saved in the layer's \"path_graph_neighbors\" metadata, or in its shared cells."));
	neighbors_button->connect(SceneStringName(toggled), callable_mp(this, &TileMapPathGraphEditor::queue_rebuild).unbind(1));
	neighbors_button->hide();
	add_child(neighbors_button);

	exit_style_menu = memnew(TileMapPathGraphExitStyleMenu);
	exit_style_menu->hide();
	add_child(exit_style_menu);
}
