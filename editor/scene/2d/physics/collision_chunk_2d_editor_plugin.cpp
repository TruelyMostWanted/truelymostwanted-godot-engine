/**************************************************************************/
/*  collision_chunk_2d_editor_plugin.cpp                                  */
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

#include "collision_chunk_2d_editor_plugin.h"

#include "core/input/input.h"
#include "core/math/geometry_2d.h"
#include "core/object/callable_mp.h"
#include "core/os/keyboard.h"
#include "editor/editor_data.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/scene/canvas_item_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/2d/physics/collision_chunk_2d.h"
#include "scene/2d/physics/collision_polygon_2d.h"
#include "scene/2d/polygon_2d.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/link_button.h"
#include "scene/gui/panel.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/resources/2d/capsule_shape_2d.h"
#include "scene/resources/2d/circle_shape_2d.h"
#include "scene/resources/2d/convex_polygon_shape_2d.h"
#include "scene/resources/2d/rectangle_shape_2d.h"
#include "scene/resources/style_box.h"
#include "scene/resources/style_box_flat.h"
#include "servers/rendering/rendering_server.h"

static const Color AREA_COLOR = Color::hex(0x70bafaff);
static const Color DISABLED_AREA_COLOR = Color::hex(0x8f8f8fff);
static const Color SINGLE_WALL_COLOR = Color::hex(0xff9f43ff);

// Counted by angle, as the cursors in `_update_hover()`.
static const Vector2 AREA_HANDLES[8] = {
	Vector2(1, 0),
	Vector2(1, 1),
	Vector2(0, 1),
	Vector2(-1, 1),
	Vector2(-1, 0),
	Vector2(-1, -1),
	Vector2(0, -1),
	Vector2(1, -1),
};

// The inspector shows so many walls that stay single, until a click shows all.
static const int SHOWN_SINGLE_WALLS = 3;

static String _get_wall_text(int p_count) {
	return vformat(TTRN("%d wall", "%d walls", p_count), p_count);
}

static String _get_shape_text(int p_count) {
	return vformat(TTRN("%d shape", "%d shapes", p_count), p_count);
}

// Empty for a shape without an area, such as a line.
static Vector<Vector2> _get_shape_outline(const Ref<Shape2D> &p_shape) {
	const RectangleShape2D *rectangle = Object::cast_to<RectangleShape2D>(p_shape.ptr());
	if (rectangle) {
		const Vector2 half = rectangle->get_size() * 0.5;
		return { -half, Vector2(half.x, -half.y), half, Vector2(-half.x, half.y) };
	}
	const ConvexPolygonShape2D *convex = Object::cast_to<ConvexPolygonShape2D>(p_shape.ptr());
	if (convex) {
		return convex->get_points();
	}

	const CircleShape2D *circle = Object::cast_to<CircleShape2D>(p_shape.ptr());
	const CapsuleShape2D *capsule = Object::cast_to<CapsuleShape2D>(p_shape.ptr());
	Vector<Vector2> outline;
	if (!circle && !capsule) {
		return outline;
	}
	const real_t radius = circle ? circle->get_radius() : capsule->get_radius();
	const real_t straight = circle ? real_t(0) : capsule->get_height() * real_t(0.5) - radius;
	const int steps = 32;
	for (int i = 0; i < steps; i++) {
		const real_t angle = i * real_t(Math::TAU) / steps;
		const Vector2 point = Vector2(Math::sin(angle), Math::cos(angle)) * radius;
		// The straight sides of a capsule lie between two points.
		if (straight > 0 && (i == steps / 4 || i == steps * 3 / 4)) {
			const Vector2 side = Vector2(0, i == steps / 4 ? straight : -straight);
			outline.push_back(point + side);
			outline.push_back(point - side);
		} else {
			outline.push_back(point + Vector2(0, point.y > 0 ? straight : -straight));
		}
	}
	return outline;
}

static void _draw_outline(Control *p_overlay, const Vector<Vector2> &p_outline, const Transform2D &p_transform) {
	if (p_outline.size() < 2) {
		return;
	}
	Vector<Vector2> points = p_transform.xform(p_outline);
	// A broken outline has no triangles, it only gets its border.
	const Vector<int> triangles = Geometry2D::triangulate_polygon(p_outline);
	if (!triangles.is_empty()) {
		RenderingServer::get_singleton()->canvas_item_add_triangle_array(p_overlay->get_canvas_item(), triangles, points, { Color(SINGLE_WALL_COLOR, 0.4) });
	}
	points.push_back(points[0]);
	p_overlay->draw_polyline(points, SINGLE_WALL_COLOR, Math::round(2 * EDSCALE));
}

