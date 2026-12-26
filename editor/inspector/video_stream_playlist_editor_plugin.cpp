/**************************************************************************/
/*  video_stream_playlist_editor_plugin.cpp                               */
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

#include "video_stream_playlist_editor_plugin.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/panel_container.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/style_box_flat.h"
#include "scene/resources/video_stream_playlist.h"
#include "scene/scene_string_names.h"

void VideoStreamPlaylistPicker::_update_resource() {
	EditorResourcePicker::_update_resource();
	if (!is_inside_tree() || !EditorPropertyVideoStreamList::is_file_missing(get_edited_resource())) {
		return;
	}
	Button *button = get_assign_button();
	button->set_button_icon(get_editor_theme_icon(SNAME("Breakpoint"))); // A dot, red as in the script editor.
	const Color color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
	for (const char *name : { "icon_normal_color", "icon_hover_color", "icon_pressed_color", "icon_hover_pressed_color", "icon_focus_color", "icon_disabled_color" }) {
		button->add_theme_color_override(name, color);
	}
}

VideoStreamPlaylistPicker::VideoStreamPlaylistPicker() {
	set_base_type(VideoStream::get_class_static());
	// One film dropped here replaces this one. Several go on to the list, which adds them.
	get_assign_button()->set_mouse_filter(MOUSE_FILTER_PASS);
}

///////////////////////////////////////////////////////////////////////////////

bool EditorPropertyVideoStreamList::is_file_missing(const Ref<VideoStream> &p_stream) {
	if (p_stream.is_null()) {
		return false;
	}
	Ref<VideoStream> stream = p_stream;
	for (const String &path : { stream->get_path(), stream->get_file() }) {
		if (path.contains("://") && !path.begins_with("res://") && !path.begins_with("user://") && !path.begins_with("uid://")) {
			continue; // Not a file: a scene that is not saved yet, or an address that a format of an extension opens.
		}
		// A film inside of a scene has the path of the scene.
		const String file = ResourceUID::ensure_path_nocheck(path).get_slice("::", 0);
		if (file.is_empty() ? path.begins_with("uid://") : !FileAccess::exists(file)) {
			return true;
		}
	}
	return false;
}

Vector<String> EditorPropertyVideoStreamList::get_warnings(const TypedArray<VideoStream> &p_streams) {
	Vector<String> warnings;
	for (int i = 0; i < p_streams.size(); i++) {
		const Ref<VideoStream> stream = p_streams[i];
		String warning;
		if (stream.is_null()) {
			warning = TTR("Choose a film.");
		} else if (Object::cast_to<VideoStreamPlaylist>(stream.ptr())) {
			warning = TTR("A playlist cannot be in a playlist.");
		} else if (is_file_missing(stream)) {
			warning = TTR("The file is missing.");
		}
		warnings.push_back(warning);
	}
	return warnings;
}

void EditorPropertyVideoStreamList::_set_streams(const String &p_action, const Array &p_streams) {
	// One undo step per action. The methods of the playlist refuse an empty entry, so the whole list is set.
	Object *edited_object = get_edited_object();
	const StringName edited_property = get_edited_property();
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action, UndoRedo::MERGE_DISABLE, edited_object);
	undo_redo->add_do_property(edited_object, edited_property, p_streams);
	undo_redo->add_do_method(this, "update_property");
	undo_redo->add_undo_property(edited_object, edited_property, get_edited_property_value());
	undo_redo->add_undo_method(this, "update_property");
	undo_redo->commit_action();
}

void EditorPropertyVideoStreamList::_stream_changed(const Ref<Resource> &p_stream, int p_index) {
	if (p_stream.is_valid() && p_stream.ptr() == get_edited_object()) {
		// The list would hold itself and never be freed.
		EditorNode::get_singleton()->show_warning(TTR("A playlist cannot be in a playlist."));
		update_property();
		return;
	}
	Array streams = Array(get_edited_property_value()).duplicate();
	if (p_index >= 0 && p_index < streams.size()) {
		streams.set(p_index, p_stream);
		_set_streams(TTR("Set Playlist Stream"), streams);
	}
}

void EditorPropertyVideoStreamList::_stream_selected(const Ref<Resource> &p_stream, bool p_inspect) {
	emit_signal(SNAME("resource_selected"), get_edited_property(), p_stream);
}

bool EditorPropertyVideoStreamList::_can_drop_films(const Point2 &p_point, const Variant &p_data) const {
	const Dictionary drag_data = p_data;
	if (is_read_only() || String(drag_data.get("type", "")) != "files") {
		return false;
	}
	const PackedStringArray files = drag_data.get("files", PackedStringArray());
	for (const String &file : files) {
		if (ClassDB::is_parent_class(EditorFileSystem::get_singleton()->get_file_type(file), VideoStream::get_class_static())) {
			return true;
		}
	}
	return false;
}

