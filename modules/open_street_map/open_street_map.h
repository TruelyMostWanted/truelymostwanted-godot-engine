/**************************************************************************/
/*  open_street_map.h                                                     */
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

#include "open_street_map_projection.h"

#include "core/io/resource.h"
#include "core/math/rect2.h"
#include "core/templates/local_vector.h"
#include "core/variant/binder_common.h"
#include "core/variant/typed_array.h"

// One place, street or area. Its shape and its tags are ranges in the lists of the map.
struct OpenStreetMapFeature {
	enum Source {
		SOURCE_NODE,
		SOURCE_WAY,
		SOURCE_RELATION,
		SOURCE_MAX,
	};

	int64_t id = 0;
	int32_t first_ring = 0;
	int32_t ring_count = 0; // An area has its border first, then its holes. The others have one ring.
	int32_t first_tag = 0;
	int32_t tag_count = 0;
	uint8_t type = 0;
	uint8_t source = SOURCE_NODE;
};

struct OpenStreetMapRing {
	int32_t first_point = 0;
	int32_t point_count = 0;
};

// Places in the list of texts.
struct OpenStreetMapTag {
	int32_t key = 0;
	int32_t value = 0;
};

// Everything a map holds, except its credit (#1512). A reader fills one of these and swaps it in.
struct OpenStreetMapData {
	static constexpr real_t MAX_DISTANCE = 1e8; // Meters, more than twice around the earth. Damaged data can hold any number.

	double origin_latitude = 0.0;
	double origin_longitude = 0.0;
	Rect2 bounds;
	LocalVector<OpenStreetMapFeature> features;
	LocalVector<OpenStreetMapRing> rings;
	LocalVector<Vector2> points; // Meters from the center.
	LocalVector<OpenStreetMapTag> tags;
	LocalVector<String> strings; // Every key and value once.
};

// The streets, areas and places of a part of the world, in meters. Reads no file and draws nothing.
class OpenStreetMap : public Resource {
	GDCLASS(OpenStreetMap, Resource);

public:
	enum FeatureType {
		FEATURE_TYPE_POINT,
		FEATURE_TYPE_LINE,
		FEATURE_TYPE_AREA,
	};

private:
	static constexpr int DATA_VERSION = 1;

	String attribution;
	OpenStreetMapData data;
	OpenStreetMapProjection projection;

	Dictionary _get_data() const;
	void _set_data(const Dictionary &p_data);
	static String _read_data(const Dictionary &p_data, OpenStreetMapData &r_data);
	void _swap_data(OpenStreetMapData &p_data);
	PackedVector2Array _get_ring(int p_ring) const;

protected:
	static void _bind_methods();

public:
	// C++ only: takes the lists of `p_data`, sets the credit and emits `changed` once. `p_data` gets the old lists.
	void fill(OpenStreetMapData &p_data, const String &p_attribution);
	const OpenStreetMapData &get_map_data() const { return data; }

	void set_attribution(const String &p_attribution);
	String get_attribution() const { return attribution; }

	PackedInt32Array find_features(const String &p_tag_key, const String &p_tag_value = String()) const;
	Rect2 get_bounds() const { return data.bounds; }
	int get_feature_count() const { return data.features.size(); }
	FeatureType get_feature_type(int p_index) const;
	String get_feature_id(int p_index) const;
	Dictionary get_feature_tags(int p_index) const;
	PackedVector2Array get_feature_points(int p_index) const;
	TypedArray<PackedVector2Array> get_feature_holes(int p_index) const;
	Vector2 get_feature_center(int p_index) const;

	Vector2 get_position(double p_latitude, double p_longitude) const;
	double get_latitude(const Vector2 &p_position) const;
	double get_longitude(const Vector2 &p_position) const;
};

VARIANT_ENUM_CAST(OpenStreetMap::FeatureType);
