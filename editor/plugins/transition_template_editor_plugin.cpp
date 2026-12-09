/**************************************************************************/
/*  transition_template_editor_plugin.cpp                                 */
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

#include "transition_template_editor_plugin.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/inspector/editor_properties.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/texture_rect.h"
#include "scene/resources/packed_scene.h"

static const char *const BOOT_SPLASH_SCENE_SETTING = "application/boot_splash/scene";
static const char *const BOOT_SPLASH_LOGO_FILE = "splash_logo.png";

// Saves the embedded Godot boot logo of a splash scene next to it, so the scene points to a file instead of embedding
// the image. An existing `splash_logo.png` is reused whatever it shows (the button tooltip and the wiki say so). Keeps the embedded logo when the file cannot be saved or imported.
static void _externalize_boot_logo(Ref<PackedScene> &r_scene, const String &p_scene_path) {
	Node *root = r_scene->instantiate();
	if (!root) {
		return;
	}
	TextureRect *logo = Object::cast_to<TextureRect>(root->get_node_or_null(NodePath("Content/Logo")));
	if (logo && logo->get_texture().is_valid() && logo->get_texture()->get_path().is_empty()) {
		const String logo_path = p_scene_path.get_base_dir().path_join(BOOT_SPLASH_LOGO_FILE);
		bool saved = FileAccess::exists(logo_path);
		if (!saved) {
			const Ref<Image> image = logo->get_texture()->get_image();
			saved = image.is_valid() && image->save_png(logo_path) == OK;
			if (saved) {
				EditorFileSystem::get_singleton()->update_file(logo_path);
				EditorFileSystem::get_singleton()->reimport_files(Vector<String>{ logo_path });
			}
		}
		const Ref<Texture2D> file_logo = saved && ResourceLoader::exists(logo_path) ? Ref<Texture2D>(ResourceLoader::load(logo_path)) : Ref<Texture2D>();
		if (file_logo.is_valid()) {
			logo->set_texture(file_logo);
			Ref<PackedScene> repacked;
			repacked.instantiate();
			if (repacked->pack(root) == OK) {
				r_scene = repacked;
			}
		}
	}
	memdelete(root);
}

bool TransitionTemplateEditorPlugin::save_template_scene(TransitionScreen::Template p_template, const String &p_path) {
	Ref<PackedScene> scene = TransitionScreen::create_template(p_template);
	if (scene.is_null()) {
		EditorToaster::get_singleton()->popup_str(TTR("Could not create the transition screen scene."), EditorToaster::SEVERITY_ERROR);
		return false;
	}
	if (p_template == TransitionScreen::TEMPLATE_SPLASH) {
		_externalize_boot_logo(scene, p_path);
	}
	const Error err = ResourceSaver::save(scene, p_path);
	if (err != OK) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Could not save the scene '%s'."), p_path), EditorToaster::SEVERITY_ERROR);
		return false;
	}
	if (EditorSettings::get_singleton()) {
		EditorSettings::get_singleton()->set_project_metadata("transition_templates", "last_dir", p_path.get_base_dir());
	}
	EditorFileSystem::get_singleton()->update_file(p_path);
	if (EditorNode::get_singleton()->is_scene_open(p_path)) {
		EditorInterface::get_singleton()->reload_scene_from_path(p_path); // Replaces the stale copy in the editor.
	} else {
		EditorInterface::get_singleton()->open_scene_from_path(p_path);
	}
	return true;
}

String TransitionTemplateEditorPlugin::get_last_dir() {
	// Kept per project, like the folders of Godot's other dialogs.
	return EditorSettings::get_singleton() ? String(EditorSettings::get_singleton()->get_project_metadata("transition_templates", "last_dir", "res://")) : String("res://");
}

void TransitionTemplateEditorPlugin::_create_splash() {
	_popup(TransitionScreen::TEMPLATE_SPLASH);
}

void TransitionTemplateEditorPlugin::_create_loading() {
	_popup(TransitionScreen::TEMPLATE_LOADING);
}

