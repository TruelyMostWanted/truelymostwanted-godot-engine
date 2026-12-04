/**************************************************************************/
/*  test_file_access_buffer.cpp                                           */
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

TEST_FORCE_LINK(test_file_access_buffer)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/file_access_buffer.h"
#include "tests/test_utils.h"

namespace TestFileAccessBuffer {

static Vector<uint8_t> make_bytes(int p_size, uint8_t p_seed) {
	Vector<uint8_t> bytes;
	bytes.resize(p_size);
	for (int i = 0; i < p_size; i++) {
		bytes.write[i] = uint8_t(i * 31 + p_seed);
	}
	return bytes;
}

static void write_bytes(const String &p_path, const Vector<uint8_t> &p_bytes) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_buffer(p_bytes);
}

static String make_root(const String &p_name) {
	const String root = TestUtils::get_temp_path(p_name);
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da->dir_exists(root)) {
		da->change_dir(root);
		da->erase_contents_recursive();
	}
	REQUIRE(da->make_dir_recursive(root) == OK);
	return root;
}

static void remove_root(const String &p_root) {
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da->change_dir(p_root) == OK) {
		da->erase_contents_recursive();
		da->change_dir("..");
		da->remove(p_root);
	}
}

TEST_CASE("[FileAccessBuffer] Bytes written past the start size read back equal") {
	Ref<FileAccessBuffer> buffer;
	buffer.instantiate();
	const Vector<uint8_t> start = make_bytes(4, 1);
	REQUIRE(buffer->open_custom(start) == OK);
	CHECK(buffer->is_open());
	CHECK(buffer->get_length() == 4);

	const Vector<uint8_t> tail = make_bytes(100000, 7);
	buffer->seek_end(0);
	CHECK(buffer->store_buffer(tail.ptr(), tail.size()));
	CHECK(buffer->get_length() == 100004);
	CHECK(buffer->get_position() == 100004);

	// A write that starts inside and ends past the end overwrites, then grows.
	buffer->seek(100000);
	buffer->store_64(0x0102030405060708);
	CHECK(buffer->get_length() == 100008);

	buffer->seek(0);
	Vector<uint8_t> read;
	read.resize(100000);
	CHECK(buffer->get_buffer(read.ptrw(), 4) == 4);
	CHECK(read[0] == start[0]);
	CHECK(read[3] == start[3]);
	CHECK(buffer->get_buffer(read.ptrw(), 99996) == 99996);
	CHECK(memcmp(read.ptr(), tail.ptr(), 99996) == 0);
	CHECK(buffer->get_64() == 0x0102030405060708);
	CHECK(buffer->eof_reached());

	// The start bytes passed in are not changed by the writes.
	CHECK(start == make_bytes(4, 1));

	// close() keeps the bytes for the caller.
	buffer->close();
	CHECK_FALSE(buffer->is_open());
	CHECK(buffer->get_data().size() == 100008);
	CHECK(buffer->get_data()[4] == tail[0]);
}

TEST_CASE("[FileAccessBuffer] Resize and reserve") {
	Ref<FileAccessBuffer> buffer;
	buffer.instantiate();
	REQUIRE(buffer->open_custom() == OK);
	CHECK(buffer->get_length() == 0);
	CHECK(buffer->reserve(1024) == OK);
	CHECK(buffer->get_length() == 0);

	buffer->store_32(42);
	CHECK(buffer->resize(64) == OK);
	CHECK(buffer->get_length() == 64);
	// A grow fills with zeros, like a file.
	bool zeros = true;
	for (int i = 4; i < 64; i++) {
		zeros = zeros && buffer->get_data()[i] == 0;
	}
	CHECK(zeros);
	buffer->seek_end(0);
	CHECK(buffer->resize(2) == OK);
	CHECK(buffer->get_length() == 2);
	CHECK(buffer->get_position() == 2);
}

TEST_CASE("[DirAccess] replace_file with and without a target") {
	const String root = make_root("replace_file_ok");
	const String temp = root.path_join("world.res.tmp");
	const String target = root.path_join("world.res");
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);

	SUBCASE("Without a target") {
		const Vector<uint8_t> bytes = make_bytes(256, 3);
		write_bytes(temp, bytes);
		CHECK(da->replace_file(temp, target) == OK);
		CHECK(FileAccess::get_file_as_bytes(target) == bytes);
		CHECK_FALSE(FileAccess::exists(temp));
	}

	SUBCASE("With a target") {
		write_bytes(target, make_bytes(512, 5));
		const Vector<uint8_t> bytes = make_bytes(256, 9);
		write_bytes(temp, bytes);
		CHECK(da->replace_file(temp, target) == OK);
		CHECK(FileAccess::get_file_as_bytes(target) == bytes);
		CHECK_FALSE(FileAccess::exists(temp));
	}

	remove_root(root);
}

TEST_CASE("[DirAccess] A failed replace_file keeps the temp file and the target") {
	const String root = make_root("replace_file_fail");
	const String temp = root.path_join("world.res.tmp");
	const String target = root.path_join("world.res");
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	const Vector<uint8_t> bytes = make_bytes(256, 11);

	SUBCASE("Missing temp file") {
		write_bytes(target, bytes);
		CHECK(da->replace_file(temp, target) != OK);
		CHECK(FileAccess::get_file_as_bytes(target) == bytes);
	}

	SUBCASE("Target is a non-empty directory") {
		REQUIRE(da->make_dir(target) == OK);
		write_bytes(target.path_join("inside.bin"), bytes);
		write_bytes(temp, bytes);
		CHECK(da->replace_file(temp, target) != OK);
		CHECK(FileAccess::get_file_as_bytes(temp) == bytes);
		CHECK(da->dir_exists(target));
		CHECK(FileAccess::get_file_as_bytes(target.path_join("inside.bin")) == bytes);
	}

#ifdef WINDOWS_ENABLED
	SUBCASE("Target held open without delete sharing") {
		const Vector<uint8_t> old_bytes = make_bytes(512, 13);
		write_bytes(target, old_bytes);
		write_bytes(temp, bytes);
		{
			// FileAccessWindows opens with _SH_DENYNO, which leaves out FILE_SHARE_DELETE.
			Ref<FileAccess> holder = FileAccess::open(target, FileAccess::READ);
			REQUIRE(holder.is_valid());
			CHECK(da->replace_file(temp, target) == ERR_FILE_CANT_WRITE);
		}
		CHECK(FileAccess::get_file_as_bytes(temp) == bytes);
		CHECK(FileAccess::get_file_as_bytes(target) == old_bytes);
	}
#endif

	remove_root(root);
}

} // namespace TestFileAccessBuffer
