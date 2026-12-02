/**************************************************************************/
/*  test_mask_2d.cpp                                                      */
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

TEST_FORCE_LINK(test_mask_2d)

#include "core/io/image.h"
#include "scene/2d/mask_2d.h"
#include "scene/resources/image_texture.h"

namespace TestMask2D {

TEST_CASE("[SceneTree][Mask2D] Defaults") {
	Mask2D *mask_2d = memnew(Mask2D);

	CHECK(mask_2d->get_mask().is_null());
	CHECK_EQ(mask_2d->get_mode(), Mask2D::MASK_MODE_ALPHA);
	CHECK_EQ(mask_2d->get_mask_transform(), Transform2D());
	CHECK_EQ(mask_2d->get_fit_margin(), 10.0);
	CHECK_EQ(mask_2d->get_clear_margin(), 10.0);
	CHECK_FALSE(mask_2d->is_using_mipmaps());

	memdelete(mask_2d);
}

TEST_CASE("[SceneTree][Mask2D] Modes") {
	Mask2D *mask_2d = memnew(Mask2D);

	for (int i = 0; i < 4; i++) {
		mask_2d->set_mode((Mask2D::MaskMode)i);
		CHECK_EQ((int)mask_2d->get_mode(), i);
	}

	ERR_PRINT_OFF;
	mask_2d->set_mode((Mask2D::MaskMode)4);
	ERR_PRINT_ON;
	CHECK_EQ(mask_2d->get_mode(), Mask2D::MASK_MODE_INVERTED_LUMINANCE);

	memdelete(mask_2d);
}

TEST_CASE("[SceneTree][Mask2D] Mask texture and transform") {
	Mask2D *mask_2d = memnew(Mask2D);

	Ref<ImageTexture> texture = ImageTexture::create_from_image(Image::create_empty(4, 4, false, Image::FORMAT_RGBA8));
	mask_2d->set_mask(texture);
	CHECK(mask_2d->get_mask() == texture);

	const Transform2D xform(0.5, Vector2(8, 4));
	mask_2d->set_mask_transform(xform);
	CHECK_EQ(mask_2d->get_mask_transform(), xform);

	SUBCASE("Null mask") {
		mask_2d->set_mask(Ref<Texture2D>());
		CHECK(mask_2d->get_mask().is_null());
	}

	SUBCASE("Property access") {
		mask_2d->set("mode", Mask2D::MASK_MODE_LUMINANCE);
		CHECK_EQ(mask_2d->get_mode(), Mask2D::MASK_MODE_LUMINANCE);
		CHECK(mask_2d->get("mask") == Variant(texture));
	}

	memdelete(mask_2d);
}

TEST_CASE("[SceneTree][Mask2D] Hidden material") {
	Mask2D *mask_2d = memnew(Mask2D);

	bool found = false;
	List<PropertyInfo> props;
	mask_2d->get_property_list(&props);
	for (const PropertyInfo &pi : props) {
		if (pi.name == "material" && (pi.usage & PROPERTY_USAGE_EDITOR)) {
			found = true;
		}
	}
	CHECK_FALSE(found);

	memdelete(mask_2d);
}

TEST_CASE("[SceneTree][Mask2D] Shader parameters") {
	Mask2D *mask_2d = memnew(Mask2D);
	Ref<ShaderMaterial> material = mask_2d->get_mask_material();
	REQUIRE(material.is_valid());

	CHECK_FALSE((bool)material->get_shader_parameter("has_mask"));
	CHECK_EQ((int)material->get_shader_parameter("mask_mode"), 0);

	Ref<ImageTexture> texture = ImageTexture::create_from_image(Image::create_empty(4, 4, false, Image::FORMAT_RGBA8));
	mask_2d->set_mask(texture);
	mask_2d->set_mode(Mask2D::MASK_MODE_LUMINANCE);
	CHECK((bool)material->get_shader_parameter("has_mask"));
	CHECK_EQ((int)material->get_shader_parameter("mask_mode"), (int)Mask2D::MASK_MODE_LUMINANCE);

	const Transform2D xform(0.0, Vector2(2, 2), 0.0, Vector2(10, 20));
	mask_2d->set_mask_transform(xform);
	const Transform2D inv = xform.affine_inverse();
	CHECK_EQ((Vector2)material->get_shader_parameter("inverse_x"), inv.columns[0]);
	CHECK_EQ((Vector2)material->get_shader_parameter("inverse_y"), inv.columns[1]);
	CHECK_EQ((Vector2)material->get_shader_parameter("inverse_origin"), inv.columns[2]);

	memdelete(mask_2d);
}

TEST_CASE("[SceneTree][Mask2D] Non-invertible transform is rejected") {
	Mask2D *mask_2d = memnew(Mask2D);
	const Transform2D xform(0.0, Vector2(2, 2), 0.0, Vector2(10, 20));
	mask_2d->set_mask_transform(xform);

	ERR_PRINT_OFF;
	mask_2d->set_mask_transform(Transform2D().scaled(Vector2()));
	ERR_PRINT_ON;
	CHECK_EQ(mask_2d->get_mask_transform(), xform);
	Vector2 inv_x = mask_2d->get_mask_material()->get_shader_parameter("inverse_x");
	CHECK(inv_x.is_finite());

	memdelete(mask_2d);
}

TEST_CASE("[SceneTree][Mask2D] External material is ignored") {
	Mask2D *mask_2d = memnew(Mask2D);

	ERR_PRINT_OFF;
	mask_2d->set_material(Ref<ShaderMaterial>(memnew(ShaderMaterial)));
	ERR_PRINT_ON;
	CHECK(mask_2d->get_material().is_null());
	CHECK(mask_2d->get_mask_material().is_valid());

	memdelete(mask_2d);
}

} // namespace TestMask2D
