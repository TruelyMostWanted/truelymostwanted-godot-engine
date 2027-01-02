/**************************************************************************/
/*  collision_chunk_3d.h                                                  */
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

#include "core/variant/typed_array.h"
#include "scene/3d/physics/box_joiner_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/resources/3d/box_shape_3d.h"

class CollisionChunk3D : public Node3D {
	GDCLASS(CollisionChunk3D, Node3D);

public:
	// The order is also the order of the checks: the first reason that fits counts. The numbers are the ones of
	// `CollisionChunk2D`, where 5 is a one-way platform.
	enum SkipReason {
		SKIP_REASON_NONE,
		SKIP_REASON_OUTSIDE,
		SKIP_REASON_OTHER_CHUNK,
		SKIP_REASON_TAGGED,
		SKIP_REASON_SHAPE,
		SKIP_REASON_DISABLED = 6,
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
		SKIP_DETAIL_NO_BOX,
		SKIP_DETAIL_BROKEN,
		SKIP_DETAIL_NO_SHAPE,
		SKIP_DETAIL_GROUP_NOT_LISTED,
		SKIP_DETAIL_TWO_GROUPS,
	};

private:
	using Box = BoxJoiner3D::Box;

	struct Skip {
		SkipReason reason = SKIP_REASON_NONE;
		SkipDetail detail = SKIP_DETAIL_NONE;
	};

	// Only boxes with the same key are merged.
	struct ChunkBodyKey {
		uint32_t collision_layer = 0;
		uint32_t collision_mask = 0;
		real_t collision_priority = 0;
		real_t friction = 0; // As the physics server gets it, with "Rough" in the sign.
		real_t bounce = 0; // The same with "Absorbent".
		real_t margin = 0;
		real_t solver_bias = 0;
		bool ray_pickable = false; // A hidden wall is not.
		StringName group; // Empty for walls without a group.

		static uint32_t hash(const ChunkBodyKey &p_key);
		bool operator==(const ChunkBodyKey &p_key) const;
	};

	struct WallBox {
		ChunkBodyKey key;
		Box box; // In the space of `frame`.
	};

	// A wall that can be merged, as it was during the build.
	struct Wall {
		Transform3D place; // Against the parent of the chunk.
		LocalVector<WallBox> boxes;
	};

	struct ChunkShape {
		Box box; // In the space of `frame`.
		Ref<BoxShape3D> shape; // Not in the editor.
		uint32_t shape_owner = 0; // Only of the collider of a group.
		RID debug_instance; // For "Visible Collision Shapes". The collider of a group draws its own shapes.
	};

	// The collider of all boxes with one key.
	struct ChunkBody {
		ChunkBodyKey key;
		RID body; // Not in the editor, there the boxes are only shown.
		ObjectID collider; // The hidden node of a group. It owns `body` then.
		LocalVector<ChunkShape> shapes; // In the order of the physics server.
		bool is_used = false; // By the current build.
	};

	using Walls = HashMap<ObjectID, Wall>;

	// What a full build needs for every node.
	struct Search {
		const Vector<Node *> &chunks;
		const HashSet<RID> &exceptions;
		AABB area; // In the space of the chunk.
		Transform3D to_area; // From global space.
	};

	Callable body_hook; // One for all walls. Made for each wall, it would take 64 bytes every time.
	LocalVector<ChunkBody> bodies;
	Walls merged;
	HashMap<ObjectID, Skip> skipped;
	Transform3D parent_transform;
	Transform3D frame; // Place and rotation of the parent, without its scale. The colliders are in this space.
	Transform3D to_parent; // The inverse of `parent_transform`.
	Transform3D to_frame; // The inverse of `frame`.

	Vector3 size = Vector3(20, 20, 20);
	TypedArray<StringName> collider_groups;
	bool enabled = true;
	bool dirty = false; // All walls have to be looked at again.
	bool has_old_boxes = false; // The scale of the parent changed.
	bool is_build_queued = false;
	bool is_built = false; // At least once since it is in the tree.
#ifdef TOOLS_ENABLED
	PackedStringArray shown_warnings; // Of the last build.
#endif // TOOLS_ENABLED

