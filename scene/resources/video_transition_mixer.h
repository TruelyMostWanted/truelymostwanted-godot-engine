/**************************************************************************/
/*  video_transition_mixer.h                                              */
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

#include "scene/resources/drawable_texture_2d.h"
#include "scene/resources/video_stream_transition.h"

class BlitMaterial;
class Shader;

// Mixes the pictures of two films into one, for one mode and one progress. Only on the main thread.
class VideoTransitionMixer {
	// Shared by all mixers, freed at the end of the engine.
	static Ref<Shader> crossfade_shader;
	static Ref<Shader> color_shader;
	static Ref<BlitMaterial> copy_material;
	static Ref<DrawableTexture2D> no_picture; // Transparent.

	VideoStreamTransition::Mode mode = VideoStreamTransition::MODE_CUT;
	Ref<ShaderMaterial> material; // Never the one of the transition, because `progress` is written into it.

	static void _set_up_target(Ref<DrawableTexture2D> &r_target, const Size2i &p_size);

public:
	// The own material is only used by MODE_SHADER, the color only by MODE_FADE_OUT_IN.
	void setup(VideoStreamTransition::Mode p_mode, const Color &p_color, const Ref<ShaderMaterial> &p_own_material);
	// Stretches both pictures to `p_size`. Null is a transparent picture, and a null target is created.
	void mix(const Ref<Texture2D> &p_old_picture, const Ref<Texture2D> &p_new_picture, float p_progress, const Size2i &p_size, Ref<DrawableTexture2D> &r_target) const;

	Ref<ShaderMaterial> get_material() const { return material; }

	// Copies a picture with its colors, also half transparent ones. A null target is created.
	static void copy(const Ref<Texture2D> &p_picture, const Size2i &p_size, Ref<DrawableTexture2D> &r_target);

	static void finish_shaders();
};
