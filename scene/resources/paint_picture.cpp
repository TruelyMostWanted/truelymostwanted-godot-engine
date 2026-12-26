/**************************************************************************/
/*  paint_picture.cpp                                                     */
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

#include "paint_picture.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/local_vector.h"

#include <cstring> // memcpy

static Vector2i _get_layer_size(const Ref<PaintLayer> &p_layer) {
	const Ref<Image> image = p_layer->get_image();
	return image.is_valid() ? image->get_size() : Vector2i();
}

// Empty for a layer without pixels, for example while its file is loaded again.
static Rect2i _get_used_rect(const Ref<PaintLayer> &p_layer) {
	const Ref<Image> image = p_layer->get_image();
	return image.is_valid() ? image->get_used_rect() : Rect2i();
}

static bool _is_size_valid(const Vector2i &p_size) {
	return p_size.x >= 1 && p_size.y >= 1 && p_size.x <= PaintPicture::MAX_SIZE && p_size.y <= PaintPicture::MAX_SIZE;
}

static float _get_shown_opacity(const Ref<PaintLayer> &p_layer) {
	return p_layer->is_visible() ? p_layer->get_opacity() : 0.0f;
}

// Lays the visible layers over each other, from bottom to top. The region must be inside the picture.
static Ref<Image> _mix_layers(const Vector<Ref<PaintLayer>> &p_layers, const Vector2i &p_size, const Rect2i &p_region) {
	LocalVector<Ref<Image>> images;
	LocalVector<float> opacities;
	for (const Ref<PaintLayer> &layer : p_layers) {
		const float opacity = _get_shown_opacity(layer);
		if (opacity <= 0.0f) {
			continue;
		}
		const Ref<Image> image = layer->get_image();
		if (image.is_null() || image->get_size() != p_size) {
			continue; // A layer in an own file can be loaded again with another size.
		}
		images.push_back(image);
		opacities.push_back(opacity);
	}
	if (images.size() == 1 && opacities[0] >= 1.0f && p_region == Rect2i(Point2i(), p_size)) {
		return images[0]; // Nothing to mix. It shares its pixels with the layer until one of the two is written to.
	}

	const int width = p_region.size.x;
	const int height = p_region.size.y;
	const int64_t byte_count = int64_t(width) * height * 4;
	Vector<uint8_t> data;
	// The lowest layer writes every pixel. Only without one they have to be cleared.
	const Error error = images.is_empty() ? data.resize_initialized(byte_count) : data.resize_uninitialized(byte_count);
	ERR_FAIL_COND_V(error != OK, Ref<Image>());
	uint8_t *mixed_pixels = data.ptrw();

	for (uint32_t i = 0; i < images.size(); i++) {
		const Ref<Image> &image = images[i];
		const float opacity = opacities[i];
		const uint8_t *layer_pixels = image->ptr();
		for (int y = 0; y < height; y++) {
			const uint8_t *source = layer_pixels + (int64_t(p_region.position.y + y) * image->get_width() + p_region.position.x) * 4;
			uint8_t *target = mixed_pixels + int64_t(y) * width * 4;
			if (i == 0) {
				// Nothing is below, so the colors stay exactly as they are.
				memcpy(target, source, width * 4);
				if (opacity < 1.0f) {
					for (int x = 0; x < width; x++) {
						target[x * 4 + 3] = uint8_t(Math::round(source[x * 4 + 3] * opacity));
					}
				}
				continue;
			}
			for (int x = 0; x < width; x++, source += 4, target += 4) {
				if (source[3] == 0) {
					continue;
				}
				if (source[3] == 255 && opacity >= 1.0f) {
					memcpy(target, source, 4);
					continue;
				}
				Color color = Color::from_rgba8(source[0], source[1], source[2], source[3]);
				color.a *= opacity;
				const Color mixed = Color::from_rgba8(target[0], target[1], target[2], target[3]).blend(color);
				target[0] = uint8_t(mixed.get_r8());
				target[1] = uint8_t(mixed.get_g8());
				target[2] = uint8_t(mixed.get_b8());
				target[3] = uint8_t(mixed.get_a8());
			}
		}
	}
	return Image::create_from_data(width, height, false, Image::FORMAT_RGBA8, data);
}

void PaintPicture::_connect_layer(const Ref<PaintLayer> &p_layer) {
	const ObjectID layer_id = p_layer->get_instance_id();
	shown_opacities[layer_id] = _get_shown_opacity(p_layer);
	p_layer->connect_changed(callable_mp(this, &PaintPicture::_layer_changed));
	p_layer->connect(SNAME("region_changed"), callable_mp(this, &PaintPicture::_layer_region_changed).bind(uint64_t(layer_id)));
}

