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
#include "core/io/resource_format_binary.h"
#include "core/math/random_pcg.h"
#include "core/os/os.h"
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

// Measurement of #691, second table row (#689 gate): serialize a graph like #689 (root with random bytes, 10 000 built-in subresources)
// through the binary saver into a FileAccessBuffer on the calling thread. Script subresources cannot be built here, so this is a lower bound.
// Skipped in normal runs, start it with --no-skip and BENCH691_SIZES set (comma separated MiB list, e.g. 1,8,64).
// It routes pipe:// to the buffer and cannot restore that, so run this case alone.
class BenchBuffer : public FileAccessBuffer {
	GDSOFTCLASS(BenchBuffer, FileAccessBuffer);

public:
	static inline uint64_t last_length = 0;

	virtual Error open_internal(const String &p_path, int p_mode_flags) override { return open_custom(); }
	~BenchBuffer() { last_length = get_length(); }
};

static Ref<Resource> make_graph(int p_mib) {
	RandomPCG rng(691);
	PackedByteArray data;
	data.resize(p_mib * 1024 * 1024);
	uint8_t *w = data.ptrw();
	for (int64_t i = 0; i < data.size(); i++) {
		w[i] = uint8_t(rng.rand());
	}
	Array subs;
	for (int i = 0; i < 10000; i++) {
		Ref<Resource> sub;
		sub.instantiate();
		sub->set_meta("id", i);
		sub->set_meta("label", vformat("sub %d", i));
		subs.push_back(sub);
	}
	Ref<Resource> root;
	root.instantiate();
	root->set_meta("data", data);
	root->set_meta("subs", subs);
	return root;
}

TEST_CASE("[Bench691] Serialize into FileAccessBuffer on the calling thread" * doctest::skip()) {
	const String sizes = OS::get_singleton()->get_environment("BENCH691_SIZES");
	if (sizes.is_empty()) {
		return;
	}
	FileAccess::make_default<BenchBuffer>(FileAccess::ACCESS_PIPE);
	for (const String &size : sizes.split(",")) {
		const Ref<Resource> root = make_graph(size.to_int());
		Vector<uint64_t> times;
		for (int run = 0; run < 11; run++) {
			ResourceFormatSaverBinaryInstance saver;
			const uint64_t start = OS::get_singleton()->get_ticks_usec();
			const Error err = saver.save("pipe://bench_691.res", root, 0);
			const uint64_t took = OS::get_singleton()->get_ticks_usec() - start;
			CHECK(err == OK);
			if (run >= 2) {
				times.push_back(took);
			}
		}
		times.sort();
		print_line(vformat("BENCH691 %s MiB, %d bytes: median %.1f ms, worst %.1f ms (9 runs after 2 warm-up)", size, BenchBuffer::last_length, times[times.size() / 2] / 1000.0, times[times.size() - 1] / 1000.0));
	}
}

} // namespace TestFileAccessBuffer
