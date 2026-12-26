/**************************************************************************/
/*  sky_blend.h                                                           */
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

#pragma once

#include "core/templates/rid.h"
#include "core/typedefs.h"
#include "servers/rendering/rendering_server_enums.h"

// The mix of a sky: a second sky material, drawn over the own one by a weight. One per sky of a renderer.
// The renderers draw a sky with their own code a second time. While that happens, `drawing` is true.
struct SkyBlend {
	enum LightUpdate {
		LIGHT_KEEP,
		LIGHT_IN_STEPS, // Over the next frames, as for every sky that changes.
		LIGHT_AT_ONCE, // In one long frame, as for a new sky material.
	};

	RID material; // Empty: no mix.
	float weight = 0.0;

	bool in_use = false; // Stays true until the light shows that the mix is over.
	bool visible = false; // The second material is drawn in this frame.
	bool drawing = false;

	// What the light of the sky shows.
	RID light_own;
	RID light_material;
	float light_weight = 0.0;

	void set(RID p_own, RID p_material, float p_weight) {
		if (!in_use) {
			if (p_material.is_null()) {
				return;
			}
			in_use = true;
			light_own = p_own;
			light_material = RID();
			light_weight = 0.0;
		}
		material = p_material;
		weight = p_weight > 0.0f ? MIN(p_weight, 1.0f) : 0.0f; // Not a number: 0.
	}

	// Call once before a sky is drawn. `p_usable`: the second material exists and its shader is valid.
	LightUpdate update(RID p_own, bool p_usable) {
		if (!in_use) {
			return LIGHT_KEEP;
		}
		visible = p_usable && weight > 0.0f;
		const RID now_material = visible ? material : RID();
		const float now_weight = visible ? weight : 0.0f;

		// How much of the light can stay: the part each old material still has.
		float kept = MIN(_get_share(light_own, light_own, light_material, light_weight), _get_share(light_own, p_own, now_material, now_weight));
		if (light_material != light_own) {
			kept += MIN(_get_share(light_material, light_own, light_material, light_weight), _get_share(light_material, p_own, now_material, now_weight));
		}

		LightUpdate result = LIGHT_KEEP;
		if (kept < 0.5f) {
			result = LIGHT_AT_ONCE;
		} else if (light_own != p_own || light_material != now_material || light_weight != now_weight) {
			result = LIGHT_IN_STEPS;
		}
		light_own = p_own;
		light_material = now_material;
		light_weight = now_weight;

		if (material.is_null()) {
			in_use = false;
			// Steps that still run would stop in a Quality sky.
			result = MAX(result, LIGHT_IN_STEPS);
		}
		return result;
	}

	// A Quality sky rebuilds all of its light at every change: in a mix that would be every frame.
	RSE::SkyMode limit_mode(RSE::SkyMode p_mode) const {
		return in_use && p_mode == RSE::SKY_MODE_QUALITY ? RSE::SKY_MODE_INCREMENTAL : p_mode;
	}

private:
	static float _get_share(RID p_searched, RID p_own, RID p_material, float p_weight) {
		return (p_searched == p_own ? 1.0f - p_weight : 0.0f) + (p_searched == p_material ? p_weight : 0.0f);
	}
};
