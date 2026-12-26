/**************************************************************************/
/*  paint_picture.h                                                       */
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

#include "core/io/image.h"
#include "core/io/resource.h"
#include "core/templates/hash_map.h"
#include "core/variant/typed_array.h"
#include "scene/resources/paint_layer.h"

// The order of the layers of one picture, and their flat image. It does not change their pixels.
class PaintPicture : public Resource {
	GDCLASS(PaintPicture, Resource);

public:
	static constexpr int MAX_SIZE = 4096;
	static constexpr int MAX_LAYERS = 16;

private:
	Vector<Ref<PaintLayer>> layers; // The first one is at the bottom.
	Vector2i size; // Not saved, it comes from the lowest layer.
	HashMap<ObjectID, float> shown_opacities; // As last seen, 0 for a hidden layer. Tells a new name from a new look.

	void _connect_layer(const Ref<PaintLayer> &p_layer);
	void _disconnect_layer(const Ref<PaintLayer> &p_layer);
	void _layer_changed();
	void _layer_region_changed(const Rect2i &p_region, uint64_t p_layer_id);
	void _emit_region_changed(const Rect2i &p_region);
	void _emit_layer_region_changed(const Ref<PaintLayer> &p_layer);
	void _merge_layers(int p_first, int p_last);

	void _set_layers(const TypedArray<PaintLayer> &p_layers);
	TypedArray<PaintLayer> _get_layers() const;

protected:
	static void _bind_methods();

	virtual Ref<Resource> _duplicate(const DuplicateParams &p_params) const override;

public:
	virtual void reset_state() override; // Before the resource is loaded again in place.

	static Ref<PaintPicture> create(const Vector2i &p_size, const Color &p_background_color = Color(0, 0, 0, 0));
	static Ref<PaintPicture> create_from_image(const Ref<Image> &p_image);

	Vector2i get_size() const { return size; }
	int get_layer_count() const { return layers.size(); }
	Ref<PaintLayer> get_layer(int p_index) const;
	const Vector<Ref<PaintLayer>> &get_layers() const { return layers; }
	void set_layers(const Vector<Ref<PaintLayer>> &p_layers); // Not checked: for a list that this picture had before.

	Ref<PaintLayer> add_layer(const Ref<PaintLayer> &p_layer = Ref<PaintLayer>(), int p_index = -1);
	void move_layer(int p_from_index, int p_to_index);
	void remove_layer(int p_index);
	void merge_layer_down(int p_index);
	void merge_all_layers();

	Ref<Image> get_image() const;
	Ref<Image> get_region_image(const Rect2i &p_region) const; // Only the part of the flat image inside the region.
};
