/**************************************************************************/
/*  collision_chunk_3d_editor_plugin.cpp                                  */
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

#include "collision_chunk_3d_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/editor_data.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/physics/collision_chunk_3d.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/link_button.h"
#include "scene/gui/panel.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/style_box.h"
#include "scene/resources/style_box_flat.h"

// The inspector shows so many walls that stay single, until a click shows all.
static const int SHOWN_SINGLE_WALLS = 3;

static String _get_wall_text(int p_count) {
	return vformat(TTRN("%d wall", "%d walls", p_count), p_count);
}

static String _get_shape_text(int p_count) {
	return vformat(TTRN("%d shape", "%d shapes", p_count), p_count);
}

String CollisionChunk3DInfo::_get_reason(const CollisionChunk3D *p_chunk, const StaticBody3D *p_body) {
	switch (p_chunk->get_skip_detail(p_body)) {
		case CollisionChunk3D::SKIP_DETAIL_SCRIPT:
			return TTR("has a script");
		case CollisionChunk3D::SKIP_DETAIL_METADATA:
			return TTR("has metadata");
		case CollisionChunk3D::SKIP_DETAIL_NODE_TAG:
			return TTR("has a node tag");
		case CollisionChunk3D::SKIP_DETAIL_SIGNAL:
			return TTR("has a connected signal");
		case CollisionChunk3D::SKIP_DETAIL_EXCEPTION:
			return TTR("has a collision exception");
		case CollisionChunk3D::SKIP_DETAIL_SHAPE_IN_GROUP:
			return TTR("has a shape in a group");
		case CollisionChunk3D::SKIP_DETAIL_NO_BOX:
			return TTR("has a shape that is not a box");
		case CollisionChunk3D::SKIP_DETAIL_BROKEN:
			return TTR("has a skewed or flat box");
		case CollisionChunk3D::SKIP_DETAIL_NO_SHAPE:
			return TTR("has no shape");
		case CollisionChunk3D::SKIP_DETAIL_TWO_GROUPS:
			return TTR("is in two listed groups");
		case CollisionChunk3D::SKIP_DETAIL_GROUP_NOT_LISTED: {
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
		case CollisionChunk3D::SKIP_DETAIL_NONE:
			break;
	}

	switch (p_chunk->get_skip_reason(p_body)) {
		case CollisionChunk3D::SKIP_REASON_OUTSIDE:
			return TTR("is outside the area");
		case CollisionChunk3D::SKIP_REASON_OTHER_CHUNK:
			return TTR("belongs to another chunk");
		case CollisionChunk3D::SKIP_REASON_DISABLED:
			return TTR("has a switched-off shape");
		case CollisionChunk3D::SKIP_REASON_SURFACE_VELOCITY:
			return TTR("is a conveyor belt");
		case CollisionChunk3D::SKIP_REASON_CHANGED:
			return TTR("changed in the game");
		case CollisionChunk3D::SKIP_REASON_NO_GAIN:
			return TTR("has no box to join");
		default:
			return String();
	}
}

LineEdit *CollisionChunk3DInfo::_add_number(VBoxContainer *p_parent, const String &p_name) {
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

PanelContainer *CollisionChunk3DInfo::_add_list(VBoxContainer *p_parent, VBoxContainer *&r_list) {
	PanelContainer *panel = memnew(PanelContainer);
	p_parent->add_child(panel);
	r_list = memnew(VBoxContainer);
	panel->add_child(r_list);
	return panel;
}

void CollisionChunk3DInfo::_add_row(VBoxContainer *p_list, Control *p_icon, Control *p_name, const String &p_text, const Color &p_color) {
	HBoxContainer *row = memnew(HBoxContainer);
	p_list->add_child(row);

	HBoxContainer *name_box = memnew(HBoxContainer);
	name_box->set_h_size_flags(SIZE_EXPAND_FILL);
	row->add_child(name_box);
	p_icon->set_v_size_flags(SIZE_SHRINK_CENTER);
	name_box->add_child(p_icon);
	p_name->set_h_size_flags(SIZE_EXPAND_FILL);
	p_name->set_v_size_flags(SIZE_SHRINK_CENTER); // A `LinkButton` draws its text at the top.
	name_box->add_child(p_name);

	Label *label = memnew(Label(p_text));
	label->set_h_size_flags(SIZE_EXPAND_FILL);
	label->set_stretch_ratio(1.5);
	// A long reason takes a second line in a narrow dock.
	label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	label->set_custom_minimum_size(Size2(100 * EDSCALE, 0));
	label->set_tooltip_text(p_text);
	label->set_mouse_filter(MOUSE_FILTER_PASS);
	label->add_theme_color_override(SceneStringName(font_color), p_color);
	row->add_child(label);
}

void CollisionChunk3DInfo::_add_group(const CollisionChunk3D *p_chunk, int p_index, const StringName &p_group) {
	Ref<StyleBoxFlat> square;
	square.instantiate();
	square->set_bg_color(CollisionChunk3D::get_group_color(p_index));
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
	// A listed name without walls is often a typing error. A chunk that is switched off has no walls at all.
	const bool is_warning = wall_count == 0 && p_index >= 0 && p_chunk->is_enabled();
	_add_row(groups_list, icon, label, text, is_warning ? get_theme_color(SNAME("warning_color"), EditorStringName(Editor)) : get_theme_color(SceneStringName(font_color), SNAME("Label")));
}

void CollisionChunk3DInfo::_add_wall_row(const String &p_name, const String &p_text, const Callable &p_on_pressed) {
	TextureRect *icon = memnew(TextureRect);
	icon->set_texture(get_editor_theme_icon(SNAME("StaticBody3D")));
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

void CollisionChunk3DInfo::_queue_update() {
	if (!is_update_queued) {
		is_update_queued = true;
		callable_mp(this, &CollisionChunk3DInfo::_update).call_deferred();
	}
}

void CollisionChunk3DInfo::_update() {
	is_update_queued = false;
	const CollisionChunk3D *chunk = ObjectDB::get_instance<CollisionChunk3D>(chunk_id);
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

	const TypedArray<StaticBody3D> single = chunk->get_skipped_bodies();
	single_edit->set_text(itos(single.size()));
	single_panel->set_visible(!single.is_empty());
	const int shown_count = is_showing_all ? single.size() : MIN(single.size(), SHOWN_SINGLE_WALLS);
	for (int i = 0; i < shown_count; i++) {
		const StaticBody3D *body = Object::cast_to<StaticBody3D>(single[i]);
		if (body) {
			_add_wall_row(body->get_name(), _get_reason(chunk, body), callable_mp(this, &CollisionChunk3DInfo::_select_wall).bind(body->get_instance_id()));
		}
	}
	if (shown_count < single.size()) {
		_add_wall_row("...", vformat(TTR("%d more"), single.size() - shown_count), callable_mp(this, &CollisionChunk3DInfo::_show_all));
	}
}

void CollisionChunk3DInfo::_select_wall(ObjectID p_body) {
	StaticBody3D *body = ObjectDB::get_instance<StaticBody3D>(p_body);
	if (body && body->is_inside_tree()) {
		EditorSelection *selection = EditorNode::get_singleton()->get_editor_selection();
		selection->clear();
		selection->add_node(body);
	}
}

void CollisionChunk3DInfo::_show_all() {
	is_showing_all = true;
	_update();
}

void CollisionChunk3DInfo::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			const Ref<StyleBox> panel = get_theme_stylebox(SNAME("child_bg"), SNAME("EditorProperty"));
			groups_panel->add_theme_style_override(SceneStringName(panel), panel);
			single_panel->add_theme_style_override(SceneStringName(panel), panel);
			_queue_update();
		} break;
	}
}

