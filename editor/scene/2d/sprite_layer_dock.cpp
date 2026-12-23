/**************************************************************************/
/*  sprite_layer_dock.cpp                                                 */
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

#include "sprite_layer_dock.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/gui/editor_spin_slider.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/resources/style_box_flat.h"

// Sizes of the MOCKUP, before the scale of the editor.
static constexpr float TILE_WIDTH = 92;
static constexpr float TILE_HEIGHT = 116;
static constexpr float TILE_GAP = 6;
static const Rect2 PICTURE_RECT = Rect2(12, 8, 68, 66);

static Ref<StyleBoxFlat> _make_tile_style(const Color &p_color) {
	Ref<StyleBoxFlat> style;
	style.instantiate();
	style->set_bg_color(p_color);
	style->set_corner_radius_all(Math::round(3 * EDSCALE));
	return style;
}

static Color _get_tile_color(const Control *p_control, bool p_hovered) {
	return p_control->get_theme_color(SNAME("mono_color"), EditorStringName(Editor)) * Color(1, 1, 1, p_hovered ? 0.1 : 0.05);
}

void SpriteSetEntryTile::_set_picture(const Ref<Texture2D> &p_picture) {
	if (picture == p_picture) {
		return;
	}
	picture = p_picture;
	// A small image grows, and pixel art must not blur then.
	const bool grows = picture.is_valid() && picture->get_width() * 2 <= PICTURE_RECT.size.x * EDSCALE && picture->get_height() * 2 <= PICTURE_RECT.size.y * EDSCALE;
	set_texture_filter(grows ? TEXTURE_FILTER_NEAREST : TEXTURE_FILTER_PARENT_NODE);
	queue_redraw();
}

void SpriteSetEntryTile::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			const Color font_color = get_theme_color(SceneStringName(font_color), SNAME("Label"));
			number_label->add_theme_color_override(SceneStringName(font_color), font_color * Color(1, 1, 1, 0.6));
			queue_redraw();
		} break;

		case NOTIFICATION_MOUSE_ENTER:
		case NOTIFICATION_MOUSE_EXIT:
		case NOTIFICATION_FOCUS_ENTER:
		case NOTIFICATION_FOCUS_EXIT: {
			queue_redraw();
		} break;

		case NOTIFICATION_DRAW: {
			const Rect2 rect = Rect2(Point2(), get_size());
			const bool hovered = entry.is_valid() && is_visible_in_tree() && rect.has_point(get_local_mouse_position());
			if (selected) {
				draw_style_box(_make_tile_style(get_theme_color(SNAME("accent_color"), EditorStringName(Editor)) * Color(1, 1, 1, 0.42)), rect);
			} else {
				draw_style_box(_make_tile_style(_get_tile_color(this, hovered)), rect);
			}

			const Rect2 area = Rect2(PICTURE_RECT.position * EDSCALE, PICTURE_RECT.size * EDSCALE);
			if (entry.is_null()) {
				const Ref<Texture2D> icon = get_editor_theme_icon(SNAME("NodeWarning"));
				draw_texture(icon, (area.get_center() - icon->get_size() / 2).round(), Color(1, 1, 1, 0.7));
			} else if (picture.is_valid() && picture->get_width() > 0 && picture->get_height() > 0) {
				// All pictures stand on one line. A small one grows by whole steps, so its pixels stay even.
				const Size2 picture_size = picture->get_size();
				const real_t fit = MIN(area.size.x / picture_size.x, area.size.y / picture_size.y);
				const Size2 drawn = picture_size * (fit >= 1 ? Math::floor(fit) : fit);
				draw_texture_rect(picture, Rect2(Point2(area.get_center().x - drawn.x / 2, area.get_end().y - drawn.y).round(), drawn));
			}
			if (is_animated()) {
				const Ref<Texture2D> icon = get_editor_theme_icon(SNAME("Play"));
				draw_texture(icon, Point2(get_size().x - icon->get_width() - 5 * EDSCALE, 5 * EDSCALE).round());
			}
			if (has_focus(true)) {
				draw_style_box(get_theme_stylebox(SNAME("focus"), SNAME("ItemList")), rect);
			}
		} break;
	}
}

