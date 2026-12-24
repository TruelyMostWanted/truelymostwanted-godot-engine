/**************************************************************************/
/*  osm_map_builder.h                                                     */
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

#include "open_street_map.h"

#include "core/templates/hash_map.h"
#include "core/templates/pair.h"

// One place, line or relation as it stands in a file. The same one is filled again and again.
struct OSMElement {
	enum Kind {
		KIND_NODE = 1,
		KIND_WAY = 2,
		KIND_RELATION = 4,
		KIND_ALL = 7,
	};

	int kind = KIND_NODE;
	int64_t id = 0; // 64 bit, there are more than 14 billion of them.
	double latitude = 0.0;
	double longitude = 0.0;
	LocalVector<int64_t> refs; // The points of a line.
	LocalVector<Pair<String, String>> tags;

	void clear(int p_kind);
};

// Gives the elements of a map file, one after another and as often as asked. One subclass per file format.
class OSMSource {
protected:
	Error error = OK;
	String error_message;
	int error_line = 0;

	bool _fail(Error p_error, const String &p_message, int p_line = 0); // Always false.

public:
	// The part of the world that the file says it has.
	struct Bounds {
		bool known = false;
		double min_latitude = 0.0;
		double min_longitude = 0.0;
		double max_latitude = 0.0;
		double max_longitude = 0.0; // Less than the smallest one if the part crosses the date line.
	};
	Bounds bounds;

	// Opens the file and reads its head.
	virtual bool open(const String &p_path) = 0;
	// Starts from the first element again. Only elements of `p_kinds` are given.
	virtual bool restart(int p_kinds) = 0;
	// False at the end of the file or at an error.
	virtual bool read(OSMElement &r_element) = 0;

	Error get_error() const { return error; }
	const String &get_error_message() const { return error_message; }
	int get_error_line() const { return error_line; }

	virtual ~OSMSource() {}
};

// Makes the lists of a map out of a file, in passes over the file and in steps that can stop at any time.
class OSMMapBuilder {
public:
	struct Options {
		int64_t max_points = 2000000;
	};

private:
	enum Phase {
		PHASE_FEATURES, // The places and lines that become features.
		PHASE_POINTS, // The positions of all their points.
		PHASE_BUILD,
		PHASE_DONE,
	};

	struct Place {
		int64_t id = 0;
		Vector2 position;
		int32_t first_tag = 0;
		int32_t tag_count = 0;
	};

	struct Line {
		int64_t id = 0;
		uint32_t first_ref = 0;
		uint32_t ref_count = 0;
		int32_t first_tag = 0;
		int32_t tag_count = 0;
		bool area = false;
	};

	OSMSource *source = nullptr;
	Options options;
	OpenStreetMapProjection projection;
	OSMElement element;

	LocalVector<Phase> phases;
	uint32_t phase = 0;
	uint32_t build_index = 0;

	Error error = OK;
	String error_message;
	int error_line = 0;

	OSMSource::Bounds extent;

	HashMap<String, int32_t> string_places;
	LocalVector<Place> places;
	LocalVector<Line> lines;
	LocalVector<int64_t> refs;
	int64_t point_count = 0;

	// Sorted ids of the points that are needed, and where they are.
	LocalVector<int64_t> point_ids;
	LocalVector<Vector2> point_positions;
	LocalVector<bool> point_found;

	OpenStreetMapData data;

	bool _fail(Error p_error, const String &p_message, int p_line = 0); // Always false.
	bool _start_phase();
	bool _end_phase();
	void _set_center();
	bool _count_points(int64_t p_count);
	int32_t _add_string(const String &p_text);
	void _add_tags(int32_t &r_first_tag, int32_t &r_tag_count);
	bool _is_area() const;
	bool _read_feature();
	void _read_point();
	void _prepare_points();
	int64_t _find_point(int64_t p_id) const;
	void _add_feature(int64_t p_id, OpenStreetMapFeature::Source p_source, OpenStreetMap::FeatureType p_type, int32_t p_first_tag, int32_t p_tag_count, uint32_t p_first_ring);
	bool _build_next();

public:
	// Works for about this time. True as long as there is more to do.
	bool step(uint64_t p_max_usec = UINT64_MAX);

	Error get_error() const { return error; }
	const String &get_error_message() const { return error_message; }
	int get_error_line() const { return error_line; }
	// The finished lists. Valid when step() is done without an error.
	OpenStreetMapData &get_data() { return data; }

	OSMMapBuilder(OSMSource *p_source, const Options &p_options);
};