CollisionChunk3DInfo::CollisionChunk3DInfo(CollisionChunk3D *p_chunk) {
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

	p_chunk->connect(SNAME("baked"), callable_mp(this, &CollisionChunk3DInfo::_queue_update));
}

bool EditorInspectorPluginCollisionChunk3D::can_handle(Object *p_object) {
	return Object::cast_to<CollisionChunk3D>(p_object) != nullptr;
}

bool EditorInspectorPluginCollisionChunk3D::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path == "collider_groups") { // The last property of the class.
		add_property_editor(String(), memnew(CollisionChunk3DInfo(Object::cast_to<CollisionChunk3D>(p_object))), true);
	}
	return false;
}

// No wall tells a chunk that it is new, or that it could be merged now.
void CollisionChunk3DEditorPlugin::_bake_all() {
	if (is_inside_tree()) {
		CollisionChunk3D::bake_all(get_tree());
	}
}

void CollisionChunk3DEditorPlugin::_update_overlays() {
	update_overlays();
}

String CollisionChunk3DEditorPlugin::_get_label(const CollisionChunk3D *p_chunk) {
	if (!p_chunk->is_enabled()) {
		return TTR("Off");
	}
	const int wall_count = p_chunk->get_merged_bodies().size();
	const int single_count = p_chunk->get_skipped_bodies().size();
	if (wall_count == 0 && single_count == 0) {
		return TTR("Nothing to merge");
	}
	const String single = vformat(TTRN("%d stays single", "%d stay single", single_count), single_count);
	return _get_wall_text(wall_count) + ", " + _get_shape_text(p_chunk->get_shape_count()) + ", " + single;
}

