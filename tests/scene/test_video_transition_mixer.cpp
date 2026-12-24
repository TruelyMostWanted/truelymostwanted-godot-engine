/**************************************************************************/
/*  test_video_transition_mixer.cpp                                       */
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

TEST_FORCE_LINK(test_video_transition_mixer)

#include "scene/resources/image_texture.h"
#include "scene/resources/video_transition_mixer.h"

namespace TestVideoTransitionMixer {

// There is no renderer here: sizes and values are tested, the colors are in the test project.

static Ref<ImageTexture> make_picture(int p_width, int p_height) {
	return ImageTexture::create_from_image(Image::create_empty(p_width, p_height, false, Image::FORMAT_RGBA8));
}

TEST_CASE("[VideoStreamTransition][VideoTransitionMixer] REQ-2 REQ-37 Each mode gives a picture of the wanted size") {
	Ref<ShaderMaterial> own_material;
	own_material.instantiate();
	for (int i = 0; i < VideoStreamTransition::MODE_MAX; i++) {
		VideoTransitionMixer mixer;
		mixer.setup((VideoStreamTransition::Mode)i, Color(1, 0, 0), own_material);
		Ref<DrawableTexture2D> target;
		mixer.mix(make_picture(16, 8), make_picture(32, 32), 0.0f, Size2i(32, 32), target);
		REQUIRE(target.is_valid());
		CHECK(target->get_size() == Size2(32, 32));

		// The same texture goes on, also with another size.
		const Ref<DrawableTexture2D> first_target = target;
		mixer.mix(make_picture(16, 8), Ref<Texture2D>(), 1.0f, Size2i(16, 8), target);
		CHECK(target == first_target);
		CHECK(target->get_size() == Size2(16, 8));
		mixer.mix(Ref<Texture2D>(), make_picture(16, 8), 0.5f, Size2i(16, 8), target);
		CHECK(target->get_size() == Size2(16, 8));
	}
}

TEST_CASE("[VideoStreamTransition][VideoTransitionMixer] REQ-12 The color and the progress reach the shader") {
	VideoTransitionMixer mixer;
	mixer.setup(VideoStreamTransition::MODE_FADE_OUT_IN, Color(1, 0.5, 0, 0.5), Ref<ShaderMaterial>());
	Ref<DrawableTexture2D> target;
	mixer.mix(make_picture(8, 8), make_picture(8, 8), 0.25f, Size2i(8, 8), target);
	REQUIRE(mixer.get_material().is_valid());
	CHECK(mixer.get_material()->get_shader_parameter("color") == Variant(Color(1, 0.5, 0, 0.5)));
	CHECK(double(mixer.get_material()->get_shader_parameter("progress")) == 0.25);
}

TEST_CASE("[VideoStreamTransition][VideoTransitionMixer] REQ-13 Each mixer has its own copy of the material") {
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code("shader_type texture_blit; uniform float progress; uniform float softness; void blit() { COLOR0 = vec4(progress * softness); }");
	Ref<ShaderMaterial> own_material;
	own_material.instantiate();
	own_material->set_shader(shader);
	own_material->set_shader_parameter("softness", 0.5);

	VideoTransitionMixer mixer;
	VideoTransitionMixer other_mixer;
	mixer.setup(VideoStreamTransition::MODE_SHADER, Color(), own_material);
	other_mixer.setup(VideoStreamTransition::MODE_SHADER, Color(), own_material);
	Ref<DrawableTexture2D> target;
	Ref<DrawableTexture2D> other_target;
	mixer.mix(make_picture(8, 8), make_picture(8, 8), 0.25f, Size2i(8, 8), target);
	other_mixer.mix(make_picture(8, 8), make_picture(8, 8), 0.75f, Size2i(8, 8), other_target);

	CHECK(target != other_target);
	CHECK(double(mixer.get_material()->get_shader_parameter("progress")) == 0.25);
	CHECK(double(other_mixer.get_material()->get_shader_parameter("progress")) == 0.75);
	CHECK(double(mixer.get_material()->get_shader_parameter("softness")) == 0.5);
	CHECK(mixer.get_material()->get_shader() == shader);
	CHECK(own_material->get_shader_parameter("progress").get_type() == Variant::NIL);
}

TEST_CASE("[VideoStreamTransition][VideoTransitionMixer] REQ-50 The built-in shaders exist once, and a cut needs none") {
	VideoTransitionMixer mixer;
	VideoTransitionMixer other_mixer;
	mixer.setup(VideoStreamTransition::MODE_CROSSFADE, Color(), Ref<ShaderMaterial>());
	other_mixer.setup(VideoStreamTransition::MODE_CROSSFADE, Color(), Ref<ShaderMaterial>());
	CHECK(mixer.get_material() != other_mixer.get_material());
	CHECK(mixer.get_material()->get_shader() == other_mixer.get_material()->get_shader());
	CHECK(mixer.get_material()->get_shader()->get_mode() == Shader::MODE_TEXTURE_BLIT);
	mixer.setup(VideoStreamTransition::MODE_CUT, Color(), Ref<ShaderMaterial>());
	CHECK(mixer.get_material().is_null());
}

} // namespace TestVideoTransitionMixer
