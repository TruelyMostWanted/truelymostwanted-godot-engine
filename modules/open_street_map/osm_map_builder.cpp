/**************************************************************************/
/*  osm_map_builder.cpp                                                   */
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

#include "osm_map_builder.h"

#include "core/os/os.h"

void OSMElement::clear(int p_kind) {
	kind = p_kind;
	id = 0;
	latitude = 0.0;
	longitude = 0.0;
	refs.clear();
	members.clear();
	tags.clear();
}

bool OSMSource::_fail(Error p_error, const String &p_message, int p_line) {
	error = p_error;
	error_message = p_message;
	error_line = p_line;
	return false;
}

bool OSMSource::read(OSMElement &r_element) {
	bool found = false;
	while (!found && read_part(r_element, found)) {
	}
	return found;
}

static double _wrap_degrees(double p_degrees) {
	return p_degrees >= -180.0 && p_degrees <= 180.0 ? p_degrees : Math::fposmod(p_degrees + 180.0, 360.0) - 180.0;
}

static double _clamp_latitude(double p_latitude) {
	return CLAMP(p_latitude, -OpenStreetMapProjection::MAX_LATITUDE, OpenStreetMapProjection::MAX_LATITUDE);
}

bool OSMMapBuilder::_fail(Error p_error, const String &p_message, int p_line) {
	error = p_error;
	error_message = p_message;
	error_line = p_line;
	return false;
}

bool OSMMapBuilder::_count_points(int64_t p_count) {
	point_count += p_count;
	return _check_points(point_count);
}

bool OSMMapBuilder::_check_points(int64_t p_count) {
	if (p_count > options.max_points) {
		return _fail(ERR_OUT_OF_MEMORY, vformat("The map has more than %d points. Set \"size\" to read a smaller part, or raise \"max_point_count\" (\"max_points\" in the Import dock).", options.max_points));
	}
	return true;
}

bool OSMMapBuilder::_check_parts(int64_t p_count) {
	if (p_count > max_parts) {
		return _fail(ERR_OUT_OF_MEMORY, vformat("The map has too many tags or parts for a \"max_point_count\" of %d. Set \"size\" to read a smaller part, or raise \"max_point_count\" (\"max_points\" in the Import dock).", options.max_points));
	}
	return true;
}

int32_t OSMMapBuilder::_add_string(const String &p_text) {
	const int32_t *place = string_places.getptr(p_text);
	if (place) {
		return *place;
	}
	const int32_t added = data.strings.size();
	string_places.insert(p_text, added);
	data.strings.push_back(p_text);
	text_size += p_text.length() + 8; // A short text needs memory too.
	return added;
}

bool OSMMapBuilder::_add_tags(int32_t &r_first_tag, int32_t &r_tag_count) {
	if (!_check_parts(int64_t(data.tags.size()) + element.tags.size())) {
		return false;
	}
	r_first_tag = data.tags.size();
	r_tag_count = element.tags.size();
	for (const Pair<String, String> &pair : element.tags) {
		OpenStreetMapTag tag;
		tag.key = _add_string(pair.first);
		tag.value = _add_string(pair.second);
		data.tags.push_back(tag);
	}
	return _check_parts(text_size / 4);
}

// A closed line is an area, unless it is a street, a wall, a rail or a river. The tag `area` decides over both.
bool OSMMapBuilder::_is_area() const {
	if (element.refs.size() < 4 || element.refs[0] != element.refs[element.refs.size() - 1]) {
		return false;
	}
	bool area = true;
	for (const Pair<String, String> &tag : element.tags) {
		if (tag.first == "area" && (tag.second == "yes" || tag.second == "no")) {
			return tag.second == "yes";
		}
		if (tag.first == "highway" || tag.first == "barrier" || tag.first == "railway" || tag.first == "waterway") {
			area = false;
		}
	}
	return area;
}

// The places of the file say which part of the world it has. The longitudes count from the first one.
void OSMMapBuilder::_read_extent() {
	if (!OpenStreetMapProjection::is_valid_place(element.latitude, element.longitude)) {
		return;
	}
	if (!extent.known) {
		extent.known = true;
		extent_base = element.longitude;
		extent.min_latitude = element.latitude;
		extent.max_latitude = element.latitude;
		return;
	}
	const double longitude = _wrap_degrees(element.longitude - extent_base);
	extent.min_latitude = MIN(extent.min_latitude, element.latitude);
	extent.max_latitude = MAX(extent.max_latitude, element.latitude);
	extent.min_longitude = MIN(extent.min_longitude, longitude);
	extent.max_longitude = MAX(extent.max_longitude, longitude);
}

