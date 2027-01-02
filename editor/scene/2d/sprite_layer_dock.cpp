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
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_spin_slider.h"
#include "editor/scene/canvas_item_editor_plugin.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/scroll_container.h"
#include "scene/gui/separator.h"
#include "scene/gui/texture_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/font.h"
#include "scene/resources/sprite_sheet.h"
#include "scene/resources/style_box_flat.h"

// Sizes of the MOCKUP, before the scale of the editor.
static constexpr float TILE_WIDTH = 92;
static constexpr float TILE_HEIGHT = 116;
static constexpr float ADD_WIDTH = 40;
static constexpr float TILE_GAP = 6;
static const Rect2 PICTURE_RECT = Rect2(12, 8, 68, 66);

// First values of the tools, in pixels.
static constexpr int SNAP_STEP = 16;
static constexpr int SCATTER_RADIUS = 96;
static constexpr int SCATTER_DISTANCE = 24;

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

// The number line is never cut: it is smaller than the name, as in the MOCKUP, and the tile grows when it still needs more.
void SpriteSetEntryTile::_fit_number_line() {
	const int font_size = get_theme_font_size(SceneStringName(font_size), SNAME("Label")) - EDSCALE_RND(2);
	number_label->add_theme_font_size_override(SceneStringName(font_size), font_size);
	const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
	const float text_width = font->get_string_size(number_label->get_text(), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).width;
	// One pixel more, as a fraction of the editor scale must not take the last letter away.
	const float line_width = MAX((TILE_WIDTH - 8) * EDSCALE, Math::ceil(text_width) + 1);
	set_custom_minimum_size(Size2(line_width + 8 * EDSCALE, TILE_HEIGHT * EDSCALE));
	for (Label *label : { name_label, number_label }) {
		label->set_size(Size2(line_width, 18 * EDSCALE));
	}
}

void SpriteSetEntryTile::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			const Color font_color = get_theme_color(SceneStringName(font_color), SNAME("Label"));
			number_label->add_theme_color_override(SceneStringName(font_color), font_color * Color(1, 1, 1, 0.6));
			_fit_number_line();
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

			Rect2 area = Rect2(PICTURE_RECT.position * EDSCALE, PICTURE_RECT.size * EDSCALE);
			area.position.x = Math::round((rect.size.x - area.size.x) / 2); // In the middle of a tile that grew, too.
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
		_set_picture(entry->get_first_texture(animation));
	} else {
		name_label->set_text(TTR("missing"));
		number_label->set_text(vformat(TTRN("%d, %d sprite", "%d, %d sprites", p_sprite_count), id, p_sprite_count));
		_set_picture(Ref<Texture2D>());
	}
	_fit_number_line();
	set_focus_mode(entry.is_valid() ? FOCUS_ALL : FOCUS_NONE);
	set_accessibility_name(name_label->get_text() + " " + number_label->get_text());
	queue_redraw();
}

void SpriteSetEntryTile::set_animation(const StringName &p_animation) {
	if (animation == p_animation) {
		return;
	}
	animation = p_animation;
	if (entry.is_valid()) {
		_set_picture(entry->get_first_texture(animation));
	}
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

void SpriteSetEntryTile::show_time(double p_time) {
	if (!is_animated()) {
		return;
	}
	const Ref<SpriteFrames> frames = entry->get_sprite_frames();
	const StringName shown = entry->resolve_animation(animation);
	if (frames->has_animation(shown) && frames->get_frame_count(shown) > 0) {
		_set_picture(frames->get_frame_texture(shown, SpriteLayerDock::get_frame_at(frames, shown, p_time)));
	}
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
		// The margins of a Label of the editor would take a sixth of the narrow tile.
		label->add_theme_style_override(CoreStringName(normal), memnew(StyleBoxEmpty));
		add_child(label);
		label->set_size(Size2(TILE_WIDTH - 8, 18) * EDSCALE);
	}
	name_label->set_position(Point2(4, 76) * EDSCALE);
	number_label->set_position(Point2(4, 94) * EDSCALE);
}

