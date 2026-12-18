/**************************************************************************/
/*  subtitles_dock.cpp                                                    */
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

#include "subtitles_dock.h"

#include "core/input/input_event.h"
#include "core/io/resource_loader.h"
#include "core/io/resource_uid.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "editor/audio/subtitle_segment_panel.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/docks/inspector_dock.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_data_table_grid.h"
#include "editor/gui/editor_toaster.h"
#include "editor/gui/editor_zoom_widget.h"
#include "editor/inspector/editor_resource_picker.h"
#include "editor/inspector/editor_speaker_picker.h"
#include "editor/inspector/subtitle_editor_plugin.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/audio/audio_stream_player.h"
#include "scene/gui/aspect_ratio_container.h"
#include "scene/gui/audio_waveform.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/data_table_container.h"
#include "scene/gui/data_table_grid.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/flow_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/option_button.h"
#include "scene/gui/scroll_bar.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/video_stream_player.h"
#include "scene/main/subtitle_player.h"
#include "scene/resources/audio/audio_stream.h"
#include "scene/resources/cutscene.h"
#include "scene/resources/style_box.h"
#include "scene/resources/video_stream.h"
#include "scene/scene_string_names.h"
#include "servers/tts/tts_server.h"

// Table grid

bool SubtitlesTableGrid::_is_time_column(int p_column) const {
	const Ref<DataTable> &segments = dock->table;
	return segments.is_valid() && p_column >= 0 && p_column < segments->get_column_count() && (segments->get_column_name(p_column) == SNAME("start_time") || segments->get_column_name(p_column) == SNAME("end_time"));
}

bool SubtitlesTableGrid::_is_text_column(int p_column) const {
	const Ref<DataTable> &segments = dock->table;
	return segments.is_valid() && p_column >= 0 && p_column < segments->get_column_count() && segments->get_column_name(p_column) == SNAME("text");
}

String SubtitlesTableGrid::_get_cell_text(int p_row, int p_column) const {
	if (dock != nullptr && _is_time_column(p_column) && dock->table->has_cell(p_row, p_column)) {
		return SubtitleEditorHelper::format_short_time(double(dock->table->get_cell(p_row, p_column)) + dock->_get_offset());
	}
	if (dock != nullptr && _is_text_column(p_column) && dock->table->has_cell(p_row, p_column)) {
		return SubtitleEditorHelper::to_cell_text(String(dock->table->get_cell(p_row, p_column)));
	}
	return DataTableGrid::_get_cell_text(p_row, p_column);
}

Variant SubtitlesTableGrid::_parse_cell_text(int p_row, int p_column, const String &p_text) const {
	double seconds = 0.0;
	if (dock != nullptr && _is_time_column(p_column) && SubtitleEditorHelper::parse_short_time(p_text, seconds)) {
		return seconds - dock->_get_offset();
	}
	if (dock != nullptr && _is_text_column(p_column)) {
		return SubtitleEditorHelper::from_cell_text(p_text);
	}
	return Variant();
}

Color SubtitlesTableGrid::_get_cell_background_color(int p_row, int p_column) const {
	if (dock != nullptr && dock->problems.has(p_row)) {
		return get_theme_color(SNAME("warning_color"), EditorStringName(Editor)) * Color(1, 1, 1, 0.3); // Stays readable on a selected row.
	}
	return Color(0, 0, 0, 0);
}

String SubtitlesTableGrid::_get_column_title(int p_column) const {
	// Readable titles instead of the column names of Subtitle.to_data_table().
	if (dock == nullptr || dock->table.is_null() || p_column < 0 || p_column >= dock->table->get_column_count()) {
		return DataTableGrid::_get_column_title(p_column);
	}
	const Ref<DataTable> &segments = dock->table;
	const StringName name = segments->get_column_name(p_column);
	if (name == SNAME("start_time")) {
		return TTR("Start");
	} else if (name == SNAME("end_time")) {
		return TTR("End");
	} else if (name == SNAME("text")) {
		return TTR("Text");
	} else if (name == SNAME("kind")) {
		return TTR("Kind");
	} else if (name == SNAME("speaker")) {
		return TTR("Speaker");
	} else if (name == SNAME("translation_context")) {
		return TTR("Context");
	}
	return DataTableGrid::_get_column_title(p_column);
}

String SubtitlesTableGrid::_get_cell_tooltip(int p_row, int p_column) const {
	if (dock != nullptr && dock->problems.has(p_row)) {
		return String("\n").join(dock->problems.get(p_row));
	}
	return String();
}

// Static helpers

String SubtitlesDock::find_sidecar_stream(const String &p_subtitle_path) {
	if (!p_subtitle_path.is_resource_file()) {
		return String();
	}
	// Audio first: its waveform is what spotting works with.
	for (const char *type : { "AudioStream", "VideoStream" }) {
		List<String> extensions;
		ResourceLoader::get_recognized_extensions_for_type(type, &extensions);
		for (const String &extension : extensions) {
			const String candidate = p_subtitle_path.get_basename() + "." + extension;
			if (candidate != p_subtitle_path && ResourceLoader::exists(candidate, type)) {
				return candidate;
			}
		}
	}
	return String();
}

bool SubtitlesDock::find_silence_edge(const Vector<float> &p_levels, double p_window, double p_time, double p_radius, bool p_onset, float p_threshold, double &r_time) {
	ERR_FAIL_COND_V(p_window <= 0.0, false);
	// Edge `i` lies between window `i - 1` and window `i`, at `i * p_window`; search outwards from the nearest.
	const int center = int(Math::round(p_time / p_window));
	const int reach = int(Math::ceil(p_radius / p_window));
	for (int distance = 0; distance <= reach; distance++) {
		for (int side = -1; side <= 1; side += 2) {
			const int edge = center + side * distance;
			if ((distance == 0 && side > 0) || edge <= 0 || edge >= p_levels.size() || Math::abs(edge * p_window - p_time) > p_radius) {
				continue;
			}
			const bool sound_before = p_levels[edge - 1] > p_threshold;
			const bool sound_after = p_levels[edge] > p_threshold;
			if (p_onset ? (!sound_before && sound_after) : (sound_before && !sound_after)) {
				r_time = edge * p_window;
				return true;
			}
		}
	}
	return false;
}

bool SubtitlesDock::parse_signed_time(const String &p_text, double &r_seconds) {
	String text = p_text.strip_edges();
	const bool negative = text.begins_with("-");
	if (negative || text.begins_with("+")) {
		text = text.substr(1).strip_edges();
	}
	if (!SubtitleEditorHelper::parse_short_time(text, r_seconds)) {
		return false;
	}
	if (negative) {
		r_seconds = -r_seconds;
	}
	return true;
}

bool SubtitlesDock::can_edit(Object *p_object) {
	// Not for every audio file with a sidecar subtitle: browsing voice lines must not take over the bottom panel.
	return Object::cast_to<Subtitle>(p_object) != nullptr || is_timing_source(p_object) || !get_line_subtitle_path(p_object).is_empty();
}

String SubtitlesDock::get_line_subtitle_path(Object *p_object) {
	// Checked first: loading a missing file prints errors, and selecting the line must stay quiet.
	// A recorded voice has its own subtitle; a TTS line, like a line without a voice, is timed by its file.
	if (p_object == nullptr || !p_object->is_class("DialogueLineNode") || int(p_object->call(SNAME("get_voice_source"))) == 1) { // VOICE_SOURCE_STREAM.
		return String();
	}
	const String path = p_object->get(SNAME("subtitle_path"));
	return path.is_empty() || !ResourceLoader::exists(path, "Subtitle") ? String() : path;
}

bool SubtitlesDock::is_timing_source(Object *p_object) {
	if (p_object == nullptr) {
		return false;
	}
	Cutscene *cutscene = Object::cast_to<Cutscene>(p_object);
	if (cutscene != nullptr) {
		return cutscene->get_source() == Cutscene::SOURCE_VIDEO; // Scene cutscenes: the audio keys (Animation dock).
	}
	// A line without any voice has nothing to time against.
	return p_object->is_class("DialogueLineNode") && int(p_object->call(SNAME("get_voice_source"))) != 0;
}

Ref<Resource> SubtitlesDock::load_source_media(Object *p_source) {
	Cutscene *cutscene = Object::cast_to<Cutscene>(p_source);
	if (cutscene != nullptr) {
		// Checked first: loading a missing file prints errors, and the dock shows the missing file as its state.
		const String video_path = cutscene->get_video_path();
		return video_path.is_empty() || !ResourceLoader::exists(video_path, "VideoStream") ? Ref<Resource>() : ResourceLoader::load(video_path, "VideoStream");
	}
	if (p_source == nullptr || !p_source->is_class("DialogueLineNode")) {
		return Ref<Resource>();
	}
	const String voice_path = p_source->get(SNAME("voice_path"));
	return voice_path.is_empty() || !ResourceLoader::exists(voice_path, "AudioStream") ? Ref<Resource>() : Ref<Resource>(p_source->call(SNAME("load_voice")));
}

Ref<Subtitle> SubtitlesDock::make_source_subtitle(Object *p_source, const Ref<Resource> &p_media) {
	if (p_source == nullptr || !p_source->is_class("DialogueLineNode")) {
		Ref<Subtitle> empty;
		empty.instantiate();
		return empty;
	}
	const Ref<AudioStream> voice = p_media;
	double duration = voice.is_valid() ? voice->get_length() : 0.0;
	if (duration <= 0.0) {
		// TTS, or a voice of unknown length: about 15 characters per second, a calm reading speed.
		duration = MAX(1.0, String(p_source->get(SNAME("text"))).length() / 15.0);
	}
	return p_source->call(SNAME("to_subtitle"), duration);
}

// Timeline geometry

real_t SubtitlesDock::_get_ruler_height() {
	return 18 * EDSCALE;
}

real_t SubtitlesDock::_get_lane_height() {
	return 44 * EDSCALE;
}

double SubtitlesDock::_get_offset() const {
	return subtitle.is_valid() ? subtitle->get_time_offset() : 0.0;
}

double SubtitlesDock::_get_length() const {
	if (stream.is_valid() && stream->get_length() > 0.0) {
		return stream->get_length();
	}
	if (video.is_valid() && video_player->get_stream_length() > 0.0) {
		return video_player->get_stream_length();
	}
	// Without a stream: the length set in the dock, else the segments and some room to spot new ones.
	return custom_length > 0.0 ? custom_length : get_auto_length(subtitle, source.is_valid());
}

double SubtitlesDock::_get_media_length() const {
	if (stream.is_valid() && stream->get_length() > 0.0) {
		return stream->get_length();
	}
	if (video.is_valid() && video_player->get_stream_length() > 0.0) {
		return video_player->get_stream_length();
	}
	if (tts_line && source.is_valid()) {
		return MAX(1.0, String(source->get(SNAME("text"))).length() / 15.0); // The estimate the subtitle was built with (make_source_subtitle()).
	}
	return 0.0;
}

double SubtitlesDock::get_auto_length(const Ref<Subtitle> &p_subtitle, bool p_for_source) {
	const double end = p_subtitle.is_valid() && p_subtitle->get_segment_count() > 0 ? p_subtitle->get_end_time() : 0.0;
	return p_for_source ? MAX(5.0, end + 2.0) : MAX(30.0, end + 5.0);
}

double SubtitlesDock::_x_to_time(double p_x) const {
	return view_start + p_x / pixels_per_second;
}

double SubtitlesDock::_time_to_x(double p_time) const {
	return (p_time - view_start) * pixels_per_second;
}

Rect2 SubtitlesDock::_get_segment_rect(int p_index) const {
	const Ref<SubtitleSegment> segment = subtitle->get_segment(p_index);
	if (segment.is_null()) {
		return Rect2();
	}
	const double from = _time_to_x(segment->get_start_time() + _get_offset());
	const double to = _time_to_x(segment->get_end_time() + _get_offset());
	const real_t lane_top = timeline->get_size().height - _get_lane_height();
	return Rect2(from, lane_top + 2 * EDSCALE, MAX(to - from, 2.0), _get_lane_height() - 4 * EDSCALE);
}

int SubtitlesDock::_get_segment_at(const Point2 &p_pos, DragMode &r_mode) const {
	r_mode = DRAG_SEEK;
	if (subtitle.is_null() || p_pos.y < timeline->get_size().height - _get_lane_height()) {
		return -1;
	}
	const real_t edge = 5 * EDSCALE;
	// The selected segment first, so its edges win over a neighbor's.
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < subtitle->get_segment_count(); i++) {
			if ((pass == 0) != (i == selected)) {
				continue;
			}
			const Rect2 rect = _get_segment_rect(i);
			if (p_pos.x < rect.position.x - edge || p_pos.x > rect.get_end().x + edge) {
				continue;
			}
			if (Math::abs(p_pos.x - rect.position.x) <= edge) {
				r_mode = DRAG_START;
			} else if (Math::abs(p_pos.x - rect.get_end().x) <= edge) {
				r_mode = DRAG_END;
			} else {
				r_mode = DRAG_MOVE;
			}
			return i;
		}
	}
	return -1;
}

// Updates

void SubtitlesDock::_queue_update() {
	if (update_queued) {
		return;
	}
	update_queued = true;
	callable_mp(this, &SubtitlesDock::_update).call_deferred();
}

void SubtitlesDock::_subtitle_changed() {
	if (subtitle.is_valid() && !new_subtitle_path.is_empty() && !subtitle->get_path().is_resource_file() && !subtitle->is_edited()) {
		subtitle->set_edited(true); // Any change of a new subtitle is unsaved work, not only the ones with an undo step.
	}
	if (drag_mode == DRAG_NONE || drag_mode == DRAG_SEEK) {
		_queue_update();
	} else {
		timeline->queue_redraw(); // While dragging, the table follows on release.
	}
}

void SubtitlesDock::_segment_changed(int p_index) {
	changed_rows.insert(p_index);
}

void SubtitlesDock::_watch_segments(bool p_watch) {
	for (int i = 0; i < shown_segments.size(); i++) {
		const Ref<SubtitleSegment> &segment = shown_segments[i];
		const Callable callback = callable_mp(this, &SubtitlesDock::_segment_changed).bind(i);
		if (segment.is_null()) {
			continue;
		}
		if (p_watch) {
			segment->connect_changed(callback);
		} else if (segment->is_connected(CoreStringName(changed), callback)) {
			segment->disconnect_changed(callback);
		}
	}
}

String SubtitlesDock::get_file_text() const {
	String file = TTR("No subtitle");
	if (subtitle.is_valid()) {
		if (subtitle->get_path().is_resource_file()) {
			file = subtitle->get_path().get_file();
		} else if (!missing_media_path.is_empty()) {
			file = vformat(TTR("New subtitle for %s"), _get_source_title());
		} else if (!new_subtitle_path.is_empty()) {
			file = vformat(TTR("%s (new)"), new_subtitle_path.get_file());
		} else {
			file = tts_line ? TTR("Line Text (Text to Speech)") : TTR("Built-in Subtitle");
		}
		// Set by undo/redo operations on the subtitle, cleared when it is saved (also by Godot's Save).
		if (subtitle->is_edited()) {
			file += " (*)";
		}
	}
	return file;
}

