/**************************************************************************/
/*  subtitles_dock.h                                                      */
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

#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "editor/docks/editor_dock.h"
#include "scene/gui/data_table_grid.h"
#include "servers/subtitle/subtitle.h"

class AudioWaveform;
class AudioStream;
class AudioStreamPlayer;
class AspectRatioContainer;
class Button;
class ConfirmationDialog;
class DataTable;
class DataTableContainer;
class EditorResourcePicker;
class EditorSpeakerPicker;
class EditorZoomWidget;
class HScrollBar;
class HSplitContainer;
class ItemList;
class Label;
class LineEdit;
class MenuButton;
class OptionButton;
class PopupMenu;
class SpinBox;
class SubtitleSegmentPanel;
class TabContainer;
class VideoStream;
class VideoStreamPlayer;

class SubtitlesDock;

// The segment table of the SubtitlesDock: times in the dock's time format (with the time offset), and rows with
// a problem in the warning color with the problems as tooltip.
class SubtitlesTableGrid : public DataTableGrid {
	GDCLASS(SubtitlesTableGrid, DataTableGrid);

	SubtitlesDock *dock = nullptr;

	bool _is_time_column(int p_column) const;
	bool _is_text_column(int p_column) const; // Line breaks show as " / " (SubtitleEditorHelper::to_cell_text()).

protected:
	virtual String _get_cell_text(int p_row, int p_column) const override;
	virtual Variant _parse_cell_text(int p_row, int p_column, const String &p_text) const override;
	virtual bool _has_own_float_text(int p_column) const override { return _is_time_column(p_column); }
	virtual Color _get_cell_background_color(int p_row, int p_column) const override;
	virtual String _get_cell_tooltip(int p_row, int p_column) const override;
	virtual String _get_column_title(int p_column) const override;

public:
	void set_dock(SubtitlesDock *p_dock) { dock = p_dock; }
};

// Edits the segments of a `Subtitle` in a bottom dock: a table and a timeline with the waveform of the audio
// stream (or the picture of a video stream), where segments are moved and trimmed with the mouse, snapped to
// silence and spotted at the playhead with the keyboard. Timing tools shift, sync, split and merge segments.
// A side panel shows the selected segment with all its fields (SubtitleSegmentPanel) and the validation problems. Opened for a Subtitle resource, or from the Inspector of an AudioStream
// with a subtitle file; the Inspector table is the quick path. A DialogueLineNode with a voice or a video Cutscene
// opens the subtitle of its voice or video, or a new one started from the line text and saved next to the media.
class SubtitlesDock : public EditorDock {
	GDCLASS(SubtitlesDock, EditorDock);

	friend class SubtitlesTableGrid;

	enum TimingMenu {
		TIMING_SHIFT,
		TIMING_SYNC,
		TIMING_SPLIT,
		TIMING_MERGE,
		TIMING_SNAP,
		// Only in the table's context menu.
		TIMING_ADD,
		TIMING_REMOVE,
		TIMING_SET_START,
		TIMING_SET_END,
		TIMING_INSPECT,
		TIMING_PICK_SPEAKER,
	};

	enum SideTab {
		SIDE_TAB_SEGMENT,
		SIDE_TAB_PROBLEMS,
	};

	enum ShiftScope {
		SHIFT_ALL,
		SHIFT_SELECTED,
		SHIFT_FROM_SELECTED,
	};

	enum DragMode {
		DRAG_NONE,
		DRAG_SEEK,
		DRAG_MOVE,
		DRAG_START,
		DRAG_END,
	};

	static constexpr double MIN_DURATION = 0.1;
	static constexpr double NEW_DURATION = 2.0;
	static constexpr double LEVEL_WINDOW = 0.01; // Seconds per entry of `levels`.
	static constexpr real_t DRAG_SNAP_RADIUS = 8; // Pixels, for dragged edges.
	static constexpr double MIN_PIXELS_PER_SECOND = 0.01; // Times EDSCALE: a whole day still fits on a screen.
	static constexpr double MAX_PIXELS_PER_SECOND = 2000.0; // Times EDSCALE.
	static constexpr uint64_t VIDEO_SCRUB_MSEC = 80; // At most one video seek per this time while scrubbing.
	static inline SubtitlesDock *singleton = nullptr;

