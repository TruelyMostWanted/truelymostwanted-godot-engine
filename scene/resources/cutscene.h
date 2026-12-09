/**************************************************************************/
/*  cutscene.h                                                            */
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
#include "core/templates/hash_map.h"
#include "core/variant/binder_common.h"

// A thin descriptor of a linear, skippable sequence: an animation in the current scene, an animation of a scene
// that is instanced for it, or a pre-rendered video. The timeline stays in the Animation or the VideoStream;
// CutscenePlayer plays it, skips it and points the SubtitlePlayer at the clock.
class Cutscene : public Resource {
	GDCLASS(Cutscene, Resource);

public:
	enum Source {
		SOURCE_NONE,
		SOURCE_ANIMATION,
		SOURCE_SCENE,
		SOURCE_VIDEO,
		SOURCE_MAX,
	};

private:
	String scene_path;
	StringName animation;
	String video_path;
	PackedStringArray video_audio_locales;
	bool skippable = true;
	double skip_hold_time = 0.0;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	static HashMap<StringName, double> _read_scene_animations(const String &p_scene_path, StringName &r_autoplay);

public:
	void set_scene_path(const String &p_path);
	String get_scene_path() const { return scene_path; }
	void set_animation(const StringName &p_animation);
	StringName get_animation() const { return animation; }
	void set_video_path(const String &p_path);
	String get_video_path() const { return video_path; }
	void set_video_audio_locales(const PackedStringArray &p_locales);
	PackedStringArray get_video_audio_locales() const { return video_audio_locales; }
	void set_skippable(bool p_skippable);
	bool is_skippable() const { return skippable; }
	void set_skip_hold_time(double p_seconds);
	double get_skip_hold_time() const { return skip_hold_time; }

	Source get_source() const;
	// The audio track of a multi-track video for the current `audio` locale; -1 without video_audio_locales.
	int get_video_audio_track() const;
	// The length of the video or of the scene's animation (loads the file if needed); -1.0 if unknown.
	double get_length() const;
	PackedStringArray validate() const;
};

VARIANT_ENUM_CAST(Cutscene::Source);
