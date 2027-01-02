/**************************************************************************/
/*  test_file_access.cpp                                                  */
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

TEST_FORCE_LINK(test_file_access)

#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/os/os.h"
#include "tests/test_utils.h"

namespace TestFileAccess {

// Restores the setting, also when a check stops the test case.
struct SpecificErrors {
	const bool before = is_specific_errors_enabled();
	SpecificErrors(bool p_enabled) { set_specific_errors_enabled(p_enabled); }
	~SpecificErrors() { set_specific_errors_enabled(before); }
};

TEST_CASE("[FileAccess] CSV read") {
	Ref<FileAccess> f = FileAccess::open(TestUtils::get_data_path("testdata.csv"), FileAccess::READ);
	REQUIRE(f.is_valid());

	Vector<String> header = f->get_csv_line(); // Default delimiter: ",".
	REQUIRE(header.size() == 4);

	Vector<String> row1 = f->get_csv_line(","); // Explicit delimiter, should be the same.
	REQUIRE(row1.size() == 4);
	CHECK(row1[0] == "GOOD_MORNING");
	CHECK(row1[1] == "Good Morning");
	CHECK(row1[2] == "Guten Morgen");
	CHECK(row1[3] == "Bonjour");

	Vector<String> row2 = f->get_csv_line();
	REQUIRE(row2.size() == 4);
	CHECK(row2[0] == "GOOD_EVENING");
	CHECK(row2[1] == "Good Evening");
	CHECK(row2[2].is_empty()); // Use case: not yet translated!
	// https://github.com/godotengine/godot/issues/44269
	CHECK_MESSAGE(row2[2] != "\"", "Should not parse empty string as a single double quote.");
	CHECK(row2[3] == "\"\""); // Intentionally testing only escaped double quotes.

	Vector<String> row3 = f->get_csv_line();
	REQUIRE(row3.size() == 6);
	CHECK(row3[0] == "Without quotes");
	CHECK(row3[1] == "With, comma");
	CHECK(row3[2] == "With \"inner\" quotes");
	CHECK(row3[3] == "With \"inner\", quotes\",\" and comma");
	CHECK(row3[4] == "With \"inner\nsplit\" quotes and\nline breaks");
	CHECK(row3[5] == "With \\nnewline chars"); // Escaped, not an actual newline.

	Vector<String> row4 = f->get_csv_line("~"); // Custom delimiter, makes inline commas easier.
	REQUIRE(row4.size() == 3);
	CHECK(row4[0] == "Some other");
	CHECK(row4[1] == "delimiter");
	CHECK(row4[2] == "should still work, shouldn't it?");

	Vector<String> row5 = f->get_csv_line("\t"); // Tab separated variables.
	REQUIRE(row5.size() == 3);
	CHECK(row5[0] == "What about");
	CHECK(row5[1] == "tab separated");
	CHECK(row5[2] == "lines, good?");
}

TEST_CASE("[FileAccess] Get as UTF-8 String") {
	SUBCASE("Newline == \\n (Unix)") {
		Ref<FileAccess> f_lf = FileAccess::open(TestUtils::get_data_path("line_endings_lf.test.txt"), FileAccess::READ);
		REQUIRE(f_lf.is_valid());
		String s_lf = f_lf->get_as_utf8_string();
		CHECK(s_lf == "Hello darkness\nMy old friend\nI've come to talk\nWith you again\n");
		f_lf->seek(0);
		CHECK(f_lf->get_line() == "Hello darkness");
		CHECK(f_lf->get_line() == "My old friend");
		CHECK(f_lf->get_line() == "I've come to talk");
		CHECK(f_lf->get_line() == "With you again");
		CHECK(f_lf->get_error() == Error::OK);
	}

	SUBCASE("Newline == \\r\\n (Windows)") {
		Ref<FileAccess> f_crlf = FileAccess::open(TestUtils::get_data_path("line_endings_crlf.test.txt"), FileAccess::READ);
		REQUIRE(f_crlf.is_valid());
		String s_crlf = f_crlf->get_as_utf8_string();
		CHECK(s_crlf == "Hello darkness\r\nMy old friend\r\nI've come to talk\r\nWith you again\r\n");
		f_crlf->seek(0);
		CHECK(f_crlf->get_line() == "Hello darkness");
		CHECK(f_crlf->get_line() == "My old friend");
		CHECK(f_crlf->get_line() == "I've come to talk");
		CHECK(f_crlf->get_line() == "With you again");
		CHECK(f_crlf->get_error() == Error::OK);
	}

	SUBCASE("Newline == \\r (Legacy macOS)") {
		Ref<FileAccess> f_cr = FileAccess::open(TestUtils::get_data_path("line_endings_cr.test.txt"), FileAccess::READ);
		REQUIRE(f_cr.is_valid());
		String s_cr = f_cr->get_as_utf8_string();
		CHECK(s_cr == "Hello darkness\rMy old friend\rI've come to talk\rWith you again\r");
		f_cr->seek(0);
		CHECK(f_cr->get_line() == "Hello darkness");
		CHECK(f_cr->get_line() == "My old friend");
		CHECK(f_cr->get_line() == "I've come to talk");
		CHECK(f_cr->get_line() == "With you again");
		CHECK(f_cr->get_error() == Error::OK);
	}

	SUBCASE("Newline == Mixed") {
		Ref<FileAccess> f_mix = FileAccess::open(TestUtils::get_data_path("line_endings_mixed.test.txt"), FileAccess::READ);
		REQUIRE(f_mix.is_valid());
		String s_mix = f_mix->get_as_utf8_string();
		CHECK(s_mix == "Hello darkness\nMy old friend\r\nI've come to talk\rWith you again");
		f_mix->seek(0);
		CHECK(f_mix->get_line() == "Hello darkness");
		CHECK(f_mix->get_line() == "My old friend");
		CHECK(f_mix->get_line() == "I've come to talk");
		CHECK(f_mix->get_line() == "With you again");
		CHECK(f_mix->get_error() == Error::ERR_FILE_EOF); // Not a bug; the file lacks a final newline.
	}
}

TEST_CASE("[FileAccess] Get/Store floating point values") {
	// BigEndian Hex: 0x40490E56
	// LittleEndian Hex: 0x560E4940
	float value = 3.1415f;

	SUBCASE("Little Endian") {
		const String file_path = TestUtils::get_data_path("floating_point_little_endian.bin");
		const String file_path_new = TestUtils::get_data_path("floating_point_little_endian_new.bin");

		Ref<FileAccess> f = FileAccess::open(file_path, FileAccess::READ);
		REQUIRE(f.is_valid());
		CHECK_EQ(f->get_float(), value);

		Ref<FileAccess> fw = FileAccess::open(file_path_new, FileAccess::WRITE);
		REQUIRE(fw.is_valid());
		fw->store_float(value);
		fw->close();

		CHECK_EQ(FileAccess::get_sha256(file_path_new), FileAccess::get_sha256(file_path));

		DirAccess::remove_file_or_error(file_path_new);
	}

	SUBCASE("Big Endian") {
		const String file_path = TestUtils::get_data_path("floating_point_big_endian.bin");
		const String file_path_new = TestUtils::get_data_path("floating_point_big_endian_new.bin");

		Ref<FileAccess> f = FileAccess::open(file_path, FileAccess::READ);
		REQUIRE(f.is_valid());
		f->set_big_endian(true);
		CHECK_EQ(f->get_float(), value);

		Ref<FileAccess> fw = FileAccess::open(file_path_new, FileAccess::WRITE);
		REQUIRE(fw.is_valid());
		fw->set_big_endian(true);
		fw->store_float(value);
		fw->close();

		CHECK_EQ(FileAccess::get_sha256(file_path_new), FileAccess::get_sha256(file_path));

		DirAccess::remove_file_or_error(file_path_new);
	}
}

TEST_CASE("[FileAccess] Get/Store floating point half precision values") {
	// IEEE 754 half-precision binary floating-point format:
	// sign exponent (5 bits)    fraction (10 bits)
	//  0        01101               0101010101
	// BigEndian Hex: 0x3555
	// LittleEndian Hex: 0x5535
	float value = 0.33325195f;

	SUBCASE("Little Endian") {
		const String file_path = TestUtils::get_data_path("half_precision_floating_point_little_endian.bin");
		const String file_path_new = TestUtils::get_data_path("half_precision_floating_point_little_endian_new.bin");

		Ref<FileAccess> f = FileAccess::open(file_path, FileAccess::READ);
		REQUIRE(f.is_valid());
		CHECK_EQ(f->get_half(), value);

		Ref<FileAccess> fw = FileAccess::open(file_path_new, FileAccess::WRITE);
		REQUIRE(fw.is_valid());
		fw->store_half(value);
		fw->close();

		CHECK_EQ(FileAccess::get_sha256(file_path_new), FileAccess::get_sha256(file_path));

		DirAccess::remove_file_or_error(file_path_new);
	}

	SUBCASE("Big Endian") {
		const String file_path = TestUtils::get_data_path("half_precision_floating_point_big_endian.bin");
		const String file_path_new = TestUtils::get_data_path("half_precision_floating_point_big_endian_new.bin");

		Ref<FileAccess> f = FileAccess::open(file_path, FileAccess::READ);
		REQUIRE(f.is_valid());
		f->set_big_endian(true);
		CHECK_EQ(f->get_half(), value);

		Ref<FileAccess> fw = FileAccess::open(file_path_new, FileAccess::WRITE);
		REQUIRE(fw.is_valid());
		fw->set_big_endian(true);
		fw->store_half(value);
		fw->close();

		CHECK_EQ(FileAccess::get_sha256(file_path_new), FileAccess::get_sha256(file_path));

		DirAccess::remove_file_or_error(file_path_new);
	}

	SUBCASE("4096 bytes fastlz compressed") {
		const String file_path = TestUtils::get_data_path("exactly_4096_bytes_fastlz.bin");

		Ref<FileAccess> f = FileAccess::open_compressed(file_path, FileAccess::READ, FileAccess::COMPRESSION_FASTLZ);
		const Vector<uint8_t> full_data = f->get_buffer(4096 * 2);
		CHECK(full_data.size() == 4096);
		CHECK(f->eof_reached());

		// Data should be empty.
		PackedByteArray reference;
		reference.resize_initialized(4096);
		CHECK(reference == full_data);

		f->seek(0);
		const Vector<uint8_t> partial_data = f->get_buffer(4095);
		CHECK(partial_data.size() == 4095);
		CHECK(!f->eof_reached());

		reference.resize_initialized(4095);
		CHECK(reference == partial_data);
	}
}

TEST_CASE("[FileAccess] Cursor positioning") {
	Ref<FileAccess> f = FileAccess::open(TestUtils::get_data_path("line_endings_lf.test.txt"), FileAccess::READ);
	REQUIRE(f.is_valid());

	String full = f->get_as_utf8_string();
	int64_t len = full.length();

	SUBCASE("Initial position is zero") {
		f->seek(0);
		CHECK(f->get_position() == 0);
	}

	SUBCASE("seek() moves cursor to absolute position") {
		f->seek(5);
		CHECK(f->get_position() == 5);
	}

	SUBCASE("seek() moves cursor beyond file size") {
		f->seek(len + 10);
		CHECK(f->get_position() == len + 10);
	}

	SUBCASE("seek_end() moves cursor to end of file") {
		f->seek_end(0);
		CHECK(f->get_position() == len);
	}

	SUBCASE("seek_end() with positive offset") {
		f->seek_end(1);
		CHECK(f->get_position() == len + 1);
	}

	SUBCASE("seek_end() with negative offset") {
		f->seek_end(-1);
		CHECK(f->get_position() == len - 1);

		char last_char = full[full.length() - 1];
		CHECK(f->get_8() == last_char);
	}

	SUBCASE("seek_end() beyond file size") {
		f->seek(5);
		f->seek_end(-len - 10); // seeking to a position below 0; ignored.
		CHECK(f->get_position() == 5);
	}
}

static Error get_open_error(const String &p_path, FileAccess::ModeFlags p_mode) {
	Error err = OK;
	FileAccess::open(p_path, p_mode, &err);
	return err;
}

// Restores the safe save, also when a check stops the test case.
struct BackupSave {
	const bool before = FileAccess::is_backup_save_enabled();
	BackupSave(bool p_enabled) { FileAccess::set_backup_save(p_enabled); }
	~BackupSave() { FileAccess::set_backup_save(before); }
};

TEST_CASE("[FileAccess] Opening a folder names the cause") {
	const String folder = TestUtils::get_temp_path("file_access_folder");
	REQUIRE(DirAccess::make_dir_recursive_absolute(folder) == OK);

	for (const FileAccess::ModeFlags mode : { FileAccess::READ, FileAccess::WRITE, FileAccess::READ_WRITE }) {
		{
			SpecificErrors specific_errors(true);
			CHECK(get_open_error(folder, mode) == ERR_FILE_IS_DIRECTORY);
		}
		SpecificErrors specific_errors(false);
		CHECK(get_open_error(folder, mode) == ERR_FILE_CANT_OPEN);
	}

	// Unchanged by the setting.
	for (const bool enabled : { true, false }) {
		SpecificErrors specific_errors(enabled);
		CHECK(get_open_error(folder.path_join("missing.txt"), FileAccess::READ) == ERR_FILE_NOT_FOUND);
	}
	DirAccess::remove_absolute(folder);
}

TEST_CASE("[FileAccess] Opening a file without permission names the cause") {
	const String path = TestUtils::get_temp_path("file_access_read_only.txt");
	REQUIRE(get_open_error(path, FileAccess::WRITE) == OK);
#ifdef WINDOWS_ENABLED
	REQUIRE(FileAccess::set_read_only_attribute(path, true) == OK);
#else
	REQUIRE(FileAccess::set_unix_permissions(path, FileAccess::UNIX_READ_OWNER) == OK);
#endif

	if (get_open_error(path, FileAccess::READ_WRITE) == OK) {
		MESSAGE("Skipped: this user may write to every file.");
	} else {
		{
			SpecificErrors specific_errors(true);
			CHECK(get_open_error(path, FileAccess::READ_WRITE) == ERR_FILE_NO_PERMISSION);
		}
		SpecificErrors specific_errors(false);
		CHECK(get_open_error(path, FileAccess::READ_WRITE) == ERR_FILE_CANT_OPEN);
	}

#ifdef WINDOWS_ENABLED
	FileAccess::set_read_only_attribute(path, false);
#endif
	DirAccess::remove_absolute(path);
}

#ifdef WINDOWS_ENABLED
TEST_CASE("[FileAccess] Opening a file in use names the cause") {
	const String path = TestUtils::get_temp_path("file_access_in_use.txt");
	REQUIRE(get_open_error(path, FileAccess::WRITE) == OK);
	{
		Ref<FileAccess> holder;
		{
			BackupSave backup_save(true); // Opens for this handle alone.
			holder = FileAccess::open(path, FileAccess::READ_WRITE);
		}
		REQUIRE(holder.is_valid());

		BackupSave backup_save(false);
		for (const FileAccess::ModeFlags mode : { FileAccess::READ, FileAccess::WRITE }) {
			{
				SpecificErrors specific_errors(true);
				CHECK(get_open_error(path, mode) == ERR_FILE_ALREADY_IN_USE);
			}
			SpecificErrors specific_errors(false);
			CHECK(get_open_error(path, mode) == ERR_FILE_CANT_OPEN);
		}
	}
	DirAccess::remove_absolute(path);
}
#endif // WINDOWS_ENABLED

TEST_CASE("[FileAccess] flush() without a failure keeps the error") {
	const String path = TestUtils::get_temp_path("file_access_flush.txt");
	for (const bool enabled : { true, false }) {
		SpecificErrors specific_errors(enabled);
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE_READ);
		REQUIRE(f.is_valid());
		CHECK(f->store_string("text"));
		f->flush();
		CHECK(f->get_error() == OK);
		f->get_8();
		CHECK(f->get_error() == ERR_FILE_EOF);
		f->flush();
		CHECK(f->get_error() == ERR_FILE_EOF);
	}
	DirAccess::remove_absolute(path);
}