void CollisionChunk2DEditor::_node_removed(Node *p_node) {
	if (p_node == node) {
		edit_handle = -1; // Nothing to give back, the node is gone.
		edit(nullptr);
	}
}

// No wall tells a chunk that it is new, or that it could be merged now.
void CollisionChunk2DEditor::_bake_all() {
	if (is_inside_tree()) {
		CollisionChunk2D::bake_all(get_tree());
	}
}

bool CollisionChunk2DEditor::_is_editable() const {
	if (!node || !node->is_visible_in_tree()) {
		return false;
	}
	const Viewport *viewport = node->get_viewport();
	return !viewport || viewport->is_visible_subviewport();
}

Transform2D CollisionChunk2DEditor::_get_overlay_transform() const {
	return CanvasItemEditor::get_singleton()->get_canvas_transform() * node->get_screen_transform();
}

void CollisionChunk2DEditor::_update_hover(const Vector2 &p_mouse_position) {
	const Transform2D to_overlay = _get_overlay_transform();
	int new_hover_handle = -1;
	// An area without a size has no direction to pull in.
	if (!Math::is_zero_approx(node->get_global_transform().determinant())) {
		for (int i = 0; i < 8; i++) {
			if (to_overlay.xform(AREA_HANDLES[i] * node->get_size() * 0.5).distance_to(p_mouse_position) < grab_threshold) {
				new_hover_handle = i;
				break;
			}
		}
	}
	if (new_hover_handle == hover_handle) {
		return;
	}
	hover_handle = new_hover_handle;

	if (hover_handle == -1) {
		CanvasItemEditor::get_singleton()->set_cursor_shape_override();
		return;
	}
	const CursorShape cursors[] = { CURSOR_HSIZE, CURSOR_FDIAGSIZE, CURSOR_VSIZE, CURSOR_BDIAGSIZE };
	const real_t angle = to_overlay.basis_xform(AREA_HANDLES[hover_handle]).angle();
	CanvasItemEditor::get_singleton()->set_cursor_shape_override(cursors[Math::posmod(int(Math::round(angle / (Math::PI / 4))), 4)]);
}

void CollisionChunk2DEditor::_begin_drag() {
	edit_handle = hover_handle;
	original_transform = node->get_global_transform();
	original_position = node->get_position();
	original_size = node->get_size();
	drag_point = AREA_HANDLES[edit_handle] * original_size * 0.5;
}

void CollisionChunk2DEditor::_drag_to(const Vector2 &p_mouse_position) {
	CanvasItemEditor *canvas_item_editor = CanvasItemEditor::get_singleton();
	const Vector2 point = canvas_item_editor->get_canvas_item_manipulator()->snap_point(canvas_item_editor->get_canvas_transform().affine_inverse().xform(p_mouse_position));
	const Transform2D to_viewport = node->get_viewport()->get_popup_base_transform() * node->get_canvas_transform() * original_transform;
	drag_point = to_viewport.affine_inverse().xform(point);
	_resize_area();
}

// The other side stays. With Alt, both sides move.
void CollisionChunk2DEditor::_resize_area() {
	const Vector2 &handle = AREA_HANDLES[edit_handle];
	Vector2 new_size = original_size;
	if (handle.x != 0) {
		new_size.x = drag_point.x * handle.x * 2;
	}
	if (handle.y != 0) {
		new_size.y = drag_point.y * handle.y * 2;
	}

	Vector2 center;
	if (!Input::get_singleton()->is_key_pressed(Key::ALT)) {
		center = (new_size - original_size) * 0.25 * handle;
		new_size = (new_size + original_size) * 0.5;
	}
	node->set_size(new_size.abs());
	node->set_global_position(original_transform.xform(center));
	_bake_all(); // Another chunk may get a wall now.
	plugin->update_overlays();
}

void CollisionChunk2DEditor::_end_drag() {
	edit_handle = -1;
	const Vector2 new_size = node->get_size();
	const Vector2 new_position = node->get_position();
	if (new_size == original_size && new_position == original_position) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Resize Collision Chunk"));
	undo_redo->add_do_method(node, "set_size", new_size);
	undo_redo->add_do_method(node, "set_position", new_position);
	undo_redo->add_undo_method(node, "set_size", original_size);
	undo_redo->add_undo_method(node, "set_position", original_position);
	undo_redo->commit_action();
}

