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

#include "parquet_deserializer.h"
#include "parquet_options.h"
#include "parquet_reader.h"
#include "parquet_request.h"
#include "parquet_row_cursor.h"
#include "parquet_serializer.h"
#include "parquet_writer.h"

#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/data/editor_data_formats.h"
#include "editor/parquet_editor_format.h"
#include "editor/parquet_table_file.h"

static Ref<ResourceFormatLoaderParquetTableFile> resource_loader_parquet_table_file;
#endif

void initialize_parquet_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		// A `.parquet` file opens in the Tables dock (#916): internal, no class reference, no scripting API.
		GDREGISTER_INTERNAL_CLASS(ParquetTableFile);
		resource_loader_parquet_table_file.instantiate();
		ResourceLoader::add_resource_format_loader(resource_loader_parquet_table_file);
		GDREGISTER_INTERNAL_CLASS(ParquetEditorFormat);
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->register_format(Ref<ParquetEditorFormat>(memnew(ParquetEditorFormat)));
		}
	}
#endif
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	GDREGISTER_CLASS(ParquetDeserializer);
	GDREGISTER_CLASS(ParquetOptions);
	GDREGISTER_CLASS(ParquetReader);
	GDREGISTER_CLASS(ParquetSerializer);
	GDREGISTER_CLASS(ParquetWriter);
	ParquetOptions::register_default_watch();
	register_parquet_row_cursor();
}

void uninitialize_parquet_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->unregister_format("Parquet");
		}
		if (resource_loader_parquet_table_file.is_valid()) {
			ResourceLoader::remove_resource_format_loader(resource_loader_parquet_table_file);
			resource_loader_parquet_table_file.unref();
		}
	}
#endif
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	unregister_parquet_row_cursor();
	ParquetRequest::finish_all();
	ParquetOptions::unregister_default_watch();
}