// Needs a folder on a volume with less than 4 MiB of free space in the environment variable GODOT_TEST_FULL_DISK.
TEST_CASE("[FileAccess] A full disk names the cause") {
	const String folder = OS::get_singleton()->get_environment("GODOT_TEST_FULL_DISK");
	if (folder.is_empty()) {
		MESSAGE("Skipped: GODOT_TEST_FULL_DISK is not set.");
		return;
	}
	const String path = folder.path_join("full_disk.bin");
	PackedByteArray data;
	data.resize_initialized(8 * 1024 * 1024);

	SUBCASE("One large write") {
		for (const bool enabled : { true, false }) {
			SpecificErrors specific_errors(enabled);
			const Error expected = enabled ? ERR_FILE_DISK_FULL : ERR_FILE_CANT_WRITE;
			Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(f.is_valid());
			f->store_buffer(data);
			f->flush();
			CHECK(f->get_error() == expected);
			f->store_8(1);
			f->flush();
			CHECK(f->get_error() == expected);
		}
	}

	SUBCASE("Small writes that only a seek sends to the disk") {
		SpecificErrors specific_errors(true);
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		for (int i = 0; i < 8192 && f->get_error() == OK; i++) {
			f->store_buffer(data.ptr(), 1024);
			f->seek_end();
		}
		CHECK(f->get_error() == ERR_FILE_DISK_FULL);
		f->store_8(1);
		f->seek(0);
		f->flush();
		CHECK(f->get_error() == ERR_FILE_DISK_FULL);
	}

	SUBCASE("Save a resource") {
		Ref<Resource> resource;
		resource.instantiate();
		resource->set_meta("data", data);
		for (const String extension : { "tres", "res" }) {
			const String resource_path = folder.path_join("full_disk." + extension);
			{
				SpecificErrors specific_errors(true);
				CHECK(ResourceSaver::save(resource, resource_path) == ERR_FILE_DISK_FULL);
			}
			{
				SpecificErrors specific_errors(false);
				CHECK(ResourceSaver::save(resource, resource_path) == ERR_CANT_CREATE);
			}
			DirAccess::remove_absolute(resource_path);
		}
	}

	SUBCASE("Save a small ConfigFile that stays in the buffer") {
		{
			SpecificErrors specific_errors(true);
			Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(f.is_valid());
			for (int i = 0; i < 8192 && f->get_error() == OK; i++) {
				f->store_buffer(data.ptr(), 1024);
				f->flush();
			}
			REQUIRE(f->get_error() == ERR_FILE_DISK_FULL);
		}
		ConfigFile config;
		config.set_value("player", "name", String("a").repeat(2000));
		const String config_path = folder.path_join("full_disk.cfg");
		for (const bool enabled : { true, false }) {
			SpecificErrors specific_errors(enabled);
			const Error expected = enabled ? ERR_FILE_DISK_FULL : ERR_FILE_CANT_WRITE;
			CHECK(config.save(config_path) == expected);
			CHECK(config.save_encrypted_pass(config_path, "password") == expected);
		}
		DirAccess::remove_absolute(config_path);
	}

	if (FileAccess::exists(path)) {
		DirAccess::remove_absolute(path);
	}
}

