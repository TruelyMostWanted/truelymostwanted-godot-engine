/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "animated_image.h"
#include "animated_image_texture.h"

#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/animated_image_editor_plugin.h"
#include "editor/editor_node.h"
#include "editor/resource_importer_animated_image_texture.h"
#include "editor/resource_importer_animated_sprite_frames.h"

static void _editor_init() {
	Ref<ResourceImporterAnimatedImageTexture> texture_importer;
	texture_importer.instantiate();
	ResourceFormatImporter::get_singleton()->add_importer(texture_importer);

	Ref<ResourceImporterAnimatedSpriteFrames> sprite_frames_importer;
	sprite_frames_importer.instantiate();
	ResourceFormatImporter::get_singleton()->add_importer(sprite_frames_importer);

	Ref<EditorInspectorPluginAnimatedImage> inspector_plugin;
	inspector_plugin.instantiate();
	EditorInspector::add_inspector_plugin(inspector_plugin);
}
#endif // TOOLS_ENABLED

void initialize_animated_image_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(AnimatedImage);
		GDREGISTER_CLASS(AnimatedImageTexture);
	}

#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_CLASS(ResourceImporterAnimatedImageTexture);
		GDREGISTER_CLASS(ResourceImporterAnimatedSpriteFrames);

		EditorNode::add_init_callback(_editor_init);
	}
#endif // TOOLS_ENABLED
}

void uninitialize_animated_image_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
}
