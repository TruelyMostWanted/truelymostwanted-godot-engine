/**************************************************************************/
/*  open_street_map_editor_plugin.cpp                                     */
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

#include "open_street_map_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/inspector/editor_properties_array_dict.h"
#include "editor/inspector/editor_resource_picker.h"
#include "editor/inspector/multi_node_edit.h"
#include "scene/gui/color_picker.h"
#include "servers/display/accessibility_server.h"

static constexpr const char *COLOR_OVERRIDES_PREFIX = "color_overrides/";
// A row that is off: its name as strong as a read-only one, its color weaker.
static constexpr float OFF_NAME_OPACITY = 0.65;
static constexpr float OFF_COLOR_OPACITY = 0.45;

OpenStreetMap2D *EditorPropertyOpenStreetMapColor::_get_node() const {
	return EditorInspectorPluginOpenStreetMap::get_map_node(const_cast<EditorPropertyOpenStreetMapColor *>(this)->get_edited_object());
}

void EditorPropertyOpenStreetMapColor::_toggle() {
	const OpenStreetMap2D *node = _get_node();
	ERR_FAIL_NULL(node);
	const bool on = !_is_on();
	// The inspector sets the property with undo. The property calls set_color_override() or clear_color_override().
	emit_changed(get_edited_property(), on ? Variant(node->get_category_color(category)) : Variant());
	set_checked(on);
	update_property();
}

void EditorPropertyOpenStreetMapColor::_accessibility_toggle(const Variant &p_data) {
	select();
	if (!is_read_only()) {
		_toggle();
	}
}

void EditorPropertyOpenStreetMapColor::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ACCESSIBILITY_UPDATE: {
			// Instead of the action of EditorProperty, which starts with black.
			AccessibilityServer::get_singleton()->update_add_action(get_accessibility_element(), AccessibilityServerEnums::AccessibilityAction::ACTION_CLICK, callable_mp(this, &EditorPropertyOpenStreetMapColor::_accessibility_toggle));
		} break;
	}
}

void EditorPropertyOpenStreetMapColor::gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::LEFT && get_tick_rect().has_point(mb->get_position())) {
		// The tick of EditorProperty would start with black.
		accept_event();
		select();
		if (!is_read_only()) {
			_toggle();
		}
		return;
	}
	EditorPropertyColor::gui_input(p_event);
}

void EditorPropertyOpenStreetMapColor::update_property() {
	const OpenStreetMap2D *node = _get_node();
	if (!node) {
		return;
	}
	EditorPropertyColor::update_property();
	const bool on = _is_on();
	if (!on) {
		const Color color = node->get_category_color(category);
		color_button->set_pick_color(color);
		color_button->set_tooltip_text(vformat("R: %s\nG: %s\nB: %s\nA: %s", rtos(color.r).pad_decimals(2), rtos(color.g).pad_decimals(2), rtos(color.b).pad_decimals(2), rtos(color.a).pad_decimals(2)));
	}
	set_self_modulate(Color(1, 1, 1, on ? 1.0f : OFF_NAME_OPACITY));
	color_button->set_modulate(Color(1, 1, 1, on ? 1.0f : OFF_COLOR_OPACITY));

	const Ref<OpenStreetMapStyle> style = node->get_style();
	if (style != shown_style) {
		const Callable changed = callable_mp((EditorProperty *)this, &EditorProperty::update_property);
		if (shown_style.is_valid()) {
			shown_style->disconnect_changed(changed);
		}
		shown_style = style;
		if (shown_style.is_valid()) {
			shown_style->connect_changed(changed);
		}
	}
}

bool EditorPropertyOpenStreetMapColor::is_cache_valid() const {
	const OpenStreetMap2D *node = _get_node();
	return EditorPropertyColor::is_cache_valid() && (!node || node->get_style() == shown_style);
}

Rect2 EditorPropertyOpenStreetMapColor::get_tick_rect() {
	if (!is_checkable()) {
		return Rect2();
	}
	Rect2 rect;
	rect.position.x = theme_cache.font_offset + get_inline_container(INLINE_CONTROL_LEFT)->get_combined_minimum_size().x;
	rect.size = Size2(theme_cache.checked_icon->get_width() + theme_cache.padding, get_size().height);
	if (is_layout_rtl()) {
		rect.position.x = get_size().width - rect.get_end().x;
	}
	return rect;
}

EditorPropertyOpenStreetMapColor::EditorPropertyOpenStreetMapColor(OpenStreetMap2D::ColorCategory p_category) {
	category = p_category;
	for (int i = 0; i < get_child_count() && !color_button; i++) {
		color_button = Object::cast_to<ColorPickerButton>(get_child(i));
	}
}

////////////////////////////////////////////

String EditorPropertyOpenStreetMapRule::get_rule_text(const Ref<OpenStreetMapStyleRule> &p_rule) {
	if (p_rule.is_null()) {
		return String();
	}
	const PackedStringArray values = p_rule->get_tag_values();
	if (values.is_empty()) {
		return p_rule->get_tag_key();
	}
	const bool shortened = values.size() > MAX_SHOWN_VALUES;
	return p_rule->get_tag_key() + ": " + String(", ").join(shortened ? values.slice(0, MAX_SHOWN_VALUES) : values) + (shortened ? ", ..." : "");
}

void EditorPropertyOpenStreetMapRule::_update_text() {
	const String text = get_rule_text(shown_rule);
	if (!text.is_empty()) {
		rule_button->set_text(text);
	}
}

