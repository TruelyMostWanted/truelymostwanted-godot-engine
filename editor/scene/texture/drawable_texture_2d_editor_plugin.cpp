/**************************************************************************/
/*  drawable_texture_2d_editor_plugin.cpp                                 */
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

#include "drawable_texture_2d_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/paint_editor.h"
#include "scene/gui/paint_layer_panel.h"
#include "scene/gui/paint_toolbar.h"
#include "scene/gui/separator.h"

Ref<DrawableTexture2D> PaintWindow::_get_texture() const {
	return Ref<DrawableTexture2D>(ObjectDB::get_instance<DrawableTexture2D>(texture_id));
}

void PaintWindow::_open(const Ref<DrawableTexture2D> &p_texture, const Ref<PaintPicture> &p_picture) {
	texture_id = p_texture->get_instance_id();
	if (paint_editor->get_picture() != p_picture) {
		paint_editor->set_picture(p_picture);
	}

	String shown_name = p_texture->get_name();
	if (p_texture->get_path().is_resource_file()) {
		shown_name = p_texture->get_path().get_file();
	} else if (shown_name.is_empty()) {
		shown_name = p_texture->get_class();
	}
	set_title(vformat(TTR("Paint: %s"), shown_name));
	if (is_visible()) {
		grab_focus();
	} else {
		popup_centered_clamped(Size2(1024, 460) * EDSCALE, 0.8);
	}
	paint_editor->get_canvas()->grab_focus();
	_update_undo_buttons();
}

// The controls have the icons of a game. Here they get those of the editor, and flat buttons.
void PaintWindow::_update_theme() {
	struct IconOverride {
		const char *name;
		const char *editor_icon;
	};
	const IconOverride icon_overrides[] = {
		{ "brush", "Paint" },
		{ "eraser", "Eraser" },
		{ "line", "Line" },
		{ "rectangle", "Rectangle" },
		{ "fill", "Bucket" },
		{ "pick_color", "ColorPick" },
		{ "add", "Add" },
		{ "duplicate", "Duplicate" },
		{ "remove", "Remove" },
		{ "move_up", "MoveUp" },
		{ "move_down", "MoveDown" },
		{ "visible", "GuiVisibilityVisible" },
		{ "hidden", "GuiVisibilityHidden" },
	};
	const int button_size = Math::round(28 * EDSCALE);

	paint_editor->begin_bulk_theme_override();
	paint_editor->add_theme_style_override(SceneStringName(panel), get_theme_stylebox(SceneStringName(panel), SNAME("AcceptDialog")));
	paint_editor->add_theme_constant_override("separation", Math::round(8 * EDSCALE));
	paint_editor->end_bulk_theme_override();

	LocalVector<Node *> nodes;
	nodes.push_back(paint_editor);
	for (uint32_t i = 0; i < nodes.size(); i++) {
		for (int j = 0; j < nodes[i]->get_child_count(); j++) {
			nodes.push_back(nodes[i]->get_child(j));
		}
		Control *control = Object::cast_to<Control>(nodes[i]);
		if (Object::cast_to<PaintToolbar>(control) || Object::cast_to<PaintLayerPanel>(control)) {
			control->begin_bulk_theme_override();
			for (const IconOverride &icon_override : icon_overrides) {
				control->add_theme_icon_override(icon_override.name, get_editor_theme_icon(icon_override.editor_icon));
			}
			control->add_theme_constant_override("button_size", button_size);
			control->add_theme_constant_override("row_height", Math::round(34 * EDSCALE));
			control->end_bulk_theme_override();
		} else if (control && control->get_class_name() == Button::get_class_static()) {
			control->set_theme_type_variation(SceneStringName(FlatButton));
		}
	}

	undo_button->set_button_icon(get_editor_theme_icon(SNAME("UndoRedo")));
	redo_button->set_button_icon(get_editor_theme_icon(SNAME("Redo")));
	undo_button->set_custom_minimum_size(Size2(button_size, button_size));
	redo_button->set_custom_minimum_size(Size2(button_size, button_size));
}

void PaintWindow::_update_undo_buttons() {
	if (is_visible()) {
		undo_button->set_disabled(!EditorUndoRedoManager::get_singleton()->has_undo());
		redo_button->set_disabled(!EditorUndoRedoManager::get_singleton()->has_redo());
	}
}

void PaintWindow::_undo() {
	if (!paint_editor->get_canvas()->is_painting()) { // The stroke would lie on pixels that are gone.
		EditorNode::get_singleton()->undo();
	}
}

void PaintWindow::_redo() {
	if (!paint_editor->get_canvas()->is_painting()) {
		EditorNode::get_singleton()->redo();
	}
}

void PaintWindow::_step_finished(const Ref<PaintStep> &p_step) {
	const Ref<DrawableTexture2D> texture = _get_texture();
	const Ref<PaintPicture> picture = paint_editor->get_picture();
	if (texture.is_null() || picture.is_null()) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR(p_step->get_action_name()), UndoRedo::MERGE_DISABLE, texture.ptr());
	undo_redo->add_do_method(p_step.ptr(), "apply");
	undo_redo->add_undo_method(p_step.ptr(), "revert");
	// A step is no resource. This marks the picture as changed, so it is saved with the scene, also as a file of its own.
	undo_redo->add_do_method(picture.ptr(), "emit_changed");
	undo_redo->add_undo_method(picture.ptr(), "emit_changed");
	undo_redo->commit_action(false); // The change is already done.
	picture->set_edited(true);
}

