/**************************************************************************/
/*  path_graph_2d_editor_plugin.cpp                                       */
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

#include "path_graph_2d_editor_plugin.h"

#include "core/config/project_settings.h"
#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/scene/canvas_item_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/2d/path_graph_style.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/resources/font.h"

// The ring around a point, in the space of the node, where the point has a radius of 9.5.
static constexpr real_t RING_RADIUS = 14;

void PathGraph2DEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			mode_buttons[MODE_SELECT]->set_button_icon(get_editor_theme_icon(SNAME("CurveEdit")));
			mode_buttons[MODE_ADD]->set_button_icon(get_editor_theme_icon(SNAME("CurveCreate")));
			mode_buttons[MODE_DELETE]->set_button_icon(get_editor_theme_icon(SNAME("CurveDelete")));
			mode_buttons[MODE_DIRECTION]->set_button_icon(get_editor_theme_icon(SNAME("MirrorX")));
			mode_buttons[MODE_PREVIEW]->set_button_icon(get_editor_theme_icon(SNAME("Line2D")));
			clear_button->set_button_icon(get_editor_theme_icon(SNAME("Clear")));
			create_graph_button->set_button_icon(get_editor_theme_icon(SNAME("PathGraph2D")));
		} break;

		case NOTIFICATION_READY: {
			get_tree()->connect("node_removed", callable_mp(this, &PathGraph2DEditor::_node_removed));
			// The node emits it after every change of its graph.
			get_tree()->connect(SceneStringName(node_configuration_warning_changed), callable_mp(this, &PathGraph2DEditor::_node_changed));
			CanvasItemEditor::get_singleton()->get_viewport_control()->connect(SceneStringName(mouse_exited), callable_mp(this, &PathGraph2DEditor::_mouse_exited));
		} break;
	}
}

Button *PathGraph2DEditor::_add_mode_button(Mode p_mode, const String &p_tooltip) {
	Button *button = memnew(Button);
	button->set_theme_type_variation(SceneStringName(FlatButton));
	button->set_toggle_mode(true);
	button->set_pressed(p_mode == mode);
	button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	button->set_tooltip_text(p_tooltip);
	button->set_accessibility_name(p_tooltip);
	button->connect(SceneStringName(pressed), callable_mp(this, &PathGraph2DEditor::_mode_selected).bind(p_mode));
	toolbar->add_child(button);
	mode_buttons[p_mode] = button;
	return button;
}

void PathGraph2DEditor::_mode_selected(int p_mode) {
	_cancel_drag();
	add_preview = false;
	if (p_mode != mode) {
		path_clicks = 0;
	}
	mode = Mode(p_mode);
	for (int i = 0; i < MODE_MAX; i++) {
		mode_buttons[i]->set_pressed_no_signal(i == p_mode);
	}
	CanvasItemEditor::get_singleton()->update_viewport();
}

void PathGraph2DEditor::_create_graph() {
	ERR_FAIL_NULL(node);
	Ref<WaypointGraph2D> graph;
	graph.instantiate();

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Create Path Graph"));
	undo_redo->add_do_property(node, "graph", graph);
	undo_redo->add_undo_property(node, "graph", Ref<WaypointGraph2D>());
	undo_redo->commit_action();
}

void PathGraph2DEditor::_ask_to_clear() {
	if (!node || node->get_graph().is_null() || node->get_graph()->get_point_count() == 0) {
		return;
	}
	clear_dialog->reset_size();
	clear_dialog->popup_centered();
}

void PathGraph2DEditor::_clear_graph() {
	if (!node || node->get_graph().is_null()) {
		return;
	}
	const Dictionary before = node->get_graph()->get("_data");
	node->get_graph()->clear();
	_commit_change(TTR("Clear Path Graph"), before);
}

