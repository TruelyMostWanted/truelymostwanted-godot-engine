/**************************************************************************/
/*  test_set_cached.cpp                                                   */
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

TEST_FORCE_LINK(test_set_cached)

#include "core/core_bind.h"
#include "core/error/error_macros.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/path_prefix_server.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/os/semaphore.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/ref_texture_rect.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/video_stream.h"
#include "tests/signal_watcher.h"
#include "tests/test_utils.h"

#ifndef _2D_DISABLED
#include "scene/2d/audio_stream_player_2d.h"
#endif // _2D_DISABLED

#ifndef _3D_DISABLED
#include "scene/3d/audio_stream_player_3d.h"
#endif // _3D_DISABLED

namespace TestSetCached {

static const char *const SWORD = "res://icons/sword.png";
static const char *const SHIELD = "res://icons/shield.png";
static const char *const CLICK = "res://sounds/click.tres";
static const char *const STEPS = "res://sounds/steps.tres";
static const char *const RAIN = "res://sounds/rain.slow";
static const char *const HELLO = "res://sounds/hello.slow";
static const char *const HELLO_DE = "res://sounds/hello_de.slow";
static const char *const MENU = "res://films/menu.film";
static const char *const INTRO = "res://films/intro.film";

struct NodeRow {
	const char *class_name;
	const char *method;
	const char *property;
	const char *path;
	const char *other_path; // Of the same type.
	const char *foreign_path; // Of a type the node does not take.
};

static const NodeRow ROWS[] = {
	{ "TextureRect", "set_cached_texture", "texture", SWORD, SHIELD, CLICK },
	{ "RefTextureRect", "set_cached_texture", "texture", SWORD, SHIELD, CLICK },
	{ "AudioStreamPlayer", "set_cached_audio_stream", "stream", CLICK, STEPS, SWORD },
#ifndef _2D_DISABLED
	{ "AudioStreamPlayer2D", "set_cached_audio_stream", "stream", CLICK, STEPS, SWORD },
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	{ "AudioStreamPlayer3D", "set_cached_audio_stream", "stream", CLICK, STEPS, SWORD },
#endif // _3D_DISABLED
	{ "VideoStreamPlayer", "set_cached_video_stream", "stream", MENU, INTRO, SWORD },
};

// Plays until it is stopped, without a picture.
class FilmPlayback : public VideoStreamPlayback {
	bool playing = false;

public:
	virtual void play() override { playing = true; }
	virtual void stop() override { playing = false; }
	virtual bool is_playing() const override { return playing; }
	virtual void update(double p_delta) override {}
};

class Film : public VideoStream {
public:
	virtual Ref<VideoStreamPlayback> instantiate_playback() override {
		Ref<FilmPlayback> playback;
		playback.instantiate();
		return playback;
	}
};

static Ref<AudioStreamWAV> make_sound() {
	// Ten silent seconds, so it plays longer than a test.
	Ref<AudioStreamWAV> sound;
	sound.instantiate();
	sound->set_format(AudioStreamWAV::FORMAT_8_BITS);
	sound->set_mix_rate(8000);
	Vector<uint8_t> data;
	data.resize_initialized(10 * 8000);
	sound->set_data(data);
	return sound;
}

// Loads the films, and a sound that is in the cache before its data is there, as large files are.
class TestLoader : public ResourceFormatLoader {
public:
	Semaphore is_in_cache;
	Semaphore may_finish;

	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override {
		if (r_error) {
			*r_error = OK;
		}
		if (p_path.has_extension("film")) {
			return memnew(Film);
		}
		Ref<AudioStreamWAV> rain;
		rain.instantiate();
		rain->set_path(p_path);
		const Ref<AudioStreamWAV> built_in = make_sound(); // As a sound that is saved in a scene.
		built_in->set_path(p_path + "::1");
		rain->set_meta("built_in", built_in);
		is_in_cache.post();
		may_finish.wait();
		rain->set_data(make_sound()->get_data());
		return rain;
	}
	virtual void get_recognized_extensions(List<String> *p_extensions) const override {
		p_extensions->push_back("film");
		p_extensions->push_back("slow");
	}
	virtual bool handles_type(const String &p_type) const override {
		return p_type == "VideoStream" || p_type == "AudioStream";
	}
	virtual String get_resource_type(const String &p_path) const override {
		return p_path.has_extension("film") ? "VideoStream" : (p_path.has_extension("slow") ? "AudioStreamWAV" : "");
	}
};

// `res://` with two images, two sounds, a slow one and two films, as long as this lives. Nothing of it is loaded.
struct CacheProject {
	String old_resource_path;
	Ref<TestLoader> loader;
	ResourceUID::ID sword_uid = ResourceUID::INVALID_ID;

