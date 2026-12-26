/**************************************************************************/
/*  test_drawable_texture_2d.cpp                                          */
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

TEST_FORCE_LINK(test_drawable_texture_2d)

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_saver.h"
#include "scene/resources/drawable_texture_2d.h"
#include "scene/resources/paint_picture.h"
#include "servers/rendering/dummy/storage/texture_storage.h"
#include "servers/rendering/rendering_server.h"
#include "tests/signal_watcher.h"
#include "tests/test_tools.h"
#include "tests/test_utils.h"

// The tests run without graphics, so the pixels of the texture itself are checked in the test project.
namespace TestDrawableTexture2D {

static Ref<DrawableTexture2D> _make_texture(const Ref<PaintPicture> &p_picture) {
	Ref<DrawableTexture2D> texture;
	texture.instantiate();
	texture->set_picture(p_picture);
	return texture;
}

// How often the texture waits for the next frame to send its changes.
static int _count_waiting(const Ref<DrawableTexture2D> &p_texture) {
	List<Object::Connection> connections;
	RenderingServer::get_singleton()->get_signal_connection_list("frame_pre_draw", &connections);
	int count = 0;
	for (const Object::Connection &connection : connections) {
		if (connection.callable.get_object() == p_texture.ptr()) {
			count++;
		}
	}
	return count;
}

// What SIGNAL_CHECK expects for one emission.
static Array _one_emission() {
	Array result;
	result.push_back(Array());
	return result;
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-2: a picture gives the texture its size and the format RGBA8") {
	Ref<DrawableTexture2D> texture;
	texture.instantiate();
	CHECK(texture->get_picture().is_null());
	texture->setup(8, 8, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8_SRGB, Color(1, 1, 1), true);
	const RID rid = texture->get_rid();
	SIGNAL_WATCH(texture.ptr(), "changed");

	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(5, 3), Color(1, 0, 0));
	texture->set_picture(picture);
	CHECK(texture->get_picture() == picture);
	CHECK(texture->get_width() == 5);
	CHECK(texture->get_height() == 3);
	CHECK(texture->get_drawable_format() == DrawableTexture2D::DRAWABLE_FORMAT_RGBA8);
	CHECK(texture->get_format() == Image::FORMAT_RGBA8);
	CHECK_MESSAGE(texture->get_use_mipmaps(), "Mipmaps stay on.");
	CHECK_MESSAGE(texture->get_rid() == rid, "Everything that shows the texture keeps showing it.");
	SIGNAL_CHECK("changed", _one_emission());

