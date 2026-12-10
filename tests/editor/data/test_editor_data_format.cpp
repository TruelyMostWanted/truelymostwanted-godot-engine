/**************************************************************************/
/*  test_editor_data_format.cpp                                           */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_editor_data_format)

#ifdef TOOLS_ENABLED

#include "core/object/class_db.h"
#include "editor/data/data_format_export_plugin.h"
#include "editor/data/data_table_editor_format.h"
#include "editor/data/editor_data_format.h"
#include "editor/data/editor_data_formats.h"

namespace TestEditorDataFormat {

TEST_CASE("[EditorDataFormats] Invalid formats are refused and unknown names find nothing") {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	REQUIRE(formats != nullptr);
	Ref<EditorDataFormat> unnamed;
	unnamed.instantiate();
	ERR_PRINT_OFF;
	CHECK(formats->register_format(unnamed) == ERR_INVALID_PARAMETER);
	CHECK(formats->register_format(Ref<EditorDataFormat>()) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
	CHECK(formats->get_format("No Such Format").is_null());
	CHECK_FALSE(formats->unregister_format("No Such Format"));
}

TEST_CASE("[EditorDataFormat] Calls a format does not implement report ERR_UNAVAILABLE") {
	Ref<EditorDataFormat> format;
	format.instantiate();
	CHECK(format->write_file("user://x.tst", Variant())->get_error() == ERR_UNAVAILABLE);
	CHECK(format->read_file("user://x.tst")->get_error() == ERR_UNAVAILABLE);
	CHECK(format->set_value("", "a", 1)->get_error() == ERR_UNAVAILABLE);
	CHECK(format->list_tables("user://x.tst").is_empty());
	CHECK(format->get_tree("user://x.tst").get_type() == Variant::NIL);
	CHECK(format->create_options().is_null());
	CHECK(format->get_layout_class().is_empty());
	CHECK_FALSE(format->nests());
	CHECK_FALSE(format->handles_file("user://x.tst"));
}

TEST_CASE("[DataTableEditorFormat] A format of a DataTable codec gives its name, endings and nesting") {
	const Ref<DataTableEditorFormat> format = memnew(DataTableEditorFormat(DataTable::FORMAT_JSON));
	if (DataTable::get_codec(DataTable::FORMAT_JSON)) {
		CHECK(format->get_format_name() == DataTable::get_format_name(DataTable::FORMAT_JSON));
		CHECK(format->get_file_endings().has("json"));
		CHECK(format->nests());
		CHECK(format->handles_file("res://a/items.JSON"));
	}
	const Ref<DataTableEditorFormat> flat = memnew(DataTableEditorFormat(DataTable::FORMAT_CSV));
	if (DataTable::get_codec(DataTable::FORMAT_CSV)) {
		CHECK_FALSE(flat->nests());
	}
}

TEST_CASE("[DataFormatExportPlugin] A file is a data file when a registered format claims its ending") {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	REQUIRE(formats != nullptr);
	CHECK_FALSE(DataFormatExportPlugin::is_data_file("res://a.zzdata"));
	if (formats->has_format("JSON")) {
		CHECK(DataFormatExportPlugin::is_data_file("res://data/items.JSON"));
	}
	CHECK_FALSE(DataFormatExportPlugin::is_data_file("res://items"));
}

} // namespace TestEditorDataFormat

#endif // TOOLS_ENABLED