void PathGraph2DEditor::_weight_changed(double p_weight) {
	if (!node || node->get_graph().is_null() || !node->get_graph()->has_point(selected_id)) {
		return;
	}
	const Dictionary before = node->get_graph()->get("_data");
	node->get_graph()->set_point_weight_scale(selected_id, p_weight);
	// Holding an arrow of the field is one step. The name keeps the steps of other points and of "Disabled" apart.
	_commit_change(vformat(TTR("Change Weight of Path Graph Point %d"), selected_id), before, UndoRedo::MERGE_ENDS);
}

void PathGraph2DEditor::_disabled_toggled(bool p_disabled) {
	if (!node || node->get_graph().is_null() || !node->get_graph()->has_point(selected_id)) {
		return;
	}
	const Dictionary before = node->get_graph()->get("_data");
	node->get_graph()->set_point_disabled(selected_id, p_disabled);
	_commit_change(TTR("Change Path Graph Point"), before);
}

void PathGraph2DEditor::_update_toolbar() {
	const bool has_graph = node && node->get_graph().is_valid();
	toolbar->set_visible(has_graph);
	create_graph_button->set_visible(node && !has_graph);

	const bool has_point = has_graph && node->get_graph()->has_point(selected_id);
	point_box->set_visible(has_point);
	if (has_point) {
		point_label->set_text(vformat(TTR("Point %d"), selected_id));
		weight_spin->set_value_no_signal(node->get_graph()->get_point_weight_scale(selected_id));
		disabled_check->set_pressed_no_signal(node->get_graph()->is_point_disabled(selected_id));
	}
}

void PathGraph2DEditor::_node_changed(Node *p_node) {
	if (!node || p_node != node) {
		return;
	}
	const Ref<WaypointGraph2D> graph = node->get_graph();
	if (selected_id != 0 && (graph.is_null() || !graph->has_point(selected_id))) {
		pressed = false;
		dragging = false;
		selected_id = 0;
	}
	_update_toolbar();
	CanvasItemEditor::get_singleton()->update_viewport();
}

void PathGraph2DEditor::_node_removed(Node *p_node) {
	if (node && p_node == node) {
		edit(nullptr);
		hide();
	}
}

void PathGraph2DEditor::_node_visibility_changed() {
	CanvasItemEditor::get_singleton()->update_viewport();
}

void PathGraph2DEditor::_mouse_exited() {
	if (add_preview) {
		add_preview = false;
		CanvasItemEditor::get_singleton()->update_viewport();
	}
}

bool PathGraph2DEditor::_is_editable() const {
	if (!node || !node->is_visible_in_tree() || node->get_graph().is_null()) {
		return false;
	}
	const Viewport *viewport = node->get_viewport();
	return !viewport || viewport->is_visible_subviewport();
}

// From the space of the node to the 2D view.
Transform2D PathGraph2DEditor::_get_screen_xform() const {
	return CanvasItemEditor::get_singleton()->get_canvas_transform() * node->get_screen_transform();
}

// What is drawn over the graph grows with it, but stays visible when zoomed out.
real_t PathGraph2DEditor::_get_drawing_scale() const {
	const Vector2 screen_scale = _get_screen_xform().get_scale().abs();
	return MAX(MAX(screen_scale.x, screen_scale.y), 0.4f * EDSCALE);
}

// In the space of the node, on the grid of the 2D view if that is on.
Vector2 PathGraph2DEditor::_get_snapped_position(const Vector2 &p_screen_position) const {
	CanvasItemEditor *canvas_item_editor = CanvasItemEditor::get_singleton();
	const Vector2 snapped = canvas_item_editor->get_canvas_item_manipulator()->snap_point(canvas_item_editor->get_canvas_transform().affine_inverse().xform(p_screen_position));
	return node->to_local(node->get_viewport()->get_popup_base_transform().affine_inverse().xform(snapped));
}

