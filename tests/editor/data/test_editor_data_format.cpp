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

class TestPluginFormat : public EditorDataFormat {
	String name;
	String ending;

public:
	String get_format_name() const override { return name; }
	PackedStringArray get_file_endings() const override {
		PackedStringArray endings;
		endings.push_back(ending);
		return endings;
	}
	TestPluginFormat(const String &p_name, const String &p_ending) :
			name(p_name), ending(p_ending) {}
};

TEST_CASE("[EditorDataFormats] A ending with a leading dot gives a clean filter") {
	const Ref<EditorDataFormat> format = memnew(TestPluginFormat("Plugin", ".zzp"));
	CHECK(EditorDataFormats::get_format_filter(format) == "*.zzp ; Plugin");
}

TEST_CASE("[EditorDataFormats] A second format for a taken ending registers and warns, the first keeps the ending") {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	REQUIRE(formats != nullptr);
	const Ref<EditorDataFormat> first = memnew(TestPluginFormat("First", "zzdup"));
	const Ref<EditorDataFormat> second = memnew(TestPluginFormat("Second", ".zzdup"));
	REQUIRE(formats->register_format(first) == OK);
	ERR_PRINT_OFF;
	CHECK(formats->register_format(second) == OK);
	ERR_PRINT_ON;
	CHECK(formats->get_format_for_file("res://a.zzdup") == first);
	CHECK(formats->unregister_format("First"));
	CHECK(formats->unregister_format("Second"));
}

TEST_CASE("[DataTableEditorFormat] The table filters skip plugin formats and name the binary format Binary") {
	EditorDataFormats *formats = EditorDataFormats::get_singleton();
	REQUIRE(formats != nullptr);
	const Ref<EditorDataFormat> plugin = memnew(TestPluginFormat("Plugin", "zzp"));
	REQUIRE(formats->register_format(plugin) == OK);
	const PackedStringArray filters = DataTableEditorFormat::get_table_file_filters();
	CHECK_FALSE(filters.has("*.zzp ; Plugin"));
	CHECK(formats->get_file_filters().has("*.zzp ; Plugin"));
	CHECK_FALSE(String(",").join(filters).contains("BINARY"));
	CHECK(formats->unregister_format("Plugin"));
}

} // namespace TestEditorDataFormat

#endif // TOOLS_ENABLED