void TransitionTemplateEditorPlugin::_popup(TransitionScreen::Template p_template) {
	pending_template = p_template;
	file_dialog->set_title(p_template == TransitionScreen::TEMPLATE_SPLASH ? TTR("Create Splash Screen Scene") : TTR("Create Loading Screen Scene"));
	file_dialog->set_current_dir(get_last_dir());
	file_dialog->set_current_file(p_template == TransitionScreen::TEMPLATE_SPLASH ? "splash_screen.tscn" : "loading_screen.tscn");
	file_dialog->popup_file_dialog();
}

void TransitionTemplateEditorPlugin::_file_selected(const String &p_path) {
	if (!save_template_scene(pending_template, p_path)) {
		return;
	}
	if (pending_template == TransitionScreen::TEMPLATE_SPLASH) {
		const String current = ProjectSettings::get_singleton()->get_setting(BOOT_SPLASH_SCENE_SETTING, String());
		if (current != p_path) {
			created_path = p_path;
			const String replaces = current.is_empty() ? TTR("No scene is set now.") : vformat(TTR("It replaces '%s'."), current);
			splash_dialog->set_text(vformat(TTR("Use '%s' as the boot splash scene (Application > Boot Splash > Scene)? %s"), p_path, replaces));
			splash_dialog->popup_centered();
		}
	} else {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Created '%s'. Start it with SceneTree.change_scene_with_transition(next_scene_path, load(\"%s\"))."), p_path, p_path), EditorToaster::SEVERITY_INFO);
	}
}

void TransitionTemplateEditorPlugin::_use_as_boot_splash() {
	ProjectSettings::get_singleton()->set_setting(BOOT_SPLASH_SCENE_SETTING, created_path);
	if (ProjectSettings::get_singleton()->save() != OK) {
		EditorToaster::get_singleton()->popup_str(TTR("Could not save the project settings."), EditorToaster::SEVERITY_ERROR);
	}
}

void TransitionTemplateEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			add_tool_menu_item(TTR("Create Splash Screen Scene..."), callable_mp(this, &TransitionTemplateEditorPlugin::_create_splash));
			add_tool_menu_item(TTR("Create Loading Screen Scene..."), callable_mp(this, &TransitionTemplateEditorPlugin::_create_loading));
			EditorInspector::add_inspector_plugin(boot_splash_inspector);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			remove_tool_menu_item(TTR("Create Splash Screen Scene..."));
			remove_tool_menu_item(TTR("Create Loading Screen Scene..."));
			EditorInspector::remove_inspector_plugin(boot_splash_inspector);
		} break;
	}
}

TransitionTemplateEditorPlugin::TransitionTemplateEditorPlugin() {
	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	file_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	file_dialog->add_filter("*.tscn", TTR("Scene"));
	file_dialog->connect("file_selected", callable_mp(this, &TransitionTemplateEditorPlugin::_file_selected));
	EditorNode::get_singleton()->get_gui_base()->add_child(file_dialog);

	splash_dialog = memnew(ConfirmationDialog);
	splash_dialog->set_title(TTR("Boot Splash Scene"));
	splash_dialog->connect("confirmed", callable_mp(this, &TransitionTemplateEditorPlugin::_use_as_boot_splash));
	EditorNode::get_singleton()->get_gui_base()->add_child(splash_dialog);

	// The splash scene is registered by the scene module before the boot image settings: list it after them.
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings->has_setting(BOOT_SPLASH_SCENE_SETTING) && settings->has_setting("application/boot_splash/minimum_display_time")) {
		settings->set_order(BOOT_SPLASH_SCENE_SETTING, settings->get_order("application/boot_splash/minimum_display_time") + 1);
	}
	boot_splash_inspector = Ref<BootSplashInspectorPlugin>(memnew(BootSplashInspectorPlugin)); // Not instantiate(): that makes a plain EditorInspectorPlugin of the Ref type.
}

// The `scene` row of the Boot Splash page: the usual file field and a "Create from Default..." button below it.
class EditorPropertyBootSplashScene : public EditorProperty {
	GDCLASS(EditorPropertyBootSplashScene, EditorProperty);

	EditorProperty *path_property = nullptr;
	Button *create_button = nullptr;
	EditorFileDialog *dialog = nullptr;

	void _create_pressed() {
		dialog->set_current_dir(TransitionTemplateEditorPlugin::get_last_dir());
		dialog->set_current_file("splash_screen.tscn");
		dialog->popup_file_dialog();
	}