void OSMMapBuilder::_finish_extent() {
	extent.min_longitude = _wrap_degrees(extent.min_longitude + extent_base);
	extent.max_longitude = _wrap_degrees(extent.max_longitude + extent_base);
}

double OSMMapBuilder::_get_extent_width() const {
	return CLAMP(extent.max_longitude - extent.min_longitude + (extent.max_longitude < extent.min_longitude ? 360.0 : 0.0), 0.0, 360.0);
}

// The chosen center becomes the position (0, 0), or the middle of the file.
void OSMMapBuilder::_set_center() {
	if (has_center) {
		data.origin_latitude = options.center_latitude;
		data.origin_longitude = options.center_longitude;
	} else {
		data.origin_latitude = (_clamp_latitude(extent.min_latitude) + _clamp_latitude(extent.max_latitude)) * 0.5;
		data.origin_longitude = _wrap_degrees(extent.min_longitude + _get_extent_width() * 0.5);
	}
	projection = OpenStreetMapProjection(data.origin_latitude, data.origin_longitude);
	if (has_square) {
		square_min_latitude = projection.get_latitude(Vector2(0, options.size.y * 0.5));
		square_max_latitude = projection.get_latitude(Vector2(0, options.size.y * -0.5));
		const double meters_per_degree = projection.get_position(data.origin_latitude, data.origin_longitude + 90.0).x / 90.0;
		square_half_width = options.size.x * 0.5 / meters_per_degree;
	}
}

void OSMMapBuilder::_set_bounds() {
	if (has_square) {
		data.bounds = Rect2(options.size * -0.5, options.size);
		return;
	}
	const double width = _get_extent_width();
	double left = _wrap_degrees(extent.min_longitude - data.origin_longitude);
	double right = left + width;
	if (right > 180.0) { // It goes around the back of the earth, so it has places at both ends.
		left = -180.0;
		right = 180.0;
	}
	const double meters_per_degree = projection.get_position(data.origin_latitude, data.origin_longitude + 90.0).x / 90.0;
	const double top = projection.get_position(_clamp_latitude(extent.max_latitude), data.origin_longitude).y;
	const double bottom = projection.get_position(_clamp_latitude(extent.min_latitude), data.origin_longitude).y;
	data.bounds = Rect2(left * meters_per_degree, top, (right - left) * meters_per_degree, bottom - top);
}

bool OSMMapBuilder::_is_inside(double p_latitude, double p_longitude) const {
	return !has_square || (p_latitude >= square_min_latitude && p_latitude <= square_max_latitude && Math::abs(_wrap_degrees(p_longitude - data.origin_longitude)) <= square_half_width);
}

static String _format_degrees(double p_degrees) {
	return String::num(p_degrees, 4).pad_decimals(4);
}

bool OSMMapBuilder::_fail_empty() {
	if (!extent.known) {
		return _fail(ERR_DOES_NOT_EXIST, "The file has no places.");
	}
	const String part = vformat("latitude %s to %s and longitude %s to %s", _format_degrees(extent.min_latitude), _format_degrees(extent.max_latitude), _format_degrees(extent.min_longitude), _format_degrees(extent.max_longitude));
	if (!has_square) {
		return _fail(ERR_DOES_NOT_EXIST, vformat("The file has no street, area or place with a tag. It covers %s.", part));
	}
	return _fail(ERR_DOES_NOT_EXIST, vformat("Nothing found around %s, %s. The file covers %s.", _format_degrees(data.origin_latitude), _format_degrees(data.origin_longitude), part));
}

// The places have to come before the lines and these before the relations, to know what lies in the square.
// A file in another order is read once for each of them.
bool OSMMapBuilder::_split_features() {
	peak_places = MAX(peak_places, uint64_t(places.size()) + places_inside.size());
	places.clear();
	lines.clear();
	refs.clear();
	relations.clear();
	parts.clear();
	places_inside.clear();
	lines_inside.clear();
	data.tags.clear();
	data.strings.clear();
	string_places.clear();
	point_count = 0;
	text_size = 0;
	too_far_points = 0;

	passes[pass].kinds = OSMElement::KIND_NODE;
	passes.insert(pass + 1, { PHASE_FEATURES, OSMElement::KIND_WAY });
	passes.insert(pass + 2, { PHASE_FEATURES, OSMElement::KIND_RELATION });
	return _start_pass();
}

