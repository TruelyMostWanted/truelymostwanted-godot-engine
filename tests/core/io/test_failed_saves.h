/**************************************************************************/
/*  test_failed_saves.h                                                   */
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

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "tests/test_macros.h"
#include "tests/test_utils.h"

// Checks for everything that saves through `<path>.tmp`: a save that fails leaves the old file as it was (#2325).
namespace TestFailedSaves {

inline void store_text(const String &p_path, const String &p_text) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(file.is_valid());
	file->store_string(p_text);
}

// As bytes: a binary file is no valid text.
inline bool has_text(const String &p_path, const String &p_text) {
	return FileAccess::get_file_as_bytes(p_path) == p_text.to_utf8_buffer();
}

// `p_save(path)` saves something to the path and returns the error.
template <typename F>
void check_failed_save(const String &p_file, F p_save) {
	const String path = TestUtils::get_temp_path(p_file);
	const String temp = path + ".tmp";

	// A folder cannot be replaced by a file, on every platform.
	const String kept = path.path_join("kept.txt");
	REQUIRE(DirAccess::make_dir_recursive_absolute(path) == OK);
	store_text(kept, "old");
	ERR_PRINT_OFF;
	CHECK(p_save(path) != OK);
	ERR_PRINT_ON;
	CHECK(has_text(kept, "old"));
	CHECK_FALSE(FileAccess::exists(temp));
	DirAccess::remove_absolute(kept);
	DirAccess::remove_absolute(path);

#ifdef WINDOWS_ENABLED
	// Windows does not move a file that is open. DirAccess::rename() has deleted the old file by then.
	store_text(path, "old");
	store_text(temp, "");
	{
		const Ref<FileAccess> holder = FileAccess::open(temp, FileAccess::READ);
		REQUIRE(holder.is_valid());
		ERR_PRINT_OFF;
		CHECK(p_save(path) != OK);
		ERR_PRINT_ON;
		CHECK(FileAccess::exists(path));
		CHECK(has_text(path, "old"));
	}
	if (FileAccess::exists(temp)) { // Nobody can delete it while it is held.
		DirAccess::remove_absolute(temp);
	}
	DirAccess::remove_absolute(path);
#endif
}

// `p_open(path)` opens a writer that writes record by record, `p_record` is a record for it.
template <typename F>
void check_failed_writer(const String &p_file, const Variant &p_record, F p_open) {
	check_failed_save(p_file, [&](const String &p_path) {
		auto writer = p_open(p_path);
		writer->write_record(p_record);
		return writer->close();
	});

	const String path = TestUtils::get_temp_path(p_file);
	const String temp = path + ".tmp";
	store_text(path, "old");
	{
		// The size on the disk is not what was written, as when a full disk loses the last bytes.
		auto writer = p_open(path);
		CHECK(writer->write_record(p_record) == OK);
		{
			const Ref<FileAccess> other = FileAccess::open(temp, FileAccess::READ_WRITE);
			REQUIRE(other.is_valid());
			other->seek(100000);
			other->store_8(0);
		}
		CHECK(writer->close() == ERR_FILE_CANT_WRITE);
		CHECK(has_text(path, "old"));
		CHECK_FALSE(FileAccess::exists(temp));
	}
	{
		// close_temp() completes the temporary file and leaves the replace to the caller.
		auto writer = p_open(path);
		CHECK(writer->write_record(p_record) == OK);
		CHECK(writer->close_temp() == OK);
		CHECK(writer->close() == OK);
	}
	CHECK(has_text(path, "old"));
	CHECK(FileAccess::exists(temp));
	CHECK(FileAccess::replace_with_temp(temp, path) == OK);
	CHECK_FALSE(has_text(path, "old"));
	CHECK_FALSE(FileAccess::exists(temp));
	DirAccess::remove_absolute(path);
}

} // namespace TestFailedSaves