	CacheProject() {
		const String folder = TestUtils::get_temp_path("set_cached");
		for (const char *name : { "icons", "sounds", "films" }) {
			DirAccess::make_dir_recursive_absolute(folder.path_join(name));
		}
		old_resource_path = TestProjectSettingsInternalsAccessor::resource_path();
		TestProjectSettingsInternalsAccessor::resource_path() = folder;

		for (const char *path : { SWORD, SHIELD }) {
			REQUIRE(Image::create_empty(8, 8, false, Image::FORMAT_RGBA8)->save_png(path) == OK);
		}
		for (const char *path : { CLICK, STEPS }) {
			REQUIRE(ResourceSaver::save(make_sound(), path) == OK);
		}
		for (const char *path : { RAIN, HELLO, HELLO_DE, MENU, INTRO }) {
			REQUIRE(FileAccess::open(path, FileAccess::WRITE).is_valid());
		}
		sword_uid = ResourceUID::get_singleton()->create_id();
		ResourceUID::get_singleton()->add_id(sword_uid, SWORD);
		loader.instantiate();
		ResourceLoader::add_resource_format_loader(loader, true);
	}
	~CacheProject() {
		ResourceLoader::remove_resource_format_loader(loader);
		ResourceUID::get_singleton()->remove_id(sword_uid);
		TestProjectSettingsInternalsAccessor::resource_path() = old_resource_path;
	}
};

// Counts errors and warnings while it lives. The console stays quiet.
struct ErrorCounter {
	ErrorHandlerList handler;
	int count = 0;