bool OSMMapBuilder::_add_line(bool p_feature) {
	Line line;
	line.id = element.id;
	line.feature = p_feature;
	line.area = p_feature && _is_area();
	line.first_ref = refs.size();
	line.ref_count = element.refs.size() - (line.area ? 1 : 0); // The first point of a border is not repeated.
	if (line.ref_count < 2) {
		return true;
	}
	if (!_count_points(line.ref_count)) {
		return false;
	}
	for (uint32_t i = 0; i < line.ref_count; i++) {
		refs.push_back(element.refs[i]);
	}
	if (p_feature && !_add_tags(line.first_tag, line.tag_count)) {
		return false;
	}
	lines.push_back(line);
	return true;
}

// Only a relation that is an area, with a tag that says what it is.
bool OSMMapBuilder::_add_relation() {
	bool multipolygon = false;
	for (const Pair<String, String> &tag : element.tags) {
		multipolygon = multipolygon || (tag.first == "type" && tag.second == "multipolygon");
	}
	if (!multipolygon || element.tags.size() < 2) {
		return true;
	}

	bool inside = !has_square;
	Relation relation;
	relation.id = element.id;
	relation.first_part = parts.size();
	HashSet<int64_t> added;
	for (const OSMElement::Member &member : element.members) {
		if (member.kind != OSMElement::KIND_WAY || added.has(member.id)) {
			continue;
		}
		added.insert(member.id);
		inside = inside || lines_inside.has(member.id);
		Part part;
		part.line = member.id;
		part.hole = member.role == "inner";
		parts.push_back(part);
	}
	if (!inside) {
		parts.resize(relation.first_part);
		return true;
	}
	relation.part_count = parts.size() - relation.first_part;
	relations.push_back(relation);
	return _check_parts(parts.size()) && _add_tags(relations[relations.size() - 1].first_tag, relations[relations.size() - 1].tag_count);
}

bool OSMMapBuilder::_read_feature() {
	if (has_square) {
		if (element.kind < last_kind) {
			return _split_features();
		}
		last_kind = element.kind;
	}

	if (element.kind == OSMElement::KIND_NODE) {
		if (collect_extent) {
			_read_extent();
		}
		if (!_is_inside(element.latitude, element.longitude)) {
			return true;
		}
		const bool valid = OpenStreetMapProjection::is_valid_place(element.latitude, element.longitude);
		if (has_square && valid) {
			places_inside.insert(element.id);
			if (!_check_parts(places_inside.size())) {
				return false;
			}
		}
		// What has no tag is only a part of something else.
		if (element.tags.is_empty()) {
			return true;
		}
		if (!valid) {
			too_far_points++;
			return true;
		}
		Place place;
		place.id = element.id;
		place.position = projection.get_position(element.latitude, element.longitude);
		if (!_add_tags(place.first_tag, place.tag_count)) {
			return false;
		}
		places.push_back(place);
		return _count_points(1);
	}

	if (element.kind == OSMElement::KIND_RELATION) {
		return _add_relation();
	}

	// One point in the square is enough to keep the whole line.
	if (has_square) {
		bool inside = false;
		for (uint32_t i = 0; i < element.refs.size() && !inside; i++) {
			inside = places_inside.has(element.refs[i]);
		}
		if (!inside) {
			return true;
		}
		lines_inside.insert(element.id);
		if (!_check_parts(lines_inside.size())) {
			return false;
		}
	}
	return element.tags.is_empty() || _add_line(true);
}

bool OSMMapBuilder::_finish_features() {
	if (collect_extent) {
		_finish_extent();
	}
	_set_bounds();
	peak_places = MAX(peak_places, uint64_t(places.size()) + places_inside.size());
	places_inside.reset();
	lines_inside.reset();
	if (places.is_empty() && lines.is_empty() && relations.is_empty()) {
		return _fail_empty();
	}

	for (const Part &part : parts) {
		line_places.insert(part.line, -1);
	}
	_find_lines(0);
	return true;
}

// Notes where the lines of the areas are in the list, from `p_first` on.
void OSMMapBuilder::_find_lines(uint32_t p_first) {
	for (uint32_t i = p_first; i < lines.size() && !line_places.is_empty(); i++) {
		int32_t *place = line_places.getptr(lines[i].id);
		if (place && *place < 0) {
			*place = i;
		}
	}
}

