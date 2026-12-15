/**************************************************************************/
/*  test_data_file_resources.cpp                                          */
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

#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

TEST_FORCE_LINK(test_data_file_resources)

#include "core/config/engine.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/text_file.h"
#include "core/object/class_db.h"
#include "core/variant/variant_parser.h"
#include "tests/test_utils.h"

#include "modules/modules_enabled.gen.h" // For toml, yaml.

// The data file resources of the format modules (#840, #846, #849, #852, #855): the text is the truth, `data` a read-only view of it.
// The rules all of them share; what one format reads is tested in its module.
namespace TestDataFileResources {

struct Sample {
	const char *format;
	const char *ending;
	const char *text;
	const char *data; // `data` of the text, as var_to_str() without line breaks.
	const char *other_text;
	const char *broken_text;
	int broken_line;
	const char *empty; // `data` without a text and after an error.
};

static const Sample samples[] = {
#ifdef MODULE_TOML_ENABLED
	{ "TOML", "toml", "# the server\n[server]\nport = 8080\nnames = [\"a\", { x = 1 }]\n", "{\"server\": {\"names\": [\"a\", {\"x\": 1}],\"port\": 8080}}", "a = 1\n", "a = 1\nb = \n", 2, "{}" },
#endif
#ifdef MODULE_YAML_ENABLED
	{ "YAML", "yaml", "# the server\nserver:\n  port: 8080\n  names: [a, { x: 1 }]\n", "{\"server\": {\"names\": [\"a\", {\"x\": 1}],\"port\": 8080}}", "a: 1\n", "a: 1\nb: [1\n", 2, "null" },
#endif
	{ "INI", "ini", "; the server\n[server]\nport=8080\n\n[items/0]\nx=1\n", "{\"items\": [{\"x\": \"1\"}],\"server\": {\"port\": \"8080\"}}", "a=1\n", "a=1\n[b\n", 2, "{}" },
	{ "CSV", "csv", "id,note\n007,\"a, b\"\n8,\n9\n", "[{\"id\": \"007\",\"note\": \"a, b\"}, {\"id\": \"8\",\"note\": \"\"}, {\"id\": \"9\",\"note\": \"\"}]", "a\n1\n", "a\n1\n2,3\n", 3, "[]" },
	{ "XML", "xml", "<!-- the level -->\n<level>\n\t<spawn x=\"4\"/>\n\t<p>Go <b>on</b></p>\n</level>\n", "{\"attributes\": {},\"children\": [{\"attributes\": {\"x\": \"4\"},\"children\": [],\"name\": \"spawn\",\"text\": \"\"}, {\"attributes\": {},\"children\": [\"Go \", {\"attributes\": {},\"children\": [\"on\"],\"name\": \"b\",\"text\": \"on\"}],\"name\": \"p\",\"text\": \"Go \"}],\"name\": \"level\",\"text\": \"\"}", "<a/>", "<a>\n<b></a>\n", 2, "{}" },
	{ "", "", "", "", "", "", 0, "" },
};

static bool is_available(const Sample &p_sample) {
	return ClassDB::class_exists(p_sample.format); // False for a module that is off, and for the end of the list.
}

static String one_line(const Variant &p_value) {
	String text;
	VariantWriter::write_to_string(p_value, text);
	return text.replace("\n", "");
}

static bool is_read_only_tree(const Variant &p_value) {
	if (p_value.get_type() == Variant::DICTIONARY) {
		const Dictionary map = p_value;
		bool read_only = map.is_read_only();
		for (const KeyValue<Variant, Variant> &kv : map) {
			read_only = read_only && is_read_only_tree(kv.value);
		}
		return read_only;
	}
	if (p_value.get_type() == Variant::ARRAY) {
		const Array list = p_value;
		bool read_only = list.is_read_only();
		for (const Variant &element : list) {
			read_only = read_only && is_read_only_tree(element);
		}
		return read_only;
	}
	return true;
}

static void write_bytes(const String &p_path, const Vector<uint8_t> &p_bytes) {
	const Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_buffer(p_bytes);
}

static Ref<TextFile> make_file(const Sample &p_sample) {
	const Ref<TextFile> file = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate(p_sample.format)));
	REQUIRE(file.is_valid());
	return file;
}