// The nearest point in reach, 0 if there is none.
int64_t PathGraph2DEditor::_find_point_at(const Vector2 &p_screen_position) const {
	const Ref<WaypointGraph2D> graph = node->get_graph();
	const Transform2D screen_xform = _get_screen_xform();
	real_t nearest_distance = EDITOR_GET("editors/polygon_editor/point_grab_radius");
	int64_t nearest_id = 0;
	for (const int64_t id : graph->get_point_ids()) {
		const real_t distance = screen_xform.xform(graph->get_point_position(id)).distance_to(p_screen_position);
		if (distance < nearest_distance) {
			nearest_distance = distance;
			nearest_id = id;
		}
	}
	return nearest_id;
}

// The nearest connection in reach, with its nearest place.
bool PathGraph2DEditor::_find_connection_at(const Vector2 &p_screen_position, Place &r_place) const {
	const Ref<WaypointGraph2D> graph = node->get_graph();
	// The graph looks at all connections for each point, the search has them at the point.
	const Ref<AStar2D> astar = node->get_astar();
	const Transform2D screen_xform = _get_screen_xform();
	real_t nearest_distance = EDITOR_GET("editors/polygon_editor/point_grab_radius");
	Vector2 nearest_place;
	bool found = false;
	for (const int64_t id : graph->get_point_ids()) {
		const Vector2 from = screen_xform.xform(graph->get_point_position(id));
		for (const int64_t to_id : astar->get_point_connections(id)) {
			const Vector2 place = Geometry2D::get_closest_point_to_segment(p_screen_position, from, screen_xform.xform(graph->get_point_position(to_id)));
			const real_t distance = place.distance_to(p_screen_position);
			if (distance < nearest_distance) {
				nearest_distance = distance;
				nearest_place = place;
				r_place.from_id = id;
				r_place.to_id = to_id;
				found = true;
			}
		}
	}
	if (found) {
		r_place.position = screen_xform.affine_inverse().xform(nearest_place);
	}
	return found;
}

PathGraph2DEditor::Place PathGraph2DEditor::_find_place_to_add(const Vector2 &p_screen_position) const {
	const Ref<WaypointGraph2D> graph = node->get_graph();
	Place place;
	place.point_id = _find_point_at(p_screen_position);
	if (place.point_id == 0 && !_find_connection_at(p_screen_position, place)) {
		place.position = _get_snapped_position(p_screen_position);
		// The grid can lead to a point that is out of reach. A second one at the same place would be hidden.
		for (const int64_t id : graph->get_point_ids()) {
			if (graph->get_point_position(id).is_equal_approx(place.position)) {
				place.point_id = id;
				break;
			}
		}
	}
	if (place.point_id != 0) {
		place.position = graph->get_point_position(place.point_id);
	}
	return place;
}

void PathGraph2DEditor::_select_point(int64_t p_id) {
	if (selected_id == p_id) {
		return;
	}
	selected_id = p_id;
	_update_toolbar();
	CanvasItemEditor::get_singleton()->update_viewport();
}

bool PathGraph2DEditor::_drag_input(const Ref<InputEvent> &p_event) {
	const Ref<WaypointGraph2D> graph = node->get_graph();

	const Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		if (!dragging && mm->get_position().distance_to(pressed_at) >= 4 * EDSCALE) {
			dragging = true;
			drag_from = graph->get_point_position(selected_id);
			drag_data = graph->get("_data");
		}
		if (dragging) {
			graph->set_point_position(selected_id, _get_snapped_position(mm->get_position()));
		}
		return true;
	}

	const Ref<InputEventMouseButton> mb = p_event;
	const bool right_click = mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::RIGHT;
	if (right_click || ED_IS_SHORTCUT("canvas_item_editor/cancel_transform", p_event)) {
		_cancel_drag();
		return true;
	}
	if (mb.is_valid() && !mb->is_pressed() && mb->get_button_index() == MouseButton::LEFT) {
		const bool moved = dragging;
		pressed = false;
		dragging = false;
		if (moved) {
			_commit_change(TTR("Move Path Graph Point"), drag_data);
		}
		return true;
	}
	return false;
}