int64_t OSMMapBuilder::_count_missing_lines() const {
	int64_t count = 0;
	for (const KeyValue<int64_t, int32_t> &pair : line_places) {
		count += pair.value < 0 ? 1 : 0;
	}
	return count;
}

// A line without a tag, or outside of the square, that an area needs.
bool OSMMapBuilder::_read_line() {
	const int32_t *place = line_places.getptr(element.id);
	if (!place || *place >= 0) {
		return true;
	}
	const uint32_t first = lines.size();
	if (!_add_line(false)) {
		return false;
	}
	_find_lines(first);
	return true;
}

void OSMMapBuilder::_prepare_points() {
	missing_parts = _count_missing_lines();
	point_ids = refs;
	point_ids.sort();
	uint32_t count = 0;
	for (uint32_t i = 0; i < point_ids.size(); i++) {
		if (i == 0 || point_ids[i] != point_ids[count - 1]) {
			point_ids[count++] = point_ids[i];
		}
	}
	point_ids.resize(count);
	point_positions.resize(count);
	point_states.resize(count);
	for (uint8_t &state : point_states) {
		state = POINT_MISSING;
	}
	peak_places = MAX(peak_places, uint64_t(places.size()) + point_ids.size());
}

int64_t OSMMapBuilder::_find_point(int64_t p_id) const {
	const uint64_t place = point_ids.span().bisect(p_id, true);
	return place < point_ids.size() && point_ids[place] == p_id ? int64_t(place) : -1;
}

void OSMMapBuilder::_read_point() {
	const int64_t place = _find_point(element.id);
	if (place < 0 || point_states[place] != POINT_MISSING) {
		return;
	}
	if (!OpenStreetMapProjection::is_valid_place(element.latitude, element.longitude)) {
		point_states[place] = POINT_TOO_FAR;
		// One with a tag was counted as a place already.
		if (element.tags.is_empty() || !_is_inside(element.latitude, element.longitude)) {
			too_far_points++;
		}
		return;
	}
	point_positions[place] = projection.get_position(element.latitude, element.longitude);
	point_states[place] = POINT_FOUND;
}

// The rings from `p_first_ring` to the end of the list belong to the feature.
void OSMMapBuilder::_add_feature(int64_t p_id, OpenStreetMapFeature::Source p_source, OpenStreetMap::FeatureType p_type, int32_t p_first_tag, int32_t p_tag_count, uint32_t p_first_ring) {
	OpenStreetMapFeature feature;
	feature.id = p_id;
	feature.source = p_source;
	feature.type = p_type;
	feature.first_ring = p_first_ring;
	feature.ring_count = data.rings.size() - p_first_ring;
	feature.first_tag = p_first_tag;
	feature.tag_count = p_tag_count;
	feature_tag_count += p_tag_count;
	data.features.push_back(feature);
}

// Adds the points of a line that the file has, in this or the other direction, without the last `p_skip` ones.
void OSMMapBuilder::_add_line_points(const Line &p_line, bool p_reversed, uint32_t p_skip, LocalVector<Vector2> &r_points) const {
	for (uint32_t i = 0; i + p_skip < p_line.ref_count; i++) {
		const int64_t place = _find_point(refs[p_line.first_ref + (p_reversed ? p_line.ref_count - 1 - i : i)]);
		if (point_states[place] == POINT_FOUND) {
			r_points.push_back(point_positions[place]);
		}
	}
}

static void _close_ring(uint32_t p_first_point, OSMMapBuilder::Shape &r_shape) {
	OpenStreetMapRing ring;
	ring.first_point = p_first_point;
	ring.point_count = r_shape.points.size() - p_first_point;
	if (ring.point_count < 3) {
		r_shape.points.resize(p_first_point);
		return;
	}
	r_shape.rings.push_back(ring);
}

