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
#include "core/templates/hash_set.h"
#include "core/templates/pair.h"

// One place, line or relation as it stands in a file. The same one is filled again and again.
struct OSMElement {
	enum Kind {
		KIND_NODE = 1,
		KIND_WAY = 2,
		KIND_RELATION = 4,
		KIND_ALL = 7,
	};

	struct Member {
		int kind = KIND_NODE;
		int64_t id = 0;
		String role;
	};

	int kind = KIND_NODE;
	int64_t id = 0; // 64 bit, there are more than 14 billion of them.
	double latitude = 0.0;
	double longitude = 0.0;
	LocalVector<int64_t> refs; // The points of a line.
	LocalVector<Member> members; // The parts of a relation.
	LocalVector<Pair<String, String>> tags;

	void clear(int p_kind);
	int64_t get_part_count() const { return int64_t(refs.size()) + members.size() + tags.size(); }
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
	// The most points, members and tags of one element. More is ERR_OUT_OF_MEMORY, before they are held.
	int64_t max_parts = INT64_MAX;

	// Opens the file and reads its head.
	virtual bool open(const String &p_path) = 0;
	// Starts from the first element again. Only elements of `p_kinds` are given.
	virtual bool restart(int p_kinds) = 0;
	// Reads a small part of the file and stops at the next element. If `r_found` is false, `r_element` may be
	// half done, so the next call needs the same one. False at the end of the file or at an error.
	virtual bool read_part(OSMElement &r_element, bool &r_found) = 0;
	// The next element, however far away it is. False at the end of the file or at an error.
	bool read(OSMElement &r_element);
	virtual uint64_t get_position() const = 0;
	virtual uint64_t get_length() const = 0;

	Error get_error() const { return error; }
	const String &get_error_message() const { return error_message; }
	int get_error_line() const { return error_line; }

	virtual ~OSMSource() {}
};

// Makes the lists of a map out of a file, in passes over the file and in steps that can stop at any time.
class OSMMapBuilder {
public:
	struct Options {
		double center_latitude = 0.0; // Both 0: the middle of the file.
		double center_longitude = 0.0;
		Vector2 size; // Meters. (0, 0): the whole file.
		int64_t max_points = 2000000;
	};

	// Closed rings with their points.
	struct Shape {
		LocalVector<Vector2> points;
		LocalVector<OpenStreetMapRing> rings;
	};

private:
	enum Phase {
		PHASE_EXTENT, // Only if the file does not say which part of the world it has.
		PHASE_FEATURES, // The places, lines and relations that become features.
		PHASE_LINES, // The missing lines of areas.
		PHASE_POINTS, // The positions of all their points.
		PHASE_BUILD,
		PHASE_DONE,
	};

	struct Pass {
		Phase phase = PHASE_DONE;
		int kinds = 0; // What is read from the file, 0 for nothing.
	};

	enum PointState : uint8_t {
		POINT_MISSING,
		POINT_FOUND,
		POINT_TOO_FAR, // Beyond 85 degrees.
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
		bool feature = false; // False: only a part of an area.
	};

	// A line of an area.
	struct Part {
		int64_t line = 0;
		bool hole = false;
	};

	struct Relation {
		int64_t id = 0;
		uint32_t first_part = 0;
		uint32_t part_count = 0;
		int32_t first_tag = 0;
		int32_t tag_count = 0;
	};

	OSMSource *source = nullptr;
	Options options;
	OpenStreetMapProjection projection;
	OSMElement element;

	LocalVector<Pass> passes;
	uint32_t pass = 0;
	uint32_t build_index = 0;
	float progress = 0.0;

	Error error = OK;
	String error_message;
	int error_line = 0;

	OSMSource::Bounds extent;
	double extent_base = 0.0; // Longitude of the first place, so an extent across the date line stays in one piece.
	bool collect_extent = false; // The extent is not known, but the center is: no pass of its own.

	bool has_center = false;
	bool has_square = false;
	double square_min_latitude = 0.0;
	double square_max_latitude = 0.0;
	double square_half_width = 0.0; // Degrees.
	int last_kind = 0;
	HashSet<int64_t> places_inside; // In the square, with a tag or not.
	HashSet<int64_t> lines_inside; // With at least one of these places.

	HashMap<String, int32_t> string_places;
	LocalVector<Place> places;
	LocalVector<Line> lines;
	LocalVector<int64_t> refs;
	LocalVector<Relation> relations;
	LocalVector<Part> parts;
	HashMap<int64_t, int32_t> line_places; // For each line of an area its place in `lines`, or -1.
	int64_t point_count = 0;
	int64_t max_parts = 0; // The limit for everything that is no point: tags, members, places in the square.
	int64_t text_size = 0;
	int64_t feature_tag_count = 0; // The areas of one relation have their tags each.
	uint64_t peak_places = 0;

	int64_t missing_parts = 0; // Points and lines.
	int64_t open_areas = 0;
	int64_t too_far_points = 0;

	// Sorted ids of the points that are needed, and where they are.
	LocalVector<int64_t> point_ids;
	LocalVector<Vector2> point_positions;
	LocalVector<uint8_t> point_states;

	OpenStreetMapData data;

	bool _fail(Error p_error, const String &p_message, int p_line = 0); // Always false.
	bool _fail_empty(); // Always false.
	bool _start_pass();
	bool _end_pass();

	void _read_extent();
	void _finish_extent();
	double _get_extent_width() const;
	void _set_center();
	void _set_bounds();
	bool _is_inside(double p_latitude, double p_longitude) const;

	bool _count_points(int64_t p_count);
	bool _check_points(int64_t p_count);
	bool _check_parts(int64_t p_count);
	int32_t _add_string(const String &p_text);
	bool _add_tags(int32_t &r_first_tag, int32_t &r_tag_count);
	bool _is_area() const;
	bool _add_line(bool p_feature);
	bool _add_relation();
	bool _read_feature();
	bool _split_features();
	bool _finish_features();

	void _find_lines(uint32_t p_first);
	int64_t _count_missing_lines() const;
	bool _read_line();

	void _prepare_points();
	int64_t _find_point(int64_t p_id) const;
	void _read_point();

	void _add_feature(int64_t p_id, OpenStreetMapFeature::Source p_source, OpenStreetMap::FeatureType p_type, int32_t p_first_tag, int32_t p_tag_count, uint32_t p_first_ring);
	void _add_line_points(const Line &p_line, bool p_reversed, uint32_t p_skip, LocalVector<Vector2> &r_points) const;
	bool _join_rings(const LocalVector<int32_t> &p_lines, Shape &r_shape) const;
	void _add_ring(const Shape &p_shape, uint32_t p_ring);
	bool _build_relation(const Relation &p_relation);
	bool _build_next();

public:
	// Works for about this time. True as long as there is more to do.
	bool step(uint64_t p_max_usec = UINT64_MAX);
	float get_progress() const { return progress; }

	Error get_error() const { return error; }
	const String &get_error_message() const { return error_message; }
	int get_error_line() const { return error_line; }
	// The finished lists. Valid when step() is done without an error.
	OpenStreetMapData &get_data() { return data; }

	// What was left out, with its counts, or an empty text.
	String get_warning() const;
	// The most places it held at the same time, for the tests.
	uint64_t get_peak_places() const { return peak_places; }

	OSMMapBuilder(OSMSource *p_source, const Options &p_options);
};