// Puts a point back that is being dragged.
void PathGraph2DEditor::_cancel_drag() {
	const bool moved = dragging;
	pressed = false;
	dragging = false;
	if (moved && node && node->get_graph().is_valid() && node->get_graph()->has_point(selected_id)) {
		node->get_graph()->set_point_position(selected_id, drag_from);
	}
}

void PathGraph2DEditor::_add_at(const Vector2 &p_screen_position) {
	const Ref<WaypointGraph2D> graph = node->get_graph();
	const Dictionary before = graph->get("_data");
	const Place place = _find_place_to_add(p_screen_position);

	if (place.point_id != 0) {
		if (place.point_id == selected_id) {
			_select_point(0); // The end of a road.
			return;
		}
		if (selected_id != 0) {
			graph->connect_points(selected_id, place.point_id);
			_commit_change(TTR("Connect Path Graph Points"), before);
		}
		_select_point(place.point_id);
		return;
	}

	const int64_t new_id = graph->add_point(place.position);
	if (place.from_id != 0) {
		const bool forward = graph->are_points_connected(place.from_id, place.to_id, false);
		const bool backward = graph->are_points_connected(place.to_id, place.from_id, false);
		graph->disconnect_points(place.from_id, place.to_id);
		if (forward) {
			graph->connect_points(place.from_id, new_id, false);
			graph->connect_points(new_id, place.to_id, false);
		}
		if (backward) {
			graph->connect_points(place.to_id, new_id, false);
			graph->connect_points(new_id, place.from_id, false);
		}
		_commit_change(TTR("Split Path Graph Connection"), before);
	} else {
		if (selected_id != 0) {
			graph->connect_points(selected_id, new_id);
		}
		_commit_change(TTR("Add Path Graph Point"), before);
	}
	_select_point(new_id);
}

// The first click is the start, the second one the end, the third one a new start.
void PathGraph2DEditor::_preview_path_at(const Vector2 &p_screen_position) {
	const Vector2 global_position = node->get_global_transform().xform(_get_screen_xform().affine_inverse().xform(p_screen_position));
	if (path_clicks == 1) {
		path_end = global_position;
		path_clicks = 2;
	} else {
		path_start = global_position;
		path_clicks = 1;
	}
	CanvasItemEditor::get_singleton()->update_viewport();
}

// False if there is nothing to delete.
bool PathGraph2DEditor::_delete_at(const Vector2 &p_screen_position) {
	const Ref<WaypointGraph2D> graph = node->get_graph();
	const Dictionary before = graph->get("_data");
	const int64_t id = _find_point_at(p_screen_position);
	if (id != 0) {
		graph->remove_point(id);
		_commit_change(TTR("Delete Path Graph Point"), before);
		return true;
	}
	Place place;
	if (_find_connection_at(p_screen_position, place)) {
		graph->disconnect_points(place.from_id, place.to_id);
		_commit_change(TTR("Delete Path Graph Connection"), before);
		return true;
	}
	return false;
}

// Both ways, one way, the other way, then both ways again.
void PathGraph2DEditor::_change_direction_at(const Vector2 &p_screen_position) {
	Place place;
	// At a point several connections meet, so none is meant.
	if (_find_point_at(p_screen_position) != 0 || !_find_connection_at(p_screen_position, place)) {
		return;
	}
	const Ref<WaypointGraph2D> graph = node->get_graph();
	const Dictionary before = graph->get("_data");
	const int64_t low_id = MIN(place.from_id, place.to_id);
	const int64_t high_id = MAX(place.from_id, place.to_id);
	const bool forward = graph->are_points_connected(low_id, high_id, false);
	const bool backward = graph->are_points_connected(high_id, low_id, false);
	if (forward && backward) {
		graph->disconnect_points(high_id, low_id, false);
	} else if (forward) {
		graph->disconnect_points(low_id, high_id);
		graph->connect_points(high_id, low_id, false);
	} else {
		graph->connect_points(low_id, high_id);
	}
	_commit_change(TTR("Change Path Graph Direction"), before);
}