	Ref<Subtitle> subtitle;
	Ref<AudioStream> stream;
	Ref<VideoStream> video;
	// A dialogue line or video cutscene the subtitle is timed for (#487); null for a plain Subtitle.
	Ref<Resource> source;
	String new_subtitle_path; // Where a subtitle that has no file yet is saved on the first save.
	String source_key; // The media of `source` the dock shows (voice path and source, video path): a change reloads it.
	String source_text; // The text of a line the built subtitle was made from.
	bool tts_line = false; // A line with a TTS voice: no timed file, Play speaks it.
	String tts_text; // What a TTS line speaks on Play.
	StringName tts_persona; // Empty: the default persona.
	int64_t tts_utterance = -1; // The utterance Play started; -1: none (speech unavailable, or not playing).
	String missing_media_path; // The voice or video of `source` that could not be loaded, else empty.
	int selected = -1;
	HashMap<int, PackedStringArray> problems; // Of the last update: segment index -> messages.
	Vector<Ref<SubtitleSegment>> shown_segments; // The segments the table rows were built for.
	HashSet<int> changed_rows; // Rows whose segment changed since the last update.
	bool update_queued = false;
	String status_note; // A message for the next status line, from an edit that changes the table.
	// The history of the subtitle can hold steps of other sources (a built-in subtitle uses the history of the
	// edited scene): only the steps made since the subtitle was opened count for Undo and Redo.
	int history_undo_base = 0;
	int history_redo_base = 0;
	bool history_scope_pending = false;
	Ref<DataTable> table; // The rows of the segment table, one per segment (Subtitle::to_data_table()).
	bool updating_table = false;

	// Timeline view, in stream seconds (segment times plus the time offset).
	double view_start = 0.0;
	double pixels_per_second = 100.0;
	double custom_length = 0.0; // The timeline length set in the dock without a stream; 0 for the automatic one.
	bool zoom_fitted = false; // The whole stream fills the timeline, also after a resize; cleared by a manual zoom.
	double playhead = 0.0;
	bool playing = false;
	bool snap = true;

	// Loudness of the stream per LEVEL_WINDOW, for snapping to silence; read from the timeline waveform's data.
	Vector<float> levels;
	float level_threshold = 0.0f;
	ObjectID levels_stream;
	bool levels_ready = false; // `levels` covers the whole stream.
	bool snap_line_visible = false; // Drawn while a dragged edge sits on a snap target.
	double snap_line_time = 0.0; // In segment time.
	uint64_t last_video_seek_msec = 0;
	bool video_seek_pending = false;
	Size2i video_size;

	DragMode drag_mode = DRAG_NONE;
	double drag_from_time = 0.0;
	double drag_old_start = 0.0;
	double drag_old_end = 0.0;

	Label *file_label = nullptr;
	EditorResourcePicker *stream_picker = nullptr;
	Label *stream_label = nullptr;
	Button *play_button = nullptr;
	Label *time_label = nullptr;
	SpinBox *length_spin = nullptr;
	EditorZoomWidget *zoom_widget = nullptr;
	Button *add_button = nullptr;
	Button *remove_button = nullptr;
	Button *spot_start_button = nullptr;
	Button *spot_end_button = nullptr;
	Button *save_button = nullptr;
	Label *status_label = nullptr;
	Button *problem_button = nullptr; // The segments with problems: lists them and selects the first.
	Button *split_button = nullptr;
	Button *merge_button = nullptr;
	Button *side_panel_button = nullptr;
	MenuButton *timing_menu = nullptr;
	PopupMenu *context_menu = nullptr;
	EditorSpeakerPicker *speaker_picker = nullptr; // Created when first used.
	Control *video_box = nullptr;
	AspectRatioContainer *video_panel = nullptr;
	VideoStreamPlayer *video_player = nullptr;
	Label *video_text_label = nullptr;
	HSplitContainer *side_split = nullptr;
	TabContainer *side_tabs = nullptr;
	SubtitleSegmentPanel *segment_panel = nullptr;
	Label *problem_header = nullptr;
	ItemList *problem_view = nullptr;
	ConfirmationDialog *shift_dialog = nullptr;
	LineEdit *shift_edit = nullptr;
	OptionButton *shift_scope = nullptr;
	ConfirmationDialog *sync_dialog = nullptr;
	SpinBox *sync_segments[2] = {};
	LineEdit *sync_targets[2] = {};
	Label *sync_current[2] = {};
	Label *sync_factor_label = nullptr;
	Control *timeline = nullptr;
	Control *timeline_back = nullptr;
	AudioWaveform *timeline_waveform = nullptr;
	HScrollBar *timeline_scroll = nullptr;
	DataTableContainer *table_view = nullptr;
	AudioStreamPlayer *player = nullptr;

