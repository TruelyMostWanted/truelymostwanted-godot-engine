/**************************************************************************/
/*  collision_chunk_2d.h                                                  */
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

#include "scene/2d/physics/static_body_2d.h"

class CollisionChunk2D : public Node2D {
	GDCLASS(CollisionChunk2D, Node2D);

public:
	// The order is also the order of the checks: the first reason that fits counts.
	enum SkipReason {
		SKIP_REASON_NONE,
		SKIP_REASON_OUTSIDE,
		SKIP_REASON_OTHER_CHUNK,
		SKIP_REASON_TAGGED,
		SKIP_REASON_SHAPE,
		SKIP_REASON_ONE_WAY,
		SKIP_REASON_DISABLED,
		SKIP_REASON_SURFACE_VELOCITY,
		SKIP_REASON_CHANGED,
		SKIP_REASON_NO_GAIN,
		SKIP_REASON_GROUP,
	};

	// What exactly the reason is, for the texts of the editor. Not exposed to scripts.
	enum SkipDetail {
		SKIP_DETAIL_NONE,
		SKIP_DETAIL_SCRIPT,
		SKIP_DETAIL_METADATA,
		SKIP_DETAIL_NODE_TAG,
		SKIP_DETAIL_SIGNAL,
		SKIP_DETAIL_EXCEPTION,
		SKIP_DETAIL_SHAPE_IN_GROUP,
		SKIP_DETAIL_PICKABLE,
		SKIP_DETAIL_ROUND,
		SKIP_DETAIL_LINE,
		SKIP_DETAIL_BROKEN,
		SKIP_DETAIL_NO_SHAPE,
		SKIP_DETAIL_GROUP_NOT_LISTED,
		SKIP_DETAIL_TWO_GROUPS,
	};

private:
	struct Skip {
		SkipReason reason = SKIP_REASON_NONE;
		SkipDetail detail = SKIP_DETAIL_NONE;
	};

	// Only walls with the same key are merged.
	struct ChunkBodyKey {
		uint32_t collision_layer = 0;
		uint32_t collision_mask = 0;
		real_t collision_priority = 0;
		real_t friction = 0; // As the physics server gets it, with "Rough" in the sign.
		real_t bounce = 0; // The same with "Absorbent".
		StringName group; // Empty for walls without a group.

		static uint32_t hash(const ChunkBodyKey &p_key);
		bool operator==(const ChunkBodyKey &p_key) const;
	};

	// The collider of all walls with one key.
	struct ChunkBody {
		ChunkBodyKey key;
		ObjectID collider; // The hidden node of a group. It owns `body` and `shapes` then.
		RID body;
		LocalVector<RID> shapes;
		Vector<Vector<Vector2>> outlines; // Merged, with the holes, in the space of the parent. Only for the view.
		int group_index = -1; // The place of the group in the list, for the color.
		bool is_used = false; // By the current build.
	};

	// A merged wall, as it was during the build.
	struct MergedWall {
		ChunkBodyKey key;
		Transform2D place; // Against the parent of the chunk.
		uint32_t painted_hash = 0; // Of the painted outlines.
		int shape_count = 0; // Its own shapes, that rest now.
	};

	// A wall that left the merge without `bake()`. Its painted outline is solid through shapes of its own.
	struct PaintedWall {
		uint32_t painted_hash = 0; // Of the outlines that are solid now.
		bool is_changed = true;
	};

	// A wall during a build.
	struct Wall {
		StaticBody2D *body = nullptr;
		Vector<Vector<Vector2>> outlines; // In the space of the parent, times `_get_merge_scale()`, all wound the same.
		int shape_count = 0;
		bool is_painted = false; // At least one outline comes from a `Polygon2D`.
	};

	using WallKinds = HashMap<ChunkBodyKey, LocalVector<Wall>, ChunkBodyKey>;

	Callable body_hook; // One for all walls. Made for each wall, it would take 64 bytes every time.
	LocalVector<ChunkBody> bodies;
	HashMap<ObjectID, MergedWall> merged;
	HashMap<ObjectID, PaintedWall> painted_walls;
	HashMap<ObjectID, Skip> skipped;
	HashSet<ChunkBodyKey, ChunkBodyKey> changed_kinds; // They lost a wall and have to be built again.
	Transform2D parent_transform; // The colliders are in the space of the parent.
	RID outline_item; // Draws the merged outlines, above the walls.

	Vector2 size = Vector2(1024, 1024);
	bool enabled = true;
	bool bake_polygons = false;
	TypedArray<StringName> collider_groups;
	bool painted_baked = false; // `bake_polygons` during the last full build.
	bool dirty = false; // All walls have to be looked at again.
	bool is_build_queued = false;
	bool is_painted_update_queued = false;
	bool is_built = false; // At least once since it is in the tree.
#ifdef TOOLS_ENABLED
	PackedStringArray shown_warnings; // Of the last build.
#endif // TOOLS_ENABLED