void CollisionChunk2DEditor::_cancel_drag() {
	edit_handle = -1;
	node->set_size(original_size);
	node->set_position(original_position);
	_bake_all();
	plugin->update_overlays();
}

bool CollisionChunk2DEditor::forward_canvas_gui_input(const Ref<InputEvent> &p_event) {
	if (!_is_editable()) {
		return false;
	}

	const Ref<InputEventMouseButton> mouse_button = p_event;
	if (mouse_button.is_valid()) {
		if (mouse_button->get_button_index() == MouseButton::LEFT) {
			if (mouse_button->is_pressed()) {
				_update_hover(mouse_button->get_position());
				if (hover_handle == -1) {
					return false;
				}
				_begin_drag();
				return true;
			}
			if (edit_handle != -1) {
				_end_drag();
				return true;
			}
		} else if (edit_handle != -1 && mouse_button->get_button_index() == MouseButton::RIGHT && mouse_button->is_pressed()) {
			_cancel_drag();
			return true;
		}
		return false;
	}

	const Ref<InputEventMouseMotion> mouse_motion = p_event;
	if (mouse_motion.is_valid() && mouse_motion->get_device() != InputEvent::DEVICE_ID_EMULATION) {
		if (edit_handle == -1) {
			_update_hover(mouse_motion->get_position());
			return false;
		}
		_drag_to(mouse_motion->get_position());
		return true;
	}

	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && edit_handle != -1 && !key->is_echo()) {
		if (key->get_keycode() == Key::ALT) {
			_resize_area();
		} else if (ED_IS_SHORTCUT("canvas_item_editor/cancel_transform", p_event)) {
			_cancel_drag();
			return true;
		}
		return false;
	}

	const Ref<InputEventScreenTouch> touch = p_event;
	if (touch.is_valid()) {
		if (touch->is_pressed()) {
			if (edit_handle == -1) {
				_update_hover(touch->get_position());
				if (hover_handle != -1) {
					_begin_drag();
					return true;
				}
			}
		} else if (edit_handle != -1) {
			_end_drag();
			hover_handle = -1;
			return true;
		}
		return false;
	}

	const Ref<InputEventScreenDrag> screen_drag = p_event;
	if (screen_drag.is_valid() && edit_handle != -1) {
		_drag_to(screen_drag->get_position());
		return true;
	}

	return false;
}

void CollisionChunk2DEditor::_draw_single_wall(Control *p_overlay, StaticBody2D *p_body) const {
	const Transform2D to_overlay = CanvasItemEditor::get_singleton()->get_canvas_transform() * p_body->get_screen_transform();

	List<uint32_t> owners;
	p_body->get_shape_owners(&owners);
	for (const uint32_t owner : owners) {
		const Transform2D shape_transform = to_overlay * p_body->shape_owner_get_transform(owner);
		const CollisionPolygon2D *polygon = Object::cast_to<CollisionPolygon2D>(p_body->shape_owner_get_owner(owner));
		if (polygon) {
			_draw_outline(p_overlay, polygon->get_polygon(), shape_transform);
			continue;
		}
		for (int i = 0; i < p_body->shape_owner_get_shape_count(owner); i++) {
			const Ref<Shape2D> shape = p_body->shape_owner_get_shape(owner, i);
			const Vector<Vector2> outline = _get_shape_outline(shape);
			if (!outline.is_empty()) {
				_draw_outline(p_overlay, outline, shape_transform);
			} else if (shape.is_valid()) {
				p_overlay->draw_set_transform_matrix(shape_transform);
				shape->draw(p_overlay->get_canvas_item(), SINGLE_WALL_COLOR);
				p_overlay->draw_set_transform_matrix(Transform2D());
			}
		}
	}

	if (!node->is_baking_polygons()) {
		return;
	}
	for (int i = 0; i < p_body->get_child_count(); i++) {
		const Polygon2D *painted = Object::cast_to<Polygon2D>(p_body->get_child(i));
		if (painted && painted->is_visible() && !painted->get_invert() && painted->get_polygons().is_empty()) {
			Vector<Vector2> outline = painted->get_polygon();
			outline.resize(MAX(0, outline.size() - painted->get_internal_vertex_count()));
			_draw_outline(p_overlay, outline, to_overlay * painted->get_transform().translated_local(painted->get_offset()));
		}
	}
}