Vector<Ref<SpriteSetEntry>> SpriteLayerDock::create_entries(const Ref<Resource> &p_resource) {
	Vector<Ref<SpriteSetEntry>> entries;
	const Ref<SpriteSheet> sheet = p_resource;
	if (sheet.is_valid()) {
		for (const String &region : sheet->get_region_names()) {
			Ref<SpriteSetEntry> entry;
			entry.instantiate();
			entry->set_name(region);
			entry->set_texture(sheet->get_region_texture(region));
			entries.push_back(entry);
		}
		return entries;
	}

	const Ref<Texture2D> texture = p_resource;
	const Ref<SpriteFrames> sprite_frames = p_resource;
	if (texture.is_null() && sprite_frames.is_null()) {
		return entries;
	}
	Ref<SpriteSetEntry> entry;
	entry.instantiate();
	if (p_resource->get_path().is_resource_file()) {
		entry->set_name(p_resource->get_path().get_file().get_basename());
	} else {
		entry->set_name(p_resource->get_name());
	}
	if (texture.is_valid()) {
		entry->set_texture(texture);
	} else {
		entry->set_sprite_frames(sprite_frames);
	}
	entries.push_back(entry);
	return entries;
}

String SpriteLayerDock::get_foreign_scene(const String &p_resource_path, const String &p_edited_scene_path) {
	const int separator = p_resource_path.find("::");
	if (separator == -1) {
		return String();
	}
	const String file = p_resource_path.substr(0, separator);
	return file != p_edited_scene_path && ResourceLoader::get_resource_type(file) == "PackedScene" ? file : String();
}

static int _count_steps(const Ref<SpriteFrames> &p_frames, const StringName &p_animation) {
	const int count = p_frames->get_frame_count(p_animation);
	// On the way back, the first and the last frame are not shown a second time.
	return count > 1 && p_frames->get_animation_loop_mode(p_animation) == SpriteFrames::LOOP_PINGPONG ? 2 * count - 2 : count;
}

double SpriteLayerDock::get_animation_length(const Ref<SpriteFrames> &p_frames, const StringName &p_animation) {
	if (p_frames.is_null() || !p_frames->has_animation(p_animation)) {
		return 0;
	}
	const int count = p_frames->get_frame_count(p_animation);
	const double fps = p_frames->get_animation_speed(p_animation);
	if (count < 2 || fps <= 0) {
		return 0;
	}
	const int steps = _count_steps(p_frames, p_animation);
	double length = 0;
	for (int i = 0; i < steps; i++) {
		length += p_frames->get_frame_duration(p_animation, i < count ? i : steps - i);
	}
	return length / fps;
}

int SpriteLayerDock::get_frame_at(const Ref<SpriteFrames> &p_frames, const StringName &p_animation, double p_time) {
	const double length = get_animation_length(p_frames, p_animation);
	if (length <= 0) {
		return 0;
	}
	const int count = p_frames->get_frame_count(p_animation);
	const int steps = _count_steps(p_frames, p_animation);
	double left = Math::fposmod(p_time, length) * p_frames->get_animation_speed(p_animation);
	for (int i = 0; i < steps; i++) {
		const int frame = i < count ? i : steps - i;
		left -= p_frames->get_frame_duration(p_animation, frame);
		if (left < 0) {
			return frame;
		}
	}
	return 0;
}

int SpriteLayerDock::count_layers(const Node *p_node, const Ref<PlacedSprites> &p_placed_sprites) {
	const SpriteLayer *layer = Object::cast_to<SpriteLayer>(p_node);
	int count = layer && layer->get_placed_sprites() == p_placed_sprites ? 1 : 0;
	for (int i = 0; i < p_node->get_child_count(false); i++) {
		count += count_layers(p_node->get_child(i, false), p_placed_sprites);
	}
	return count;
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

	const Node *edited_scene = get_tree()->get_edited_scene_root();
	const String edited_path = edited_scene ? edited_scene->get_scene_file_path() : String();
	const String foreign_scene = placed_sprites.is_valid() ? get_foreign_scene(placed_sprites->get_path(), edited_path) : String();
	sprites_locked = !foreign_scene.is_empty();
	if (sprites_locked) {
		selected_entries.clear();
	}
	set_locked = sprites_locked || (sprite_set.is_valid() && EditorNode::get_singleton()->is_resource_read_only(sprite_set));

	_update_tiles();
	_update_note(foreign_scene);

	const bool has_tiles = !tiles.is_empty();
	hint_label->set_visible(!has_tiles);
	if (sprite_set.is_null()) {
		hint_label->set_text(TTR("This layer has no SpriteSet. Create or load one in the Inspector, field Sprite Set."));
	} else {
		hint_label->set_text(TTR("Drop images, SpriteFrames or a SpriteSheet here. Each one becomes an entry."));
	}
	entry_scroll->set_visible(has_tiles);
	add_button->set_visible(!set_locked);
	content->set_modulate(Color(1, 1, 1, sprites_locked ? 0.5 : 1.0));

	const bool disabled = sprites_locked || !has_tiles;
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
	const Button *scatter_button = tool_buttons[TOOL_SCATTER];
	scatter_settings->set_visible(scatter_button->is_pressed() && !scatter_button->is_disabled());
	_update_view();
}