void SubtitlesDock::_update_file_label() {
	if (subtitle.is_valid() && subtitle->get_path().is_resource_file()) {
		new_subtitle_path = String(); // Saved (first save, or Godot's Save): it has its file now.
	}
	file_label->set_text(get_file_text());
	String tooltip = subtitle.is_valid() ? subtitle->get_path() : String();
	if (subtitle.is_valid() && !subtitle->get_path().is_resource_file() && !new_subtitle_path.is_empty()) {
		tooltip = vformat(TTR("Not saved yet. Save writes %s, next to the media, where SubtitlePlayer finds it."), new_subtitle_path);
	} else if (subtitle.is_valid() && !missing_media_path.is_empty()) {
		tooltip = vformat(TTR("%s was not found. The subtitle would be saved as %s next to it."), missing_media_path, _get_expected_sidecar());
	}
	file_label->set_tooltip_text(tooltip);
}

bool SubtitlesDock::_can_edit_segments() const {
	// A missing voice or video has nothing to time against, and no place to save the result.
	return subtitle.is_valid() && missing_media_path.is_empty();
}

bool SubtitlesDock::_is_tts_unavailable() const {
	return tts_line && (TTSServer::get_singleton() == nullptr || !TTSServer::get_singleton()->is_available());
}

String SubtitlesDock::_get_source_title() const {
	if (source.is_null()) {
		return String();
	}
	if (Object::cast_to<Cutscene>(source.ptr()) != nullptr) {
		return missing_media_path.get_file();
	}
	// "speaker: text" of a line, short enough for the toolbar.
	String text = String(source->get(SNAME("text"))).strip_edges().get_slice("\n", 0);
	if (text.length() > 24) {
		text = text.left(24).strip_edges() + "...";
	}
	const String speaker = source->get(SNAME("speaker"));
	return speaker.is_empty() ? vformat("\"%s\"", text) : vformat("%s: \"%s\"", speaker, text);
}

String SubtitlesDock::_get_expected_sidecar() const {
	return missing_media_path.is_empty() ? String() : missing_media_path.get_basename() + ".srt";
}

void SubtitlesDock::_set_tool_state(Button *p_button, bool p_disabled, const String &p_reason) {
	p_button->set_disabled(p_disabled);
	// The reason replaces the tooltip while the tool is off, so a disabled button says why.
	p_button->set_tooltip_text(p_disabled && !p_reason.is_empty() ? p_reason : String(p_button->get_meta(SNAME("subtitles_dock_tooltip"), String())));
}

void SubtitlesDock::_get_status(String &r_status, String &r_save_tooltip) const {
	r_save_tooltip = TTR("Save the subtitle file in its own format.");
	if (subtitle.is_null()) {
		r_status = TTR("Open a Subtitle from the FileSystem dock, or an audio stream with subtitles from its Inspector.");
		r_save_tooltip = TTR("There is no subtitle to save.");
		return;
	}
	const int count = subtitle->get_segment_count();
	r_status = vformat(TTRN("%d segment", "%d segments", count), count);
	if (tts_line) {
		if (_is_tts_unavailable()) {
			r_status += ". " + TTR("Text to speech is not available on this system: Play is disabled. The line text is shown over an estimated time.");
		} else {
			r_status += ". " + TTR("A text to speech line: Play speaks it with the speaker's persona. Its text is shown while it is spoken, so there is no file to save.");
		}
		r_save_tooltip = TTR("A text to speech line has no file to save: its text is the subtitle.");
	} else if (!missing_media_path.is_empty()) {
		r_status += ". " + vformat(TTR("%s was not found: the subtitle would be saved as %s next to it. Fix the path in the Inspector."), missing_media_path, _get_expected_sidecar());
		r_save_tooltip = TTR("The media was not found, so there is no place to save the subtitle. Fix the path in the Inspector.");
	} else if (video.is_valid()) {
		r_status += ". " + TTR("A video has no waveform: snapping to silence needs an audio stream.");
	} else if (stream.is_null()) {
		r_status += ". " + TTR("Pick an audio or video stream to see and hear it; without one, Play runs a clock.");
	}
	const String save_note = SubtitleEditorHelper::get_save_note(subtitle);
	if (!save_note.is_empty()) {
		r_save_tooltip += "\n" + save_note;
	}
}

String SubtitlesDock::get_status_text() const {
	String status;
	String save_tooltip;
	_get_status(status, save_tooltip);
	return status;
}

void SubtitlesDock::_update() {
	update_queued = false;
	const bool has_subtitle = subtitle.is_valid();
	if (has_subtitle && selected >= subtitle->get_segment_count()) {
		selected = subtitle->get_segment_count() - 1;
	}
	_update_table(); // Also updates the problems.
	_update_segment_panel();
	_update_file_label();
	_update_history_buttons();
	const bool can_edit = _can_edit_segments();
	const String no_media_reason = TTR("The voice or video was not found, so there is nothing to time against. Fix the path in the Inspector.");
	for (Button *button : { add_button, spot_start_button }) {
		_set_tool_state(button, !can_edit, no_media_reason);
	}
	for (Button *button : { remove_button, spot_end_button, split_button, merge_button }) {
		_set_tool_state(button, !can_edit || selected < 0, can_edit ? String() : no_media_reason);
	}
	_set_tool_state(timing_menu, !can_edit, no_media_reason);
	table_view->get_grid()->set_editable(can_edit);
	_set_tool_state(play_button, !is_play_enabled(), _is_tts_unavailable() ? TTR("Text to speech is not available on this system, so the line cannot be spoken.") : no_media_reason);
	save_button->set_disabled(!is_save_enabled());
	stream_picker->set_editable(has_subtitle);
	// Nothing to pick for a spoken line or a missing file: an empty picker only takes room.
	stream_picker->set_visible(!tts_line && missing_media_path.is_empty());
	const Ref<Resource> media = stream.is_valid() ? Ref<Resource>(stream) : Ref<Resource>(video);
	String media_text = TTR("No audio");
	if (media.is_valid()) {
		media_text = media->get_path().is_resource_file() ? media->get_path().get_file() : TTR("Built-in Stream");
	} else if (tts_line) {
		media_text = TTR("Text to speech");
	} else if (!missing_media_path.is_empty()) {
		media_text = vformat(TTR("Missing: %s"), missing_media_path.get_file());
	}
	stream_label->set_text(media_text);
	stream_label->set_tooltip_text(media.is_valid() ? media->get_path() : missing_media_path);
	video_box->set_visible(video.is_valid());

	String status;
	String save_tooltip;
	_get_status(status, save_tooltip);
	if (!status_note.is_empty()) {
		status = status_note + " " + status;
		status_note = String();
	}
	// Segments with a problem: a button that lists them and selects the first.
	problem_button->set_visible(!problems.is_empty());
	if (!problems.is_empty()) {
		LocalVector<int> indices;
		for (const KeyValue<int, PackedStringArray> &problem : problems) {
			indices.push_back(problem.key);
		}
		indices.sort();
		problem_button->set_text(vformat(TTRN("%d segment with a problem", "%d segments with problems", problems.size()), problems.size()));
		String list;
		for (uint32_t i = 0; i < indices.size() && i < 8; i++) {
			list += vformat("#%d  %s\n", indices[i] + 1, String(" / ").join(problems.get(indices[i])));
		}
		if (indices.size() > 8) {
			list += "...\n";
		}
		problem_button->set_tooltip_text(list + TTR("Click to select the first segment with a problem."));
	}
	status_label->set_text(status);
	status_label->set_tooltip_text(status); // The text wraps at two lines: the tooltip has all of it.
	save_button->set_tooltip_text(save_tooltip);
	_update_length_field();
	_update_scroll();
	_update_time_label();
	_update_video_text();
	timeline->queue_redraw();
}

void SubtitlesDock::_set_column_widths() {
	if (table.is_null()) {
		return;
	}
	DataTableGrid *grid = table_view->get_grid();
	static const struct {
		const char *name;
		int width;
	} widths[] = { { "start_time", 100 }, { "end_time", 100 }, { "text", 380 }, { "kind", 90 }, { "speaker", 120 }, { "translation_context", 110 } };
	for (const auto &entry : widths) {
		const int column = table->find_column(StringName(entry.name));
		if (column >= 0) {
			grid->set_column_width(column, int(entry.width * EDSCALE));
		}
	}
}

// The row of a segment without the columns the table leaves out (see _update_table()).
static Dictionary _subtitles_dock_get_row(const Ref<SubtitleSegment> &p_segment) {
	Dictionary row = Subtitle::get_segment_row(p_segment);
	row.erase("off_screen"); // Rarely used: in the segment panel.
	row.erase("placement");
	return row;
}

void SubtitlesDock::_update_table() {
	updating_table = true;
	const HashMap<int, PackedStringArray> old_problems(problems);
	problems = subtitle.is_valid() ? SubtitleEditorHelper::get_problems(subtitle) : HashMap<int, PackedStringArray>();
	const double media_length = _get_media_length();
	if (subtitle.is_valid() && media_length > 0.0) {
		// A segment that ends after the voice, the video or the estimated speech: it would never show completely.
		for (int i = 0; i < subtitle->get_segment_count(); i++) {
			const Ref<SubtitleSegment> segment = subtitle->get_segment(i);
			const double end = segment.is_valid() ? segment->get_end_time() + _get_offset() : 0.0;
			if (end > media_length + 0.005) {
				problems[i].push_back(vformat(tts_line ? TTR("ends after the estimated speech (%s s > %s s)") : TTR("ends after the media (%s s > %s s)"), String::num(end, 2), String::num(media_length, 2)));
			}
		}
	}
	const bool same_segments = subtitle.is_valid() && table.is_valid() && shown_segments == subtitle->get_segment_list();
	bool problems_changed = !same_segments || old_problems.size() != problems.size();
	if (same_segments) {
		// Only segments that changed: spotting stays fast with thousands of rows.
		for (const KeyValue<int, PackedStringArray> &problem : old_problems) {
			if (!problems.has(problem.key) || problems.get(problem.key) != problem.value) {
				problems_changed = true;
			}
		}
		for (int index : changed_rows) {
			if (index >= 0 && index < table->get_row_count()) {
				table->set_row(index, _subtitles_dock_get_row(shown_segments[index]));
			}
		}
	} else {
		_watch_segments(false);
		shown_segments.clear();
		if (subtitle.is_null()) {
			table_view->reset_page_size(); // A page size chosen for the last source does not carry over.
			table_view->set_table(Ref<DataTable>());
			table.unref();
		} else {
			shown_segments = subtitle->get_segment_list();
			_watch_segments(true);
			if (table.is_null()) {
				table = subtitle->to_data_table();
				// Off-screen and placement are set for few segments: only the segment panel shows them.
				for (const char *name : { "placement", "off_screen" }) {
					const int column = table->find_column(StringName(name));
					if (column >= 0) {
						table->remove_column(column);
					}
				}
				table_view->reset_page_size(); // A page size chosen for the last source does not carry over.
				table_view->set_table(table);
				callable_mp(this, &SubtitlesDock::_set_column_widths).call_deferred(); // The grid builds its columns first.
			} else {
				TypedArray<Dictionary> rows;
				for (const Ref<SubtitleSegment> &segment : shown_segments) {
					rows.push_back(_subtitles_dock_get_row(segment));
				}
				table->set_rows(rows);
			}
		}
	}
	changed_rows.clear();
	DataTableGrid *grid = table_view->get_grid();
	if (selected >= 0 && table.is_valid() && selected < table->get_row_count() && !grid->is_row_selected(selected)) {
		grid->select_row(selected);
	}
	updating_table = false;
	if (problems_changed) {
		grid->queue_redraw();
		_update_problem_view();
	}
}

int SubtitlesDock::_get_history_id() const {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const int history = subtitle.is_valid() ? undo_redo->get_history_id_for_object(subtitle.ptr()) : int(EditorUndoRedoManager::INVALID_HISTORY);
	return undo_redo->has_history(history) ? history : int(EditorUndoRedoManager::INVALID_HISTORY);
}

void SubtitlesDock::_get_history_steps(int &r_undo, int &r_redo) {
	r_undo = 0;
	r_redo = 0;
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const int history = _get_history_id();
	if (history == int(EditorUndoRedoManager::INVALID_HISTORY)) {
		history_undo_base = 0;
		history_redo_base = 0;
		history_scope_pending = false;
		return;
	}
	const EditorUndoRedoManager::History &steps = undo_redo->get_or_create_history(history);
	if (history_scope_pending) {
		// A built-in subtitle shares the history of the edited scene: what was in it before this source was opened is not ours.
		history_scope_pending = false;
		history_undo_base = steps.undo_stack.size();
		history_redo_base = steps.redo_stack.size();
	}
	// Steps removed from below (undone elsewhere, or dropped by a new action) lower the base with them.
	history_undo_base = MIN(history_undo_base, int(steps.undo_stack.size()));
	history_redo_base = MIN(history_redo_base, int(steps.redo_stack.size()));
	r_undo = steps.undo_stack.size() - history_undo_base;
	r_redo = steps.redo_stack.size() - history_redo_base;
}

void SubtitlesDock::_update_history_buttons() {
	int undo_steps = 0;
	int redo_steps = 0;
	_get_history_steps(undo_steps, redo_steps);
	table_view->set_undo_enabled(undo_steps > 0);
	table_view->set_redo_enabled(redo_steps > 0);
}

void SubtitlesDock::_update_problem_view() {
	problem_view->clear();
	LocalVector<int> indices;
	for (const KeyValue<int, PackedStringArray> &problem : problems) {
		indices.push_back(problem.key);
	}
	indices.sort();
	for (int index : indices) {
		for (const String &message : problems.get(index)) {
			const int item = problem_view->add_item(vformat("#%d  %s", index + 1, message));
			problem_view->set_item_metadata(item, index);
			problem_view->set_item_tooltip(item, message);
		}
	}
	problem_header->set_text(problems.is_empty() ? TTR("No problems") : vformat(TTRN("%d segment with problems", "%d segments with problems", problems.size()), problems.size()));
	side_tabs->set_tab_title(SIDE_TAB_PROBLEMS, vformat(TTR("Problems (%d)"), problems.size()));
}

void SubtitlesDock::_update_segment_panel() {
	segment_panel->edit(subtitle, selected);
	// The problems of the selected segment: listed in the panel, and a warning icon on the Problems tab.
	const bool has_problem = problems.has(selected);
	segment_panel->set_problems(has_problem ? problems.get(selected) : PackedStringArray());
	side_tabs->set_tab_icon(SIDE_TAB_PROBLEMS, has_problem ? get_editor_theme_icon(SNAME("StatusWarning")) : Ref<Texture2D>());
	side_tabs->set_tab_tooltip(SIDE_TAB_PROBLEMS, has_problem ? TTR("The selected segment has problems.") : String());
}

void SubtitlesDock::_problem_button_pressed() {
	if (problems.is_empty()) {
		return;
	}
	int first = INT_MAX;
	for (const KeyValue<int, PackedStringArray> &problem : problems) {
		first = MIN(first, problem.key);
	}
	_select(first);
	_jump_to(first);
}

void SubtitlesDock::_problem_clicked(int p_item, const Vector2 &p_position, MouseButton p_button) {
	// Clicked, not selected: a second click on the same problem jumps again.
	if (p_button != MouseButton::LEFT) {
		return;
	}
	const int index = problem_view->get_item_metadata(p_item);
	_select(index);
	_jump_to(index);
}