TEST_CASE("[DataFileResource] The text gives a read-only data, an error empties it (#879)") {
	for (const Sample &sample : samples) {
		if (!is_available(sample)) {
			continue;
		}
		CAPTURE(sample.format);
		CHECK(ClassDB::get_parent_class(sample.format) == StringName("TextFile"));
		const Ref<TextFile> file = make_file(sample);
		CHECK(one_line(file->get("data")) == sample.empty);
		CHECK(is_read_only_tree(file->get("data")));
		CHECK(file->get_error_message().is_empty());

		SIGNAL_WATCH(file.ptr(), "changed");
		const Array once = { {} };
		file->set_text(sample.text);
		SIGNAL_CHECK("changed", once);
		CHECK(one_line(file->get("data")) == sample.data);
		CHECK(is_read_only_tree(file->get("data")));
		CHECK(file->get_text() == sample.text);

		// Only the text changes the data.
		bool valid = true;
		file->set("data", Dictionary(), &valid);
		CHECK_FALSE(valid);
		CHECK(one_line(file->get("data")) == sample.data);
		SIGNAL_CHECK_FALSE("changed");

		file->set_text(sample.broken_text);
		SIGNAL_CHECK("changed", once);
		CHECK_FALSE(file->get_error_message().is_empty());
		CHECK_FALSE(file->get_error_message().begins_with("Line "));
		CHECK(file->get_error_line() == sample.broken_line);
		CHECK(file->get_text() == sample.broken_text);
		CHECK(one_line(file->get("data")) == sample.empty);
		file->set("text", sample.text);
		SIGNAL_CHECK("changed", once);
		CHECK(file->get_error_message().is_empty());
		CHECK(file->get_error_line() == 0);
		CHECK(one_line(file->get("data")) == sample.data);
		SIGNAL_UNWATCH(file.ptr(), "changed");

		// The text is stored and hidden in the Inspector, the data neither stored nor shown.
		List<PropertyInfo> properties;
		file->get_property_list(&properties);
		int found = 0;
		for (const PropertyInfo &property : properties) {
			if (property.name == "text") {
				CHECK((property.usage & (PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_EDITOR)) == PROPERTY_USAGE_STORAGE);
				found++;
			} else if (property.name == "data") {
				CHECK((property.usage & (PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_EDITOR)) == 0);
				found++;
			}
		}
		CHECK(found == 2);
		const Ref<TextFile> copy = file->duplicate();
		REQUIRE(copy.is_valid());
		CHECK(copy->get_text() == sample.text);
		CHECK(one_line(copy->get("data")) == sample.data);
	}
}