void SpriteSetEntryTile::setup(int32_t p_id, const Ref<SpriteSetEntry> &p_entry, int p_sprite_count) {
	id = p_id;
	entry = p_entry;
	if (entry.is_valid()) {
		name_label->set_text(entry->get_name());
		number_label->set_text(itos(id));
		set_tooltip_text(entry->get_name());
		_set_picture(entry->get_first_texture());
	} else {
		name_label->set_text(TTR("missing"));
		number_label->set_text(vformat(TTRN("%d, %d sprite", "%d, %d sprites", p_sprite_count), id, p_sprite_count));
		_set_picture(Ref<Texture2D>());
	}
	set_focus_mode(entry.is_valid() ? FOCUS_ALL : FOCUS_NONE);
	set_accessibility_name(name_label->get_text() + " " + number_label->get_text());
	queue_redraw();
}

void SpriteSetEntryTile::set_selected(bool p_selected) {
	if (selected == p_selected) {
		return;
	}
	selected = p_selected;
	queue_redraw();
}

bool SpriteSetEntryTile::is_animated() const {
	return entry.is_valid() && entry->get_sprite_frames().is_valid();
}

SpriteSetEntryTile::SpriteSetEntryTile() {
	set_custom_minimum_size(Size2(TILE_WIDTH, TILE_HEIGHT) * EDSCALE);
	set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);

	name_label = memnew(Label);
	number_label = memnew(Label);
	for (Label *label : { name_label, number_label }) {
		label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
		label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
		label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
		label->set_clip_text(true);
		label->set_mouse_filter(MOUSE_FILTER_IGNORE);
		add_child(label);
		label->set_size(Size2(TILE_WIDTH - 8, 18) * EDSCALE);
	}
	name_label->set_position(Point2(4, 76) * EDSCALE);
	number_label->set_position(Point2(4, 94) * EDSCALE);
}

SpriteLayer *SpriteLayerDock::_get_layer() const {
	return ObjectDB::get_instance<SpriteLayer>(layer_id);
}

void SpriteLayerDock::_follow(const Ref<SpriteSet> &p_sprite_set, const Ref<PlacedSprites> &p_placed_sprites) {
	const Callable on_changed = callable_mp(this, &SpriteLayerDock::_queue_update);
	if (sprite_set != p_sprite_set) {
		if (sprite_set.is_valid()) {
			sprite_set->disconnect_changed(on_changed);
		}
		sprite_set = p_sprite_set;
		if (sprite_set.is_valid()) {
			sprite_set->connect_changed(on_changed);
		}
		selected_entries.clear();
	}
	if (placed_sprites != p_placed_sprites) {
		if (placed_sprites.is_valid()) {
			placed_sprites->disconnect_changed(on_changed);
		}
		placed_sprites = p_placed_sprites;
		if (placed_sprites.is_valid()) {
			placed_sprites->connect_changed(on_changed);
		}
	}
}

void SpriteLayerDock::edit(SpriteLayer *p_layer) {
	layer_id = p_layer ? p_layer->get_instance_id() : ObjectID();
	if (p_layer) {
		_queue_update();
	} else {
		_follow(Ref<SpriteSet>(), Ref<PlacedSprites>());
		_update_tiles();
	}
}

void SpriteLayerDock::_queue_update() {
	// Every step in the editor comes here. A hidden dock is updated when it is shown.
	if (update_queued || !is_visible_in_tree()) {
		return;
	}
	update_queued = true;
	callable_mp(this, &SpriteLayerDock::_update).call_deferred();
}

