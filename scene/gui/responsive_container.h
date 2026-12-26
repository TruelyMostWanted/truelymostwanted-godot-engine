/**************************************************************************/
/*  responsive_container.h                                                */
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

#include "core/variant/typed_array.h"
#include "scene/gui/flex_container.h"
#include "scene/resources/responsive_rule.h"

// A FlexContainer that chooses the layout of its children by its own width and the aspect ratio of the visible picture.
class ResponsiveContainer : public FlexContainer {
	GDCLASS(ResponsiveContainer, FlexContainer);

	Vector<Ref<ResponsiveRule>> rules;
	Ref<ResponsiveRule> active_rule; // Null: the own values count.
	Ref<ResponsiveRule> announced_rule; // The one of the last rule_changed.
	Vector<Ref<ResponsiveRule>> left_rules; // Left in this frame at this size, so not taken again: a script must not go on forever.
	Vector2 swing_widths = Vector2(-1, -1); // The two widths between which a scroll bar swings.

	int chosen_width = -1; // The size the active rule was chosen for.
	float chosen_aspect_ratio = -1.0f;
	int previous_width = -1; // The one before chosen_width, only within one frame.
	bool waiting_for_frame = false; // Connected to the start of the next frame, which ends previous_width and left_rules.

	mutable FlexContent content; // Of the last get_minimum_size().

	FlexLayout _get_rule_layout(const Ref<ResponsiveRule> &p_rule) const;
	real_t _get_layout_width(const Ref<ResponsiveRule> &p_rule, const FlexContent &p_content) const;
	Size2 _get_narrowest_size(const FlexContent &p_content) const;
	Ref<ResponsiveRule> _find_rule(const FlexContent &p_content, int p_width, float p_aspect_ratio, const Vector<Ref<ResponsiveRule>> &p_skipped) const;

	void _choose_rule();
	void _announce_rule();
	void _forget_frame();
	void _frame_started();
	void _rules_changed();
	void _window_changed();

protected:
	virtual FlexLayout _get_used_layout() const override;

	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_rules(const TypedArray<ResponsiveRule> &p_rules);
	TypedArray<ResponsiveRule> get_rules() const;

	Ref<ResponsiveRule> find_rule(int p_width, float p_aspect_ratio) const;
	Ref<ResponsiveRule> get_active_rule() const { return active_rule; }

	// For the picture in the inspector. A null rule means the own values.
	int get_content_width(const Ref<ResponsiveRule> &p_rule) const;
	float get_window_aspect_ratio() const;

	virtual Size2 get_minimum_size() const override;
	virtual Size2 get_desired_size() const override;

	virtual Vector<int> get_allowed_size_flags_horizontal() const override;
	virtual Vector<int> get_allowed_size_flags_vertical() const override;

	PackedStringArray get_configuration_warnings() const override;

	ResponsiveContainer();
};
