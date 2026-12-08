/**************************************************************************/
/*  pck_mount_result.h                                                    */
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

#include "core/object/ref_counted.h"
#include "core/variant/variant.h"

// The result of mounting or unmounting a pack, sent with `PCKPackageServer.pack_mounted` and `pack_unmounted`.
// Read-only after creation. The lists come from `PackedData` while the pack is read.
class PCKMountResult : public RefCounted {
	GDCLASS(PCKMountResult, RefCounted);

	friend class PCKPackageServer;

	String path;
	int file_count = 0;
	PackedStringArray added_files;
	PackedStringArray replaced_files;
	PackedStringArray removed_files;
	PackedStringArray restored_files;
	bool replace_files = false;
	uint64_t offset = 0;

protected:
	static void _bind_methods();

public:
	String get_path() const { return path; }
	int get_file_count() const { return file_count; }
	PackedStringArray get_added_files() const { return added_files; }
	PackedStringArray get_replaced_files() const { return replaced_files; }
	PackedStringArray get_removed_files() const { return removed_files; }
	PackedStringArray get_restored_files() const { return restored_files; }
	bool get_replace_files() const { return replace_files; }
	int64_t get_offset() const { return offset; }
};