void SpriteLayerDock::_update_view() {
	if (is_visible_in_tree()) {
		CanvasItemEditor::get_singleton()->update_viewport();
	}
}

void SpriteLayerDock::_tool_pressed() {
	// The tools need the clicks that the 2D view would use to move or turn nodes.
	CanvasItemEditor::get_singleton()->set_current_tool(CanvasItemManipulator::TOOL_SELECT);
}

bool SpriteLayerDock::is_editable() const {
	return is_visible_in_tree() && !tool_buttons[TOOL_SELECT]->is_disabled();
}

SpriteLayerDock::Tool SpriteLayerDock::get_tool() const {
	for (int i = 0; i < TOOL_MAX; i++) {
		if (tool_buttons[i]->is_pressed()) {
			return Tool(i);
		}
	}
	return TOOL_SELECT;
}

bool SpriteLayerDock::is_flip_x() const {
	return flip_x_button->is_pressed();
}

bool SpriteLayerDock::is_flip_y() const {
	return flip_y_button->is_pressed();
}

real_t SpriteLayerDock::get_snap() const {
	return snap_button->is_pressed() ? snap_step->get_value() : 0;
}

real_t SpriteLayerDock::get_scatter_radius() const {
	return scatter_radius->get_value();
}

real_t SpriteLayerDock::get_scatter_distance() const {
	return scatter_distance->get_value();
}

bool SpriteLayerDock::is_quadrant_grid_shown() const {
	return grid_button->is_pressed();
}

int32_t SpriteLayerDock::get_chosen_entry() const {
	return selected_entries.is_empty() ? -1 : selected_entries[selected_entries.size() - 1];
}

StringName SpriteLayerDock::get_chosen_animation() const {
	if (selected_entries.size() != 1 || sprite_set.is_null() || !animation_list->is_anything_selected()) {
		return StringName();
	}
	const Ref<SpriteSetEntry> entry = sprite_set->get_entry(selected_entries[0]);
	const StringName chosen = animation_list->get_item_text(animation_list->get_selected_items()[0]);
	// The sprite follows the entry unless another animation is chosen.
	return entry.is_null() || chosen == entry->resolve_animation() ? StringName() : chosen;
}

bool SpriteLayerDock::press_shortcut(const Ref<InputEvent> &p_event) {
	for (Button *button : { tool_buttons[TOOL_SELECT], tool_buttons[TOOL_PLACE], tool_buttons[TOOL_SCATTER], tool_buttons[TOOL_ERASE], flip_x_button, flip_y_button }) {
		if (!button->is_disabled() && button->get_shortcut().is_valid() && button->get_shortcut()->matches_event(p_event)) {
			button->set_pressed(button->get_button_group().is_valid() || !button->is_pressed());
			return true;
		}
	}
	return false;
}

Dictionary SpriteLayerDock::get_tool_state() const {
	Dictionary state;
	state["tool"] = get_tool();
	state["snap"] = snap_button->is_pressed();
	state["snap_step"] = snap_step->get_value();
	state["scatter_radius"] = scatter_radius->get_value();
	state["scatter_distance"] = scatter_distance->get_value();
	return state;
}

void SpriteLayerDock::set_tool_state(const Dictionary &p_state) {
	const int tool = p_state.get("tool", TOOL_PLACE);
	tool_buttons[tool >= 0 && tool < TOOL_MAX ? tool : TOOL_PLACE]->set_pressed(true);
	snap_button->set_pressed(p_state.get("snap", false));
	snap_step->set_value(p_state.get("snap_step", SNAP_STEP));
	scatter_radius->set_value(p_state.get("scatter_radius", SCATTER_RADIUS));
	scatter_distance->set_value(p_state.get("scatter_distance", SCATTER_DISTANCE));
}

