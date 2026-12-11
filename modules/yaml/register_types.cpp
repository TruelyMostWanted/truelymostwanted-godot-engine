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
#include "yaml_text.h"
#include "yaml_writer.h"

#include "core/io/data_table.h"
#include "core/io/resource_format_text_data.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_text_serializer.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/editor_node.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/yaml_syntax_highlighter.h"

static void _register_yaml_syntax_highlighter() {
	Ref<EditorYAMLSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	ScriptEditor::get_singleton()->register_syntax_highlighter(highlighter);
}
#endif // TOOLS_ENABLED

#ifndef ADVANCED_GUI_DISABLED
static Ref<DataSyntaxHighlighter> _create_yaml_data_highlighter() {
	Ref<YAMLSyntaxHighlighter> highlighter;
	highlighter.instantiate();
	return highlighter;
}
#endif // ADVANCED_GUI_DISABLED

static Ref<ResourceFormatLoaderTextData> resource_loader_text_data_yaml;
static Ref<ResourceFormatSaverTextData> resource_saver_text_data_yaml;

// A Resource as the YAML document of its type marker and properties (ResourceTextSerializer.Format.FORMAT_YAML).
static Error _write_yaml_format(const Ref<Resource> &p_resource, const ResourceTextSerializer::Options &p_options, String &r_text, String &r_error) {
	Dictionary tree;
	const Error err = ResourceTextSerializer::encode_resource(p_resource, p_options, true, tree, r_error);
	if (err != OK) {
		return err;
	}
	YAMLText::EmitOptions emit;
	emit.sort_keys = p_options.sort_keys;
	return YAMLText::emit_document(tree, emit, r_text, r_error);
}

static Error _parse_yaml_format(const String &p_text, const String &p_type_hint, const ResourceTextSerializer::Options &p_options, Ref<Resource> &r_resource, String &r_error) {
	YAMLText::ParseResult parsed;
	YAMLText::parse(p_text, parsed);
	if (parsed.error != OK) {
		r_error = vformat("YAML parse error on line %d, column %d: %s", parsed.line, parsed.column, parsed.message);
		return ERR_PARSE_ERROR;
	}
	const Dictionary tree = parsed.documents.is_empty() ? Variant() : parsed.documents[0];
	if (tree.is_empty()) {
		r_error = "The YAML has no mapping to read a Resource from.";
		return ERR_FILE_UNRECOGNIZED;
	}
	return ResourceTextSerializer::decode_resource(tree, p_type_hint == "Resource" ? String() : p_type_hint, r_resource, r_error);
}

void initialize_yaml_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorNode::add_init_callback(&_register_yaml_syntax_highlighter);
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
	// The 0.3.2 reader and writer of the DataTable codec, until #879.
	GDREGISTER_INTERNAL_CLASS(YAMLRecordFile);
	GDREGISTER_INTERNAL_CLASS(YAMLRecordReader);
	GDREGISTER_INTERNAL_CLASS(YAMLRecordWriter);
#ifndef ADVANCED_GUI_DISABLED
	GDREGISTER_INTERNAL_CLASS(YAMLSyntaxHighlighter); // Runtime highlighter of DataEdit (#584).
	DataSyntaxHighlighter::register_factory(DataTable::FORMAT_YAML, &_create_yaml_data_highlighter);
#endif // ADVANCED_GUI_DISABLED

	// DataTable.load()/save() and to_text()/create_from_text() with FORMAT_YAML.
	register_yaml_data_table_codec();

	// ResourceTextSerializer.serialize(resource, FORMAT_YAML) and deserialize(text, FORMAT_YAML).
	ResourceTextSerializer::register_format(ResourceTextSerializer::FORMAT_YAML, &_write_yaml_format, &_parse_yaml_format);

	// .yaml and .yml open as TextFile like the other text formats (#870, #871): the Script tab and the data docks edit the text.
	resource_loader_text_data_yaml.instantiate("TextFile", Vector<String>{ "yaml", "yml" });
	ResourceLoader::add_resource_format_loader(resource_loader_text_data_yaml);
	resource_saver_text_data_yaml.instantiate("TextFile", Vector<String>{ "yaml", "yml" });
	ResourceSaver::add_resource_format_saver(resource_saver_text_data_yaml);
}

void uninitialize_yaml_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	ResourceLoader::remove_resource_format_loader(resource_loader_text_data_yaml);
	resource_loader_text_data_yaml.unref();
	ResourceSaver::remove_resource_format_saver(resource_saver_text_data_yaml);
	resource_saver_text_data_yaml.unref();
	ResourceTextSerializer::unregister_format(ResourceTextSerializer::FORMAT_YAML);
	DataSyntaxHighlighter::unregister_factory(DataTable::FORMAT_YAML);
	unregister_yaml_data_table_codec();
	YAMLRequestJob::cancel_all();
	YAMLOptions::unregister_settings();
}