// Joins lines at their ends to rings, in any order and direction. False if some of them do not close, the others are there.
bool OSMMapBuilder::_join_rings(const LocalVector<int32_t> &p_lines, Shape &r_shape) const {
	struct End {
		int64_t point = 0;
		uint32_t line = 0; // Place in `p_lines`.
		uint32_t used = 0; // Only in the first end at a point: how many ends there are done.

		bool operator<(const End &p_other) const { return point < p_other.point; }
	};
	LocalVector<End> ends;
	LocalVector<bool> done;
	for (uint32_t i = 0; i < p_lines.size(); i++) {
		const Line &line = lines[p_lines[i]];
		const int64_t first = refs[line.first_ref];
		const int64_t last = refs[line.first_ref + line.ref_count - 1];
		const bool closed = line.area || first == last;
		done.push_back(closed);
		if (closed) {
			const uint32_t first_point = r_shape.points.size();
			_add_line_points(line, false, line.area ? 0 : 1, r_shape.points);
			_close_ring(first_point, r_shape);
			continue;
		}
		End end;
		end.line = i;
		end.point = first;
		ends.push_back(end);
		end.point = last;
		ends.push_back(end);
	}
	ends.sort();

	bool all_closed = true;
	for (uint32_t i = 0; i < p_lines.size(); i++) {
		if (done[i]) {
			continue;
		}
		const uint32_t first_point = r_shape.points.size();
		const int64_t start = refs[lines[p_lines[i]].first_ref];
		int64_t current = start;
		uint32_t next = i;
		while (true) {
			done[next] = true;
			const Line &line = lines[p_lines[next]];
			const bool reversed = refs[line.first_ref] != current;
			_add_line_points(line, reversed, 1, r_shape.points);
			current = refs[line.first_ref + (reversed ? 0 : line.ref_count - 1)];
			if (current == start) {
				_close_ring(first_point, r_shape);
				break;
			}

			End wanted;
			wanted.point = current;
			const uint32_t group = ends.span().bisect(wanted, true);
			uint32_t &used = ends[group].used;
			while (group + used < ends.size() && ends[group + used].point == current && done[ends[group + used].line]) {
				used++;
			}
			if (group + used >= ends.size() || ends[group + used].point != current) {
				all_closed = false;
				r_shape.points.resize(first_point);
				break;
			}
			next = ends[group + used].line;
		}
	}
	return all_closed;
}

// Where a ring crosses the horizontal line at `p_y`.
static void _add_ring_crossings(const OSMMapBuilder::Shape &p_shape, uint32_t p_ring, double p_y, LocalVector<double> &r_crossings) {
	const OpenStreetMapRing &ring = p_shape.rings[p_ring];
	for (int i = 0; i < ring.point_count; i++) {
		const Vector2 &a = p_shape.points[ring.first_point + i];
		const Vector2 &b = p_shape.points[ring.first_point + (i + 1) % ring.point_count];
		if ((a.y > p_y) != (b.y > p_y)) {
			r_crossings.push_back(a.x + (p_y - a.y) / (double(b.y) - a.y) * (double(b.x) - a.x));
		}
	}
}

// A point well inside of a ring. Its corners are no good, they may touch the border around it.
static void _get_ring_inside(const OSMMapBuilder::Shape &p_shape, uint32_t p_ring, double &r_x, double &r_y) {
	const OpenStreetMapRing &ring = p_shape.rings[p_ring];
	LocalVector<double> values;
	for (int i = 0; i < ring.point_count; i++) {
		values.push_back(p_shape.points[ring.first_point + i].y);
	}
	r_x = p_shape.points[ring.first_point].x;
	r_y = values[0];

	const auto find_widest = [&values](uint32_t p_step, double &r_middle) {
		values.sort();
		double widest = 0.0;
		for (uint32_t i = 1; i < values.size(); i += p_step) {
			if (values[i] - values[i - 1] > widest) {
				widest = values[i] - values[i - 1];
				r_middle = (values[i] + values[i - 1]) * 0.5;
			}
		}
	};
	find_widest(1, r_y);
	values.clear();
	_add_ring_crossings(p_shape, p_ring, r_y, values);
	find_widest(2, r_x);
}

static double _get_ring_size(const OSMMapBuilder::Shape &p_shape, uint32_t p_ring) {
	const OpenStreetMapRing &ring = p_shape.rings[p_ring];
	const Vector2 &base = p_shape.points[ring.first_point];
	double size = 0.0;
	for (int i = 1; i + 1 < ring.point_count; i++) {
		const Vector2 a = p_shape.points[ring.first_point + i] - base;
		const Vector2 b = p_shape.points[ring.first_point + i + 1] - base;
		size += double(a.x) * b.y - double(b.x) * a.y;
	}
	return Math::abs(size) * 0.5;
}

