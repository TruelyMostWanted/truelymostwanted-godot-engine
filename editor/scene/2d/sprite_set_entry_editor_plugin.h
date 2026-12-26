/**************************************************************************/
/*  sprite_set_entry_editor_plugin.h                                      */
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

#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/resources/2d/sprite_set_entry.h"

// The figure of an entry in the Inspector, with its frame and the point where it stands. Only a picture.
class SpriteSetEntryPreview : public Control {
	GDCLASS(SpriteSetEntryPreview, Control);

	Ref<SpriteSetEntry> entry;
	Rect2 bounds; // Of all frames, so the figure keeps its place while it plays.
	int frame = 0;
	double time = 0.0;

	bool _is_playing() const;
	Ref<Texture2D> _get_picture() const;
	Rect2 _get_area() const;
	void _update();

protected:
	void _notification(int p_what);

public:
	void edit(const Ref<SpriteSetEntry> &p_entry);

	// Around everything that the entry shows, in pixels from the point where it stands. That point is always inside.
	static Rect2 get_bounds(const Ref<SpriteSetEntry> &p_entry);
	// A large figure shrinks as a whole, a small one grows in whole steps.
	static real_t get_zoom(const Size2 &p_size, const Size2 &p_room);

	SpriteSetEntryPreview();
};

class EditorInspectorPluginSpriteSetEntry : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginSpriteSetEntry, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_end(Object *p_object) override;
};

class SpriteSetEntryEditorPlugin : public EditorPlugin {
	GDCLASS(SpriteSetEntryEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "SpriteSetEntry"; }

	SpriteSetEntryEditorPlugin();
};
