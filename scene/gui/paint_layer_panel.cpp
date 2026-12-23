/**************************************************************************/
/*  paint_layer_panel.cpp                                                 */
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

#include "paint_layer_panel.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/label.h"
#include "scene/gui/tree.h"
#include "scene/resources/image_texture.h"
#include "scene/theme/theme_db.h"

// Called for every change of canvas, picture or layers. It compares first, so a stroke does not build the list again.
void PaintLayerPanel::_update_state() {
	const PaintCanvas *canvas = get_canvas();
	const Ref<PaintPicture> new_picture = canvas ? canvas->get_picture() : Ref<PaintPicture>();
	if (picture != new_picture) {
		const Callable update = callable_mp(this, &PaintLayerPanel::_update_state);
		if (picture.is_valid()) {
			picture->disconnect(SNAME("layers_changed"), update);
		}
		picture = new_picture;
		if (picture.is_valid()) {
			picture->connect(SNAME("layers_changed"), update);
		}
	}

	updating = true;
	const Vector<Ref<PaintLayer>> new_layers = picture.is_valid() ? picture->get_layers() : Vector<Ref<PaintLayer>>();
	if (layers != new_layers) {
		for (const Ref<PaintLayer> &layer : layers) {
			layer->disconnect(SNAME("region_changed"), callable_mp(this, &PaintLayerPanel::_layer_region_changed));
		}
		layers = new_layers;
		_update_layers();
	}

	for (int i = 0; i < layers.size(); i++) {
		TreeItem *item = items[i];
		const bool is_layer_visible = layers[i]->is_visible();
		item->set_button(COLUMN_EYE, 0, is_layer_visible ? theme_cache.visible : theme_cache.hidden);
		item->set_button_description(COLUMN_EYE, 0, is_layer_visible ? atr(ETR("Visible")) : atr(ETR("Hidden")));
		item->set_text(COLUMN_NAME, _get_layer_name(i));
		item->set_text(COLUMN_OPACITY, vformat("%d %%", int(Math::round(layers[i]->get_opacity() * 100))));
	}
	if (canvas && !layers.is_empty()) {
		TreeItem *active_item = items[canvas->get_active_layer()];
		if (list->get_selected() != active_item) {
			list->set_selected(active_item, COLUMN_NAME);
			list->ensure_cursor_is_visible();
		}
	}
	updating = false;

	size_label->set_visible(!layers.is_empty());
	if (!layers.is_empty()) {
		const Vector2i size = picture->get_size();
		const double kibibytes = double(size.x) * size.y * 4 * layers.size() / 1024;
		String memory;
		if (kibibytes < 1024) {
			memory = vformat("%.1f KiB", kibibytes);
		} else if (kibibytes < 1024 * 1024) {
			memory = vformat("%.1f MiB", kibibytes / 1024);
		} else {
			memory = vformat("%.1f GiB", kibibytes / (1024 * 1024));
		}
		size_label->set_text(vformat("%d x %d px, %s", size.x, size.y, memory));
	}
}

// One row for each layer.
void PaintLayerPanel::_update_layers() {
	list->clear();
	items.clear();
	old_previews.clear();
	items.resize(layers.size());
	TreeItem *root = list->create_item();
	for (int i = layers.size() - 1; i >= 0; i--) {
		const ObjectID layer_id = layers[i]->get_instance_id();
		Ref<PaintLayer> layer = layers[i];
		layer->connect(SNAME("region_changed"), callable_mp(this, &PaintLayerPanel::_layer_region_changed).bind(uint64_t(layer_id)));
		old_previews.insert(layer_id);

		TreeItem *item = list->create_item(root);
		item->set_metadata(COLUMN_NAME, i);
		item->set_auto_translate_mode(COLUMN_NAME, AUTO_TRANSLATE_MODE_DISABLED);
		item->add_button(COLUMN_EYE, theme_cache.visible, 0, false, ETR("Show or Hide Layer"));
		item->set_text_overrun_behavior(COLUMN_NAME, TextServer::OVERRUN_TRIM_ELLIPSIS);
		item->set_text_alignment(COLUMN_OPACITY, HORIZONTAL_ALIGNMENT_RIGHT);
		items.write[i] = item;
	}
	_update_theme();
	_queue_previews();
}