TEST_CASE("[DataFileResource] A file loads as its class and is saved byte by byte (#879)") {
	for (const Sample &sample : samples) {
		if (!is_available(sample)) {
			continue;
		}
		CAPTURE(sample.format);
		const String path = TestUtils::get_temp_path("data_file_resource." + String(sample.ending));
		const String moved = TestUtils::get_temp_path("data_file_resource_moved." + String(sample.ending));
		Vector<uint8_t> marked = { 0xEF, 0xBB, 0xBF };
		marked.append_array(String(sample.text).replace("\n", "\r\n").to_utf8_buffer());
		write_bytes(path, marked);
		CHECK(ResourceLoader::get_resource_type(path) == sample.format);
		const Ref<TextFile> file = ResourceLoader::load(path, sample.format);
		REQUIRE(file.is_valid());
		CHECK(file->get_class() == sample.format);
		CHECK(one_line(file->get("data")) == sample.data);
		CHECK(ResourceSaver::save(file, moved) == OK);
		CHECK(FileAccess::get_file_as_bytes(moved) == marked);
		ERR_PRINT_OFF;
		CHECK(ResourceSaver::save(file, TestUtils::get_temp_path("data_file_resource.tres")) == ERR_FILE_UNRECOGNIZED);
		ERR_PRINT_ON;

		// The file changes: the resource in the cache takes the new text, also after it was moved.
		write_bytes(path, String(sample.other_text).to_utf8_buffer());
		CHECK(ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_REPLACE) == file);
		CHECK(file->get_text() == sample.other_text);
		CHECK(one_line(file->get("data")) != sample.data);
		CHECK(ResourceSaver::save(file, path) == OK);
		CHECK(FileAccess::get_file_as_bytes(path) == String(sample.other_text).to_utf8_buffer());
		write_bytes(moved, String(sample.text).to_utf8_buffer());
		file->set_path(moved);
		file->reload_from_file();
		CHECK(one_line(file->get("data")) == sample.data);

		// A file that cannot be read gives an error and changes nothing.
		write_bytes(path, { 'a', 0xE9, 0x28, 0xFF });
		ERR_PRINT_OFF;
		CHECK(file->load(path) == ERR_INVALID_DATA);
		CHECK(file->get_error_message().contains("UTF-8"));
		CHECK(file->get_text() == sample.text);
		CHECK(one_line(file->get("data")) == sample.data);
		CHECK(ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE).is_null());
		write_bytes(path, String(sample.broken_text).to_utf8_buffer());
		CHECK(ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE).is_null());
		CHECK(file->load(path) == ERR_PARSE_ERROR);
		CHECK(file->get_error_line() == sample.broken_line);
		DirAccess::remove_absolute(path);
		CHECK(file->load(path) != OK);
		ERR_PRINT_ON;
		DirAccess::remove_absolute(moved);
	}
}

TEST_CASE("[TextFile] The text of a data file is the same in a game, which keeps its bytes, and in the editor (#879)") {
	const struct {
		const char *name;
		const char *text;
	} files[] = {
		{ "TOML", "a = \"\xC3\xA4 \xF0\x9F\x98\x80\" # \xE2\x82\xAC\r\n" },
		{ "YAML", "a: \xC3\xA4 \xF0\x9F\x98\x80 # \xE2\x82\xAC\r\n" },
		{ "INI", "; \xE2\x82\xAC\r\na=\xC3\xA4 \xF0\x9F\x98\x80\r\n" },
		{ "CSV", "a\r\n\xC3\xA4 \xF0\x9F\x98\x80\r\n" },
		{ "XML", "<!-- \xE2\x82\xAC --><a>\xC3\xA4 \xF0\x9F\x98\x80</a>\r\n" },
	};
	const bool editor_hint = Engine::get_singleton()->is_editor_hint();
	for (const bool editor : { false, true }) {
		Engine::get_singleton()->set_editor_hint(editor);
		for (const auto &entry : files) {
			const Ref<TextFile> file = Ref<TextFile>(Object::cast_to<TextFile>(ClassDB::instantiate(entry.name)));
			if (file.is_null()) {
				continue; // The module is off.
			}
			CHECK_FALSE(file->has_text());
			const String text = String::utf8(entry.text);
			file->set_text(text);
			CHECK_MESSAGE(file->get_error_message().is_empty(), entry.name);
			CHECK(file->has_text());
			CHECK_MESSAGE(file->get_text() == text, entry.name);
			CHECK(Ref<TextFile>(file->duplicate())->get_text() == text);
			const String marked = String::chr(0xFEFF) + text; // Decoding bytes would drop it.
			file->set_text(marked);
			CHECK_MESSAGE(file->get_text() == marked, entry.name);
			file->set_text(String());
			CHECK_FALSE(file->has_text());
			CHECK(file->get_text().is_empty());
		}
	}
	Engine::get_singleton()->set_editor_hint(editor_hint);
}

} // namespace TestDataFileResources
