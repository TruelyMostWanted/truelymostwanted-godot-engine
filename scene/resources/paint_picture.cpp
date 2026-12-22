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

static Vector2i _get_layer_size(const Ref<PaintLayer> &p_layer) {
	const Ref<Image> image = p_layer->get_image();
	return image.is_valid() ? image->get_size() : Vector2i();
}

static bool _is_size_valid(const Vector2i &p_size) {
	return p_size.x >= 1 && p_size.y >= 1 && p_size.x <= PaintPicture::MAX_SIZE && p_size.y <= PaintPicture::MAX_SIZE;
}

void PaintPicture::_connect_layer(const Ref<PaintLayer> &p_layer) {
	p_layer->connect_changed(callable_mp(this, &PaintPicture::_layer_changed));
}

void PaintPicture::_disconnect_layer(const Ref<PaintLayer> &p_layer) {
	p_layer->disconnect_changed(callable_mp(this, &PaintPicture::_layer_changed));
}

void PaintPicture::_layer_changed() {
	emit_signal(SNAME("layers_changed"));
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
	if (new_layers == layers) {
		return;
	}

	for (const Ref<PaintLayer> &layer : layers) {
		_disconnect_layer(layer);
	}
	layers = new_layers;
	size = new_size;
	for (const Ref<PaintLayer> &layer : layers) {
		_connect_layer(layer);
	}
	emit_signal(SNAME("layers_changed"));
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
}

void PaintPicture::remove_layer(int p_index) {
	ERR_FAIL_INDEX(p_index, layers.size());
	ERR_FAIL_COND_MSG(layers.size() == 1, "The last layer of a picture cannot be removed.");
	_disconnect_layer(layers[p_index]);
	layers.remove_at(p_index);
	emit_signal(SNAME("layers_changed"));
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

	ClassDB::bind_method(D_METHOD("_set_layers", "layers"), &PaintPicture::_set_layers);
	ClassDB::bind_method(D_METHOD("_get_layers"), &PaintPicture::_get_layers);
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_layers", PROPERTY_HINT_ARRAY_TYPE, "PaintLayer", PROPERTY_USAGE_INTERNAL | PROPERTY_USAGE_STORAGE), "_set_layers", "_get_layers");

	ADD_SIGNAL(MethodInfo("layers_changed"));

	BIND_CONSTANT(MAX_SIZE);
	BIND_CONSTANT(MAX_LAYERS);
}