// Each hole belongs to the smallest border around it. An island in the hole is smaller than the hole. -1: there is none.
// From top to bottom, so a hole is only compared with the borders at its height. False if there are far too many of them.
static bool _find_borders(const OSMMapBuilder::Shape &p_borders, const OSMMapBuilder::Shape &p_holes, LocalVector<int32_t> &r_borders) {
	r_borders.resize(p_holes.rings.size());
	if (p_borders.rings.size() == 1) {
		for (int32_t &border : r_borders) {
			border = 0;
		}
		return true;
	}

	LocalVector<Rect2> boxes;
	LocalVector<double> sizes;
	for (uint32_t i = 0; i < p_borders.rings.size(); i++) {
		const OpenStreetMapRing &ring = p_borders.rings[i];
		Rect2 box(p_borders.points[ring.first_point], Vector2());
		for (int j = 1; j < ring.point_count; j++) {
			box.expand_to(p_borders.points[ring.first_point + j]);
		}
		boxes.push_back(box.grow(1.0));
		sizes.push_back(_get_ring_size(p_borders, i));
	}

	struct Entry {
		double y = 0.0;
		uint32_t ring = 0;
		double x = 0.0;

		bool operator<(const Entry &p_other) const { return y == p_other.y ? ring < p_other.ring : y < p_other.y; }
	};
	LocalVector<Entry> tops;
	for (uint32_t i = 0; i < boxes.size(); i++) {
		tops.push_back({ boxes[i].position.y, i });
	}
	tops.sort();
	LocalVector<Entry> insides;
	for (uint32_t i = 0; i < r_borders.size(); i++) {
		Entry inside;
		inside.ring = i;
		_get_ring_inside(p_holes, i, inside.x, inside.y);
		insides.push_back(inside);
	}
	insides.sort();

	constexpr int64_t MAX_COMPARISONS = 100000000; // Well below a second. The largest areas of the world need far less.
	int64_t comparisons = 0;
	uint32_t next_top = 0;
	LocalVector<uint32_t> near_borders;
	LocalVector<double> crossings;
	for (const Entry &inside : insides) {
		const uint32_t i = inside.ring;
		const double x = inside.x;
		const double y = inside.y;
		r_borders[i] = -1;
		const double hole_size = _get_ring_size(p_holes, i);
		while (next_top < tops.size() && tops[next_top].y <= y) {
			near_borders.push_back(tops[next_top++].ring);
		}
		for (uint32_t k = 0; k < near_borders.size();) {
			const uint32_t j = near_borders[k];
			comparisons++;
			if (boxes[j].get_end().y < y) {
				near_borders.remove_at_unordered(k);
				continue;
			}
			k++;
			if (sizes[j] < hole_size || !boxes[j].has_point(Vector2(x, y))) {
				continue;
			}
			// Of two borders with the same size, the first one counts.
			const int32_t best = r_borders[i];
			if (best >= 0 && (sizes[j] > sizes[best] || (sizes[j] == sizes[best] && j > uint32_t(best)))) {
				continue;
			}
			comparisons += p_borders.rings[j].point_count;
			crossings.clear();
			_add_ring_crossings(p_borders, j, y, crossings);
			int left = 0;
			for (const double crossing : crossings) {
				left += crossing < x ? 1 : 0;
			}
			if (left % 2 == 1) {
				r_borders[i] = j;
			}
		}
		if (comparisons > MAX_COMPARISONS) {
			return false;
		}
	}
	return true;
}

void OSMMapBuilder::_add_ring(const Shape &p_shape, uint32_t p_ring) {
	OpenStreetMapRing ring = p_shape.rings[p_ring];
	const uint32_t first = ring.first_point;
	ring.first_point = data.points.size();
	for (int i = 0; i < ring.point_count; i++) {
		data.points.push_back(p_shape.points[first + i]);
	}
	data.rings.push_back(ring);
}

