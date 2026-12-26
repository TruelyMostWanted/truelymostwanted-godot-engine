/**************************************************************************/
/*  video_stream_playlist_editor_plugin.h                                 */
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

#include "editor/inspector/audio_stream_transition_editor_plugin.h"
#include "editor/inspector/editor_inspector.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/gui/margin_container.h"
#include "scene/resources/video_stream.h"

class Button;
class StyleBoxFlat;
class VBoxContainer;
class VideoStreamPlayer;

// Chooses one film of a `VideoStreamPlaylist` (#1564). A film whose file is missing gets a red dot.
class VideoStreamPlaylistPicker : public AudioStreamTransitionPicker {
	GDCLASS(VideoStreamPlaylistPicker, AudioStreamTransitionPicker);

protected:
	virtual void _update_resource() override;

public:
	VideoStreamPlaylistPicker();
};

// Edits `streams` of a `VideoStreamPlaylist` (#1564): one box per film with its number, the film, up, down, remove and what is
// wrong with it. Films dropped from the FileSystem dock are added at the end. Every change is one undo step.
class EditorPropertyVideoStreamList : public EditorProperty {
	GDCLASS(EditorPropertyVideoStreamList, EditorProperty);

	VBoxContainer *rows = nullptr;
	Button *add_button = nullptr;
	Ref<StyleBoxFlat> row_style;

	void _set_streams(const String &p_action, const Array &p_streams);
	void _stream_changed(const Ref<Resource> &p_stream, int p_index);
	void _stream_selected(const Ref<Resource> &p_stream, bool p_inspect);
	bool _can_drop_films(const Point2 &p_point, const Variant &p_data) const;
	void _drop_films(const Point2 &p_point, const Variant &p_data);
	void _move(int p_index, int p_offset);
	void _remove(int p_index);
	void _add();
	void _add_row(const Ref<VideoStream> &p_stream, int p_index, int p_count, const String &p_warning);

protected:
	void _notification(int p_what);
	virtual void _set_read_only(bool p_read_only) override;

public:
	static bool is_file_missing(const Ref<VideoStream> &p_stream);
	// One text per film: why it cannot play, or empty.
	static Vector<String> get_warnings(const TypedArray<VideoStream> &p_streams);

	virtual void update_property() override;

	EditorPropertyVideoStreamList();
};

// The yellow line at the top of a `VideoStreamPlayer` whose `loop` is on although it has a playlist (#1564).
class VideoStreamPlayerLoopWarning : public MarginContainer {
	GDCLASS(VideoStreamPlayerLoopWarning, MarginContainer);

	ObjectID player_id;

	void _warnings_changed(Node *p_node);

protected:
	void _notification(int p_what);

public:
	VideoStreamPlayerLoopWarning(VideoStreamPlayer *p_player);
};

class EditorInspectorPluginVideoStreamPlaylist : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginVideoStreamPlaylist, EditorInspectorPlugin);

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_category(Object *p_object, const String &p_category) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
};

class VideoStreamPlaylistEditorPlugin : public EditorPlugin {
	GDCLASS(VideoStreamPlaylistEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "VideoStreamPlaylist"; }

	VideoStreamPlaylistEditorPlugin();
};