	static real_t _get_ruler_height();
	static real_t _get_lane_height();
	double _get_offset() const;
	double _get_length() const;
	double _get_media_length() const;
	double _x_to_time(double p_x) const;
	double _time_to_x(double p_time) const;
	Rect2 _get_segment_rect(int p_index) const;
	int _get_segment_at(const Point2 &p_pos, DragMode &r_mode) const;

	void _queue_update();
	void _update();
	void _update_file_label();
	bool _can_edit_segments() const;
	bool _is_tts_unavailable() const;
	String _get_source_title() const;
	String _get_expected_sidecar() const;
	void _get_status(String &r_status, String &r_save_tooltip) const;
	void _set_tool_state(Button *p_button, bool p_disabled, const String &p_reason);
	void _update_table();
	void _update_history_buttons();
	void _watch_segments(bool p_watch);
	void _update_scroll();
	void _update_time_label();
	void _update_length_field();
	void _length_changed(double p_length);
	String _get_length_key() const;
	void _set_custom_length(const String &p_key, double p_length);
	void _set_zoom(double p_pixels_per_second, double p_anchor_x);
	void _zoom_changed(float p_zoom);
	void _subtitle_changed();
	void _segment_changed(int p_index);
	void _select(int p_index, bool p_scroll_table = true);
	void _jump_to(int p_index);
	void _update_problem_view();
	void _problem_button_pressed();
	void _problem_clicked(int p_item, const Vector2 &p_position, MouseButton p_button);
	void _toggle_side_panel(bool p_visible);
	void _side_split_drag_ended();
	void _update_segment_panel();
	void _update_video_text();

	void _commit_segments(const String &p_action, const TypedArray<SubtitleSegment> &p_segments, int p_select);
	void _commit_times(const String &p_action, int p_index, double p_start, double p_end, double p_old_start, double p_old_end);
	void _add_segment();
	void _remove_segment();
	void _spot(bool p_end);
	void _save();
	Ref<Subtitle> _make_copy(int p_from, int p_to) const;
	void _split_segment();
	void _merge_segments();
	void _popup_shift();
	void _shift_confirmed();
	void _popup_sync();
	void _sync_confirmed();
	void _update_sync_preview();
	void _warn_negative_starts(const Ref<Subtitle> &p_copy);
	void _timing_menu_id_pressed(int p_id);
	void _update_levels();
	double _snap(double p_time, bool p_onset, double p_radius, int p_exclude);

	void _play_pause();
	void _seek(double p_time);
	void _player_finished();
	void _tts_utterance_finished(int64_t p_id);
	void _stream_picked(const Ref<Resource> &p_stream);
	void _set_stream(const Ref<Resource> &p_stream);
	void _seek_video();
	void _mute_toggled(bool p_muted);
	void _timeline_back_draw();
	void _update_timeline_waveform(real_t p_ruler, real_t p_lane_top, real_t p_end_x);

