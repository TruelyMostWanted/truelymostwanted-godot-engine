/**************************************************************************/
/*  csv_editor_format.cpp                                                 */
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

#include "csv_editor_format.h"

#include "../csv_reader.h"

#include "editor/data/data_text_edit.h"

PackedStringArray CSVEditorFormat::get_file_endings() const {
	PackedStringArray endings;
	endings.push_back("csv");
	endings.push_back("tsv");
	return endings;
}

Ref<DataResult> CSVEditorFormat::write_file(const String &p_path, const Variant &p_values, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::write_file(get_format_name(), p_path, p_values, p_options.is_valid() ? p_options : create_file_options(p_path));
}

Ref<DataResult> CSVEditorFormat::read_file(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::read_file(get_format_name(), p_path, p_options.is_valid() ? p_options : create_file_options(p_path));
}

Variant CSVEditorFormat::get_tree(const String &p_path, const Ref<Resource> &p_options, const Ref<Resource> &p_layout) const {
	return DataTextEdit::get_tree(get_format_name(), p_path, p_options.is_valid() ? p_options : create_file_options(p_path));
}

Variant CSVEditorFormat::get_tree_from_text(const String &p_text, const Ref<Resource> &p_options) const {
	return DataTextEdit::get_tree_from_text(get_format_name(), p_text, p_options);
}

Ref<DataResult> CSVEditorFormat::check_text(const String &p_text, const Ref<Resource> &p_options) const {
	return DataTextEdit::check_text(get_format_name(), p_text, p_options);
}

Ref<Resource> CSVEditorFormat::create_options() const {
	return DataTextEdit::create_options(get_format_name());
}

Ref<Resource> CSVEditorFormat::create_file_options(const String &p_path) const {
	if (p_path.get_extension().to_lower() != "tsv") {
		return Ref<Resource>();
	}
	const Ref<CSVOptions> options = create_options();
	ERR_FAIL_COND_V(options.is_null(), Ref<Resource>());
	options->set_separator("\t"); // The cells may hold more commas than the line has tabs.
	return options;
}

// The text written again from the edited tree.
static Ref<DataResult> _csv_rewrite(const String &p_text, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options) {
	Ref<CSVOptions> options = p_options.is_valid() ? Ref<CSVOptions>(p_options) : Ref<CSVOptions>(DataTextEdit::create_options("CSV"));
	if (options.is_valid() && options->get_separator().is_empty()) {
		// The text is written again: it keeps the separator it has.
		options = options->duplicate();
		const Ref<CSVReader> reader = CSVReader::open_text(p_text, options);
		if (reader.is_valid()) {
			options->set_separator(reader->get_separator());
		}
	}
	return DataTextEdit::rewrite("CSV", p_text, p_edits, options, DataTextEdit::get_shared_tree("CSV", p_text, p_options));
}

Ref<DataResult> CSVEditorFormat::patch_text(const String &p_text, const Dictionary &p_edit, const Ref<Resource> &p_options, TextPatch &r_patch) const {
	const Ref<DataResult> result = _csv_rewrite(p_text, { p_edit }, p_options);
	if (result->is_ok()) {
		r_patch.text = result->get_value();
	}
	return result;
}

bool CSVEditorFormat::patch_records(const String &p_text, const PackedStringArray &p_container, const Vector<Dictionary> &p_edits, const Ref<Resource> &p_options, String &r_text, PackedStringArray &r_warnings) const {
	const Ref<DataResult> result = _csv_rewrite(p_text, p_edits, p_options);
	if (!result->is_ok()) {
		return false;
	}
	r_text = result->get_value();
	r_warnings = result->get_warnings();
	return true;
}