void SubtitlesDock::_toggle_side_panel(bool p_visible) {
	side_tabs->set_visible(p_visible);
	EditorSettings::get_singleton()->set_project_metadata("subtitles_dock", "show_side_panel", p_visible);
}

void SubtitlesDock::_side_split_drag_ended() {
	EditorSettings::get_singleton()->set_project_metadata("subtitles_dock", "side_panel_offset", side_split->get_split_offset());
}

void SubtitlesDock::_jump_to(int p_index) {
	// Show the segment on the timeline and move the playhead to it, ready to play from there.
	const Ref<SubtitleSegment> segment = subtitle.is_valid() && p_index >= 0 ? subtitle->get_segment(p_index) : Ref<SubtitleSegment>();
	if (segment.is_null()) {
		return;
	}
	const double start = segment->get_start_time() + _get_offset();
	const double visible_seconds = timeline->get_size().width / pixels_per_second;
	if (start < view_start || start > view_start + visible_seconds * 0.9) {
		view_start = start - visible_seconds * 0.1;
		_update_scroll();
	}
	_seek(start);
}

void SubtitlesDock::_update_video_text() {
	if (video.is_null()) {
		return;
	}
	// The segments at the playhead over the picture, as a player would show them.
	String text;
	if (subtitle.is_valid()) {
		const TypedArray<SubtitleSegment> current = subtitle->get_segments_at(playhead - _get_offset());
		for (int idx = 0; idx < current.size(); idx++) {
			text += (idx > 0 ? "\n" : "") + SubtitleEditorHelper::get_row_text(subtitle, Ref<SubtitleSegment>(current[idx]));
		}
	}
	video_text_label->set_text(text);
	const Ref<Texture2D> texture = video_player->get_video_texture();
	const Size2i size = texture.is_valid() ? Size2i(texture->get_size()) : Size2i();
	if (size != video_size && size.height > 0) {
		video_size = size;
		video_panel->set_ratio(float(size.width) / float(size.height));
	}
}

void SubtitlesDock::_update_scroll() {
	if (zoom_fitted && timeline->get_size().width > 0) {
		// Also on every resize (the dock gets its width after it opens), until the user zooms.
		view_start = 0.0;
		pixels_per_second = CLAMP(timeline->get_size().width / _get_length(), MIN_PIXELS_PER_SECOND * EDSCALE, MAX_PIXELS_PER_SECOND * EDSCALE); // A 2 second clip fills the timeline.
		zoom_widget->set_zoom(float(pixels_per_second / 100.0));
	}
	const double visible_seconds = timeline->get_size().width / pixels_per_second;
	const double length = _get_length();
	view_start = CLAMP(view_start, 0.0, MAX(0.0, length - visible_seconds));
	timeline_scroll->set_max(length);
	timeline_scroll->set_page(MIN(visible_seconds, length));
	timeline_scroll->set_value_no_signal(view_start);
}

void SubtitlesDock::_update_time_label() {
	// One length display: the field itself while the length is editable, else the text.
	const bool editable = length_spin->is_visible();
	const String played = SubtitleEditorHelper::format_short_time(playhead) + " /";
	time_label->set_text(editable ? played : played + " " + SubtitleEditorHelper::format_short_time(_get_length()));
}

void SubtitlesDock::_update_length_field() {
	// With a stream its length, read-only; without one the length of the timeline, set per file.
	const bool has_stream = stream.is_valid() || video.is_valid();
	const bool editable = subtitle.is_valid() && !has_stream && !tts_line;
	length_spin->set_editable(editable);
	length_spin->set_visible(editable);
	length_spin->set_value_no_signal(_get_length());
	String length_tooltip = TTR("The length of the timeline without a stream, remembered for this file. Segments after it are cut off.");
	if (subtitle.is_null()) {
		length_tooltip = TTR("Open a subtitle to set the length of its timeline.");
	} else if (has_stream) {
		length_tooltip = TTR("The length of the audio or video stream: it cannot be changed here.");
	} else if (tts_line) {
		length_tooltip = TTR("The length of a text to speech line is estimated from its text: it cannot be changed here.");
	}
	length_spin->set_tooltip_text(length_tooltip);
	time_label->set_tooltip_text(length_tooltip);
	_update_time_label();
}

void SubtitlesDock::_length_changed(double p_length) {
	if (subtitle.is_null() || stream.is_valid() || video.is_valid() || tts_line) {
		return;
	}
	// The automatic length again: not stored, so the timeline grows with the segments.
	const double new_length = Math::is_equal_approx(p_length, get_auto_length(subtitle, source.is_valid())) ? 0.0 : p_length;
	if (new_length == custom_length) {
		return;
	}
	// An undo step in the history of the subtitle, without marking the file as changed (the length is not in it).
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(TTR("Set Subtitle Timeline Length"), UndoRedo::MERGE_DISABLE, subtitle.ptr(), false, false);
	undo_redo->force_fixed_history();
	undo_redo->add_do_method(this, "_set_custom_length", _get_length_key(), new_length);
	undo_redo->add_undo_method(this, "_set_custom_length", _get_length_key(), custom_length);
	undo_redo->commit_action();
}

String SubtitlesDock::_get_length_key() const {
	// By UID, so the length stays when the file is moved or renamed; built-in subtitles are not stored.
	if (subtitle.is_null() || !subtitle->get_path().is_resource_file()) {
		return String();
	}
	const ResourceUID::ID uid = ResourceLoader::get_resource_uid(subtitle->get_path());
	return "length:" + (uid != ResourceUID::INVALID_ID ? ResourceUID::get_singleton()->id_to_text(uid) : subtitle->get_path());
}

void SubtitlesDock::_set_custom_length(const String &p_key, double p_length) {
	if (!p_key.is_empty()) {
		EditorSettings::get_singleton()->set_project_metadata("subtitles_dock", p_key, p_length > 0.0 ? Variant(p_length) : Variant());
	}
	if (p_key != _get_length_key()) {
		return; // Undone or redone while another subtitle is open.
	}
	custom_length = p_length;
	_update_length_field();
	_update_scroll();
	_update_time_label();
	timeline->queue_redraw();
}

void SubtitlesDock::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_set_custom_length", "key", "length"), &SubtitlesDock::_set_custom_length);
}

void SubtitlesDock::_set_zoom(double p_pixels_per_second, double p_anchor_x) {
	// Keeps the time under `p_anchor_x` in place.
	zoom_fitted = false; // A manual zoom stays when the dock is resized.
	const double time = _x_to_time(p_anchor_x);
	pixels_per_second = CLAMP(p_pixels_per_second, MIN_PIXELS_PER_SECOND * EDSCALE, MAX_PIXELS_PER_SECOND * EDSCALE);
	view_start = time - p_anchor_x / pixels_per_second;
	zoom_widget->set_zoom(float(pixels_per_second / 100.0));
	_update_scroll();
	timeline->queue_redraw();
}

void SubtitlesDock::_zoom_changed(float p_zoom) {
	_set_zoom(p_zoom * 100.0, timeline->get_size().width / 2.0);
}

void SubtitlesDock::_select(int p_index, bool p_scroll_table) {
	selected = p_index;
	for (Button *button : { remove_button, spot_end_button, split_button, merge_button }) {
		button->set_disabled(!_can_edit_segments() || selected < 0);
	}
	if (p_scroll_table) {
		DataTableGrid *grid = table_view->get_grid();
		updating_table = true;
		if (table.is_valid() && selected >= 0 && selected < table->get_row_count()) {
			grid->select_row(selected);
			grid->ensure_cell_visible(selected, 0);
		} else {
			grid->deselect_all();
		}
		updating_table = false;
	}
	_update_segment_panel();
	timeline->queue_redraw();
}

// Edits

void SubtitlesDock::_commit_segments(const String &p_action, const TypedArray<SubtitleSegment> &p_segments, int p_select) {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action, UndoRedo::MERGE_DISABLE, subtitle.ptr());
	undo_redo->add_do_property(subtitle.ptr(), "segments", p_segments);
	undo_redo->add_undo_property(subtitle.ptr(), "segments", subtitle->get_segments());
	selected = p_select;
	undo_redo->commit_action();
}

void SubtitlesDock::_commit_times(const String &p_action, int p_index, double p_start, double p_end, double p_old_start, double p_old_end) {
	const Ref<SubtitleSegment> segment = subtitle->get_segment(p_index);
	ERR_FAIL_COND(segment.is_null());
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action(p_action, UndoRedo::MERGE_DISABLE, subtitle.ptr());
	// Segments without a path count as built into the edited scene: keep the action in the history of the subtitle.
	undo_redo->force_fixed_history();
	undo_redo->add_do_method(segment.ptr(), "set_start_time", p_start);
	undo_redo->add_do_method(segment.ptr(), "set_end_time", p_end);
	undo_redo->add_undo_method(segment.ptr(), "set_start_time", p_old_start);
	undo_redo->add_undo_method(segment.ptr(), "set_end_time", p_old_end);
	// Marks the subtitle as edited, so Godot's Save writes it too.
	undo_redo->add_do_method(subtitle.ptr(), "emit_changed");
	undo_redo->add_undo_method(subtitle.ptr(), "emit_changed");
	undo_redo->commit_action();
}

void SubtitlesDock::_add_segment() {
	ERR_FAIL_COND(subtitle.is_null());
	if (!_can_edit_segments()) {
		return;
	}
	segment_panel->commit_pending();
	const double start = MAX(0.0, playhead - _get_offset());
	double end = start + NEW_DURATION;
	const double media_end = _get_media_length() - _get_offset();
	String message;
	if (_get_media_length() > 0.0) {
		// Not past the media: the time that remains if it is less than the usual length.
		if (media_end - start >= MIN_DURATION) {
			end = MIN(end, media_end);
		} else {
			// Nothing remains: the segment is added at the playhead anyway, and the problem list flags it.
			message = TTR("The playhead is at the end of the media: the new segment ends after it (see the problems).");
		}
	}
	status_note = message; // Shown by the update the commit queues, once.
	_commit_segments(TTR("Add Subtitle Segment"), SubtitleEditorHelper::get_segments_with_segment_at(subtitle, start, end), SubtitleEditorHelper::get_insert_index(subtitle, start));
}

void SubtitlesDock::_remove_segment() {
	_remove_segments(PackedInt32Array({ selected }));
}

void SubtitlesDock::_remove_segments(const PackedInt32Array &p_rows) {
	segment_panel->commit_pending(); // So undo brings the segments back as typed.
	if (!_can_edit_segments()) {
		return;
	}
	PackedInt32Array rows = p_rows;
	rows.sort();
	TypedArray<SubtitleSegment> segments = subtitle->get_segments();
	int first = -1;
	for (int idx = rows.size() - 1; idx >= 0; idx--) {
		if (rows[idx] >= 0 && rows[idx] < segments.size()) {
			segments.remove_at(rows[idx]);
			first = rows[idx];
		}
	}
	if (first >= 0) {
		_commit_segments(rows.size() > 1 ? TTR("Remove Subtitle Segments") : TTR("Remove Subtitle Segment"), segments, MIN(first, segments.size() - 1));
	}
}

void SubtitlesDock::_spot(bool p_end) {
	segment_panel->commit_pending();
	if (!_can_edit_segments()) {
		return;
	}
	const double time = MAX(0.0, playhead - _get_offset());
	if (selected < 0 || selected >= subtitle->get_segment_count()) {
		if (!p_end) {
			_add_segment(); // Spotting from scratch: a new segment starts at the playhead.
		}
		return;
	}
	const Ref<SubtitleSegment> segment = subtitle->get_segment(selected);
	ERR_FAIL_COND(segment.is_null());
	const double start = segment->get_start_time();
	const double end = segment->get_end_time();
	if (!p_end) {
		if (Math::is_equal_approx(time, start)) {
			status_label->set_text(vformat(TTR("The playhead is already at the start of segment #%d."), selected + 1));
			return;
		}
		_commit_times(TTR("Set Subtitle Segment Start"), selected, time, end > time ? end : time + NEW_DURATION, start, end);
		return;
	}
	if (Math::is_equal_approx(time, end)) {
		status_label->set_text(vformat(TTR("The playhead is already at the end of segment #%d."), selected + 1));
		return;
	}
	if (time <= start) {
		status_label->set_text(TTR("The playhead is before the start of the selected segment."));
		return;
	}
	_commit_times(TTR("Set Subtitle Segment End"), selected, start, time, start, end);
	// The next segment is the one to spot next.
	if (selected + 1 < subtitle->get_segment_count()) {
		_select(selected + 1);
	}
}

void SubtitlesDock::_save() {
	segment_panel->commit_pending();
	if (subtitle.is_null()) {
		return;
	}
	if (!subtitle->get_path().is_resource_file() && !new_subtitle_path.is_empty()) {
		// The first save of a line or cutscene subtitle: the sidecar file the game finds next to the media.
		EditorNode::get_singleton()->save_resource_in_path(subtitle, new_subtitle_path);
		if (subtitle->get_path().is_resource_file()) {
			new_subtitle_path = String();
			_queue_update();
		}
		return;
	}
	if (!subtitle->get_path().is_resource_file()) {
		status_label->set_text(TTR("This subtitle is built into another resource or scene: it is saved with it."));
		return;
	}
	EditorNode::get_singleton()->save_resource(subtitle);
}

// Timing tools: they run the Subtitle methods on a copy, which then replaces the segments as one undo action.

Ref<Subtitle> SubtitlesDock::_make_copy(int p_from, int p_to) const {
	// Segments in [p_from, p_to) are duplicated (the tool changes them), the others are shared.
	TypedArray<SubtitleSegment> segments = subtitle->get_segments();
	for (int i = MAX(0, p_from); i < MIN(p_to, int(segments.size())); i++) {
		const Ref<SubtitleSegment> segment = segments[i];
		if (segment.is_valid()) {
			segments[i] = segment->duplicate();
		}
	}
	Ref<Subtitle> copy;
	copy.instantiate();
	copy->set_segments(segments);
	return copy;
}

void SubtitlesDock::_split_segment() {
	segment_panel->commit_pending();
	if (!_can_edit_segments()) {
		return;
	}
	if (selected < 0 || selected >= subtitle->get_segment_count()) {
		status_label->set_text(TTR("Select the segment to split, then move the playhead to where it splits."));
		return;
	}
	const Ref<SubtitleSegment> segment = subtitle->get_segment(selected);
	const double time = playhead - _get_offset();
	if (segment.is_null() || time <= segment->get_start_time() || time >= segment->get_end_time()) {
		if (segment.is_valid() && (Math::is_equal_approx(time, segment->get_start_time()) || Math::is_equal_approx(time, segment->get_end_time()))) {
			status_label->set_text(vformat(TTR("The playhead is at the %s of segment #%d: move it inside the segment to split it."), Math::is_equal_approx(time, segment->get_start_time()) ? TTR("start") : TTR("end"), selected + 1));
		} else {
			status_label->set_text(TTR("The playhead must be inside the selected segment to split it."));
		}
		return;
	}
	const Ref<Subtitle> copy = _make_copy(selected, selected + 1);
	copy->split_segment(selected, time);
	// The second part is the one to edit next.
	_commit_segments(TTR("Split Subtitle Segment"), copy->get_segments(), selected + 1);
}

