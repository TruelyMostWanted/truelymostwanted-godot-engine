/**************************************************************************/
/*  open_street_map.cpp                                                   */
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

#include "open_street_map.h"

#include "core/object/class_db.h"

static Vector2 _get_line_center(const Vector2 *p_points, int p_count) {
	double length = 0.0;
	for (int i = 1; i < p_count; i++) {
		length += p_points[i - 1].distance_to(p_points[i]);
	}
	double left = length * 0.5;
	for (int i = 1; i < p_count; i++) {
		const double part = p_points[i - 1].distance_to(p_points[i]);
		if (part > 0.0 && left <= part) {
			return p_points[i - 1].lerp(p_points[i], left / part);
		}
		left -= part;
	}
	return p_points[p_count - 1];
}

// The centroid of the border. If it is outside or in a hole: the middle of the longest inside part of the horizontal line through it.
static Vector2 _get_area_center(const Vector2 *p_points, const OpenStreetMapRing *p_rings, int p_ring_count) {
	const Vector2 *border = p_points + p_rings[0].first_point;
	const int border_count = p_rings[0].point_count;
	// Relative to the first point, so a small house far from the center stays exact.
	const double base_x = border[0].x;
	const double base_y = border[0].y;
	double area = 0.0;
	double x = 0.0;
	double y = 0.0;
	for (int i = 0; i < border_count; i++) {
		const Vector2 &a = border[i];
		const Vector2 &b = border[(i + 1) % border_count];
		const double ax = a.x - base_x;
		const double ay = a.y - base_y;
		const double bx = b.x - base_x;
		const double by = b.y - base_y;
		const double cross = ax * by - bx * ay;
		area += cross;
		x += (ax + bx) * cross;
		y += (ay + by) * cross;
	}
	if (Math::is_zero_approx(area)) {
		return border[0];
	}
	x = base_x + x / (3.0 * area);
	y = base_y + y / (3.0 * area);

	LocalVector<double> crossings;
	for (int i = 0; i < p_ring_count; i++) {
		const Vector2 *ring = p_points + p_rings[i].first_point;
		const int count = p_rings[i].point_count;
		for (int j = 0; j < count; j++) {
			const Vector2 &a = ring[j];
			const Vector2 &b = ring[(j + 1) % count];
			if ((a.y > y) != (b.y > y)) {
				crossings.push_back(a.x + (y - a.y) / (double(b.y) - a.y) * (double(b.x) - a.x));
			}
		}
	}
	crossings.sort();

	double longest = 0.0;
	double middle = border[0].x;
	for (uint32_t i = 1; i < crossings.size(); i += 2) {
		if (x > crossings[i - 1] && x < crossings[i]) {
			return Vector2(x, y);
		}
		if (crossings[i] - crossings[i - 1] > longest) {
			longest = crossings[i] - crossings[i - 1];
			middle = (crossings[i] + crossings[i - 1]) * 0.5;
		}
	}
	return longest > 0.0 ? Vector2(middle, y) : border[0];
}

PackedVector2Array OpenStreetMap::_get_ring(int p_ring) const {
	const OpenStreetMapRing &ring = data.rings[p_ring];
	PackedVector2Array points;
	points.resize(ring.point_count);
	Vector2 *write = points.ptrw();
	for (int i = 0; i < ring.point_count; i++) {
		write[i] = data.points[ring.first_point + i];
	}
	return points;
}

void OpenStreetMap::_swap_data(OpenStreetMapData &p_data) {
	SWAP(data.origin_latitude, p_data.origin_latitude);
	SWAP(data.origin_longitude, p_data.origin_longitude);
	SWAP(data.bounds, p_data.bounds);
	SWAP(data.features, p_data.features);
	SWAP(data.rings, p_data.rings);
	SWAP(data.points, p_data.points);
	SWAP(data.tags, p_data.tags);
	SWAP(data.strings, p_data.strings);
	projection = OpenStreetMapProjection(data.origin_latitude, data.origin_longitude);
}

void OpenStreetMap::fill(OpenStreetMapData &p_data, const String &p_attribution) {
	_swap_data(p_data);
	attribution = p_attribution;
	emit_changed();
}

