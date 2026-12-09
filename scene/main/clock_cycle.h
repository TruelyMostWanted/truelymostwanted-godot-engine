/**************************************************************************/
/*  clock_cycle.h                                                         */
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

#include "scene/main/node.h"
#include "scene/resources/clock.h"

class AnimationPlayer;

// Drives an AnimationPlayer animation by the progress of a clock through its period (#790), e.g. the day for
// day/night. The only node of the clock layer that processes each frame; it seeks only when the progress changed.
class ClockCycle : public Node {
	GDCLASS(ClockCycle, Node);

	StringName clock;
	Clock::ClockUnit period = Clock::CLOCK_UNIT_DAY;
	NodePath animation_player;
	StringName animation;
	double progress = 0.0;
	double preview_progress = 0.0; // Editor only.
	double seeked = -1.0; // Progress of the last seek.

	AnimationPlayer *_get_player() const;
	void _seek(double p_progress);
	void _update();

protected:
	void _validate_property(PropertyInfo &p_property) const;
	void _notification(int p_what);
	static void _bind_methods();

public:
	double get_progress() const { return progress; }

	void set_clock(const StringName &p_clock);
	StringName get_clock() const { return clock; }
	void set_period(Clock::ClockUnit p_period);
	Clock::ClockUnit get_period() const { return period; }
	void set_animation_player(const NodePath &p_path);
	NodePath get_animation_player() const { return animation_player; }
	void set_animation(const StringName &p_animation);
	StringName get_animation() const { return animation; }
	void set_preview_progress(double p_progress);
	double get_preview_progress() const { return preview_progress; }
};
