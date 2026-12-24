/**************************************************************************/
/*  test_video_stream_playlist.cpp                                        */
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

TEST_FORCE_LINK(test_video_stream_playlist)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/object/class_db.h"
#include "scene/resources/video_stream_playlist.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

namespace TestVideoStreamPlaylist {

// Counts the errors and warnings while it lives and keeps the text of the last one. The console stays quiet.
struct ErrorText {
	ErrorHandlerList handler;
	String text;
	int count = 0;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		ErrorText *self = static_cast<ErrorText *>(p_self);
		self->text = String::utf8(p_message);
		self->count++;
	}

	String take() {
		const String taken = text;
		text = String();
		return taken;
	}

	ErrorText() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}

	~ErrorText() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static Ref<VideoStream> make_film(const String &p_name = String(), const String &p_file = String()) {
	Ref<VideoStream> film;
	film.instantiate();
	film->set_name(p_name);
	film->set_file(p_file);
	return film;
}

static Ref<VideoStreamPlaylist> make_playlist(const Vector<Ref<VideoStream>> &p_films = Vector<Ref<VideoStream>>()) {
	Ref<VideoStreamPlaylist> playlist;
	playlist.instantiate();
	for (const Ref<VideoStream> &film : p_films) {
		playlist->add_stream(film);
	}
	return playlist;
}

static bool has_films(const Ref<VideoStreamPlaylist> &p_playlist, const Vector<Ref<VideoStream>> &p_films) {
	const TypedArray<VideoStream> streams = p_playlist->get_streams();
	if (streams.size() != p_films.size()) {
		return false;
	}
	for (int i = 0; i < streams.size(); i++) {
		if (Ref<VideoStream>(streams[i]) != p_films[i]) {
			return false;
		}
	}
	return true;
}

TEST_CASE("[VideoStreamPlaylist] REQ-1 Films are added, moved, removed and found") {
	const Ref<VideoStream> studio = make_film("studio");
	const Ref<VideoStream> engine = make_film("engine");
	const Ref<VideoStream> story = make_film("story");
	const Ref<VideoStreamPlaylist> playlist = make_playlist();
	CHECK(playlist->get_streams().is_empty());

	Array emissions;
	emissions.push_back(Array());
	SIGNAL_WATCH(*playlist, "changed");
	playlist->add_stream(studio);
	SIGNAL_CHECK("changed", emissions);
	playlist->add_stream(story);
	SIGNAL_CHECK("changed", emissions);
	playlist->insert_stream(1, engine);
	SIGNAL_CHECK("changed", emissions);
	CHECK(has_films(playlist, { studio, engine, story }));

	playlist->move_stream(0, 2);
	SIGNAL_CHECK("changed", emissions);
	CHECK(has_films(playlist, { engine, story, studio }));
	playlist->move_stream(2, 0);
	SIGNAL_CHECK("changed", emissions);
	CHECK(has_films(playlist, { studio, engine, story }));

	CHECK(playlist->find_stream(story) == 2);
	CHECK(playlist->find_stream(make_film("story")) == -1);
	CHECK(playlist->find_stream(Ref<VideoStream>()) == -1);

	playlist->remove_stream(1);
	SIGNAL_CHECK("changed", emissions);
	CHECK(has_films(playlist, { studio, story }));
	playlist->insert_stream(2, studio); // At the end, and a film can come twice.
	SIGNAL_CHECK("changed", emissions);
	CHECK(has_films(playlist, { studio, story, studio }));
	CHECK(playlist->find_stream(studio) == 0);
	SIGNAL_UNWATCH(*playlist, "changed");
}

TEST_CASE("[VideoStreamPlaylist] REQ-1 The array is a copy and keeps every entry") {
	const Ref<VideoStream> studio = make_film("studio");
	const Ref<VideoStreamPlaylist> playlist = make_playlist({ studio });
	TypedArray<VideoStream> taken = playlist->get_streams();
	taken.clear();
	CHECK(has_films(playlist, { studio }));

	const Ref<VideoStreamPlaylist> more_films = make_playlist();
	TypedArray<VideoStream> films;
	films.push_back(studio);
	films.push_back(Ref<VideoStream>());
	films.push_back(more_films); // Passed over while playing, as an empty entry.
	playlist->set_streams(films);
	CHECK(has_films(playlist, { studio, Ref<VideoStream>(), more_films }));
	CHECK(playlist->find_stream(Ref<VideoStream>()) == 1);
	films.clear();
	CHECK(playlist->get_streams().size() == 3);
}

TEST_CASE("[VideoStreamPlaylist] REQ-1 Wrong calls give an error and change nothing") {
	const Ref<VideoStream> studio = make_film("studio");
	const Ref<VideoStream> story = make_film("story");
	const Ref<VideoStreamPlaylist> playlist = make_playlist({ studio, story });
	const String no_film = "There is no film at index %d. Nothing changed.";

	SIGNAL_WATCH(*playlist, "changed");
	{
		ErrorText error;
		playlist->add_stream(Ref<VideoStream>());
		CHECK(error.take() == "The film is null. Nothing changed.");
		playlist->add_stream(make_playlist());
		CHECK(error.take() == "A playlist cannot be in a playlist. Nothing changed.");
		playlist->add_stream(playlist);
		CHECK(error.take() == "A playlist cannot be in a playlist. Nothing changed.");

		playlist->insert_stream(3, studio);
		CHECK(error.take() == "Cannot put a film at index 3, the playlist has 2. Nothing changed.");
		playlist->insert_stream(-1, studio);
		CHECK(error.take() == "Cannot put a film at index -1, the playlist has 2. Nothing changed.");
		playlist->insert_stream(0, Ref<VideoStream>());
		CHECK(error.take() == "The film is null. Nothing changed.");
		playlist->insert_stream(0, make_playlist());
		CHECK(error.take() == "A playlist cannot be in a playlist. Nothing changed.");

		playlist->move_stream(2, 0);
		CHECK(error.take() == vformat(no_film, 2));
		playlist->move_stream(-1, 0);
		CHECK(error.take() == vformat(no_film, -1));
		playlist->move_stream(0, 2);
		CHECK(error.take() == vformat(no_film, 2));
		playlist->move_stream(0, -1);
		CHECK(error.take() == vformat(no_film, -1));

		playlist->remove_stream(2);
		CHECK(error.take() == vformat(no_film, 2));
		playlist->remove_stream(-1);
		CHECK(error.take() == vformat(no_film, -1));

		CHECK(playlist->get_stream_name(2).is_empty());
		CHECK(error.take() == "There is no film at index 2.");
		CHECK(playlist->get_stream_name(-1).is_empty());
		CHECK(error.take() == "There is no film at index -1.");
		CHECK(error.count == 15);
	}
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(*playlist, "changed");
	CHECK(has_films(playlist, { studio, story }));
}