void SubtitlesDock::_merge_segments() {
	segment_panel->commit_pending();
	if (!_can_edit_segments()) {
		return;
	}
	if (selected < 0 || selected + 1 >= subtitle->get_segment_count() || subtitle->get_segment(selected).is_null()) {
		status_label->set_text(TTR("Select a segment that has a next segment to merge with."));
		return;
	}
	const Ref<Subtitle> copy = _make_copy(selected, selected + 1);
	copy->merge_segments(selected);
	_commit_segments(TTR("Merge Subtitle Segments"), copy->get_segments(), selected);
}

void SubtitlesDock::_popup_shift() {
	// Prefilled so that the selected segment starts at the playhead.
	double amount = 0.0;
	const Ref<SubtitleSegment> segment = selected >= 0 ? subtitle->get_segment(selected) : Ref<SubtitleSegment>();
	if (segment.is_valid()) {
		amount = playhead - _get_offset() - segment->get_start_time();
	}
	shift_edit->set_text((amount < 0.0 ? "-" : "") + SubtitleEditorHelper::format_short_time(Math::abs(amount)));
	shift_scope->set_item_disabled(SHIFT_SELECTED, segment.is_null());
	shift_scope->set_item_disabled(SHIFT_FROM_SELECTED, segment.is_null());
	if (segment.is_null()) {
		shift_scope->select(SHIFT_ALL);
	}
	shift_dialog->popup_centered();
	shift_edit->grab_focus();
	shift_edit->select_all();
}

void SubtitlesDock::_shift_confirmed() {
	double amount = 0.0;
	if (!parse_signed_time(shift_edit->get_text(), amount)) {
		status_label->set_text(TTR("Enter the shift as seconds (-1.5) or minutes:seconds (-0:01.500)."));
		return;
	}
	const int count = subtitle->get_segment_count();
	const int scope = shift_scope->get_selected_id();
	if (amount == 0.0 || count == 0 || (scope != SHIFT_ALL && (selected < 0 || selected >= count))) {
		return;
	}
	const int from = scope == SHIFT_ALL ? 0 : selected;
	const int to = scope == SHIFT_SELECTED ? selected + 1 : count;
	const Ref<Subtitle> copy = _make_copy(from, to);
	for (int i = from; i < to; i++) {
		const Ref<SubtitleSegment> segment = copy->get_segment(i);
		if (segment.is_valid()) {
			segment->set_start_time(segment->get_start_time() + amount);
			segment->set_end_time(segment->get_end_time() + amount);
		}
	}
	static const char *const actions[] = { TTRC("Shift Subtitle Times"), TTRC("Shift Subtitle Segment"), TTRC("Shift Subtitle Times from Segment") };
	_commit_segments(TTR(actions[scope]), copy->get_segments(), selected);
	_warn_negative_starts(copy);
}

void SubtitlesDock::_popup_sync() {
	const int count = subtitle->get_segment_count();
	if (count < 2) {
		status_label->set_text(TTR("Two-point sync needs at least two segments."));
		return;
	}
	// The selected segment goes to the playhead: as the first point, or as the second when it is the last segment.
	// The other point is the first or last segment where it is now.
	const bool has_selection = selected >= 0 && selected < count;
	const int indices[2] = { has_selection && selected < count - 1 ? selected : 0, has_selection && selected == count - 1 ? selected : count - 1 };
	for (int point = 0; point < 2; point++) {
		sync_segments[point]->set_max(count);
		sync_segments[point]->set_value(indices[point] + 1);
		const Ref<SubtitleSegment> segment = subtitle->get_segment(indices[point]);
		const double target = has_selection && indices[point] == selected ? playhead : (segment.is_valid() ? segment->get_start_time() + _get_offset() : 0.0);
		sync_targets[point]->set_text(SubtitleEditorHelper::format_short_time(target));
	}
	_update_sync_preview();
	sync_dialog->popup_centered();
	sync_targets[0]->grab_focus();
}

void SubtitlesDock::_sync_confirmed() {
	double times[2] = {};
	double targets[2] = {};
	for (int point = 0; point < 2; point++) {
		const int index = int(sync_segments[point]->get_value()) - 1;
		const Ref<SubtitleSegment> segment = index >= 0 && index < subtitle->get_segment_count() ? subtitle->get_segment(index) : Ref<SubtitleSegment>();
		if (segment.is_null() || !SubtitleEditorHelper::parse_short_time(sync_targets[point]->get_text(), targets[point])) {
			status_label->set_text(TTR("Pick two segments and enter the times at which they should start."));
			return;
		}
		times[point] = segment->get_start_time();
		targets[point] -= _get_offset();
	}
	// The checks of Subtitle.sync_times(), as a message instead of an error.
	if (times[0] == times[1] || (targets[1] - targets[0]) / (times[1] - times[0]) <= 0.0) {
		status_label->set_text(TTR("The two segments must start at different times, and their new times must keep their order."));
		return;
	}
	const Ref<Subtitle> copy = _make_copy(0, subtitle->get_segment_count());
	copy->sync_times(times[0], targets[0], times[1], targets[1]);
	_commit_segments(TTR("Sync Subtitle Times"), copy->get_segments(), selected);
	_warn_negative_starts(copy);
}

void SubtitlesDock::_update_sync_preview() {
	if (subtitle.is_null()) {
		return;
	}
	// The current start next to each segment, and what the sync does as a stretch factor and a shift.
	double times[2] = {};
	double targets[2] = {};
	bool valid = true;
	for (int point = 0; point < 2; point++) {
		const int index = int(sync_segments[point]->get_value()) - 1;
		const Ref<SubtitleSegment> segment = index >= 0 && index < subtitle->get_segment_count() ? subtitle->get_segment(index) : Ref<SubtitleSegment>();
		sync_current[point]->set_text(segment.is_valid() ? vformat(TTR("(now %s)"), SubtitleEditorHelper::format_short_time(segment->get_start_time() + _get_offset())) : String());
		valid = valid && segment.is_valid() && SubtitleEditorHelper::parse_short_time(sync_targets[point]->get_text(), targets[point]);
		times[point] = segment.is_valid() ? segment->get_start_time() + _get_offset() : 0.0;
	}
	const double scale = valid && times[1] != times[0] ? (targets[1] - targets[0]) / (times[1] - times[0]) : 0.0;
	if (!(scale > 0.0)) {
		sync_factor_label->set_text(TTR("Pick two segments with different starts, and targets in the same order."));
		return;
	}
	const double shift = targets[0] - times[0];
	sync_factor_label->set_text(vformat(TTR("Stretch: %s %%, first segment moves %s%s."), String::num(scale * 100.0, 3), shift < 0.0 ? "-" : "+", SubtitleEditorHelper::format_short_time(Math::abs(shift))));
}

void SubtitlesDock::_warn_negative_starts(const Ref<Subtitle> &p_copy) {
	int count = 0;
	for (const Ref<SubtitleSegment> &segment : p_copy->get_segment_list()) {
		if (segment.is_valid() && segment->get_start_time() < 0.0) {
			count++;
		}
	}
	if (count > 0) {
		EditorToaster::get_singleton()->popup_str(vformat(TTRN("%d subtitle segment now starts before 0:00: it is listed under the problems of the Subtitles dock.", "%d subtitle segments now start before 0:00: they are listed under the problems of the Subtitles dock.", count), count), EditorToaster::SEVERITY_WARNING);
	}
}

void SubtitlesDock::_timing_menu_id_pressed(int p_id) {
	segment_panel->commit_pending();
	if (!_can_edit_segments()) {
		return;
	}
	switch (p_id) {
		case TIMING_SHIFT: {
			_popup_shift();
		} break;
		case TIMING_SYNC: {
			_popup_sync();
		} break;
		case TIMING_SPLIT: {
			_split_segment();
		} break;
		case TIMING_MERGE: {
			_merge_segments();
		} break;
		case TIMING_ADD: {
			_add_segment();
		} break;
		case TIMING_REMOVE: {
			_remove_segment();
		} break;
		case TIMING_SET_START: {
			_spot(false);
		} break;
		case TIMING_SET_END: {
			_spot(true);
		} break;
		case TIMING_INSPECT: {
			const Ref<SubtitleSegment> segment = selected >= 0 ? subtitle->get_segment(selected) : Ref<SubtitleSegment>();
			if (segment.is_valid()) {
				EditorInterface::get_singleton()->edit_resource(segment);
			}
		} break;
		case TIMING_PICK_SPEAKER: {
			_pick_speaker();
		} break;
		case TIMING_SNAP: {
			snap = !snap;
			PopupMenu *popup = timing_menu->get_popup();
			popup->set_item_checked(popup->get_item_index(TIMING_SNAP), snap);
			EditorSettings::get_singleton()->set_project_metadata("subtitles_dock", "snap", snap);
		} break;
	}
}

// Snapping

void SubtitlesDock::_update_levels() {
	if (stream.is_null() || stream->get_length() <= 0.0) {
		levels.clear();
		levels_stream = ObjectID();
		levels_ready = false;
		return;
	}
	// Read from the timeline waveform's data: the stream is decoded once for both.
	timeline_waveform->set_stream(stream);
	const Ref<AudioWaveformData> waveform_data = timeline_waveform->get_data();
	if (waveform_data.is_null() || (levels_stream == stream->get_instance_id() && levels_ready)) {
		return;
	}
	// The data is generated in the background and grows: rebuilt until it is complete.
	levels_stream = stream->get_instance_id();
	levels_ready = waveform_data->is_ready();
	levels.resize(MAX(0, int(Math::ceil(waveform_data->get_length() / LEVEL_WINDOW))));
	float peak = 0.0f;
	for (int i = 0; i < levels.size(); i++) {
		const float from = float(i * LEVEL_WINDOW);
		const float to = float((i + 1) * LEVEL_WINDOW);
		const float level = MAX(Math::abs(waveform_data->get_max(from, to)), Math::abs(waveform_data->get_min(from, to)));
		levels.write[i] = level;
		peak = MAX(peak, level);
	}
	// Speech is far louder than the room tone between lines: a tenth of the loudest moment separates them.
	level_threshold = peak * 0.1f;
}

double SubtitlesDock::_snap(double p_time, bool p_onset, double p_radius, int p_exclude) {
	if (!snap || subtitle.is_null()) {
		return p_time;
	}
	double best = p_time;
	double best_distance = p_radius;
	// Edges of the other segments, so segments can follow each other without a gap.
	for (int i = 0; i < subtitle->get_segment_count(); i++) {
		const Ref<SubtitleSegment> segment = subtitle->get_segment(i);
		if (i == p_exclude || segment.is_null()) {
			continue;
		}
		for (const double edge : { segment->get_start_time(), segment->get_end_time() }) {
			if (Math::abs(edge - p_time) <= best_distance) {
				best = edge;
				best_distance = Math::abs(edge - p_time);
			}
		}
	}
	// Where speech starts or stops in the waveform (in stream time); the table is updated when a drag starts.
	const double offset = _get_offset();
	double silence_edge = 0.0;
	if (!levels.is_empty() && find_silence_edge(levels, LEVEL_WINDOW, p_time + offset, p_radius, p_onset, level_threshold, silence_edge) && Math::abs(silence_edge - offset - p_time) < best_distance) {
		best = silence_edge - offset;
	}
	return best;
}

// Playback

void SubtitlesDock::_play_pause() {
	if (subtitle.is_null() || (!playing && !is_play_enabled())) {
		return;
	}
	playing = !playing;
	if (playing) {
		if (playhead >= _get_length()) {
			playhead = 0.0;
		}
		if (stream.is_valid()) {
			player->play(playhead);
		} else if (video.is_valid()) {
			_seek_video();
			video_player->set_paused(false);
		} else if (tts_line && !tts_text.is_empty() && TTSServer::get_singleton() && TTSServer::get_singleton()->is_available()) {
			// Speech cannot seek: the line is spoken from the start, under the speaker id like FlowGraphPlayer does.
			// The clock only shows the estimate: the end of the utterance ends Play (_tts_utterance_finished()).
			playhead = 0.0;
			tts_utterance = TTSServer::get_singleton()->speak_with_persona(tts_text, tts_persona);
		}
	} else {
		player->stop();
		tts_utterance = -1;
		if (tts_line && TTSServer::get_singleton()) {
			TTSServer::get_singleton()->stop();
		}
		if (video.is_valid()) {
			video_player->set_paused(true);
		}
	}
	play_button->set_button_icon(get_editor_theme_icon(playing ? SNAME("Pause") : SNAME("MainPlay")));
	set_process(playing);
}

void SubtitlesDock::_seek(double p_time) {
	playhead = CLAMP(p_time, 0.0, _get_length());
	if (playing && stream.is_valid()) {
		player->seek(playhead);
	}
	if (video.is_valid()) {
		_seek_video();
	}
	_update_time_label();
	_update_video_text();
	timeline->queue_redraw();
}

void SubtitlesDock::_seek_video() {
	// A paused, playing video draws the frame it seeks to; a stopped one (after its end) draws nothing.
	if (!video_player->is_inside_tree()) {
		return; // The dock is closed: done when it opens.
	}
	// A Theora seek decodes from the previous keyframe: while scrubbing, at most one per VIDEO_SCRUB_MSEC, the last
	// position follows on release.
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (drag_mode == DRAG_SEEK && now - last_video_seek_msec < VIDEO_SCRUB_MSEC) {
		video_seek_pending = true;
		return;
	}
	video_seek_pending = false;
	last_video_seek_msec = now;
	if (!video_player->is_playing()) {
		video_player->play();
		video_player->set_paused(!playing);
	}
	video_player->set_stream_position(playhead);
}

void SubtitlesDock::_player_finished() {
	if (playing) {
		playhead = _get_length();
		_play_pause();
		_update_time_label();
		timeline->queue_redraw();
	}
}

void SubtitlesDock::_tts_utterance_finished(int64_t p_id) {
	if (playing && p_id == tts_utterance) {
		tts_utterance = -1;
		_player_finished();
	}
}

void SubtitlesDock::_set_stream(const Ref<Resource> &p_stream) {
	if (playing) {
		_play_pause();
	}
	stream = p_stream;
	video = p_stream;
	player->set_stream(stream);
	video_player->set_stream(video);
	stream_picker->set_edited_resource(p_stream);
	playhead = MIN(playhead, _get_length());
	if (video.is_valid()) {
		_seek_video(); // Paused at the playhead: shows its frame while spotting.
	}
	_queue_update();
}

void SubtitlesDock::_stream_picked(const Ref<Resource> &p_stream) {
	_set_stream(p_stream);
}

void SubtitlesDock::_mute_toggled(bool p_muted) {
	video_player->set_volume(p_muted ? 0.0f : 1.0f);
}

// Timeline

void SubtitlesDock::_timeline_back_draw() {
	const Size2 size = timeline_back->get_size();
	const real_t lane_top = size.height - _get_lane_height();
	timeline_back->draw_rect(Rect2(Point2(), size), get_theme_color(SNAME("dark_color_2"), EditorStringName(Editor)));
	timeline_back->draw_rect(Rect2(0, lane_top, size.width, _get_lane_height()), get_theme_color(SNAME("dark_color_1"), EditorStringName(Editor)));
	const real_t end_x = _time_to_x(_get_length());
	if (end_x < size.width) {
		timeline_back->draw_rect(Rect2(end_x, 0, size.width - end_x, size.height), get_theme_color(SNAME("dark_color_3"), EditorStringName(Editor)));
	}
}

