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

#include "toon.h"
#include "toon_data_syntax_highlighter.h"
#include "toon_deserializer.h"
#include "toon_options.h"
#include "toon_reader.h"
#include "toon_serializer.h"
#include "toon_writer.h"

#include "core/io/data_table.h"
#include "core/io/resource_format_text_data.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/data/data_text_edit.h"
#include "editor/data/editor_data_formats.h"
#include "editor/editor_node.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/toon_editor_format.h"
#include "editor/toon_syntax_highlighter.h"

static void _register_toon_syntax_highlighter() {
	Ref<EditorTOONSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	ScriptEditor::get_singleton()->register_syntax_highlighter(highlighter);
}
#endif // TOOLS_ENABLED

static Ref<ResourceFormatLoaderTextData> resource_loader_text_data_toon;
static Ref<ResourceFormatSaverTextData> resource_saver_text_data_toon;

#ifndef ADVANCED_GUI_DISABLED
static Ref<DataSyntaxHighlighter> _create_toon_data_highlighter() {
	Ref<TOONSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	return highlighter;
}
#endif // ADVANCED_GUI_DISABLED

void initialize_toon_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(TOONEditorFormat);
		DataTextEdit::set_tree_reader("TOON", &TOONEditorFormat::read_tree);
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->register_format(Ref<TOONEditorFormat>(memnew(TOONEditorFormat)));
		}
		EditorNode::add_init_callback(&_register_toon_syntax_highlighter);
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	TOONOptions::register_settings();

	GDREGISTER_CLASS(TOON);
	GDREGISTER_CLASS(TOONOptions);
	GDREGISTER_CLASS(TOONReader);
	GDREGISTER_CLASS(TOONWriter);
	GDREGISTER_ABSTRACT_CLASS(TOONSerializer);
	GDREGISTER_ABSTRACT_CLASS(TOONDeserializer);
#ifndef ADVANCED_GUI_DISABLED
	GDREGISTER_INTERNAL_CLASS(TOONSyntaxHighlighter);
	DataSyntaxHighlighter::register_factory(DataTable::FORMAT_TOON, &_create_toon_data_highlighter);
#endif // ADVANCED_GUI_DISABLED

	// Plain TOON files as TOON resources.
	resource_loader_text_data_toon.instantiate("TOON", Vector<String>{ "toon" });
	ResourceLoader::add_resource_format_loader(resource_loader_text_data_toon);
	resource_saver_text_data_toon.instantiate("TOON", Vector<String>{ "toon" });
	ResourceSaver::add_resource_format_saver(resource_saver_text_data_toon);
}

void uninitialize_toon_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->unregister_format("TOON");
		}
		DataTextEdit::set_tree_reader("TOON", nullptr);
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	ResourceLoader::remove_resource_format_loader(resource_loader_text_data_toon);
	resource_loader_text_data_toon.unref();
	ResourceSaver::remove_resource_format_saver(resource_saver_text_data_toon);
	resource_saver_text_data_toon.unref();
	DataSyntaxHighlighter::unregister_factory(DataTable::FORMAT_TOON);
	TOONOptions::unregister_settings();
}