void PaintLayerPanel::_update_theme() {
	const int row_height = MAX(0, theme_cache.row_height);
	const Color name_color = list->get_theme_color(SceneStringName(font_color));
	for (TreeItem *item : items) {
		item->set_custom_minimum_height(row_height);
		item->set_custom_color(COLUMN_OPACITY, Color(name_color, name_color.a * 0.7f));
	}
	if (theme_cache.visible.is_valid()) {
		list->set_column_custom_minimum_width(COLUMN_EYE, theme_cache.visible->get_width() + Math::round(12 * get_theme_default_base_scale()));
	}
	list->set_column_custom_minimum_width(COLUMN_OPACITY, Math::round(56 * get_theme_default_base_scale()));

	// The list is as high as its rows if there is room, and scrolls if not. Four rows can always be seen.
	const Ref<StyleBox> list_panel = list->get_theme_stylebox(SceneStringName(panel));
	const int border = list_panel.is_valid() ? int(Math::ceil(list_panel->get_minimum_size().y)) : 0;
	list->set_custom_minimum_size(Size2(0, row_height * CLAMP(int(items.size()), 1, 4) + border));
	list->set_custom_maximum_size(Size2(-1, row_height * MAX(int(items.size()), 1) + border));
}

void PaintLayerPanel::_layer_region_changed(const Rect2i &p_region, uint64_t p_layer_id) {
	old_previews.insert(ObjectID(p_layer_id));
	_queue_previews();
}

// A stroke changes a layer many times per frame, the previews follow once.
void PaintLayerPanel::_queue_previews() {
	if (!previews_queued && is_visible_in_tree()) {
		previews_queued = true;
		callable_mp(this, &PaintLayerPanel::_update_previews).call_deferred();
	}
}

void PaintLayerPanel::_update_previews() {
	previews_queued = false;
	for (int i = 0; i < layers.size(); i++) {
		if (old_previews.has(layers[i]->get_instance_id())) {
			items[i]->set_icon(COLUMN_NAME, _make_preview(layers[i]));
		}
	}
	old_previews.clear();
}

// Takes a fixed number of samples, so a large picture costs the same as a small one.
Ref<Texture2D> PaintLayerPanel::_make_preview(const Ref<PaintLayer> &p_layer) const {
	constexpr int SAMPLES = 3; // Per side of a pixel of the preview.

	const Ref<Image> image = p_layer->get_image();
	if (image.is_null()) {
		return Ref<Texture2D>(); // The layer is just being loaded again.
	}
	const int side = MAX(8, theme_cache.row_height - int(Math::round(8 * get_theme_default_base_scale())));
	const int check_side = MAX(1, side / 6);
	const Color light_color = get_theme_color(SNAME("checker_light_color"), SNAME("PaintCanvas"));
	const Color dark_color = get_theme_color(SNAME("checker_dark_color"), SNAME("PaintCanvas"));
	const Size2 picture_size = image->get_size();
	const Size2i shown_size = Size2i((picture_size * (side / MAX(picture_size.x, picture_size.y))).round()).maxi(1);
	const Point2i corner = (Size2i(side, side) - shown_size) / 2;

	Ref<Image> preview = Image::create_empty(side, side, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < shown_size.y; y++) {
		for (int x = 0; x < shown_size.x; x++) {
			Color sum = Color(0, 0, 0, 0); // With alpha multiplied, or transparent pixels would give a dark edge.
			for (int i = 0; i < SAMPLES * SAMPLES; i++) {
				const int sample_x = int((x + (i % SAMPLES + 0.5f) / SAMPLES) * picture_size.x / shown_size.x);
				const int sample_y = int((y + (i / SAMPLES + 0.5f) / SAMPLES) * picture_size.y / shown_size.y);
				const Color sample = image->get_pixel(MIN(sample_x, image->get_width() - 1), MIN(sample_y, image->get_height() - 1));
				sum += Color(sample.r * sample.a, sample.g * sample.a, sample.b * sample.a, sample.a);
			}
			sum /= SAMPLES * SAMPLES;
			const Color check_color = (x / check_side + y / check_side) % 2 == 0 ? light_color : dark_color;
			const float rest = 1.0f - sum.a;
			preview->set_pixel(corner.x + x, corner.y + y, Color(sum.r + check_color.r * rest, sum.g + check_color.g * rest, sum.b + check_color.b * rest));
		}
	}
	return ImageTexture::create_from_image(preview);
}