	texture->set_picture(picture);
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(texture.ptr(), "changed");
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-6, REQ-24: a float format or a picture without a layer changes nothing") {
	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(5, 3));
	const DrawableTexture2D::DrawableFormat formats[] = { DrawableTexture2D::DRAWABLE_FORMAT_RGBAH, DrawableTexture2D::DRAWABLE_FORMAT_RGBAF };
	for (const DrawableTexture2D::DrawableFormat format : formats) {
		Ref<DrawableTexture2D> texture;
		texture.instantiate();
		texture->setup(8, 6, format);
		ERR_PRINT_OFF;
		texture->set_picture(picture);
		ERR_PRINT_ON;
		CHECK(texture->get_picture().is_null());
		CHECK(texture->get_drawable_format() == format);
		CHECK(texture->get_width() == 8);
		CHECK(texture->get_height() == 6);
	}

	Ref<DrawableTexture2D> texture = _make_texture(picture);
	Ref<PaintPicture> without_layer;
	without_layer.instantiate();
	ERR_PRINT_OFF;
	texture->set_picture(without_layer);
	texture->set_drawable_format(DrawableTexture2D::DRAWABLE_FORMAT_RGBAF);
	ERR_PRINT_ON;
	CHECK(texture->get_picture() == picture);
	CHECK(texture->get_drawable_format() == DrawableTexture2D::DRAWABLE_FORMAT_RGBA8);
	CHECK(texture->get_width() == 5);
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-23, REQ-26: the changes of one frame are sent once") {
	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(8, 8));
	Ref<DrawableTexture2D> texture = _make_texture(picture);
	CHECK_MESSAGE(_count_waiting(texture) == 0, "A new picture is sent at once.");
	SIGNAL_WATCH(texture.ptr(), "property_list_changed");
	SIGNAL_WATCH(texture.ptr(), "changed");

	picture->get_layer(0)->fill_rectangle(Rect2i(0, 0, 2, 2), Color(1, 0, 0));
	picture->get_layer(0)->fill_rectangle(Rect2i(4, 4, 2, 2), Color(0, 1, 0));
	CHECK(_count_waiting(texture) == 1);
	CHECK_MESSAGE(texture->get_pending_region() == Rect2i(0, 0, 6, 6), "Only the part around both changes.");
	RenderingServer::get_singleton()->emit_signal("frame_pre_draw");
	CHECK(_count_waiting(texture) == 0);
	CHECK(texture->get_pending_region() == Rect2i());

	picture->get_layer(0)->fill_rectangle(Rect2i(1, 1, 1, 1), Color(0, 0, 1));
	CHECK(_count_waiting(texture) == 1);
	CHECK(texture->get_pending_region() == Rect2i(1, 1, 1, 1));
	RenderingServer::get_singleton()->emit_signal("frame_pre_draw");
	CHECK(_count_waiting(texture) == 0);

	SIGNAL_CHECK_FALSE("property_list_changed");
	SIGNAL_CHECK_FALSE("changed");
	SIGNAL_UNWATCH(texture.ptr(), "changed");
	SIGNAL_UNWATCH(texture.ptr(), "property_list_changed");
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-4: null and setup end the link to the picture") {
	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(5, 3));
	Ref<DrawableTexture2D> texture = _make_texture(picture);
	texture->set_picture(Ref<PaintPicture>());
	CHECK(texture->get_picture().is_null());
	CHECK(texture->get_width() == 5);
	picture->get_layer(0)->fill_rectangle(Rect2i(0, 0, 1, 1), Color(1, 0, 0));
	CHECK(_count_waiting(texture) == 0);

	texture->set_picture(picture);
	ERR_PRINT_OFF;
	texture->setup(0, 4, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8);
	ERR_PRINT_ON;
	CHECK_MESSAGE(texture->get_picture() == picture, "A wrong size changes nothing.");
	texture->setup(4, 4, DrawableTexture2D::DRAWABLE_FORMAT_RGBAH);
	CHECK(texture->get_picture().is_null());
	CHECK(texture->get_width() == 4);
	CHECK(texture->get_drawable_format() == DrawableTexture2D::DRAWABLE_FORMAT_RGBAH);
	picture->get_layer(0)->fill_rectangle(Rect2i(0, 0, 1, 1), Color(0, 1, 0));
	CHECK(_count_waiting(texture) == 0);
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-4: null and setup end the link while a change waits for the frame") {
	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(5, 3));
	Ref<DrawableTexture2D> texture = _make_texture(picture);
	ErrorDetector errors;

	picture->get_layer(0)->fill_rectangle(Rect2i(0, 0, 1, 1), Color(1, 0, 0));
	REQUIRE(_count_waiting(texture) == 1);
	texture->set_picture(Ref<PaintPicture>());
	CHECK(texture->get_picture().is_null());
	CHECK(texture->get_width() == 5);
	RenderingServer::get_singleton()->emit_signal("frame_pre_draw");
	CHECK(_count_waiting(texture) == 0);

	texture->set_picture(picture);
	picture->get_layer(0)->fill_rectangle(Rect2i(4, 2, 1, 1), Color(0, 1, 0));
	REQUIRE(_count_waiting(texture) == 1);
	texture->setup(2, 2, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8);
	CHECK(texture->get_picture().is_null());
	CHECK(texture->get_width() == 2);
	RenderingServer::get_singleton()->emit_signal("frame_pre_draw");
	CHECK(_count_waiting(texture) == 0);
	CHECK(texture->get_width() == 2);
	CHECK_FALSE(errors.has_error);
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-23: a blit accepts painted, missing and own sources") {
	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(4, 4));
	Ref<DrawableTexture2D> source = _make_texture(picture);
	Ref<DrawableTexture2D> target;
	target.instantiate();
	target->setup(4, 4, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8);
	const Rect2i whole = Rect2i(0, 0, 4, 4);
	TypedArray<Texture2D> sources;
	sources.push_back(source);
	sources.push_back(Ref<Texture2D>());

	picture->get_layer(0)->fill_rectangle(whole, Color(1, 0, 0));
	{
		ErrorDetector errors;
		target->blit_rect(whole, source);
		target->blit_rect(whole, Ref<Texture2D>());
		target->blit_rect_multi(whole, sources, TypedArray<DrawableTexture2D>());
		CHECK_FALSE(errors.has_error);
	}

	picture->get_layer(0)->fill_rectangle(whole, Color(0, 1, 0));
	ErrorDetector errors;
	ERR_PRINT_OFF;
	source->blit_rect(whole, source);
	CHECK(errors.has_error);
	errors.clear();
	source->blit_rect_multi(whole, sources, TypedArray<DrawableTexture2D>());
	ERR_PRINT_ON;
	CHECK(errors.has_error);
	CHECK(source->get_picture() == picture);
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-2: the picture and the mipmap setting are saved") {
	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(5, 3), Color(0, 0, 1));
	picture->add_layer()->set_name("Star");
	picture->get_layer(1)->fill_rectangle(Rect2i(1, 1, 2, 2), Color(1, 1, 0));
	Ref<DrawableTexture2D> texture = _make_texture(picture);
	texture->set_use_mipmaps(true);

	const String paths[] = { TestUtils::get_temp_path("drawable_texture.tres"), TestUtils::get_temp_path("drawable_texture.res") };
	for (const String &path : paths) {
		REQUIRE(ResourceSaver::save(texture, path) == OK);
		const Ref<DrawableTexture2D> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(loaded.is_valid());
		REQUIRE(loaded->get_picture().is_valid());
		CHECK(loaded->get_picture() != picture);
		CHECK(loaded->get_width() == 5);
		CHECK(loaded->get_height() == 3);
		CHECK(loaded->get_use_mipmaps());
		CHECK(loaded->get_picture()->get_layer_count() == 2);
		CHECK(loaded->get_picture()->get_image()->get_data() == picture->get_image()->get_data());
	}
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-4, REQ-14: the editor can take back the first picture") {
	Ref<DrawableTexture2D> texture;
	texture.instantiate();
	CHECK_FALSE(texture->is_drawn_on());

	SUBCASE("Not drawn on") {
		const DrawableTexture2D::StateBeforePicture state = texture->get_state_before_picture();
		texture->set_picture(PaintPicture::create(Vector2i(8, 4)));
		CHECK(texture->is_drawn_on());
		texture->take_back_picture(state);
		CHECK_FALSE(texture->is_drawn_on());
		CHECK(texture->get_picture().is_null());
		CHECK(texture->get_size() == Size2(64, 64));
	}
	SUBCASE("Drawn by code") {
		texture->setup(16, 8, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8_SRGB, Color(1, 0, 0));
		const DrawableTexture2D::StateBeforePicture state = texture->get_state_before_picture();
		const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(16, 8), Color(1, 0, 0));
		texture->set_picture(picture);
		CHECK(texture->get_drawable_format() == DrawableTexture2D::DRAWABLE_FORMAT_RGBA8);
		texture->take_back_picture(state);
		CHECK(texture->is_drawn_on());
		CHECK(texture->get_picture().is_null());
		CHECK(texture->get_size() == Size2(16, 8));
		CHECK(texture->get_drawable_format() == DrawableTexture2D::DRAWABLE_FORMAT_RGBA8_SRGB);
		picture->get_layer(0)->fill_rectangle(Rect2i(0, 0, 2, 2), Color(0, 1, 0)); // Nothing happens to the texture.
	}
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-5: a video covers the picture, but does not take it away") {
	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(5, 3), Color(0, 0, 1));
	Ref<DrawableTexture2D> texture = _make_texture(picture);
	CHECK(texture->is_own_size());
	texture->setup_for_video(Size2i(16, 9));
	CHECK(texture->get_picture() == picture);
	CHECK(texture->get_width() == 5);
	CHECK(texture->get_height() == 3);
	CHECK(texture->is_set_up_for_video());
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-5: unpainted_texture_check, a video over a painted picture is not saved") {
	const Ref<PaintPicture> picture = PaintPicture::create(Vector2i(5, 3), Color(0, 0, 1));
	picture->get_layer(0)->fill_rectangle(Rect2i(1, 1, 2, 2), Color(1, 1, 0));
	const Vector<uint8_t> painted_pixels = picture->get_image()->get_data();
	Ref<DrawableTexture2D> texture = _make_texture(picture);

	// The renderer of the tests draws nothing, so the frame of the video is put into its texture by hand.
	texture->setup_for_video(Size2i(16, 9));
	Ref<Image> frame = Image::create_empty(5, 3, false, Image::FORMAT_RGBA8);
	frame->fill(Color(1, 0, 0));
	REQUIRE(RendererDummy::TextureStorage::get_singleton());
	RendererDummy::TextureStorage::get_singleton()->texture_2d_initialize(texture->get_rid(), frame);
	REQUIRE(texture->get_image().is_valid());
	REQUIRE(texture->get_image()->get_data() == frame->get_data());

	const String path = TestUtils::get_temp_path("drawable_texture_with_video.tres");
	REQUIRE(ResourceSaver::save(texture, path) == OK);
	CHECK_MESSAGE(FileAccess::get_file_as_string(path).count("type=\"Image\"") == 1, "Only the image of the painted layer.");
	const Ref<DrawableTexture2D> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	REQUIRE(loaded->get_picture().is_valid());
	CHECK(loaded->get_size() == Size2(5, 3));
	CHECK(loaded->get_picture()->get_layer_count() == 1);
	CHECK(loaded->get_picture()->get_image()->get_data() == painted_pixels);
}

