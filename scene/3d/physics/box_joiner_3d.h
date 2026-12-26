/**************************************************************************/
/*  box_joiner_3d.h                                                       */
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

#include "core/math/transform_3d.h"
#include "core/templates/local_vector.h"

// Joins boxes to larger boxes that fill the same space. It knows no node and no physics server.
class BoxJoiner3D {
	struct Cell;

	static void _join_rows(LocalVector<Cell> &r_cells, LocalVector<uint32_t> &r_owners);
	static void _join_axis(LocalVector<Cell> &r_cells, int p_axis, LocalVector<uint32_t> &r_owners);
	static void _drop_inner(LocalVector<Cell> &r_cells, LocalVector<uint32_t> &r_owners);
	static void _join_cells(LocalVector<Cell> &r_cells, LocalVector<uint32_t> &r_owners);

public:
	struct Box {
		Transform3D transform; // The center and the rotation.
		Vector3 size;
	};

	// Gaps up to this size are closed, in meters.
	static constexpr double MAX_GAP = 0.001;

	// Moves scale and mirroring from the transform into the size. Returns `false` if the result is no box: skewed or flat.
	static bool normalize(Box &r_box);

	// The boxes must be normalized. `r_targets` has the place in `r_joined` for every box.
	static void join(const LocalVector<Box> &p_boxes, LocalVector<Box> &r_joined, LocalVector<uint32_t> &r_targets);
};