String PaintLayerPanel::_get_layer_name(int p_layer) const {
	const String layer_name = layers[p_layer]->get_name();
	return layer_name.is_empty() ? vformat(atr(ETR("Layer %d")), p_layer + 1) : layer_name;
}

void PaintLayerPanel::_item_selected() {
	PaintCanvas *canvas = get_canvas();
	const TreeItem *item = list->get_selected();
	if (!updating && canvas && item) {
		canvas->set_active_layer(item->get_metadata(COLUMN_NAME));
	}
}

void PaintLayerPanel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			_update_theme();
			_update_state();
			for (const Ref<PaintLayer> &layer : layers) {
				old_previews.insert(layer->get_instance_id()); // The rows can have another height.
			}
			_queue_previews();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_update_state();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (!old_previews.is_empty()) {
				_queue_previews();
			}
		} break;
	}
}

void PaintLayerPanel::set_canvas(PaintCanvas *p_canvas) {
	PaintCanvas *old_canvas = get_canvas();
	if (old_canvas == p_canvas && p_canvas) {
		return;
	}
	const Callable update = callable_mp(this, &PaintLayerPanel::_update_state);
	if (old_canvas) {
		old_canvas->disconnect(SNAME("settings_changed"), update);
		old_canvas->disconnect(SceneStringName(tree_exited), update);
	}
	canvas_id = p_canvas ? p_canvas->get_instance_id() : ObjectID();
	if (p_canvas) {
		p_canvas->connect(SNAME("settings_changed"), update);
		p_canvas->connect(SceneStringName(tree_exited), update, CONNECT_DEFERRED); // It may be freed right after.
	}
	_update_state();
}

PaintCanvas *PaintLayerPanel::get_canvas() const {
	return ObjectDB::get_instance<PaintCanvas>(canvas_id);
}

void PaintLayerPanel::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_canvas", "value"), &PaintLayerPanel::set_canvas);
	ClassDB::bind_method(D_METHOD("get_canvas"), &PaintLayerPanel::get_canvas);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "canvas", PROPERTY_HINT_NODE_TYPE, PaintCanvas::get_class_static()), "set_canvas", "get_canvas");

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, PaintLayerPanel, row_height);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintLayerPanel, visible);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintLayerPanel, hidden);
}

PaintLayerPanel::PaintLayerPanel() {
	title_label = memnew(Label(ETR("Layers")));
	add_child(title_label, false, INTERNAL_MODE_FRONT);

	list = memnew(Tree);
	list->set_columns(COLUMN_MAX);
	list->set_hide_root(true);
	list->set_hide_folding(true);
	list->set_select_mode(Tree::SELECT_ROW);
	list->set_column_expand(COLUMN_EYE, false);
	list->set_column_expand(COLUMN_OPACITY, false);
	list->set_v_size_flags(SIZE_EXPAND_FILL);
	list->set_accessibility_name(ETR("Layers"));
	// The rows touch each other, their height is `row_height`.
	list->add_theme_constant_override("v_separation", 0);
	list->add_theme_constant_override("item_margin", 0);
	list->connect(SceneStringName(item_selected), callable_mp(this, &PaintLayerPanel::_item_selected));
	add_child(list, false, INTERNAL_MODE_FRONT);

	size_label = memnew(Label);
	size_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	size_label->set_self_modulate(Color(1, 1, 1, 0.7));
	add_child(size_label, false, INTERNAL_MODE_FRONT);
	size_label->hide();
}
