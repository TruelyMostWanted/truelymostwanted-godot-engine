/**************************************************************************/
/*  interop_types.h                                                       */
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

#include "core/math/math_defs.h"

#ifdef __cplusplus
extern "C" {
#endif

// The values that the engine and C# hand to each other, with the same members as
// in glue/GodotSharp/GodotSharp/Core/NativeInterop/InteropStructs.cs and the math structs of C#.
//
// The members are only there for the calling convention, never read them: WebAssembly passes
// a struct with a single member as that member and every other struct by its address.
// So the number of members has to be the same on both sides. This counts for unions too:
// Array and Dictionary have a second member in C#, so they have one here.
// 64-bit members after or before smaller ones need `alignas(8)`: 32-bit Linux and Android on x86
// would align them to 4 bytes.
// The sizes are checked in glue/runtime_interop.cpp, with C++ in the build and with C# at the start.
//
// Origin: the layout goes back to https://github.com/godotengine/godot/pull/123842 by NoctemCat.

typedef struct {
	int32_t type;
	alignas(8) union {
		struct {
			uint64_t id;
			void *object;
		} object;
		real_t components[4];
		void *pointer;
	} data;
} godot_variant;

typedef struct {
	union {
		uint8_t address_helper;
		void *data;
	};
} godot_array;

typedef struct {
	union {
		uint8_t address_helper;
		void *data;
	};
} godot_dictionary;

typedef struct {
	void *data;
} godot_string;

typedef struct {
	void *data;
} godot_string_name;

typedef struct {
	void *data;
} godot_node_path;

typedef struct {
	uint64_t id;
} godot_rid;

typedef struct {
	void *write_proxy;
	void *data;
} godot_packed_array;

typedef struct {
	godot_string_name method;
	alignas(8) union {
		uint64_t object_id;
		void *custom;
	} target;
} godot_callable;

typedef struct {
	godot_string_name name;
	alignas(8) uint64_t object_id;
} godot_signal;

typedef struct {
	int64_t total_microseconds;
} godot_time_span;

typedef struct {
	alignas(8) int64_t unix_microseconds;
	uint8_t is_set;
} godot_date_time;

typedef struct {
	real_t x;
	real_t y;
} godot_vector2;

typedef struct {
	int32_t x;
	int32_t y;
} godot_vector2i;

typedef struct {
	godot_vector2 position;
	godot_vector2 size;
} godot_rect2;

typedef struct {
	godot_vector2i position;
	godot_vector2i size;
} godot_rect2i;

typedef struct {
	real_t x;
	real_t y;
	real_t z;
} godot_vector3;

typedef struct {
	int32_t x;
	int32_t y;
	int32_t z;
} godot_vector3i;

typedef struct {
	godot_vector2 x;
	godot_vector2 y;
	godot_vector2 origin;
} godot_transform2d;

typedef struct {
	real_t x;
	real_t y;
	real_t z;
	real_t w;
} godot_vector4;

typedef struct {
	int32_t x;
	int32_t y;
	int32_t z;
	int32_t w;
} godot_vector4i;

typedef struct {
	godot_vector3 normal;
	real_t d;
} godot_plane;

typedef struct {
	real_t x;
	real_t y;
	real_t z;
	real_t w;
} godot_quaternion;

typedef struct {
	godot_vector3 position;
	godot_vector3 size;
} godot_aabb;

typedef struct {
	godot_vector3 row0;
	godot_vector3 row1;
	godot_vector3 row2;
} godot_basis;

typedef struct {
	godot_basis basis;
	godot_vector3 origin;
} godot_transform3d;

typedef struct {
	godot_vector4 x;
	godot_vector4 y;
	godot_vector4 z;
	godot_vector4 w;
} godot_projection;

// Colors always use 32-bit floats, never real_t.
typedef struct {
	float r;
	float g;
	float b;
	float a;
} godot_color;

#ifdef __cplusplus
}
#endif
