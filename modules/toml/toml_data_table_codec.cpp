/**************************************************************************/
/*  toml_data_table_codec.cpp                                             */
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

#include "toml_data_table_codec.h"

#include "toml.h"

#include "core/io/data_table.h"

// `[[Items]]` tables, or `[Items.<key>]` tables keyed by the column `Key`. TOML has no null: null cells are left out.

static Error _toml_read_table(const String &p_text, DataTableCodecContext &r_context, DataTableRowSink &r_sink) {
	Dictionary data;
	int line = 0;
	int column = 0;
	const Error err = TOML::parse_text(p_text, data, r_context.error, line, column);
	if (err != OK) {
		r_context.error = vformat("Line %d: %s", line, r_context.error);
		return err;
	}
	return DataTableRecords::read(data, r_context, r_sink);
}

static Error _toml_write_table(const DataTableRowSource &p_source, DataTableCodecContext &r_context, String &r_text) {
	Variant records;
	const Error err = DataTableRecords::write(p_source, r_context, records, true);
	if (err != OK) {
		return err;
	}
	Dictionary root;
	root[String(r_context.get_table_name_or_default())] = records;
	return TOML::write_text(root, r_text, r_context.error);
}

void register_toml_data_table_codec() {
	DataTableCodec codec;
	codec.extensions = "toml";
	codec.keyed = true;
	codec.read_text = &_toml_read_table;
	codec.write_text = &_toml_write_table;
	DataTable::register_codec(DataTable::FORMAT_TOML, codec);
}

void unregister_toml_data_table_codec() {
	DataTable::unregister_codec(DataTable::FORMAT_TOML);
}
