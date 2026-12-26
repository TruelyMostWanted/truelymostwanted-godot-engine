/**************************************************************************/
/*  paint_editor.h                                                        */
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

#include "core/object/undo_redo.h"
#include "scene/gui/paint_canvas.h"
#include "scene/gui/panel_container.h"
#include "scene/resources/paint_step.h"

class BoxContainer;
class Button;
class PaintLayerPanel;
class PaintToolbar;

// Toolbar, canvas and layers together, with the undo of a game.
class PaintEditor : public PanelContainer {
	GDCLASS(PaintEditor, PanelContainer);

	bool history_enabled = true;
	bool layers_visible = true;
	int64_t undo_memory_limit = 64 * 1024 * 1024;

	UndoRedo *undo_redo = nullptr;
	Vector<Ref<PaintStep>> steps; // One for each action of `undo_redo`. Null for an action that the game has added itself.
	Ref<PaintPicture> history_picture; // The steps belong to this one.

	BoxContainer *main_box = nullptr;
	BoxContainer *top_box = nullptr;
	BoxContainer *middle_box = nullptr;
	Button *undo_button = nullptr;
	Button *redo_button = nullptr;
	Control *undo_separator = nullptr;
	PaintToolbar *toolbar = nullptr;
	PaintCanvas *canvas = nullptr;
	PaintLayerPanel *layer_panel = nullptr;

	struct ThemeCache {
		int separation = 0;
		Ref<Texture2D> undo;
		Ref<Texture2D> redo;
	} theme_cache;

	void _update_theme();
	void _update_undo_buttons();
	void _history_changed();
	void _undo_pressed();
	void _redo_pressed();
	void _canvas_changed();
	void _step_finished(const Ref<PaintStep> &p_step);
	void _add_to_history(const Ref<PaintStep> &p_step);
	void _limit_history();
	void _clear_history();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_history_enabled(bool p_enabled);
	bool is_history_enabled() const { return history_enabled; }

	void set_layers_visible(bool p_visible);
	bool are_layers_visible() const { return layers_visible; }

	void set_picture(const Ref<PaintPicture> &p_picture);
	Ref<PaintPicture> get_picture() const;

	void set_undo_memory_limit(int64_t p_bytes);
	int64_t get_undo_memory_limit() const { return undo_memory_limit; }

	PaintCanvas *get_paint_canvas() const { return canvas; }
	UndoRedo *get_undo_redo() const { return undo_redo; }

	BoxContainer *get_top_box() const { return top_box; } // For the paint window of the editor, which adds its own undo buttons. Not bound.

	PaintEditor();
	~PaintEditor();
};