String CollisionChunk2DEditor::_get_label() const {
	if (!node->is_enabled()) {
		return TTR("Off");
	}
	const int wall_count = node->get_merged_bodies().size();
	const int single_count = node->get_skipped_bodies().size();
	if (wall_count == 0 && single_count == 0) {
		return TTR("Nothing to merge");
	}
	const String single = vformat(TTRN("%d stays single", "%d stay single", single_count), single_count);
	return _get_wall_text(wall_count) + ", " + _get_shape_text(node->get_shape_count()) + ", " + single;
}

void CollisionChunk2DEditor::forward_canvas_draw_over_viewport(Control *p_overlay) {
	if (!_is_editable()) {
		return;
	}

	for (const Variant &single : node->get_skipped_bodies()) {
		StaticBody2D *body = Object::cast_to<StaticBody2D>(single);
		// An undone wall may wait for the next build.
		if (body && body->is_inside_tree() && body->is_visible_in_tree()) {
			_draw_single_wall(p_overlay, body);
		}
	}

	const Transform2D to_overlay = _get_overlay_transform();
	const Vector2 half = node->get_size() * 0.5;
	const Vector2 corners[4] = { to_overlay.xform(-half), to_overlay.xform(Vector2(half.x, -half.y)), to_overlay.xform(half), to_overlay.xform(Vector2(-half.x, half.y)) };
	Rect2 rect(corners[0], Vector2());
	for (int i = 0; i < 4; i++) {
		const Vector2 &next = corners[(i + 1) % 4];
		rect.expand_to(next);
		// Close up, a big area has longer dashes, not more of them.
		const real_t dash = MAX(real_t(6 * EDSCALE), corners[i].distance_to(next) / 2000);
		p_overlay->draw_dashed_line(corners[i], next, node->is_enabled() ? AREA_COLOR : DISABLED_AREA_COLOR, Math::round(2 * EDSCALE), dash);
	}

	const Ref<Texture2D> handle_icon = get_editor_theme_icon(SNAME("EditorHandle"));
	for (const Vector2 &handle : AREA_HANDLES) {
		p_overlay->draw_texture(handle_icon, (to_overlay.xform(handle * half) - handle_icon->get_size() * 0.5).round());
	}

	const Ref<StyleBox> panel = get_theme_stylebox(SceneStringName(panel), SNAME("TooltipPanel"));
	const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const String text = _get_label();
	const Vector2 text_size = font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size);
	const Rect2 label(Vector2(rect.position.x, rect.get_end().y + 10 * EDSCALE).round(), text_size + panel->get_minimum_size());
	p_overlay->draw_style_box(panel, label);
	const Vector2 text_position = label.position + panel->get_offset() + Vector2(0, font->get_ascent(font_size));
	p_overlay->draw_string(font, text_position, text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, get_theme_color(SceneStringName(font_color), SNAME("TooltipLabel")));
}

void CollisionChunk2DEditor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			get_tree()->connect("node_removed", callable_mp(this, &CollisionChunk2DEditor::_node_removed));
			// The first one comes after an action, the other one after undo and redo.
			EditorUndoRedoManager::get_singleton()->connect("history_changed", callable_mp(this, &CollisionChunk2DEditor::_bake_all));
			EditorUndoRedoManager::get_singleton()->connect("version_changed", callable_mp(this, &CollisionChunk2DEditor::_bake_all));
		} break;

		case NOTIFICATION_EXIT_TREE: {
			get_tree()->disconnect("node_removed", callable_mp(this, &CollisionChunk2DEditor::_node_removed));
			EditorUndoRedoManager::get_singleton()->disconnect("history_changed", callable_mp(this, &CollisionChunk2DEditor::_bake_all));
			EditorUndoRedoManager::get_singleton()->disconnect("version_changed", callable_mp(this, &CollisionChunk2DEditor::_bake_all));
		} break;

		case EditorSettings::NOTIFICATION_EDITOR_SETTINGS_CHANGED: {
			if (EditorSettings::get_singleton()->check_changed_settings_in_group("editors/polygon_editor")) {
				grab_threshold = EDITOR_GET("editors/polygon_editor/point_grab_radius");
			}
		} break;

		case NOTIFICATION_WM_WINDOW_FOCUS_OUT: {
			if (edit_handle != -1) {
				_end_drag();
			}
		} break;
	}
}

