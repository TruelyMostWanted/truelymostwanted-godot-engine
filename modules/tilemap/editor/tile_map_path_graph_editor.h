/**************************************************************************/
/*  tile_map_path_graph_editor.h                                          */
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

#include "../tile_map_path_graph.h"

#include "scene/gui/box_container.h"
#include "scene/gui/menu_button.h"

class Button;
class EditorResourcePicker;
class InputEvent;
class TileMapLayer;

// truely-godot-engine: menu to choose how the exits of the path graph are drawn: Arrows, Edges or Points (#785).
// The choice is the editor setting editors/tiles_editor/path_graph_exit_style, shared by the TileSet and the TileMap editor.
class TileMapPathGraphExitStyleMenu : public MenuButton {
	GDCLASS(TileMapPathGraphExitStyleMenu, MenuButton);

	void _id_pressed(int p_id);
	void _update_checks();

protected:
	void _notification(int p_what);

public:
	TileMapPathGraphExitStyleMenu();
};

// truely-godot-engine: TileMap editor toolbar toggle that overlays a TileMapPathGraph on the edited layer:
// blocked cells, cost shading and a path preview between two Alt+clicked cells. In the Neighbors mode it draws
// the exits of each cell as arrows and a click toggles one (#512).
class TileMapPathGraphEditor : public HBoxContainer {
	GDCLASS(TileMapPathGraphEditor, HBoxContainer);

	static constexpr int MAX_ARROW_CELLS = 4096; // More cells on screen show a hint instead of arrows.

	Button *toggle_button = nullptr;
	Button *neighbors_button = nullptr;
	TileMapPathGraphExitStyleMenu *exit_style_menu = nullptr;
	EditorResourcePicker *options_picker = nullptr;
	Ref<TileMapPathGraphOptions> options;
	Ref<TileMapPathGraph> graph;
	bool graph_dirty = true;
	Vector2i path_cells[2];
	int path_cell_count = 0;
	bool exits_locked = false; // The cells belong to another scene: the exits are shown, but no click changes them (#786).
	bool left_press_consumed = false; // The left button press was handled here, so its motion and release are too.

	Ref<TileMapPathGraphOptions> _get_graph_options(const TileMapLayer *p_layer) const;
	void _graph_updated();
	void _toggled(bool p_pressed);
	void _options_picked(const Ref<Resource> &p_options);
	int _get_edges(const Vector2i &p_cell, Vector2i *r_neighbor_cells, int *r_bits) const;
	bool _toggle_exit(TileMapLayer *p_layer, const Vector2 &p_local, bool p_both_sides);
	int _get_painted_mask(const TileMapLayer *p_layer, const Vector2i &p_cell) const;
	void _set_painted_mask(Object *p_layer, const Vector2i &p_cell, int p_mask);

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	void queue_rebuild();
	void set_exits_locked(bool p_locked) { exits_locked = p_locked; }
	bool forward_canvas_gui_input(TileMapLayer *p_layer, const Ref<InputEvent> &p_event);
	void draw(Control *p_overlay, TileMapLayer *p_layer, const Transform2D &p_xform);

	TileMapPathGraphEditor();
};