void PaintPicture::_disconnect_layer(const Ref<PaintLayer> &p_layer) {
	shown_opacities.erase(p_layer->get_instance_id());
	p_layer->disconnect_changed(callable_mp(this, &PaintPicture::_layer_changed));
	p_layer->disconnect(SNAME("region_changed"), callable_mp(this, &PaintPicture::_layer_region_changed));
}

// The same signal tells about name, visibility and opacity. Only the last two change the look.
void PaintPicture::_layer_changed() {
	Vector<Ref<PaintLayer>> changed_layers;
	for (const Ref<PaintLayer> &layer : layers) {
		float &shown_opacity = shown_opacities[layer->get_instance_id()];
		const float new_opacity = _get_shown_opacity(layer);
		if (shown_opacity != new_opacity) {
			shown_opacity = new_opacity;
			changed_layers.push_back(layer);
		}
	}
	emit_signal(SNAME("layers_changed"));
	for (const Ref<PaintLayer> &layer : changed_layers) {
		_emit_region_changed(_get_used_rect(layer));
	}
}

void PaintPicture::_layer_region_changed(const Rect2i &p_region, uint64_t p_layer_id) {
	const float *shown_opacity = shown_opacities.getptr(ObjectID(p_layer_id));
	if (shown_opacity && *shown_opacity > 0.0f) {
		const Ref<PaintLayer> layer = ObjectDB::get_ref<PaintLayer>(ObjectID(p_layer_id));
		// A layer that got another size is not shown any more, so all its old pixels are gone.
		const bool is_shown = layer.is_valid() && _get_layer_size(layer) == size;
		_emit_region_changed(is_shown ? p_region : Rect2i(Point2i(), size));
	}
}

void PaintPicture::_emit_region_changed(const Rect2i &p_region) {
	const Rect2i region = p_region.intersection(Rect2i(Point2i(), size)); // A layer can get another size than the picture.
	if (region.has_area()) {
		emit_signal(SNAME("region_changed"), region);
	}
}

// For a layer that was added, removed or moved: only where it has pixels, the picture looks different.
void PaintPicture::_emit_layer_region_changed(const Ref<PaintLayer> &p_layer) {
	if (_get_shown_opacity(p_layer) > 0.0f) {
		_emit_region_changed(_get_used_rect(p_layer));
	}
}

void PaintPicture::_set_layers(const TypedArray<PaintLayer> &p_layers) {
	Vector<Ref<PaintLayer>> new_layers;
	Vector2i new_size;
	for (int i = 0; i < p_layers.size(); i++) {
		const Ref<PaintLayer> layer = p_layers[i];
		ERR_CONTINUE_MSG(layer.is_null(), vformat("Layer %d of the picture is left out, it is missing.", i));
		ERR_CONTINUE_MSG(new_layers.size() >= MAX_LAYERS, vformat("Layer %d of the picture is left out, a picture has at most %d layers.", i, MAX_LAYERS));
		ERR_CONTINUE_MSG(new_layers.has(layer), vformat("Layer %d of the picture is left out, it is already in the picture.", i));
		const Vector2i layer_size = _get_layer_size(layer);
		ERR_CONTINUE_MSG(layer_size == Vector2i(), vformat("Layer %d of the picture is left out, it has no pixels.", i));
		ERR_CONTINUE_MSG(!_is_size_valid(layer_size), vformat("Layer %d of the picture is left out, its size %s is larger than %d per side.", i, layer_size, MAX_SIZE));
		ERR_CONTINUE_MSG(!new_layers.is_empty() && layer_size != new_size, vformat("Layer %d of the picture is left out, it must have the size %s, got %s.", i, new_size, layer_size));
		new_size = layer_size;
		new_layers.push_back(layer);
	}
	set_layers(new_layers);
}

void PaintPicture::reset_state() {
	Resource::reset_state();
	// Quiet, because the new layers follow at once.
	for (const Ref<PaintLayer> &layer : layers) {
		_disconnect_layer(layer);
	}
	layers.clear();
	size = Vector2i();
}

void PaintPicture::set_layers(const Vector<Ref<PaintLayer>> &p_layers) {
	if (p_layers == layers) {
		return;
	}
	for (const Ref<PaintLayer> &layer : layers) {
		_disconnect_layer(layer);
	}
	layers = p_layers;
	size = layers.is_empty() ? Vector2i() : _get_layer_size(layers[0]);
	for (const Ref<PaintLayer> &layer : layers) {
		_connect_layer(layer);
	}
	emit_signal(SNAME("layers_changed"));
	_emit_region_changed(Rect2i(Point2i(), size));
}

