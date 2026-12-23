/**************************************************************************/
/*  test_clip_writer_gif.cpp                                              */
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

TEST_FORCE_LINK(test_clip_writer_gif)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "servers/movie_writer/clip_writer_gif.h"
#include "tests/test_utils.h"

namespace TestClipWriterGIF {

struct GIFPicture {
	int delay = 0; // In 0.01 s.
	Rect2i rect;
	int color_count = 0; // Size of its own color table.
	Vector<uint8_t> pixels; // RGB8, only the changed part.
};

struct GIFContent {
	bool valid = false; // Everything up to the last byte was understood.
	Size2i size;
	int repeat_count = -1; // -1 = no loop block, 0 = forever.
	LocalVector<GIFPicture> pictures;
};

// Reads the bits of `p_data` as the GIF89a text describes them. Returns an empty list on an error.
static Vector<uint8_t> decode_indices(const Vector<uint8_t> &p_data, int p_min_bits) {
	const int clear_code = 1 << p_min_bits;
	LocalVector<Vector<uint8_t>> rows;
	const auto reset = [&]() {
		rows.clear();
		for (int i = 0; i < clear_code + 2; i++) {
			rows.push_back(i < clear_code ? Vector<uint8_t>({ uint8_t(i) }) : Vector<uint8_t>());
		}
	};
	reset();

	Vector<uint8_t> result;
	Vector<uint8_t> before;
	int code_bits = p_min_bits + 1;
	int64_t bit = 0;
	while (bit + code_bits <= p_data.size() * 8) {
		int code = 0;
		for (int i = 0; i < code_bits; i++, bit++) {
			code |= ((p_data[bit / 8] >> (bit % 8)) & 1) << i;
		}
		if (code == clear_code) {
			reset();
			before.clear();
			code_bits = p_min_bits + 1;
			continue;
		}
		if (code == clear_code + 1) {
			return result;
		}
		Vector<uint8_t> row;
		if (code < int(rows.size())) {
			row = rows[code];
		} else if (code == int(rows.size()) && !before.is_empty()) {
			row = before;
			row.push_back(before[0]);
		} else {
			return Vector<uint8_t>();
		}
		result.append_array(row);
		if (!before.is_empty() && rows.size() < 4096) {
			before.push_back(row[0]);
			rows.push_back(before);
			if (int(rows.size()) == (1 << code_bits) && code_bits < 12) {
				code_bits++;
			}
		}
		before = row;
	}
	return Vector<uint8_t>(); // No end code.
}

static GIFContent read_gif(const String &p_path) {
	GIFContent content;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
	if (f.is_null() || f->get_buffer(6) != String("GIF89a").to_ascii_buffer()) {
		return content;
	}
	content.size.width = f->get_16();
	content.size.height = f->get_16();
	if (f->get_8() & 0x80) {
		return content; // Common colors are not expected.
	}
	f->get_16();

	int delay = 0;
	while (!f->eof_reached()) {
		const int kind = f->get_8();
		if (kind == 0x3B) {
			content.valid = f->get_position() == f->get_length();
			return content;
		}
		if (kind == 0x21) {
			const int label = f->get_8();
			Vector<uint8_t> data;
			for (int length = f->get_8(); length > 0 && !f->eof_reached(); length = f->get_8()) {
				data.append_array(f->get_buffer(length));
			}
			if (label == 0xF9 && data.size() == 4) {
				delay = data[1] | data[2] << 8;
			} else if (label == 0xFF && data.size() == 14 && data.slice(0, 11) == String("NETSCAPE2.0").to_ascii_buffer() && data[11] == 1) {
				content.repeat_count = data[12] | data[13] << 8;
			}
			continue;
		}
		if (kind != 0x2C) {
			return content;
		}
		GIFPicture picture;
		picture.delay = delay;
		picture.rect.position.x = f->get_16();
		picture.rect.position.y = f->get_16();
		picture.rect.size.width = f->get_16();
		picture.rect.size.height = f->get_16();
		const int flags = f->get_8();
		if (!(flags & 0x80)) {
			return content;
		}
		picture.color_count = 2 << (flags & 7);
		const Vector<uint8_t> palette = f->get_buffer(picture.color_count * 3);
		const int min_bits = f->get_8();
		Vector<uint8_t> data;
		for (int length = f->get_8(); length > 0 && !f->eof_reached(); length = f->get_8()) {
			data.append_array(f->get_buffer(length));
		}
		const Vector<uint8_t> indices = decode_indices(data, min_bits);
		if (indices.size() != picture.rect.get_area()) {
			return content;
		}
		for (const uint8_t index : indices) {
			if (index >= picture.color_count) {
				return content;
			}
			picture.pixels.append_array(palette.slice(index * 3, index * 3 + 3));
		}
		content.pictures.push_back(picture);
	}
	return content;
}

static Ref<Image> make_image(const Size2i &p_size, const Color &p_color) {
	Ref<Image> image = Image::create_empty(p_size.width, p_size.height, false, Image::FORMAT_RGBA8);
	image->fill(p_color);
	return image;
}

// Every picture has another color, so none is left out because nothing changed.
static Ref<Image> make_numbered_image(int p_number) {
	return make_image(Size2i(4, 4), Color::from_rgba8(p_number % 256, p_number / 256, 0));
}

static ClipWriter::Settings make_settings(const Size2i &p_size) {
	ClipWriter::Settings settings;
	settings.size = p_size;
	return settings;
}

// An empty path, also after a run that was stopped.
static String get_clean_path(const String &p_name) {
	const String path = TestUtils::get_temp_path(p_name);
	for (const String &file : { path, path + ".part" }) {
		if (FileAccess::exists(file)) {
			DirAccess::remove_absolute(file);
		}
	}
	return path;
}

static void write_text(const String &p_path, const String &p_text) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

// A disk that is full from the second picture on.
class ClipWriterFullDisk : public ClipWriter {
	int count = 0;

protected:
	virtual Error write_begin() override { return OK; }
	virtual Error write_picture(const ClipPicture &p_picture) override { return ++count == 2 ? ERR_FILE_CANT_WRITE : OK; }
	virtual Error write_end(uint64_t p_end_usec) override { return OK; }
};

TEST_CASE("[ClipRecording][ClipWriter] The GIF format is in the list of writers") {
	CHECK(ClipWriter::has_format(ClipWriter::FORMAT_GIF));
	CHECK(ClipWriter::get_format_extension(ClipWriter::FORMAT_GIF) == "gif");
	CHECK(ClipWriter::find_format_for_file("user://Clip.GIF") == ClipWriter::FORMAT_GIF);
	CHECK(ClipWriter::find_format_for_file("user://clip.txt") == ClipWriter::FORMAT_MAX);

	ClipWriter *writer = ClipWriter::create(ClipWriter::FORMAT_GIF);
	REQUIRE(writer != nullptr);
	CHECK_FALSE(writer->is_open());
	memdelete(writer);
}

TEST_CASE("[ClipRecording][ClipWriterGIF] REQ-5: a GIF moves and repeats forever") {
	const String path = get_clean_path("clip_moves.gif");
	const Size2i size(20, 10);
	Ref<Image> first = make_image(size, Color::from_rgba8(10, 20, 30));
	Ref<Image> second = make_image(size, Color::from_rgba8(10, 20, 30));
	second->fill_rect(Rect2i(3, 2, 5, 4), Color::from_rgba8(200, 100, 50));

	ClipWriterGIF writer;
	REQUIRE(writer.open(path, make_settings(size)) == OK);
	CHECK(writer.add_picture({ first, 0 }) == OK);
	CHECK(writer.add_picture({ second, 100000 }) == OK);
	CHECK(writer.add_picture({ second, 200000 }) == OK); // Nothing changed.
	CHECK(writer.close(300000) == OK);

	const GIFContent gif = read_gif(path);
	CHECK(gif.valid);
	CHECK(gif.size == size);
	CHECK(gif.repeat_count == 0);
	REQUIRE(gif.pictures.size() == 2);
	CHECK(gif.pictures[0].rect == Rect2i(Point2i(), size));
	CHECK(gif.pictures[0].delay == 10);
	CHECK(gif.pictures[0].pixels.slice(0, 3) == Vector<uint8_t>({ 10, 20, 30 }));
	CHECK_MESSAGE(gif.pictures[1].rect == Rect2i(3, 2, 5, 4), "Only the changed part is stored.");
	CHECK(gif.pictures[1].delay == 20);
	CHECK(gif.pictures[1].pixels.slice(0, 3) == Vector<uint8_t>({ 200, 100, 50 }));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[ClipRecording][ClipWriterGIF] REQ-5: at most 256 colors per picture, up to 256 are exact") {
	const String path = get_clean_path("clip_colors.gif");
	const Size2i size(128, 128);
	Ref<Image> exact = Image::create_empty(size.width, size.height, false, Image::FORMAT_RGB8);
	Ref<Image> many = Image::create_empty(size.width, size.height, false, Image::FORMAT_RGB8);
	uint32_t noise = 1;
	for (int y = 0; y < size.height; y++) {
		for (int x = 0; x < size.width; x++) {
			// Without repeating rows, so the table of the compression gets full several times.
			noise = noise * 1664525 + 1013904223;
			const int value = noise >> 24;
			exact->set_pixel(x, y, Color::from_rgba8(value, 255 - value, value / 2));
			many->set_pixel(x, y, Color::from_rgba8(x * 2, y * 2, 128));
		}
	}

	ClipWriterGIF writer;
	REQUIRE(writer.open(path, make_settings(size)) == OK);
	CHECK(writer.add_picture({ exact, 0 }) == OK);
	CHECK(writer.add_picture({ many, 100000 }) == OK);
	CHECK(writer.close(200000) == OK);

	const GIFContent gif = read_gif(path);
	CHECK(gif.valid);
	REQUIRE(gif.pictures.size() == 2);
	CHECK(gif.pictures[0].pixels == exact->get_data());
	CHECK(gif.pictures[1].color_count == 256);
	REQUIRE(gif.pictures[1].pixels.size() == many->get_data().size());
	int largest_error = 0;
	for (int i = 0; i < gif.pictures[1].pixels.size(); i++) {
		largest_error = MAX(largest_error, Math::abs(int(gif.pictures[1].pixels[i]) - int(many->get_data()[i])));
	}
	// 256 colors for a square of 256 x 256 values are 16 x 16 fields: 8 to each side, twice that for uneven fields.
	CHECK(largest_error <= 16);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[ClipRecording][ClipWriter] REQ-8: an existing file is only replaced at the end") {
	const String path = get_clean_path("clip_existing.gif");
	write_text(path, "before");

	SUBCASE("Close replaces it") {
		ClipWriterGIF writer;
		REQUIRE(writer.open(path, make_settings(Size2i(4, 4))) == OK);
		CHECK(writer.add_picture({ make_numbered_image(0), 0 }) == OK);
		CHECK(writer.add_picture({ make_numbered_image(1), 100000 }) == OK);
		CHECK(FileAccess::exists(path + ".part"));
		CHECK(FileAccess::get_file_as_string(path) == "before");
		CHECK(writer.close(200000) == OK);
		CHECK(read_gif(path).valid);
	}

	SUBCASE("Cancel keeps it") {
		ClipWriterGIF writer;
		REQUIRE(writer.open(path, make_settings(Size2i(4, 4))) == OK);
		CHECK(writer.add_picture({ make_numbered_image(0), 0 }) == OK);
		writer.cancel();
		CHECK_FALSE(writer.is_open());
		CHECK(FileAccess::get_file_as_string(path) == "before");
	}

	SUBCASE("A writer that is thrown away keeps it") {
		{
			ClipWriterGIF writer;
			REQUIRE(writer.open(path, make_settings(Size2i(4, 4))) == OK);
			CHECK(writer.add_picture({ make_numbered_image(0), 0 }) == OK);
		}
		CHECK(FileAccess::get_file_as_string(path) == "before");
	}

	CHECK_FALSE(FileAccess::exists(path + ".part"));
	DirAccess::remove_absolute(path);
}

TEST_CASE("[ClipRecording][ClipWriter] REQ-17: an error is returned and leaves no half file") {
	const Size2i size(4, 4);

	SUBCASE("The folder is missing") {
		const String path = TestUtils::get_temp_path("clip_missing_folder/clip.gif");
		ClipWriterGIF writer;
		const Error err = writer.open(path, make_settings(size));
		CHECK(err != OK);
		CHECK_FALSE(writer.is_open());
		CHECK(writer.add_picture({ make_numbered_image(0), 0 }) == err);
		CHECK(writer.close(100000) == err);
		CHECK_FALSE(FileAccess::exists(path));
		CHECK_FALSE(FileAccess::exists(path + ".part"));
	}

	SUBCASE("The disk is full in the middle") {
		const String path = get_clean_path("clip_full.gif");
		ClipWriterFullDisk writer;
		REQUIRE(writer.open(path, make_settings(size)) == OK);
		CHECK(writer.add_picture({ make_numbered_image(0), 0 }) == OK);
		CHECK(FileAccess::exists(path + ".part"));
		CHECK(writer.add_picture({ make_numbered_image(1), 100000 }) == ERR_FILE_CANT_WRITE);
		CHECK_FALSE(writer.is_open());
		CHECK(writer.add_picture({ make_numbered_image(2), 200000 }) == ERR_FILE_CANT_WRITE);
		CHECK(writer.close(300000) == ERR_FILE_CANT_WRITE);
		CHECK_FALSE(FileAccess::exists(path));
		CHECK_FALSE(FileAccess::exists(path + ".part"));
	}

	SUBCASE("The name belongs to a folder") {
		const String path = TestUtils::get_temp_path("clip_folder.gif");
		REQUIRE(DirAccess::make_dir_recursive_absolute(path) == OK);
		ClipWriterGIF writer;
		REQUIRE(writer.open(path, make_settings(size)) == OK);
		CHECK(writer.add_picture({ make_numbered_image(0), 0 }) == OK);
		CHECK(writer.close(100000) != OK);
		CHECK(DirAccess::dir_exists_absolute(path));
		CHECK_FALSE(FileAccess::exists(path + ".part"));
		DirAccess::remove_absolute(path);
	}

	SUBCASE("A clip without a picture") {
		const String path = get_clean_path("clip_empty.gif");
		ClipWriterGIF writer;
		REQUIRE(writer.open(path, make_settings(size)) == OK);
		CHECK(writer.close(100000) != OK);
		CHECK_FALSE(FileAccess::exists(path));
		CHECK_FALSE(FileAccess::exists(path + ".part"));
	}

	SUBCASE("A wrong picture does not end the clip") {
		const String path = get_clean_path("clip_wrong.gif");
		ClipWriterGIF writer;
		REQUIRE(writer.open(path, make_settings(size)) == OK);
		CHECK(writer.add_picture({ make_numbered_image(0), 100000 }) == OK);
		ERR_PRINT_OFF;
		CHECK(writer.add_picture({ Ref<Image>(), 200000 }) == ERR_INVALID_PARAMETER);
		CHECK(writer.add_picture({ make_image(Size2i(5, 4), Color()), 200000 }) == ERR_INVALID_PARAMETER);
		CHECK(writer.add_picture({ make_numbered_image(1), 0 }) == ERR_INVALID_PARAMETER);
		ERR_PRINT_ON;
		CHECK(writer.is_open());
		CHECK(writer.close(200000) == OK);
		CHECK(read_gif(path).pictures.size() == 1);
		DirAccess::remove_absolute(path);
	}
}

TEST_CASE("[ClipRecording][ClipWriterGIF] REQ-21: a GIF has the right speed") {
	const String path = get_clean_path("clip_speed.gif");
	ClipWriterGIF writer;
	REQUIRE(writer.open(path, make_settings(Size2i(4, 4))) == OK);

	SUBCASE("15 pictures per second for 2 seconds") {
		for (int i = 0; i < 30; i++) {
			CHECK(writer.add_picture({ make_numbered_image(i), uint64_t(i) * 1000000 / 15 }) == OK);
		}
		CHECK(writer.close(2000000) == OK);
		const GIFContent gif = read_gif(path);
		CHECK(gif.valid);
		CHECK(gif.pictures.size() == 30);
		int length = 0;
		for (const GIFPicture &picture : gif.pictures) {
			CHECK((picture.delay == 6 || picture.delay == 7));
			length += picture.delay;
		}
		CHECK_MESSAGE(length == 200, "Rounding must not add up.");
	}

	SUBCASE("60 pictures per second for 2 seconds: never below 0.02 s") {
		for (int i = 0; i < 120; i++) {
			CHECK(writer.add_picture({ make_numbered_image(i), uint64_t(i) * 1000000 / 60 }) == OK);
		}
		CHECK(writer.close(2000000) == OK);
		const GIFContent gif = read_gif(path);
		CHECK(gif.valid);
		CHECK(gif.pictures.size() < 120);
		int length = 0;
		for (const GIFPicture &picture : gif.pictures) {
			CHECK(picture.delay >= 2);
			length += picture.delay;
		}
		CHECK(length == 200);
	}

	SUBCASE("Uneven times of a slow device") {
		CHECK(writer.add_picture({ make_numbered_image(0), 0 }) == OK);
		CHECK(writer.add_picture({ make_numbered_image(1), 50000 }) == OK);
		CHECK(writer.add_picture({ make_numbered_image(2), 500000 }) == OK);
		CHECK(writer.close(1000000) == OK);
		const GIFContent gif = read_gif(path);
		CHECK(gif.valid);
		REQUIRE(gif.pictures.size() == 3);
		CHECK(gif.pictures[0].delay == 5);
		CHECK(gif.pictures[1].delay == 45);
		CHECK(gif.pictures[2].delay == 50);
	}

	SUBCASE("A still picture for 1000 seconds") {
		CHECK(writer.add_picture({ make_numbered_image(0), 0 }) == OK);
		CHECK(writer.close(1000000000) == OK);
		const GIFContent gif = read_gif(path);
		CHECK(gif.valid);
		int length = 0;
		for (const GIFPicture &picture : gif.pictures) {
			length += picture.delay;
		}
		CHECK_MESSAGE(length == 100000, "One picture is at most 655.35 s long in a GIF.");
	}

	DirAccess::remove_absolute(path);
}

} // namespace TestClipWriterGIF