TEST_CASE("[SceneTree][DrawableTexture2D] Only setup() fixes the size for a video, a picture does not") {
	Ref<DrawableTexture2D> texture;
	texture.instantiate();

	SUBCASE("Without setup()") {
		texture->set_picture(PaintPicture::create(Vector2i(5, 3)));
		texture->set_picture(Ref<PaintPicture>());
		CHECK(texture->get_size() == Size2(5, 3)); // The pixels stay visible.
		CHECK_FALSE(texture->is_own_size());
		texture->setup_for_video(Size2i(16, 9));
		CHECK(texture->get_size() == Size2(16, 9));
	}
	SUBCASE("After setup()") {
		texture->set_picture(PaintPicture::create(Vector2i(5, 3)));
		texture->setup(8, 4, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8);
		CHECK(texture->get_picture().is_null());
		texture->setup_for_video(Size2i(16, 9));
		CHECK(texture->get_size() == Size2(8, 4));
	}
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-5: without a picture, the file stays empty") {
	Ref<DrawableTexture2D> texture;
	texture.instantiate();
	texture->setup(8, 8, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8, Color(1, 0, 0), true);
	const String path = TestUtils::get_temp_path("drawable_texture_without_picture.tres");
	REQUIRE(ResourceSaver::save(texture, path) == OK);
	const String text = FileAccess::get_file_as_string(path);
	CHECK(text.contains("DrawableTexture2D"));
	CHECK_FALSE(text.contains("picture ="));
	CHECK_FALSE(text.contains("mipmaps"));
	CHECK_FALSE(text.contains("Image"));

	const Ref<DrawableTexture2D> loaded = ResourceLoader::load(path, "", ResourceFormatLoader::CACHE_MODE_IGNORE);
	REQUIRE(loaded.is_valid());
	CHECK(loaded->get_picture().is_null());
}

} // namespace TestDrawableTexture2D