// One undo step for what already happened to the graph. The whole graph comes back, so a deleted point has its number
// and its connections again.
void PathGraph2DEditor::_commit_change(const String &p_name, const Dictionary &p_before, UndoRedo::MergeMode p_merge_mode) {
	const Ref<WaypointGraph2D> graph = node->get_graph();
	const Dictionary after = graph->get("_data");
	if (after == p_before) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_name, p_merge_mode);
	undo_redo->add_do_property(graph.ptr(), "_data", after);
	undo_redo->add_undo_property(graph.ptr(), "_data", p_before);
	// Sets the same data again. That marks a graph with its own file as changed, so that it is saved with the scene.
	undo_redo->commit_action();
}

bool PathGraph2DEditor::forward_gui_input(const Ref<InputEvent> &p_event) {
	if (!_is_editable()) {
		_cancel_drag();
		return false;
	}
	if (pressed) {
		return _drag_input(p_event);
	}

	const Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_valid()) {
		const bool had_preview = add_preview;
		add_preview = mode == MODE_ADD || mm->is_command_or_control_pressed();
		mouse_position = mm->get_position();
		if (add_preview || had_preview) {
			CanvasItemEditor::get_singleton()->update_viewport();
		}
		return false;
	}

	if (mode == MODE_ADD && selected_id != 0 && ED_IS_SHORTCUT("canvas_item_editor/cancel_transform", p_event)) {
		_select_point(0); // The end of a road.
		return true;
	}

	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || !mb->is_pressed()) {
		return false;
	}
	if (mb->get_button_index() == MouseButton::RIGHT) {
		return _delete_at(mb->get_position());
	}
	if (mb->get_button_index() != MouseButton::LEFT) {
		return false;
	}

	if (mode == MODE_PREVIEW || mb->is_alt_pressed()) {
		_preview_path_at(mb->get_position());
		return true;
	}
	if (mode == MODE_ADD || mb->is_command_or_control_pressed()) {
		_add_at(mb->get_position());
		return true;
	}
	// A click beside the graph is taken too, else the 2D view would select another node.
	if (mode == MODE_DELETE) {
		_delete_at(mb->get_position());
		return true;
	}
	if (mode == MODE_DIRECTION) {
		_change_direction_at(mb->get_position());
		return true;
	}

	const int64_t id = _find_point_at(mb->get_position());
	_select_point(id);
	if (id == 0) {
		return false;
	}
	pressed = true;
	pressed_at = mb->get_position();
	return true;
}

void PathGraph2DEditor::_draw_ring(Control *p_overlay, int64_t p_id) const {
	const Transform2D screen_xform = _get_screen_xform();
	const Vector2 center = screen_xform.xform(node->get_graph()->get_point_position(p_id));
	const real_t radius = RING_RADIUS * _get_drawing_scale();
	p_overlay->draw_circle(center, radius, Color(0, 0, 0), false, 4 * EDSCALE, true);
	p_overlay->draw_circle(center, radius, Color(1, 1, 1), false, 2 * EDSCALE, true);
}

void PathGraph2DEditor::_draw_dashed_ring(Control *p_overlay, const Vector2 &p_position) const {
	const Vector2 center = _get_screen_xform().xform(p_position);
	const real_t radius = RING_RADIUS * _get_drawing_scale();
	constexpr int DASHES = 10;
	for (int i = 0; i < DASHES; i++) {
		const real_t angle = i * real_t(Math::TAU) / DASHES;
		p_overlay->draw_arc(center, radius, angle, angle + real_t(Math::TAU) / DASHES * 0.6f, 6, Color(1, 1, 1), 2 * EDSCALE, true);
	}
}

