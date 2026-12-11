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

#include "core/io/record_reader.h"
#include "core/io/record_writer.h"
#include "core/io/resource_text_serializer.h"
#include "core/io/text_data_file.h"

// A `.yaml` or `.yml` data file as a Resource (#871, like TOML): `data` is the tree of the first document; the text is
// kept, so an unchanged file saves as it was. Also the text format of the DataTable codec (the record reader and writer below).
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
	// Writes a tree as YAML for the DataTable codec.
	static Error write_text(const Variant &p_data, const ResourceTextSerializer::Options &p_options, String &r_text, String &r_error);

	YAML();
};

// The 0.3.2 reader of the DataTable codec, unbound since #853 (the module reader is YAMLReader). A YAML table: a block sequence of records at the root, or a block sequence or mapping of records under one root key
// (`Items:`). Each record is cut out by its indentation and parsed with YAML. Other shapes (flow style, several root
// keys or documents) are read whole once.
class YAMLRecordReader : public RecordReader {
	GDCLASS(YAMLRecordReader, RecordReader);

	// The indentation of the record lines and whether they are sequence items ("- ").
	int record_indent = 0;
	bool sequence = true;
	// The text of the record being read (kept for the next one).
	LocalVector<uint8_t> slice_bytes;

	bool _read_line(String &r_line, int &r_indent, bool &r_content);
	Error _read_whole(const String &p_reason);
	bool _read_flat(const LocalVector<uint8_t> &p_slice);
	// One trimmed field line of a flat record (its first line starts with "- "); `r_field_indent` is the indentation of the
	// fields, -1 before the first line. False if the line is not a plain `key: value`.
	bool _flat_line(const char *p_begin, const char *p_end, int p_indent, int &r_field_indent);
	// The record at the window in the window's memory (plain values only). False: the generic code reads it.
	bool _read_record_view();

protected:
	static void _bind_methods();
	virtual Ref<TextDataFile> _new_format() const override { return memnew(YAML); }
	virtual Error _start() override;
	virtual bool _has_next() override;
	virtual bool _read_next() override;

public:
	static Ref<YAMLRecordReader> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<YAML> &p_format = Ref<YAML>());
	static Ref<YAMLRecordReader> open_buffer(const PackedByteArray &p_bytes, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<YAML> &p_format = Ref<YAML>());
};

// The 0.3.2 writer of the DataTable codec, unbound since #853 (the module writer is YAMLWriter). Writes `Items:` with a block sequence of records (or a mapping keyed by the key column), each record emitted the same way as the whole document. Flow style (empty SerializerOptions.indent) writes one line.
class YAMLRecordWriter : public RecordWriter {
	GDCLASS(YAMLRecordWriter, RecordWriter);

	String flow_prefix;

	Error _emit(const Variant &p_records, String &r_text);

protected:
	static void _bind_methods();
	virtual Error _write_record() override;
	virtual Error _write_end() override;
	virtual Error _write_comment(const String &p_text) override;

public:
	static Ref<YAMLRecordWriter> open(const String &p_path, const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<YAML> &p_format = Ref<YAML>());
	static Ref<YAMLRecordWriter> open_buffer(const Ref<SerializerOptions> &p_options = Ref<SerializerOptions>(), const Ref<YAML> &p_format = Ref<YAML>());
	virtual ~YAMLRecordWriter() override { close(); }
};
