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
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/paint_toolbar.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/slider.h"
#include "scene/gui/tree.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/paint_step.h"
#include "scene/theme/theme_db.h"

// Called for every change of canvas, picture or layers. It compares first, so a stroke does not build the list again.
void PaintLayerPanel::_update_state() {
	const PaintCanvas *canvas = get_paint_canvas();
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
		// The canvas may hear later that layers have disappeared.
		TreeItem *active_item = items[MIN(canvas->get_active_layer(), int(items.size()) - 1)];
		if (list->get_selected() != active_item) {
			active_item->select(COLUMN_NAME); // `Tree::set_selected()` does not draw the list again.
			list->ensure_cursor_is_visible();
		}
	}
	updating = false;

	for (int i = 0; i < ACTION_BUTTON_MAX; i++) {
		action_buttons[i]->set_disabled(!_is_action_possible(LayerAction(i))); // It keeps the focus, for the keyboard and the gamepad.
	}
	opacity_slider->set_editable(!layers.is_empty());
	opacity_slider->set_value_no_signal(layers.is_empty() ? 1.0 : layers[MIN(canvas->get_active_layer(), int(layers.size()) - 1)]->get_opacity());

	size_label->set_visible(!layers.is_empty());
	if (!layers.is_empty()) {
		const Vector2i size = picture->get_size();
		size_label->set_text(vformat("%d x %d px, %s", size.x, size.y, get_memory_text(size, layers.size())));
	}
}

