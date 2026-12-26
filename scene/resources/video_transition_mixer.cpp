/**************************************************************************/
/*  video_transition_mixer.cpp                                            */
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

#include "video_transition_mixer.h"

#include "scene/resources/blit_material.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"

// Colors are mixed by their alpha, so a transparent pixel does not darken the other picture.
static const char *COMMON_CODE = R"(
shader_type texture_blit;
render_mode blend_disabled;

uniform sampler2D old_picture : hint_blit_source0;
uniform sampler2D new_picture : hint_blit_source1;
uniform float progress;
uniform vec4 color;

vec4 mix_by_alpha(vec4 from, vec4 to, float weight) {
	float alpha = mix(from.a, to.a, weight);
	vec3 rgb = mix(from.rgb * from.a, to.rgb * to.a, weight);
	return vec4(alpha > 0.0 ? rgb / alpha : vec3(0.0), alpha);
}
)";

static const char *CROSSFADE_CODE = R"(
void blit() {
	COLOR0 = mix_by_alpha(texture(old_picture, UV), texture(new_picture, UV), progress);
}
)";

static const char *COLOR_CODE = R"(
void blit() {
	vec4 picture = progress < 0.5 ? texture(old_picture, UV) : texture(new_picture, UV);
	COLOR0 = mix_by_alpha(color, picture, abs(progress * 2.0 - 1.0));
}
)";

Ref<Shader> VideoTransitionMixer::crossfade_shader;
Ref<Shader> VideoTransitionMixer::color_shader;
Ref<BlitMaterial> VideoTransitionMixer::copy_material;
Ref<DrawableTexture2D> VideoTransitionMixer::no_picture;

static Ref<Shader> _get_shared_shader(Ref<Shader> &r_shader, const char *p_code) {
	if (r_shader.is_null()) {
		r_shader.instantiate();
		r_shader->set_code(String(COMMON_CODE) + p_code);
	}
	return r_shader;
}

void VideoTransitionMixer::_set_up_target(Ref<DrawableTexture2D> &r_target, const Size2i &p_size) {
	if (r_target.is_null()) {
		r_target.instantiate();
	} else if (Size2i(r_target->get_size()) == p_size) {
		return;
	}
	r_target->setup_for_video(p_size);
}

void VideoTransitionMixer::setup(VideoStreamTransition::Mode p_mode, const Color &p_color, const Ref<ShaderMaterial> &p_own_material) {
	mode = p_mode;
	material.unref();
	switch (mode) {
		case VideoStreamTransition::MODE_CROSSFADE: {
			material.instantiate();
			material->set_shader(_get_shared_shader(crossfade_shader, CROSSFADE_CODE));
		} break;
		case VideoStreamTransition::MODE_FADE_OUT_IN: {
			material.instantiate();
			material->set_shader(_get_shared_shader(color_shader, COLOR_CODE));
			material->set_shader_parameter("color", p_color);
		} break;
		case VideoStreamTransition::MODE_SHADER: {
			ERR_FAIL_COND(p_own_material.is_null());
			material = p_own_material->duplicate();
		} break;
		case VideoStreamTransition::MODE_CUT:
		case VideoStreamTransition::MODE_MAX:
			break;
	}
}

void VideoTransitionMixer::mix(const Ref<Texture2D> &p_old_picture, const Ref<Texture2D> &p_new_picture, float p_progress, const Size2i &p_size, Ref<DrawableTexture2D> &r_target) const {
	ERR_FAIL_COND(p_size.width <= 0 || p_size.height <= 0);
	if (no_picture.is_null()) {
		_set_up_target(no_picture, Size2i(1, 1));
	}
	const Ref<Texture2D> old_picture = p_old_picture.is_valid() ? p_old_picture : Ref<Texture2D>(no_picture);
	const Ref<Texture2D> new_picture = p_new_picture.is_valid() ? p_new_picture : Ref<Texture2D>(no_picture);
	if (material.is_null()) {
		copy(p_progress < 0.5f ? old_picture : new_picture, p_size, r_target);
		return;
	}

	_set_up_target(r_target, p_size);
	if (mode == VideoStreamTransition::MODE_SHADER) {
		// An own shader may blend with what is there. That must not be the picture of the last frame.
		copy(no_picture, p_size, r_target);
	}
	material->set_shader_parameter("progress", p_progress);
	r_target->blit_rect_multi(Rect2i(Point2i(), p_size), { old_picture, new_picture }, TypedArray<DrawableTexture2D>(), Color(1, 1, 1, 1), 0, material);
}

void VideoTransitionMixer::copy(const Ref<Texture2D> &p_picture, const Size2i &p_size, Ref<DrawableTexture2D> &r_target) {
	ERR_FAIL_COND(p_picture.is_null() || p_size.width <= 0 || p_size.height <= 0);
	if (copy_material.is_null()) {
		copy_material.instantiate();
		copy_material->set_blend_mode(BlitMaterial::BLEND_MODE_DISABLED);
	}
	_set_up_target(r_target, p_size);
	r_target->blit_rect(Rect2i(Point2i(), p_size), p_picture, Color(1, 1, 1, 1), 0, copy_material);
}

void VideoTransitionMixer::finish_shaders() {
	crossfade_shader.unref();
	color_shader.unref();
	copy_material.unref();
	no_picture.unref();
}