TEST_CASE("[FileAccess] A temporary file with a wrong size is removed and never replaces the target") {
	const String path = TestUtils::get_temp_path("close_temp.txt");
	const String temp = path + ".tmp";
	for (const int written : { 3, 4, 5 }) {
		CAPTURE(written);
		Ref<FileAccess> f = FileAccess::open(temp, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("text");
		CHECK(FileAccess::close_temp(f, temp, written) == (written == 4 ? OK : ERR_FILE_CANT_WRITE));
		CHECK(f.is_null());
		CHECK(FileAccess::exists(temp) == (written == 4));
	}
	DirAccess::remove_absolute(temp);
}

TEST_CASE("[FileAccess] A temporary file that is the last copy survives a next save that fails") {
	const String path = TestUtils::get_temp_path("open_temp.txt");
	// What a failed move on Windows can leave: only the temporary file. An empty one is no copy.
	for (const String &left : { String("old"), String() }) {
		CAPTURE(left);
		{
			Ref<FileAccess> f = FileAccess::open(path + ".tmp", FileAccess::WRITE);
			REQUIRE(f.is_valid());
			f->store_string(left);
		}
		String temp;
		Error error = FAILED;
		Ref<FileAccess> f = FileAccess::open_temp(path, temp, error);
		REQUIRE(f.is_valid());
		CHECK(error == OK);
		CHECK(temp == path + ".tmp");
		f->store_string("new");
		CHECK(FileAccess::close_temp(f, temp, 100) == ERR_FILE_CANT_WRITE); // As with a full disk.
		CHECK_FALSE(FileAccess::exists(temp));
		CHECK(FileAccess::exists(path) == !left.is_empty());
		if (!left.is_empty()) {
			CHECK(FileAccess::get_file_as_string(path) == left);
			DirAccess::remove_absolute(path);
		}
	}
}

} // namespace TestFileAccess