void EditorPropertyVideoStreamList::_drop_films(const Point2 &p_point, const Variant &p_data) {
	const PackedStringArray files = Dictionary(p_data).get("files", PackedStringArray());
	Array streams = Array(get_edited_property_value()).duplicate();
	const int count = streams.size();
	for (const String &file : files) {
		if (!ClassDB::is_parent_class(EditorFileSystem::get_singleton()->get_file_type(file), VideoStream::get_class_static())) {
			continue; // Something else that was selected too.
		}
		const Ref<VideoStream> stream = ResourceLoader::load(file);
		if (stream.is_valid() && stream.ptr() != get_edited_object()) {
			streams.push_back(stream);
		}
	}
	if (streams.size() > count) {
		_set_streams(TTR("Add Playlist Streams"), streams);
	}
}

void EditorPropertyVideoStreamList::_move(int p_index, int p_offset) {
	Array streams = Array(get_edited_property_value()).duplicate();
	const int target = p_index + p_offset;
	if (p_index < 0 || p_index >= streams.size() || target < 0 || target >= streams.size()) {
		return;
	}
	const Variant stream = streams.get(p_index);
	streams.set(p_index, streams.get(target));
	streams.set(target, stream);
	_set_streams(TTR("Move Playlist Stream"), streams);
}

void EditorPropertyVideoStreamList::_remove(int p_index) {
	Array streams = Array(get_edited_property_value()).duplicate();
	if (p_index >= 0 && p_index < streams.size()) {
		streams.remove_at(p_index);
		_set_streams(TTR("Remove Playlist Stream"), streams);
	}
}

void EditorPropertyVideoStreamList::_add() {
	Array streams = Array(get_edited_property_value()).duplicate();
	streams.push_back(Variant());
	_set_streams(TTR("Add Playlist Stream"), streams);
}

void EditorPropertyVideoStreamList::_add_row(const Ref<VideoStream> &p_stream, int p_index, int p_count, const String &p_warning) {
	const bool locked = is_read_only();

	PanelContainer *box = memnew(PanelContainer);
	box->add_theme_style_override(SceneStringName(panel), row_style);
	box->set_mouse_filter(MOUSE_FILTER_PASS); // Films dropped on a row reach the list.
	rows->add_child(box);

	// Two columns, so that the yellow line starts below the film.
	GridContainer *grid = memnew(GridContainer);
	grid->set_columns(2);
	box->add_child(grid);

	Label *number = memnew(Label(itos(p_index + 1)));
	number->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	grid->add_child(number);

	// Where the line is too narrow for both, the buttons go to a line of their own, so that the name of the film stays readable.
	HFlowContainer *film = memnew(HFlowContainer);
	film->set_alignment(FlowContainer::ALIGNMENT_END);
	film->set_h_size_flags(SIZE_EXPAND_FILL);
	grid->add_child(film);

	VideoStreamPlaylistPicker *picker = memnew(VideoStreamPlaylistPicker);
	picker->set_edited_resource(p_stream);
	picker->set_editable(!locked);
	picker->set_h_size_flags(SIZE_EXPAND_FILL);
	picker->set_custom_minimum_size(Size2(190 * EDSCALE, 0)); // As the transition of a rule: a clipped name asks for no width of its own.
	picker->connect(SNAME("resource_changed"), callable_mp(this, &EditorPropertyVideoStreamList::_stream_changed).bind(p_index));
	picker->connect(SNAME("resource_selected"), callable_mp(this, &EditorPropertyVideoStreamList::_stream_selected));
	film->add_child(picker);

	struct RowButton {
		const char *icon;
		String tooltip;
		Callable callback;
		bool disabled;
	};
	const RowButton buttons[] = {
		{ "MoveUp", TTR("Move up: played earlier."), callable_mp(this, &EditorPropertyVideoStreamList::_move).bind(p_index, -1), p_index == 0 },
		{ "MoveDown", TTR("Move down: played later."), callable_mp(this, &EditorPropertyVideoStreamList::_move).bind(p_index, 1), p_index == p_count - 1 },
		{ "Remove", TTR("Remove."), callable_mp(this, &EditorPropertyVideoStreamList::_remove).bind(p_index), false },
	};
	HBoxContainer *actions = memnew(HBoxContainer);
	film->add_child(actions);
	for (const RowButton &info : buttons) {
		Button *button = memnew(Button);
		button->set_flat(true);
		button->set_button_icon(get_editor_theme_icon(info.icon));
		button->set_tooltip_text(info.tooltip);
		button->set_accessibility_name(info.tooltip);
		button->set_disabled(locked || info.disabled);
		button->set_mouse_filter(MOUSE_FILTER_PASS);
		button->connect(SceneStringName(pressed), info.callback);
		actions->add_child(button);
	}

	if (p_warning.is_empty()) {
		return;
	}
	grid->add_child(memnew(Control)); // Below the number.
	AudioStreamTransitionWarning *warning = memnew(AudioStreamTransitionWarning(p_warning));
	warning->set_h_size_flags(SIZE_EXPAND_FILL);
	grid->add_child(warning);
}

