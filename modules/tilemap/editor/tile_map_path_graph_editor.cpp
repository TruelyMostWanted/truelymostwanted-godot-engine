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

#include "../tile_map_layer.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/inspector/editor_resource_picker.h"
#include "editor/scene/canvas_item_editor_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/main/scene_tree.h"

void TileMapPathGraphEditor::_toggled(bool p_pressed) {
	options_picker->set_visible(p_pressed);
	neighbors_button->set_visible(p_pressed);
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

void TileMapPathGraphEditor::queue_rebuild() {
	graph_dirty = true;
	if (toggle_button->is_pressed()) {
		CanvasItemEditor::get_singleton()->update_viewport();
	}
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
		graph->set_options(options);
		graph->update_all();
		graph_dirty = false;
	}
	const Ref<TileSet> tile_set = p_layer->get_tile_set();
	const Vector2i cell = tile_set->local_to_map(p_local);
	if (!graph->get_region().has_point(cell)) {
		return false;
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

	const Variant old_meta = p_layer->has_meta(TileMapPathGraph::PAINTED_NEIGHBORS_META) ? p_layer->get_meta(TileMapPathGraph::PAINTED_NEIGHBORS_META) : Variant();
	Dictionary painted = old_meta.get_type() == Variant::DICTIONARY ? Dictionary(old_meta).duplicate() : Dictionary();
	const int mask = int(graph->get_cell_neighbors(cell));
	const bool open = !(mask & bits[best]);
	painted[cell] = open ? (mask | bits[best]) : (mask & ~bits[best]);
	if (p_both_sides) {
		// The edge back from the neighbor gets the same state.
		const Vector2i other = neighbor_cells[best];
		Vector2i other_neighbor_cells[8];
		int other_bits[8];
		const int other_count = _get_edges(other, other_neighbor_cells, other_bits);
		for (int i = 0; i < other_count; i++) {
			if (other_neighbor_cells[i] == cell) {
				const int other_mask = int(graph->get_cell_neighbors(other));
				painted[other] = open ? (other_mask | other_bits[i]) : (other_mask & ~other_bits[i]);
			}
		}
	}

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_both_sides ? TTR("Toggle Path Graph Edge") : TTR("Toggle Path Graph Exit"));
	undo_redo->add_do_method(p_layer, "set_meta", TileMapPathGraph::PAINTED_NEIGHBORS_META, painted);
	if (old_meta.get_type() == Variant::NIL) {
		undo_redo->add_undo_method(p_layer, "remove_meta", TileMapPathGraph::PAINTED_NEIGHBORS_META);
	} else {
		undo_redo->add_undo_method(p_layer, "set_meta", TileMapPathGraph::PAINTED_NEIGHBORS_META, old_meta);
	}
	undo_redo->commit_action(); // version_changed rebuilds the graph.
	return true;
}

bool TileMapPathGraphEditor::forward_canvas_gui_input(TileMapLayer *p_layer, const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> mb = p_event;
	if (!toggle_button->is_pressed() || !p_layer || p_layer->get_tile_set().is_null() || mb.is_null() || !mb->is_pressed() || mb->get_button_index() != MouseButton::LEFT) {
		return false;
	}
	const Transform2D xform = CanvasItemEditor::get_singleton()->get_canvas_transform() * p_layer->get_global_transform_with_canvas();
	const Vector2 local = xform.affine_inverse().xform(mb->get_position());
	if (!mb->is_alt_pressed()) {
		// Neighbors mode: a click toggles the exit towards the clicked edge, Shift+click both directions.
		return neighbors_button->is_pressed() && _toggle_exit(p_layer, local, mb->is_shift_pressed());
	}
	// Alt+click: the first click sets the start cell, the second the end cell, a third starts a new path.
	path_cell_count = path_cell_count % 2 + 1;
	path_cells[path_cell_count - 1] = p_layer->get_tile_set()->local_to_map(local);
	CanvasItemEditor::get_singleton()->update_viewport();
	return true;
}

void TileMapPathGraphEditor::draw(Control *p_overlay, TileMapLayer *p_layer, const Transform2D &p_xform) {
	if (!toggle_button->is_pressed()) {
		return;
	}
	if (graph.is_null() || graph->get_layer() != p_layer) {
		graph = TileMapPathGraph::create(p_layer, options);
		path_cell_count = 0;
	} else if (graph_dirty) {
		graph->set_options(options);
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
	graph->draw_debug(p_overlay->get_canvas_item(), screen_rect.grow(1));
	p_overlay->draw_set_transform_matrix(Transform2D());

	// Neighbors mode: one arrow per exit of each cell on screen, in the cell's half of the edge.
	const Rect2i arrow_rect = graph->get_region().intersection(screen_rect.grow(1));
	if (neighbors_button->is_pressed() && arrow_rect.get_area() <= 4096) {
		const Color open_color = SceneTree::get_singleton()->get_debug_paths_color();
		const Color closed_color(1, 0.2, 0.1, 0.9);
		const real_t width = 2 * EDSCALE;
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
					const Vector2 from = p_xform.xform(center + to_neighbor * 0.15f);
					const Vector2 to = p_xform.xform(center + to_neighbor * 0.45f);
					const Color color = (mask & bits[i]) ? open_color : closed_color;
					const Vector2 head = (from - to).normalized() * 5 * EDSCALE;
					p_overlay->draw_line(from, to, color, width);
					p_overlay->draw_line(to, to + head.rotated(real_t(Math::PI / 6)), color, width);
					p_overlay->draw_line(to, to + head.rotated(real_t(-Math::PI / 6)), color, width);
				}
			}
		}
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
	options_picker->set_tooltip_text(TTRC("Options of the previewed TileMapPathGraph. Empty uses the default options."));
	options_picker->connect("resource_changed", callable_mp(this, &TileMapPathGraphEditor::_options_picked));
	options_picker->hide();
	add_child(options_picker);

	neighbors_button = memnew(Button);
	neighbors_button->set_theme_type_variation(SceneStringName(FlatButton));
	neighbors_button->set_toggle_mode(true);
	neighbors_button->set_tooltip_text(TTRC("Neighbors: show the exits of each cell as arrows. Click near an edge of a cell to toggle the exit towards that neighbor, Shift+click to toggle both directions of the edge. Saved in the layer's \"path_graph_neighbors\" metadata."));
	neighbors_button->connect(SceneStringName(toggled), callable_mp(this, &TileMapPathGraphEditor::queue_rebuild).unbind(1));
	neighbors_button->hide();
	add_child(neighbors_button);
}
