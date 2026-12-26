/**************************************************************************/
/*  screenshot_overlay_scene.cpp                                          */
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

#include "screenshot_overlay_scene.h"

#include "core/io/image.h"
#include "core/object/message_queue.h"
#include "scene/2d/sprite_2d.h"
#include "scene/gui/control.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"
#include "servers/rendering/rendering_server.h"

#ifdef RD_ENABLED
#include "servers/rendering/rendering_device.h"
#endif // RD_ENABLED

#ifndef _3D_DISABLED
#include "scene/resources/3d/world_3d.h"
#endif // _3D_DISABLED

static constexpr float OVERLAY_SCENE_SIDE = 720.0;

// Everything that the nodes of the scene put off, such as the layout of containers, goes into a queue of its own, so that
// it is done before the picture is drawn, and nothing of the game runs too early.
class OverlayMessageQueue {
	CallQueue queue;
	CallQueue *previous = nullptr;

public:
	void flush() { queue.flush(); }

	OverlayMessageQueue() {
		CallQueue *current = MessageQueue::get_singleton();
		previous = current == MessageQueue::get_main_singleton() ? nullptr : current;
		MessageQueue::set_thread_singleton_override(&queue);
	}
	~OverlayMessageQueue() {
		queue.flush();
		MessageQueue::set_thread_singleton_override(previous);
	}
};

// All viewports of the game rest while the scene is drawn: the root window, the other windows and every `SubViewport`.
class RestingViewports {
	LocalVector<ObjectID> viewports; // A method that is called while drawing can free one of them.

public:
	RestingViewports(SceneTree *p_tree, const Viewport *p_hidden_viewport) {
		for (Node *node : p_tree->get_nodes_in_group("_viewports")) {
			const Window *window = Object::cast_to<Window>(node);
			if (node == p_hidden_viewport || p_hidden_viewport->is_ancestor_of(node) || (window && !window->is_visible())) {
				continue;
			}
			viewports.push_back(node->get_instance_id());
			RenderingServer::get_singleton()->viewport_set_active(Object::cast_to<Viewport>(node)->get_viewport_rid(), false);
		}
	}
	~RestingViewports() {
		for (const ObjectID &id : viewports) {
			const Viewport *viewport = ObjectDB::get_instance<Viewport>(id);
			const Window *window = Object::cast_to<Window>(viewport);
			if (viewport == nullptr || !viewport->is_inside_tree() || (window && !window->is_visible())) {
				continue;
			}
			RenderingServer::get_singleton()->viewport_set_active(viewport->get_viewport_rid(), false); // It can be active again.
			RenderingServer::get_singleton()->viewport_set_active(viewport->get_viewport_rid(), true);
		}
	}
};

// The picture of the viewport for a picture of the format `p_format`. `Viewport.get_texture().get_image()` takes the alpha
// of a viewport that is not transparent away. A picture with alpha needs it back, so that both conversions are for nothing.
static Ref<Image> get_viewport_picture(const Viewport *p_viewport, Image::Format p_format) {
	const Ref<ViewportTexture> texture = p_viewport->get_texture();
#ifdef RD_ENABLED
	RenderingDevice *device = RenderingDevice::get_singleton(); // The Compatibility renderer has none.
	if (p_format == Image::FORMAT_RGB8 || p_viewport->has_transparent_background() || device == nullptr || !RenderingServer::get_singleton()->is_on_render_thread()) {
		return texture->get_image();
	}
	Vector<uint8_t> data = device->texture_get_data(RenderingServer::get_singleton()->texture_get_rd_texture(texture->get_rid()), 0);
	const int64_t pixel_count = int64_t(texture->get_width()) * texture->get_height();
	if (data.size() != pixel_count * 4) {
		return texture->get_image();
	}
	uint8_t *pixels = data.ptrw();
	for (int64_t i = 0; i < pixel_count; i++) {
		pixels[i * 4 + 3] = 255; // A material of the scene can write any alpha.
	}
	return Image::create_from_data(texture->get_width(), texture->get_height(), false, Image::FORMAT_RGBA8, data);
#else
	return texture->get_image();
#endif // RD_ENABLED
}

bool ScreenshotOverlayScene::is_usable_root(const Node *p_root) {
	return Object::cast_to<Control>(p_root) || Object::cast_to<Node2D>(p_root);
}

Size2i ScreenshotOverlayScene::get_maximum_size() {
	if (SceneTree::get_singleton() == nullptr || SceneTree::get_singleton()->get_root() == nullptr || RenderingServer::get_singleton() == nullptr) {
		return Size2i();
	}
	return RenderingServer::get_singleton()->get_maximum_viewport_size(); // Without a window, nothing is drawn, and there is no size.
}

Size2i ScreenshotOverlayScene::get_scene_size(const Size2i &p_image_size) {
	const float scale = OVERLAY_SCENE_SIDE / MIN(p_image_size.x, p_image_size.y);
	return Size2i((Size2(p_image_size) * scale).round());
}