void PathGraph2DEditor::_draw_add_preview(Control *p_overlay) const {
	const Ref<WaypointGraph2D> graph = node->get_graph();
	const Place place = _find_place_to_add(mouse_position);
	const Transform2D screen_xform = _get_screen_xform();
	const real_t drawing_scale = _get_drawing_scale();
	const Vector2 center = screen_xform.xform(place.position);
	Color color = TileMapPathGraphStyle::get_walkable_color();
	color.a = 0.6;

	const bool on_connection = place.point_id == 0 && place.from_id != 0;
	if (selected_id != 0 && selected_id != place.point_id && !on_connection && graph->has_point(selected_id)) {
		p_overlay->draw_dashed_line(screen_xform.xform(graph->get_point_position(selected_id)), center, color, 3 * drawing_scale, 5 * drawing_scale);
	}
	if (place.point_id == 0) {
		p_overlay->draw_circle(center, 9 * drawing_scale, color, true, -1, true);
	}
	if (on_connection || (place.point_id != 0 && place.point_id != selected_id)) {
		_draw_dashed_ring(p_overlay, place.position);
	}
}

void PathGraph2DEditor::_draw_path_end(Control *p_overlay, const Vector2 &p_center, const Color &p_color, const String &p_text) const {
	p_overlay->draw_circle(p_center, 6 * EDSCALE, Color(0, 0, 0), false, 4 * EDSCALE, true);
	p_overlay->draw_circle(p_center, 6 * EDSCALE, p_color, false, 2 * EDSCALE, true);

	const Ref<Font> font = get_theme_font(SNAME("bold"), EditorStringName(EditorFonts));
	const int font_size = get_theme_font_size(SNAME("bold_size"), EditorStringName(EditorFonts));
	const Vector2 text_position = p_center + Vector2(10, 5) * EDSCALE;
	p_overlay->draw_string_outline(font, text_position, p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Math::round(5 * EDSCALE), Color(0, 0, 0));
	p_overlay->draw_string(font, text_position, p_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1));
}

void PathGraph2DEditor::_draw_path_preview(Control *p_overlay) const {
	// Without a size there is nothing to see, and asking for the way would print an error in every redraw.
	if (node->_is_scaled_to_zero()) {
		return;
	}
	// The color of the debug settings lets the picture below shine through. Over the green lines it has to be solid.
	Color color = GLOBAL_GET("debug/shapes/paths/geometry_color");
	color.a = 1;
	const Transform2D global_to_screen = _get_screen_xform() * node->get_global_transform().affine_inverse();

	if (path_clicks == 2) {
		const PackedVector2Array way = global_to_screen.xform(node->get_global_path(path_start, path_end));
		const real_t drawing_scale = _get_drawing_scale();
		if (way.size() > 1) {
			p_overlay->draw_polyline(way, Color(0, 0, 0), 7 * drawing_scale, true);
			p_overlay->draw_polyline(way, color, 4 * drawing_scale, true);
		}
		for (const Vector2 &place : way) {
			p_overlay->draw_circle(place, 5 * drawing_scale, Color(0, 0, 0), true, -1, true);
			p_overlay->draw_circle(place, 4 * drawing_scale, color, true, -1, true);
		}
		if (way.is_empty()) {
			_draw_path_end(p_overlay, global_to_screen.xform(path_end), Color(1, 0.7, 0.28), TTR("No path"));
		} else {
			_draw_path_end(p_overlay, global_to_screen.xform(path_end), color, TTR("End"));
		}
	}
	_draw_path_end(p_overlay, global_to_screen.xform(path_start), color, TTR("Start"));
}

void PathGraph2DEditor::forward_canvas_draw_over_viewport(Control *p_overlay) {
	if (!_is_editable()) {
		return;
	}
	if (path_clicks != 0) {
		_draw_path_preview(p_overlay);
	}
	if (selected_id != 0 && node->get_graph()->has_point(selected_id)) {
		_draw_ring(p_overlay, selected_id);
	}
	if (add_preview && !pressed) {
		_draw_add_preview(p_overlay);
	}
}

void PathGraph2DEditor::edit(PathGraph2D *p_node) {
	if (node == p_node) {
		return;
	}
	const Callable visibility_changed = callable_mp(this, &PathGraph2DEditor::_node_visibility_changed);
	if (node) {
		_cancel_drag();
		node->disconnect(SceneStringName(visibility_changed), visibility_changed);
	}
	node = p_node;
	selected_id = 0;
	add_preview = false;
	path_clicks = 0;
	if (node) {
		node->connect(SceneStringName(visibility_changed), visibility_changed);
	}
	_update_toolbar();
	CanvasItemEditor::get_singleton()->update_viewport();
}