// The waveform between ruler and segment lane is an AudioWaveform (#755) showing the visible part of the stream.
void SubtitlesDock::_update_timeline_waveform(real_t p_ruler, real_t p_lane_top, real_t p_end_x) {
	const real_t left = MAX(real_t(0), _time_to_x(0));
	const real_t right = MIN(timeline->get_size().width, p_end_x);
	const bool show_range = stream.is_valid() && stream->get_length() > 0.0 && right > left;
	timeline_waveform->set_visible(show_range);
	timeline_back->queue_redraw();
	if (!show_range) {
		return;
	}
	timeline_waveform->set_stream(stream);
	timeline_waveform->set_start_time(float(_x_to_time(left)));
	timeline_waveform->set_end_time(float(_x_to_time(right)));
	timeline_waveform->set_position(Point2(left, p_ruler));
	timeline_waveform->set_size(Size2(right - left, MAX(real_t(1), p_lane_top - p_ruler)));
}

void SubtitlesDock::_timeline_draw() {
	const Size2 size = timeline->get_size();
	const Ref<Font> font = get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = int(get_theme_font_size(SceneStringName(font_size), SNAME("Label")) * 0.85);
	const Color font_color = get_theme_color(SceneStringName(font_color), SNAME("Label"));
	const Color accent_color = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const Color warning_color = get_theme_color(SNAME("warning_color"), EditorStringName(Editor));
	const real_t ruler = _get_ruler_height();
	const real_t lane_top = size.height - _get_lane_height();
	_update_timeline_waveform(ruler, lane_top, _time_to_x(_get_length()));

	// Ruler: a step that keeps labels apart.
	static const double steps[] = { 0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1800, 3600, 7200, 21600 };
	double step = steps[std_size(steps) - 1];
	for (double candidate : steps) {
		if (candidate * pixels_per_second >= 80 * EDSCALE) {
			step = candidate;
			break;
		}
	}
	const Color tick_color = font_color * Color(1, 1, 1, 0.35);
	for (double t = Math::floor(view_start / step) * step; t <= _x_to_time(size.width); t += step) {
		const real_t x = _time_to_x(t);
		timeline->draw_line(Point2(x, 0), Point2(x, ruler), tick_color, Math::round(EDSCALE));
		timeline->draw_string(font, Point2(x + 3 * EDSCALE, ruler - 4 * EDSCALE), SubtitleEditorHelper::format_short_time(t), HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, font_color * Color(1, 1, 1, 0.7));
	}

	// Segments: sorted by start, so stop after the first one past the right edge.
	if (subtitle.is_valid()) {
		const real_t padding = 4 * EDSCALE;
		for (int i = 0; i < subtitle->get_segment_count(); i++) {
			const Rect2 rect = _get_segment_rect(i);
			if (rect.position.x > size.width) {
				break;
			}
			if (rect.size.width <= 0 || rect.get_end().x < 0) {
				continue;
			}
			const bool is_selected = i == selected;
			const Color base = problems.has(i) ? warning_color : accent_color;
			timeline->draw_rect(rect, base * Color(1, 1, 1, is_selected ? 0.55 : 0.25));
			timeline->draw_rect(rect, is_selected ? font_color : base, false, Math::round(EDSCALE * (is_selected ? 2 : 1)));
			const Ref<SubtitleSegment> segment = subtitle->get_segment(i);
			const real_t text_width = rect.size.width - padding * 2;
			if (segment.is_valid() && text_width > 8 * EDSCALE) {
				const Point2 text_pos = rect.position + Point2(padding, (rect.size.height + font->get_ascent(font_size) - font->get_descent(font_size)) * 0.5);
				timeline->draw_string(font, text_pos, SubtitleEditorHelper::get_row_text(subtitle, segment), HORIZONTAL_ALIGNMENT_LEFT, text_width, font_size, font_color);
			}
		}
	}

	// Where a dragged edge snapped to.
	if (snap_line_visible) {
		const real_t snap_x = Math::round(_time_to_x(snap_line_time + _get_offset()));
		timeline->draw_dashed_line(Point2(snap_x, 0), Point2(snap_x, size.height), get_theme_color(SNAME("success_color"), EditorStringName(Editor)), Math::round(2 * EDSCALE), 4 * EDSCALE);
	}

	// Playhead.
	const real_t playhead_x = Math::round(_time_to_x(playhead));
	timeline->draw_line(Point2(playhead_x, 0), Point2(playhead_x, size.height), accent_color, Math::round(2 * EDSCALE));
	const Ref<Texture2D> indicator = get_editor_theme_icon(SNAME("TimelineIndicator"));
	timeline->draw_texture(indicator, Point2(playhead_x - indicator->get_width() * 0.5, 0), accent_color);
}

void SubtitlesDock::_cancel_drag() {
	const DragMode mode = drag_mode;
	drag_mode = DRAG_NONE;
	snap_line_visible = false;
	timeline->queue_redraw();
	const Ref<SubtitleSegment> segment = subtitle.is_valid() && selected >= 0 ? subtitle->get_segment(selected) : Ref<SubtitleSegment>();
	if (mode >= DRAG_MOVE && segment.is_valid()) {
		segment->set_start_time(drag_old_start);
		segment->set_end_time(drag_old_end);
	}
}

void SubtitlesDock::_timeline_gui_input(const Ref<InputEvent> &p_event) {
	if (subtitle.is_null()) {
		return;
	}
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && key->get_keycode() == Key::ESCAPE && drag_mode != DRAG_NONE) {
		_cancel_drag();
		timeline->accept_event();
		return;
	}
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed() && (mb->get_button_index() == MouseButton::WHEEL_UP || mb->get_button_index() == MouseButton::WHEEL_DOWN)) {
		const bool up = mb->get_button_index() == MouseButton::WHEEL_UP;
		if (mb->is_command_or_control_pressed()) {
			_set_zoom(pixels_per_second * (up ? 1.25 : 0.8), mb->get_position().x); // Around the mouse.
		} else {
			// The wheel, also with Shift, scrolls the time.
			view_start += (up ? -0.1 : 0.1) * timeline->get_size().width / pixels_per_second;
			_update_scroll();
			timeline->queue_redraw();
		}
		timeline->accept_event();
		return;
	}
	if (mb.is_valid() && mb->is_pressed() && (mb->get_button_index() == MouseButton::WHEEL_LEFT || mb->get_button_index() == MouseButton::WHEEL_RIGHT)) {
		view_start += (mb->get_button_index() == MouseButton::WHEEL_LEFT ? -0.1 : 0.1) * timeline->get_size().width / pixels_per_second;
		_update_scroll();
		timeline->queue_redraw();
		timeline->accept_event();
		return;
	}
	const Ref<InputEventPanGesture> pan = p_event;
	if (pan.is_valid()) {
		// Touchpads: two fingers scroll the time.
		view_start += pan->get_delta().x * 0.02 * timeline->get_size().width / pixels_per_second;
		_update_scroll();
		timeline->queue_redraw();
		timeline->accept_event();
		return;
	}
	const Ref<InputEventMagnifyGesture> magnify = p_event;
	if (magnify.is_valid()) {
		_set_zoom(pixels_per_second * magnify->get_factor(), magnify->get_position().x);
		timeline->accept_event();
		return;
	}
	if (mb.is_valid() && mb->get_button_index() == MouseButton::LEFT) {
		if (mb->is_pressed()) {
			timeline->grab_focus();
			DragMode mode;
			const int index = _get_segment_at(mb->get_position(), mode);
			if (mode >= DRAG_MOVE && !_can_edit_segments()) {
				mode = DRAG_SEEK; // Nothing to time against: the segments stay where they are.
			}
			drag_mode = mode;
			drag_from_time = _x_to_time(mb->get_position().x);
			if (index >= 0) {
				_select(index);
				const Ref<SubtitleSegment> segment = subtitle->get_segment(index);
				drag_old_start = segment->get_start_time();
				drag_old_end = segment->get_end_time();
				if (snap && mode >= DRAG_MOVE) {
					_update_levels(); // Once per drag, not per mouse move.
				}
				if (mb->is_double_click()) {
					drag_mode = DRAG_NONE;
					EditorInterface::get_singleton()->edit_resource(segment);
				}
			} else {
				_seek(drag_from_time);
			}
		} else if (drag_mode != DRAG_NONE) {
			const DragMode mode = drag_mode;
			drag_mode = DRAG_NONE;
			snap_line_visible = false;
			timeline->queue_redraw();
			if (mode == DRAG_SEEK && video_seek_pending && video.is_valid()) {
				_seek_video(); // The last scrub position.
			}
			const Ref<SubtitleSegment> segment = selected >= 0 ? subtitle->get_segment(selected) : Ref<SubtitleSegment>();
			if (mode >= DRAG_MOVE && segment.is_valid()) {
				const double start = segment->get_start_time();
				const double end = segment->get_end_time();
				if (start != drag_old_start || end != drag_old_end) {
					static const char *const actions[] = { "", "", TTRC("Move Subtitle Segment"), TTRC("Trim Subtitle Segment Start"), TTRC("Trim Subtitle Segment End") };
					_commit_times(TTR(actions[mode]), selected, start, end, drag_old_start, drag_old_end);
				}
			}
		}
		timeline->accept_event();
		return;
	}

	const Ref<InputEventMouseMotion> mm = p_event;
	if (mm.is_null()) {
		return;
	}
	if (drag_mode == DRAG_NONE) {
		DragMode mode;
		_get_segment_at(mm->get_position(), mode);
		timeline->set_default_cursor_shape(mode == DRAG_START || mode == DRAG_END ? CURSOR_HSIZE : (mode == DRAG_MOVE ? CURSOR_MOVE : CURSOR_ARROW));
		return;
	}
	const double time = _x_to_time(mm->get_position().x);
	if (drag_mode == DRAG_SEEK) {
		_seek(time);
		return;
	}
	const Ref<SubtitleSegment> segment = selected >= 0 ? subtitle->get_segment(selected) : Ref<SubtitleSegment>();
	if (segment.is_null()) {
		return;
	}
	// Times in segment time, snapped to milliseconds like the subtitle formats, kept within the stream.
	const double length = _get_length() - _get_offset();
	double delta = Math::round((time - drag_from_time) * 1000.0) / 1000.0;
	const double radius = mm->is_shift_pressed() ? 0.0 : DRAG_SNAP_RADIUS * EDSCALE / pixels_per_second;
	snap_line_visible = false;
	switch (drag_mode) {
		case DRAG_MOVE: {
			// The edge nearer to a snap target wins.
			const double start_snap = _snap(drag_old_start + delta, true, radius, selected) - (drag_old_start + delta);
			const double end_snap = _snap(drag_old_end + delta, false, radius, selected) - (drag_old_end + delta);
			const bool use_end = start_snap == 0.0 || (end_snap != 0.0 && Math::abs(end_snap) < Math::abs(start_snap));
			const double adjust = use_end ? end_snap : start_snap;
			delta = CLAMP(delta + adjust, -drag_old_start, MAX(0.0, length - drag_old_end));
			segment->set_start_time(drag_old_start + delta);
			segment->set_end_time(drag_old_end + delta);
			snap_line_visible = adjust != 0.0;
			snap_line_time = use_end ? drag_old_end + delta : drag_old_start + delta;
		} break;
		case DRAG_START: {
			const double new_start = _snap(drag_old_start + delta, true, radius, selected);
			segment->set_start_time(MAX(0.0, MIN(new_start, drag_old_end - MIN_DURATION)));
			snap_line_visible = new_start != drag_old_start + delta;
			snap_line_time = segment->get_start_time();
		} break;
		case DRAG_END: {
			const double new_end = _snap(drag_old_end + delta, false, radius, selected);
			segment->set_end_time(MIN(MAX(new_end, drag_old_start + MIN_DURATION), MAX(length, drag_old_end)));
			snap_line_visible = new_end != drag_old_end + delta;
			snap_line_time = segment->get_end_time();
		} break;
		default:
			break;
	}
}

void SubtitlesDock::_scroll_changed(double p_value) {
	view_start = p_value;
	timeline->queue_redraw();
}

// Table

void SubtitlesDock::_table_selection_changed() {
	if (updating_table) {
		return;
	}
	const PackedInt32Array rows = table_view->get_grid()->get_selected_rows();
	if (rows.is_empty()) {
		return;
	}
	_select(rows[0], false);
	// While playing, a click to edit a cell must not move the playhead.
	if (!playing) {
		_jump_to(selected);
	}
}

void SubtitlesDock::_table_cell_clicked(int p_row, int p_column, const Vector2 &p_position, int p_button) {
	if (p_button != int(MouseButton::RIGHT) || subtitle.is_null()) {
		return;
	}
	table_view->get_grid()->select_row(p_row);
	const int count = subtitle->get_segment_count();
	const bool can_edit = _can_edit_segments();
	for (int id : { TIMING_REMOVE, TIMING_SET_START, TIMING_SET_END, TIMING_SPLIT, TIMING_PICK_SPEAKER }) {
		context_menu->set_item_disabled(context_menu->get_item_index(id), !can_edit || selected < 0 || selected >= count);
	}
	context_menu->set_item_disabled(context_menu->get_item_index(TIMING_INSPECT), selected < 0 || selected >= count);
	for (int id : { TIMING_ADD, TIMING_SHIFT }) {
		context_menu->set_item_disabled(context_menu->get_item_index(id), !can_edit);
	}
	context_menu->set_item_disabled(context_menu->get_item_index(TIMING_MERGE), !can_edit || selected < 0 || selected + 1 >= count);
	context_menu->set_position(table_view->get_grid()->get_screen_position() + p_position);
	context_menu->reset_size();
	context_menu->popup();
}

void SubtitlesDock::_pick_speaker() {
	const Ref<SubtitleSegment> segment = subtitle.is_valid() && selected >= 0 ? subtitle->get_segment(selected) : Ref<SubtitleSegment>();
	if (segment.is_null()) {
		return;
	}
	if (speaker_picker == nullptr) {
		speaker_picker = memnew(EditorSpeakerPicker);
		speaker_picker->connect(SNAME("speaker_picked"), callable_mp(this, &SubtitlesDock::_speaker_picked));
		add_child(speaker_picker);
	}
	speaker_picker->popup_picker(segment->get_speaker());
}

void SubtitlesDock::_speaker_picked(const StringName &p_id) {
	const Ref<SubtitleSegment> segment = subtitle.is_valid() && selected >= 0 ? subtitle->get_segment(selected) : Ref<SubtitleSegment>();
	if (segment.is_valid()) {
		SubtitleSegmentPanel::commit_segment_property(subtitle, segment, SNAME("speaker"), p_id, TTR("Set Subtitle Segment Speaker"));
	}
}