// Several borders give several features with the same id. False at an error.
bool OSMMapBuilder::_build_relation(const Relation &p_relation) {
	LocalVector<int32_t> border_lines;
	LocalVector<int32_t> hole_lines;
	bool hole_missing = false;
	for (uint32_t i = 0; i < p_relation.part_count; i++) {
		const Part &part = parts[p_relation.first_part + i];
		const int32_t line = line_places[part.line];
		if (line >= 0) {
			(part.hole ? hole_lines : border_lines).push_back(line);
		} else if (part.hole) {
			hole_missing = true;
		} else {
			open_areas++;
			return true;
		}
	}

	Shape borders;
	if (!_join_rings(border_lines, borders) || borders.rings.is_empty()) {
		open_areas++;
		return true;
	}
	Shape holes;
	if (!_join_rings(hole_lines, holes) && !hole_missing) {
		missing_parts++; // The file does not even name the part that would close it.
	}

	LocalVector<int32_t> hole_borders;
	if (!_find_borders(borders, holes, hole_borders)) {
		return _fail(ERR_FILE_CORRUPT, vformat("The area %d has too many borders and holes.", p_relation.id));
	}
	LocalVector<Pair<int32_t, uint32_t>> order; // Border and hole, so the holes of a border follow each other.
	for (uint32_t i = 0; i < hole_borders.size(); i++) {
		if (hole_borders[i] >= 0) {
			order.push_back(Pair<int32_t, uint32_t>(hole_borders[i], i));
		}
	}
	order.sort_custom<PairSort<int32_t, uint32_t>>();
	uint32_t next = 0;
	for (uint32_t i = 0; i < borders.rings.size(); i++) {
		const uint32_t first_ring = data.rings.size();
		_add_ring(borders, i);
		while (next < order.size() && order[next].first == int32_t(i)) {
			_add_ring(holes, order[next++].second);
		}
		_add_feature(p_relation.id, OpenStreetMapFeature::SOURCE_RELATION, OpenStreetMap::FEATURE_TYPE_AREA, p_relation.first_tag, p_relation.tag_count, first_ring);
	}
	// Several areas can use the same line, so there may be more points than were read.
	return _check_points(data.points.size()) && _check_parts(feature_tag_count);
}

// Adds one feature: first the places, then the lines, then the areas of relations. False when all are done.
bool OSMMapBuilder::_build_next() {
	uint32_t index = build_index++;
	const uint32_t first_ring = data.rings.size();
	OpenStreetMapRing ring;
	ring.first_point = data.points.size();
	if (index < places.size()) {
		const Place &place = places[index];
		data.points.push_back(place.position);
		ring.point_count = 1;
		data.rings.push_back(ring);
		_add_feature(place.id, OpenStreetMapFeature::SOURCE_NODE, OpenStreetMap::FEATURE_TYPE_POINT, place.first_tag, place.tag_count, first_ring);
		return true;
	}

	index -= places.size();
	if (index < lines.size()) {
		const Line &line = lines[index];
		if (!line.feature) {
			return true;
		}
		_add_line_points(line, false, 0, data.points);
		ring.point_count = data.points.size() - ring.first_point;
		if (ring.point_count < (line.area ? 3 : 2)) {
			data.points.resize(ring.first_point);
			return true;
		}
		data.rings.push_back(ring);
		_add_feature(line.id, OpenStreetMapFeature::SOURCE_WAY, line.area ? OpenStreetMap::FEATURE_TYPE_AREA : OpenStreetMap::FEATURE_TYPE_LINE, line.first_tag, line.tag_count, first_ring);
		return true;
	}

	index -= lines.size();
	if (index < relations.size()) {
		return _build_relation(relations[index]);
	}
	return false;
}

// The features follow each other in all lists. Some were left out, and the areas of one relation share their tags.
static void _pack_tags(OpenStreetMapData &r_data) {
	LocalVector<OpenStreetMapTag> tags;
	for (OpenStreetMapFeature &feature : r_data.features) {
		const int32_t first_tag = tags.size();
		for (int32_t i = 0; i < feature.tag_count; i++) {
			tags.push_back(r_data.tags[feature.first_tag + i]);
		}
		feature.first_tag = first_tag;
	}
	SWAP(r_data.tags, tags);
}

bool OSMMapBuilder::_start_pass() {
	last_kind = 0;
	if (passes[pass].phase == PHASE_LINES && _count_missing_lines() == 0) {
		pass++;
	}
	if (passes[pass].phase == PHASE_POINTS) {
		_prepare_points();
	}
	const int kinds = passes[pass].kinds;
	return kinds == 0 || source->restart(kinds) || _fail(source->get_error(), source->get_error_message(), source->get_error_line());
}

bool OSMMapBuilder::_end_pass() {
	if (source->get_error() == ERR_OUT_OF_MEMORY) {
		return _check_parts(INT64_MAX); // One element alone has too many.
	}
	if (source->get_error() != OK) {
		return _fail(source->get_error(), source->get_error_message(), source->get_error_line());
	}
	switch (passes[pass].phase) {
		case PHASE_EXTENT:
			_finish_extent();
			_set_center();
			break;
		case PHASE_FEATURES:
			if (passes[pass + 1].phase != PHASE_FEATURES && !_finish_features()) {
				return false;
			}
			break;
		case PHASE_POINTS:
			for (const uint8_t state : point_states) {
				missing_parts += state == POINT_MISSING ? 1 : 0;
			}
			break;
		case PHASE_BUILD:
			if (data.features.is_empty()) {
				return _fail_empty();
			}
			_pack_tags(data);
			break;
		default:
			break;
	}
	pass++;
	return _start_pass();
}