Dictionary OpenStreetMap::_get_data() const {
	Dictionary result;
	if (data.features.is_empty()) {
		return result;
	}

	PackedInt64Array ids;
	PackedByteArray sources;
	PackedByteArray types;
	PackedInt32Array ring_counts;
	PackedInt32Array tag_counts;
	ids.resize(data.features.size());
	sources.resize(data.features.size());
	types.resize(data.features.size());
	ring_counts.resize(data.features.size());
	tag_counts.resize(data.features.size());
	for (uint32_t i = 0; i < data.features.size(); i++) {
		const OpenStreetMapFeature &feature = data.features[i];
		ids.write[i] = feature.id;
		sources.write[i] = feature.source;
		types.write[i] = feature.type;
		ring_counts.write[i] = feature.ring_count;
		tag_counts.write[i] = feature.tag_count;
	}

	PackedInt32Array ring_sizes;
	ring_sizes.resize(data.rings.size());
	for (uint32_t i = 0; i < data.rings.size(); i++) {
		ring_sizes.write[i] = data.rings[i].point_count;
	}

	PackedVector2Array points;
	points.resize(data.points.size());
	for (uint32_t i = 0; i < data.points.size(); i++) {
		points.write[i] = data.points[i];
	}

	PackedInt32Array tags;
	tags.resize(data.tags.size() * 2);
	for (uint32_t i = 0; i < data.tags.size(); i++) {
		tags.write[i * 2] = data.tags[i].key;
		tags.write[i * 2 + 1] = data.tags[i].value;
	}

	PackedStringArray strings;
	strings.resize(data.strings.size());
	for (uint32_t i = 0; i < data.strings.size(); i++) {
		strings.write[i] = data.strings[i];
	}

	result["bounds"] = data.bounds;
	result["feature_ids"] = ids;
	result["feature_sources"] = sources;
	result["feature_types"] = types;
	result["origin"] = PackedFloat64Array({ data.origin_latitude, data.origin_longitude });
	result["points"] = points;
	result["ring_counts"] = ring_counts;
	result["ring_sizes"] = ring_sizes;
	result["strings"] = strings;
	result["tag_counts"] = tag_counts;
	result["tags"] = tags;
	result["version"] = DATA_VERSION;
	return result;
}