void ScreenshotOverlayScene::fill_texts(Node *p_root, const ScreenshotOverlayServer::Values &p_values) {
	// By name, because a build of the engine can be without `RichTextLabel`.
	const bool is_rich_text = p_root->is_class("RichTextLabel");
	if (is_rich_text || p_root->is_class("Label")) {
		const String text = p_root->get("text");
		if (text.contains_char('{')) {
			ScreenshotOverlayServer::Values values = p_values;
			if (is_rich_text && bool(p_root->get("bbcode_enabled"))) { // A value is text, not a tag.
				for (KeyValue<String, String> &E : values.engine) {
					E.value = E.value.replace("[", "[lb]");
				}
				for (KeyValue<String, String> &E : values.lines) {
					E.value = E.value.replace("[", "[lb]");
				}
			}
			p_root->set("text", String("\n").join(ScreenshotOverlayServer::fill_placeholders(text, values, true)));
		}
		if (is_rich_text) {
			p_root->set("threaded", false); // The text has to be ready in this call.
		}
	}
	for (int i = 0; i < p_root->get_child_count(false); i++) {
		fill_texts(p_root->get_child(i, false), p_values);
	}
}

bool ScreenshotOverlayScene::draw(const Ref<Image> &p_image, Node *p_root) {
	SceneTree *tree = SceneTree::get_singleton();
	Window *window = tree->get_root();
	const Size2i image_size = p_image->get_size();
	const Size2i scene_size = get_scene_size(image_size);

	Ref<Image> picture = p_image->duplicate();
	picture->clear_mipmaps();
	picture->convert(Image::FORMAT_RGBA8);
	const bool is_transparent = picture->detect_alpha() != Image::ALPHA_NONE;

	Ref<Image> result;
	{
		OverlayMessageQueue message_queue;

		SubViewport *viewport = memnew(SubViewport);
		viewport->set_process_mode(Node::PROCESS_MODE_PAUSABLE); // Without a parent, it cannot inherit these two.
		viewport->set_auto_translate_mode(window->can_auto_translate() ? Node::AUTO_TRANSLATE_MODE_ALWAYS : Node::AUTO_TRANSLATE_MODE_DISABLED);
		viewport->set_size(image_size);
		viewport->set_size_2d_override(scene_size);
		viewport->set_size_2d_override_stretch(true);
		viewport->set_update_mode(SubViewport::UPDATE_ONCE);
		viewport->set_transparent_background(is_transparent);
		viewport->set_use_hdr_2d(false);
		viewport->set_disable_input(true);
		viewport->set_default_canvas_item_texture_filter(window->get_default_canvas_item_texture_filter());
		viewport->set_default_canvas_item_texture_repeat(window->get_default_canvas_item_texture_repeat());
#ifndef _3D_DISABLED
		viewport->set_disable_3d(true);
		viewport->set_world_3d(Ref<World3D>(memnew(World3D))); // It has no parent that could give it one.
#endif // _3D_DISABLED

		CanvasLayer *picture_layer = memnew(CanvasLayer);
		picture_layer->set_layer(RSE::CANVAS_LAYER_MIN);
		viewport->add_child(picture_layer);
		Sprite2D *sprite = memnew(Sprite2D);
		sprite->set_texture(ImageTexture::create_from_image(picture));
		sprite->set_centered(false);
		sprite->set_scale(Size2(scene_size) / Size2(image_size));
		sprite->set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
		picture_layer->add_child(sprite);

		if (Control *control = Object::cast_to<Control>(p_root)) {
			control->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		}
		viewport->add_child(p_root);

		tree->set_hidden_viewport_inside_tree(viewport, true);
		message_queue.flush();

		{
			const RestingViewports resting_viewports(tree, viewport);
			RenderingServer::get_singleton()->draw(false);
		}
		result = get_viewport_picture(viewport, p_image->get_format());

		tree->set_hidden_viewport_inside_tree(viewport, false);
		memdelete(viewport);
	}
	if (result.is_null() || result->get_size() != image_size) {
		return false;
	}

	result->clear_mipmaps();
	if (is_transparent) { // The colors of a transparent viewport are multiplied with their alpha.
		result->convert(Image::FORMAT_RGBA8);
		uint8_t *pixels = result->ptrw();
		for (int64_t i = 0; i < int64_t(image_size.x) * image_size.y; i++) {
			uint8_t *pixel = &pixels[i * 4];
			const int alpha = pixel[3];
			if (alpha > 0 && alpha < 255) {
				for (int j = 0; j < 3; j++) {
					pixel[j] = MIN(255, (pixel[j] * 255 + alpha / 2) / alpha);
				}
			}
		}
	}
	result->convert(p_image->get_format());
	const bool has_mipmaps = p_image->has_mipmaps();
	p_image->set_data(image_size.x, image_size.y, false, result->get_format(), result->get_data()); // Shares the pixels.
	if (has_mipmaps) {
		p_image->generate_mipmaps();
	}
	return true;
}