// A texture inside a scene belongs to the undo of that scene.
void PaintWindow::_scene_changed() {
	const Ref<DrawableTexture2D> texture = _get_texture();
	if (is_visible() && texture.is_valid() && texture->is_built_in()) {
		_close();
	}
}

void PaintWindow::_close() {
	paint_editor->get_canvas()->cancel_stroke();
	texture_id = ObjectID();
	hide();
	paint_editor->set_picture(Ref<PaintPicture>());
}

void PaintWindow::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			EditorUndoRedoManager::get_singleton()->connect("history_changed", callable_mp(this, &PaintWindow::_update_undo_buttons));
			EditorUndoRedoManager::get_singleton()->connect("version_changed", callable_mp(this, &PaintWindow::_update_undo_buttons));
			EditorNode::get_singleton()->connect("scene_changed", callable_mp(this, &PaintWindow::_scene_changed));
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			_update_theme();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			set_process_internal(is_visible());
		} break;

		case NOTIFICATION_INTERNAL_PROCESS: {
			// The texture can be deleted, or get another picture in the inspector.
			const Ref<DrawableTexture2D> texture = _get_texture();
			if (texture.is_null()) {
				_close();
			} else if (texture->get_picture().is_valid() && texture->get_picture() != paint_editor->get_picture()) {
				paint_editor->set_picture(texture->get_picture());
			}
		} break;

		case NOTIFICATION_WM_CLOSE_REQUEST: {
			_close();
		} break;
	}
}

void PaintWindow::shortcut_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed()) {
		return;
	}
	if (ED_IS_SHORTCUT("ui_undo", p_event)) {
		_undo();
		set_input_as_handled();
	} else if (ED_IS_SHORTCUT("ui_redo", p_event)) {
		_redo();
		set_input_as_handled();
	}
}

void PaintWindow::edit(const Ref<DrawableTexture2D> &p_texture) {
	ERR_FAIL_COND(p_texture.is_null());
	if (p_texture->get_picture().is_valid()) {
		_open(p_texture, p_texture->get_picture());
	}
}

PaintWindow::PaintWindow() {
	set_visible(false);
	set_transient(true);
	set_process_shortcut_input(true);
	set_min_size(Size2(480, 320) * EDSCALE);

	paint_editor = memnew(PaintEditor);
	paint_editor->set_history_enabled(false);
	paint_editor->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
	paint_editor->connect("step_finished", callable_mp(this, &PaintWindow::_step_finished));
	add_child(paint_editor);

	undo_button = memnew(Button);
	undo_button->set_tooltip_text(TTRC("Undo"));
	undo_button->set_accessibility_name(TTRC("Undo"));
	undo_button->connect(SceneStringName(pressed), callable_mp(this, &PaintWindow::_undo));
	redo_button = memnew(Button);
	redo_button->set_tooltip_text(TTRC("Redo"));
	redo_button->set_accessibility_name(TTRC("Redo"));
	redo_button->connect(SceneStringName(pressed), callable_mp(this, &PaintWindow::_redo));

	Control *front_controls[] = { undo_button, redo_button, memnew(VSeparator) };
	for (int i = 0; i < 3; i++) {
		paint_editor->get_top_box()->add_child(front_controls[i]);
		paint_editor->get_top_box()->move_child(front_controls[i], i);
	}
	undo_button->set_v_size_flags(Control::SIZE_SHRINK_BEGIN);
	redo_button->set_v_size_flags(Control::SIZE_SHRINK_BEGIN);
	undo_button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	redo_button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
}

///////////////////////

bool EditorInspectorPluginDrawableTexture2D::can_handle(Object *p_object) {
	return Object::cast_to<DrawableTexture2D>(p_object) != nullptr;
}

void EditorInspectorPluginDrawableTexture2D::_edit(Object *p_object) {
	paint_window->edit(Ref<DrawableTexture2D>(Object::cast_to<DrawableTexture2D>(p_object)));
}

bool EditorInspectorPluginDrawableTexture2D::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path == "picture") {
		EditorInspectorActionButton *button = memnew(EditorInspectorActionButton(TTRC("Edit"), SNAME("Edit")));
		button->connect(SceneStringName(pressed), callable_mp(this, &EditorInspectorPluginDrawableTexture2D::_edit).bind(p_object));
		if (EditorNode::get_singleton()->is_resource_read_only(Ref<Resource>(Object::cast_to<Resource>(p_object)))) {
			button->set_disabled(true);
			button->set_tooltip_text(TTRC("This resource is read-only. Make it unique to edit it."));
		}
		add_property_editor(p_path, button, true);
	}
	return false; // The property itself is still shown.
}

EditorInspectorPluginDrawableTexture2D::EditorInspectorPluginDrawableTexture2D() {
	paint_window = memnew(PaintWindow);
	EditorNode::get_singleton()->get_gui_base()->add_child(paint_window);
}

DrawableTexture2DEditorPlugin::DrawableTexture2DEditorPlugin() {
	Ref<EditorInspectorPluginDrawableTexture2D> inspector_plugin;
	inspector_plugin.instantiate();
	add_inspector_plugin(inspector_plugin);
}