bool OSMMapBuilder::step(uint64_t p_max_usec) {
	constexpr uint64_t WORK_PER_LOOK = 256; // The clock itself takes time.
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	uint64_t work = 0;
	while (error == OK && passes[pass].phase != PHASE_DONE) {
		const Phase phase = passes[pass].phase;
		bool more = false;
		bool found = true;
		if (phase == PHASE_BUILD) {
			const uint32_t before = data.points.size();
			const bool is_relation = build_index >= places.size() + lines.size();
			more = _build_next();
			work += is_relation ? WORK_PER_LOOK : 1 + data.points.size() - before;
		} else {
			more = source->read_part(element, found);
			work += found ? 1 + element.get_part_count() : WORK_PER_LOOK;
		}
		if (error != OK) {
			return false;
		}
		if (!more) {
			if (!_end_pass()) {
				return false;
			}
			work += WORK_PER_LOOK;
		} else if (!found) {
			// Nothing of interest in this part of the file.
		} else if (phase == PHASE_EXTENT) {
			_read_extent();
		} else if (phase == PHASE_POINTS) {
			_read_point();
		} else if ((phase == PHASE_FEATURES && !_read_feature()) || (phase == PHASE_LINES && !_read_line())) {
			return false;
		}
		if (work >= WORK_PER_LOOK) {
			work = 0;
			if (OS::get_singleton()->get_ticks_usec() - start >= p_max_usec) {
				break;
			}
		}
	}

	const uint32_t reading = passes.size() - 2; // Without the last two, which do not read the file.
	const uint64_t length = source->get_length();
	const double part = pass < reading && length > 0 ? double(source->get_position()) / length : 0.0;
	progress = MAX(progress, float(MIN((pass + part) / reading, 1.0))); // More passes than expected do not turn it back.
	return error == OK && passes[pass].phase != PHASE_DONE;
}

String OSMMapBuilder::get_warning() const {
	PackedStringArray texts;
	if (missing_parts > 0) {
		texts.push_back(missing_parts == 1 ? String("1 part is not in the file and was left out.") : vformat("%d parts are not in the file and were left out.", missing_parts));
	}
	if (open_areas > 0) {
		texts.push_back(open_areas == 1 ? String("1 area has no closed border and was left out.") : vformat("%d areas have no closed border and were left out.", open_areas));
	}
	if (too_far_points > 0) {
		texts.push_back(too_far_points == 1 ? String("1 point beyond 85 degrees north or south was left out.") : vformat("%d points beyond 85 degrees north or south were left out.", too_far_points));
	}
	return String(" ").join(texts);
}

OSMMapBuilder::OSMMapBuilder(OSMSource *p_source, const Options &p_options) :
		source(p_source), options(p_options), extent(p_source->bounds) {
	// Real maps have fewer tags than points. Small ones, and small limits, keep some room: one relation may have 32,000 members.
	max_parts = MIN(MIN(options.max_points, int64_t(INT32_MAX)) * 2 + 40000, int64_t(INT32_MAX));
	source->max_parts = max_parts;
	has_center = options.center_latitude != 0.0 || options.center_longitude != 0.0;
	has_square = options.size.x > 0 && options.size.y > 0;
	if (extent.known && _get_extent_width() >= 360.0) {
		extent = OSMSource::Bounds(); // Around the whole earth: this is how some files on the date line say it.
	}
	collect_extent = !extent.known && has_center;
	if (extent.known || has_center) {
		_set_center();
	} else {
		passes.push_back({ PHASE_EXTENT, OSMElement::KIND_NODE });
	}
	passes.push_back({ PHASE_FEATURES, OSMElement::KIND_ALL });
	passes.push_back({ PHASE_LINES, OSMElement::KIND_WAY });
	passes.push_back({ PHASE_POINTS, OSMElement::KIND_NODE });
	passes.push_back({ PHASE_BUILD, 0 });
	passes.push_back({ PHASE_DONE, 0 });
	_start_pass();
}