	static Vector3 _get_body_center(const StaticBody3D *p_body, const List<uint32_t> &p_owners);
	static Transform3D _get_frame(const Transform3D &p_transform);

	bool _has_ignored_group() const;
	bool _is_area_empty() const;
	bool _has_body(const StaticBody3D *p_body, const Vector3 &p_center) const;
	bool _is_taken_before(const StaticBody3D *p_body, const Vector3 &p_center, const Vector<Node *> &p_chunks) const;
	Node *_get_scene_root() const;
	Transform3D _get_parent_transform() const;

	static SkipDetail _find_tag(const Node *p_node, bool p_with_groups);
	Skip _check_groups(const StaticBody3D *p_body, StringName &r_group) const;
	Skip _check_body(const StaticBody3D *p_body, const List<uint32_t> &p_owners, const HashSet<RID> &p_exceptions, Wall &r_wall) const;
	SkipDetail _get_wall(const StaticBody3D *p_body, const List<uint32_t> &p_owners, const StringName &p_group, Wall &r_wall) const;
	void _find_walls(Node *p_parent, const Search &p_search, Walls &r_walls);

	void _merge(Walls &&p_walls);
	void _create_body(ChunkBody &r_body);
	StaticBody3D *_create_collider(ChunkBody &r_body);
	StaticBody3D *_get_collider(const ChunkBody &p_body) const;
	void _set_boxes(const ChunkBodyKey &p_key, const LocalVector<Box> &p_boxes, const StaticBody3D *p_wall);
	void _add_shape(ChunkBody &r_body, const Box &p_box);
	void _remove_shape(ChunkBody &r_body, uint32_t p_index);
	void _free_body(ChunkBody &p_body);
	void _free_unused_bodies();
	void _release_lost_colliders();
	void _update_collider_picking();
	void _update_debug_shapes();
	void _clear_debug_shape(ChunkShape &r_shape);
	void _follow_parent();

	void _take_body(StaticBody3D *p_body, const Vector<Node *> &p_chunks);
	void _drop_body(ObjectID p_body, const Skip &p_skip);
	static void _release_body(StaticBody3D *p_body);
	static void _release_late_body(ObjectID p_body);
	void _release_all();
	bool _is_in_place(const StaticBody3D *p_body, const Transform3D &p_place) const;
	void _on_body_changed(Object *p_body, int p_change);
	void _queue_build();
	void _deferred_build();
	void _build_all();
	void _build_changed();

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	void _notification(int p_what);

public:
	void set_collider_groups(const TypedArray<StringName> &p_groups);
	TypedArray<StringName> get_collider_groups() const;

	void set_enabled(bool p_enabled);
	bool is_enabled() const;

	void set_size(const Vector3 &p_size);
	Vector3 get_size() const;

	void bake();

	TypedArray<StaticBody3D> get_merged_bodies() const;
	int get_shape_count() const;
	SkipReason get_skip_reason(const StaticBody3D *p_body) const;
	SkipDetail get_skip_detail(const StaticBody3D *p_body) const; // For the editor.
	TypedArray<StaticBody3D> get_skipped_bodies() const;

	// For the 3D view and the inspector. The empty group stands for the walls without a group.
	static Color get_group_color(int p_index); // The place in `collider_groups`, -1 without a group.
	static void bake_all(SceneTree *p_tree);
	int get_single_shape_count() const; // The shapes of the merged walls before.
	int get_group_wall_count(const StringName &p_group) const;
	int get_group_shape_count(const StringName &p_group) const;
	LocalVector<BoxJoiner3D::Box> get_group_boxes(const StringName &p_group) const; // In global space, without scale.
	LocalVector<Color> get_group_debug_colors(const StringName &p_group) const; // Of the merged shapes, empty in the editor.

	virtual PackedStringArray get_configuration_warnings() const override;

	CollisionChunk3D();
};

VARIANT_ENUM_CAST(CollisionChunk3D::SkipReason);