// Every pixel of a layer has 4 bytes.
String PaintLayerPanel::get_memory_text(const Vector2i &p_size, int p_layer_count) {
	const double kibibytes = double(p_size.x) * p_size.y * 4 * p_layer_count / 1024;
	if (kibibytes < 1024) {
		return vformat("%.1f KiB", kibibytes);
	}
	if (kibibytes < 1024 * 1024) {
		return vformat("%.1f MiB", kibibytes / 1024);
	}
	return vformat("%.1f GiB", kibibytes / (1024 * 1024));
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

// The list hears of a new theme after the panel, so the panel asks for the values of a tree itself.
void PaintLayerPanel::_update_theme() {
	const Ref<Texture2D> icons[ACTION_BUTTON_MAX] = { theme_cache.add, theme_cache.duplicate, theme_cache.remove, theme_cache.move_up, theme_cache.move_down };
	const int button_size = MAX(0, theme_cache.button_size);
	for (int i = 0; i < ACTION_BUTTON_MAX; i++) {
		action_buttons[i]->set_button_icon(icons[i]);
		action_buttons[i]->set_custom_minimum_size(Size2(button_size, button_size));
	}

	const int row_height = MAX(0, theme_cache.row_height);
	const Color name_color = get_theme_color(SceneStringName(font_color), SNAME("Tree"));
	for (TreeItem *item : items) {
		item->set_custom_minimum_height(row_height);
		item->set_custom_color(COLUMN_OPACITY, Color(name_color, name_color.a * 0.7f));
	}
	if (theme_cache.visible.is_valid()) {
		list->set_column_custom_minimum_width(COLUMN_EYE, theme_cache.visible->get_width() + Math::round(12 * get_theme_default_base_scale()));
	}

	const float scale = get_theme_default_base_scale();
	opacity_margin->set_custom_minimum_size(Size2(Math::round(4 * scale), 0));
	const int right_margin = MAX(get_theme_constant(SNAME("inner_item_margin_right"), SNAME("Tree")), int(Math::round(6 * scale)));
	if (!list->has_theme_constant_override(SNAME("inner_item_margin_right")) || list->get_theme_constant(SNAME("inner_item_margin_right")) != right_margin) {
		list->add_theme_constant_override("inner_item_margin_right", right_margin);
	}
	// As wide as its longest text, or the tree cuts off the percent sign.
	int opacity_width = Math::round(56 * scale);
	const Ref<Font> list_font = get_theme_font(SceneStringName(font), SNAME("Tree"));
	if (list_font.is_valid()) {
		const int text_width = int(Math::ceil(list_font->get_string_size("100 %", HORIZONTAL_ALIGNMENT_LEFT, -1, get_theme_font_size(SceneStringName(font_size), SNAME("Tree"))).x)) + 1;
		opacity_width = MAX(opacity_width, text_width + get_theme_constant(SNAME("h_separation"), SNAME("Tree")) + get_theme_constant(SNAME("inner_item_margin_left"), SNAME("Tree")) + right_margin);
	}
	list->set_column_custom_minimum_width(COLUMN_OPACITY, opacity_width);

	// The list is as high as its rows if there is room, and scrolls if not. Four rows can always be seen.
	const Ref<StyleBox> list_panel = get_theme_stylebox(SceneStringName(panel), SNAME("Tree"));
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
	PaintCanvas *canvas = get_paint_canvas();
	const TreeItem *item = list->get_selected();
	if (!updating && canvas && item) {
		canvas->set_active_layer(item->get_metadata(COLUMN_NAME));
	}
}

bool PaintLayerPanel::_is_action_possible(LayerAction p_action) const {
	const PaintCanvas *canvas = get_paint_canvas();
	const int count = layers.size();
	if (!canvas || count == 0) {
		return false;
	}
	switch (p_action) {
		case ACTION_ADD:
		case ACTION_DUPLICATE:
			return count < PaintPicture::MAX_LAYERS;
		case ACTION_REMOVE:
		case ACTION_MERGE_ALL:
			return count > 1;
		case ACTION_MOVE_UP:
			return canvas->get_active_layer() < count - 1;
		case ACTION_MOVE_DOWN:
		case ACTION_MERGE_DOWN:
			return canvas->get_active_layer() > 0;
		default:
			return false;
	}
}

// The next number that no layer has.
String PaintLayerPanel::_get_new_layer_name() const {
	for (int number = layers.size() + 1;; number++) {
		const String new_name = vformat(atr(ETR("Layer %d")), number);
		bool is_used = false;
		for (int i = 0; i < layers.size(); i++) {
			is_used = is_used || _get_layer_name(i) == new_name;
		}
		if (!is_used) {
			return new_name;
		}
	}
}

void PaintLayerPanel::_action_pressed(int p_action) {
	const LayerAction action = LayerAction(p_action);
	if (!_is_action_possible(action)) {
		return;
	}
	PaintCanvas *canvas = get_paint_canvas();
	canvas->cancel_stroke(); // It may be on a layer that disappears.
	const Ref<PaintPicture> changed_picture = picture;
	const Vector<Ref<PaintLayer>> layers_before = layers;
	const int active_layer = canvas->get_active_layer();

	String action_name;
	int new_active_layer = active_layer;
	switch (action) {
		case ACTION_ADD: {
			action_name = ETR("Add Layer");
			const String new_name = _get_new_layer_name();
			new_active_layer = active_layer + 1;
			changed_picture->add_layer(Ref<PaintLayer>(), new_active_layer)->set_name(new_name);
		} break;
		case ACTION_DUPLICATE: {
			action_name = ETR("Duplicate Layer");
			const Ref<PaintLayer> copy = layers[active_layer]->duplicate(true);
			copy->set_name(vformat(atr(ETR("%s Copy")), _get_layer_name(active_layer)));
			new_active_layer = active_layer + 1;
			changed_picture->add_layer(copy, new_active_layer);
		} break;
		case ACTION_REMOVE: {
			action_name = ETR("Remove Layer");
			new_active_layer = MAX(0, active_layer - 1);
			changed_picture->remove_layer(active_layer);
		} break;
		case ACTION_MOVE_UP: {
			action_name = ETR("Move Layer");
			new_active_layer = active_layer + 1;
			changed_picture->move_layer(active_layer, new_active_layer);
		} break;
		case ACTION_MOVE_DOWN: {
			action_name = ETR("Move Layer");
			new_active_layer = active_layer - 1;
			changed_picture->move_layer(active_layer, new_active_layer);
		} break;
		case ACTION_MERGE_DOWN: {
			action_name = ETR("Merge Down");
			new_active_layer = active_layer - 1;
			changed_picture->merge_layer_down(active_layer);
		} break;
		case ACTION_MERGE_ALL: {
			action_name = ETR("Merge All");
			new_active_layer = 0;
			changed_picture->merge_all_layers();
		} break;
		default:
			return;
	}
	const Ref<PaintStep> step = PaintStep::create_from_layers(changed_picture, action_name, layers_before);
	canvas = get_paint_canvas(); // A listener may have freed it or given it another picture.
	if (canvas && canvas->get_picture() == changed_picture && new_active_layer < changed_picture->get_layer_count()) {
		canvas->set_active_layer(new_active_layer);
	}
	_finish_step(step);
}

void PaintLayerPanel::_finish_step(const Ref<PaintStep> &p_step) {
	if (p_step.is_valid()) {
		emit_signal(SNAME("step_finished"), p_step);
	}
}

void PaintLayerPanel::_eye_pressed(TreeItem *p_item, int p_column, int p_id, MouseButton p_button) {
	if (p_button == MouseButton::LEFT) {
		_toggle_visible(p_item->get_metadata(COLUMN_NAME));
	}
}

void PaintLayerPanel::_toggle_visible(int p_layer) {
	ERR_FAIL_INDEX(p_layer, layers.size());
	const Ref<PaintLayer> layer = layers[p_layer];
	const Ref<PaintLayer> look_before = PaintStep::copy_look(layer);
	const Ref<PaintPicture> changed_picture = picture;
	layer->set_visible(!layer->is_visible());
	_finish_step(PaintStep::create_from_look(changed_picture, layer, look_before->is_visible() ? ETR("Hide Layer") : ETR("Show Layer"), look_before));
}

void PaintLayerPanel::_opacity_drag_started() {
	dragging_opacity = true;
}

void PaintLayerPanel::_opacity_changed(double p_opacity) {
	const PaintCanvas *canvas = get_paint_canvas();
	if (!canvas || layers.is_empty()) {
		return;
	}
	const Ref<PaintLayer> layer = layers[canvas->get_active_layer()];
	if (opacity_layer != layer) {
		_finish_opacity(); // Another layer was chosen in the middle of it.
		opacity_layer = layer;
		opacity_look_before = PaintStep::copy_look(layer);
	}
	layer->set_opacity(p_opacity);
	if (!dragging_opacity) {
		_finish_opacity(); // Keys and the wheel.
	}
}

void PaintLayerPanel::_opacity_drag_ended() {
	dragging_opacity = false;
	_finish_opacity();
}

void PaintLayerPanel::_finish_opacity() {
	if (opacity_layer.is_null()) {
		return;
	}
	const Ref<PaintLayer> layer = opacity_layer;
	const Ref<PaintLayer> look_before = opacity_look_before;
	opacity_layer.unref();
	opacity_look_before.unref();
	if (picture.is_valid() && layers.has(layer)) {
		_finish_step(PaintStep::create_from_look(picture, layer, ETR("Layer Opacity"), look_before));
	}
}

void PaintLayerPanel::_start_rename() {
	TreeItem *item = list->get_selected();
	if (item) {
		list->set_selected(item, COLUMN_NAME); // The last click may have been on another column.
		list->edit_selected(true);
	}
}

// Comes only when the name was accepted. Escape keeps the old one without a word.
void PaintLayerPanel::_item_edited() {
	const TreeItem *item = list->get_edited();
	if (!item || list->get_edited_column() != COLUMN_NAME) {
		return;
	}
	const int index = item->get_metadata(COLUMN_NAME);
	ERR_FAIL_INDEX(index, layers.size());
	const String new_name = item->get_text(COLUMN_NAME).strip_edges();
	if (new_name.is_empty() || new_name == _get_layer_name(index)) {
		_update_state(); // Shows the old name again.
		return;
	}
	const Ref<PaintLayer> layer = layers[index];
	const Ref<PaintLayer> look_before = PaintStep::copy_look(layer);
	const Ref<PaintPicture> changed_picture = picture;
	layer->set_name(new_name);
	_finish_step(PaintStep::create_from_look(changed_picture, layer, ETR("Rename Layer"), look_before));
}

// Before the list itself gets the event.
void PaintLayerPanel::_list_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventScreenTouch> touch = p_event;
	if (touch.is_valid()) {
		if (touch->is_pressed() && touch->get_index() == 0) {
			press_time = 0.0;
			press_position = touch->get_position();
			set_process_internal(true);
		} else {
			_stop_press();
		}
		return;
	}
	const Ref<InputEventScreenDrag> drag = p_event;
	if (drag.is_valid()) {
		if (drag->get_position().distance_to(press_position) > 10 * get_theme_default_base_scale()) {
			_stop_press(); // The finger scrolls.
		}
		return;
	}

	const TreeItem *item = list->get_selected();
	if (!item || !p_event->is_pressed() || p_event->is_echo()) {
		return;
	}
	const Ref<InputEventKey> key = p_event;
	const Ref<InputEventJoypadButton> joy_button = p_event;
	// By default, `ui_accept` has no button of a gamepad. If a game swaps A and B, its actions count.
	const bool is_button_a = joy_button.is_valid() && joy_button->get_button_index() == JoyButton::A && !p_event->is_action("ui_cancel", true);
	if (key.is_valid() && key->get_keycode() == Key::F2) {
		_start_rename();
	} else if (p_event->is_action("ui_menu", true)) {
		_open_menu(list->get_item_rect(const_cast<TreeItem *>(item), COLUMN_NAME).get_center());
	} else if (p_event->is_action("ui_accept", true) || is_button_a) {
		_toggle_visible(item->get_metadata(COLUMN_NAME)); // The eye has no focus of its own.
	} else {
		return;
	}
	list->accept_event();
}