// The grid only reports edits (commit_edits is off): they become undo steps of the subtitle, and the row is
// written again from the segment, which also puts back a value that was refused.
void SubtitlesDock::_table_cell_edited(int p_row, int p_column, const Variant &p_value) {
	if (subtitle.is_null() || table.is_null()) {
		return;
	}
	const Ref<SubtitleSegment> segment = subtitle->get_segment(p_row);
	ERR_FAIL_COND(segment.is_null());
	segment_panel->commit_pending();
	const StringName column = table->get_column_name(p_column);
	changed_rows.insert(p_row);
	_queue_update();
	if (column == SNAME("start_time") || column == SNAME("end_time")) {
		const double time = MAX(0.0, double(p_value));
		const double start = segment->get_start_time();
		const double end = segment->get_end_time();
		if (column == SNAME("start_time")) {
			_commit_times(TTR("Set Subtitle Segment Start"), p_row, time, end > time ? end : time + NEW_DURATION, start, end);
		} else if (time > start) {
			_commit_times(TTR("Set Subtitle Segment End"), p_row, start, time, start, end);
		} else {
			table_view->set_status_message(TTR("The end of a segment must be after its start."));
		}
		return;
	}
	Variant value = p_value;
	if (column == SNAME("speaker") || column == SNAME("translation_context")) {
		value = StringName(String(p_value).strip_edges());
	}
	SubtitleSegmentPanel::commit_segment_property(subtitle, segment, column, value, TTR("Edit Subtitle Segment"));
}

void SubtitlesDock::_table_row_add_requested(int p_row) {
	_add_segment();
}

void SubtitlesDock::_table_rows_removal_requested(const PackedInt32Array &p_rows) {
	_remove_segments(p_rows);
}

// A paste is one undo step: every changed property of every pasted cell is in one action.
void SubtitlesDock::_table_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values) {
	if (subtitle.is_null() || table.is_null()) {
		return;
	}
	segment_panel->commit_pending();
	HashMap<int, Dictionary> changes; // Row -> property -> new value.
	for (int idx = 0; idx < p_rows.size(); idx++) {
		const Ref<SubtitleSegment> segment = subtitle->get_segment(p_rows[idx]);
		if (segment.is_null()) {
			continue;
		}
		if (!changes.has(p_rows[idx])) {
			changes.insert(p_rows[idx], Dictionary());
		}
		Dictionary &properties = changes[p_rows[idx]];
		const StringName column = table->get_column_name(p_columns[idx]);
		if (column == SNAME("start_time") || column == SNAME("end_time")) {
			const double time = MAX(0.0, double(p_values[idx]));
			const double start = properties.has("start_time") ? double(properties["start_time"]) : segment->get_start_time();
			const double end = properties.has("end_time") ? double(properties["end_time"]) : segment->get_end_time();
			if (column == SNAME("start_time")) {
				properties["start_time"] = time;
				properties["end_time"] = end > time ? end : time + NEW_DURATION;
			} else if (time > start) {
				properties["end_time"] = time;
			}
		} else if (column == SNAME("speaker") || column == SNAME("translation_context")) {
			properties[column] = StringName(String(p_values[idx]).strip_edges());
		} else {
			properties[column] = p_values[idx];
		}
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	bool created = false;
	for (const KeyValue<int, Dictionary> &change : changes) {
		const Ref<SubtitleSegment> segment = subtitle->get_segment(change.key);
		for (const KeyValue<Variant, Variant> &property : change.value) {
			if (segment->get(StringName(property.key)) == property.value) {
				continue;
			}
			if (!created) {
				undo_redo->create_action(TTR("Paste Subtitle Segment Cells"), UndoRedo::MERGE_DISABLE, subtitle.ptr());
				undo_redo->force_fixed_history();
				created = true;
			}
			undo_redo->add_do_property(segment.ptr(), StringName(property.key), property.value);
			undo_redo->add_undo_property(segment.ptr(), StringName(property.key), segment->get(StringName(property.key)));
		}
		changed_rows.insert(change.key);
	}
	_queue_update();
	if (created) {
		undo_redo->add_do_method(subtitle.ptr(), "emit_changed");
		undo_redo->add_undo_method(subtitle.ptr(), "emit_changed");
		undo_redo->commit_action();
	}
}

void SubtitlesDock::_undo_requested() {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const int history = _get_history_id();
	int undo_steps = 0;
	int redo_steps = 0;
	_get_history_steps(undo_steps, redo_steps);
	if (history != int(EditorUndoRedoManager::INVALID_HISTORY) && undo_steps > 0) {
		undo_redo->undo_history(history);
	}
}

void SubtitlesDock::_redo_requested() {
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	const int history = _get_history_id();
	int undo_steps = 0;
	int redo_steps = 0;
	_get_history_steps(undo_steps, redo_steps);
	if (history != int(EditorUndoRedoManager::INVALID_HISTORY) && redo_steps > 0) {
		undo_redo->redo_history(history);
	}
}

void SubtitlesDock::_file_removed(const String &p_file) {
	if (subtitle.is_valid() && subtitle->get_path() == p_file) {
		// Save would write the deleted file again.
		edit(Ref<Resource>());
		close();
	}
}

void SubtitlesDock::_resources_reloaded(const Vector<String> &p_files) {
	if (subtitle.is_null() || !p_files.has(subtitle->get_path())) {
		return;
	}
	// EditorNode has reloaded the resource in place by now (its segments are new): show them, keep the view.
	_cancel_drag();
	const bool had_changes = subtitle->is_edited();
	// The reload becomes an undo step back to the segments shown before: the older steps of the history (which
	// refer to those segments) stay valid, and unsaved edits can be brought back.
	if (shown_segments != subtitle->get_segment_list()) {
		TypedArray<SubtitleSegment> old_segments;
		for (const Ref<SubtitleSegment> &segment : shown_segments) {
			old_segments.push_back(segment);
		}
		EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
		undo_redo->create_action(TTR("Reload Subtitle from Disk"), UndoRedo::MERGE_DISABLE, subtitle.ptr());
		undo_redo->add_do_property(subtitle.ptr(), "segments", subtitle->get_segments());
		undo_redo->add_undo_property(subtitle.ptr(), "segments", old_segments);
		undo_redo->commit_action();
	}
	subtitle->set_edited(false); // The resource matches the file again.
	_update();
	// Deferred: the update queued by the reload itself runs first and would replace the message.
	callable_mp(status_label, &Label::set_text).call_deferred(TTR("The file changed on disk and was reloaded. Undo brings back the segments from before."));
	if (had_changes) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("%s changed on disk and was reloaded, replacing the unsaved changes in the Subtitles dock. Undo brings them back."), subtitle->get_path().get_file()), EditorToaster::SEVERITY_WARNING);
	}
}

void SubtitlesDock::_inspector_object_changed() {
	Object *object = InspectorDock::get_inspector_singleton()->get_edited_object();
	if ((!is_timing_source(object) && get_line_subtitle_path(object).is_empty()) || object == source.ptr()) {
		return;
	}
	edit(Ref<Resource>(Object::cast_to<Resource>(object)));
	// The FlowGraph dock usually shares the bottom panel: open the tab next to it instead of hiding the graph that
	// is being clicked in. Shown at once when the slot shows nothing else, or when the dock floats or sits elsewhere.
	EditorDockManager::get_singleton()->open_dock(this, false);
	const TabContainer *slot = Object::cast_to<TabContainer>(get_parent());
	const Control *current = slot != nullptr ? slot->get_current_tab_control() : nullptr;
	if (current == nullptr || current == this || !current->is_visible_in_tree()) {
		make_visible();
	}
}

// Shortcuts

void SubtitlesDock::input(const Ref<InputEvent> &p_event) {
	// Before the focused control: the table and the buttons would take Space and Delete themselves.
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || subtitle.is_null() || !is_visible_in_tree() || drag_mode != DRAG_NONE) {
		return;
	}
	const Control *focus = get_viewport()->gui_get_focus_owner();
	if (focus == nullptr || !is_ancestor_of(focus) || Object::cast_to<LineEdit>(focus) || Object::cast_to<TextEdit>(focus) || table_view->get_grid()->is_editing()) {
		return;
	}
	if (ED_IS_SHORTCUT("subtitles_dock/play_pause", p_event)) {
		_play_pause();
	} else if (ED_IS_SHORTCUT("subtitles_dock/spot_start", p_event)) {
		_spot(false);
	} else if (ED_IS_SHORTCUT("subtitles_dock/spot_end", p_event)) {
		_spot(true);
	} else if (ED_IS_SHORTCUT("subtitles_dock/back", p_event)) {
		_seek(playhead - 1.0);
	} else if (ED_IS_SHORTCUT("subtitles_dock/forward", p_event)) {
		_seek(playhead + 1.0);
	} else if (ED_IS_SHORTCUT("subtitles_dock/add_segment", p_event)) {
		_add_segment();
	} else if (ED_IS_SHORTCUT("subtitles_dock/remove_segment", p_event)) {
		_remove_segment();
	} else if (ED_IS_SHORTCUT("subtitles_dock/split_segment", p_event)) {
		_split_segment();
	} else if (ED_IS_SHORTCUT("subtitles_dock/merge_segments", p_event)) {
		_merge_segments();
	} else {
		return;
	}
	get_viewport()->set_input_as_handled();
}

void SubtitlesDock::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			EditorUndoRedoManager::get_singleton()->connect(SNAME("history_changed"), callable_mp(this, &SubtitlesDock::_update_file_label));
			EditorUndoRedoManager::get_singleton()->connect(SNAME("history_changed"), callable_mp(this, &SubtitlesDock::_update_history_buttons));
			EditorNode::get_singleton()->connect(SNAME("resource_saved"), callable_mp(this, &SubtitlesDock::_update_file_label).unbind(1));
			if (FileSystemDock::get_singleton()) {
				FileSystemDock::get_singleton()->connect(SNAME("file_removed"), callable_mp(this, &SubtitlesDock::_file_removed));
				// A moved subtitle keeps its resource with the new path: only the label changes.
				FileSystemDock::get_singleton()->connect(SNAME("files_moved"), callable_mp(this, &SubtitlesDock::_queue_update).unbind(2));
			}
			// Connected after EditorNode, which reloads changed resources in place first.
			EditorFileSystem::get_singleton()->connect(SNAME("resources_reload"), callable_mp(this, &SubtitlesDock::_resources_reloaded));
			connect(SNAME("closed"), callable_mp(this, &SubtitlesDock::_dock_closed));
			if (TTSServer::get_singleton()) {
				TTSServer::get_singleton()->connect(SNAME("utterance_ended"), callable_mp(this, &SubtitlesDock::_tts_utterance_finished));
				TTSServer::get_singleton()->connect(SNAME("utterance_canceled"), callable_mp(this, &SubtitlesDock::_tts_utterance_finished));
			}
			// The FlowGraph dock shows a selected node in the Inspector only, so no plugin is asked to edit it.
			if (InspectorDock::get_singleton()) {
				InspectorDock::get_inspector_singleton()->connect(SNAME("edited_object_changed"), callable_mp(this, &SubtitlesDock::_inspector_object_changed));
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			play_button->set_button_icon(get_editor_theme_icon(playing ? SNAME("Pause") : SNAME("MainPlay")));
			add_button->set_button_icon(get_editor_theme_icon(SNAME("Add")));
			remove_button->set_button_icon(get_editor_theme_icon(SNAME("Remove")));
			save_button->set_button_icon(get_editor_theme_icon(SNAME("Save")));
			EditorDataTableGrid::style_toolbar(table_view, this); // Undo and Redo as in the Tables dock.
			video_text_label->add_theme_color_override(SceneStringName(font_color), Color(1, 1, 1));
			video_text_label->add_theme_color_override("font_outline_color", Color(0, 0, 0));
			time_label->add_theme_font_override(SceneStringName(font), get_theme_font(SNAME("status_source"), EditorStringName(EditorFonts)));
			timeline_waveform->add_theme_color_override(SNAME("waveform_color"), get_theme_color(SNAME("contrast_color_2"), EditorStringName(Editor)));
			timeline_waveform->add_theme_color_override(SNAME("played_color"), get_theme_color(SNAME("contrast_color_2"), EditorStringName(Editor)));
			shown_segments.clear(); // Rebuild the rows with the new colors.
			_queue_update();
		} break;
		case NOTIFICATION_PROCESS: {
			if (!playing) {
				break;
			}
			if (stream.is_valid() && player->is_playing()) {
				playhead = player->get_playback_position();
			} else if (video.is_valid()) {
				if (video_player->is_playing()) {
					playhead = video_player->get_stream_position();
				}
			} else if (stream.is_null()) {
				playhead += get_process_delta_time(); // No stream: a clock, to spot segments against video or speech elsewhere.
				if (playhead >= _get_length()) {
					if (tts_utterance >= 0) {
						playhead = _get_length(); // The speech is longer than the estimate: its end stops Play, not this clock.
					} else {
						_player_finished();
					}
				}
			}
			// Follow the playhead.
			const double visible_seconds = timeline->get_size().width / pixels_per_second;
			if (playhead > view_start + visible_seconds * 0.9 || playhead < view_start) {
				view_start = playhead - visible_seconds * 0.1;
				_update_scroll();
			}
			_update_time_label();
			_update_video_text();
			timeline->queue_redraw();
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (video.is_valid() && video_player->is_inside_tree()) {
				// Hidden: no decoder and frame kept alive; shown: the frame at the playhead again.
				if (is_visible_in_tree()) {
					_seek_video();
				} else {
					video_player->stop();
				}
			}
			if (!is_visible_in_tree()) {
				if (playing) {
					_play_pause();
				}
				_cancel_drag();
			}
		} break;
	}
}

String SubtitlesDock::_get_source_key(Object *p_source) {
	const Cutscene *cutscene = Object::cast_to<Cutscene>(p_source);
	if (cutscene != nullptr) {
		return cutscene->get_video_path();
	}
	if (p_source == nullptr || !p_source->is_class("DialogueLineNode")) {
		return String();
	}
	return vformat("%d|%s", int(p_source->call(SNAME("get_voice_source"))), String(p_source->get(SNAME("voice_path"))));
}

void SubtitlesDock::_source_changed() {
	if (source.is_null()) {
		return;
	}
	// A line or cutscene edited in the Inspector (voice, voice source, speaker, text, video): read it again. The view
	// stays when the media is the same; the text only rebuilds a subtitle that has nothing of its own yet.
	const String text = source->is_class("DialogueLineNode") ? String(source->get(SNAME("text"))) : String();
	const bool built = subtitle.is_valid() && !subtitle->get_path().is_resource_file() && !subtitle->is_edited();
	if (_get_source_key(source.ptr()) != source_key || (built && text != source_text)) {
		const Ref<Resource> current = source;
		_load(current);
		return;
	}
	if (tts_line) {
		tts_text = String(source->call(SNAME("get_translated_text")));
		tts_persona = StringName(source->get(SNAME("speaker")));
	}
	_queue_update();
}

bool SubtitlesDock::_is_new_unsaved() const {
	return subtitle.is_valid() && !new_subtitle_path.is_empty() && !subtitle->get_path().is_resource_file() && subtitle->is_edited();
}

void SubtitlesDock::_warn_unsaved() const {
	if (_is_new_unsaved() && EditorToaster::get_singleton()) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("The timing for %s was not saved."), new_subtitle_path.get_file()), EditorToaster::SEVERITY_WARNING);
	}
}

