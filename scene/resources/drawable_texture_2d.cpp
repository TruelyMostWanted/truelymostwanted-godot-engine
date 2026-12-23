/**************************************************************************/
/*  drawable_texture_2d.cpp                                               */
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

#include "drawable_texture_2d.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/thread.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/material.h"
#include "servers/rendering/rendering_server.h"

DrawableTexture2D::DrawableTexture2D() {
	default_material = RS::get_singleton()->texture_drawable_get_default_material();
}

DrawableTexture2D::~DrawableTexture2D() {
	if (texture.is_valid()) {
		ERR_FAIL_NULL(RenderingServer::get_singleton());
		RenderingServer::get_singleton()->free_rid(texture);
	}
}

// Initialize Texture Resource with a call to rendering server. Overwrite existing.
void DrawableTexture2D::_initialize() {
	if (texture.is_valid()) {
		RID new_texture = RS::get_singleton()->texture_drawable_create(width, height, (RSE::TextureDrawableFormat)format, base_color, mipmaps);
		RS::get_singleton()->texture_replace(texture, new_texture);
	} else {
		texture = RS::get_singleton()->texture_drawable_create(width, height, (RSE::TextureDrawableFormat)format, base_color, mipmaps);
	}
	if (copy_material.is_null() && (picture.is_valid() || Engine::get_singleton()->is_editor_hint())) {
		// Made ready here, because get_image() may run in the preview thread of the editor and must not write to members.
		Ref<BlitMaterial> material;
		material.instantiate();
		material->set_blend_mode(BlitMaterial::BLEND_MODE_DISABLED);
		material->get_rid(); // Sets the shader.
		copy_material = material;
	}
	has_pixels = true;
}

// Gives the texture the size and all pixels of the picture.
void DrawableTexture2D::_show_picture() {
	width = picture->get_size().x;
	height = picture->get_size().y;
	format = DRAWABLE_FORMAT_RGBA8;
	set_up_for_video = false;
	_initialize();
	pending_region = Rect2i(0, 0, width, height);
	_send_pending_region();
}

// Collects the changes of one frame. They are sent once, right before the frame is drawn.
void DrawableTexture2D::_picture_region_changed(const Rect2i &p_region) {
	if (picture->get_size() != Vector2i(width, height)) {
		// The picture was loaded again from a changed file.
		_show_picture();
		notify_property_list_changed();
		emit_changed();
		return;
	}

	pending_region = pending_region.has_area() ? pending_region.merge(p_region) : p_region;
	const Callable send = callable_mp(this, &DrawableTexture2D::_send_pending_region);
	if (!RS::get_singleton()->is_connected(SNAME("frame_pre_draw"), send)) {
		RS::get_singleton()->connect(SNAME("frame_pre_draw"), send, Object::CONNECT_ONE_SHOT);
		// In low processor mode, a frame is only drawn after a call that writes to the server. This one changes nothing else.
		RS::get_singleton()->texture_set_path(texture, get_path());
	}
}

void DrawableTexture2D::_send_pending_region() const {
	if (picture.is_null() || !pending_region.has_area()) {
		return;
	}
	const Rect2i region = pending_region;
	pending_region = Rect2i();
	const Ref<Image> image = picture->get_region_image(region);
	ERR_FAIL_COND(image.is_null() || image->is_empty());

	if (!mipmaps && format == DRAWABLE_FORMAT_RGBA8 && region == Rect2i(0, 0, width, height) && image->get_size() == region.size) {
		// All pixels are new, so they go straight into the texture, without a second one of this size.
		RS::get_singleton()->texture_2d_update(texture, image);
		return;
	}

	const RID source = RS::get_singleton()->texture_2d_create(image);
	_copy_pixels(source, texture, region);
	RS::get_singleton()->free_rid(source);
	if (mipmaps) {
		RS::get_singleton()->texture_drawable_generate_mipmaps(texture);
	}
}