void CollisionChunk2DEditor::edit(CollisionChunk2D *p_node) {
	if (p_node == node) {
		return;
	}
	const Callable update_overlays = callable_mp(plugin, &EditorPlugin::update_overlays);
	if (node) {
		if (edit_handle != -1) {
			_cancel_drag();
		}
		if (hover_handle != -1) {
			hover_handle = -1;
			CanvasItemEditor::get_singleton()->set_cursor_shape_override();
		}
		node->disconnect(SNAME("baked"), update_overlays);
	}
	node = p_node;
	if (node) {
		node->connect(SNAME("baked"), update_overlays);
	}
	plugin->update_overlays();
}

CollisionChunk2DEditor::CollisionChunk2DEditor(EditorPlugin *p_plugin) {
	plugin = p_plugin;
	grab_threshold = EDITOR_GET("editors/polygon_editor/point_grab_radius");
}

String CollisionChunk2DInfo::_get_reason(const CollisionChunk2D *p_chunk, const StaticBody2D *p_body) {
	switch (p_chunk->get_skip_detail(p_body)) {
		case CollisionChunk2D::SKIP_DETAIL_SCRIPT:
			return TTR("has a script");
		case CollisionChunk2D::SKIP_DETAIL_METADATA:
			return TTR("metadata");
		case CollisionChunk2D::SKIP_DETAIL_NODE_TAG:
			return TTR("a node tag");
		case CollisionChunk2D::SKIP_DETAIL_SIGNAL:
			return TTR("a signal");
		case CollisionChunk2D::SKIP_DETAIL_EXCEPTION:
			return TTR("a collision exception");
		case CollisionChunk2D::SKIP_DETAIL_SHAPE_IN_GROUP:
			return TTR("a shape in a group");
		case CollisionChunk2D::SKIP_DETAIL_PICKABLE:
			return TTR("can be picked");
		case CollisionChunk2D::SKIP_DETAIL_ROUND:
			return TTR("has a round shape");
		case CollisionChunk2D::SKIP_DETAIL_LINE:
			return TTR("a line");
		case CollisionChunk2D::SKIP_DETAIL_BROKEN:
			return TTR("a broken shape");
		case CollisionChunk2D::SKIP_DETAIL_NO_SHAPE:
			return TTR("no shape");
		case CollisionChunk2D::SKIP_DETAIL_TWO_GROUPS:
			return TTR("is in two listed groups");
		case CollisionChunk2D::SKIP_DETAIL_GROUP_NOT_LISTED: {
			const TypedArray<StringName> listed = p_chunk->get_collider_groups();
			List<Node::GroupInfo> groups;
			p_body->get_groups(&groups);
			for (const Node::GroupInfo &group : groups) {
				if (!String(group.name).begins_with("_") && !listed.has(group.name)) {
					return vformat(TTR(U"group “%s” is not listed"), group.name);
				}
			}
			return String(); // It changed since the last build. The next one comes at once.
		}
		case CollisionChunk2D::SKIP_DETAIL_NONE:
			break;
	}

	switch (p_chunk->get_skip_reason(p_body)) {
		case CollisionChunk2D::SKIP_REASON_OTHER_CHUNK:
			return TTR("belongs to another chunk");
		case CollisionChunk2D::SKIP_REASON_ONE_WAY:
			return TTR("is a one-way platform");
		case CollisionChunk2D::SKIP_REASON_DISABLED:
			return TTR("is switched off");
		case CollisionChunk2D::SKIP_REASON_SURFACE_VELOCITY:
			return TTR("is a conveyor belt");
		case CollisionChunk2D::SKIP_REASON_CHANGED:
			return TTR("has changed");
		case CollisionChunk2D::SKIP_REASON_NO_GAIN:
			return TTR("saves no shape");
		default:
			return String();
	}
}

LineEdit *CollisionChunk2DInfo::_add_number(VBoxContainer *p_parent, const String &p_name) {
	HBoxContainer *row = memnew(HBoxContainer);
	p_parent->add_child(row);

	Label *label = memnew(Label(p_name));
	label->set_h_size_flags(SIZE_EXPAND_FILL);
	label->set_clip_text(true);
	row->add_child(label);

	LineEdit *edit = memnew(LineEdit);
	edit->set_h_size_flags(SIZE_EXPAND_FILL);
	edit->set_editable(false);
	edit->set_accessibility_name(p_name);
	row->add_child(edit);
	return edit;
}

