/**************************************************************************/
/*  test_astar_grid_2d.cpp                                                */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_astar_grid_2d)

#include "core/math/a_star_grid_2d.h"
#include "core/variant/typed_array.h"

namespace TestAStarGrid2D {

static Ref<AStarGrid2D> make_grid(const Rect2i &p_region, AStarGrid2D::DiagonalMode p_diagonal_mode) {
	Ref<AStarGrid2D> grid;
	grid.instantiate();
	grid->set_region(p_region);
	grid->set_diagonal_mode(p_diagonal_mode);
	grid->update();
	return grid;
}

TEST_CASE("[AStarGrid2D] Point neighbors default to all and are reset by update()") {
	Ref<AStarGrid2D> grid = make_grid(Rect2i(0, 0, 3, 3), AStarGrid2D::DIAGONAL_MODE_ALWAYS);
	CHECK(int64_t(grid->get_point_neighbors(Vector2i(1, 1))) == AStarGrid2D::NEIGHBORS_ALL);

	grid->set_point_neighbors(Vector2i(1, 1), AStarGrid2D::NEIGHBOR_TOP | AStarGrid2D::NEIGHBOR_LEFT);
	CHECK(int64_t(grid->get_point_neighbors(Vector2i(1, 1))) == (AStarGrid2D::NEIGHBOR_TOP | AStarGrid2D::NEIGHBOR_LEFT));

	// Same region: update() keeps the points, like their solid flags.
	grid->update();
	CHECK(int64_t(grid->get_point_neighbors(Vector2i(1, 1))) == (AStarGrid2D::NEIGHBOR_TOP | AStarGrid2D::NEIGHBOR_LEFT));
	grid->set_region(Rect2i(0, 0, 4, 4));
	grid->update();
	CHECK(int64_t(grid->get_point_neighbors(Vector2i(1, 1))) == AStarGrid2D::NEIGHBORS_ALL);

	ERR_PRINT_OFF;
	grid->set_point_neighbors(Vector2i(1, 1), 256);
	grid->set_point_neighbors(Vector2i(9, 9), 0);
	ERR_PRINT_ON;
	CHECK(int64_t(grid->get_point_neighbors(Vector2i(1, 1))) == AStarGrid2D::NEIGHBORS_ALL);
}

TEST_CASE("[AStarGrid2D] A point is only left towards the neighbors of its mask (one-way edges)") {
	Ref<AStarGrid2D> grid = make_grid(Rect2i(0, 0, 3, 1), AStarGrid2D::DIAGONAL_MODE_NEVER);
	CHECK(grid->get_id_path(Vector2i(0, 0), Vector2i(2, 0)).size() == 3);

	// (1, 0) can't be left to the right: right to left still works.
	grid->set_point_neighbors(Vector2i(1, 0), AStarGrid2D::NEIGHBORS_ALL & ~AStarGrid2D::NEIGHBOR_RIGHT);
	CHECK(grid->get_id_path(Vector2i(0, 0), Vector2i(2, 0)).is_empty());
	CHECK(grid->get_id_path(Vector2i(2, 0), Vector2i(0, 0)).size() == 3);

	// The partial path ends at the last reachable point.
	const TypedArray<Vector2i> partial = grid->get_id_path(Vector2i(0, 0), Vector2i(2, 0), true);
	REQUIRE(partial.size() == 2);
	CHECK(Vector2i(partial[1]) == Vector2i(1, 0));

	grid->set_point_neighbors(Vector2i(1, 0), AStarGrid2D::NEIGHBORS_ALL);
	CHECK(grid->get_id_path(Vector2i(0, 0), Vector2i(2, 0)).size() == 3);
}

TEST_CASE("[AStarGrid2D] Point neighbors in the diagonal modes") {
	// 2x2 grid: from the bottom-left to the top-right point, diagonally (2 points) or around (3 points).
	const Vector2i from(0, 1);
	const Vector2i to(1, 0);
	const BitField<AStarGrid2D::Neighbors> no_top = AStarGrid2D::NEIGHBORS_ALL & ~AStarGrid2D::NEIGHBOR_TOP;
	const BitField<AStarGrid2D::Neighbors> no_top_right = AStarGrid2D::NEIGHBORS_ALL & ~AStarGrid2D::NEIGHBOR_TOP_RIGHT;

	SUBCASE("Always: only the diagonal bit counts") {
		Ref<AStarGrid2D> grid = make_grid(Rect2i(0, 0, 2, 2), AStarGrid2D::DIAGONAL_MODE_ALWAYS);
		CHECK(grid->get_id_path(from, to).size() == 2);
		grid->set_point_neighbors(from, no_top);
		CHECK(grid->get_id_path(from, to).size() == 2);
		grid->set_point_neighbors(from, no_top_right);
		CHECK(grid->get_id_path(from, to).size() == 3);
	}
	SUBCASE("At least one walkable: a closed side counts as an obstacle") {
		Ref<AStarGrid2D> grid = make_grid(Rect2i(0, 0, 2, 2), AStarGrid2D::DIAGONAL_MODE_AT_LEAST_ONE_WALKABLE);
		grid->set_point_neighbors(from, no_top);
		CHECK(grid->get_id_path(from, to).size() == 2);
		grid->set_point_neighbors(from, no_top & ~AStarGrid2D::NEIGHBOR_RIGHT);
		CHECK(grid->get_id_path(from, to).is_empty());
	}
	SUBCASE("Only if no obstacles: a closed side blocks the corner") {
		Ref<AStarGrid2D> grid = make_grid(Rect2i(0, 0, 2, 2), AStarGrid2D::DIAGONAL_MODE_ONLY_IF_NO_OBSTACLES);
		CHECK(grid->get_id_path(from, to).size() == 2);
		grid->set_point_neighbors(from, no_top);
		const TypedArray<Vector2i> path = grid->get_id_path(from, to);
		REQUIRE(path.size() == 3);
		CHECK(Vector2i(path[1]) == Vector2i(1, 1));
	}
	SUBCASE("Never: the side bits") {
		Ref<AStarGrid2D> grid = make_grid(Rect2i(0, 0, 2, 2), AStarGrid2D::DIAGONAL_MODE_NEVER);
		grid->set_point_neighbors(from, no_top);
		const TypedArray<Vector2i> path = grid->get_id_path(from, to);
		REQUIRE(path.size() == 3);
		CHECK(Vector2i(path[1]) == Vector2i(1, 1));
	}
}

TEST_CASE("[AStarGrid2D] Point neighbors of jumped-over points are not checked by the jump point search") {
	Ref<AStarGrid2D> grid = make_grid(Rect2i(0, 0, 3, 1), AStarGrid2D::DIAGONAL_MODE_NEVER);
	grid->set_jumping_enabled(true);
	// The warning (once) is printed, the mask is stored anyway.
	ERR_PRINT_OFF;
	grid->set_point_neighbors(Vector2i(1, 0), AStarGrid2D::NEIGHBORS_ALL & ~AStarGrid2D::NEIGHBOR_RIGHT);
	ERR_PRINT_ON;
	CHECK(int64_t(grid->get_point_neighbors(Vector2i(1, 0))) == (AStarGrid2D::NEIGHBORS_ALL & ~AStarGrid2D::NEIGHBOR_RIGHT));
	CHECK_FALSE(grid->get_id_path(Vector2i(0, 0), Vector2i(2, 0)).is_empty()); // The jump passes the closed point.

	// Masks set first, jumping enabled later: the same warning path.
	grid->set_jumping_enabled(false);
	CHECK(grid->get_id_path(Vector2i(0, 0), Vector2i(2, 0)).is_empty());
	ERR_PRINT_OFF;
	grid->set_jumping_enabled(true);
	ERR_PRINT_ON;
	CHECK(grid->is_jumping_enabled());
}

} // namespace TestAStarGrid2D
