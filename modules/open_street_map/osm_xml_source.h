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

// The elements of an `.osm` file, which is XML.
class OSMXMLSource : public OSMSource {
	Ref<XMLParser> parser;
	uint64_t length = 0;
	int line_base = 0; // The parser goes on counting when it starts again.
	int kinds = OSMElement::KIND_ALL;
	LocalVector<String> open_names; // Every element around the current one.
	bool pending = false; // The current node of the parser was not looked at yet.
	bool root_closed = false;

	int _get_line() const { return parser->get_current_line() - line_base + 1; }
	bool _fail_here(const String &p_message);
	// The next start or end of an element, both at once for an empty one. False at the end of the file or at an error.
	struct Event {
		String name;
		uint32_t level = 0; // The number of elements around it.
		bool opened = false;
		bool closed = false;
	};
	bool _next(Event &r_event);
	bool _get_id(const String &p_attribute, int64_t &r_id);
	bool _get_degrees(const String &p_attribute, double &r_degrees);
	void _read_bounds();
	bool _read_child(const String &p_name, OSMElement &r_element);

public:
	// True if the file starts as XML does.
	static bool is_xml(const Ref<FileAccess> &p_file);

	virtual bool open(const String &p_path) override;
	virtual bool restart(int p_kinds) override;
	virtual bool read(OSMElement &r_element) override;
	virtual uint64_t get_position() const override { return parser->get_node_offset(); }
	virtual uint64_t get_length() const override { return length; }
};