// Replaces the pixels in the rectangle of the target with the whole source.
void DrawableTexture2D::_copy_pixels(RID p_source, RID p_target, const Rect2i &p_rect) const {
	ERR_FAIL_COND(copy_material.is_null());
	TypedArray<RID> targets;
	targets.push_back(p_target);
	TypedArray<RID> sources;
	sources.push_back(p_source);
	RS::get_singleton()->texture_drawable_blit_rect(targets, p_rect, copy_material->get_rid(), Color(1, 1, 1, 1), sources, 0);
}

// Setup basic parameters on the Drawable Texture
void DrawableTexture2D::setup(int p_width, int p_height, DrawableFormat p_format, const Color &p_color, bool p_use_mipmaps) {
	ERR_FAIL_COND_MSG(p_width <= 0 || p_width > 16384, "Texture dimensions have to be in the 1 to 16384 range.");
	ERR_FAIL_COND_MSG(p_height <= 0 || p_height > 16384, "Texture dimensions have to be in the 1 to 16384 range.");
	if (picture.is_valid()) {
		picture->disconnect(SNAME("region_changed"), callable_mp(this, &DrawableTexture2D::_picture_region_changed));
		picture.unref();
		pending_region = Rect2i();
	}
	width = p_width;
	height = p_height;
	format = p_format;
	mipmaps = p_use_mipmaps;
	base_color = p_color;
	has_own_size = true;
	set_up_for_video = false;
	_initialize();
	notify_property_list_changed();
	emit_changed();
}

void DrawableTexture2D::setup_for_video(const Size2i &p_size) {
	// A picture stays, or a painted texture would lose it in the editor. The video covers it, as blit_rect() does.
	pending_region = Rect2i();
	if (!is_own_size()) {
		width = p_size.width;
		height = p_size.height;
	}
	base_color = Color(0, 0, 0, 0);
	set_up_for_video = true;
	_initialize();
	callable_mp(this, &DrawableTexture2D::_emit_video_setup).call_deferred();
}

void DrawableTexture2D::_emit_video_setup() {
	notify_property_list_changed();
	emit_changed();
}

DrawableTexture2D::StateBeforePicture DrawableTexture2D::get_state_before_picture() const {
	StateBeforePicture state;
	state.width = width;
	state.height = height;
	state.format = format;
	state.has_own_size = has_own_size;
	state.set_up_for_video = set_up_for_video;
	state.has_pixels = has_pixels;
	return state;
}

void DrawableTexture2D::take_back_picture(const StateBeforePicture &p_state) {
	ERR_FAIL_COND(picture.is_null());
	width = p_state.width;
	height = p_state.height;
	format = p_state.format;
	has_own_size = p_state.has_own_size;
	set_up_for_video = p_state.set_up_for_video;
	if (p_state.has_pixels) {
		_initialize();
		pending_region = Rect2i(Point2i(), picture->get_size());
		_send_pending_region();
	} else {
		RS::get_singleton()->texture_replace(texture, RS::get_singleton()->texture_2d_placeholder_create()); // As in get_rid().
		has_pixels = false;
	}
	picture->disconnect(SNAME("region_changed"), callable_mp(this, &DrawableTexture2D::_picture_region_changed));
	picture.unref();
	pending_region = Rect2i();
	notify_property_list_changed();
	emit_changed();
}

int DrawableTexture2D::get_width() const {
	return width;
}

int DrawableTexture2D::get_height() const {
	return height;
}

void DrawableTexture2D::set_drawable_format(DrawableFormat p_format) {
	if (format == p_format) {
		return;
	}
	ERR_FAIL_COND_MSG(picture.is_valid(), "A texture with a picture always has the format RGBA8. Set the picture to null first.");
	format = p_format;
	set_up_for_video = false;
	notify_property_list_changed();
	emit_changed();
}

DrawableTexture2D::DrawableFormat DrawableTexture2D::get_drawable_format() const {
	return format;
}