void EditorPropertyOpenStreetMapRule::_notification(int p_what) {
	// The picker writes the name of the class again when it is told how often a resource is used.
	const Callable update_text = callable_mp(this, &EditorPropertyOpenStreetMapRule::_update_text);
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			EditorNode::get_singleton()->connect("resource_counter_changed", update_text, CONNECT_DEFERRED);
		} break;

		case NOTIFICATION_EXIT_TREE: {
			EditorNode::get_singleton()->disconnect("resource_counter_changed", update_text);
		} break;
	}
}

void EditorPropertyOpenStreetMapRule::update_property() {
	EditorPropertyResource::update_property();
	const Ref<OpenStreetMapStyleRule> rule = get_edited_property_value();
	if (rule != shown_rule) {
		const Callable changed = callable_mp(this, &EditorPropertyOpenStreetMapRule::_update_text);
		if (shown_rule.is_valid()) {
			shown_rule->disconnect_changed(changed);
		}
		shown_rule = rule;
		if (shown_rule.is_valid()) {
			shown_rule->connect_changed(changed);
		}
	}
	_update_text();
}

EditorPropertyOpenStreetMapRule::EditorPropertyOpenStreetMapRule(Object *p_object, const String &p_path) {
	setup(p_object, p_path, OpenStreetMapStyleRule::get_class_static());
	EditorResourcePicker *picker = get_resource_picker();
	for (int i = 0; i < picker->get_child_count() && !rule_button; i++) {
		Button *button = Object::cast_to<Button>(picker->get_child(i));
		if (button && button->get_h_size_flags().has_flag(SIZE_EXPAND)) {
			rule_button = button; // The one with the name. The others are icons.
		}
	}
	// The picker also writes the name of the class when it places its buttons.
	picker->connect(SceneStringName(sort_children), callable_mp(this, &EditorPropertyOpenStreetMapRule::_update_text));
}

////////////////////////////////////////////

OpenStreetMap2D *EditorInspectorPluginOpenStreetMap::get_map_node(Object *p_object) {
	const MultiNodeEdit *nodes = Object::cast_to<MultiNodeEdit>(p_object);
	if (!nodes) {
		return Object::cast_to<OpenStreetMap2D>(p_object);
	}
	Node *edited_scene = EditorNode::get_singleton()->get_edited_scene();
	if (!edited_scene || nodes->get_node_count() == 0) {
		return nullptr;
	}
	return Object::cast_to<OpenStreetMap2D>(edited_scene->get_node_or_null(nodes->get_node(0)));
}

void EditorInspectorPluginOpenStreetMap::_create_style(const Variant &p_object) {
	Object *object = p_object.get_validated_object();
	OpenStreetMap2D *node = get_map_node(object);
	ERR_FAIL_NULL(node);
	const Ref<OpenStreetMapStyle> style = OpenStreetMapStyle::create_default();

	MultiNodeEdit *nodes = Object::cast_to<MultiNodeEdit>(object);
	if (nodes) {
		nodes->set_property_field("style", style, String()); // One look for all of them, with undo.
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (!undo_redo) { // In the unit tests.
		node->set_style(style);
		return;
	}
	const Ref<OpenStreetMapStyle> old_style = node->get_style();
	EditorNode *editor = EditorNode::get_singleton();
	undo_redo->create_action(TTR("Create Style"));
	undo_redo->add_do_property(node, "style", style);
	undo_redo->add_undo_property(node, "style", old_style);
	// The editor counts how often a resource is used, as for every change in the inspector.
	undo_redo->add_do_method(editor, "update_node_reference", old_style, node, true);
	undo_redo->add_do_method(editor, "update_node_reference", style, node, false);
	undo_redo->add_undo_method(editor, "update_node_reference", style, node, true);
	undo_redo->add_undo_method(editor, "update_node_reference", old_style, node, false);
	undo_redo->commit_action();
}

bool EditorInspectorPluginOpenStreetMap::can_handle(Object *p_object) {
	return Object::cast_to<EditorPropertyArray>(p_object) || get_map_node(p_object);
}

bool EditorInspectorPluginOpenStreetMap::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (Object::cast_to<EditorPropertyArray>(p_object)) {
		// An array asks for the row of each of its elements.
		if (p_type != Variant::OBJECT || p_hint != PROPERTY_HINT_RESOURCE_TYPE || p_hint_text != OpenStreetMapStyleRule::get_class_static()) {
			return false;
		}
		add_property_editor(p_path, memnew(EditorPropertyOpenStreetMapRule(p_object, p_path)));
		return true;
	}

	if (p_path == "style") {
		EditorInspectorActionButton *button = memnew(EditorInspectorActionButton(TTRC("Create Style"), SNAME("Paint")));
		button->set_h_size_flags(Control::SIZE_FILL);
		button->set_tooltip_text(TTRC("Sets a new style with all rules of the built-in look, ready to change."));
		button->connect(SceneStringName(pressed), callable_mp(this, &EditorInspectorPluginOpenStreetMap::_create_style).bind(p_object));
		add_property_editor(p_path, button, true); // Below the property itself.
		return false;
	}

	if (p_type != Variant::COLOR || !p_path.begins_with(COLOR_OVERRIDES_PREFIX)) {
		return false;
	}
	bool found = false;
	const int64_t category = ClassDB::get_integer_constant(OpenStreetMap2D::get_class_static(), "COLOR_CATEGORY_" + p_path.trim_prefix(COLOR_OVERRIDES_PREFIX).to_upper(), &found);
	ERR_FAIL_COND_V(!found, false);
	add_property_editor(p_path, memnew(EditorPropertyOpenStreetMapColor(OpenStreetMap2D::ColorCategory(category))));
	return true;
}

OpenStreetMapEditorPlugin::OpenStreetMapEditorPlugin() {
	Ref<EditorInspectorPluginOpenStreetMap> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
