/**************************************************************************/
/*  video_stream_transition.h                                             */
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

#include "core/io/resource.h"
#include "core/variant/binder_common.h"
#include "scene/resources/material.h"

// Describes how a video player changes from one film to the next. It knows neither the films
// nor the progress of a change, so many players can share one file.
class VideoStreamTransition : public Resource {
	GDCLASS(VideoStreamTransition, Resource);

public:
	enum Mode {
		MODE_CUT,
		MODE_CROSSFADE,
		MODE_FADE_OUT_IN,
		MODE_SHADER,
		MODE_MAX,
	};

private:
	Mode mode = MODE_CROSSFADE;
	float duration = 1.0f;
	float fade_out_duration = 1.0f;
	float fade_in_duration = 1.0f;
	Color color = Color(0, 0, 0, 1);
	Ref<ShaderMaterial> material;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_mode(Mode p_mode);
	Mode get_mode() const;

	void set_duration(float p_duration);
	float get_duration() const;

	void set_fade_out_duration(float p_duration);
	float get_fade_out_duration() const;

	void set_fade_in_duration(float p_duration);
	float get_fade_in_duration() const;

	void set_color(const Color &p_color);
	Color get_color() const;

	void set_material(const Ref<ShaderMaterial> &p_material);
	Ref<ShaderMaterial> get_material() const;

	// Not bound. Whether `material` can mix two pictures: it has a shader of the type `texture_blit`.
	bool is_material_usable() const;
};

VARIANT_ENUM_CAST(VideoStreamTransition::Mode);