Image::Format DrawableTexture2D::get_format() const {
	switch (format) {
		case DRAWABLE_FORMAT_RGBA8:
			return Image::FORMAT_RGBA8;
		case DRAWABLE_FORMAT_RGBA8_SRGB:
			return Image::FORMAT_RGBA8;
		case DRAWABLE_FORMAT_RGBAH:
			return Image::FORMAT_RGBAH;
		case DRAWABLE_FORMAT_RGBAF:
			return Image::FORMAT_RGBAF;
		default:
			return Image::FORMAT_RGBA8;
	}
}

void DrawableTexture2D::set_use_mipmaps(bool p_mipmaps) {
	if (mipmaps == p_mipmaps) {
		return;
	}
	mipmaps = p_mipmaps;
	set_up_for_video = false;
	if (picture.is_valid()) {
		_show_picture();
	}
	notify_property_list_changed();
	emit_changed();
}

bool DrawableTexture2D::get_use_mipmaps() const {
	return mipmaps;
}

void DrawableTexture2D::set_picture(const Ref<PaintPicture> &p_picture) {
	if (picture == p_picture) {
		return;
	}
	if (p_picture.is_valid()) {
		ERR_FAIL_COND_MSG(format == DRAWABLE_FORMAT_RGBAH || format == DRAWABLE_FORMAT_RGBAF, "A texture with float colors cannot show a picture. Use the format RGBA8.");
		ERR_FAIL_COND_MSG(p_picture->get_layer_count() == 0, "The picture has no layer. Use PaintPicture.create() to make a picture.");
	} else {
		_send_pending_region(); // The last pixels of the old picture stay visible.
	}

	if (picture.is_valid()) {
		picture->disconnect(SNAME("region_changed"), callable_mp(this, &DrawableTexture2D::_picture_region_changed));
	}
	picture = p_picture;
	pending_region = Rect2i();
	if (picture.is_valid()) {
		picture->connect(SNAME("region_changed"), callable_mp(this, &DrawableTexture2D::_picture_region_changed));
		_show_picture();
	}
	notify_property_list_changed();
	emit_changed();
}

Ref<PaintPicture> DrawableTexture2D::get_picture() const {
	return picture;
}

RID DrawableTexture2D::get_rid() const {
	if (texture.is_null()) {
		// We are in trouble, create something temporary.
		// 4, 4, false, Image::FORMAT_RGBA8
		texture = RenderingServer::get_singleton()->texture_2d_placeholder_create();
	}
	return texture;
}

void DrawableTexture2D::draw(RID p_canvas_item, const Point2 &p_pos, const Color &p_modulate, bool p_transpose) const {
	if ((width | height) == 0) {
		return;
	}
	RenderingServer::get_singleton()->canvas_item_add_texture_rect(p_canvas_item, Rect2(p_pos, Size2(width, height)), texture, false, p_modulate, p_transpose);
}

void DrawableTexture2D::draw_rect(RID p_canvas_item, const Rect2 &p_rect, bool p_tile, const Color &p_modulate, bool p_transpose) const {
	if ((width | height) == 0) {
		return;
	}
	RenderingServer::get_singleton()->canvas_item_add_texture_rect(p_canvas_item, p_rect, texture, p_tile, p_modulate, p_transpose);
}

void DrawableTexture2D::draw_rect_region(RID p_canvas_item, const Rect2 &p_rect, const Rect2 &p_src_rect, const Color &p_modulate, bool p_transpose, bool p_clip_uv) const {
	if ((width | height) == 0) {
		return;
	}
	RenderingServer::get_singleton()->canvas_item_add_texture_rect_region(p_canvas_item, p_rect, texture, p_src_rect, p_modulate, p_transpose, p_clip_uv);
}

