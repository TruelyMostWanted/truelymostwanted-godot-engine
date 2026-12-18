/**************************************************************************/
/*  csv.h                                                                 */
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

#include "core/io/packed_text.h"
#include "core/io/text_file.h"
#include "core/variant/array.h"

// A CSV file as a resource (#843): the text, and every line as a Dictionary of column name to String in the read-only `data`.
// The first line is the header, the separator is a tab for `.tsv` and else detected; the Project Settings do not change this.
// CSVReader reads large files line by line, CSVDeserializer gives typed objects.
class CSV : public TextFile {
	GDCLASS(CSV, TextFile);

	PackedText packed_text;
	Array data;

protected:
	static void _bind_methods();

	virtual bool editor_can_reload_from_file() override { return true; }
	virtual Error _text_changed() override;

public:
	virtual bool has_text() const override { return !packed_text.is_empty() || TextFile::has_text(); }
	virtual String get_text() const override { return packed_text.get(text); }
	Variant get_data() const { return data; }

	CSV();
};
