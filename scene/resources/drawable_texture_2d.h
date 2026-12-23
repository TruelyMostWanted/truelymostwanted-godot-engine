/**************************************************************************/
/*  drawable_texture_2d.h                                                 */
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

#include "scene/resources/blit_material.h"
#include "scene/resources/paint_picture.h"
#include "scene/resources/texture.h"

class Material;

class DrawableTexture2D : public Texture2D {
	GDCLASS(DrawableTexture2D, Texture2D);
	RES_BASE_EXTENSION("tex");

public:
	enum DrawableFormat {
		DRAWABLE_FORMAT_RGBA8,
		DRAWABLE_FORMAT_RGBA8_SRGB,
		DRAWABLE_FORMAT_RGBAH,
		DRAWABLE_FORMAT_RGBAF,
	};

private:
	mutable RID texture;
	int width = 64;
	int height = 64;
	bool mipmaps = false;
	bool has_own_size = false; // Set by `setup()`, not by a picture or `setup_for_video()`.
	bool set_up_for_video = false; // Until the settings change.
	DrawableFormat format = DRAWABLE_FORMAT_RGBA8;

	Color base_color = Color(1, 1, 1, 1);

	RID default_material;

	Ref<PaintPicture> picture;
	bool has_pixels = false; // False while the texture is only the placeholder of get_rid().
	mutable Rect2i pending_region; // Changed in the picture, not yet sent to the texture.
	Ref<BlitMaterial> copy_material; // Replaces pixels, the default material would mix them.

	void _initialize();
	void _emit_video_setup();

	void _show_picture();
	void _picture_region_changed(const Rect2i &p_region);
	void _send_pending_region() const;
	void _copy_pixels(RID p_source, RID p_target, const Rect2i &p_rect) const;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	int get_width() const override;
	int get_height() const override;

	void set_drawable_format(DrawableFormat p_format);
	DrawableFormat get_drawable_format() const;
	void set_use_mipmaps(bool p_mipmaps);
	bool get_use_mipmaps() const;
	void set_picture(const Ref<PaintPicture> &p_picture);
	Ref<PaintPicture> get_picture() const;

	virtual Image::Format get_format() const override;
	virtual RID get_rid() const override;

	virtual void draw(RID p_canvas_item, const Point2 &p_pos, const Color &p_modulate = Color(1, 1, 1), bool p_transpose = false) const override;
	virtual void draw_rect(RID p_canvas_item, const Rect2 &p_rect, bool p_tile = false, const Color &p_modulate = Color(1, 1, 1), bool p_transpose = false) const override;
	virtual void draw_rect_region(RID p_canvas_item, const Rect2 &p_rect, const Rect2 &p_src_rect, const Color &p_modulate = Color(1, 1, 1), bool p_transpose = false, bool p_clip_uv = true) const override;

	void setup(int p_width, int p_height, DrawableFormat p_format, const Color &p_modulate = Color(1, 1, 1, 1), bool p_use_mipmaps = false);

	// Internal, for VideoStreamPlayer: makes the texture transparent. Takes `p_size` only without an own size.
	// Reports the change deferred, because a listener may change or free the player.
	void setup_for_video(const Size2i &p_size);
	bool is_own_size() const { return has_own_size || picture.is_valid(); }
	bool is_set_up_for_video() const { return set_up_for_video; }

	Rect2i get_pending_region() const { return pending_region; } // Internal, for the tests: what the next frame sends.

	// Internal, for the undo of the editor: how the texture was before it got its first picture.
	struct StateBeforePicture {
		int width = 0;
		int height = 0;
		DrawableFormat format = DRAWABLE_FORMAT_RGBA8;
		bool has_own_size = false;
		bool set_up_for_video = false;
		bool has_pixels = false;
	};
	StateBeforePicture get_state_before_picture() const;
	void take_back_picture(const StateBeforePicture &p_state); // The picture must have the same pixels as the texture had before.
	bool is_drawn_on() const { return has_pixels; }

	void blit_rect(const Rect2i p_rect, const Ref<Texture2D> &p_source, const Color &p_modulate = Color(1, 1, 1, 1), int p_mipmap = 0, const Ref<Material> &p_material = Ref<Material>());
	void blit_rect_multi(const Rect2i p_rect, const TypedArray<Texture2D> &p_sources, const TypedArray<DrawableTexture2D> &p_extra_targets, const Color &p_modulate = Color(1, 1, 1, 1), int p_mipmap = 0, const Ref<Material> &p_material = Ref<Material>());

	virtual Ref<Image> get_image() const override;

	void generate_mipmaps();

	DrawableTexture2D();
	~DrawableTexture2D();
};

VARIANT_ENUM_CAST(DrawableTexture2D::DrawableFormat)
