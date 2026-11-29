/**************************************************************************/
/*  audio_stream_info_editor_plugin.h                                     */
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
#include "scene/resources/audio/audio_stream.h"

// The track fields of one imported audio file as the Inspector shows them (#505): the override of its `.import` file
// (pending or saved), else the tag of the source file. The revert arrow shows an override; reverting removes it.
class AudioStreamInfoOverrides : public Object {
	GDCLASS(AudioStreamInfoOverrides, Object);

public:
	const HashMap<StringName, Variant> *defaults = nullptr; // Field -> value of "no override" ("" or 0).
	Dictionary saved; // Field -> override in the `.import` file.
	Dictionary pending; // Field -> override written on Save ("" or 0 removes it).
	Ref<AudioStream> file_info; // The fields read from the tags of the source file.
	uint64_t file_info_time = 0; // Modified time of the source file when `file_info` was read.
	LocalVector<ObjectID> editors; // Of every Inspector that shows this file.

	Variant get_override(const StringName &p_field) const;
	// The value an undo restores: the pending, else the saved override, else "no override".
	Variant get_current(const StringName &p_field) const;

protected:
	bool _get(const StringName &p_name, Variant &r_ret) const;
	bool _property_can_revert(const StringName &p_name) const;
	bool _property_get_revert(const StringName &p_name, Variant &r_property) const;
};

// Edits the import options `info/<field>` of imported MP3, WAV, Ogg Vorbis and Opus files instead of the imported
// resource, so the changes survive reimports. Changes stay pending until Save, which writes the `.import` files and
// reimports them at once. Streams that are not imported (`.tres`, built-in) keep their normal editors.
class EditorInspectorPluginAudioStreamInfo : public EditorInspectorPlugin {
	GDCLASS(EditorInspectorPluginAudioStreamInfo, EditorInspectorPlugin);

	HashMap<StringName, Variant> defaults;
	HashMap<String, AudioStreamInfoOverrides *> views; // Imported path -> fields shown and pending.
	AudioStreamInfoOverrides *current = nullptr;
	String current_path;
	bool committing = false;
	Vector<String> reimport_paths; // Saved files, reimported together on the next frame.

	void _property_changed(const String &p_property, const Variant &p_value, const String &p_field, bool p_changing, const String &p_path);
	void _set_pending(const String &p_path, const String &p_field, const Variant &p_value);
	void _reimport();
	void _update_label(EditorProperty *p_editor, const AudioStreamInfoOverrides *p_view) const;

protected:
	static void _bind_methods();

public:
	virtual bool can_handle(Object *p_object) override;
	virtual void parse_begin(Object *p_object) override;
	virtual bool parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide = false) override;
	virtual void parse_end(Object *p_object) override;

	PackedStringArray get_unsaved_paths() const; // Files whose `.import` file is gone are left out.
	void save_pending();

	EditorInspectorPluginAudioStreamInfo();
	~EditorInspectorPluginAudioStreamInfo();
};

class AudioStreamInfoEditorPlugin : public EditorPlugin {
	GDCLASS(AudioStreamInfoEditorPlugin, EditorPlugin);

	Ref<EditorInspectorPluginAudioStreamInfo> inspector_plugin;

public:
	virtual String get_plugin_name() const override { return "AudioStreamInfo"; }
	virtual String get_unsaved_status(const String &p_for_scene = "") const override;
	virtual void save_external_data() override;

	AudioStreamInfoEditorPlugin();
};