void PaintLayerPanel::_item_mouse_selected(const Vector2 &p_position, MouseButton p_button) {
	if (p_button == MouseButton::RIGHT) {
		_open_menu(p_position);
	}
}

void PaintLayerPanel::_open_menu(const Point2 &p_list_position) {
	menu->set_item_disabled(menu->get_item_index(ACTION_MERGE_DOWN), !_is_action_possible(ACTION_MERGE_DOWN));
	menu->set_item_disabled(menu->get_item_index(ACTION_MERGE_ALL), !_is_action_possible(ACTION_MERGE_ALL));
	menu->set_position(list->get_screen_position() + p_list_position);
	menu->reset_size();
	menu->popup();
}

void PaintLayerPanel::_stop_press() {
	press_time = -1.0;
	set_process_internal(false);
}

void PaintLayerPanel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_INTERNAL_PROCESS: {
			press_time += get_process_delta_time();
			if (press_time > 0.5) {
				_stop_press();
				TreeItem *item = list->get_item_at_position(press_position);
				if (item) {
					item->select(COLUMN_NAME);
					_open_menu(press_position);
				}
			}
		} break;

		case NOTIFICATION_EXIT_TREE: {
			_stop_press();
		} break;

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
	PaintCanvas *old_canvas = get_paint_canvas();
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

