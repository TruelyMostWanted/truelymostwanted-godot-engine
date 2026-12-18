/**************************************************************************/
/*  cutscene_editor_plugin.cpp                                            */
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

#include "cutscene_editor_plugin.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/file_system/editor_file_system.h"
#include "scene/gui/label.h"
#include "scene/main/subtitle_player.h"
#include "scene/resources/video_stream.h"
#include "scene/scene_string_names.h"

void CutscenePreview::_update() {
	if (!is_inside_tree() || cutscene.is_null()) {
		return;
	}
	warning->add_theme_color_override(SceneStringName(font_color), get_theme_color(SNAME("warning_color"), EditorStringName(Editor)));
	String key = vformat("%d|%s|%s|%s", cutscene->get_source(), cutscene->get_scene_path(), cutscene->get_video_path(), cutscene->get_animation());
	if (cutscene->get_source() == Cutscene::SOURCE_VIDEO) {
		// A sidecar subtitle that appears or is saved changes the key (existence and modified time, no polling).
		const String base = cutscene->get_video_path().get_basename();
		for (const char *extension : { ".srt", ".vtt" }) {
			const String sidecar = base + extension;
			key += vformat("|%d", FileAccess::exists(sidecar) ? (int64_t)FileAccess::get_modified_time(sidecar) : (int64_t)-1);
		}
	}
	if (key != cached_key) {
		cached_key = key;
		cached_length = cutscene->get_length();
		cached_subtitles = String();
		if (cutscene->get_source() == Cutscene::SOURCE_VIDEO) {
			// Checked first: loading a missing file prints errors for something the preview reports in a line.
			const Ref<Resource> stream = ResourceLoader::exists(cutscene->get_video_path(), "VideoStream") ? ResourceLoader::load(cutscene->get_video_path(), "VideoStream") : Ref<Resource>();
			const String path = stream.is_valid() ? SubtitlePlayer::get_stream_subtitle_path(stream.ptr()) : String();
			cached_subtitles = stream.is_null() ? TTR("the video does not load") : (path.is_empty() ? TTR("none") : path.get_file());
		}
	}
	PackedStringArray lines;
	String subtitles;
	switch (cutscene->get_source()) {
		case Cutscene::SOURCE_ANIMATION: {
			lines.push_back(vformat(TTR("Source: animation \"%s\" of CutscenePlayer.animation_player"), cutscene->get_animation()));
			subtitles = TTR("the audio keys of the animation");
		} break;
		case Cutscene::SOURCE_SCENE: {
			const StringName animation = cutscene->get_animation();
			lines.push_back(vformat(TTR("Source: scene %s, animation \"%s\""), cutscene->get_scene_path().get_file(), animation == StringName() ? TTR("(autoplay)") : String(animation)));
			subtitles = TTR("the audio keys of the animation");
		} break;
		case Cutscene::SOURCE_VIDEO: {
			lines.push_back(vformat(TTR("Source: video %s"), cutscene->get_video_path().get_file()));
			subtitles = cached_subtitles;
		} break;
		default: {
			lines.push_back(TTR("Source: none"));
		} break;
	}
	const double length = cached_length;
	lines.push_back(vformat(TTR("Length: %s"), length >= 0.0 ? vformat(TTR("%.2f s"), length) : TTR("known when played")));
	if (!subtitles.is_empty()) {
		lines.push_back(vformat(TTR("Subtitles: %s"), subtitles));
	}
	const PackedStringArray locales = cutscene->get_video_audio_locales();
	if (!locales.is_empty()) {
		const int current = cutscene->get_video_audio_track();
		PackedStringArray tracks;
		for (int track = 0; track < locales.size(); track++) {
			tracks.push_back(vformat(track == current ? "%d: %s (current)" : "%d: %s", track, locales[track]));
		}
		lines.push_back(vformat(TTR("Audio tracks: %s"), String(", ").join(tracks)));
	}
	if (!cutscene->is_skippable()) {
		lines.push_back(TTR("Skipping: off"));
	} else if (cutscene->get_skip_hold_time() > 0.0) {
		lines.push_back(vformat(TTR("Skipping: hold %s for %.2f s"), "CutscenePlayer.skip_action", cutscene->get_skip_hold_time()));
	} else {
		lines.push_back(vformat(TTR("Skipping: press %s (default: %s)"), "CutscenePlayer.skip_action", "ui_cancel"));
	}
	details->set_text(String("\n").join(lines));
	const PackedStringArray problems = cutscene->validate();
	warning->set_text(String("\n").join(problems));
	warning->set_visible(!problems.is_empty());
}

