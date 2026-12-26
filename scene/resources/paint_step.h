/**************************************************************************/
/*  paint_step.h                                                          */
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

#include "core/object/ref_counted.h"
#include "core/templates/vector.h"
#include "scene/resources/paint_picture.h"

// One finished change of a picture that can be taken back. It knows no order, that is the job of the undo.
class PaintStep : public RefCounted {
	GDCLASS(PaintStep, RefCounted);

	// A part of one layer, at most BLOCK_SIZE pixels per side, compressed.
	struct PaintBlock {
		Vector2i position;
		Vector<uint8_t> before;
		Vector<uint8_t> after;
	};

	static constexpr int BLOCK_SIZE = 64;

	Ref<PaintPicture> picture;
	Ref<PaintLayer> layer; // Null in a step that changes the list of layers.
	String action_name;
	Vector<PaintBlock> blocks; // Only in a step that changes pixels.
	// The whole list of the picture. Or, with a layer, one layer without pixels that holds name, visibility and opacity.
	Vector<Ref<PaintLayer>> layers_before;
	Vector<Ref<PaintLayer>> layers_after;
	bool applied = true; // Tells which layers only this step keeps alive.

	void _set_state(bool p_applied);
	void _write_blocks(bool p_after);

protected:
	static void _bind_methods();

public:
	// For the controls, not bound. The change is already done when a step is made. Without a difference, they return null.
	static Ref<PaintStep> create_from_pixels(const Ref<PaintPicture> &p_picture, const Ref<PaintLayer> &p_layer, const String &p_action_name, const Ref<Image> &p_image_before, const Rect2i &p_region);
	static Ref<PaintStep> create_from_layers(const Ref<PaintPicture> &p_picture, const String &p_action_name, const Vector<Ref<PaintLayer>> &p_layers_before);
	static Ref<PaintStep> create_from_look(const Ref<PaintPicture> &p_picture, const Ref<PaintLayer> &p_layer, const String &p_action_name, const Ref<PaintLayer> &p_look_before);
	static Ref<PaintLayer> copy_look(const Ref<PaintLayer> &p_layer); // Name, visibility and opacity, no pixels.

	void apply();
	void revert();
	bool is_applied() const { return applied; } // For PaintEditor, not bound.
	String get_action_name() const { return action_name; }
	int64_t get_memory_usage() const;
};