TypedArray<PaintLayer> PaintPicture::_get_layers() const {
	TypedArray<PaintLayer> result;
	for (const Ref<PaintLayer> &layer : layers) {
		result.push_back(layer);
	}
	return result;
}

Ref<Resource> PaintPicture::_duplicate(const DuplicateParams &p_params) const {
	Ref<PaintPicture> copy = Resource::_duplicate(p_params);
	if (copy.is_null() || !p_params.deep || p_params.subres_mode != RESOURCE_DEEP_DUPLICATE_INTERNAL) {
		return copy;
	}
	// A deep copy still shares resources saved in own files. Two pictures must not share pixels.
	TypedArray<PaintLayer> copied_layers = copy->_get_layers();
	for (int i = 0; i < copied_layers.size(); i++) {
		const Ref<PaintLayer> layer = copied_layers[i];
		if (layers.has(layer)) {
			copied_layers[i] = layer->duplicate(true);
		}
	}
	copy->_set_layers(copied_layers);
	return copy;
}

Ref<PaintPicture> PaintPicture::create(const Vector2i &p_size, const Color &p_background_color) {
	ERR_FAIL_COND_V_MSG(!_is_size_valid(p_size), Ref<PaintPicture>(), vformat("The size of a picture must be from 1 to %d per side, got %s.", MAX_SIZE, p_size));
	const bool is_color_finite = Math::is_finite(p_background_color.r) && Math::is_finite(p_background_color.g) && Math::is_finite(p_background_color.b) && Math::is_finite(p_background_color.a);
	ERR_FAIL_COND_V_MSG(!is_color_finite, Ref<PaintPicture>(), "The background color of a picture must be made of finite numbers.");

	Ref<Image> image = Image::create_empty(p_size.x, p_size.y, false, Image::FORMAT_RGBA8);
	ERR_FAIL_COND_V(image.is_null(), Ref<PaintPicture>());
	image->fill(p_background_color);
	return create_from_image(image);
}

Ref<PaintPicture> PaintPicture::create_from_image(const Ref<Image> &p_image) {
	ERR_FAIL_COND_V_MSG(p_image.is_null() || p_image->is_empty(), Ref<PaintPicture>(), "A picture cannot be created from an empty image.");
	ERR_FAIL_COND_V_MSG(!_is_size_valid(p_image->get_size()), Ref<PaintPicture>(), vformat("The size of a picture must be from 1 to %d per side, got %s.", MAX_SIZE, p_image->get_size()));

	Ref<PaintLayer> layer;
	layer.instantiate();
	layer->set_image(p_image); // Copies and converts to RGBA8, and prints an error if that fails.
	if (layer->get_image().is_null()) {
		return Ref<PaintPicture>();
	}

	Ref<PaintPicture> picture;
	picture.instantiate();
	picture->layers.push_back(layer);
	picture->size = p_image->get_size();
	picture->_connect_layer(layer);
	return picture;
}

Ref<PaintLayer> PaintPicture::get_layer(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, layers.size(), Ref<PaintLayer>());
	return layers[p_index];
}

Ref<PaintLayer> PaintPicture::add_layer(const Ref<PaintLayer> &p_layer, int p_index) {
	ERR_FAIL_COND_V_MSG(layers.is_empty(), Ref<PaintLayer>(), "This picture has no size. Use PaintPicture.create() to make a picture.");
	ERR_FAIL_COND_V_MSG(layers.size() >= MAX_LAYERS, Ref<PaintLayer>(), vformat("A picture has at most %d layers.", MAX_LAYERS));
	ERR_FAIL_COND_V_MSG(p_index < -1 || p_index > layers.size(), Ref<PaintLayer>(), vformat("The index of a new layer must be from -1 to %d, got %d.", layers.size(), p_index));

	Ref<PaintLayer> layer = p_layer;
	if (layer.is_null()) {
		layer.instantiate();
		layer->set_image(Image::create_empty(size.x, size.y, false, Image::FORMAT_RGBA8));
	} else {
		ERR_FAIL_COND_V_MSG(layers.has(layer), Ref<PaintLayer>(), "The layer is already in this picture.");
		const Vector2i layer_size = _get_layer_size(layer);
		ERR_FAIL_COND_V_MSG(layer_size != size, Ref<PaintLayer>(), vformat("The layer must have the size %s of the picture, got %s.", size, layer_size));
	}

	layers.insert(p_index == -1 ? int(layers.size()) : p_index, layer);
	_connect_layer(layer);
	emit_signal(SNAME("layers_changed"));
	_emit_layer_region_changed(layer);
	return layer;
}

