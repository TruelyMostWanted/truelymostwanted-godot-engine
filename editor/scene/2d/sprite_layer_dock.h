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
class EditorSpinSlider;
class FlowContainer;
class HBoxContainer;
class Label;
class PanelContainer;
class ScrollContainer;

// One entry of the set in the Sprite Layer dock: picture, name and number. Also stands for a number that the set lacks.
class SpriteSetEntryTile : public Control {
	GDCLASS(SpriteSetEntryTile, Control);

	int32_t id = -1;
	Ref<SpriteSetEntry> entry; // Empty if the set has no entry with this number.
	Ref<Texture2D> picture;
	bool selected = false;

	Label *name_label = nullptr;
	Label *number_label = nullptr;

	void _set_picture(const Ref<Texture2D> &p_picture);

protected:
	void _notification(int p_what);

public:
	int32_t get_id() const { return id; }
	Ref<SpriteSetEntry> get_entry() const { return entry; }

	void setup(int32_t p_id, const Ref<SpriteSetEntry> &p_entry, int p_sprite_count);
	void set_selected(bool p_selected);
	bool is_animated() const;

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
	bool update_queued = false;

	Ref<ButtonGroup> tool_group;
	Button *tool_buttons[TOOL_MAX] = {};
	Button *flip_x_button = nullptr;
	Button *flip_y_button = nullptr;
	Button *snap_button = nullptr;
	HBoxContainer *snap_settings = nullptr;
	EditorSpinSlider *snap_step = nullptr;
	Button *grid_button = nullptr;

	BoxContainer *content = nullptr;
	PanelContainer *entry_panel = nullptr;
	Label *hint_label = nullptr;
	ScrollContainer *entry_scroll = nullptr;
	FlowContainer *entry_flow = nullptr;

	LocalVector<TileData> tile_data;
	LocalVector<SpriteSetEntryTile *> tiles;
	LocalVector<int32_t> selected_entries;

	Button *_add_toolbar_button(Container *p_parent, const String &p_name, const Ref<Shortcut> &p_shortcut = Ref<Shortcut>());
	SpriteLayer *_get_layer() const;
	void _follow(const Ref<SpriteSet> &p_sprite_set, const Ref<PlacedSprites> &p_placed_sprites);
	void _queue_update();
	void _update();
	void _update_theme();
	void _update_tool_settings();
	void _update_tiles();
	void _update_selection();

	void _tile_input(const Ref<InputEvent> &p_event, SpriteSetEntryTile *p_tile);
	void _select_entry(SpriteSetEntryTile *p_tile, bool p_add);

protected:
	void _notification(int p_what);

public:
	void edit(SpriteLayer *p_layer);

	SpriteLayerDock();
};