void CutscenePreview::_files_changed() {
	_update();
}

void CutscenePreview::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (cutscene.is_valid()) {
				cutscene->connect_changed(callable_mp(this, &CutscenePreview::_update));
			}
			EditorFileSystem *file_system = EditorFileSystem::get_singleton();
			if (file_system != nullptr) {
				const Callable changed = callable_mp(this, &CutscenePreview::_files_changed);
				const Callable reimported = changed.unbind(1);
				if (!file_system->is_connected(SNAME("filesystem_changed"), changed)) {
					file_system->connect(SNAME("filesystem_changed"), changed, CONNECT_DEFERRED);
				}
				if (!file_system->is_connected(SNAME("resources_reimported"), reimported)) {
					file_system->connect(SNAME("resources_reimported"), reimported, CONNECT_DEFERRED);
				}
			}
			if (EditorNode::get_singleton() != nullptr) {
				// The Subtitles dock saves through EditorNode: a new sidecar shows without waiting for the file scan.
				const Callable saved = callable_mp(this, &CutscenePreview::_files_changed).unbind(1);
				if (!EditorNode::get_singleton()->is_connected(SNAME("resource_saved"), saved)) {
					EditorNode::get_singleton()->connect(SNAME("resource_saved"), saved, CONNECT_DEFERRED);
				}
			}
			_update();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			EditorFileSystem *file_system = EditorFileSystem::get_singleton();
			if (file_system != nullptr) {
				const Callable changed = callable_mp(this, &CutscenePreview::_files_changed);
				const Callable reimported = changed.unbind(1);
				if (file_system->is_connected(SNAME("filesystem_changed"), changed)) {
					file_system->disconnect(SNAME("filesystem_changed"), changed);
				}
				if (file_system->is_connected(SNAME("resources_reimported"), reimported)) {
					file_system->disconnect(SNAME("resources_reimported"), reimported);
				}
			}
			if (EditorNode::get_singleton() != nullptr) {
				const Callable saved = callable_mp(this, &CutscenePreview::_files_changed).unbind(1);
				if (EditorNode::get_singleton()->is_connected(SNAME("resource_saved"), saved)) {
					EditorNode::get_singleton()->disconnect(SNAME("resource_saved"), saved);
				}
			}
			if (cutscene.is_valid()) {
				cutscene->disconnect_changed(callable_mp(this, &CutscenePreview::_update));
			}
		} break;
		case NOTIFICATION_THEME_CHANGED: {
			_update();
		} break;
	}
}

CutscenePreview::CutscenePreview(const Ref<Cutscene> &p_cutscene) {
	cutscene = p_cutscene;
	details = memnew(Label);
	details->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	add_child(details);
	warning = memnew(Label);
	warning->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	warning->set_visible(false);
	add_child(warning);
}

bool EditorInspectorPluginCutscene::can_handle(Object *p_object) {
	return Object::cast_to<Cutscene>(p_object) != nullptr;
}

void EditorInspectorPluginCutscene::parse_begin(Object *p_object) {
	add_custom_control(memnew(CutscenePreview(Ref<Cutscene>(Object::cast_to<Cutscene>(p_object)))));
}
