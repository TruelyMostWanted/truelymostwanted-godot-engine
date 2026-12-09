/**************************************************************************/
/*  test_tile_map_layer_path_debug.h                                      */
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

#include "../tile_map_layer.h"

#include "scene/resources/packed_scene.h"
#include "tests/signal_watcher.h"
#include "tests/test_macros.h"

namespace TestTileMapLayerPathDebug {

TEST_CASE("[SceneTree][TileMapLayer][PathDebug] The overlay toggles are off by default and bound") {
	TileMapLayer *layer = memnew(TileMapLayer);
	CHECK_FALSE(layer->is_debug_show_path());
	CHECK_FALSE(layer->is_debug_show_neighbors());

	layer->set("debug_show_path", true);
	layer->set("debug_show_neighbors", true);
	CHECK(layer->is_debug_show_path());
	CHECK(layer->is_debug_show_neighbors());
	CHECK(bool(layer->get("debug_show_path")));
	CHECK(bool(layer->get("debug_show_neighbors")));

	// Each toggle is stored and shown in the Inspector.
	bool found_path = false;
	bool found_neighbors = false;
	List<PropertyInfo> properties;
	layer->get_property_list(&properties);
	for (const PropertyInfo &info : properties) {
		const bool stored = (info.usage & PROPERTY_USAGE_STORAGE) && (info.usage & PROPERTY_USAGE_EDITOR);
		found_path = found_path || (info.name == "debug_show_path" && stored);
		found_neighbors = found_neighbors || (info.name == "debug_show_neighbors" && stored);
	}
	CHECK(found_path);
	CHECK(found_neighbors);
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][PathDebug] The toggles are independent per layer") {
	TileMapLayer *first = memnew(TileMapLayer);
	TileMapLayer *second = memnew(TileMapLayer);
	first->set_debug_show_path(true);
	second->set_debug_show_neighbors(true);
	CHECK(first->is_debug_show_path());
	CHECK_FALSE(first->is_debug_show_neighbors());
	CHECK_FALSE(second->is_debug_show_path());
	CHECK(second->is_debug_show_neighbors());
	memdelete(first);
	memdelete(second);
}

TEST_CASE("[SceneTree][TileMapLayer][PathDebug] Changing a toggle notifies, setting the same value does not") {
	TileMapLayer *layer = memnew(TileMapLayer);
	SIGNAL_WATCH(layer, "changed");
	layer->set_debug_show_path(false);
	SIGNAL_CHECK_FALSE("changed");
	layer->set_debug_show_path(true);
	{
		Array emissions;
		emissions.push_back(Array());
		SIGNAL_CHECK("changed", emissions);
	}
	SIGNAL_DISCARD("changed");
	layer->set_debug_show_path(true);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(layer, "changed");
	memdelete(layer);
}

TEST_CASE("[SceneTree][TileMapLayer][PathDebug] A saved scene keeps the toggles") {
	TileMapLayer *layer = memnew(TileMapLayer);
	layer->set_debug_show_neighbors(true);

	Ref<PackedScene> scene;
	scene.instantiate();
	REQUIRE(scene->pack(layer) == OK);
	memdelete(layer);

	Node *restored = scene->instantiate();
	TileMapLayer *restored_layer = Object::cast_to<TileMapLayer>(restored);
	REQUIRE(restored_layer != nullptr);
	CHECK(restored_layer->is_debug_show_neighbors());
	CHECK_FALSE(restored_layer->is_debug_show_path());
	memdelete(restored);
}

} // namespace TestTileMapLayerPathDebug