// Perform a blit operation from the given source to the given rect on self.
void DrawableTexture2D::blit_rect(const Rect2i p_rect, const Ref<Texture2D> &p_source, const Color &p_modulate, int p_mipmap, const Ref<Material> &p_material) {
	const Ref<DrawableTexture2D> drawable_source = p_source;
	if (drawable_source.is_valid()) {
		drawable_source->_send_pending_region(); // The blit takes its current pixels.
	}
	_send_pending_region(); // Otherwise it would cover this blit later.

	// Use user Shader if exists.
	RID material = default_material;
	if (p_material.is_valid()) {
		material = p_material->get_rid();
		if (p_material->get_shader_mode() != Shader::MODE_TEXTURE_BLIT) {
			WARN_PRINT("ShaderMaterial passed to blit_rect() is not a texture_blit shader. Using default instead.");
		}
	}

	// Rendering server expects textureParameters as a TypedArray[RID]
	Array textures;
	textures.push_back(texture);

	if (p_source.is_valid()) {
		ERR_FAIL_COND_MSG(texture == p_source->get_rid(), "Cannot use self as a source.");
	}
	Array src_textures;
	if (Ref<AtlasTexture>(p_source).is_valid()) {
		WARN_PRINT("AtlasTexture not supported as a source for blit_rect. Using default White.");
		src_textures.push_back(RID());
	} else {
		src_textures.push_back(p_source);
	}

	RS::get_singleton()->texture_drawable_blit_rect(textures, p_rect, material, p_modulate, src_textures, p_mipmap);
	notify_property_list_changed();
}

// Perform a blit operation from the given sources to the given rect on self and extra targets
void DrawableTexture2D::blit_rect_multi(const Rect2i p_rect, const TypedArray<Texture2D> &p_sources, const TypedArray<DrawableTexture2D> &p_extra_targets, const Color &p_modulate, int p_mipmap, const Ref<Material> &p_material) {
	for (int source = 0; source < p_sources.size(); source++) {
		const Ref<DrawableTexture2D> drawable_source = p_sources[source];
		if (drawable_source.is_valid()) {
			drawable_source->_send_pending_region(); // The blit takes its current pixels.
		}
	}
	_send_pending_region(); // Otherwise it would cover this blit later.
	for (int target = 0; target < p_extra_targets.size(); target++) {
		const Ref<DrawableTexture2D> extra_target = p_extra_targets[target];
		if (extra_target.is_valid()) {
			extra_target->_send_pending_region();
		}
	}

	RID material = default_material;
	if (p_material.is_valid()) {
		material = p_material->get_rid();
		if (p_material->get_shader_mode() != Shader::MODE_TEXTURE_BLIT) {
			WARN_PRINT("ShaderMaterial passed to blit_rect_multi() is not a texture_blit shader. Using default instead.");
		}
	}

	// Rendering server expects textureParameters as a TypedArray[RID]
	Array textures;
	textures.push_back(texture);
	int i = 0;
	while (i < p_extra_targets.size()) {
		textures.push_back(RID(p_extra_targets[i]));
		i += 1;
	}
	i = 0;
	Array src_textures;
	while (i < p_sources.size()) {
		if (Ref<AtlasTexture>(p_sources[i]).is_valid()) {
			WARN_PRINT("AtlasTexture not supported as a source for blit_rect. Using default White.");
			src_textures.push_back(RID());
		} else {
			src_textures.push_back(RID(p_sources[i]));
		}
		ERR_FAIL_COND_MSG(textures.has(RID(src_textures[i])), "Cannot use self as a source.");
		i += 1;
	}

	RS::get_singleton()->texture_drawable_blit_rect(textures, p_rect, material, p_modulate, src_textures, p_mipmap);
	notify_property_list_changed();
}