PanelContainer *CollisionChunk2DInfo::_add_list(VBoxContainer *p_parent, VBoxContainer *&r_list) {
	PanelContainer *panel = memnew(PanelContainer);
	p_parent->add_child(panel);
	r_list = memnew(VBoxContainer);
	panel->add_child(r_list);
	return panel;
}

void CollisionChunk2DInfo::_add_row(VBoxContainer *p_list, Control *p_icon, Control *p_name, const String &p_text, const Color &p_color) {
	HBoxContainer *row = memnew(HBoxContainer);
	p_list->add_child(row);

	HBoxContainer *name_box = memnew(HBoxContainer);
	name_box->set_h_size_flags(SIZE_EXPAND_FILL);
	row->add_child(name_box);
	p_icon->set_v_size_flags(SIZE_SHRINK_CENTER);
	name_box->add_child(p_icon);
	p_name->set_h_size_flags(SIZE_EXPAND_FILL);
	name_box->add_child(p_name);

	Label *label = memnew(Label(p_text));
	label->set_h_size_flags(SIZE_EXPAND_FILL);
	label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	label->set_tooltip_text(p_text);
	label->set_mouse_filter(MOUSE_FILTER_PASS);
	label->add_theme_color_override(SceneStringName(font_color), p_color);
	row->add_child(label);
}

void CollisionChunk2DInfo::_add_group(const CollisionChunk2D *p_chunk, int p_index, const StringName &p_group) {
	Ref<StyleBoxFlat> square;
	square.instantiate();
	square->set_bg_color(CollisionChunk2D::get_group_color(p_index));
	square->set_corner_radius_all(Math::round(2 * EDSCALE));
	Panel *icon = memnew(Panel);
	icon->set_custom_minimum_size(Size2(12, 12) * EDSCALE);
	icon->add_theme_style_override(SceneStringName(panel), square);

	Label *label = memnew(Label(p_index < 0 ? TTR("No group") : String(p_group)));
	label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);

	const int wall_count = p_chunk->get_group_wall_count(p_group);
	String text = _get_wall_text(wall_count);
	if (wall_count > 0) {
		text += ", " + _get_shape_text(p_chunk->get_group_shape_count(p_group));
	}
	// A listed name without walls is often a typing error.
	const bool is_warning = wall_count == 0 && p_index >= 0;
	_add_row(groups_list, icon, label, text, is_warning ? get_theme_color(SNAME("warning_color"), EditorStringName(Editor)) : get_theme_color(SceneStringName(font_color), SNAME("Label")));
}

void CollisionChunk2DInfo::_add_wall_row(const String &p_name, const String &p_text, const Callable &p_on_pressed) {
	TextureRect *icon = memnew(TextureRect);
	icon->set_texture(get_editor_theme_icon(SNAME("StaticBody2D")));
	icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);

	LinkButton *button = memnew(LinkButton);
	button->set_text(p_name);
	button->set_underline_mode(LinkButton::UNDERLINE_MODE_ON_HOVER);
	button->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	button->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("accent_color"), EditorStringName(Editor)));
	// The inspector may delete this row.
	button->connect(SceneStringName(pressed), p_on_pressed, CONNECT_DEFERRED);
	_add_row(single_list, icon, button, p_text, get_theme_color(SceneStringName(font_color), SNAME("Label")));
}

void CollisionChunk2DInfo::_queue_update() {
	if (!is_update_queued) {
		is_update_queued = true;
		callable_mp(this, &CollisionChunk2DInfo::_update).call_deferred();
	}
}