	void _file_selected(const String &p_path) {
		if (!TransitionTemplateEditorPlugin::save_template_scene(TransitionScreen::TEMPLATE_SPLASH, p_path)) {
			return;
		}
		ProjectSettings::get_singleton()->set_setting(BOOT_SPLASH_SCENE_SETTING, p_path);
		if (ProjectSettings::get_singleton()->save() != OK) {
			EditorToaster::get_singleton()->popup_str(TTR("Could not save the project settings."), EditorToaster::SEVERITY_ERROR);
		}
		path_property->update_property();
	}

public:
	virtual void update_property() override {
		path_property->update_property();
	}

	EditorPropertyBootSplashScene(Object *p_object, const String &p_path) {
		EditorPropertyPath *path = memnew(EditorPropertyPath);
		Vector<String> extensions;
		extensions.push_back("tscn");
		extensions.push_back("scn");
		extensions.push_back("res");
		path->setup(extensions, false, false, true);
		path->set_object_and_property(p_object, p_path);
		path->set_label(TTR("Scene"));
		path->set_h_size_flags(SIZE_EXPAND_FILL);
		path->set_name_split_ratio(0.0);
		path_property = path;
		add_child(path_property);
		path_property->connect("property_changed", callable_mp((EditorProperty *)this, &EditorProperty::emit_changed));

		HBoxContainer *row = memnew(HBoxContainer);
		create_button = memnew(Button);
		create_button->set_text(TTR("Create from Default..."));
		create_button->set_tooltip_text(TTR("Saves a splash scene that looks like the default boot splash, sets it as the boot splash scene and opens it. Godot's logo is saved as splash_logo.png next to the scene; an existing splash_logo.png there is reused."));
		create_button->connect(SceneStringName(pressed), callable_mp(this, &EditorPropertyBootSplashScene::_create_pressed));
		row->add_child(create_button);
		add_child(row);
		set_bottom_editor(row);

		dialog = memnew(EditorFileDialog);
		dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
		dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
		dialog->set_title(TTR("Create Splash Screen Scene"));
		dialog->add_filter("*.tscn", TTR("Scene"));
		dialog->connect("file_selected", callable_mp(this, &EditorPropertyBootSplashScene::_file_selected));
		add_child(dialog);
	}
};

// A header with one line of help.
static Control *_make_group_header(const String &p_title, const String &p_help) {
	VBoxContainer *box = memnew(VBoxContainer);
	Label *title = memnew(Label);
	title->set_text(p_title);
	title->set_theme_type_variation("HeaderSmall");
	box->add_child(title);
	Label *help = memnew(Label);
	help->set_text(p_help);
	help->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	help->set_modulate(Color(1, 1, 1, 0.7));
	box->add_child(help);
	return box;
}

bool BootSplashInspectorPlugin::can_handle(Object *p_object) {
	if (!p_object || !p_object->is_class("SectionedInspectorFilter")) {
		return false;
	}
	// Only the page that lists the boot splash settings (not the editor settings): its property list has both rows.
	List<PropertyInfo> properties;
	p_object->get_property_list(&properties);
	bool has_scene = false;
	bool has_image = false;
	for (const PropertyInfo &property : properties) {
		has_scene = has_scene || property.name == "scene";
		has_image = has_image || property.name == "show_image";
	}
	return has_scene && has_image;
}

void BootSplashInspectorPlugin::parse_begin(Object *p_object) {
	image_header_added = false;
	scene_header_added = false;
}

bool BootSplashInspectorPlugin::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path == "scene") {
		if (!scene_header_added) {
			scene_header_added = true;
			add_custom_control(_make_group_header(TTR("Splash scene"), TTR("Runs after the start, before the main scene. Its own hold time is Min Duration on the root node.")));
		}
		add_property_editor(p_path, memnew(EditorPropertyBootSplashScene(p_object, p_path)));
		return true;
	}
	if (!image_header_added && (p_path == "bg_color" || p_path == "show_image" || p_path == "image" || p_path == "stretch_mode" || p_path == "use_filter" || p_path == "minimum_display_time")) {
		image_header_added = true;
		add_custom_control(_make_group_header(TTR("Boot image"), TTR("Shown while the engine starts, before any scene exists.")));
	}
	return false;
}