void SubtitlesDock::_dock_closed() {
	if (playing) {
		_play_pause();
	}
	_warn_unsaved();
}

String SubtitlesDock::get_unsaved_status() const {
	if (!_is_new_unsaved()) {
		return String();
	}
	return vformat(TTR("Save the new subtitle %s before quitting?"), new_subtitle_path);
}

void SubtitlesDock::save_unsaved() {
	if (_is_new_unsaved()) {
		_save();
	}
}

bool SubtitlesDock::is_save_enabled() const {
	// A TTS line has no file; a missing voice or video has no place to put one.
	return subtitle.is_valid() && !tts_line && missing_media_path.is_empty();
}

void SubtitlesDock::edit(const Ref<Resource> &p_resource) {
	const String line_subtitle_path = get_line_subtitle_path(p_resource.ptr());
	if (!line_subtitle_path.is_empty()) {
		// A line without a recorded voice (none or TTS) that plays its own subtitle file: the file is edited, like a Subtitle resource.
		_load(ResourceLoader::load(line_subtitle_path, "Subtitle"));
		return;
	}
	if (p_resource.is_valid() && p_resource == source) {
		_source_changed(); // The same line or cutscene again (also selected in the Inspector after the plugin): keep the view.
		return;
	}
	_load(p_resource);
}

void SubtitlesDock::_load(const Ref<Resource> &p_resource) {
	Ref<Subtitle> new_subtitle = Ref<Subtitle>(Object::cast_to<Subtitle>(p_resource.ptr()));
	Ref<Resource> new_stream;
	const bool timing_source = is_timing_source(p_resource.ptr());
	if (timing_source) {
		new_stream = load_source_media(p_resource.ptr());
	} else if (Object::cast_to<AudioStream>(p_resource.ptr()) || Object::cast_to<VideoStream>(p_resource.ptr())) {
		new_stream = p_resource;
	}
	String save_path;
	if (new_stream.is_valid()) {
		const String path = SubtitlePlayer::get_stream_subtitle_path(new_stream.ptr());
		// A subtitle_path whose file does not exist yet is where a new subtitle goes.
		new_subtitle = path.is_empty() || !ResourceLoader::exists(path, "Subtitle") ? Ref<Subtitle>() : Ref<Subtitle>(ResourceLoader::load(path, "Subtitle"));
		if (new_subtitle.is_null() && timing_source) {
			save_path = SubtitlePlayer::get_stream_sidecar_path(new_stream.ptr());
		}
	}
	if (timing_source && new_subtitle.is_null()) {
		new_subtitle = make_source_subtitle(p_resource.ptr(), new_stream);
	}
	if (new_subtitle != subtitle) {
		_warn_unsaved();
	}
	const Callable source_callback = callable_mp(this, &SubtitlesDock::_source_changed);
	if (source.is_valid() && source->is_connected(CoreStringName(changed), source_callback)) {
		source->disconnect_changed(source_callback);
	}
	source = timing_source ? p_resource : Ref<Resource>();
	if (source.is_valid()) {
		source->connect_changed(source_callback); // Inspector edits of the voice, text, speaker, video.
	}
	new_subtitle_path = save_path;
	source_key = _get_source_key(source.ptr());
	source_text = source.is_valid() && source->is_class("DialogueLineNode") ? String(source->get(SNAME("text"))) : String();
	// A TTS line is told by its voice source, not by the missing media: a recorded line whose file is gone is not one.
	tts_line = source.is_valid() && Object::cast_to<Cutscene>(source.ptr()) == nullptr && int(source->call(SNAME("get_voice_source"))) == 2; // VOICE_SOURCE_TTS.
	tts_text = tts_line ? String(source->call(SNAME("get_translated_text"))) : String();
	tts_persona = tts_line ? StringName(source->get(SNAME("speaker"))) : StringName();
	missing_media_path = String();
	if (source.is_valid() && !tts_line && new_stream.is_null()) {
		const Cutscene *cutscene = Object::cast_to<Cutscene>(source.ptr());
		missing_media_path = cutscene != nullptr ? cutscene->get_video_path() : String(source->get(SNAME("voice_path")));
	}
	if (new_subtitle.is_valid() && new_subtitle == subtitle) {
		// The same subtitle again (back from inspecting a segment, or the Inspector button): keep the view.
		if (new_stream.is_valid() && new_stream.ptr() != stream.ptr() && new_stream.ptr() != video.ptr()) {
			_set_stream(new_stream);
		}
		_queue_update();
		return;
	}
	if (playing) {
		_play_pause();
	}
	const Callable callback = callable_mp(this, &SubtitlesDock::_subtitle_changed);
	if (subtitle.is_valid() && subtitle->is_connected(CoreStringName(changed), callback)) {
		subtitle->disconnect_changed(callback);
	}
	if (new_stream.is_null() && new_subtitle.is_valid()) {
		const String sidecar = find_sidecar_stream(new_subtitle->get_path());
		if (!sidecar.is_empty()) {
			new_stream = ResourceLoader::load(sidecar);
		}
	}
	subtitle = new_subtitle;
	history_scope_pending = true; // A fresh source starts with Undo and Redo off.
	custom_length = 0.0;
	if (subtitle.is_valid()) {
		subtitle->connect_changed(callback);
		const String length_key = _get_length_key();
		if (!length_key.is_empty()) {
			custom_length = EditorSettings::get_singleton()->get_project_metadata("subtitles_dock", length_key, 0.0);
		}
	}
	selected = -1;
	playhead = 0.0;
	view_start = 0.0;
	zoom_fitted = true;
	_set_stream(new_stream);
}

// Toolbar buttons: flat like Godot's other bottom panels, no keyboard focus (Space and Delete stay with the dock),
// the live shortcut in the tooltip.
static Button *_subtitles_dock_make_button(Control *p_context, const String &p_text, const String &p_tooltip, const String &p_shortcut) {
	Button *button = memnew(Button(p_text));
	button->set_theme_type_variation(SceneStringName(FlatButton));
	button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	button->set_tooltip_text(p_tooltip);
	button->set_meta(SNAME("subtitles_dock_tooltip"), p_tooltip); // Back after a reason for a disabled tool.
	if (!p_shortcut.is_empty()) {
		button->set_shortcut(ED_GET_SHORTCUT(p_shortcut));
		button->set_shortcut_context(p_context);
		button->set_shortcut_in_tooltip(true);
	}
	return button;
}

