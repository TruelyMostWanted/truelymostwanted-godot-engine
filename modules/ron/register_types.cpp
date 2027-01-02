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

#include "ron.h"
#include "ron_deserializer.h"
#include "ron_options.h"
#include "ron_serializer.h"

#include "core/io/resource_format_text_data.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/data/editor_data_formats.h"
#include "editor/ron_editor_format.h"
#include "editor/ron_syntax_highlighter.h"
#endif // TOOLS_ENABLED

static Ref<ResourceFormatLoaderTextData> resource_loader_text_data_ron;
static Ref<ResourceFormatSaverTextData> resource_saver_text_data_ron;

void initialize_ron_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(RONEditorFormat);
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->register_format(Ref<RONEditorFormat>(memnew(RONEditorFormat)));
		}
		EditorRONSyntaxHighlighter::register_highlighters();
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	RONOptions::register_settings();
	GDREGISTER_CLASS(RONOptions);
	GDREGISTER_ABSTRACT_CLASS(RONSerializer);
	GDREGISTER_ABSTRACT_CLASS(RONDeserializer);
	GDREGISTER_CLASS(RON);

	// RON is no format of TextValues: settings and language files have a fixed list of their own.
	resource_loader_text_data_ron.instantiate("RON", Vector<String>{ "ron" });
	ResourceLoader::add_resource_format_loader(resource_loader_text_data_ron);
	resource_saver_text_data_ron.instantiate("RON", Vector<String>{ "ron" });
	ResourceSaver::add_resource_format_saver(resource_saver_text_data_ron);
}

void uninitialize_ron_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->unregister_format("RON");
		}
		EditorRONSyntaxHighlighter::unregister_highlighters();
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	ResourceLoader::remove_resource_format_loader(resource_loader_text_data_ron);
	resource_loader_text_data_ron.unref();
	ResourceSaver::remove_resource_format_saver(resource_saver_text_data_ron);
	resource_saver_text_data_ron.unref();
	RONOptions::unregister_settings();
}
