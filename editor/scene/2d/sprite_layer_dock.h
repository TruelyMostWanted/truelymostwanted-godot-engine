/**************************************************************************/
/*  sprite_layer_dock.h                                                   */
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

#include "editor/docks/editor_dock.h"
#include "scene/2d/sprite_layer.h"

class BoxContainer;
class Button;
class ButtonGroup;
class EditorFileDialog;
class EditorSpinSlider;
class FlowContainer;
class HBoxContainer;
class ItemList;
class Label;
class PanelContainer;
class ScrollContainer;
class TextureRect;

// One entry of the set in the Sprite Layer dock: picture, name and number. Also stands for a number that the set lacks.
class SpriteSetEntryTile : public Control {
	GDCLASS(SpriteSetEntryTile, Control);

	int32_t id = -1;
	Ref<SpriteSetEntry> entry; // Empty if the set has no entry with this number.
	StringName animation; // Empty = the one of the entry.
	Ref<Texture2D> picture;
	bool selected = false;

	Label *name_label = nullptr;
	Label *number_label = nullptr;

	void _set_picture(const Ref<Texture2D> &p_picture);
	void _fit_number_line();

protected:
	void _notification(int p_what);

public:
	int32_t get_id() const { return id; }
	Ref<SpriteSetEntry> get_entry() const { return entry; }

	void setup(int32_t p_id, const Ref<SpriteSetEntry> &p_entry, int p_sprite_count);
	void set_animation(const StringName &p_animation);
	void set_selected(bool p_selected);
	bool is_animated() const;
	void show_time(double p_time);

	SpriteSetEntryTile();
};

// Shows the SpriteSet of the selected SpriteLayer and the tools for the 2D view.
class SpriteLayerDock : public EditorDock {
	GDCLASS(SpriteLayerDock, EditorDock);

public:
	enum Tool {
		TOOL_SELECT,
		TOOL_PLACE,
		TOOL_SCATTER,
		TOOL_ERASE,
		TOOL_MAX,
	};

private:
	struct TileData {
		int32_t id = 0;
		int sprite_count = 0; // Only counted for a number that the set lacks.
		Ref<SpriteSetEntry> entry;

		bool operator<(const TileData &p_other) const { return id < p_other.id; }
		bool operator==(const TileData &p_other) const { return id == p_other.id && sprite_count == p_other.sprite_count && entry == p_other.entry; }
	};

	ObjectID layer_id;
	Ref<SpriteSet> sprite_set;
	Ref<PlacedSprites> placed_sprites;
	bool sprites_locked = false; // The sprites are saved in another scene.
	bool set_locked = false; // The set cannot be changed from the edited scene.
	bool update_queued = false;
	double time = 0.0;

	Ref<ButtonGroup> tool_group;
	Button *tool_buttons[TOOL_MAX] = {};
	Button *flip_x_button = nullptr;
	Button *flip_y_button = nullptr;
	Button *snap_button = nullptr;
	HBoxContainer *snap_settings = nullptr;
	EditorSpinSlider *snap_step = nullptr;
	HBoxContainer *scatter_settings = nullptr;
	EditorSpinSlider *scatter_radius = nullptr;
	EditorSpinSlider *scatter_distance = nullptr;
	HBoxContainer *note = nullptr;
	TextureRect *note_icon = nullptr;
	Label *note_label = nullptr;
	Button *grid_button = nullptr;

	BoxContainer *content = nullptr;
	PanelContainer *entry_panel = nullptr;
	Label *hint_label = nullptr;
	ScrollContainer *entry_scroll = nullptr;
	FlowContainer *entry_flow = nullptr;
	Button *add_button = nullptr;
	PanelContainer *animation_panel = nullptr;
	Label *animation_title = nullptr;
	ItemList *animation_list = nullptr;
	EditorFileDialog *file_dialog = nullptr;

	LocalVector<TileData> tile_data;
	LocalVector<SpriteSetEntryTile *> tiles;
	LocalVector<int32_t> selected_entries;

	Button *_add_toolbar_button(Container *p_parent, const String &p_name, const Ref<Shortcut> &p_shortcut = Ref<Shortcut>());
	HBoxContainer *_add_tool_settings(Container *p_parent);
	EditorSpinSlider *_add_pixel_setting(HBoxContainer *p_settings, const String &p_name, int p_value);
	SpriteLayer *_get_layer() const;
	void _follow(const Ref<SpriteSet> &p_sprite_set, const Ref<PlacedSprites> &p_placed_sprites);
	void _queue_update();
	void _update();
	void _update_theme();
	void _update_tool_settings();
	void _update_view();
	void _tool_pressed();
	void _update_note(const String &p_foreign_scene);
	void _update_tiles();
	void _update_selection();
	void _update_animations();
	void _update_processing();

	void _tile_input(const Ref<InputEvent> &p_event, SpriteSetEntryTile *p_tile);
	void _select_entry(SpriteSetEntryTile *p_tile, bool p_add);
	void _animation_selected(int p_index);
	void _add_pressed();
	void _files_selected(const PackedStringArray &p_paths);
	void _add_entries(const Vector<Ref<Resource>> &p_resources);
	void _delete_selected_entries();

	static Vector<Ref<Resource>> _load_files(const PackedStringArray &p_paths);

protected:
	void _notification(int p_what);

public:
	void edit(SpriteLayer *p_layer);

	// For the 2D view. The tools only work while they are shown and not gray.
	bool is_editable() const;
	Tool get_tool() const;
	bool is_flip_x() const;
	bool is_flip_y() const;
	real_t get_snap() const; // 0 = off.
	real_t get_scatter_radius() const;
	real_t get_scatter_distance() const;
	bool is_quadrant_grid_shown() const;
	int32_t get_chosen_entry() const; // The one that was clicked last, -1 = none.
	const LocalVector<int32_t> &get_chosen_entries() const { return selected_entries; }
	StringName get_chosen_animation() const; // Empty = the one of the entry.
	bool press_shortcut(const Ref<InputEvent> &p_event);

	// What is kept per layer in the editor state of the scene.
	Dictionary get_tool_state() const;
	void set_tool_state(const Dictionary &p_state);

	bool can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const;
	void drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from);

	virtual void update_layout(DockLayout p_layout, int p_slot) override;

	// An image and SpriteFrames give one entry, a SpriteSheet one per region.
	static Vector<Ref<SpriteSetEntry>> create_entries(const Ref<Resource> &p_resource);
	// The scene file that the resource is saved in, empty if that is the edited scene or no scene at all.
	static String get_foreign_scene(const String &p_resource_path, const String &p_edited_scene_path);
	// The palette shows every animation as a loop, also one that plays once.
	static int get_frame_at(const Ref<SpriteFrames> &p_frames, const StringName &p_animation, double p_time);
	// The seconds of one turn, in ping-pong there and back. 0 if the animation stands still.
	static double get_animation_length(const Ref<SpriteFrames> &p_frames, const StringName &p_animation);
	static int count_layers(const Node *p_node, const Ref<PlacedSprites> &p_placed_sprites);

	SpriteLayerDock();
};