// Returns what is wrong, or an empty text. The features follow each other in all lists, so only their counts are saved.
String OpenStreetMap::_read_data(const Dictionary &p_data, OpenStreetMapData &r_data) {
	const Variant version = p_data.get("version", Variant());
	if (version.get_type() != Variant::INT || int64_t(version) < 1) {
		return "The version is missing.";
	}
	if (int64_t(version) > DATA_VERSION) {
		return vformat("It was saved by a newer engine (version %d, this engine knows %d).", version, DATA_VERSION);
	}

	static const struct {
		const char *name;
		Variant::Type type;
	} fields[] = {
		{ "bounds", Variant::RECT2 },
		{ "feature_ids", Variant::PACKED_INT64_ARRAY },
		{ "feature_sources", Variant::PACKED_BYTE_ARRAY },
		{ "feature_types", Variant::PACKED_BYTE_ARRAY },
		{ "origin", Variant::PACKED_FLOAT64_ARRAY },
		{ "points", Variant::PACKED_VECTOR2_ARRAY },
		{ "ring_counts", Variant::PACKED_INT32_ARRAY },
		{ "ring_sizes", Variant::PACKED_INT32_ARRAY },
		{ "strings", Variant::PACKED_STRING_ARRAY },
		{ "tag_counts", Variant::PACKED_INT32_ARRAY },
		{ "tags", Variant::PACKED_INT32_ARRAY },
	};
	for (const auto &field : fields) {
		if (p_data.get(field.name, Variant()).get_type() != field.type) {
			return vformat("\"%s\" is missing or has a wrong type.", field.name);
		}
	}

	const PackedFloat64Array origin = p_data["origin"];
	if (origin.size() != 2 || !OpenStreetMapProjection::is_valid_place(origin[0], origin[1])) {
		return "\"origin\" is no place on earth.";
	}
	r_data.origin_latitude = origin[0];
	r_data.origin_longitude = origin[1];
	r_data.bounds = p_data["bounds"];
	if (!r_data.bounds.is_finite()) {
		return "\"bounds\" is not finite.";
	}

	const PackedVector2Array points = p_data["points"];
	r_data.points.resize(points.size());
	for (int64_t i = 0; i < points.size(); i++) {
		if (!points[i].is_finite()) {
			return "\"points\" has a position that is not finite.";
		}
		if (MAX(Math::abs(points[i].x), Math::abs(points[i].y)) >= OpenStreetMapData::MAX_DISTANCE) {
			return "\"points\" has a position that is farther away than the earth is large.";
		}
		r_data.points[i] = points[i];
	}

	const PackedInt32Array ring_sizes = p_data["ring_sizes"];
	r_data.rings.resize(ring_sizes.size());
	int64_t next_point = 0;
	for (int64_t i = 0; i < ring_sizes.size(); i++) {
		if (ring_sizes[i] < 1 || next_point + ring_sizes[i] > points.size()) {
			return "\"ring_sizes\" does not fit \"points\".";
		}
		r_data.rings[i].first_point = next_point;
		r_data.rings[i].point_count = ring_sizes[i];
		next_point += ring_sizes[i];
	}
	if (next_point != points.size()) {
		return "\"ring_sizes\" does not fit \"points\".";
	}

	const PackedStringArray strings = p_data["strings"];
	r_data.strings.resize(strings.size());
	for (int64_t i = 0; i < strings.size(); i++) {
		r_data.strings[i] = strings[i];
	}

	const PackedInt32Array tags = p_data["tags"];
	if (tags.size() % 2 != 0) {
		return "\"tags\" has a key without a value.";
	}
	r_data.tags.resize(tags.size() / 2);
	for (uint32_t i = 0; i < r_data.tags.size(); i++) {
		const int32_t key = tags[i * 2];
		const int32_t value = tags[i * 2 + 1];
		if (key < 0 || key >= strings.size() || value < 0 || value >= strings.size()) {
			return "\"tags\" does not fit \"strings\".";
		}
		r_data.tags[i].key = key;
		r_data.tags[i].value = value;
	}

	const PackedInt64Array ids = p_data["feature_ids"];
	const PackedByteArray sources = p_data["feature_sources"];
	const PackedByteArray types = p_data["feature_types"];
	const PackedInt32Array ring_counts = p_data["ring_counts"];
	const PackedInt32Array tag_counts = p_data["tag_counts"];
	if (sources.size() != ids.size() || types.size() != ids.size() || ring_counts.size() != ids.size() || tag_counts.size() != ids.size()) {
		return "The lists of the features have different lengths.";
	}
	r_data.features.resize(ids.size());
	int64_t next_ring = 0;
	int64_t next_tag = 0;
	for (int64_t i = 0; i < ids.size(); i++) {
		if (types[i] > FEATURE_TYPE_AREA || sources[i] >= OpenStreetMapFeature::SOURCE_MAX) {
			return vformat("Feature %d has an unknown type or source.", i);
		}
		if (ring_counts[i] < 1 || (types[i] != FEATURE_TYPE_AREA && ring_counts[i] != 1) || next_ring + ring_counts[i] > ring_sizes.size()) {
			return "\"ring_counts\" does not fit \"ring_sizes\".";
		}
		if (tag_counts[i] < 0 || next_tag + tag_counts[i] > r_data.tags.size()) {
			return "\"tag_counts\" does not fit \"tags\".";
		}
		for (int j = 0; j < ring_counts[i]; j++) {
			const int32_t size = ring_sizes[next_ring + j];
			if (types[i] == FEATURE_TYPE_POINT ? size != 1 : size < (types[i] == FEATURE_TYPE_LINE ? 2 : 3)) {
				return vformat("Feature %d has a wrong number of points.", i);
			}
		}
		OpenStreetMapFeature &feature = r_data.features[i];
		feature.id = ids[i];
		feature.type = types[i];
		feature.source = sources[i];
		feature.first_ring = next_ring;
		feature.ring_count = ring_counts[i];
		feature.first_tag = next_tag;
		feature.tag_count = tag_counts[i];
		next_ring += ring_counts[i];
		next_tag += tag_counts[i];
	}
	if (next_ring != ring_sizes.size()) {
		return "\"ring_counts\" does not fit \"ring_sizes\".";
	}
	if (next_tag != r_data.tags.size()) {
		return "\"tag_counts\" does not fit \"tags\".";
	}
	return String();
}

