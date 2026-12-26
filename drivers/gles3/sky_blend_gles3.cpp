/**************************************************************************/
/*  sky_blend_gles3.cpp                                                   */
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

#include "drivers/gles3/rasterizer_scene_gles3.h"

#ifdef GLES3_ENABLED

// The mix of two sky materials in Compatibility, see SkyBlend. The scene draws the second material with the
// functions of the first one, between _begin_sky_blend() and _end_sky_blend().

const GLES3::SkyShaderData *RasterizerSceneGLES3::_setup_sky_blend(Sky *p_sky) {
	if (!p_sky || !p_sky->blend.in_use) {
		return nullptr;
	}

	// Null for a material that was freed, or that is no sky material.
	GLES3::SkyMaterialData *material_data = static_cast<GLES3::SkyMaterialData *>(GLES3::MaterialStorage::get_singleton()->material_get_data(p_sky->blend.material, RSE::SHADER_SKY));

	switch (p_sky->blend.update(p_sky->material, material_data && material_data->shader_data->valid)) {
		case SkyBlend::LIGHT_AT_ONCE:
			p_sky->processing_layer = 0;
			[[fallthrough]];
		case SkyBlend::LIGHT_IN_STEPS:
			p_sky->reflection_dirty = true;
			break;
		case SkyBlend::LIGHT_KEEP:
			break;
	}

	if (!p_sky->blend.visible) {
		return nullptr;
	}

	if (material_data->uniform_set_updated) {
		material_data->uniform_set_updated = false;
		p_sky->reflection_dirty = true;
	}
	return material_data->shader_data;
}

bool RasterizerSceneGLES3::_begin_sky_blend(RID p_env, bool p_background) {
	Sky *sky = sky_owner.get_or_null(environment_get_sky(p_env));
	if (!sky || !sky->blend.visible || sky->blend.drawing) {
		return false;
	}

	if (p_background) {
		// A plain color is drawn with the fog material, the sky only gives light.
		const RSE::EnvironmentBG background = environment_get_background(p_env);
		if (background == RSE::ENV_BG_CLEAR_COLOR || background == RSE::ENV_BG_COLOR) {
			return false;
		}
	}

	// second * weight + first * (1 - weight), the weight is the blend color.
	const float weight = sky->blend.weight;
	glBlendColor(weight, weight, weight, weight);
	glBlendEquation(GL_FUNC_ADD);
	glBlendFunc(GL_CONSTANT_COLOR, GL_ONE_MINUS_CONSTANT_COLOR);
	scene_state.enable_gl_blend(true);

	sky->blend.drawing = true;
	return true;
}

void RasterizerSceneGLES3::_end_sky_blend(RID p_env) {
	sky_owner.get_or_null(environment_get_sky(p_env))->blend.drawing = false;

	// The state the scene sets before its opaque objects. A sky is never drawn with a transparent background.
	scene_state.enable_gl_blend(false);
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
	scene_state.current_blend_mode = GLES3::SceneShaderData::BLEND_MODE_MIX;
}

void RasterizerSceneGLES3::sky_set_blend(RID p_sky, RID p_material, float p_weight) {
	Sky *sky = sky_owner.get_or_null(p_sky);
	ERR_FAIL_NULL(sky);

	sky->blend.set(sky->material, p_material, p_weight);
}

#endif // GLES3_ENABLED
