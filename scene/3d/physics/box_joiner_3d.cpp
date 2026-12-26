/**************************************************************************/
/*  box_joiner_3d.cpp                                                     */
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

#include "box_joiner_3d.h"

#include "core/templates/hash_map.h"

// How far a corner may leave its place when a box is turned to the exact rotation of the others, in meters.
static const double MAX_TURN = 0.00005;
static const double MAX_TURN_ANGLE = 0.0001;
// The coordinates are not exact, also when a wall was placed exactly.
static const double GAP_ROUNDING = 0.00002;

// A box in the space of its rotation. A face has a number instead of its coordinate, so close ones are equal.
struct BoxJoiner3D::Cell {
	double begin[3] = {};
	double end[3] = {};
	uint32_t begin_id[3] = {};
	uint32_t end_id[3] = {};
	uint32_t owner = 0; // The first box in it.
};

static uint32_t _find_owner(LocalVector<uint32_t> &r_owners, uint32_t p_index) {
	while (r_owners[p_index] != p_index) {
		r_owners[p_index] = r_owners[r_owners[p_index]];
		p_index = r_owners[p_index];
	}
	return p_index;
}

// The same for all turns by 90 degrees.
static double _get_turn_value(const Basis &p_basis) {
	double value = 0;
	for (int i = 0; i < 3; i++) {
		for (int j = 0; j < 3; j++) {
			const double square = double(p_basis.rows[i][j]) * p_basis.rows[i][j];
			value += square * square;
		}
	}
	return value;
}

// Returns `false` if the rotation is not the one of `p_basis`, also after turns by 90 degrees.
static bool _get_turned_size(const Basis &p_basis, const BoxJoiner3D::Box &p_box, Vector3 &r_size) {
	const Basis turn = p_basis.transposed() * p_box.transform.basis;
	const real_t half = p_box.size[p_box.size.max_axis_index()] * real_t(0.5);
	Vector3 size;
	for (int i = 0; i < 3; i++) {
		const Vector3 axis = turn.get_column(i);
		const int main = axis.abs().max_axis_index();
		for (int j = 0; j < 3; j++) {
			const double off = Math::abs(axis[j]);
			// Below the first number, it is only the rounding of the rotation.
			if (j != main && off > 0.000001 && (off > MAX_TURN_ANGLE || off * half > MAX_TURN)) {
				return false;
			}
		}
		size[main] = p_box.size[i];
	}
	r_size = size;
	return true;
}

bool BoxJoiner3D::normalize(Box &r_box) {
	Basis &basis = r_box.transform.basis;
	if (!r_box.transform.is_finite() || !r_box.size.is_finite()) {
		return false;
	}
	if (basis == Basis()) {
		return MIN(r_box.size.x, MIN(r_box.size.y, r_box.size.z)) > real_t(CMP_EPSILON); // Mostly it is nothing else.
	}
	Vector3 axes[3];
	Vector3 size;
	for (int i = 0; i < 3; i++) {
		axes[i] = basis.get_column(i);
		const real_t length = axes[i].length();
		size[i] = r_box.size[i] * length;
		if (length <= 0 || size[i] <= real_t(CMP_EPSILON)) {
			return false;
		}
		axes[i] /= length;
	}
	const real_t half = size[size.max_axis_index()] * real_t(0.5);
	for (int i = 0; i < 3; i++) {
		const real_t skew = Math::abs(axes[i].dot(axes[(i + 1) % 3]));
		if (skew > real_t(0.00001) && skew * half > real_t(0.0005)) {
			return false;
		}
	}
	// Mirrored, a box is the same.
	if (axes[0].cross(axes[1]).dot(axes[2]) < 0) {
		axes[2] = -axes[2];
	}
	basis.set_columns(axes[0], axes[1], axes[2]);
	basis.orthonormalize();
	r_box.size = size;
	return true;
}

// Joins boxes that follow each other in a row along X, as walls are often placed. The sweep would do the same, but it sorts
// all boxes first, and their number costs most of the time.
void BoxJoiner3D::_join_rows(LocalVector<Cell> &r_cells, LocalVector<uint32_t> &r_owners) {
	const auto is_near = [](double p_a, double p_b) { return Math::abs(p_a - p_b) <= GAP_ROUNDING; };

	Cell first = r_cells[0]; // Of the row. Comparing with it keeps small steps from adding up.
	uint32_t last = 0;
	for (uint32_t i = 1; i < r_cells.size(); i++) {
		const Cell cell = r_cells[i];
		Cell &row = r_cells[last];
		if (!is_near(cell.begin[0], row.end[0]) || !is_near(cell.begin[1], first.begin[1]) || !is_near(cell.end[1], first.end[1]) || !is_near(cell.begin[2], first.begin[2]) || !is_near(cell.end[2], first.end[2])) {
			first = cell;
			r_cells[++last] = cell;
			continue;
		}
		row.end[0] = cell.end[0];
		for (int j = 1; j < 3; j++) {
			row.begin[j] = MIN(row.begin[j], cell.begin[j]);
			row.end[j] = MAX(row.end[j], cell.end[j]);
		}
		r_owners[cell.owner] = row.owner;
	}
	r_cells.resize(last + 1);
}

