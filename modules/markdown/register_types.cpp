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

#include "markdown.h"
#include "markdown_edit.h"

#include "core/io/resource_format_text_data.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/data/editor_data_formats.h"
#include "editor/editor_node.h"
#include "editor/markdown_editor_format.h"
#include "editor/markdown_inspector_plugin.h"
#include "editor/markdown_tree_adapter.h"
#endif // TOOLS_ENABLED

static Ref<ResourceFormatLoaderTextData> resource_loader_markdown;
static Ref<ResourceFormatSaverTextData> resource_saver_markdown;

void initialize_markdown_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(MarkdownEditorFormat);
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->register_format(Ref<MarkdownEditorFormat>(memnew(MarkdownEditorFormat)));
		}
		EditorNode::add_init_callback(&EditorInspectorPluginMarkdown::register_plugin);
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	GDREGISTER_CLASS(MarkdownSection);
	GDREGISTER_CLASS(Markdown);
	GDREGISTER_CLASS(MarkdownEdit);
#ifdef TOOLS_ENABLED
	DataTreeAdapter::register_adapter("Markdown", &MarkdownTreeAdapter::create);
#endif // TOOLS_ENABLED

	const Vector<String> extensions = { "md" };
	resource_loader_markdown.instantiate("Markdown", extensions);
	ResourceLoader::add_resource_format_loader(resource_loader_markdown);
	resource_saver_markdown.instantiate("Markdown", extensions);
	ResourceSaver::add_resource_format_saver(resource_saver_markdown);
}

void uninitialize_markdown_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->unregister_format("Markdown");
		}
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	ResourceLoader::remove_resource_format_loader(resource_loader_markdown);
	resource_loader_markdown.unref();
	ResourceSaver::remove_resource_format_saver(resource_saver_markdown);
	resource_saver_markdown.unref();
}
