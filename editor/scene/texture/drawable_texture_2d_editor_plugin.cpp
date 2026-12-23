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
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/paint_editor.h"
#include "scene/gui/paint_layer_panel.h"
#include "scene/gui/paint_toolbar.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"

void FirstPaintStep::setup(const Ref<DrawableTexture2D> &p_texture, const Ref<PaintPicture> &p_picture) {
	texture = p_texture;
	picture = p_picture;
	state_before = p_texture->get_state_before_picture();
}

void FirstPaintStep::apply() {
	texture->set_picture(picture);
	texture->set_edited(true);
}

void FirstPaintStep::revert() {
	// The texture can have lost the picture in the meantime, for example when a script set it up again.
	if (texture->get_picture() == picture) {
		texture->take_back_picture(state_before);
		texture->set_edited(true);
	}
}

void FirstPaintStep::_bind_methods() {
	ClassDB::bind_method(D_METHOD("apply"), &FirstPaintStep::apply);
	ClassDB::bind_method(D_METHOD("revert"), &FirstPaintStep::revert);
}

///////////////////////

void NewPictureDialog::_update_state() {
	const bool has_color = background_button->get_selected() == BACKGROUND_COLOR;
	color_label->set_visible(has_color);
	color_button->set_visible(has_color);
	const Vector2i picture_size = Vector2i(width_spin_box->get_value(), height_spin_box->get_value());
	memory_label->set_text(vformat(TTR("One layer needs %s."), PaintLayerPanel::get_memory_text(picture_size, 1)));
	reset_size();
}

void NewPictureDialog::ask() {
	width_spin_box->set_value(512);
	height_spin_box->set_value(512);
	background_button->select(BACKGROUND_TRANSPARENT);
	_update_state();
	popup_centered();
	width_spin_box->get_line_edit()->grab_focus();
}

Ref<PaintPicture> NewPictureDialog::create_picture() const {
	Color color = Color(1, 1, 1, 0);
	if (background_button->get_selected() == BACKGROUND_WHITE) {
		color = Color(1, 1, 1);
	} else if (background_button->get_selected() == BACKGROUND_COLOR) {
		color = color_button->get_pick_color();
	}
	return PaintPicture::create(Vector2i(width_spin_box->get_value(), height_spin_box->get_value()), color);
}

NewPictureDialog::NewPictureDialog() {
	set_title(TTRC("New Picture"));
	set_ok_button_text(TTRC("Create"));

	VBoxContainer *main_box = memnew(VBoxContainer);
	add_child(main_box);
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	main_box->add_child(grid);

	const String names[] = { TTRC("Width"), TTRC("Height"), TTRC("Background"), TTRC("Color") };
	width_spin_box = memnew(SpinBox);
	height_spin_box = memnew(SpinBox);
	for (SpinBox *spin_box : { width_spin_box, height_spin_box }) {
		spin_box->set_min(1);
		spin_box->set_max(PaintPicture::MAX_SIZE);
		spin_box->set_suffix("px");
		spin_box->set_select_all_on_focus(true);
		spin_box->connect(SceneStringName(value_changed), callable_mp(this, &NewPictureDialog::_update_state).unbind(1));
		register_text_enter(spin_box->get_line_edit());
	}
	background_button = memnew(OptionButton);
	background_button->add_item(TTRC("Transparent"), BACKGROUND_TRANSPARENT);
	background_button->add_item(TTRC("White"), BACKGROUND_WHITE);
	background_button->add_item(TTRC("Custom Color"), BACKGROUND_COLOR);
	background_button->connect(SceneStringName(item_selected), callable_mp(this, &NewPictureDialog::_update_state).unbind(1));
	color_button = memnew(ColorPickerButton);
	color_button->set_pick_color(Color(1, 1, 1));

	Control *controls[] = { width_spin_box, height_spin_box, background_button, color_button };
	for (int i = 0; i < 4; i++) {
		color_label = memnew(Label(names[i])); // The last one stays in the variable.
		color_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		grid->add_child(color_label);
		controls[i]->set_custom_minimum_size(Size2(188 * EDSCALE, 0));
		controls[i]->set_accessibility_name(names[i]);
		grid->add_child(controls[i]);
	}

	memory_label = memnew(Label);
	memory_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	memory_label->set_self_modulate(Color(1, 1, 1, 0.6));
	main_box->add_child(memory_label);
}

