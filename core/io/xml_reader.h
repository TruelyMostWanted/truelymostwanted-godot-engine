/**************************************************************************/
/*  xml_reader.h                                                          */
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

#include "core/io/record_reader.h"
#include "core/io/xml_format.h"
#include "core/io/xml_parser.h"

// An XML table: the root element is the table, each child element one record. A record's attributes and child
// elements are its cells (`<Item Id="1"/>` or `<Item><Id>1</Id></Item>`), as text. Names that are no XML names are
// written as _xHHHH_ and read back. One record element is parsed at a time with XMLParser.
class XMLRecordReader : public RecordReader {
	GDCLASS(XMLRecordReader, RecordReader);

	enum Markup {
		MARKUP_NONE,
		MARKUP_START,
		MARKUP_END,
		MARKUP_EMPTY,
		MARKUP_OTHER,
	};

	// What _scan_record() found: a complete record, one that goes on beyond the bytes it was given, or one that only the
	// generic reader reads (attributes, nesting, CDATA, comments, numeric entities).
	enum ScanResult {
		SCAN_DONE,
		SCAN_MORE,
		SCAN_GENERIC
	};

	Ref<XMLParser> parser;
	String row_name_cached;
	CharString row_name_utf8;
	// `<Items/>`: a table without records.
	bool empty_root = false;

	Markup _scan_markup(LocalVector<uint8_t> *r_bytes, String *r_name = nullptr);
	Error _read_whole();
	ScanResult _scan_record(const char *p_begin, const char *p_end, int &r_used);
	bool _read_flat();

protected:
	static void _bind_methods();
	virtual Ref<TextDataFile> _new_format() const override { return memnew(XML); }
	virtual Error _start() override;
	virtual bool _has_next() override;
	virtual bool _read_next() override;

public:
	static Ref<XMLRecordReader> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<XML> &p_format = Ref<XML>());
	static Ref<XMLRecordReader> open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<XML> &p_format = Ref<XML>());
};