PathGraph2DEditor::PathGraph2DEditor() {
	toolbar = memnew(HBoxContainer);
	add_child(toolbar);
	_add_mode_button(MODE_SELECT, TTRC("Select Points"));
	_add_mode_button(MODE_ADD, TTRC("Add Points"));
	_add_mode_button(MODE_DELETE, TTRC("Delete Points and Connections"));
	_add_mode_button(MODE_DIRECTION, TTRC("Change Direction"));
	_add_mode_button(MODE_PREVIEW, TTRC("Preview Path"));
	toolbar->add_child(memnew(VSeparator));

	clear_button = memnew(Button);
	clear_button->set_theme_type_variation(SceneStringName(FlatButton));
	clear_button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	clear_button->set_tooltip_text(TTRC("Clear Graph"));
	clear_button->set_accessibility_name(TTRC("Clear Graph"));
	clear_button->connect(SceneStringName(pressed), callable_mp(this, &PathGraph2DEditor::_ask_to_clear));
	toolbar->add_child(clear_button);

	clear_dialog = memnew(ConfirmationDialog);
	clear_dialog->set_flag(Window::FLAG_RESIZE_DISABLED, true);
	clear_dialog->set_title(TTRC("Please Confirm..."));
	clear_dialog->set_text(TTRC("Remove all points and connections?"));
	clear_dialog->connect(SceneStringName(confirmed), callable_mp(this, &PathGraph2DEditor::_clear_graph));
	add_child(clear_dialog);

	point_box = memnew(HBoxContainer);
	point_box->hide();
	toolbar->add_child(point_box);
	point_box->add_child(memnew(VSeparator));

	point_label = memnew(Label);
	point_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	point_box->add_child(point_label);

	Label *weight_label = memnew(Label);
	weight_label->set_text(TTRC("Weight"));
	point_box->add_child(weight_label);

	weight_spin = memnew(SpinBox);
	weight_spin->set_min(0);
	weight_spin->set_max(100);
	weight_spin->set_step(0.1);
	weight_spin->set_allow_greater(true);
	weight_spin->set_accessibility_name(TTRC("Weight"));
	weight_spin->connect(SceneStringName(value_changed), callable_mp(this, &PathGraph2DEditor::_weight_changed));
	point_box->add_child(weight_spin);

	disabled_check = memnew(CheckBox);
	disabled_check->set_text(TTRC("Disabled"));
	disabled_check->connect(SceneStringName(toggled), callable_mp(this, &PathGraph2DEditor::_disabled_toggled));
	point_box->add_child(disabled_check);

	create_graph_button = memnew(Button);
	create_graph_button->set_text(TTRC("Create Graph"));
	create_graph_button->hide();
	create_graph_button->connect(SceneStringName(pressed), callable_mp(this, &PathGraph2DEditor::_create_graph));
	add_child(create_graph_button);
}

void PathGraph2DEditorPlugin::edit(Object *p_object) {
	path_graph_editor->edit(Object::cast_to<PathGraph2D>(p_object));
}

bool PathGraph2DEditorPlugin::handles(Object *p_object) const {
	return Object::cast_to<PathGraph2D>(p_object) != nullptr;
}

void PathGraph2DEditorPlugin::make_visible(bool p_visible) {
	path_graph_editor->set_visible(p_visible);
	if (!p_visible) {
		path_graph_editor->edit(nullptr);
	}
}

PathGraph2DEditorPlugin::PathGraph2DEditorPlugin() {
	path_graph_editor = memnew(PathGraph2DEditor);
	CanvasItemEditor::get_singleton()->add_control_to_menu_panel(path_graph_editor);
	path_graph_editor->hide();
}