void SpriteLayerDock::_update() {
	update_queued = false;
	const SpriteLayer *layer = _get_layer();
	if (!layer || !is_inside_tree()) {
		return;
	}
	_follow(layer->get_sprite_set(), layer->get_placed_sprites());

	_update_tiles();

	const bool has_tiles = !tiles.is_empty();
	hint_label->set_visible(!has_tiles);
	if (sprite_set.is_null()) {
		hint_label->set_text(TTR("This layer has no SpriteSet. Create or load one in the Inspector, field Sprite Set."));
	} else {
		hint_label->set_text(TTR("Drop images, SpriteFrames or a SpriteSheet here. Each one becomes an entry."));
	}
	entry_scroll->set_visible(has_tiles);

	const bool disabled = !has_tiles;
	for (Button *button : tool_buttons) {
		button->set_disabled(disabled);
	}
	for (Button *button : { flip_x_button, flip_y_button, snap_button, grid_button }) {
		button->set_disabled(disabled);
	}
	_update_tool_settings();
}

void SpriteLayerDock::_update_tool_settings() {
	const Button *place_button = tool_buttons[TOOL_PLACE];
	snap_settings->set_visible(place_button->is_pressed() && !place_button->is_disabled());
}

void SpriteLayerDock::_update_tiles() {
	LocalVector<TileData> new_data;
	if (sprite_set.is_valid()) {
		for (const int32_t id : sprite_set->get_entry_ids()) {
			TileData tile;
			tile.id = id;
			tile.entry = sprite_set->get_entry(id);
			new_data.push_back(tile);
		}
		if (placed_sprites.is_valid()) {
			HashMap<int32_t, int> missing;
			for (const PlacedSprites::Sprite &sprite : placed_sprites->get_sprites()) {
				if (!sprite_set->has_entry(sprite.entry)) {
					missing[sprite.entry]++;
				}
			}
			for (const KeyValue<int32_t, int> &kv : missing) {
				TileData tile;
				tile.id = kv.key;
				tile.sprite_count = kv.value;
				new_data.push_back(tile);
			}
		}
		new_data.sort();
	}

	bool same = new_data.size() == tile_data.size();
	for (uint32_t i = 0; same && i < new_data.size(); i++) {
		same = new_data[i] == tile_data[i];
	}
	if (!same) {
		tile_data = new_data;
		// Tiles are used again, so the one with the focus keeps it.
		while (tiles.size() > tile_data.size()) {
			SpriteSetEntryTile *tile = tiles[tiles.size() - 1];
			tiles.resize(tiles.size() - 1);
			entry_flow->remove_child(tile);
			tile->queue_free();
		}
		while (tiles.size() < tile_data.size()) {
			SpriteSetEntryTile *tile = memnew(SpriteSetEntryTile);
			tile->connect(SceneStringName(gui_input), callable_mp(this, &SpriteLayerDock::_tile_input).bind(tile));
			entry_flow->add_child(tile);
			tiles.push_back(tile);
		}
	}

	for (uint32_t i = 0; i < tiles.size(); i++) {
		tiles[i]->setup(tile_data[i].id, tile_data[i].entry, tile_data[i].sprite_count);
	}
	_update_selection();
}

void SpriteLayerDock::_update_selection() {
	for (uint32_t i = selected_entries.size(); i > 0; i--) {
		if (sprite_set.is_null() || !sprite_set->has_entry(selected_entries[i - 1])) {
			selected_entries.remove_at(i - 1);
		}
	}
	for (SpriteSetEntryTile *tile : tiles) {
		tile->set_selected(tile->get_entry().is_valid() && selected_entries.has(tile->get_id()));
	}
}

void SpriteLayerDock::_tile_input(const Ref<InputEvent> &p_event, SpriteSetEntryTile *p_tile) {
	if (p_tile->get_entry().is_null()) {
		return;
	}
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::LEFT) {
		_select_entry(p_tile, mb->is_command_or_control_pressed());
		accept_event();
	} else if (p_event->is_action_pressed(SNAME("ui_accept"), false, true)) {
		_select_entry(p_tile, false);
		accept_event();
	}
}

