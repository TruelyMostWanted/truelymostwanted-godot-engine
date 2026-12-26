/**************************************************************************/
/*  test_movie_writer_gif.cpp                                             */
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

TEST_FORCE_LINK(test_movie_writer_gif)

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "servers/movie_writer/movie_writer_gif.h"
#include "tests/test_utils.h"

namespace TestMovieWriterGIF {

// Movie Maker calls these through `MovieWriter`, together with the renderer. The test only needs the writer.
class OpenMovieWriterGIF : public MovieWriterGIF {
public:
	using MovieWriterGIF::write_begin;
	using MovieWriterGIF::write_end;
	using MovieWriterGIF::write_frame;
};

struct GIFTimes {
	bool valid = false; // Everything up to the last byte was understood.
	Size2i size;
	LocalVector<int> delays; // One per picture, in 0.01 s.
};

// Only the size and the times. `test_clip_writer_gif.cpp` checks the pixels.
static GIFTimes read_times(const String &p_path) {
	GIFTimes gif;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
	if (f.is_null() || f->get_buffer(6) != String("GIF89a").to_ascii_buffer()) {
		return gif;
	}
	gif.size.width = f->get_16();
	gif.size.height = f->get_16();
	f->get_8();
	f->get_16();

	int delay = 0;
	while (!f->eof_reached()) {
		const int kind = f->get_8();
		if (kind == 0x3B) {
			gif.valid = f->get_position() == f->get_length();
			return gif;
		}
		if (kind == 0x21) {
			const int label = f->get_8();
			for (int length = f->get_8(); length > 0 && !f->eof_reached(); length = f->get_8()) {
				const Vector<uint8_t> data = f->get_buffer(length);
				if (label == 0xF9 && data.size() == 4) {
					delay = data[1] | data[2] << 8;
				}
			}
		} else if (kind == 0x2C) {
			f->get_64(); // The changed part.
			const int flags = f->get_8();
			f->seek(f->get_position() + 3 * (2 << (flags & 7)) + 1); // Colors and the first code size.
			for (int length = f->get_8(); length > 0 && !f->eof_reached(); length = f->get_8()) {
				f->seek(f->get_position() + length);
			}
			gif.delays.push_back(delay);
		} else {
			return gif;
		}
	}
	return gif;
}

static GIFTimes write_movie(const Size2i &p_size, int p_movie_fps, int p_frame_count, int p_gif_fps, int p_max_height) {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const Variant old_fps = settings->get_setting("editor/movie_writer/gif/fps");
	const Variant old_max_height = settings->get_setting("editor/movie_writer/gif/max_height");
	settings->set_setting("editor/movie_writer/gif/fps", p_gif_fps);
	settings->set_setting("editor/movie_writer/gif/max_height", p_max_height);

	const String path = TestUtils::get_temp_path("movie_speed.gif");
	OpenMovieWriterGIF *writer = memnew(OpenMovieWriterGIF);
	CHECK(writer->write_begin(p_size, p_movie_fps, path) == OK);
	for (int i = 0; i < p_frame_count; i++) {
		// Every picture has another color, so none is left out because nothing changed.
		Ref<Image> image = Image::create_empty(p_size.width, p_size.height, false, Image::FORMAT_RGBA8);
		image->fill(Color::from_rgba8(i * 2, 255 - i * 2, 0));
		CHECK(writer->write_frame(image, nullptr) == OK);
		CHECK_MESSAGE(image->get_size() == p_size, "The picture of the movie stays as it is.");
	}
	writer->write_end();
	memdelete(writer);

	settings->set_setting("editor/movie_writer/gif/fps", old_fps);
	settings->set_setting("editor/movie_writer/gif/max_height", old_max_height);

	const GIFTimes gif = read_times(path);
	DirAccess::remove_absolute(path);
	return gif;
}

static int get_length(const GIFTimes &p_gif) {
	int length = 0;
	for (const int delay : p_gif.delays) {
		length += delay;
	}
	return length;
}

TEST_CASE("[ClipRecording][MovieWriterGIF] REQ-21: a GIF of Movie Maker has its own pictures per second and height, and the right speed") {
	SUBCASE("The start values") {
		CHECK(int(GLOBAL_GET("editor/movie_writer/gif/fps")) == 20);
		CHECK(int(GLOBAL_GET("editor/movie_writer/gif/max_height")) == 480);
		CHECK(Object::cast_to<MovieWriterGIF>(MovieWriter::find_writer_for_file("res://trailer.GIF")) != nullptr);
	}

	SUBCASE("A movie with 60 pictures per second, one second long") {
		const GIFTimes gif = write_movie(Size2i(64, 32), 60, 60, 20, 16);
		CHECK(gif.valid);
		CHECK(gif.size == Size2i(32, 16));
		CHECK(gif.delays.size() == 20);
		for (const int delay : gif.delays) {
			CHECK(delay == 5);
		}
		CHECK(get_length(gif) == 100);
	}

	SUBCASE("Rates that do not fit together") {
		const GIFTimes gif = write_movie(Size2i(64, 32), 30, 60, 20, 16);
		CHECK(gif.valid);
		CHECK(gif.delays.size() == 40);
		CHECK_MESSAGE(get_length(gif) == 200, "Two seconds stay two seconds.");
	}

	SUBCASE("A movie that is slower and smaller than the GIF may be") {
		const GIFTimes gif = write_movie(Size2i(20, 10), 10, 10, 50, 480);
		CHECK(gif.valid);
		CHECK(gif.size == Size2i(20, 10));
		CHECK(gif.delays.size() == 10);
		CHECK(get_length(gif) == 100);
	}
}

} // namespace TestMovieWriterGIF