	void _timeline_draw();
	void _timeline_gui_input(const Ref<InputEvent> &p_event);
	void _cancel_drag();
	void _scroll_changed(double p_value);
	void _table_selection_changed();
	void _table_cell_edited(int p_row, int p_column, const Variant &p_value);
	void _table_cell_clicked(int p_row, int p_column, const Vector2 &p_position, int p_button);
	void _pick_speaker();
	void _remove_segments(const PackedInt32Array &p_rows);
	void _table_cells_pasted(const PackedInt32Array &p_rows, const PackedInt32Array &p_columns, const Array &p_values);
	int _get_history_id() const;
	void _get_history_steps(int &r_undo, int &r_redo);
	void _set_column_widths();
	void _speaker_picked(const StringName &p_id);
	void _table_row_add_requested(int p_row);
	void _table_rows_removal_requested(const PackedInt32Array &p_rows);
	void _undo_requested();
	void _redo_requested();
	void _file_removed(const String &p_file);
	void _resources_reloaded(const Vector<String> &p_files);
	void _inspector_object_changed();
	void _source_changed();
	void _dock_closed();
	void _load(const Ref<Resource> &p_resource);
	static String _get_source_key(Object *p_source);
	bool _is_new_unsaved() const;
	void _warn_unsaved() const;

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void input(const Ref<InputEvent> &p_event) override;

public:
	static SubtitlesDock *get_singleton() { return singleton; }
	// A Subtitle resource, or a timing source (audio streams open through the Inspector button).
	static bool can_edit(Object *p_object);
	// A DialogueLineNode with a recorded or TTS voice, or a Cutscene with a video: its subtitle is timed against the
	// voice or the video. Lines are read through their bound API, so the editor does not depend on the module.
	static bool is_timing_source(Object *p_object);
	// The voice (AudioStream) of a line or the video (VideoStream) of a cutscene; null for a TTS line.
	static Ref<Resource> load_source_media(Object *p_source);
	// The subtitle_path of a DialogueLineNode without a recorded voice (none or TTS), if the file exists, else empty:
	// the dock edits that file.
	static String get_line_subtitle_path(Object *p_object);
	// The subtitle a source starts from when its media has none yet: the line text as one segment over the voice
	// (DialogueLineNode.to_subtitle()), or an empty subtitle for a video.
	static Ref<Subtitle> make_source_subtitle(Object *p_source, const Ref<Resource> &p_media);
	// An audio file with the base name of `p_subtitle_path` (voice.srt -> voice.wav, .ogg, ...), else a video
	// file (intro.srt -> intro.ogv), or empty.
	static String find_sidecar_stream(const String &p_subtitle_path);
	// The time of the silence edge nearest to `p_time` within `p_radius`: where `p_levels` (one loudness value
	// per `p_window` seconds) rises above `p_threshold` (`p_onset`, the start of speech) or falls below it.
	static bool find_silence_edge(const Vector<float> &p_levels, double p_window, double p_time, double p_radius, bool p_onset, float p_threshold, double &r_time);
	// The timeline length of a subtitle without a stream and without a length set in the dock: the segments and
	// some room to spot new ones, at least 30 seconds.
	// For a line or cutscene (`p_for_source`) the end of the segments and a little room, at least 5 seconds: the
	// timeline fits the estimated speech or the new subtitle, not 30 seconds.
	static double get_auto_length(const Ref<Subtitle> &p_subtitle, bool p_for_source = false);
	// Reads a time with an optional sign ("-1.5", "+0:02.000") as seconds.
	static bool parse_signed_time(const String &p_text, double &r_seconds);

	// Edits a Subtitle (finding a sidecar audio or video stream), the subtitle_path file of a line without a recorded voice, an AudioStream or VideoStream (loading its
	// subtitle file), or a timing source (its media and the media's subtitle, else make_source_subtitle(), saved as
	// SubtitlePlayer::get_stream_sidecar_path() on the first save).
	// The same subtitle again keeps selection, zoom, playhead and stream.
	void edit(const Ref<Resource> &p_resource);
	Ref<Subtitle> get_subtitle() const { return subtitle; }
	// A new subtitle (no file yet) with changes: dropping it loses the timing. The editor asks before quitting
	// (SubtitleEditorPlugin::get_unsaved_status()), the dock warns when it closes or edits something else.
	String get_unsaved_status() const;
	void save_unsaved();
	// What the dock shows, for tests and tooling.
	String get_file_text() const;
	bool is_save_enabled() const;
	// The editing tools (add, spot, split, merge, remove, timing) work: a subtitle, and its voice or video was found.
	bool is_editing_enabled() const { return _can_edit_segments(); }
	// Play works: a subtitle with its media, and speech when the line is a TTS line.
	bool is_play_enabled() const { return subtitle.is_valid() && !_is_tts_unavailable() && missing_media_path.is_empty(); }
	String get_status_text() const;
	String get_missing_media_path() const { return missing_media_path; }
	bool is_tts_line() const { return tts_line; }

	SubtitlesDock();
	~SubtitlesDock();
};
