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

#include "xml_options.h"
#include "xml_text.h"

#include "core/io/data_result.h"
#include "core/object/ref_counted.h"

// Reads an XML file record by record (#850): one 64 KiB chunk and one record in memory. A record is a child element of the top
// element, or the top element itself when it has attributes. Values are text; the element names are ignored. Own parser, Godot's
// XMLParser is not used.
class XMLReader : public RefCounted {
	GDCLASS(XMLReader, RefCounted);

public:
	// What a record is. AUTO: the top element is one record when it has an attribute, else every child element is one.
	enum Mode {
		MODE_AUTO,
		MODE_LIST, // Every child element of the top element.
		MODE_OBJECT, // The top element.
	};

private:
	// An element name read before: the bytes decide equality, the String is shared by every tag of that name.
	struct NameEntry {
		String name;
		LocalVector<uint8_t> bytes;
	};
	static constexpr uint32_t NAME_CACHE_SIZE = 64;

	LocalVector<NameEntry *> name_cache;
	Ref<XMLOptions> options;
	XMLText::ByteSource source;
	Mode mode = MODE_AUTO;
	bool opened = false;
	bool eof = false;
	bool started = false;
	bool single = false;
	String top_name;
	Error error = OK;
	String error_message;
	int error_line = 0;
	PackedStringArray warnings;
	int64_t record_start = 0;
	int top_line = 0;
	int child_line = 0;
	int record_line = 0;
	Dictionary top_attributes;
	bool top_empty = false;
	bool has_child = false;
	bool doctype_warned = false;

	void _fail(Error p_error, const String &p_message);
	void _warn(const String &p_message);
	void _start(const Ref<XMLOptions> &p_options);
	bool _expect(char p_char);
	void _skip_space();
	bool _read_name(String &r_name, const NameEntry **r_entry = nullptr);
	bool _match_end_name(const NameEntry *p_entry);
	bool _read_reference(LocalVector<uint8_t> &r_bytes);
	bool _read_attribute_value(String &r_value);
	bool _skip_until(const char *p_end);
	bool _read_until(const char *p_end, LocalVector<uint8_t> &r_bytes);
	bool _read_prolog();
	bool _check_declaration(const String &p_text);
	bool _read_start_tag(const String &p_name, Dictionary &r_attributes, bool &r_empty);
	bool _read_leaf(const NameEntry *p_entry, Variant &r_value);
	bool _read_element(int p_depth, String &r_name, Variant &r_value);
	bool _read_content(const String &p_name, const NameEntry *p_entry, const Dictionary *p_attributes, bool p_empty, int p_depth, Variant &r_value);
	void _clear_names();
	bool _read_top();
	void _seek_child();
	void _ensure_started();
	bool _next_record(Variant &r_record);

protected:
	static void _bind_methods();

public:
	static Ref<XMLReader> open(const String &p_path, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());

	// C++: reads a text instead of a file (text calls, checks).
	static Ref<XMLReader> open_text(const String &p_text, const Ref<XMLOptions> &p_options = Ref<XMLOptions>());
	// C++: what a record is, before the first read.
	void set_mode(Mode p_mode) { mode = p_mode; }
	// The top element was one record (its attributes and children).
	bool is_single() const { return single; }
	bool has_top_attributes() const { return !top_attributes.is_empty(); }
	// The line of the start tag of the record read last, and of the top element.
	int get_record_line() const { return record_line; }
	int get_top_line() const { return top_line; }

	bool is_open() const { return opened; }
	Variant read_record();
	Array read_records(int p_count);
	bool is_eof();
	int get_line() const { return source.get_line(); }
	Ref<DataResult> get_result() const;
	void close();

	~XMLReader();
};
