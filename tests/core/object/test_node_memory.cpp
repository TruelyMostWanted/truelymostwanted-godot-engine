/**************************************************************************/
/*  test_node_memory.cpp                                                  */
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

TEST_FORCE_LINK(test_node_memory)

#include "core/os/memory.h"
#include "core/os/os.h"
#include "scene/2d/node_2d.h"
#include "scene/2d/sprite_2d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/node_3d.h"
#include "scene/gui/control.h"
#include "scene/main/canvas_item.h"
#include "scene/main/node.h"
#include "scene/resources/packed_scene.h"

namespace TestNodeMemory {

template <typename T>
static void _measure(const char *p_name) {
	const int count = 10000;
	// Warm-up: forces RID chunk and ObjectDB growth.
	T *warm = memnew(T);
	memdelete(warm);

	LocalVector<T *> nodes;
	nodes.resize(count);
	uint64_t mem_before = Memory::get_mem_usage();
	uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	for (int i = 0; i < count; i++) {
		nodes[i] = memnew(T);
	}
	uint64_t t1 = OS::get_singleton()->get_ticks_usec();
	uint64_t mem_after = Memory::get_mem_usage();
	for (int i = 0; i < count; i++) {
		memdelete(nodes[i]);
	}
	uint64_t t2 = OS::get_singleton()->get_ticks_usec();
	uint64_t mem_end = Memory::get_mem_usage();
	print_line(vformat("[NodeMemory] %s: sizeof=%d, heap/node=%d B, create=%d us, free=%d us (10000), leak=%d B",
			p_name, (int)sizeof(T), (int)((mem_after - mem_before) / count), (int)(t1 - t0), (int)(t2 - t1), (int)(mem_end - mem_before)));
}

TEST_CASE("[NodeMemory] Memory and timing per class") {
	print_line(vformat("[NodeMemory] sizeof(Object)=%d", (int)sizeof(Object)));
	_measure<Node>("Node");
	print_line(vformat("[NodeMemory] sizeof(CanvasItem)=%d (abstract)", (int)sizeof(CanvasItem)));
	_measure<Node2D>("Node2D");
	_measure<Sprite2D>("Sprite2D");
	_measure<Node3D>("Node3D");
	_measure<MeshInstance3D>("MeshInstance3D");
	_measure<Control>("Control");
}

TEST_CASE("[NodeMemory] Instantiate a 10-node scene x 1000") {
	Node *root = memnew(Node);
	for (int i = 0; i < 9; i++) {
		Node *child = memnew(Node);
		child->set_name("Child" + itos(i));
		root->add_child(child);
		child->set_owner(root);
	}
	Ref<PackedScene> scene;
	scene.instantiate();
	CHECK(scene->pack(root) == OK);
	memdelete(root);

	uint64_t mem_before = Memory::get_mem_usage();
	uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	LocalVector<Node *> inst;
	for (int i = 0; i < 1000; i++) {
		inst.push_back(scene->instantiate());
	}
	uint64_t t1 = OS::get_singleton()->get_ticks_usec();
	uint64_t mem_after = Memory::get_mem_usage();
	for (Node *n : inst) {
		memdelete(n);
	}
	uint64_t t2 = OS::get_singleton()->get_ticks_usec();
	print_line(vformat("[NodeMemory] PackedScene 10 nodes x1000: instantiate=%d us, free=%d us, heap/scene=%d B",
			(int)(t1 - t0), (int)(t2 - t1), (int)((mem_after - mem_before) / 1000)));
}

} // namespace TestNodeMemory