PaintCanvas *PaintLayerPanel::get_paint_canvas() const {
	return ObjectDB::get_instance<PaintCanvas>(canvas_id);
}

void PaintLayerPanel::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_canvas", "value"), &PaintLayerPanel::set_canvas);
	ClassDB::bind_method(D_METHOD("get_paint_canvas"), &PaintLayerPanel::get_paint_canvas);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "canvas", PROPERTY_HINT_NODE_TYPE, PaintCanvas::get_class_static()), "set_canvas", "get_paint_canvas");

	ADD_SIGNAL(MethodInfo("step_finished", PropertyInfo(Variant::OBJECT, "step", PROPERTY_HINT_RESOURCE_TYPE, PaintStep::get_class_static())));

	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, PaintLayerPanel, button_size);
	BIND_THEME_ITEM(Theme::DATA_TYPE_CONSTANT, PaintLayerPanel, row_height);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintLayerPanel, add);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintLayerPanel, duplicate);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintLayerPanel, remove);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintLayerPanel, move_up);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintLayerPanel, move_down);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintLayerPanel, visible);
	BIND_THEME_ITEM(Theme::DATA_TYPE_ICON, PaintLayerPanel, hidden);
}

PaintLayerPanel::PaintLayerPanel() {
	title_label = memnew(Label(ETR("Layers")));
	add_child(title_label, false, INTERNAL_MODE_FRONT);

	HBoxContainer *button_box = memnew(HBoxContainer);
	add_child(button_box, false, INTERNAL_MODE_FRONT);
	const String button_names[ACTION_BUTTON_MAX] = { ETR("Add Layer"), ETR("Duplicate Layer"), ETR("Remove Layer"), ETR("Move Up"), ETR("Move Down") };
	for (int i = 0; i < ACTION_BUTTON_MAX; i++) {
		if (i == ACTION_MOVE_UP) {
			button_box->add_child(memnew(VSeparator));
		}
		Button *button = memnew(Button);
		button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		button->set_tooltip_text(button_names[i]);
		button->set_accessibility_name(button_names[i]);
		button->connect(SceneStringName(pressed), callable_mp(this, &PaintLayerPanel::_action_pressed).bind(i));
		button_box->add_child(button);
		action_buttons[i] = button;
	}

	opacity_slider = memnew(PaintSlider(ETR("Opacity")));
	opacity_slider->get_slider()->set_h_size_flags(SIZE_EXPAND_FILL);
	opacity_slider->get_slider()->connect(SNAME("drag_started"), callable_mp(this, &PaintLayerPanel::_opacity_drag_started));
	opacity_slider->get_slider()->connect(SceneStringName(value_changed), callable_mp(this, &PaintLayerPanel::_opacity_changed));
	opacity_slider->get_slider()->connect(SNAME("drag_ended"), callable_mp(this, &PaintLayerPanel::_opacity_drag_ended).unbind(1));
	opacity_margin = memnew(Control);
	opacity_margin->set_mouse_filter(MOUSE_FILTER_IGNORE);
	opacity_slider->add_child(opacity_margin, false, INTERNAL_MODE_BACK);
	add_child(opacity_slider, false, INTERNAL_MODE_FRONT);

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
	list->set_allow_rmb_select(true);
	list->connect(SceneStringName(item_selected), callable_mp(this, &PaintLayerPanel::_item_selected));
	list->connect(SceneStringName(gui_input), callable_mp(this, &PaintLayerPanel::_list_input));
	list->connect(SNAME("item_activated"), callable_mp(this, &PaintLayerPanel::_start_rename)); // A double click.
	list->connect(SNAME("item_icon_double_clicked"), callable_mp(this, &PaintLayerPanel::_start_rename));
	list->connect(SNAME("item_edited"), callable_mp(this, &PaintLayerPanel::_item_edited));
	list->connect(SNAME("item_mouse_selected"), callable_mp(this, &PaintLayerPanel::_item_mouse_selected));
	list->connect(SNAME("button_clicked"), callable_mp(this, &PaintLayerPanel::_eye_pressed));
	add_child(list, false, INTERNAL_MODE_FRONT);

	size_label = memnew(Label);
	size_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	size_label->set_self_modulate(Color(1, 1, 1, 0.7));
	add_child(size_label, false, INTERNAL_MODE_FRONT);
	size_label->hide();

	menu = memnew(PopupMenu);
	menu->add_item(ETR("Merge Down"), ACTION_MERGE_DOWN);
	menu->add_item(ETR("Merge All"), ACTION_MERGE_ALL);
	menu->connect(SceneStringName(id_pressed), callable_mp(this, &PaintLayerPanel::_action_pressed));
	add_child(menu, false, INTERNAL_MODE_FRONT);
	_update_state();
}
