/**************************************************************************/
/*  sky_blend.cpp                                                         */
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

#include "servers/rendering/renderer_rd/environment/sky.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"

// The mix of two sky materials in Forward+ and Mobile, see SkyBlend. SkyRD draws the second material with the
// functions of the first one, between _begin_blend() and _end_blend().

using namespace RendererRD;

RD::PipelineColorBlendState SkyRD::_get_blend_state() {
	// second * weight + first * (1 - weight), the weight is the blend constant.
	RD::PipelineColorBlendState::Attachment attachment;
	attachment.enable_blend = true;
	attachment.src_color_blend_factor = RD::BLEND_FACTOR_CONSTANT_COLOR;
	attachment.dst_color_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
	attachment.color_blend_op = RD::BLEND_OP_ADD;
	attachment.src_alpha_blend_factor = RD::BLEND_FACTOR_CONSTANT_ALPHA;
	attachment.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
	attachment.alpha_blend_op = RD::BLEND_OP_ADD;

	RD::PipelineColorBlendState state;
	state.attachments.push_back(attachment);
	return state;
}

const SkyRD::SkyShaderData *SkyRD::_setup_blend(Sky *p_sky) {
	if (!p_sky || !p_sky->blend.in_use) {
		return nullptr;
	}

	// Null for a material that was freed, or that is no sky material.
	SkyMaterialData *material_data = static_cast<SkyMaterialData *>(MaterialStorage::get_singleton()->material_get_data(p_sky->blend.material, MaterialStorage::SHADER_TYPE_SKY));

	switch (p_sky->blend.update(p_sky->material, material_data && material_data->shader_data->valid)) {
		case SkyBlend::LIGHT_AT_ONCE:
			p_sky->processing_layer = 0;
			[[fallthrough]];
		case SkyBlend::LIGHT_IN_STEPS:
			p_sky->reflection.dirty = true;
			break;
		case SkyBlend::LIGHT_KEEP:
			break;
	}

	if (!p_sky->blend.visible) {
		return nullptr;
	}

	material_data->set_as_used();
	if (material_data->uniform_set_updated) {
		material_data->uniform_set_updated = false;
		p_sky->reflection.dirty = true;
	}
	return material_data->shader_data;
}

bool SkyRD::_begin_blend(RID p_env, bool p_background) {
	const RendererSceneRenderRD *scene_render = RendererSceneRenderRD::get_singleton();
	Sky *sky = get_sky(scene_render->environment_get_sky(p_env));
	if (!sky || !sky->blend.visible || sky->blend.drawing) {
		return false;
	}

	if (p_background) {
		// A plain color is drawn with the fog material, the sky only gives light.
		const RSE::EnvironmentBG background = scene_render->environment_get_background(p_env);
		if (background == RSE::ENV_BG_CLEAR_COLOR || background == RSE::ENV_BG_COLOR) {
			return false;
		}
	}

	sky->blend.drawing = true;
	blend_sky = sky;
	return true;
}

void SkyRD::_end_blend() {
	blend_sky->blend.drawing = false;
	blend_sky = nullptr;
}

// The half and quarter resolution passes have targets of their own or draw one after the other: no mix there.
bool SkyRD::_use_blend_pipeline(PipelineCacheRD *&r_pipeline) const {
	if (!blend_sky) {
		return false;
	}

	SkyMaterialData *material_data = static_cast<SkyMaterialData *>(MaterialStorage::get_singleton()->material_get_data(blend_sky->blend.material, MaterialStorage::SHADER_TYPE_SKY));
	ERR_FAIL_NULL_V(material_data, false);

	SkyShaderData *shader_data = material_data->shader_data;
	for (int version : { SKY_VERSION_BACKGROUND, SKY_VERSION_BACKGROUND_MULTIVIEW, SKY_VERSION_OCTMAP }) {
		if (r_pipeline == &shader_data->pipelines[version]) {
			r_pipeline = &shader_data->blend_pipelines[version];
			return true;
		}
	}
	return false;
}

void SkyRD::sky_set_blend(RID p_sky, RID p_material, float p_weight) {
	Sky *sky = get_sky(p_sky);
	ERR_FAIL_NULL(sky);

	sky->blend.set(sky->material, p_material, p_weight);
}
