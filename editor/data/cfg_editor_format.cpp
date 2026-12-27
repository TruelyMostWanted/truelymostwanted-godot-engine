/**************************************************************************/
/*  cfg_editor_format.cpp                                                 */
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

#include "cfg_editor_format.h"

#include "core/io/config_file.h"
#include "core/io/file_access.h"
#include "core/variant/variant_parser.h"
#include "editor/data/data_text_edit.h"

PackedStringArray CFGEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	endings.push_back("cfg");
	return endings;
}

static String _encode(const Dictionary &p_sections) {
	Ref<ConfigFile> config;
	config.instantiate();
	for (const Variant &section : p_sections.get_key_list()) {
		if (p_sections[section].get_type() != Variant::DICTIONARY) {
			continue;
		}
		const Dictionary keys = p_sections[section];
		for (const Variant &key : keys.get_key_list()) {
			config->set_value(section, key, keys[key]);
		}
	}
	return config->encode_to_text();
}

Variant CFGEditorFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	Ref<ConfigFile> config;
	config.instantiate();
	if (config->parse(p_text) != OK) {
		return Variant();
	}
	Dictionary sections;
	for (const String &section : config->get_sections()) {
		Dictionary keys;
		for (const String &key : config->get_section_keys(section)) {
			keys[key] = config->get_value(section, key);
		}
		sections[section] = keys;
	}
	return sections;
}

Ref<DataResult> CFGEditorFormat::check_text(const String &p_text, const Ref<Resource> &p_options) const {
	// ConfigFile.parse() prints its error and keeps no line, so the text is read by the same parser here.
	VariantParser::StreamString stream;
	stream.s = p_text;
	int line = 1;
	while (true) {
		VariantParser::Tag tag;
		String key;
		String error;
		Variant value;
		const Error err = VariantParser::parse_tag_assign_eof(&stream, line, error, tag, key, value, nullptr, true);
		if (err == ERR_FILE_EOF) {
			return DataResult::create(Variant(), OK);
		}
		if (err != OK) {
			return DataResult::create(Variant(), err, error, line);
		}
	}
}

Variant CFGEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return FileAccess::exists(p_path) ? get_tree_from_text(FileAccess::get_file_as_string(p_path), p_options) : Variant();
}

Ref<DataResult> CFGEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	if (!FileAccess::exists(p_path)) {
		return DataResult::create(Variant(), ERR_FILE_NOT_FOUND, vformat("The file \"%s\" does not exist.", p_path));
	}
	const Variant tree = get_tree_from_text(FileAccess::get_file_as_string(p_path), p_options);
	if (tree.get_type() == Variant::NIL) {
		return DataResult::create(Variant(), ERR_PARSE_ERROR, vformat("The file \"%s\" is not a valid ConfigFile.", p_path));
	}
	return DataResult::create(tree, OK);
}

Ref<DataResult> CFGEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	if (p_values.get_type() != Variant::DICTIONARY) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "A ConfigFile takes a mapping of sections.");
	}
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		return DataResult::create(Variant(), FileAccess::get_open_error(), vformat("Cannot write \"%s\".", p_path));
	}
	file->store_string(_encode(p_values));
	const Error err = file->get_write_error(ERR_FILE_CANT_WRITE);
	if (err != OK) {
		return DataResult::create(Variant(), err, vformat("Cannot write \"%s\".", p_path));
	}
	return DataResult::create(p_path, OK);
}

Ref<DataResult> CFGEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	DataTextEdit::Edit edit;
	if (!DataTextEdit::parse(p_edit, edit)) {
		return DataResult::create(Variant(), ERR_INVALID_PARAMETER, "The edit has no action.");
	}
	Variant tree = get_tree_from_text(p_text, p_options);
	if (tree.get_type() != Variant::DICTIONARY) {
		return DataResult::create(Variant(), ERR_PARSE_ERROR, "The text is not a valid ConfigFile.");
	}
	const Error err = DataTextEdit::apply(tree, edit);
	if (err != OK) {
		return DataResult::create(Variant(), err, vformat("The edit \"%s\" does not fit the tree.", edit.action));
	}
	const String written = _encode(tree);
	const String merged = DataTextEdit::merge_lines(p_text, written, DataTextEdit::COMMENTS_SEMICOLON, false);
	if (!merged.is_empty() && get_tree_from_text(merged, p_options) == tree) {
		r_patch.text = merged;
		return DataResult::create(merged, OK);
	}
	r_patch.text = written;
	PackedStringArray warnings;
	warnings.push_back("The comments and the formatting of the text could not be kept: the text was written again.");
	return DataResult::create(written, OK, String(), 0, 0, String(), warnings);
}