void EditorPropertyVideoStreamList::update_property() {
	for (int i = rows->get_child_count() - 1; i >= 0; i--) {
		Node *row = rows->get_child(i);
		rows->remove_child(row);
		row->queue_free();
	}

	const Array streams = get_edited_property_value();
	const Vector<String> warnings = get_warnings(streams);
	for (int i = 0; i < streams.size(); i++) {
		_add_row(streams[i], i, streams.size(), warnings[i]);
	}
	add_button->set_disabled(is_read_only());
}

void EditorPropertyVideoStreamList::_set_read_only(bool p_read_only) {
	update_property();
}

void EditorPropertyVideoStreamList::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED) {
		row_style->set_bg_color(get_theme_color(SNAME("bg"), SNAME("EditorInspectorArray")).darkened(-0.1)); // As the boxes of other arrays.
		row_style->set_corner_radius_all(EDITOR_GET("interface/theme/corner_radius").operator int() * EDSCALE);
		row_style->set_content_margin_all(6 * EDSCALE);
		update_property();
	}
}

EditorPropertyVideoStreamList::EditorPropertyVideoStreamList() {
	row_style.instantiate();

	// The whole property takes films. Its children pass on what they do not take themselves.
	set_drag_forwarding(Callable(), callable_mp(this, &EditorPropertyVideoStreamList::_can_drop_films), callable_mp(this, &EditorPropertyVideoStreamList::_drop_films));

	VBoxContainer *box = memnew(VBoxContainer);
	add_child(box);
	set_bottom_editor(box);

	rows = memnew(VBoxContainer);
	box->add_child(rows);

	add_button = memnew(AudioStreamTransitionAddButton);
	add_button->set_text(TTRC("Add Stream"));
	add_button->set_tooltip_text(TTRC("Add an empty row at the end, or drop films from the FileSystem dock on the list."));
	add_button->set_mouse_filter(MOUSE_FILTER_PASS);
	add_button->connect(SceneStringName(pressed), callable_mp(this, &EditorPropertyVideoStreamList::_add));
	box->add_child(add_button);

	// A file that was added, moved or deleted changes the names and the yellow lines.
	EditorFileSystem::get_singleton()->connect("filesystem_changed", callable_mp(static_cast<EditorProperty *>(this), &EditorProperty::update_property));
}

///////////////////////////////////////////////////////////////////////////////

void VideoStreamPlayerLoopWarning::_warnings_changed(Node *p_node) {
	const VideoStreamPlayer *player = ObjectDB::get_instance<VideoStreamPlayer>(player_id);
	if (player != nullptr && p_node == player) {
		set_visible(player->is_loop_ignored());
	}
}

void VideoStreamPlayerLoopWarning::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			get_tree()->connect(SceneStringName(node_configuration_warning_changed), callable_mp(this, &VideoStreamPlayerLoopWarning::_warnings_changed));
		} break;
		case NOTIFICATION_EXIT_TREE: {
			get_tree()->disconnect(SceneStringName(node_configuration_warning_changed), callable_mp(this, &VideoStreamPlayerLoopWarning::_warnings_changed));
		} break;
	}
}

VideoStreamPlayerLoopWarning::VideoStreamPlayerLoopWarning(VideoStreamPlayer *p_player) {
	player_id = p_player->get_instance_id();
	// In line with the names of the rows.
	add_theme_constant_override("margin_left", 8 * EDSCALE);
	add_theme_constant_override("margin_right", 8 * EDSCALE);
	add_child(memnew(AudioStreamTransitionWarning(VideoStreamPlayer::get_loop_warning_text())));
	_warnings_changed(p_player);
}

///////////////////////////////////////////////////////////////////////////////

bool EditorInspectorPluginVideoStreamPlaylist::can_handle(Object *p_object) {
	return Object::cast_to<VideoStreamPlaylist>(p_object) != nullptr || Object::cast_to<VideoStreamPlayer>(p_object) != nullptr;
}

void EditorInspectorPluginVideoStreamPlaylist::parse_category(Object *p_object, const String &p_category) {
	// Below the class header, above the first row.
	VideoStreamPlayer *player = Object::cast_to<VideoStreamPlayer>(p_object);
	if (player != nullptr && p_category == "VideoStreamPlayer") {
		add_custom_control(memnew(VideoStreamPlayerLoopWarning(player)));
	}
}

bool EditorInspectorPluginVideoStreamPlaylist::parse_property(Object *p_object, const Variant::Type p_type, const String &p_path, const PropertyHint p_hint, const String &p_hint_text, const BitField<PropertyUsageFlags> p_usage, const bool p_wide) {
	if (p_path != "streams" || Object::cast_to<VideoStreamPlaylist>(p_object) == nullptr) {
		return false;
	}
	add_property_editor(p_path, memnew(EditorPropertyVideoStreamList));
	return true;
}

VideoStreamPlaylistEditorPlugin::VideoStreamPlaylistEditorPlugin() {
	Ref<EditorInspectorPluginVideoStreamPlaylist> plugin;
	plugin.instantiate();
	add_inspector_plugin(plugin);
}