void BoxJoiner3D::_join_axis(LocalVector<Cell> &r_cells, int p_axis, LocalVector<uint32_t> &r_owners) {
	struct Compare {
		int axis = 0;
		// By the side that has to be equal, then along the axis.
		static int compare_side(const Cell &p_a, const Cell &p_b, int p_axis) {
			for (int i = 1; i < 3; i++) {
				const int side = (p_axis + i) % 3;
				if (p_a.begin_id[side] != p_b.begin_id[side]) {
					return p_a.begin_id[side] < p_b.begin_id[side] ? -1 : 1;
				}
				if (p_a.end_id[side] != p_b.end_id[side]) {
					return p_a.end_id[side] < p_b.end_id[side] ? -1 : 1;
				}
			}
			return 0;
		}
		bool operator()(const Cell &p_a, const Cell &p_b) const {
			const int side = compare_side(p_a, p_b, axis);
			if (side != 0) {
				return side < 0;
			}
			if (p_a.begin_id[axis] != p_b.begin_id[axis]) {
				return p_a.begin_id[axis] < p_b.begin_id[axis];
			}
			return p_a.owner < p_b.owner;
		}
	};

	SortArray<Cell, Compare> sorter{ Compare{ p_axis } };
	sorter.sort(r_cells.ptr(), r_cells.size());

	uint32_t count = 0;
	for (uint32_t i = 0; i < r_cells.size(); i++) {
		Cell *last = count > 0 ? &r_cells[count - 1] : nullptr;
		const Cell cell = r_cells[i];
		if (!last || Compare::compare_side(*last, cell, p_axis) != 0 || cell.begin_id[p_axis] > last->end_id[p_axis]) {
			r_cells[count++] = cell;
			continue;
		}
		for (int j = 0; j < 3; j++) {
			last->begin[j] = MIN(last->begin[j], cell.begin[j]);
			last->end[j] = MAX(last->end[j], cell.end[j]);
		}
		last->end_id[p_axis] = MAX(last->end_id[p_axis], cell.end_id[p_axis]);
		r_owners[cell.owner] = last->owner;
	}
	r_cells.resize(count);
}

void BoxJoiner3D::_drop_inner(LocalVector<Cell> &r_cells, LocalVector<uint32_t> &r_owners) {
	struct Compare {
		// A box around another one always comes before it.
		bool operator()(const Cell &p_a, const Cell &p_b) const {
			for (int i = 0; i < 3; i++) {
				if (p_a.begin_id[i] != p_b.begin_id[i]) {
					return p_a.begin_id[i] < p_b.begin_id[i];
				}
				if (p_a.end_id[i] != p_b.end_id[i]) {
					return p_a.end_id[i] > p_b.end_id[i];
				}
			}
			return p_a.owner < p_b.owner;
		}
	};
	r_cells.sort_custom<Compare>();

	LocalVector<uint32_t> open; // The kept boxes that reach the current place along X.
	uint32_t count = 0;
	for (uint32_t i = 0; i < r_cells.size(); i++) {
		const Cell cell = r_cells[i];
		bool is_inner = false;
		for (uint32_t j = 0; j < open.size() && !is_inner;) {
			const Cell &outer = r_cells[open[j]];
			if (outer.end_id[0] < cell.begin_id[0]) {
				open.remove_at_unordered(j);
				continue;
			}
			is_inner = outer.end_id[0] >= cell.end_id[0] && outer.begin_id[1] <= cell.begin_id[1] && outer.end_id[1] >= cell.end_id[1] && outer.begin_id[2] <= cell.begin_id[2] && outer.end_id[2] >= cell.end_id[2];
			if (is_inner) {
				r_owners[cell.owner] = outer.owner;
			}
			j++;
		}
		if (!is_inner) {
			open.push_back(count);
			r_cells[count++] = cell;
		}
	}
	r_cells.resize(count);
}

