/**************************************************************************/
/*  animation_subtitle_strip.h                                            */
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

#include "core/math/rect2.h"
#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/resources/font.h"
#include "scene/resources/text_line.h"
#include "servers/subtitle/subtitle.h"

class Animation;
class AudioStream;
class Control;

// Draws the subtitle segments of the audio keys of an Animation dock track as boxes behind their waveforms, with
// their text and a bar in the speaker color along the bottom edge (#485). Read-only: segments are edited in the
// Subtitles dock. One per audio track editor: it caches the subtitle and the shaped texts of each key stream, and
// drops them when the animation, a stream, a subtitle or the file system changes.
class AnimationSubtitleStrip : public RefCounted {
	struct Entry {
		Ref<Subtitle> subtitle; // Null: the stream has no subtitle.
		LocalVector<Ref<TextLine>> lines; // One per segment, shaped when first drawn.
	};
	HashMap<ObjectID, Entry> entries; // By stream.
	LocalVector<Ref<Resource>> watched; // The animation, streams and subtitles of `entries`.
	ObjectID control_id;
	Ref<Font> font;
	int font_size = 0;

	void _watch(const Ref<Resource> &p_resource);
	void _clear();
	void _changed();
	Entry *_resolve(const Ref<Animation> &p_animation, const Ref<AudioStream> &p_stream);

public:
	// `p_rect` is the visible part of the key, `p_key_x` the x of the stream time `p_start_offset`.
	void draw_key(Control *p_control, const Ref<Animation> &p_animation, const Ref<AudioStream> &p_stream, double p_start_offset, double p_audible_length, const Rect2 &p_rect, float p_key_x, float p_pixels_sec);
	// The subtitle of a key stream, from the cache (resolved and watched on first use).
	Ref<Subtitle> get_key_subtitle(const Ref<Animation> &p_animation, const Ref<AudioStream> &p_stream);
	bool is_cached(const Ref<AudioStream> &p_stream) const; // For the tests.
};