TEST_CASE("[VideoStreamPlaylist] REQ-1 The name of a film for a label") {
	const Ref<VideoStream> saved = make_film();
	saved->set_path("res://video_stream_playlist/engine.v2.webm");
	const Ref<VideoStreamPlaylist> playlist = make_playlist({
			make_film("The studio", "res://films/studio.webm"),
			saved,
			make_film("", "res://films/story.ogv"),
			make_film(),
	});
	CHECK(playlist->get_stream_name(0) == "The studio");
	CHECK(playlist->get_stream_name(1) == "engine.v2");
	CHECK(playlist->get_stream_name(2) == "story");
	CHECK(playlist->get_stream_name(3).is_empty());

	TypedArray<VideoStream> films;
	films.push_back(Ref<VideoStream>());
	playlist->set_streams(films);
	CHECK(playlist->get_stream_name(0).is_empty());
}

TEST_CASE("[VideoStreamPlaylist] REQ-35 The list and one film repeat independently") {
	const Ref<VideoStreamPlaylist> playlist = Object::cast_to<VideoStreamPlaylist>(ClassDB::instantiate("VideoStreamPlaylist"));
	REQUIRE(playlist.is_valid());
	Array emissions;
	emissions.push_back(Array());

	SIGNAL_WATCH(*playlist, "changed");
	playlist->set("loop_track", true);
	SIGNAL_CHECK("changed", emissions);
	CHECK(playlist->has_loop_track());
	CHECK(playlist->has_loop());
	playlist->set("loop", false);
	SIGNAL_CHECK("changed", emissions);
	CHECK_FALSE(playlist->has_loop());
	CHECK(playlist->has_loop_track());
	playlist->set("shuffle", true);
	SIGNAL_CHECK("changed", emissions);
	CHECK(playlist->get_shuffle());
	SIGNAL_UNWATCH(*playlist, "changed");
}

TEST_CASE("[VideoStreamPlaylist] REQ-43 A new list repeats, a saved one keeps its values") {
	const Ref<VideoStreamPlaylist> gallery = make_playlist({ make_film("studio"), make_film("story") });
	CHECK(gallery->has_loop());
	CHECK_FALSE(gallery->has_loop_track());
	CHECK_FALSE(gallery->get_shuffle());

	const String path = TestUtils::get_temp_path("video_stream_playlist.tres");
	REQUIRE(ResourceSaver::save(gallery, path) == OK);
	String text = FileAccess::get_file_as_string(path);
	CHECK(text.begins_with("[gd_resource type=\"VideoStreamPlaylist\""));
	CHECK_FALSE(text.contains("loop"));
	CHECK_FALSE(text.contains("shuffle"));

	const Ref<VideoStreamPlaylist> intro = make_playlist();
	intro->set_loop(false);
	intro->set_loop_track(true);
	intro->set_shuffle(true);
	const Ref<VideoStreamPlaylist> more_films = make_playlist(); // `VideoStream` itself cannot be loaded, it is abstract.
	more_films->set_name("more_films");
	TypedArray<VideoStream> films;
	films.push_back(more_films);
	films.push_back(Ref<VideoStream>());
	intro->set_streams(films);
	REQUIRE(ResourceSaver::save(intro, path) == OK);
	text = FileAccess::get_file_as_string(path);
	CHECK(text.contains("loop = false"));
	CHECK(text.contains("loop_track = true"));

	const Ref<VideoStreamPlaylist> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK_FALSE(loaded->has_loop());
	CHECK(loaded->has_loop_track());
	CHECK(loaded->get_shuffle());
	REQUIRE(loaded->get_streams().size() == 2);
	CHECK(loaded->get_stream_name(0) == "more_films");
	CHECK(loaded->find_stream(Ref<VideoStream>()) == 1);
	DirAccess::remove_absolute(path);
}

TEST_CASE("[VideoStreamPlaylist] It plays nothing itself and hides what only a film has") {
	const Ref<VideoStreamPlaylist> playlist = make_playlist({ make_film("studio") });
	{
		ErrorText error;
		CHECK(playlist->instantiate_playback().is_null());
		CHECK(error.count == 0);
	}

	List<PropertyInfo> properties;
	playlist->get_property_list(&properties);
	int hidden = 0;
	for (const PropertyInfo &property : properties) {
		if (property.name == "file" || property.name == "subtitle_path") {
			CHECK_FALSE((property.usage & PROPERTY_USAGE_EDITOR));
			hidden++;
		} else if (property.name == "streams" || property.name == "loop") {
			CHECK((property.usage & PROPERTY_USAGE_EDITOR));
		}
	}
	CHECK(hidden == 2);
}

} // namespace TestVideoStreamPlaylist