void SpriteLayerDock::_update_note(const String &p_foreign_scene) {
	if (!p_foreign_scene.is_empty()) {
		const String file = p_foreign_scene.get_file();
		note_icon->set_texture(get_editor_theme_icon(SNAME("NodeWarning")));
		note_label->set_text(vformat(TTR("Sprites belong to %s"), file));
		note_label->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
		note->set_tooltip_text(vformat(TTR("Placing is off, it would not be saved here.\nOpen %s, or make Placed Sprites unique in the Inspector."), file));
		note->show();
		return;
	}

	const Node *edited_scene = get_tree()->get_edited_scene_root();
	const int layer_count = edited_scene && placed_sprites.is_valid() ? count_layers(edited_scene, placed_sprites) : 0;
	note->set_visible(layer_count > 1);
	if (layer_count > 1) {
		note_icon->set_texture(get_editor_theme_icon(SNAME("Instance")));
		note_label->set_text(vformat(TTRN("Shared by %d layer", "Shared by %d layers", layer_count), layer_count));
		note_label->remove_theme_color_override(SceneStringName(font_color));
		note->set_tooltip_text(String());
	}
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
			for (const PlacedSprites::Sprites::ConstItem item : placed_sprites->get_sprites()) {
				if (!sprite_set->has_entry(item.value.entry)) {
					missing[item.value.entry]++;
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
			SET_DRAG_FORWARDING_CD(tile, SpriteLayerDock);
			entry_flow->add_child(tile);
			tiles.push_back(tile);
		}
		entry_flow->move_child(add_button, -1);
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
	_update_animations();
	_update_processing();
}

void SpriteLayerDock::_update_animations() {
	const SpriteSetEntryTile *shown_tile = nullptr;
	if (selected_entries.size() == 1) {
		for (const SpriteSetEntryTile *tile : tiles) {
			if (tile->get_id() == selected_entries[0] && tile->is_animated()) {
				shown_tile = tile;
			}
		}
	}

	// The choice belongs to the entry: it stays while the list is filled again, and is forgotten with another entry.
	const int shown_id = shown_tile ? shown_tile->get_id() : -1;
	String chosen;
	if (shown_id == (int)animation_list->get_meta(SNAME("entry"), -1) && animation_list->is_anything_selected()) {
		chosen = animation_list->get_item_text(animation_list->get_selected_items()[0]);
	}
	animation_list->set_meta(SNAME("entry"), shown_id);
	animation_list->clear();
	animation_panel->set_visible(shown_tile);

	StringName shown_animation;
	if (shown_tile) {
		shown_animation = shown_tile->get_entry()->resolve_animation(chosen);
		for (const String &animation : shown_tile->get_entry()->get_sprite_frames()->get_animation_names()) {
			const int index = animation_list->add_item(animation);
			if (animation == String(shown_animation)) {
				animation_list->select(index);
			}
		}
	}
	for (SpriteSetEntryTile *tile : tiles) {
		tile->set_animation(tile == shown_tile ? shown_animation : StringName());
	}
}

void SpriteLayerDock::_update_processing() {
	bool animated = false;
	for (const SpriteSetEntryTile *tile : tiles) {
		animated = animated || tile->is_animated();
	}
	set_process(animated && is_visible_in_tree());
}

void SpriteLayerDock::_tile_input(const Ref<InputEvent> &p_event, SpriteSetEntryTile *p_tile) {
	if (p_tile->get_entry().is_null() || sprites_locked) {
		return;
	}
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::LEFT) {
		_select_entry(p_tile, mb->is_command_or_control_pressed());
		accept_event();
	} else if (p_event->is_action_pressed(SNAME("ui_accept"), false, true)) {
		_select_entry(p_tile, false);
		accept_event();
	} else if (!set_locked && ED_IS_SHORTCUT("sprite_layer_editor/delete_entries", p_event) && p_event->is_pressed() && !p_event->is_echo()) {
		_delete_selected_entries();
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

void SpriteLayerDock::_animation_selected(int p_index) {
	_update_animations();
}

void SpriteLayerDock::_add_pressed() {
	if (!file_dialog) {
		file_dialog = memnew(EditorFileDialog);
		file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILES);
		file_dialog->connect("files_selected", callable_mp(this, &SpriteLayerDock::_files_selected));
		add_child(file_dialog);

		List<String> extensions;
		for (const char *type : { "Texture2D", "SpriteFrames", "SpriteSheet" }) {
			ResourceLoader::get_recognized_extensions_for_type(type, &extensions);
		}
		HashSet<String> added;
		for (const String &extension : extensions) {
			if (!added.has(extension)) {
				added.insert(extension);
				file_dialog->add_filter("*." + extension);
			}
		}
	}
	file_dialog->popup_file_dialog();
}

void SpriteLayerDock::_files_selected(const PackedStringArray &p_paths) {
	const Vector<Ref<Resource>> resources = _load_files(p_paths);
	if (resources.is_empty()) {
		EditorNode::get_singleton()->show_warning(TTR("Only images, SpriteFrames and a SpriteSheet can become entries."));
		return;
	}
	_add_entries(resources);
}

static bool _is_entry_type(const String &p_type) {
	return ClassDB::is_parent_class(p_type, "Texture2D") || ClassDB::is_parent_class(p_type, "SpriteFrames") || ClassDB::is_parent_class(p_type, "SpriteSheet");
}

Vector<Ref<Resource>> SpriteLayerDock::_load_files(const PackedStringArray &p_paths) {
	Vector<Ref<Resource>> resources;
	for (const String &path : p_paths) {
		if (_is_entry_type(EditorFileSystem::get_singleton()->get_file_type(path))) {
			const Ref<Resource> resource = ResourceLoader::load(path);
			if (resource.is_valid()) {
				resources.push_back(resource);
			}
		}
	}
	return resources;
}

void SpriteLayerDock::_add_entries(const Vector<Ref<Resource>> &p_resources) {
	if (sprite_set.is_null() || set_locked) {
		return;
	}
	Vector<Ref<SpriteSetEntry>> entries;
	for (const Ref<Resource> &resource : p_resources) {
		entries.append_array(create_entries(resource));
	}
	if (entries.is_empty()) {
		return;
	}

	// Fixed numbers, so a redo gives every entry the number that placed sprites already use.
	int id = sprite_set->get(SNAME("next_id"));
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Add Entries to SpriteSet"), UndoRedo::MERGE_DISABLE, sprite_set.ptr());
	for (const Ref<SpriteSetEntry> &entry : entries) {
		undo_redo->add_do_method(sprite_set.ptr(), "add_entry", entry, id);
		undo_redo->add_undo_method(sprite_set.ptr(), "remove_entry", id);
		id++;
	}
	undo_redo->commit_action();
}

void SpriteLayerDock::_delete_selected_entries() {
	if (selected_entries.is_empty()) {
		return;
	}
	const LocalVector<int32_t> ids(selected_entries);
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Delete Entries of SpriteSet"), UndoRedo::MERGE_DISABLE, sprite_set.ptr());
	for (const int32_t id : ids) {
		undo_redo->add_do_method(sprite_set.ptr(), "remove_entry", id);
		undo_redo->add_undo_method(sprite_set.ptr(), "add_entry", sprite_set->get_entry(id), id);
	}
	undo_redo->commit_action();
}

bool SpriteLayerDock::can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const {
	if (sprite_set.is_null() || set_locked || p_data.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary dropped = p_data;
	const String type = dropped.get("type", String());
	if (type == "resource") {
		const Ref<Resource> resource = dropped.get("resource", Variant());
		return resource.is_valid() && _is_entry_type(resource->get_class());
	}
	if (type != "files") {
		return false;
	}
	const PackedStringArray files = dropped.get("files", PackedStringArray());
	for (const String &file : files) {
		if (!_is_entry_type(EditorFileSystem::get_singleton()->get_file_type(file))) {
			return false;
		}
	}
	return !files.is_empty();
}

void SpriteLayerDock::drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) {
	if (!can_drop_data_fw(p_point, p_data, p_from)) {
		return;
	}
	const Dictionary dropped = p_data;
	if (String(dropped["type"]) == "resource") {
		_add_entries({ dropped["resource"] });
	} else {
		_add_entries(_load_files(dropped["files"]));
	}
}

void SpriteLayerDock::update_layout(DockLayout p_layout, int p_slot) {
	EditorDock::update_layout(p_layout, p_slot);
	content->set_vertical(p_layout == DOCK_LAYOUT_VERTICAL);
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
	animation_panel->add_theme_style_override(SceneStringName(panel), panel);
	animation_list->add_theme_style_override(SceneStringName(panel), memnew(StyleBoxEmpty));

	const Color dimmed = get_theme_color(SceneStringName(font_color), SNAME("Label")) * Color(1, 1, 1, 0.7);
	hint_label->add_theme_color_override(SceneStringName(font_color), dimmed);
	animation_title->add_theme_color_override(SceneStringName(font_color), dimmed);

	add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
	add_button->add_theme_style_override(CoreStringName(normal), _make_tile_style(_get_tile_color(this, false)));
	add_button->add_theme_style_override(SceneStringName(hover), _make_tile_style(_get_tile_color(this, true)));
	add_button->add_theme_style_override(SceneStringName(pressed), _make_tile_style(_get_tile_color(this, true)));

	_queue_update(); // For the note.
}

void SpriteLayerDock::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Also covers what no list reports: a layer that is copied, or gets a list of its own in the Inspector.
			// The first signal comes with undo and redo, the second one with a new step.
			EditorUndoRedoManager::get_singleton()->connect("version_changed", callable_mp(this, &SpriteLayerDock::_queue_update));
			EditorUndoRedoManager::get_singleton()->connect("history_changed", callable_mp(this, &SpriteLayerDock::_queue_update));
		} break;

		case NOTIFICATION_EXIT_TREE: {
			EditorUndoRedoManager::get_singleton()->disconnect("version_changed", callable_mp(this, &SpriteLayerDock::_queue_update));
			EditorUndoRedoManager::get_singleton()->disconnect("history_changed", callable_mp(this, &SpriteLayerDock::_queue_update));
		} break;

		case NOTIFICATION_THEME_CHANGED: {
			_update_theme();
		} break;

		case NOTIFICATION_TRANSLATION_CHANGED: {
			_queue_update();
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			_queue_update();
			_update_processing();
		} break;

		case NOTIFICATION_PROCESS: {
			time += get_process_delta_time();
			for (SpriteSetEntryTile *tile : tiles) {
				tile->show_time(time);
			}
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

HBoxContainer *SpriteLayerDock::_add_tool_settings(Container *p_parent) {
	HBoxContainer *settings = memnew(HBoxContainer);
	settings->add_child(memnew(VSeparator));
	p_parent->add_child(settings);
	return settings;
}

EditorSpinSlider *SpriteLayerDock::_add_pixel_setting(HBoxContainer *p_settings, const String &p_name, int p_value) {
	p_settings->add_child(memnew(Label(p_name)));
	EditorSpinSlider *slider = memnew(EditorSpinSlider);
	slider->set_min(1);
	slider->set_max(1024);
	slider->set_step(1);
	slider->set_allow_greater(true);
	slider->set_editing_integer(true);
	slider->set_control_state(EditorSpinSlider::CONTROL_STATE_HIDE);
	slider->set_suffix("px");
	slider->set_value(p_value);
	slider->set_custom_minimum_size(Size2(70, 0) * EDSCALE);
	slider->set_accessibility_name(p_name);
	slider->connect(SceneStringName(value_changed), callable_mp(this, &SpriteLayerDock::_update_view).unbind(1));
	p_settings->add_child(slider);
	return slider;
}

SpriteLayerDock::SpriteLayerDock() {
	set_name(TTRC("Sprite Layer"));
	set_icon_name("SpriteLayer");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_sprite_layer_bottom_panel", TTRC("Toggle Sprite Layer Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_ALL);
	set_global(false);
	set_transient(true);

	ED_SHORTCUT("sprite_layer_editor/delete_entries", TTRC("Delete Entries"), Key::KEY_DELETE);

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
		button->connect(SceneStringName(pressed), callable_mp(this, &SpriteLayerDock::_tool_pressed));
	}

	tool_box->add_child(memnew(VSeparator));
	flip_x_button = _add_toolbar_button(tool_box, TTRC("Flip Horizontally"), ED_SHORTCUT("sprite_layer_editor/flip_horizontally", TTRC("Flip Sprite Horizontally"), Key::X));
	flip_y_button = _add_toolbar_button(tool_box, TTRC("Flip Vertically"), ED_SHORTCUT("sprite_layer_editor/flip_vertically", TTRC("Flip Sprite Vertically"), Key::Y));
	tool_box->add_child(memnew(VSeparator));
	snap_button = _add_toolbar_button(tool_box, TTRC("Snap to Grid"));
	for (Button *button : { flip_x_button, flip_y_button, snap_button }) {
		button->connect(SceneStringName(toggled), callable_mp(this, &SpriteLayerDock::_update_view).unbind(1));
	}

	snap_settings = _add_tool_settings(toolbar);
	snap_step = _add_pixel_setting(snap_settings, TTRC("Snap"), SNAP_STEP);
	scatter_settings = _add_tool_settings(toolbar);
	scatter_radius = _add_pixel_setting(scatter_settings, TTRC("Radius"), SCATTER_RADIUS);
	scatter_radius->set_tooltip_text(TTRC("Radius of the brush."));
	scatter_distance = _add_pixel_setting(scatter_settings, TTRC("Distance"), SCATTER_DISTANCE);
	scatter_distance->set_tooltip_text(TTRC("Least space between two sprites of one stroke."));

	Control *spacer = memnew(Control);
	spacer->set_h_size_flags(SIZE_EXPAND_FILL);
	toolbar->add_child(spacer);

	note = memnew(HBoxContainer);
	note->set_mouse_filter(MOUSE_FILTER_STOP); // For the tooltip.
	note->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	note->hide();
	toolbar->add_child(note);
	note_icon = memnew(TextureRect);
	note_icon->set_stretch_mode(TextureRect::STRETCH_KEEP_CENTERED);
	note_icon->set_mouse_filter(MOUSE_FILTER_IGNORE);
	note->add_child(note_icon);
	note_label = memnew(Label);
	note_label->set_mouse_filter(MOUSE_FILTER_IGNORE);
	note->add_child(note_label);

	grid_button = _add_toolbar_button(toolbar, TTRC("Show Quadrant Grid"));
	grid_button->connect(SceneStringName(toggled), callable_mp(this, &SpriteLayerDock::_update_view).unbind(1));

	// Entries and animations.
	content = memnew(BoxContainer);
	content->set_v_size_flags(SIZE_EXPAND_FILL);
	content->add_theme_constant_override("separation", Math::round(TILE_GAP * EDSCALE));
	main_box->add_child(content);

	entry_panel = memnew(PanelContainer);
	entry_panel->set_h_size_flags(SIZE_EXPAND_FILL);
	entry_panel->set_v_size_flags(SIZE_EXPAND_FILL);
	SET_DRAG_FORWARDING_CD(entry_panel, SpriteLayerDock);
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
	SET_DRAG_FORWARDING_CD(entry_scroll, SpriteLayerDock);
	entry_panel->add_child(entry_scroll);

	entry_flow = memnew(HFlowContainer);
	entry_flow->set_h_size_flags(SIZE_EXPAND_FILL);
	entry_flow->set_mouse_filter(MOUSE_FILTER_IGNORE);
	entry_flow->add_theme_constant_override("h_separation", Math::round(TILE_GAP * EDSCALE));
	entry_flow->add_theme_constant_override("v_separation", Math::round(TILE_GAP * EDSCALE));
	entry_scroll->add_child(entry_flow);

	add_button = memnew(Button);
	add_button->set_custom_minimum_size(Size2(ADD_WIDTH, TILE_HEIGHT) * EDSCALE);
	add_button->set_icon_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	add_button->set_tooltip_text(TTRC("Add Entries"));
	add_button->set_accessibility_name(TTRC("Add Entries"));
	add_button->connect(SceneStringName(pressed), callable_mp(this, &SpriteLayerDock::_add_pressed));
	SET_DRAG_FORWARDING_CD(add_button, SpriteLayerDock);
	entry_flow->add_child(add_button);

	animation_panel = memnew(PanelContainer);
	animation_panel->set_custom_minimum_size(Size2(190, 0) * EDSCALE);
	animation_panel->hide();
	content->add_child(animation_panel);

	VBoxContainer *animation_box = memnew(VBoxContainer);
	animation_panel->add_child(animation_box);
	animation_title = memnew(Label(TTRC("Animation")));
	animation_box->add_child(animation_title);
	animation_list = memnew(ItemList);
	animation_list->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	animation_list->set_v_size_flags(SIZE_EXPAND_FILL);
	animation_list->set_custom_minimum_size(Size2(0, 70) * EDSCALE);
	animation_list->set_theme_type_variation("ItemListSecondary");
	animation_list->set_accessibility_name(TTRC("Animation"));
	animation_list->connect(SceneStringName(item_selected), callable_mp(this, &SpriteLayerDock::_animation_selected));
	animation_box->add_child(animation_list);

	tool_buttons[TOOL_PLACE]->set_pressed(true);
}
