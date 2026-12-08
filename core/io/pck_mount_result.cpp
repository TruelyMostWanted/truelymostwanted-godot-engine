/**************************************************************************/
/*  pck_mount_result.cpp                                                  */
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

#include "pck_mount_result.h"

#include "core/object/class_db.h"

void PCKMountResult::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_path"), &PCKMountResult::get_path);
	ClassDB::bind_method(D_METHOD("get_file_count"), &PCKMountResult::get_file_count);
	ClassDB::bind_method(D_METHOD("get_added_files"), &PCKMountResult::get_added_files);
	ClassDB::bind_method(D_METHOD("get_replaced_files"), &PCKMountResult::get_replaced_files);
	ClassDB::bind_method(D_METHOD("get_removed_files"), &PCKMountResult::get_removed_files);
	ClassDB::bind_method(D_METHOD("get_restored_files"), &PCKMountResult::get_restored_files);
	ClassDB::bind_method(D_METHOD("get_replace_files"), &PCKMountResult::get_replace_files);
	ClassDB::bind_method(D_METHOD("get_offset"), &PCKMountResult::get_offset);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "path"), "", "get_path");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "file_count"), "", "get_file_count");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "added_files"), "", "get_added_files");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "replaced_files"), "", "get_replaced_files");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "removed_files"), "", "get_removed_files");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "restored_files"), "", "get_restored_files");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "replace_files"), "", "get_replace_files");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "offset"), "", "get_offset");
}