void CollisionChunk3DEditorPlugin::forward_3d_draw_over_viewport(Control *p_overlay) {
	const CollisionChunk3D *chunk = ObjectDB::get_instance<CollisionChunk3D>(chunk_id);
	if (!chunk || !chunk->is_inside_tree() || !chunk->is_visible_in_tree()) {
		return;
	}
	const Ref<StyleBox> panel = p_overlay->get_theme_stylebox(SceneStringName(panel), SNAME("TooltipPanel"));
	const Ref<Font> font = p_overlay->get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = p_overlay->get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const String text = _get_label(chunk);
	const Vector2 box_size = font->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size) + panel->get_minimum_size();
	// The lowest line belongs to the messages of the viewport, for example the size while a handle is dragged
	// (`Node3DEditorViewport::_draw()`).
	const real_t message_top = p_overlay->get_size().y - 14 * EDSCALE - font->get_ascent(font_size);
	const Rect2 box(Vector2(16 * EDSCALE, message_top - box_size.y - 4 * EDSCALE).round(), box_size);
	p_overlay->draw_style_box(panel, box);
	const Vector2 text_position = box.position + panel->get_offset() + Vector2(0, font->get_ascent(font_size));
	p_overlay->draw_string(font, text_position, text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, p_overlay->get_theme_color(SceneStringName(font_color), SNAME("TooltipLabel")));
}

void CollisionChunk3DEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// The first one comes after an action, the other one after undo and redo.
			EditorUndoRedoManager::get_singleton()->connect("history_changed", callable_mp(this, &CollisionChunk3DEditorPlugin::_bake_all));
			EditorUndoRedoManager::get_singleton()->connect("version_changed", callable_mp(this, &CollisionChunk3DEditorPlugin::_bake_all));
		} break;

		case NOTIFICATION_EXIT_TREE: {
			EditorUndoRedoManager::get_singleton()->disconnect("history_changed", callable_mp(this, &CollisionChunk3DEditorPlugin::_bake_all));
			EditorUndoRedoManager::get_singleton()->disconnect("version_changed", callable_mp(this, &CollisionChunk3DEditorPlugin::_bake_all));
		} break;
	}
}

void CollisionChunk3DEditorPlugin::edit(Object *p_object) {
	CollisionChunk3D *new_chunk = Object::cast_to<CollisionChunk3D>(p_object);
	CollisionChunk3D *old_chunk = ObjectDB::get_instance<CollisionChunk3D>(chunk_id);
	if (new_chunk == old_chunk) {
		return;
	}
	const Callable on_baked = callable_mp(this, &CollisionChunk3DEditorPlugin::_update_overlays);
	if (old_chunk) {
		old_chunk->disconnect(SNAME("baked"), on_baked);
	}
	chunk_id = new_chunk ? new_chunk->get_instance_id() : ObjectID();
	if (new_chunk) {
		new_chunk->connect(SNAME("baked"), on_baked);
	}
	update_overlays();
}

bool CollisionChunk3DEditorPlugin::handles(Object *p_object) const {
	return Object::cast_to<CollisionChunk3D>(p_object) != nullptr;
}

void CollisionChunk3DEditorPlugin::make_visible(bool p_visible) {
	if (!p_visible) {
		edit(nullptr);
	}
}

CollisionChunk3DEditorPlugin::CollisionChunk3DEditorPlugin() {
	Ref<EditorInspectorPluginCollisionChunk3D> inspector_plugin;
	inspector_plugin.instantiate();
	add_inspector_plugin(inspector_plugin);
}
