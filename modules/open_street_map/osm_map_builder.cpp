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
	tags.clear();
}

bool OSMSource::_fail(Error p_error, const String &p_message, int p_line) {
	error = p_error;
	error_message = p_message;
	error_line = p_line;
	return false;
}

static double _wrap_degrees(double p_degrees) {
	return p_degrees >= -180.0 && p_degrees <= 180.0 ? p_degrees : Math::fposmod(p_degrees + 180.0, 360.0) - 180.0;
}

bool OSMMapBuilder::_fail(Error p_error, const String &p_message, int p_line) {
	error = p_error;
	error_message = p_message;
	error_line = p_line;
	return false;
}

bool OSMMapBuilder::_count_points(int64_t p_count) {
	point_count += p_count;
	if (point_count > options.max_points) {
		return _fail(ERR_OUT_OF_MEMORY, vformat("The map has more than %d points. Set \"size\" to read a smaller part, or raise \"max_points\".", options.max_points));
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
	return added;
}

void OSMMapBuilder::_add_tags(int32_t &r_first_tag, int32_t &r_tag_count) {
	r_first_tag = data.tags.size();
	r_tag_count = element.tags.size();
	for (const Pair<String, String> &pair : element.tags) {
		OpenStreetMapTag tag;
		tag.key = _add_string(pair.first);
		tag.value = _add_string(pair.second);
		data.tags.push_back(tag);
	}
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

// The middle of the file becomes the position (0, 0).
void OSMMapBuilder::_set_center() {
	const double min_latitude = CLAMP(extent.min_latitude, -OpenStreetMapProjection::MAX_LATITUDE, OpenStreetMapProjection::MAX_LATITUDE);
	const double max_latitude = CLAMP(extent.max_latitude, -OpenStreetMapProjection::MAX_LATITUDE, OpenStreetMapProjection::MAX_LATITUDE);
	const double width = extent.max_longitude - extent.min_longitude + (extent.max_longitude < extent.min_longitude ? 360.0 : 0.0);
	data.origin_latitude = (min_latitude + max_latitude) * 0.5;
	data.origin_longitude = _wrap_degrees(extent.min_longitude + width * 0.5);
	projection = OpenStreetMapProjection(data.origin_latitude, data.origin_longitude);

	const double half_width = projection.get_position(data.origin_latitude, data.origin_longitude + MIN(width * 0.5, 180.0)).x;
	const double top = projection.get_position(max_latitude, data.origin_longitude).y;
	const double bottom = projection.get_position(min_latitude, data.origin_longitude).y;
	data.bounds = Rect2(-half_width, top, half_width * 2.0, bottom - top);
}

bool OSMMapBuilder::_read_feature() {
	// What has no tag is only a part of something else.
	if (element.tags.is_empty()) {
		return true;
	}
	if (element.kind == OSMElement::KIND_NODE) {
		if (!OpenStreetMapProjection::is_valid_place(element.latitude, element.longitude)) {
			return true;
		}
		Place place;
		place.id = element.id;
		place.position = projection.get_position(element.latitude, element.longitude);
		_add_tags(place.first_tag, place.tag_count);
		places.push_back(place);
		return _count_points(1);
	}

	Line line;
	line.id = element.id;
	line.area = _is_area();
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
	_add_tags(line.first_tag, line.tag_count);
	lines.push_back(line);
	return true;
}

void OSMMapBuilder::_prepare_points() {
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
	point_found.resize(count);
	for (bool &found : point_found) {
		found = false;
	}
}

int64_t OSMMapBuilder::_find_point(int64_t p_id) const {
	uint32_t low = 0;
	uint32_t high = point_ids.size();
	while (low < high) {
		const uint32_t middle = low + (high - low) / 2;
		if (point_ids[middle] < p_id) {
			low = middle + 1;
		} else {
			high = middle;
		}
	}
	return low < point_ids.size() && point_ids[low] == p_id ? int64_t(low) : -1;
}

void OSMMapBuilder::_read_point() {
	const int64_t place = _find_point(element.id);
	if (place < 0 || !OpenStreetMapProjection::is_valid_place(element.latitude, element.longitude)) {
		return;
	}
	point_positions[place] = projection.get_position(element.latitude, element.longitude);
	point_found[place] = true;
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
	data.features.push_back(feature);
}

// Adds one feature: first the places, then the lines. False when all are done.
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
		for (uint32_t i = 0; i < line.ref_count; i++) {
			const int64_t place = _find_point(refs[line.first_ref + i]);
			if (point_found[place]) {
				data.points.push_back(point_positions[place]);
			}
		}
		ring.point_count = data.points.size() - ring.first_point;
		if (ring.point_count < (line.area ? 3 : 2)) {
			data.points.resize(ring.first_point);
			return true;
		}
		data.rings.push_back(ring);
		_add_feature(line.id, OpenStreetMapFeature::SOURCE_WAY, line.area ? OpenStreetMap::FEATURE_TYPE_AREA : OpenStreetMap::FEATURE_TYPE_LINE, line.first_tag, line.tag_count, first_ring);
		return true;
	}
	return false;
}

bool OSMMapBuilder::_start_phase() {
	int kinds = 0;
	switch (phases[phase]) {
		case PHASE_FEATURES:
			_set_center();
			kinds = OSMElement::KIND_NODE | OSMElement::KIND_WAY;
			break;
		case PHASE_POINTS:
			_prepare_points();
			kinds = OSMElement::KIND_NODE;
			break;
		default:
			return true;
	}
	return source->restart(kinds) || _fail(source->get_error(), source->get_error_message(), source->get_error_line());
}

bool OSMMapBuilder::_end_phase() {
	if (source->get_error() != OK) {
		return _fail(source->get_error(), source->get_error_message(), source->get_error_line());
	}
	phase++;
	return _start_phase();
}

bool OSMMapBuilder::step(uint64_t p_max_usec) {
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	uint32_t count = 0;
	while (error == OK && phases[phase] != PHASE_DONE) {
		bool more = true;
		switch (phases[phase]) {
			case PHASE_FEATURES:
				more = source->read(element);
				if (more && !_read_feature()) {
					return false;
				}
				break;
			case PHASE_POINTS:
				more = source->read(element);
				if (more) {
					_read_point();
				}
				break;
			default:
				more = _build_next();
				break;
		}
		if (!more && !_end_phase()) {
			return false;
		}
		if ((++count & 255) == 0 && OS::get_singleton()->get_ticks_usec() - start >= p_max_usec) {
			break;
		}
	}
	return error == OK && phases[phase] != PHASE_DONE;
}

OSMMapBuilder::OSMMapBuilder(OSMSource *p_source, const Options &p_options) :
		source(p_source), options(p_options), extent(p_source->bounds) {
	phases.push_back(PHASE_FEATURES);
	phases.push_back(PHASE_POINTS);
	phases.push_back(PHASE_BUILD);
	phases.push_back(PHASE_DONE);
	_start_phase();
}
