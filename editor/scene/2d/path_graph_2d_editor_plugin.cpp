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

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/scene/canvas_item_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"

// The ring around a point, in the space of the node, where the point has a radius of 9.5.
static constexpr real_t RING_RADIUS = 14;

void PathGraph2DEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			mode_buttons[MODE_SELECT]->set_button_icon(get_editor_theme_icon(SNAME("CurveEdit")));
			create_graph_button->set_button_icon(get_editor_theme_icon(SNAME("PathGraph2D")));
		} break;

		case NOTIFICATION_READY: {
			get_tree()->connect("node_removed", callable_mp(this, &PathGraph2DEditor::_node_removed));
			// The node emits it after every change of its graph.
			get_tree()->connect(SceneStringName(node_configuration_warning_changed), callable_mp(this, &PathGraph2DEditor::_node_changed));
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

void PathGraph2DEditor::_update_toolbar() {
	const bool has_graph = node && node->get_graph().is_valid();
	toolbar->set_visible(has_graph);
	create_graph_button->set_visible(node && !has_graph);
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

// One undo step for what already happened to the graph. The whole graph comes back, so a deleted point has its number
// and its connections again.
void PathGraph2DEditor::_commit_change(const String &p_name, const Dictionary &p_before) {
	const Ref<WaypointGraph2D> graph = node->get_graph();
	const Dictionary after = graph->get("_data");
	if (after == p_before) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_name);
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

	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_null() || !mb->is_pressed() || mb->get_button_index() != MouseButton::LEFT) {
		return false;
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

void PathGraph2DEditor::forward_canvas_draw_over_viewport(Control *p_overlay) {
	if (!_is_editable()) {
		return;
	}
	if (selected_id != 0 && node->get_graph()->has_point(selected_id)) {
		_draw_ring(p_overlay, selected_id);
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
