/**************************************************************************/
/*  test_drawable_texture_2d_editor_plugin.cpp                            */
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

TEST_FORCE_LINK(test_drawable_texture_2d_editor_plugin)

#ifdef TOOLS_ENABLED

#include "editor/scene/texture/drawable_texture_2d_editor_plugin.h"
#include "editor/scene/texture/texture_editor_plugin.h"
#include "scene/resources/paint_picture.h"

namespace TestDrawableTexture2DEditorPlugin {

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-25: Edit says why a drawn texture is too large") {
	Ref<DrawableTexture2D> texture;
	texture.instantiate();

	SUBCASE("The largest size can be painted") {
		texture->setup(PaintPicture::MAX_SIZE, 1, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8);
		CHECK(PaintWindow::get_not_paintable_reason(texture).is_empty());
	}
	SUBCASE("Too wide") {
		texture->setup(PaintPicture::MAX_SIZE + 1, 2, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8);
		const String reason = PaintWindow::get_not_paintable_reason(texture);
		CHECK(reason.contains("4097 x 2 px"));
		CHECK(reason.contains("up to 4096 px"));
	}
	SUBCASE("Too high") {
		texture->setup(2, PaintPicture::MAX_SIZE + 1, DrawableTexture2D::DRAWABLE_FORMAT_RGBA8_SRGB);
		CHECK(PaintWindow::get_not_paintable_reason(texture).contains("2 x 4097 px"));
	}
	SUBCASE("A new texture has no reason") {
		CHECK(PaintWindow::get_not_paintable_reason(texture).is_empty());
	}
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-6: Edit says why a texture with float colors is not painted") {
	Ref<DrawableTexture2D> texture;
	texture.instantiate();
	texture->setup(8, 6, DrawableTexture2D::DRAWABLE_FORMAT_RGBAH);
	CHECK(PaintWindow::get_not_paintable_reason(texture).contains("RGBAH"));
	texture->setup(8, 6, DrawableTexture2D::DRAWABLE_FORMAT_RGBAF);
	CHECK(PaintWindow::get_not_paintable_reason(texture).contains("RGBAF"));
}

TEST_CASE("[SceneTree][DrawableTexture2D] REQ-1: a texture without pixels has a preview in the inspector") {
	Ref<DrawableTexture2D> texture;
	texture.instantiate();
	Ref<EditorInspectorPluginTexture> plugin;
	plugin.instantiate();
	CHECK_FALSE(texture->is_drawn_on());
	CHECK(plugin->can_handle(texture.ptr()));
	CHECK_MESSAGE(!texture->is_drawn_on(), "Looking at it does not draw on it.");
}

} // namespace TestDrawableTexture2DEditorPlugin

#endif // TOOLS_ENABLED