	static Vector2 _get_body_center(StaticBody2D *p_body, bool p_with_painted);

	bool _is_area_empty() const;
	bool _has_ignored_group() const;
	bool _has_body(const StaticBody2D *p_body, const Vector2 *p_centers) const;
	bool _is_taken_before(const StaticBody2D *p_body, const Vector2 *p_centers, const Vector<Node *> &p_chunks) const;
	Node *_get_scene_root() const;
	Transform2D _get_parent_transform() const;

	static SkipDetail _find_tag(const Node *p_node, bool p_with_groups);
	static SkipDetail _check_shapes(StaticBody2D *p_body, uint32_t p_owner, int &r_shape_count);
	Skip _check_groups(const StaticBody2D *p_body, StringName &r_group) const;
	Skip _check_body(StaticBody2D *p_body, const HashSet<RID> &p_exceptions, StringName &r_group) const;
	void _find_bodies(Node *p_parent, const Vector<Node *> &p_chunks, const HashSet<RID> &p_exceptions, WallKinds &r_kinds);

	real_t _get_merge_scale() const;
	Wall _get_wall(StaticBody2D *p_body) const;
	static bool _merge_outlines(const LocalVector<Wall> &p_walls, Vector<Vector<Vector2>> &r_shapes, Vector<Vector<Vector2>> &r_outlines);
	void _add_merged(const Wall &p_wall, const ChunkBodyKey &p_key);
	void _build_kind(const ChunkBodyKey &p_key, const LocalVector<Wall> &p_walls);
	void _create_body(ChunkBody &r_body);
	void _create_collider(ChunkBody &r_body);
	void _build_body(const ChunkBodyKey &p_key, const Vector<Vector<Vector2>> &p_shapes, const Vector<Vector<Vector2>> &p_outlines, const StaticBody2D *p_wall);
	void _free_body(ChunkBody &p_body);
	void _free_unused_bodies();
	StaticBody2D *_get_collider(const ChunkBody &p_body) const;
	void _release_lost_colliders();
	void _follow_parent();

	void _take_body(StaticBody2D *p_body, const Vector<Node *> &p_chunks);
	void _drop_body(ObjectID p_body, SkipReason p_reason);
	static void _release_body(StaticBody2D *p_body);
	static void _release_late_body(ObjectID p_body);
	void _release_changed_body(StaticBody2D *p_body);
	bool _is_outside(const StaticBody2D *p_body) const;
	void _queue_painted_update();
	void _deferred_painted_update();
	void _update_painted_walls();
	void _release_kind(const ChunkBodyKey &p_key, const Skip &p_skip);
	void _release_all();
	bool _is_in_place(const StaticBody2D *p_body, const Transform2D &p_place) const;
	void _on_body_changed(Object *p_body, int p_change);
	void _queue_build();
	void _deferred_build();
	void _build_all();
	void _build_changed_kinds();

	void _update_outline_transform();
	void _draw_outlines();
	void _free_outline_item();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	void _validate_property(PropertyInfo &p_property) const;

public:
#ifdef DEBUG_ENABLED
	virtual bool _edit_is_selected_on_click(const Point2 &p_point, double p_tolerance) const override;
#endif // DEBUG_ENABLED

	// The color of a group in the 2D view and in the inspector, by its place in the list. -1 is "without a group".
	static Color get_group_color(int p_index);

	void set_enabled(bool p_enabled);
	bool is_enabled() const;

	void set_bake_polygons(bool p_enabled);
	bool is_baking_polygons() const;

	void set_collider_groups(const TypedArray<StringName> &p_groups);
	TypedArray<StringName> get_collider_groups() const;

	void set_size(const Vector2 &p_size);
	Vector2 get_size() const;

	void bake();
	static void bake_all(SceneTree *p_tree); // For the editor.

	TypedArray<StaticBody2D> get_merged_bodies() const;
	int get_shape_count() const;

	// For the editor. An empty name is "without a group".
	int get_single_shape_count() const; // The shapes that the merged walls have on their own.
	int get_group_wall_count(const StringName &p_group) const;
	int get_group_shape_count(const StringName &p_group) const;

	SkipReason get_skip_reason(const StaticBody2D *p_body) const;
	SkipDetail get_skip_detail(const StaticBody2D *p_body) const;
	TypedArray<StaticBody2D> get_skipped_bodies() const;

	virtual PackedStringArray get_configuration_warnings() const override;

	CollisionChunk2D();
};

VARIANT_ENUM_CAST(CollisionChunk2D::SkipReason);