void SpriteLayerDock::_select_entry(SpriteSetEntryTile *p_tile, bool p_add) {
	const int32_t id = p_tile->get_id();
	if (!p_add) {
		selected_entries.clear();
		selected_entries.push_back(id);
	} else if (!selected_entries.erase(id)) {
		selected_entries.push_back(id);
	}
	_update_selection();

	if (selected_entries.size() == 1) {
		// Only the Inspector changes: the layer stays the edited node, so this dock stays open.
		EditorNode::get_singleton()->push_item(sprite_set->get_entry(selected_entries[0]).ptr(), "", true);
	}
}

void SpriteLayerDock::_update_theme() {
	tool_buttons[TOOL_SELECT]->set_button_icon(get_editor_theme_icon(SNAME("ToolSelect")));
	tool_buttons[TOOL_PLACE]->set_button_icon(get_editor_theme_icon(SNAME("Edit")));
	tool_buttons[TOOL_SCATTER]->set_button_icon(get_editor_theme_icon(SNAME("Paint")));
	tool_buttons[TOOL_ERASE]->set_button_icon(get_editor_theme_icon(SNAME("Eraser")));
	flip_x_button->set_button_icon(get_editor_theme_icon(SNAME("MirrorX")));
	flip_y_button->set_button_icon(get_editor_theme_icon(SNAME("MirrorY")));
	snap_button->set_button_icon(get_editor_theme_icon(SNAME("SnapGrid")));
	grid_button->set_button_icon(get_editor_theme_icon(SNAME("Grid")));

	const Ref<StyleBox> panel = get_theme_stylebox(SceneStringName(panel), SNAME("ItemList"));
	entry_panel->add_theme_style_override(SceneStringName(panel), panel);

	const Color dimmed = get_theme_color(SceneStringName(font_color), SNAME("Label")) * Color(1, 1, 1, 0.7);
	hint_label->add_theme_color_override(SceneStringName(font_color), dimmed);
}

void SpriteLayerDock::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Also covers what no list reports: a layer that is copied, or gets a list of its own in the Inspector.
			EditorUndoRedoManager::get_singleton()->connect("version_changed", callable_mp(this, &SpriteLayerDock::_queue_update));
		} break;

		case NOTIFICATION_EXIT_TREE: {
			EditorUndoRedoManager::get_singleton()->disconnect("version_changed", callable_mp(this, &SpriteLayerDock::_queue_update));
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			_update_theme();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_queue_update();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			_queue_update();
		} break;
	}
}

Button *SpriteLayerDock::_add_toolbar_button(Container *p_parent, const String &p_name, const Ref<Shortcut> &p_shortcut) {
	Button *button = memnew(Button);
	button->set_theme_type_variation(SceneStringName(FlatButton));
	button->set_toggle_mode(true);
	button->set_tooltip_text(p_name);
	button->set_accessibility_name(p_name);
	button->set_shortcut(p_shortcut);
	p_parent->add_child(button);
	return button;
}

