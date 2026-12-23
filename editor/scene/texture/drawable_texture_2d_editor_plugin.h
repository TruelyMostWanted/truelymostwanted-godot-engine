/**************************************************************************/
/*  drawable_texture_2d_editor_plugin.h                                   */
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

#pragma once

#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/dialogs.h"
#include "scene/main/window.h"
#include "scene/resources/drawable_texture_2d.h"

class Button;
class ColorPickerButton;
class Label;
class OptionButton;
class PaintEditor;
class PaintStep;
class SpinBox;

// Gives a texture its picture together with the first step, so one undo takes back both.
class FirstPaintStep : public RefCounted {
	GDCLASS(FirstPaintStep, RefCounted);

	Ref<DrawableTexture2D> texture;
	Ref<PaintPicture> picture;
	DrawableTexture2D::StateBeforePicture state_before;

protected:
	static void _bind_methods();

public:
	void setup(const Ref<DrawableTexture2D> &p_texture, const Ref<PaintPicture> &p_picture);
	void apply();
	void revert();
};

// Asks for the size and the background of a texture that has no pixels yet.
class NewPictureDialog : public ConfirmationDialog {
	GDCLASS(NewPictureDialog, ConfirmationDialog);

	enum Background {
		BACKGROUND_TRANSPARENT,
		BACKGROUND_WHITE,
		BACKGROUND_COLOR,
	};

	SpinBox *width_spin_box = nullptr;
	SpinBox *height_spin_box = nullptr;
	OptionButton *background_button = nullptr;
	Label *color_label = nullptr;
	ColorPickerButton *color_button = nullptr;
	Label *memory_label = nullptr;

	void _update_state();

public:
	void ask();
	Ref<PaintPicture> create_picture() const;

	NewPictureDialog();
};

// The paint tool of a game in a window of the editor, with the undo of the editor. It does not block the editor.
class PaintWindow : public Window {
	GDCLASS(PaintWindow, Window);

	ObjectID texture_id; // Not a reference, so the window does not keep a deleted texture alive.
	ObjectID new_texture_id; // The one that the dialog asks for.
	NewPictureDialog *new_picture_dialog = nullptr;
	PaintEditor *paint_editor = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;

	Ref<DrawableTexture2D> _get_texture() const;
	void _new_picture_confirmed();
	void _open(const Ref<DrawableTexture2D> &p_texture, const Ref<PaintPicture> &p_picture);
	void _update_theme();
	void _update_undo_buttons();
	void _undo();
	void _redo();
	void _step_finished(const Ref<PaintStep> &p_step);
	void _scene_changed();
	void _close();

protected:
	void _notification(int p_what);
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override;

public:
	static String get_not_paintable_reason(const Ref<DrawableTexture2D> &p_texture); // For the user. Empty when the texture can be painted.
	void edit(const Ref<DrawableTexture2D> &p_texture);
	NewPictureDialog *get_new_picture_dialog() const { return new_picture_dialog; }

	PaintWindow();
};

class EditorInspectorPluginDrawableTexture2D : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginDrawableTexture2D, EditorInspectorPlugin);

	PaintWindow *paint_window = nullptr;

	void _edit(Object *p_object);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) override;

	EditorInspectorPluginDrawableTexture2D();
};

class DrawableTexture2DEditorPlugin : public EditorPlugin {
	GDCLASS(DrawableTexture2DEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "DrawableTexture2D"; }

	DrawableTexture2DEditorPlugin();
};