// All boxes have the same rotation.
void BoxJoiner3D::_join_cells(LocalVector<Cell> &r_cells, LocalVector<uint32_t> &r_owners) {
	struct Face {
		double place = 0;
		uint32_t *id = nullptr;
		bool operator<(const Face &p_other) const { return place < p_other.place; }
	};
	_join_rows(r_cells, r_owners);
	LocalVector<Face> faces;
	for (int axis = 0; axis < 3; axis++) {
		faces.clear();
		for (Cell &cell : r_cells) {
			faces.push_back({ cell.begin[axis], &cell.begin_id[axis] });
			faces.push_back({ cell.end[axis], &cell.end_id[axis] });
		}
		faces.sort();
		uint32_t id = 0;
		double first = faces[0].place;
		for (const Face &face : faces) {
			// From the first one, so many small steps do not become a large one.
			if (face.place - first > MAX_GAP + GAP_ROUNDING) {
				first = face.place;
				id++;
			}
			*face.id = id;
		}
	}

	uint32_t count = 0;
	while (count != r_cells.size()) {
		count = r_cells.size();
		for (int axis = 0; axis < 3; axis++) {
			_join_axis(r_cells, axis, r_owners);
		}
	}
	_drop_inner(r_cells, r_owners);
}

void BoxJoiner3D::join(const LocalVector<Box> &p_boxes, LocalVector<Box> &r_joined, LocalVector<uint32_t> &r_targets) {
	r_joined.clear();
	r_targets.clear();

	struct Rotation {
		Basis basis;
		Vector3 origin; // Close to the boxes, so that a place far away does not cost precision.
		LocalVector<Cell> cells;
	};
	LocalVector<Rotation> rotations;
	HashMap<int, LocalVector<uint32_t>> places; // Of the rotations, by their value.
	LocalVector<uint32_t> owners;
	LocalVector<uint32_t> sizes; // The number of boxes per owner.
	owners.reserve(p_boxes.size());
	sizes.reserve(p_boxes.size());
	uint32_t last_rotation = UINT32_MAX;

	for (uint32_t i = 0; i < p_boxes.size(); i++) {
		const Box &box = p_boxes[i];
		owners.push_back(i);
		sizes.push_back(0);

		Vector3 size = box.size;
		// Mostly it is exactly the rotation of the box before.
		if (last_rotation == UINT32_MAX || rotations[last_rotation].basis != box.transform.basis) {
			last_rotation = UINT32_MAX;
			const int value = int(Math::floor(_get_turn_value(box.transform.basis) * 500.0));
			for (int j = -1; j <= 1 && last_rotation == UINT32_MAX; j++) {
				const LocalVector<uint32_t> *found = places.getptr(value + j);
				for (uint32_t k = 0; found && k < found->size(); k++) {
					if (_get_turned_size(rotations[(*found)[k]].basis, box, size)) {
						last_rotation = (*found)[k];
						break;
					}
				}
			}
			if (last_rotation == UINT32_MAX) {
				last_rotation = rotations.size();
				places[value].push_back(last_rotation);
				rotations.push_back(Rotation());
				rotations[last_rotation].basis = box.transform.basis;
				rotations[last_rotation].origin = box.transform.origin;
			}
		}
		Rotation *rotation = &rotations[last_rotation];

		const Vector3 distance = box.transform.origin - rotation->origin;
		Cell cell;
		cell.owner = i;
		for (int axis = 0; axis < 3; axis++) {
			const Vector3 direction = rotation->basis.get_column(axis);
			const double center = double(direction.x) * distance.x + double(direction.y) * distance.y + double(direction.z) * distance.z;
			cell.begin[axis] = center - size[axis] * 0.5;
			cell.end[axis] = center + size[axis] * 0.5;
		}
		rotation->cells.push_back(cell);
	}

	for (Rotation &rotation : rotations) {
		_join_cells(rotation.cells, owners);
	}
	for (uint32_t i = 0; i < p_boxes.size(); i++) {
		sizes[_find_owner(owners, i)]++;
	}

	LocalVector<uint32_t> places_joined; // By owner.
	places_joined.resize(p_boxes.size());
	for (const Rotation &rotation : rotations) {
		for (const Cell &cell : rotation.cells) {
			places_joined[cell.owner] = r_joined.size();
			if (sizes[cell.owner] == 1) {
				r_joined.push_back(p_boxes[cell.owner]);
				continue;
			}
			Box box;
			Vector3 center;
			for (int axis = 0; axis < 3; axis++) {
				center[axis] = (cell.begin[axis] + cell.end[axis]) * 0.5;
				box.size[axis] = cell.end[axis] - cell.begin[axis];
			}
			box.transform = Transform3D(rotation.basis, rotation.origin + rotation.basis.xform(center));
			r_joined.push_back(box);
		}
	}
	for (uint32_t i = 0; i < p_boxes.size(); i++) {
		r_targets.push_back(places_joined[_find_owner(owners, i)]);
	}
}