void CollisionChunk2DInfo::_update() {
	is_update_queued = false;
	const CollisionChunk2D *chunk = ObjectDB::get_instance<CollisionChunk2D>(chunk_id);
	if (!chunk || !is_inside_tree()) {
		return;
	}
	for (VBoxContainer *list : { groups_list, single_list }) {
		while (list->get_child_count() > 0) {
			Node *row = list->get_child(0);
			list->remove_child(row);
			row->queue_free();
		}
	}

	const int shape_count = chunk->get_shape_count();
	const int before_count = chunk->get_single_shape_count();
	// Painted walls have no shape before.
	shapes_edit->set_text(before_count > shape_count ? vformat(TTR("%d instead of %d"), shape_count, before_count) : itos(shape_count));
	walls_edit->set_text(itos(chunk->get_merged_bodies().size()));

	const TypedArray<StringName> groups = chunk->get_collider_groups();
	groups_panel->set_visible(!groups.is_empty());
	if (!groups.is_empty()) {
		_add_group(chunk, -1, StringName());
	}
	for (int i = 0; i < groups.size(); i++) {
		const StringName group = groups[i];
		if (!group.is_empty() && !String(group).begins_with("_") && groups.find(group) == i) {
			_add_group(chunk, i, group);
		}
	}

	const TypedArray<StaticBody2D> single = chunk->get_skipped_bodies();
	single_edit->set_text(itos(single.size()));
	single_panel->set_visible(!single.is_empty());
	const int shown_count = is_showing_all ? single.size() : MIN(single.size(), SHOWN_SINGLE_WALLS);
	for (int i = 0; i < shown_count; i++) {
		const StaticBody2D *body = Object::cast_to<StaticBody2D>(single[i]);
		if (body) {
			_add_wall_row(body->get_name(), _get_reason(chunk, body), callable_mp(this, &CollisionChunk2DInfo::_select_wall).bind(body->get_instance_id()));
		}
	}
	if (shown_count < single.size()) {
		_add_wall_row("...", vformat(TTR("%d more"), single.size() - shown_count), callable_mp(this, &CollisionChunk2DInfo::_show_all));
	}
}

void CollisionChunk2DInfo::_select_wall(ObjectID p_body) {
	StaticBody2D *body = ObjectDB::get_instance<StaticBody2D>(p_body);
	if (body && body->is_inside_tree()) {
		EditorSelection *selection = EditorNode::get_singleton()->get_editor_selection();
		selection->clear();
		selection->add_node(body);
	}
}

void CollisionChunk2DInfo::_show_all() {
	is_showing_all = true;
	_update();
}

void CollisionChunk2DInfo::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			const Ref<StyleBox> panel = get_theme_stylebox(SNAME("child_bg"), SNAME("EditorProperty"));
			groups_panel->add_theme_style_override(SceneStringName(panel), panel);
			single_panel->add_theme_style_override(SceneStringName(panel), panel);
			_queue_update();
		} break;
	}
}

CollisionChunk2DInfo::CollisionChunk2DInfo(CollisionChunk2D *p_chunk) {
	chunk_id = p_chunk->get_instance_id();
	set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED); // Names of nodes and groups stay as they are.

	EditorInspectorSection *section = memnew(EditorInspectorSection);
	section->setup("merged", TTR("Merged"), this, Color(0, 0, 0), true);
	section->unfold();
	add_child(section);

	VBoxContainer *rows = section->get_vbox();
	shapes_edit = _add_number(rows, TTR("Shapes"));
	walls_edit = _add_number(rows, TTR("Walls"));
	groups_panel = _add_list(rows, groups_list);
	single_edit = _add_number(rows, TTR("Stay Single"));
	single_panel = _add_list(rows, single_list);

	p_chunk->connect(SNAME("baked"), callable_mp(this, &CollisionChunk2DInfo::_queue_update));
}

bool EditorInspectorPluginCollisionChunk2D::can_handle(Object *p_object) {
	return Object::cast_to<CollisionChunk2D>(p_object) != nullptr;
}

bool EditorInspectorPluginCollisionChunk2D::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path == "bake_polygons") { // The last property of the class.
		add_property_editor(String(), memnew(CollisionChunk2DInfo(Object::cast_to<CollisionChunk2D>(p_object))), true);
	}
	return false;
}

void CollisionChunk2DEditorPlugin::edit(Object *p_object) {
	collision_chunk_2d_editor->edit(Object::cast_to<CollisionChunk2D>(p_object));
}

bool CollisionChunk2DEditorPlugin::handles(Object *p_object) const {
	return Object::cast_to<CollisionChunk2D>(p_object) != nullptr;
}

void CollisionChunk2DEditorPlugin::make_visible(bool p_visible) {
	if (!p_visible) {
		edit(nullptr);
	}
}

CollisionChunk2DEditorPlugin::CollisionChunk2DEditorPlugin() {
	collision_chunk_2d_editor = memnew(CollisionChunk2DEditor(this));
	EditorNode::get_singleton()->get_gui_base()->add_child(collision_chunk_2d_editor);

	Ref<EditorInspectorPluginCollisionChunk2D> inspector_plugin;
	inspector_plugin.instantiate();
	add_inspector_plugin(inspector_plugin);
}