///////////////////////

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
	paint_editor->get_paint_canvas()->grab_focus();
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
		{ "ellipse", "Ellipse" },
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
	if (!paint_editor->get_paint_canvas()->is_painting()) { // The stroke would lie on pixels that are gone.
		EditorNode::get_singleton()->undo();
	}
}

void PaintWindow::_redo() {
	if (!paint_editor->get_paint_canvas()->is_painting()) {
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
	undo_redo->force_fixed_history(); // A new picture has no file yet and would count to the scene, also when the texture has its own file.
	Ref<FirstPaintStep> first_step;
	if (texture->get_picture() != picture) {
		first_step.instantiate();
		first_step->setup(texture, picture);
		undo_redo->add_do_method(first_step.ptr(), "apply");
	}
	undo_redo->add_do_method(p_step.ptr(), "apply");
	undo_redo->add_undo_method(p_step.ptr(), "revert");
	// A step is no resource. This marks the picture as changed, so it is saved with the scene, also as a file of its own.
	undo_redo->add_do_method(picture.ptr(), "emit_changed");
	undo_redo->add_undo_method(picture.ptr(), "emit_changed");
	if (first_step.is_valid()) {
		undo_redo->add_undo_method(first_step.ptr(), "revert"); // After the step, so the picture has its first pixels again.
		first_step->apply();
	}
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
	paint_editor->get_paint_canvas()->cancel_stroke();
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

String PaintWindow::get_not_paintable_reason(const Ref<DrawableTexture2D> &p_texture) {
	const DrawableTexture2D::DrawableFormat format = p_texture->get_drawable_format();
	if (format == DrawableTexture2D::DRAWABLE_FORMAT_RGBAH || format == DrawableTexture2D::DRAWABLE_FORMAT_RGBAF) {
		const String format_name = format == DrawableTexture2D::DRAWABLE_FORMAT_RGBAH ? "RGBAH" : "RGBAF";
		return vformat(TTR("This texture has float colors (%s). The paint tool works with 8 bits per color, so bright colors would be lost. The texture was not changed."), format_name);
	}
	if (MAX(p_texture->get_width(), p_texture->get_height()) > PaintPicture::MAX_SIZE) {
		return vformat(TTR("This texture is too large (%d x %d px). The paint tool works with up to %d px per side. The texture was not changed."), p_texture->get_width(), p_texture->get_height(), PaintPicture::MAX_SIZE);
	}
	return String();
}

void PaintWindow::edit(const Ref<DrawableTexture2D> &p_texture) {
	ERR_FAIL_COND(p_texture.is_null());
	if (p_texture->get_picture().is_valid()) {
		_open(p_texture, p_texture->get_picture());
		return;
	}
	const String not_paintable_reason = get_not_paintable_reason(p_texture);
	if (!not_paintable_reason.is_empty()) {
		EditorNode::get_singleton()->show_warning(not_paintable_reason);
		return;
	}
	if (is_visible() && texture_id == p_texture->get_instance_id()) {
		_open(p_texture, paint_editor->get_picture()); // Open already, but nothing was painted yet.
		return;
	}
	if (p_texture->is_drawn_on()) {
		const Ref<PaintPicture> picture = PaintPicture::create_from_image(p_texture->get_image());
		if (picture.is_valid()) {
			_open(p_texture, picture); // The texture gets it with the first step.
		}
		return;
	}
	new_texture_id = p_texture->get_instance_id();
	new_picture_dialog->ask();
}

void PaintWindow::_new_picture_confirmed() {
	const Ref<DrawableTexture2D> texture = Ref<DrawableTexture2D>(ObjectDB::get_instance<DrawableTexture2D>(new_texture_id));
	const Ref<PaintPicture> picture = new_picture_dialog->create_picture();
	if (texture.is_valid() && picture.is_valid()) {
		_open(texture, picture);
	}
}

PaintWindow::PaintWindow() {
	set_visible(false);
	set_transient(true);
	set_process_shortcut_input(true);
	set_min_size(Size2(480, 320) * EDSCALE);

	new_picture_dialog = memnew(NewPictureDialog); // No child, because it is shown while this window is hidden.
	new_picture_dialog->connect(SceneStringName(confirmed), callable_mp(this, &PaintWindow::_new_picture_confirmed));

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
	EditorNode::get_singleton()->get_gui_base()->add_child(paint_window->get_new_picture_dialog());
}

DrawableTexture2DEditorPlugin::DrawableTexture2DEditorPlugin() {
	Ref<EditorInspectorPluginDrawableTexture2D> inspector_plugin;
	inspector_plugin.instantiate();
	add_inspector_plugin(inspector_plugin);
}