void OpenStreetMap::_set_data(const Dictionary &p_data) {
	OpenStreetMapData read;
	String problem;
	if (!p_data.is_empty()) {
		problem = _read_data(p_data, read);
		if (!problem.is_empty()) {
			read = OpenStreetMapData();
		}
	}
	_swap_data(read);
	emit_changed();
	ERR_FAIL_COND_MSG(!problem.is_empty(), "The saved OpenStreetMap is damaged, the map is empty. " + problem);
}

void OpenStreetMap::set_attribution(const String &p_attribution) {
	if (attribution == p_attribution) {
		return;
	}
	attribution = p_attribution;
	emit_changed();
}

PackedInt32Array OpenStreetMap::find_features(const String &p_tag_key, const String &p_tag_value) const {
	PackedInt32Array found;
	ERR_FAIL_COND_V_MSG(p_tag_key.is_empty(), found, "The key of the tag is empty.");

	const int64_t key = data.strings.find(p_tag_key);
	const int64_t value = p_tag_value.is_empty() ? -1 : data.strings.find(p_tag_value);
	if (key < 0 || (value < 0 && !p_tag_value.is_empty())) {
		return found;
	}
	for (uint32_t i = 0; i < data.features.size(); i++) {
		const OpenStreetMapFeature &feature = data.features[i];
		for (int j = 0; j < feature.tag_count; j++) {
			const OpenStreetMapTag &tag = data.tags[feature.first_tag + j];
			if (tag.key == key && (value < 0 || tag.value == value)) {
				found.push_back(i);
				break;
			}
		}
	}
	return found;
}

static String _get_index_error(int p_index, int p_count) {
	return vformat("The map has no feature %d. It has %d.", p_index, p_count);
}

OpenStreetMap::FeatureType OpenStreetMap::get_feature_type(int p_index) const {
	ERR_FAIL_INDEX_V_MSG(p_index, get_feature_count(), FEATURE_TYPE_POINT, _get_index_error(p_index, get_feature_count()));
	return FeatureType(data.features[p_index].type);
}

String OpenStreetMap::get_feature_id(int p_index) const {
	ERR_FAIL_INDEX_V_MSG(p_index, get_feature_count(), String(), _get_index_error(p_index, get_feature_count()));
	static const char *sources[OpenStreetMapFeature::SOURCE_MAX] = { "node/", "way/", "relation/" };
	const OpenStreetMapFeature &feature = data.features[p_index];
	return sources[feature.source] + itos(feature.id);
}

Dictionary OpenStreetMap::get_feature_tags(int p_index) const {
	Dictionary tags;
	ERR_FAIL_INDEX_V_MSG(p_index, get_feature_count(), tags, _get_index_error(p_index, get_feature_count()));
	const OpenStreetMapFeature &feature = data.features[p_index];
	for (int i = 0; i < feature.tag_count; i++) {
		const OpenStreetMapTag &tag = data.tags[feature.first_tag + i];
		tags[data.strings[tag.key]] = data.strings[tag.value];
	}
	return tags;
}

PackedVector2Array OpenStreetMap::get_feature_points(int p_index) const {
	ERR_FAIL_INDEX_V_MSG(p_index, get_feature_count(), PackedVector2Array(), _get_index_error(p_index, get_feature_count()));
	return _get_ring(data.features[p_index].first_ring);
}

TypedArray<PackedVector2Array> OpenStreetMap::get_feature_holes(int p_index) const {
	TypedArray<PackedVector2Array> holes;
	ERR_FAIL_INDEX_V_MSG(p_index, get_feature_count(), holes, _get_index_error(p_index, get_feature_count()));
	const OpenStreetMapFeature &feature = data.features[p_index];
	for (int i = 1; i < feature.ring_count; i++) {
		holes.push_back(_get_ring(feature.first_ring + i));
	}
	return holes;
}

