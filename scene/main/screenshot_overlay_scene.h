/**************************************************************************/
/*  screenshot_overlay_scene.h                                            */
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

#include "scene/main/screenshot_overlay_server.h"

class Node;

// Draws a scene of the game over a picture, in a hidden viewport and in one call (#959). All other viewports rest
// meanwhile, so the player does not see it.
class ScreenshotOverlayScene {
public:
	// A `Control` or a `Node2D`. Everything else cannot lie on a picture.
	static bool is_usable_root(const Node *p_root);
	// The largest picture that the graphics card can draw, or zero without a window.
	static Size2i get_maximum_size();
	// The size of the picture for the scene: the shorter side has 720 units.
	static Size2i get_scene_size(const Size2i &p_image_size);
	// Fills the `text` of every `Label` and `RichTextLabel` below `p_root`.
	static void fill_texts(Node *p_root, const ScreenshotOverlayServer::Values &p_values);
	// Frees `p_root`. If this returns `false`, the picture is as it was.
	static bool draw(const Ref<Image> &p_image, Node *p_root);
};
