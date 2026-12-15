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

#include "binary_layout.h"
#include "binary_record_deserializer.h"
#include "binary_record_options.h"
#include "binary_record_reader.h"
#include "binary_record_serializer.h"
#include "binary_record_writer.h"

#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/binary_editor_format.h"
#include "editor/binary_record_file.h"
#include "editor/data/editor_data_formats.h"

static Ref<EditorDataTable> _create_binary_record_table() {
	return memnew(BinaryRecordTable);
}

static Ref<ResourceFormatLoaderBinaryRecordFile> resource_loader_binary_record_file;
#endif

void initialize_binary_layout_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		// A `.bin` file opens in the Tables dock (#873): internal, no class reference, no scripting API.
		GDREGISTER_INTERNAL_CLASS(BinaryRecordFile);
		resource_loader_binary_record_file.instantiate();
		ResourceLoader::add_resource_format_loader(resource_loader_binary_record_file);
		EditorDataTable::register_source("binary", &BinaryRecordTable::find, &_create_binary_record_table);
		GDREGISTER_INTERNAL_CLASS(BinaryEditorFormat);
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->register_format(Ref<BinaryEditorFormat>(memnew(BinaryEditorFormat)));
		}
	}
#endif
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	GDREGISTER_CLASS(BinaryLayout);
	GDREGISTER_CLASS(BinaryRecordOptions);
	GDREGISTER_CLASS(BinaryRecordReader);
	GDREGISTER_CLASS(BinaryRecordWriter);
	GDREGISTER_ABSTRACT_CLASS(BinaryRecordSerializer);
	GDREGISTER_ABSTRACT_CLASS(BinaryRecordDeserializer);
}

void uninitialize_binary_layout_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->unregister_format("Binary");
		}
		if (resource_loader_binary_record_file.is_valid()) {
			ResourceLoader::remove_resource_format_loader(resource_loader_binary_record_file);
			resource_loader_binary_record_file.unref();
		}
	}
#endif
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	BinaryRecordOptions::clear_default();
}
