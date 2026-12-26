/**************************************************************************/
/*  test_ref_texture_rect.cpp                                             */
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

TEST_FORCE_LINK(test_ref_texture_rect)

#include "core/error/error_macros.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "core/io/resource_uid.h"
#include "scene/gui/ref_texture_rect.h"
#include "scene/resources/audio/audio_stream_wav.h"
#include "scene/resources/packed_scene.h"
#include "tests/test_utils.h"

namespace TestRefTextureRect {

static const char *const SWORD = "res://icons/sword.png";
static const char *const SHIELD = "res://icons/shield.png";

// `res://` with the blue sword, the red shield, a sound and a scene, as long as this lives.
struct IconProject {
	String old_resource_path;
	ResourceUID::ID sword_uid = ResourceUID::INVALID_ID;

	static void save_icon(const String &p_path, const Color &p_color) {
		Ref<Image> image = Image::create_empty(64, 64, false, Image::FORMAT_RGBA8);
		image->fill(p_color);
		REQUIRE(image->save_png(p_path) == OK);
	}

	String get_sword_uid_text() const { return ResourceUID::get_singleton()->id_to_text(sword_uid); }

	IconProject() {
		const String folder = TestUtils::get_temp_path("ref_texture_rect");
		DirAccess::make_dir_recursive_absolute(folder.path_join("icons"));
		old_resource_path = TestProjectSettingsInternalsAccessor::resource_path();
		TestProjectSettingsInternalsAccessor::resource_path() = folder;

		save_icon(SWORD, Color(0, 0, 1));
		save_icon(SHIELD, Color(1, 0, 0));
		sword_uid = ResourceUID::get_singleton()->create_id();
		ResourceUID::get_singleton()->add_id(sword_uid, SWORD);

		Ref<AudioStreamWAV> sound;
		sound.instantiate();
		REQUIRE(ResourceSaver::save(sound, "res://hit.tres") == OK);

		Node *root = memnew(Node);
		Ref<PackedScene> scene;
		scene.instantiate();
		scene->pack(root);
		memdelete(root);
		REQUIRE(ResourceSaver::save(scene, "res://level.tscn") == OK);
	}
	~IconProject() {
		ResourceUID::get_singleton()->remove_id(sword_uid);
		TestProjectSettingsInternalsAccessor::resource_path() = old_resource_path;
	}
};

struct MessageRecorder {
	ErrorHandlerList handler;
	Vector<String> messages; // Errors and warnings.

	static void _record(void *p_self, const char *, const char *, int, const char *p_error, const char *p_message, bool, ErrorHandlerType) {
		const String message = String::utf8(p_message);
		static_cast<MessageRecorder *>(p_self)->messages.push_back(message.is_empty() ? String::utf8(p_error) : message);
	}

	MessageRecorder() {
		handler.errfunc = _record;
		handler.userdata = this;
		add_error_handler(&handler);
		ERR_PRINT_OFF;
	}
	~MessageRecorder() {
		ERR_PRINT_ON;
		remove_error_handler(&handler);
	}
};

static bool shows(const RefTextureRect *p_node, const Color &p_color) {
	const Ref<Texture2D> texture = p_node->get_texture();
	return texture.is_valid() && texture->get_size() == Size2(64, 64) && texture->get_image()->get_pixel(32, 32).is_equal_approx(p_color);
}

TEST_CASE("[SceneTree][RefTextureRect] path_sets_texture") {
	const IconProject project;
	RefTextureRect *node = memnew(RefTextureRect);

	node->set_texture_path(SWORD);
	CHECK(shows(node, Color(0, 0, 1)));

	node->set_texture(Ref<Texture2D>());
	node->set_texture_path(project.get_sword_uid_text());
	CHECK(shows(node, Color(0, 0, 1)));

	memdelete(node);
}

TEST_CASE("[SceneTree][RefTextureRect] path_reads_resource") {
	const IconProject project;
	RefTextureRect *node = memnew(RefTextureRect);

	node->set_texture_path(SWORD);
	node->set_texture(ResourceLoader::load(SHIELD));
	CHECK(node->get_texture_path() == SHIELD);

	node->set_texture_path(project.get_sword_uid_text());
	CHECK(node->get_texture_path() == SWORD);

	node->set_texture_path(SHIELD);
	node->set_texture_path("icons/sword.png");
	CHECK(node->get_texture_path() == SWORD);

	memdelete(node);
}

TEST_CASE("[SceneTree][RefTextureRect] same_path_shares_texture") {
	const IconProject project;
	RefTextureRect *first = memnew(RefTextureRect);
	RefTextureRect *second = memnew(RefTextureRect);

	first->set_texture_path(SWORD);
	second->set_texture_path(SWORD);
	REQUIRE(first->get_texture().is_valid());
	CHECK(first->get_texture() == second->get_texture());

	memdelete(first);
	memdelete(second);
}

TEST_CASE("[SceneTree][RefTextureRect] wrong_path_clears_texture") {
	const IconProject project;
	const Ref<PackedScene> loaded_scene = ResourceLoader::load("res://level.tscn");
	REQUIRE(loaded_scene.is_valid());
	RefTextureRect *node = memnew(RefTextureRect);

	for (const char *path : { "res://icons/missing.png", "res://hit.tres", "res://level.tscn" }) {
		CAPTURE(path);
		node->set_texture_path(SWORD);
		REQUIRE(node->get_texture().is_valid());

		const MessageRecorder recorder;
		node->set_texture_path(path);
		CHECK(node->get_texture().is_null());
		CHECK(node->get_texture_path().is_empty());
		REQUIRE(recorder.messages.size() == 1);
		CHECK(recorder.messages[0] == vformat("Cannot set texture_path: \"%s\" does not exist or is not a Texture2D.", path));
	}

	memdelete(node);
}

TEST_CASE("[SceneTree][RefTextureRect] empty_path_clears_silently") {
	const IconProject project;
	RefTextureRect *node = memnew(RefTextureRect);
	node->set_texture_path(SWORD);
	REQUIRE(node->get_texture().is_valid());

	const MessageRecorder recorder;
	node->set_texture_path("");
	CHECK(node->get_texture().is_null());
	CHECK(recorder.messages.is_empty());

	memdelete(node);
}

TEST_CASE("[SceneTree][RefTextureRect] scene_saves_texture_only") {
	const IconProject project;
	const String path = "res://slot.tscn";
	{
		RefTextureRect *node = memnew(RefTextureRect);
		node->set_texture_path(SWORD);
		Ref<PackedScene> scene;
		scene.instantiate();
		REQUIRE(scene->pack(node) == OK);
		memdelete(node);
		REQUIRE(ResourceSaver::save(scene, path) == OK);
	}

	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.contains("\ntexture = ExtResource("));
	CHECK_FALSE(text.contains("texture_path"));

	const Ref<PackedScene> scene = ResourceLoader::load(path);
	REQUIRE(scene.is_valid());
	RefTextureRect *opened = Object::cast_to<RefTextureRect>(scene->instantiate());
	REQUIRE(opened);
	CHECK(shows(opened, Color(0, 0, 1)));
	CHECK(opened->get_texture_path() == SWORD);

	memdelete(opened);
}

} // namespace TestRefTextureRect