void PaintPicture::move_layer(int p_from_index, int p_to_index) {
	ERR_FAIL_INDEX(p_from_index, layers.size());
	ERR_FAIL_INDEX(p_to_index, layers.size());
	if (p_from_index == p_to_index) {
		return;
	}
	const Ref<PaintLayer> layer = layers[p_from_index];
	layers.remove_at(p_from_index);
	layers.insert(p_to_index, layer);
	emit_signal(SNAME("layers_changed"));
	_emit_layer_region_changed(layer);
}

void PaintPicture::remove_layer(int p_index) {
	ERR_FAIL_INDEX(p_index, layers.size());
	ERR_FAIL_COND_MSG(layers.size() == 1, "The last layer of a picture cannot be removed.");
	const Ref<PaintLayer> layer = layers[p_index];
	_disconnect_layer(layer);
	layers.remove_at(p_index);
	emit_signal(SNAME("layers_changed"));
	_emit_layer_region_changed(layer);
}

// Puts a new layer in the place of the merged ones. They stay as they are, because an undo step may still hold them.
void PaintPicture::_merge_layers(int p_first, int p_last) {
	const Ref<Image> image = _mix_layers(layers.slice(p_first, p_last + 1), size, Rect2i(Point2i(), size));
	ERR_FAIL_COND(image.is_null());
	Ref<PaintLayer> merged_layer;
	merged_layer.instantiate();
	merged_layer->set_name(layers[p_first]->get_name());
	merged_layer->set_image(image);

	for (int i = p_last; i >= p_first; i--) {
		_disconnect_layer(layers[i]);
		layers.remove_at(i);
	}
	layers.insert(p_first, merged_layer);
	_connect_layer(merged_layer);
	emit_signal(SNAME("layers_changed")); // No region_changed, the picture looks the same.
}

void PaintPicture::merge_layer_down(int p_index) {
	ERR_FAIL_INDEX(p_index, layers.size());
	ERR_FAIL_COND_MSG(p_index == 0, "The lowest layer has no layer below it to merge with.");
	_merge_layers(p_index - 1, p_index);
}

void PaintPicture::merge_all_layers() {
	if (layers.size() > 1) {
		_merge_layers(0, layers.size() - 1);
	}
}

Ref<Image> PaintPicture::get_image() const {
	return get_region_image(Rect2i(Point2i(), size));
}

Ref<Image> PaintPicture::get_region_image(const Rect2i &p_region) const {
	const Rect2i region = p_region.intersection(Rect2i(Point2i(), size));
	if (!region.has_area()) {
		Ref<Image> empty_image;
		empty_image.instantiate();
		return empty_image;
	}
	return _mix_layers(layers, size, region);
}

void PaintPicture::_bind_methods() {
	ClassDB::bind_static_method("PaintPicture", D_METHOD("create", "size", "background_color"), &PaintPicture::create, DEFVAL(Color(0, 0, 0, 0)));
	ClassDB::bind_static_method("PaintPicture", D_METHOD("create_from_image", "image"), &PaintPicture::create_from_image);

	ClassDB::bind_method(D_METHOD("get_size"), &PaintPicture::get_size);
	ClassDB::bind_method(D_METHOD("get_layer_count"), &PaintPicture::get_layer_count);
	ClassDB::bind_method(D_METHOD("get_layer", "index"), &PaintPicture::get_layer);

	ClassDB::bind_method(D_METHOD("add_layer", "layer", "index"), &PaintPicture::add_layer, DEFVAL(Ref<PaintLayer>()), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("move_layer", "from_index", "to_index"), &PaintPicture::move_layer);
	ClassDB::bind_method(D_METHOD("remove_layer", "index"), &PaintPicture::remove_layer);
	ClassDB::bind_method(D_METHOD("merge_layer_down", "index"), &PaintPicture::merge_layer_down);
	ClassDB::bind_method(D_METHOD("merge_all_layers"), &PaintPicture::merge_all_layers);

	ClassDB::bind_method(D_METHOD("get_image"), &PaintPicture::get_image);

	ClassDB::bind_method(D_METHOD("_set_layers", "layers"), &PaintPicture::_set_layers);
	ClassDB::bind_method(D_METHOD("_get_layers"), &PaintPicture::_get_layers);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_layers", PROPERTY_HINT_ARRAY_TYPE, "PaintLayer", PROPERTY_USAGE_INTERNAL | PROPERTY_USAGE_STORAGE), "_set_layers", "_get_layers");

	ADD_SIGNAL(MethodInfo("layers_changed"));
	ADD_SIGNAL(MethodInfo("region_changed", PropertyInfo(Variant::RECT2I, "region")));

	BIND_CONSTANT(MAX_SIZE);
	BIND_CONSTANT(MAX_LAYERS);
}
