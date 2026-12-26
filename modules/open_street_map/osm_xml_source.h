/**************************************************************************/
/*  osm_xml_source.h                                                      */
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

#include "osm_map_builder.h"

#include "core/io/file_access.h"
#include "core/io/xml_parser.h"

// The elements of an `.osm` file, which is XML. The file is read in parts: only the tag between two brackets has to fit
// into the buffer, and the parser gets one of them at a time.
class OSMXMLSource : public OSMSource {
	// Finds a byte that is no text, so the parser does not print one error for each of them. Works across the parts of a file.
	struct UTF8Check {
		uint32_t code = 0;
		uint32_t smallest = 0;
		int left = 0;

		bool add(const uint8_t *p_bytes, uint64_t p_count);
	};

	Ref<FileAccess> file;
	uint64_t length = 0;
	LocalVector<uint8_t> buffer; // With one byte more, for the end of a text.
	uint64_t buffer_offset = 0; // Where the buffer stands in the file.
	uint32_t position = 0; // The next byte in the buffer.
	uint32_t filled = 0;
	const char *skip_until = nullptr; // The end of the comment that is passed.
	int line = 1;
	UTF8Check text_check;
	uint64_t checked = 0; // So many bytes of the file are text.

	Ref<XMLParser> parser; // Has the current tag.
	int kinds = OSMElement::KIND_ALL;
	LocalVector<String> open_names; // Every element around the current one.
	bool root_closed = false;
	bool inside = false; // An element was begun and is not finished.

	bool _fail_here(const String &p_message);
	bool _fill();
	void _skip(uint32_t p_count);
	uint32_t _find_tag_end() const;
	bool _next_tag(bool &r_found);
	// The next start or end of an element, both at once for an empty one. If `r_found` is false, one more part of the
	// file was read without one. False at the end of the file or at an error.
	struct Event {
		String name;
		uint32_t level = 0; // The number of elements around it.
		bool opened = false;
		bool closed = false;
	};
	bool _next(Event &r_event, bool &r_found);
	bool _get_id(const String &p_attribute, int64_t &r_id);
	bool _get_degrees(const String &p_attribute, double &r_degrees);
	void _read_bounds();
	bool _read_child(const String &p_name, OSMElement &r_element);

public:
	// True if the file starts as XML does.
	static bool is_xml(const Ref<FileAccess> &p_file);

	virtual bool open(const String &p_path) override;
	virtual bool restart(int p_kinds) override;
	virtual bool read_part(OSMElement &r_element, bool &r_found) override;
	virtual uint64_t get_position() const override { return buffer_offset + position; }
	virtual uint64_t get_length() const override { return length; }
	// The bytes of the file that are held at once, for the tests.
	uint64_t get_buffer_size() const { return buffer.size(); }
};