	static void _on_error(void *p_self, const char *p_func, const char *p_file, int p_line, const char *p_error, const char *p_message, bool p_editor_notify, ErrorHandlerType p_type) {
		static_cast<ErrorCounter *>(p_self)->count++;
	}
	ErrorCounter() {
		handler.errfunc = _on_error;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~ErrorCounter() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

// A node of the row in the tree.
static Node *add_node(const NodeRow &p_row) {
	Node *node = Object::cast_to<Node>(ClassDB::instantiate(p_row.class_name));
	REQUIRE(node != nullptr);
	SceneTree::get_singleton()->get_root()->add_child(node);
	return node;
}

static bool set_cached(Node *p_node, const NodeRow &p_row, const String &p_path) {
	const Variant result = p_node->call(p_row.method, p_path);
	CHECK(result.get_type() == Variant::BOOL);
	return result;
}

TEST_CASE("[SceneTree][Audio][SetCached] cached_path_sets_resource") {
	const CacheProject project;
	for (const NodeRow &row : ROWS) {
		CAPTURE(row.class_name);
		const Ref<Resource> loaded = ResourceLoader::load(row.path);
		REQUIRE(loaded.is_valid());
		Node *node = add_node(row);

		CHECK(set_cached(node, row, row.path));
		CHECK(Ref<Resource>(node->get(row.property)) == loaded);
		if (const RefTextureRect *ref_node = Object::cast_to<RefTextureRect>(node)) {
			CHECK(ref_node->get_texture_path() == row.path);
		}
		memdelete(node);
	}
}

TEST_CASE("[SceneTree][Audio][SetCached] uncached_path_changes_nothing") {
	const CacheProject project;
	const String unknown_uid = ResourceUID::get_singleton()->id_to_text(ResourceUID::get_singleton()->create_id());
	for (const NodeRow &row : ROWS) {
		CAPTURE(row.class_name);
		const Ref<Resource> old = ResourceLoader::load(row.other_path);
		REQUIRE(old.is_valid());
		REQUIRE(FileAccess::exists(row.path));
		REQUIRE_FALSE(ResourceCache::has(row.path));
		Node *node = add_node(row);
		node->set(row.property, old);

		int errors = 0;
		for (const String &path : { String(row.path), String("res://missing.tres"), String(), unknown_uid }) {
			CAPTURE(path);
			const ErrorCounter counter;
			CHECK_FALSE(set_cached(node, row, path));
			CHECK(Ref<Resource>(node->get(row.property)) == old);
			errors += counter.count;
		}
		CHECK(errors == 0);
		CHECK_FALSE(ResourceCache::has(row.path));
		memdelete(node);
	}
}

TEST_CASE("[SceneTree][Audio][SetCached] foreign_type_changes_nothing") {
	const CacheProject project;
	for (const NodeRow &row : ROWS) {
		CAPTURE(row.class_name);
		const Ref<Resource> old = ResourceLoader::load(row.other_path);
		const Ref<Resource> foreign = ResourceLoader::load(row.foreign_path);
		REQUIRE(old.is_valid());
		REQUIRE(foreign.is_valid());
		Node *node = add_node(row);
		node->set(row.property, old);

		CHECK_FALSE(set_cached(node, row, row.foreign_path));
		CHECK(Ref<Resource>(node->get(row.property)) == old);
		memdelete(node);
	}
}

TEST_CASE("[SceneTree][Audio][SetCached] every_path_form_matches") {
	const CacheProject project;
	PathPrefixServer *prefixes = PathPrefixServer::get_singleton();
	REQUIRE(prefixes->register_prefix_folder("icons://", "res://icons") == OK);
	const Ref<Texture2D> sword = ResourceLoader::load(SWORD);
	REQUIRE(sword.is_valid());
	TextureRect *node = memnew(TextureRect);

	for (const String &path : { ResourceUID::get_singleton()->id_to_text(project.sword_uid), String("icons/sword.png"), String("icons://sword.png") }) {
		CAPTURE(path);
		node->set_texture(Ref<Texture2D>());
		CHECK(node->set_cached_texture(path));
		CHECK(node->get_texture() == sword);
	}

	memdelete(node);
	CHECK(prefixes->unregister_prefix("icons://") == OK);
}

#ifdef THREADS_ENABLED
static void start_slow_load(const CacheProject &p_project, const String &p_path) {
	REQUIRE(ResourceLoader::load_threaded_request(p_path) == OK);
	p_project.loader->is_in_cache.wait();
}

static void finish_slow_load(const CacheProject &p_project, const String &p_path) {
	p_project.loader->may_finish.post();
	for (int i = 0; i < 1000 && ResourceLoader::load_threaded_get_status(p_path) == ResourceLoader::THREAD_LOAD_IN_PROGRESS; i++) {
		OS::get_singleton()->delay_usec(1000);
	}
	CHECK(ResourceLoader::load_threaded_get_status(p_path) == ResourceLoader::THREAD_LOAD_LOADED);
}

TEST_CASE("[SceneTree][Audio][SetCached] running_load_counts_uncached") {
	const CacheProject project;
	AudioStreamPlayer *player = memnew(AudioStreamPlayer);
	start_slow_load(project, RAIN);

	CHECK(ResourceCache::has(RAIN)); // Without its data.
	CHECK_FALSE(player->set_cached_audio_stream(RAIN));
	CHECK(player->get_stream().is_null());

	finish_slow_load(project, RAIN);
	CHECK(player->set_cached_audio_stream(RAIN));
	const Ref<AudioStreamWAV> rain = player->get_stream();
	REQUIRE(rain.is_valid());
	CHECK(rain->get_data().size() == 10 * 8000);

	CHECK(ResourceLoader::load_threaded_get(RAIN) == rain);
	memdelete(player);
}

TEST_CASE("[SceneTree][Audio][ResourceLoader] running_load_is_not_cached_for_scripts") {
	const CacheProject project;
	CoreBind::ResourceLoader *loader = CoreBind::ResourceLoader::get_singleton();
	start_slow_load(project, RAIN);

	CHECK(ResourceCache::has(RAIN)); // Without its data.
	CHECK_FALSE(loader->has_cached(RAIN));
	CHECK(loader->get_cached_ref(RAIN).is_null());

	finish_slow_load(project, RAIN);
	CHECK(loader->has_cached(RAIN));
	CHECK(loader->get_cached_ref(RAIN) == ResourceLoader::load_threaded_get(RAIN));
}

static bool translate_hello(const String &p_path, String &r_path) {
	if (p_path != HELLO) {
		return false;
	}
	r_path = HELLO_DE;
	return true;
}

TEST_CASE("[SceneTree][Audio][SetCached] running_load_of_translation_counts_uncached") {
	const CacheProject project;
	const ResourceLoader::PathLocalizer old_localizer = ResourceLoader::path_localizer;
	ResourceLoader::path_localizer = &translate_hello;
	AudioStreamPlayer *player = memnew(AudioStreamPlayer);
	start_slow_load(project, HELLO);

	CHECK(ResourceCache::has(HELLO_DE)); // Without its data.
	CHECK_FALSE(player->set_cached_audio_stream(HELLO_DE));
	CHECK_FALSE(player->set_cached_audio_stream(HELLO));
	CHECK(player->get_stream().is_null());

	finish_slow_load(project, HELLO);
	CHECK(player->set_cached_audio_stream(HELLO));
	CHECK(ResourceLoader::load_threaded_get(HELLO) == player->get_stream());
	memdelete(player);
	ResourceLoader::path_localizer = old_localizer;
}

TEST_CASE("[SceneTree][Audio][SetCached] running_load_of_scene_counts_uncached") {
	const CacheProject project;
	const String built_in = String(RAIN) + "::1";
	AudioStreamPlayer *player = memnew(AudioStreamPlayer);
	start_slow_load(project, RAIN);

	CHECK(ResourceCache::has(built_in));
	CHECK_FALSE(player->set_cached_audio_stream(built_in));
	CHECK(player->get_stream().is_null());

	finish_slow_load(project, RAIN);
	CHECK(player->set_cached_audio_stream(built_in));
	CHECK(ResourceLoader::load_threaded_get(RAIN).is_valid());
	memdelete(player);
}
#endif // THREADS_ENABLED

TEST_CASE("[SceneTree][Audio][SetCached] playing_stream_follows_rule") {
	const CacheProject project;
	for (const NodeRow &row : ROWS) {
		const String name = row.class_name;
		if (name != "AudioStreamPlayer" && name != "VideoStreamPlayer") {
			continue;
		}
		CAPTURE(row.class_name);
		const Ref<Resource> first = ResourceLoader::load(row.path);
		Node *node = add_node(row);
		node->set(row.property, first);
		node->call("play");
		REQUIRE(node->call("is_playing"));
		SIGNAL_WATCH(node, "stream_changed");

		CHECK_FALSE(set_cached(node, row, row.other_path));
		CHECK(node->call("is_playing"));
		SIGNAL_CHECK_FALSE("stream_changed");

		CHECK(set_cached(node, row, row.path));
		CHECK_FALSE(node->call("is_playing"));
		SIGNAL_CHECK_FALSE("stream_changed");

		const Ref<Resource> second = ResourceLoader::load(row.other_path);
		node->call("play");
		REQUIRE(node->call("is_playing"));
		CHECK(set_cached(node, row, row.other_path));
		CHECK_FALSE(node->call("is_playing"));
		Array arguments;
		arguments.push_back(second);
		Array one_emission;
		one_emission.push_back(arguments);
		SIGNAL_CHECK("stream_changed", one_emission);

		SIGNAL_UNWATCH(node, "stream_changed");
		memdelete(node);
	}
}

// A player that a handler of its own signal frees. `Object` still writes into the object after such a handler,
// so the memory stays until the end of the test. A game has no such memory: it uses `queue_free()`.
template <typename T>
class FreeablePlayer {
	alignas(T) uint8_t memory[sizeof(T)];

public:
	T *node = memnew_placement(memory, T);
	const ObjectID id = node->get_instance_id();

	void free() {
		if (ObjectDB::get_instance(id) != nullptr && predelete_handler(node)) {
			node->~T();
		}
	}

	FreeablePlayer() {
		SceneTree::get_singleton()->get_root()->add_child(node);
	}
	~FreeablePlayer() {
		free();
	}
};

template <typename T>
static FreeablePlayer<T> *player_to_free = nullptr;

template <typename T>
static void free_player(const Variant &p_stream) {
	player_to_free<T>->free();
}

template <typename T>
static void check_handler_frees(bool (T::*p_set_cached)(const String &), const String &p_path) {
	CAPTURE(T::get_class_static());
	const Ref<Resource> loaded = ResourceLoader::load(p_path);
	REQUIRE(loaded.is_valid());
	FreeablePlayer<T> player;
	player_to_free<T> = &player;
	player.node->connect("stream_changed", callable_mp_static(&free_player<T>));
	const ErrorCounter counter; // `Object` warns about the handler.

	CHECK((player.node->*p_set_cached)(p_path));
	CHECK(ObjectDB::get_instance(player.id) == nullptr);
	CHECK(loaded->get_reference_count() == 1); // Nothing of the player is left.
	player_to_free<T> = nullptr;
}

TEST_CASE("[SceneTree][Audio][SetCached] handler_may_free_player") {
	const CacheProject project;
	check_handler_frees<AudioStreamPlayer>(&AudioStreamPlayer::set_cached_audio_stream, CLICK);
#ifndef _2D_DISABLED
	check_handler_frees<AudioStreamPlayer2D>(&AudioStreamPlayer2D::set_cached_audio_stream, CLICK);
#endif // _2D_DISABLED
#ifndef _3D_DISABLED
	check_handler_frees<AudioStreamPlayer3D>(&AudioStreamPlayer3D::set_cached_audio_stream, CLICK);
#endif // _3D_DISABLED
	check_handler_frees<VideoStreamPlayer>(&VideoStreamPlayer::set_cached_video_stream, MENU);
}

} // namespace TestSetCached