Vector2 OpenStreetMap::get_feature_center(int p_index) const {
	ERR_FAIL_INDEX_V_MSG(p_index, get_feature_count(), Vector2(), _get_index_error(p_index, get_feature_count()));
	const OpenStreetMapFeature &feature = data.features[p_index];
	const OpenStreetMapRing &ring = data.rings[feature.first_ring];
	const Vector2 *points = data.points.ptr();
	switch (feature.type) {
		case FEATURE_TYPE_LINE:
			return _get_line_center(points + ring.first_point, ring.point_count);
		case FEATURE_TYPE_AREA:
			return _get_area_center(points, &ring, feature.ring_count);
		default:
			return points[ring.first_point];
	}
}

Vector2 OpenStreetMap::get_position(double p_latitude, double p_longitude) const {
	ERR_FAIL_COND_V_MSG(data.features.is_empty(), Vector2(), "The map is empty, so it has no center.");
	ERR_FAIL_COND_V_MSG(!OpenStreetMapProjection::is_valid_place(p_latitude, 0.0), Vector2(), vformat("Latitude %s is not between -85 and 85. First latitude, then longitude.", p_latitude));
	ERR_FAIL_COND_V_MSG(!OpenStreetMapProjection::is_valid_place(p_latitude, p_longitude), Vector2(), vformat("Longitude %s is not between -180 and 180.", p_longitude));
	return projection.get_position(p_latitude, p_longitude);
}

double OpenStreetMap::get_latitude(const Vector2 &p_position) const {
	ERR_FAIL_COND_V_MSG(data.features.is_empty(), 0.0, "The map is empty, so it has no center.");
	ERR_FAIL_COND_V_MSG(!p_position.is_finite(), 0.0, "The position is not a finite number.");
	return projection.get_latitude(p_position);
}

double OpenStreetMap::get_longitude(const Vector2 &p_position) const {
	ERR_FAIL_COND_V_MSG(data.features.is_empty(), 0.0, "The map is empty, so it has no center.");
	ERR_FAIL_COND_V_MSG(!p_position.is_finite(), 0.0, "The position is not a finite number.");
	return projection.get_longitude(p_position);
}

void OpenStreetMap::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_get_data"), &OpenStreetMap::_get_data);
	ClassDB::bind_method(D_METHOD("_set_data", "data"), &OpenStreetMap::_set_data);
	ClassDB::bind_method(D_METHOD("set_attribution", "attribution"), &OpenStreetMap::set_attribution);
	ClassDB::bind_method(D_METHOD("get_attribution"), &OpenStreetMap::get_attribution);

	ClassDB::bind_method(D_METHOD("find_features", "tag_key", "tag_value"), &OpenStreetMap::find_features, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("get_bounds"), &OpenStreetMap::get_bounds);
	ClassDB::bind_method(D_METHOD("get_feature_count"), &OpenStreetMap::get_feature_count);
	ClassDB::bind_method(D_METHOD("get_feature_type", "index"), &OpenStreetMap::get_feature_type);
	ClassDB::bind_method(D_METHOD("get_feature_id", "index"), &OpenStreetMap::get_feature_id);
	ClassDB::bind_method(D_METHOD("get_feature_tags", "index"), &OpenStreetMap::get_feature_tags);
	ClassDB::bind_method(D_METHOD("get_feature_points", "index"), &OpenStreetMap::get_feature_points);
	ClassDB::bind_method(D_METHOD("get_feature_holes", "index"), &OpenStreetMap::get_feature_holes);
	ClassDB::bind_method(D_METHOD("get_feature_center", "index"), &OpenStreetMap::get_feature_center);
	ClassDB::bind_method(D_METHOD("get_position", "latitude", "longitude"), &OpenStreetMap::get_position);
	ClassDB::bind_method(D_METHOD("get_latitude", "position"), &OpenStreetMap::get_latitude);
	ClassDB::bind_method(D_METHOD("get_longitude", "position"), &OpenStreetMap::get_longitude);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "attribution"), "set_attribution", "get_attribution");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR | PROPERTY_USAGE_INTERNAL), "_set_data", "_get_data");

	BIND_ENUM_CONSTANT(FEATURE_TYPE_POINT);
	BIND_ENUM_CONSTANT(FEATURE_TYPE_LINE);
	BIND_ENUM_CONSTANT(FEATURE_TYPE_AREA);
}
