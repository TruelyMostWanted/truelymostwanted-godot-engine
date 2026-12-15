/**************************************************************************/
/*  yaml_records.h                                                        */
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

#pragma once

#include "core/io/resource_tree_mapper.h"
#include "core/io/text_data_file.h"

// A `.yaml` or `.yml` data file as a Resource (#871, like TOML): `data` is the tree of the first document; the text is
// kept, so an unchanged file saves as it was.
class YAML : public TextDataFile {
	GDCLASS(YAML, TextDataFile);

	String indent = "  ";
	int document_count = 0;

protected:
	static void _bind_methods();
	virtual Error _parse_data(const String &p_text, const Ref<SerializerOptions> &p_options, Variant &r_data, String &r_error, int &r_line, int &r_column) override;
	virtual Error _encode_data(const Variant &p_data, const Ref<SerializerOptions> &p_options, String &r_text, String &r_error) const override;
	virtual void _get_extensions(List<String> *r_extensions) const override;
	virtual Variant _get_empty_data() const override { return Dictionary(); }
	virtual void _cleared() override { document_count = 0; }

public:
	// Documents of the last parsed text (`---` separated); `data` is the first. 0 before a parse or after an error.
	int get_document_count() const { return document_count; }
	// Block style: the text of one level (spaces; a tab counts as four). Empty writes flow style on one line.
	void set_indent(const String &p_indent);
	String get_indent() const { return indent; }
	// Writes a tree as YAML.
	static Error write_text(const Variant &p_data, const String &p_indent, String &r_text, String &r_error);

	YAML();
};