SubtitlesDock::SubtitlesDock() {
	singleton = this;
	set_name(TTRC("Subtitles"));
	set_icon_name("Subtitle");
	set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("bottom_panels/toggle_subtitles_bottom_panel", TTRC("Toggle Subtitles Dock")));
	set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	set_available_layouts(EditorDock::DOCK_LAYOUT_HORIZONTAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);
	set_custom_minimum_size(Size2(0, 300) * EDSCALE);
	set_process_input(true);
	pixels_per_second = 100.0 * EDSCALE;

	ED_SHORTCUT_ARRAY("subtitles_dock/play_pause", TTRC("Play/Pause"), { int32_t(Key::SPACE), int32_t(Key::K) });
	ED_SHORTCUT("subtitles_dock/spot_start", TTRC("Set Segment Start at Playhead"), Key::I);
	ED_SHORTCUT("subtitles_dock/spot_end", TTRC("Set Segment End at Playhead"), Key::O);
	ED_SHORTCUT("subtitles_dock/back", TTRC("Back 1 Second"), Key::J);
	ED_SHORTCUT("subtitles_dock/forward", TTRC("Forward 1 Second"), Key::L);
	ED_SHORTCUT("subtitles_dock/add_segment", TTRC("Add Segment at Playhead"), Key::N);
	ED_SHORTCUT("subtitles_dock/remove_segment", TTRC("Remove Segment"), Key::KEY_DELETE);
	ED_SHORTCUT_OVERRIDE("subtitles_dock/remove_segment", "macos", KeyModifierMask::META | Key::BACKSPACE);
	ED_SHORTCUT("subtitles_dock/split_segment", TTRC("Split Segment at Playhead"), Key::S);
	ED_SHORTCUT("subtitles_dock/merge_segments", TTRC("Merge Segment with Next"), Key::M);
	snap = EditorSettings::get_singleton()->get_project_metadata("subtitles_dock", "snap", true);

	player = memnew(AudioStreamPlayer);
	player->connect(SceneStringName(finished), callable_mp(this, &SubtitlesDock::_player_finished));
	add_child(player);

	VBoxContainer *main_vbox = memnew(VBoxContainer);
	add_child(main_vbox);

	// A flow container: in a narrow dock the tools wrap to a second line instead of widening the dock.
	HFlowContainer *toolbar = memnew(HFlowContainer);
	main_vbox->add_child(toolbar);
	file_label = memnew(Label);
	file_label->set_mouse_filter(MOUSE_FILTER_PASS);
	toolbar->add_child(file_label);
	toolbar->add_child(memnew(VSeparator));

	stream_picker = memnew(EditorResourcePicker);
	stream_picker->set_base_type("AudioStream,VideoStream");
	stream_picker->set_custom_minimum_size(Size2(140, 0) * EDSCALE);
	stream_picker->set_tooltip_text(TTR("The audio for the waveform and playback. Found as an audio file with the subtitle's name, or the stream the dock was opened for; a stream picked here is not saved."));
	stream_picker->connect("resource_changed", callable_mp(this, &SubtitlesDock::_stream_picked));
	toolbar->add_child(stream_picker);
	stream_label = memnew(Label);
	stream_label->set_mouse_filter(MOUSE_FILTER_PASS);
	toolbar->add_child(stream_label);
	play_button = _subtitles_dock_make_button(this, String(), TTR("Play or pause from the playhead. The Back 1 Second and Forward 1 Second shortcuts move the playhead."), "subtitles_dock/play_pause");
	play_button->set_accessibility_name(TTRC("Play/Pause"));
	play_button->connect(SceneStringName(pressed), callable_mp(this, &SubtitlesDock::_play_pause));
	toolbar->add_child(play_button);
	time_label = memnew(Label);
	toolbar->add_child(time_label);
	length_spin = memnew(SpinBox);
	length_spin->set_min(1.0);
	length_spin->set_max(86400.0);
	length_spin->set_step(0.1);
	length_spin->set_custom_minimum_size(Size2(90, 0) * EDSCALE);
	length_spin->set_allow_greater(true);
	length_spin->set_suffix("s");
	length_spin->set_select_all_on_focus(true);
	length_spin->set_accessibility_name(TTRC("Timeline Length"));
	length_spin->connect(SceneStringName(value_changed), callable_mp(this, &SubtitlesDock::_length_changed));
	toolbar->add_child(length_spin);
	toolbar->add_child(memnew(VSeparator));

	side_panel_button = _subtitles_dock_make_button(this, TTR("Side Panel"), TTR("Show or hide the panel beside the timeline and the table: the selected segment and the problems."), String());
	side_panel_button->set_toggle_mode(true);
	toolbar->add_child(side_panel_button);
	toolbar->add_child(memnew(VSeparator));
	save_button = _subtitles_dock_make_button(this, TTR("Save"), String(), String());
	save_button->connect(SceneStringName(pressed), callable_mp(this, &SubtitlesDock::_save));
	toolbar->add_child(save_button);

	// Below the toolbar, so a long state ("the voice was not found...") has the whole width: two lines, the tooltip has all of it.
	HBoxContainer *status_row = memnew(HBoxContainer);
	main_vbox->add_child(status_row);
	status_label = memnew(Label);
	status_label->set_h_size_flags(SIZE_EXPAND_FILL);
	status_label->set_custom_minimum_size(Size2(160, 0) * EDSCALE);
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	status_label->set_max_lines_visible(2);
	status_label->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	status_label->set_mouse_filter(MOUSE_FILTER_PASS);
	status_row->add_child(status_label);
	problem_button = memnew(Button);
	problem_button->set_theme_type_variation(SceneStringName(FlatButton));
	problem_button->set_focus_mode(Control::FOCUS_ACCESSIBILITY);
	problem_button->set_accessibility_name(TTRC("Segments with Problems"));
	problem_button->hide();
	problem_button->connect(SceneStringName(pressed), callable_mp(this, &SubtitlesDock::_problem_button_pressed));
	status_row->add_child(problem_button);

	// The picture of a video stream left of the timeline and table, with the segments at the playhead over it.
	// Timeline and table on the left, the side panel on the right; the dock remembers the width of the panel.
	side_split = memnew(HSplitContainer);
	side_split->set_v_size_flags(SIZE_EXPAND_FILL);
	side_split->set_split_offset(EditorSettings::get_singleton()->get_project_metadata("subtitles_dock", "side_panel_offset", 0));
	side_split->connect("drag_ended", callable_mp(this, &SubtitlesDock::_side_split_drag_ended));
	main_vbox->add_child(side_split);
	HSplitContainer *media_split = memnew(HSplitContainer);
	media_split->set_h_size_flags(SIZE_EXPAND_FILL);
	side_split->add_child(media_split);
	VBoxContainer *video_vbox = memnew(VBoxContainer);
	video_vbox->set_custom_minimum_size(Size2(240, 0) * EDSCALE);
	video_vbox->hide();
	media_split->add_child(video_vbox);
	video_box = video_vbox;
	video_panel = memnew(AspectRatioContainer);
	video_panel->set_v_size_flags(SIZE_EXPAND_FILL);
	video_panel->set_stretch_mode(AspectRatioContainer::STRETCH_FIT);
	video_vbox->add_child(video_panel);
	Button *mute_button = memnew(Button(TTR("Mute")));
	mute_button->set_toggle_mode(true);
	mute_button->set_theme_type_variation(SceneStringName(FlatButton));
	mute_button->set_focus_mode(FOCUS_ACCESSIBILITY);
	mute_button->set_tooltip_text(TTR("Mute the sound of the video."));
	mute_button->connect(SceneStringName(toggled), callable_mp(this, &SubtitlesDock::_mute_toggled));
	video_vbox->add_child(mute_button);
	video_player = memnew(VideoStreamPlayer);
	video_player->set_expand(true);
	video_player->set_mouse_filter(MOUSE_FILTER_IGNORE);
	video_player->connect(SceneStringName(finished), callable_mp(this, &SubtitlesDock::_player_finished));
	video_panel->add_child(video_player);
	video_text_label = memnew(Label);
	video_text_label->set_anchors_and_offsets_preset(PRESET_BOTTOM_WIDE);
	video_text_label->set_grow_direction_preset(PRESET_BOTTOM_WIDE);
	video_text_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	video_text_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	video_text_label->add_theme_constant_override("outline_size", int(4 * EDSCALE));
	video_player->add_child(video_text_label);

	VSplitContainer *split = memnew(VSplitContainer);
	split->set_v_size_flags(SIZE_EXPAND_FILL);
	split->set_h_size_flags(SIZE_EXPAND_FILL);
	split->set_split_offset(int(-80 * EDSCALE));
	media_split->add_child(split);

	VBoxContainer *timeline_vbox = memnew(VBoxContainer);
	timeline_vbox->add_theme_constant_override("separation", 0);
	split->add_child(timeline_vbox);
	timeline = memnew(Control);
	timeline->set_custom_minimum_size(Size2(0, 130) * EDSCALE);
	timeline->set_v_size_flags(SIZE_EXPAND_FILL);
	timeline->set_focus_mode(FOCUS_ALL);
	timeline->set_clip_contents(true);
	timeline->set_accessibility_name(TTRC("Subtitle Timeline"));
	timeline->set_tooltip_text(TTR("Click to move the playhead. Drag a segment to move it, its edges to trim it (Escape cancels); double-click a segment to inspect it. Ctrl+Wheel zooms."));
	timeline->connect(SceneStringName(draw), callable_mp(this, &SubtitlesDock::_timeline_draw));
	timeline->connect(SceneStringName(gui_input), callable_mp(this, &SubtitlesDock::_timeline_gui_input));
	timeline->connect(SceneStringName(resized), callable_mp(this, &SubtitlesDock::_update_scroll));
	timeline_vbox->add_child(timeline);
	// Behind the timeline's own drawing: the background, then the waveform (#755).
	timeline_back = memnew(Control);
	timeline_back->set_mouse_filter(MOUSE_FILTER_IGNORE);
	timeline_back->set_draw_behind_parent(true);
	timeline_back->set_anchors_and_offsets_preset(PRESET_FULL_RECT);
	timeline_back->connect(SceneStringName(draw), callable_mp(this, &SubtitlesDock::_timeline_back_draw));
	timeline->add_child(timeline_back);
	timeline_waveform = memnew(AudioWaveform);
	timeline_waveform->set_mouse_filter(MOUSE_FILTER_IGNORE);
	timeline_waveform->set_draw_behind_parent(true);
	timeline_waveform->set_show_playhead(false);
	timeline_waveform->set_seek_on_click(false);
	timeline_waveform->set_visible(false);
	timeline_waveform->add_theme_style_override(SNAME("background"), Ref<StyleBoxEmpty>(memnew(StyleBoxEmpty)));
	timeline->add_child(timeline_waveform);
	// Zoom buttons left of the scroll bar: in a corner of the timeline they covered the waveform.
	HBoxContainer *scroll_row = memnew(HBoxContainer);
	timeline_vbox->add_child(scroll_row);
	zoom_widget = memnew(EditorZoomWidget);
	zoom_widget->setup_zoom_limits(float(MIN_PIXELS_PER_SECOND * EDSCALE / 100.0), float(MAX_PIXELS_PER_SECOND * EDSCALE / 100.0));
	zoom_widget->set_zoom(float(pixels_per_second / 100.0));
	zoom_widget->set_shortcut_context(this);
	zoom_widget->connect("zoom_changed", callable_mp(this, &SubtitlesDock::_zoom_changed));
	scroll_row->add_child(zoom_widget);
	timeline_scroll = memnew(HScrollBar);
	timeline_scroll->set_h_size_flags(SIZE_EXPAND_FILL);
	timeline_scroll->set_v_size_flags(SIZE_SHRINK_CENTER);
	timeline_scroll->connect(SceneStringName(value_changed), callable_mp(this, &SubtitlesDock::_scroll_changed));
	scroll_row->add_child(timeline_scroll);

	SubtitlesTableGrid *table_grid = memnew(SubtitlesTableGrid);
	table_grid->set_dock(this);
	table_view = memnew(DataTableContainer(table_grid));
	table_view->set_v_size_flags(SIZE_EXPAND_FILL);
	table_view->set_custom_minimum_size(Size2(0, 170) * EDSCALE);
	table_view->set_toolbar_buttons(DataTableContainer::TOOLBAR_UNDO | DataTableContainer::TOOLBAR_REDO);
	table_view->set_status_bar_visible(false);
	table_view->set_empty_text(TTR("No segments"));
	table_view->set_tooltip_text(TTR("Click a cell of a selected row to edit it. Right-click a row for the segment menu. A line break of a text shows as \" / \"; type \" / \" for one."));
	table_view->connect("undo_requested", callable_mp(this, &SubtitlesDock::_undo_requested));
	table_view->connect("redo_requested", callable_mp(this, &SubtitlesDock::_redo_requested));
	// The segment actions sit next to Undo and Redo of the table they act on.
	HFlowContainer *segment_toolbar = table_view->get_toolbar();
	segment_toolbar->add_child(memnew(VSeparator));
	add_button = _subtitles_dock_make_button(this, TTR("Add Segment"), TTR("Add a two-second segment at the playhead."), "subtitles_dock/add_segment");
	add_button->connect(SceneStringName(pressed), callable_mp(this, &SubtitlesDock::_add_segment));
	segment_toolbar->add_child(add_button);
	remove_button = _subtitles_dock_make_button(this, TTR("Remove Segment"), TTR("Remove the selected segment."), "subtitles_dock/remove_segment");
	remove_button->connect(SceneStringName(pressed), callable_mp(this, &SubtitlesDock::_remove_segment));
	segment_toolbar->add_child(remove_button);
	spot_start_button = _subtitles_dock_make_button(this, TTR("Set Start"), TTR("Set the start of the selected segment at the playhead. Without a selected segment, add one there."), "subtitles_dock/spot_start");
	spot_start_button->connect(SceneStringName(pressed), callable_mp(this, &SubtitlesDock::_spot).bind(false));
	segment_toolbar->add_child(spot_start_button);
	spot_end_button = _subtitles_dock_make_button(this, TTR("Set End"), TTR("Set the end of the selected segment at the playhead and select the next segment."), "subtitles_dock/spot_end");
	spot_end_button->connect(SceneStringName(pressed), callable_mp(this, &SubtitlesDock::_spot).bind(true));
	segment_toolbar->add_child(spot_end_button);
	split_button = _subtitles_dock_make_button(this, TTR("Split"), TTR("Split the selected segment at the playhead."), "subtitles_dock/split_segment");
	split_button->connect(SceneStringName(pressed), callable_mp(this, &SubtitlesDock::_split_segment));
	segment_toolbar->add_child(split_button);
	merge_button = _subtitles_dock_make_button(this, TTR("Merge"), TTR("Merge the selected segment with the next one."), "subtitles_dock/merge_segments");
	merge_button->connect(SceneStringName(pressed), callable_mp(this, &SubtitlesDock::_merge_segments));
	segment_toolbar->add_child(merge_button);
	timing_menu = memnew(MenuButton);
	timing_menu->set_text(TTR("Timing"));
	timing_menu->set_flat(true);
	timing_menu->set_tooltip_text(TTR("Shift, sync, split and merge segments, and snapping to silence."));
	timing_menu->set_meta(SNAME("subtitles_dock_tooltip"), timing_menu->get_tooltip_text());
	PopupMenu *timing_popup = timing_menu->get_popup();
	timing_popup->add_item(TTR("Shift All Segments..."), TIMING_SHIFT);
	timing_popup->set_item_tooltip(-1, TTR("Move every segment earlier or later by the same time."));
	timing_popup->add_item(TTR("Two-Point Sync..."), TIMING_SYNC);
	timing_popup->set_item_tooltip(-1, TTR("Move and stretch all times so that two segments start where they should: fixes subtitles that drift."));
	timing_popup->add_separator();
	timing_popup->add_shortcut(ED_GET_SHORTCUT("subtitles_dock/split_segment"), TIMING_SPLIT);
	timing_popup->add_shortcut(ED_GET_SHORTCUT("subtitles_dock/merge_segments"), TIMING_MERGE);
	timing_popup->add_separator();
	timing_popup->add_check_item(TTR("Snap to Silence"), TIMING_SNAP);
	timing_popup->set_item_checked(-1, snap);
	timing_popup->set_item_tooltip(-1, TTR("Dragged edges snap to where speech starts or stops in the waveform, and to the edges of other segments. Hold Shift while dragging to place an edge freely."));
	timing_popup->connect(SceneStringName(id_pressed), callable_mp(this, &SubtitlesDock::_timing_menu_id_pressed));
	segment_toolbar->add_child(timing_menu);
	DataTableGrid *grid = table_view->get_grid();
	grid->set_commit_edits(false);
	grid->set_column_types_visible(false); // Start and End are plainly times: the types only take room in the titles.
	grid->set_select_mode(DataTableGrid::SELECTION_KIND_ROW);
	grid->connect("selection_changed", callable_mp(this, &SubtitlesDock::_table_selection_changed));
	grid->connect("cell_edited", callable_mp(this, &SubtitlesDock::_table_cell_edited));
	grid->connect("cell_clicked", callable_mp(this, &SubtitlesDock::_table_cell_clicked));
	grid->connect("row_add_requested", callable_mp(this, &SubtitlesDock::_table_row_add_requested));
	grid->connect("rows_removal_requested", callable_mp(this, &SubtitlesDock::_table_rows_removal_requested));
	grid->connect("cells_pasted", callable_mp(this, &SubtitlesDock::_table_cells_pasted));
	context_menu = memnew(PopupMenu);
	context_menu->add_shortcut(ED_GET_SHORTCUT("subtitles_dock/add_segment"), TIMING_ADD);
	context_menu->add_shortcut(ED_GET_SHORTCUT("subtitles_dock/remove_segment"), TIMING_REMOVE);
	context_menu->add_separator();
	context_menu->add_shortcut(ED_GET_SHORTCUT("subtitles_dock/spot_start"), TIMING_SET_START);
	context_menu->add_shortcut(ED_GET_SHORTCUT("subtitles_dock/spot_end"), TIMING_SET_END);
	context_menu->add_shortcut(ED_GET_SHORTCUT("subtitles_dock/split_segment"), TIMING_SPLIT);
	context_menu->add_shortcut(ED_GET_SHORTCUT("subtitles_dock/merge_segments"), TIMING_MERGE);
	context_menu->add_separator();
	context_menu->add_item(TTR("Shift Segments..."), TIMING_SHIFT);
	context_menu->add_item(TTR("Pick Speaker..."), TIMING_PICK_SPEAKER);
	context_menu->add_item(TTR("Inspect Segment"), TIMING_INSPECT);
	context_menu->connect(SceneStringName(id_pressed), callable_mp(this, &SubtitlesDock::_timing_menu_id_pressed));
	add_child(context_menu);
	split->add_child(table_view);

	// The side panel: the selected segment with all its fields, and the validation problems (clicking a problem
	// jumps to its segment).
	side_tabs = memnew(TabContainer);
	side_tabs->set_custom_minimum_size(Size2(280, 0) * EDSCALE);
	side_split->add_child(side_tabs);
	const bool show_side_panel = EditorSettings::get_singleton()->get_project_metadata("subtitles_dock", "show_side_panel", true);
	side_tabs->set_visible(show_side_panel);
	side_panel_button->set_pressed_no_signal(show_side_panel);
	side_panel_button->connect(SceneStringName(toggled), callable_mp(this, &SubtitlesDock::_toggle_side_panel));
	segment_panel = memnew(SubtitleSegmentPanel);
	side_tabs->add_child(segment_panel);
	side_tabs->set_tab_title(SIDE_TAB_SEGMENT, TTR("Segment"));
	VBoxContainer *problem_vbox = memnew(VBoxContainer);
	side_tabs->add_child(problem_vbox);
	side_tabs->set_tab_title(SIDE_TAB_PROBLEMS, TTR("Problems (0)"));
	problem_header = memnew(Label(TTR("No problems")));
	problem_header->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	problem_vbox->add_child(problem_header);
	problem_view = memnew(ItemList);
	problem_view->set_v_size_flags(SIZE_EXPAND_FILL);
	problem_view->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	problem_view->set_accessibility_name(TTRC("Subtitle Problems"));
	problem_view->set_tooltip_text(TTR("Problems found by Subtitle.validate(). Click one to select its segment and move the playhead to it."));
	problem_view->connect("item_clicked", callable_mp(this, &SubtitlesDock::_problem_clicked));
	problem_vbox->add_child(problem_view);

	shift_dialog = memnew(ConfirmationDialog);
	shift_dialog->set_title(TTR("Shift All Segments"));
	VBoxContainer *shift_vbox = memnew(VBoxContainer);
	shift_dialog->add_child(shift_vbox);
	shift_vbox->add_child(memnew(Label(TTR("Add this time to every segment (negative: earlier).\nPrefilled to start the selected segment at the playhead."))));
	shift_edit = memnew(LineEdit);
	shift_edit->set_accessibility_name(TTRC("Shift"));
	shift_edit->set_placeholder(TTR("Seconds (-1.5) or minutes:seconds (-0:01.500)"));
	shift_vbox->add_child(shift_edit);
	shift_scope = memnew(OptionButton);
	shift_scope->set_accessibility_name(TTRC("Segments to Shift"));
	shift_scope->add_item(TTR("All segments"), SHIFT_ALL);
	shift_scope->add_item(TTR("The selected segment"), SHIFT_SELECTED);
	shift_scope->add_item(TTR("From the selected segment on"), SHIFT_FROM_SELECTED);
	shift_vbox->add_child(shift_scope);
	shift_dialog->register_text_enter(shift_edit);
	shift_dialog->connect(SceneStringName(confirmed), callable_mp(this, &SubtitlesDock::_shift_confirmed));
	add_child(shift_dialog);

	sync_dialog = memnew(ConfirmationDialog);
	sync_dialog->set_title(TTR("Two-Point Sync"));
	VBoxContainer *sync_vbox = memnew(VBoxContainer);
	sync_dialog->add_child(sync_vbox);
	sync_vbox->add_child(memnew(Label(TTR("Pick an early and a late segment and the times at which they should start.\nAll times in between are moved and stretched to match."))));
	static const char *const point_names[] = { TTRC("First segment"), TTRC("Second segment") };
	for (int point = 0; point < 2; point++) {
		HBoxContainer *row = memnew(HBoxContainer);
		sync_vbox->add_child(row);
		row->add_child(memnew(Label(TTR(point_names[point]))));
		sync_segments[point] = memnew(SpinBox);
		sync_segments[point]->set_min(1);
		sync_segments[point]->set_prefix("#");
		sync_segments[point]->set_accessibility_name(TTR(point_names[point]));
		sync_segments[point]->connect(SceneStringName(value_changed), callable_mp(this, &SubtitlesDock::_update_sync_preview).unbind(1));
		row->add_child(sync_segments[point]);
		sync_current[point] = memnew(Label);
		row->add_child(sync_current[point]);
		row->add_child(memnew(Label(TTR("should start at"))));
		sync_targets[point] = memnew(LineEdit);
		sync_targets[point]->set_h_size_flags(SIZE_EXPAND_FILL);
		sync_targets[point]->set_accessibility_name(TTRC("Start Time"));
		row->add_child(sync_targets[point]);
		sync_targets[point]->connect(SceneStringName(text_changed), callable_mp(this, &SubtitlesDock::_update_sync_preview).unbind(1));
		sync_dialog->register_text_enter(sync_targets[point]);
	}
	sync_factor_label = memnew(Label);
	sync_vbox->add_child(sync_factor_label);
	sync_dialog->connect(SceneStringName(confirmed), callable_mp(this, &SubtitlesDock::_sync_confirmed));
	add_child(sync_dialog);
}

SubtitlesDock::~SubtitlesDock() {
	_watch_segments(false);
	const Callable source_callback = callable_mp(this, &SubtitlesDock::_source_changed);
	if (source.is_valid() && source->is_connected(CoreStringName(changed), source_callback)) {
		source->disconnect_changed(source_callback);
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}
