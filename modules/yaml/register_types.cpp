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

#include "yaml_data_syntax_highlighter.h"
#include "yaml_data_table_codec.h"
#include "yaml_deserializer.h"
#include "yaml_options.h"
#include "yaml_reader.h"
#include "yaml_records.h"
#include "yaml_request.h"
#include "yaml_serializer.h"
#include "yaml_writer.h"

#include "core/io/data_table.h"
#include "core/io/resource_format_text_data.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_text_serializer.h"
#include "core/io/text_values.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/data/editor_data_formats.h"
#include "editor/editor_node.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/yaml_editor_format.h"
#include "editor/yaml_inspector_plugin.h"
#include "editor/yaml_syntax_highlighter.h"

static void _register_yaml_syntax_highlighter() {
	Ref<EditorYAMLSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	ScriptEditor::get_singleton()->register_syntax_highlighter(highlighter);
}

static void _register_yaml_inspector_plugin() {
	Ref<EditorInspectorPluginYAML> plugin;
	plugin.instantiate();
	EditorInspector::add_inspector_plugin(plugin);
}
#endif // TOOLS_ENABLED

#ifndef ADVANCED_GUI_DISABLED
static Ref<DataSyntaxHighlighter> _create_yaml_data_highlighter() {
	Ref<YAMLSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	return highlighter;
}
#endif // ADVANCED_GUI_DISABLED

static Error _write_yaml_values(const Variant &p_values, const String &p_indent, String &r_text, String &r_error) {
	ResourceTextSerializer::Options options = ResourceTextSerializer::get_default_options();
	if (!p_indent.is_empty()) {
		options.indent = p_indent;
	}
	return YAML::write_text(p_values, options, r_text, r_error);
}

static Error _read_yaml_values(const String &p_text, Variant &r_values, String &r_error) {
	YAMLText::ParseResult parsed;
	YAMLText::parse(p_text, parsed);
	if (parsed.error != OK) {
		r_error = vformat("line %d, column %d: %s", parsed.line, parsed.column, parsed.message);
		return ERR_PARSE_ERROR;
	}
	// An empty file (or one with only comments) is an empty mapping; a file of several documents gives the first.
	const bool empty = p_text.strip_edges().is_empty() || parsed.documents.is_empty() || parsed.documents[0].get_type() == Variant::NIL;
	r_values = empty ? Variant(Dictionary()) : parsed.documents[0];
	return OK;
}

static Ref<ResourceFormatLoaderTextData> resource_loader_text_data_yaml;
static Ref<ResourceFormatSaverTextData> resource_saver_text_data_yaml;

void initialize_yaml_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(YAMLEditorFormat);
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->register_format(Ref<YAMLEditorFormat>(memnew(YAMLEditorFormat)));
		}
		EditorNode::add_init_callback(&_register_yaml_syntax_highlighter);
		EditorNode::add_init_callback(&_register_yaml_inspector_plugin);
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	YAMLOptions::register_settings();
	GDREGISTER_CLASS(YAMLOptions);
	GDREGISTER_CLASS(YAMLReader);
	GDREGISTER_CLASS(YAMLWriter);
	GDREGISTER_ABSTRACT_CLASS(YAMLSerializer);
	GDREGISTER_ABSTRACT_CLASS(YAMLDeserializer);
	GDREGISTER_CLASS(YAML); // The .yaml/.yml data file resource (#871).
	// The record reader and writer of the DataTable codec.
	GDREGISTER_INTERNAL_CLASS(YAMLRecordReader);
	GDREGISTER_INTERNAL_CLASS(YAMLRecordWriter);
#ifndef ADVANCED_GUI_DISABLED
	GDREGISTER_INTERNAL_CLASS(YAMLSyntaxHighlighter); // Runtime highlighter of DataEdit (#584).
	DataSyntaxHighlighter::register_factory(DataTable::FORMAT_YAML, &_create_yaml_data_highlighter);
#endif // ADVANCED_GUI_DISABLED

	// DataTable.load()/save() and to_text()/create_from_text() with FORMAT_YAML.
	register_yaml_data_table_codec();

	// .yaml and .yml open as YAML resources like the other data formats (#871): the Script tab and the data docks edit the text.
	resource_loader_text_data_yaml.instantiate("YAML", Vector<String>{ "yaml", "yml" });
	ResourceLoader::add_resource_format_loader(resource_loader_text_data_yaml);
	resource_saver_text_data_yaml.instantiate("YAML");
	ResourceSaver::add_resource_format_saver(resource_saver_text_data_yaml);

	TextValues::register_format(TextValues::FORMAT_YAML, &_write_yaml_values, &_read_yaml_values);
}

void uninitialize_yaml_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->unregister_format("YAML");
		}
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	TextValues::unregister_format(TextValues::FORMAT_YAML);
	ResourceLoader::remove_resource_format_loader(resource_loader_text_data_yaml);
	resource_loader_text_data_yaml.unref();
	ResourceSaver::remove_resource_format_saver(resource_saver_text_data_yaml);
	resource_saver_text_data_yaml.unref();
	DataSyntaxHighlighter::unregister_factory(DataTable::FORMAT_YAML);
	unregister_yaml_data_table_codec();
	YAMLRequestJob::cancel_all();
	YAMLOptions::unregister_settings();
}