SpriteLayerDock::SpriteLayerDock() {
	set_name(TTRC("Sprite Layer"));
	set_icon_name("SpriteLayer");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_sprite_layer_bottom_panel", TTRC("Toggle Sprite Layer Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_ALL);
	set_global(false);
	set_transient(true);

	VBoxContainer *main_box = memnew(VBoxContainer);
	add_child(main_box);

	// Tools.
	HFlowContainer *toolbar = memnew(HFlowContainer);
	main_box->add_child(toolbar);

	HBoxContainer *tool_box = memnew(HBoxContainer);
	toolbar->add_child(tool_box);
	tool_buttons[TOOL_SELECT] = _add_toolbar_button(tool_box, TTRC("Select"), ED_SHORTCUT("sprite_layer_editor/select_tool", TTRC("Select Tool"), Key::S));
	tool_buttons[TOOL_PLACE] = _add_toolbar_button(tool_box, TTRC("Place"), ED_SHORTCUT("sprite_layer_editor/place_tool", TTRC("Place Tool"), Key::D));
	tool_buttons[TOOL_SCATTER] = _add_toolbar_button(tool_box, TTRC("Scatter"), ED_SHORTCUT("sprite_layer_editor/scatter_tool", TTRC("Scatter Tool"), Key::B));
	tool_buttons[TOOL_ERASE] = _add_toolbar_button(tool_box, TTRC("Erase"), ED_SHORTCUT("sprite_layer_editor/erase_tool", TTRC("Erase Tool"), Key::E));
	tool_group.instantiate();
	for (Button *button : tool_buttons) {
		button->set_button_group(tool_group);
		button->connect(SceneStringName(toggled), callable_mp(this, &SpriteLayerDock::_update_tool_settings).unbind(1));
	}

	tool_box->add_child(memnew(VSeparator));
	flip_x_button = _add_toolbar_button(tool_box, TTRC("Flip Horizontally"), ED_SHORTCUT("sprite_layer_editor/flip_horizontally", TTRC("Flip Sprite Horizontally"), Key::X));
	flip_y_button = _add_toolbar_button(tool_box, TTRC("Flip Vertically"), ED_SHORTCUT("sprite_layer_editor/flip_vertically", TTRC("Flip Sprite Vertically"), Key::Y));
	tool_box->add_child(memnew(VSeparator));
	snap_button = _add_toolbar_button(tool_box, TTRC("Snap to Grid"));

	snap_settings = memnew(HBoxContainer);
	toolbar->add_child(snap_settings);
	snap_settings->add_child(memnew(VSeparator));
	snap_settings->add_child(memnew(Label(TTRC("Snap"))));
	snap_step = memnew(EditorSpinSlider);
	snap_step->set_min(1);
	snap_step->set_max(1024);
	snap_step->set_step(1);
	snap_step->set_allow_greater(true);
	snap_step->set_editing_integer(true);
	snap_step->set_control_state(EditorSpinSlider::CONTROL_STATE_HIDE);
	snap_step->set_suffix("px");
	snap_step->set_value(16);
	snap_step->set_custom_minimum_size(Size2(70, 0) * EDSCALE);
	snap_step->set_accessibility_name(TTRC("Snap"));
	snap_settings->add_child(snap_step);

	Control *spacer = memnew(Control);
	spacer->set_h_size_flags(SIZE_EXPAND_FILL);
	toolbar->add_child(spacer);

	grid_button = _add_toolbar_button(toolbar, TTRC("Show Quadrant Grid"));

	// Entries.
	content = memnew(BoxContainer);
	content->set_v_size_flags(SIZE_EXPAND_FILL);
	content->add_theme_constant_override("separation", Math::round(TILE_GAP * EDSCALE));
	main_box->add_child(content);

	entry_panel = memnew(PanelContainer);
	entry_panel->set_h_size_flags(SIZE_EXPAND_FILL);
	entry_panel->set_v_size_flags(SIZE_EXPAND_FILL);
	content->add_child(entry_panel);

	hint_label = memnew(Label);
	hint_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	hint_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	hint_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
	hint_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	hint_label->set_mouse_filter(MOUSE_FILTER_IGNORE);
	entry_panel->add_child(hint_label);

	entry_scroll = memnew(ScrollContainer);
	entry_scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
	entry_scroll->hide();
	entry_panel->add_child(entry_scroll);

	entry_flow = memnew(HFlowContainer);
	entry_flow->set_h_size_flags(SIZE_EXPAND_FILL);
	entry_flow->set_mouse_filter(MOUSE_FILTER_IGNORE);
	entry_flow->add_theme_constant_override("h_separation", Math::round(TILE_GAP * EDSCALE));
	entry_flow->add_theme_constant_override("v_separation", Math::round(TILE_GAP * EDSCALE));
	entry_scroll->add_child(entry_flow);

	tool_buttons[TOOL_PLACE]->set_pressed(true);
}
