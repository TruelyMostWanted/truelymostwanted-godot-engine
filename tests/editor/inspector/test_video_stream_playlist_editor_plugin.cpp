/**************************************************************************/
/*  test_video_stream_playlist_editor_plugin.cpp                          */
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

TEST_FORCE_LINK(test_video_stream_playlist_editor_plugin)

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "editor/inspector/video_stream_playlist_editor_plugin.h"
#include "scene/resources/video_stream_playlist.h"
#include "tests/test_utils.h"

namespace TestVideoStreamPlaylistEditorPlugin {

static Ref<VideoStream> make_film(const String &p_file) {
	Ref<VideoStream> film;
	film.instantiate();
	film->set_file(p_file);
	return film;
}

TEST_CASE("[VideoStreamPlaylist][Editor] REQ-26: films that cannot play are marked") {
	const String existing = TestUtils::get_temp_path("video_stream_playlist_studio.webm");
	const String missing = TestUtils::get_temp_path("video_stream_playlist_old_logo.webm");
	{
		Ref<FileAccess> file = FileAccess::open(existing, FileAccess::WRITE);
		REQUIRE(file.is_valid());
		file->store_8(0);
	}
	REQUIRE_FALSE(FileAccess::exists(missing));

	Ref<VideoStreamPlaylist> more_films;
	more_films.instantiate();

	TypedArray<VideoStream> films;
	films.push_back(make_film(existing));
	films.push_back(make_film(missing));
	films.push_back(Ref<VideoStream>());
	films.push_back(more_films);
	films.push_back(make_film(String())); // A film of an extension can come without a file.

	const Vector<String> warnings = EditorPropertyVideoStreamList::get_warnings(films);
	REQUIRE(warnings.size() == 5);
	CHECK(warnings[0].is_empty());
	CHECK(warnings[1] == "The file is missing.");
	CHECK(warnings[2] == "Choose a film.");
	CHECK(warnings[3] == "A playlist cannot be in a playlist.");
	CHECK(warnings[4].is_empty());

	DirAccess::remove_absolute(existing);
	CHECK(EditorPropertyVideoStreamList::get_warnings(films)[0] == "The file is missing.");
	CHECK(EditorPropertyVideoStreamList::get_warnings(TypedArray<VideoStream>()).is_empty());
}

} // namespace TestVideoStreamPlaylistEditorPlugin

#endif // TOOLS_ENABLED