Ref<Image> DrawableTexture2D::get_image() const {
	if (texture.is_null()) {
		return Ref<Image>();
	}
	if (Thread::is_main_thread()) {
		// The picture may be painted on right now, so another thread leaves the pending part to the next frame.
		_send_pending_region();
	}
	if (!has_pixels || !Engine::get_singleton()->is_editor_hint()) {
		return RS::get_singleton()->texture_2d_get(texture);
	}

	// In the editor, the server keeps the first image it returns, also after a blit. A new texture has none yet.
	// The pixels are copied as they are, so an sRGB texture must not be converted a second time.
	const DrawableFormat copy_format = format == DRAWABLE_FORMAT_RGBA8_SRGB ? DRAWABLE_FORMAT_RGBA8 : format;
	const RID copy = RS::get_singleton()->texture_drawable_create(width, height, (RSE::TextureDrawableFormat)copy_format, base_color, mipmaps);
	_copy_pixels(texture, copy, Rect2i(0, 0, width, height));
	if (mipmaps) {
		RS::get_singleton()->texture_drawable_generate_mipmaps(copy);
	}
	const Ref<Image> image = RS::get_singleton()->texture_2d_get(copy);
	RS::get_singleton()->free_rid(copy);
	return image;
}

void DrawableTexture2D::generate_mipmaps() {
	if (texture.is_valid()) {
		RS::get_singleton()->texture_drawable_generate_mipmaps(texture);
	}
}

void DrawableTexture2D::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "_use_mipmaps" && picture.is_null()) {
		p_property.usage = PROPERTY_USAGE_INTERNAL; // Without a picture, the file stays as it was.
	}
}

void DrawableTexture2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_format", "format"), &DrawableTexture2D::set_drawable_format);
	ClassDB::bind_method(D_METHOD("set_use_mipmaps", "mipmaps"), &DrawableTexture2D::set_use_mipmaps);
	ClassDB::bind_method(D_METHOD("get_use_mipmaps"), &DrawableTexture2D::get_use_mipmaps);

	ClassDB::bind_method(D_METHOD("set_picture", "picture"), &DrawableTexture2D::set_picture);
	ClassDB::bind_method(D_METHOD("get_picture"), &DrawableTexture2D::get_picture);
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "picture", PROPERTY_HINT_RESOURCE_TYPE, "PaintPicture"), "set_picture", "get_picture");

	// Own names, so that the public methods stay methods in C#.
	ClassDB::bind_method(D_METHOD("_set_use_mipmaps", "mipmaps"), &DrawableTexture2D::set_use_mipmaps);
	ClassDB::bind_method(D_METHOD("_get_use_mipmaps"), &DrawableTexture2D::get_use_mipmaps);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_use_mipmaps", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_INTERNAL | PROPERTY_USAGE_STORAGE), "_set_use_mipmaps", "_get_use_mipmaps");

	ClassDB::bind_method(D_METHOD("setup", "width", "height", "format", "color", "use_mipmaps"), &DrawableTexture2D::setup, DEFVAL(Color(1, 1, 1, 1)), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("blit_rect", "rect", "source", "modulate", "mipmap", "material"), &DrawableTexture2D::blit_rect, DEFVAL(Color(1, 1, 1, 1)), DEFVAL(0), DEFVAL(Ref<Material>()));
	ClassDB::bind_method(D_METHOD("blit_rect_multi", "rect", "sources", "extra_targets", "modulate", "mipmap", "material"), &DrawableTexture2D::blit_rect_multi, DEFVAL(Color(1, 1, 1, 1)), DEFVAL(0), DEFVAL(Ref<Material>()));
	ClassDB::bind_method(D_METHOD("generate_mipmaps"), &DrawableTexture2D::generate_mipmaps);

	BIND_ENUM_CONSTANT(DRAWABLE_FORMAT_RGBA8);
	BIND_ENUM_CONSTANT(DRAWABLE_FORMAT_RGBA8_SRGB);
	BIND_ENUM_CONSTANT(DRAWABLE_FORMAT_RGBAH);
	BIND_ENUM_CONSTANT(DRAWABLE_FORMAT_RGBAF);
}
