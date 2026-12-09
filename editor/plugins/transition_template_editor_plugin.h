/**************************************************************************/
/*  transition_template_editor_plugin.h                                   */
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
#include "scene/main/transition_screen.h"

class ConfirmationDialog;
class EditorFileDialog;

// Project > Tools > "Create Splash Screen Scene..." and "Create Loading Screen Scene...": saves a ready-made
// `TransitionScreen.create_template()` scene where the user chooses and opens it. A splash scene can be set as
// `application/boot_splash/scene` right away. It also groups the Boot Splash project settings (#440).
class TransitionTemplateEditorPlugin : public EditorPlugin {
	GDCLASS(TransitionTemplateEditorPlugin, EditorPlugin);

	EditorFileDialog *file_dialog = nullptr;
	ConfirmationDialog *splash_dialog = nullptr;
	TransitionScreen::Template pending_template = TransitionScreen::TEMPLATE_SPLASH;
	String created_path;
	Ref<EditorInspectorPlugin> boot_splash_inspector;

	static TransitionTemplateEditorPlugin *singleton;

	void _create_splash();
	void _create_loading();
	void _popup(TransitionScreen::Template p_template);
	void _file_selected(const String &p_path);
	void _use_as_boot_splash();

protected:
	void _notification(int p_what);

public:
	// Creates the scene of a template at `p_path` and opens it. The Godot boot logo of a splash scene is saved once as
	// `splash_logo.png` next to the scene. Shows a toast and returns false on failure.
	static bool save_template_scene(TransitionScreen::Template p_template, const String &p_path);
	// Asks where to save the splash scene, as "Create Splash Screen Scene..." of the Tools menu.
	static void create_splash_scene();
	// The folder of the last template; the file dialogs start there.
	static String get_last_dir();

	virtual String get_plugin_name() const override { return "TransitionTemplates"; }

	TransitionTemplateEditorPlugin();
	~TransitionTemplateEditorPlugin();
};

// Groups the Boot Splash page of the Project Settings without renaming a key: a header with a help line over the boot
// image settings and over the splash scene, and a "Create Splash Screen Scene..." button under `scene`.
class BootSplashInspectorPlugin : public EditorInspectorPlugin {
	GDCLASS(BootSplashInspectorPlugin, EditorInspectorPlugin);

	bool image_header_added = false;
	bool scene_header_added = false;

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};
