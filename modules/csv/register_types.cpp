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

#include "csv.h"
#include "csv_deserializer.h"
#include "csv_options.h"
#include "csv_reader.h"
#include "csv_row_cursor.h"
#include "csv_serializer.h"
#include "csv_writer.h"

#include "core/io/resource_format_text_data.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"

#ifdef TOOLS_ENABLED
#include "editor/csv_editor_format.h"
#include "editor/data/editor_data_formats.h"
#endif // TOOLS_ENABLED

static Ref<ResourceFormatLoaderTextData> resource_loader_text_data_csv;
static Ref<ResourceFormatSaverTextData> resource_saver_text_data_csv;

void initialize_csv_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		GDREGISTER_INTERNAL_CLASS(CSVEditorFormat);
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->register_format(Ref<CSVEditorFormat>(memnew(CSVEditorFormat)));
		}
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}

	CSVOptions::register_settings();
	GDREGISTER_CLASS(CSV);
	GDREGISTER_CLASS(CSVOptions);
	GDREGISTER_CLASS(CSVReader);
	GDREGISTER_CLASS(CSVWriter);
	GDREGISTER_ABSTRACT_CLASS(CSVSerializer);
	GDREGISTER_ABSTRACT_CLASS(CSVDeserializer);
	register_csv_row_cursor();

	resource_loader_text_data_csv.instantiate("CSV", Vector<String>{ "csv", "tsv" });
	ResourceLoader::add_resource_format_loader(resource_loader_text_data_csv);
	resource_saver_text_data_csv.instantiate("CSV", Vector<String>{ "csv", "tsv" });
	ResourceSaver::add_resource_format_saver(resource_saver_text_data_csv);
}

void uninitialize_csv_module(ModuleInitializationLevel p_level) {
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		if (EditorDataFormats::get_singleton()) {
			EditorDataFormats::get_singleton()->unregister_format("CSV");
		}
		return;
	}
#endif // TOOLS_ENABLED
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	ResourceLoader::remove_resource_format_loader(resource_loader_text_data_csv);
	resource_loader_text_data_csv.unref();
	ResourceSaver::remove_resource_format_saver(resource_saver_text_data_csv);
	resource_saver_text_data_csv.unref();
	unregister_csv_row_cursor();
	CSVOptions::clear_default();
}
