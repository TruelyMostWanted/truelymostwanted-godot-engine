/**************************************************************************/
/*  cutscene.cpp                                                          */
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

#include "cutscene.h"

#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/string/localization_server.h"
#include "core/string/translation_server.h"
#include "scene/resources/animation_library.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/video_stream.h"

void Cutscene::set_scene_path(const String &p_path) {
	scene_path = p_path;
	emit_changed();
	notify_property_list_changed(); // The animation suggestions come from the scene.
}

void Cutscene::set_animation(const StringName &p_animation) {
	animation = p_animation;
	emit_changed();
}

void Cutscene::set_video_path(const String &p_path) {
	video_path = p_path;
	emit_changed();
}

void Cutscene::set_video_audio_locales(const PackedStringArray &p_locales) {
	video_audio_locales = p_locales;
	emit_changed();
}

void Cutscene::set_skippable(bool p_skippable) {
	skippable = p_skippable;
	emit_changed();
}

void Cutscene::set_skip_hold_time(double p_seconds) {
	skip_hold_time = MAX(p_seconds, 0.0);
	emit_changed();
}

Cutscene::Source Cutscene::get_source() const {
	if (!video_path.is_empty()) {
		return SOURCE_VIDEO;
	}
	if (!scene_path.is_empty()) {
		return SOURCE_SCENE;
	}
	return animation == StringName() ? SOURCE_NONE : SOURCE_ANIMATION;
}

int Cutscene::get_video_audio_track() const {
	if (video_audio_locales.is_empty()) {
		return -1;
	}
	const TranslationServer *ts = TranslationServer::get_singleton();
	const String locale = ts != nullptr ? ts->get_locale_for(SNAME("audio")) : String();
	// The same matching rule as texts and resources: the locale, its parents, the closest locale, the fallback.
	const PackedStringArray chain = LocalizationServer::build_locale_chain(locale, video_audio_locales);
	for (const String &candidate : chain) {
		const int track = (int)video_audio_locales.find(candidate);
		if (track >= 0) {
			return track;
		}
	}
	return 0;
}

double Cutscene::get_length() const {
	if (!video_path.is_empty()) {
		if (!ResourceLoader::exists(video_path, "VideoStream")) {
			return -1.0; // Missing: unknown, and no loader error for it.
		}
		const Ref<VideoStream> stream = ResourceLoader::load(video_path, "VideoStream");
		const Ref<VideoStreamPlayback> playback = stream.is_valid() ? stream->instantiate_playback() : Ref<VideoStreamPlayback>();
		return playback.is_valid() ? playback->get_length() : -1.0;
	}
	if (scene_path.is_empty()) {
		return -1.0; // An animation of the current scene: only its AnimationPlayer knows it.
	}
	StringName autoplay;
	const HashMap<StringName, double> animations = _read_scene_animations(scene_path, autoplay);
	const double *length = animations.getptr(animation == StringName() ? autoplay : animation);
	return length != nullptr ? *length : -1.0;
}

HashMap<StringName, double> Cutscene::_read_scene_animations(const String &p_scene_path, StringName &r_autoplay) {
	// Read from the packed scene without instancing it: the first AnimationPlayer and its libraries.
	HashMap<StringName, double> animations;
	const Ref<PackedScene> scene = ResourceLoader::load(p_scene_path, "PackedScene");
	const Ref<SceneState> state = scene.is_valid() ? scene->get_state() : Ref<SceneState>();
	if (state.is_null()) {
		return animations;
	}
	for (int node = 0; node < state->get_node_count(); node++) {
		if (state->get_node_type(node) != SNAME("AnimationPlayer")) {
			continue;
		}
		Dictionary libraries;
		for (int prop = 0; prop < state->get_node_property_count(node); prop++) {
			const String prop_name = state->get_node_property_name(node, prop);
			if (prop_name == "libraries") {
				libraries = Dictionary(state->get_node_property_value(node, prop));
			} else if (prop_name.begins_with("libraries/")) {
				libraries[StringName(prop_name.substr(10))] = state->get_node_property_value(node, prop); // One property per library.
			} else if (prop_name == "autoplay") {
				r_autoplay = StringName(state->get_node_property_value(node, prop));
			}
		}
		// Names as AnimationPlayer has them: "library/animation", or "animation" in the default library "".
		for (const KeyValue<Variant, Variant> &kv : libraries) {
			const Ref<AnimationLibrary> library = kv.value;
			if (library.is_null()) {
				continue;
			}
			LocalVector<StringName> names;
			library->get_animation_list(&names);
			const String prefix = StringName(kv.key) == StringName() ? String() : String(kv.key) + "/";
			for (const StringName &name_in_library : names) {
				animations[StringName(prefix + name_in_library)] = library->get_animation(name_in_library)->get_length();
			}
		}
		break;
	}
	return animations;
}

void Cutscene::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name != "animation") {
		return;
	}
	// A text field with suggestions (no StringName "&" prefix label): the animations of the scene, if one is set.
	p_property.hint = PROPERTY_HINT_ENUM_SUGGESTION;
	if (Engine::get_singleton()->is_editor_hint() && !scene_path.is_empty()) {
		StringName autoplay;
		const HashMap<StringName, double> animations = _read_scene_animations(scene_path, autoplay);
		PackedStringArray names;
		for (const KeyValue<StringName, double> &kv : animations) {
			names.push_back(kv.key);
		}
		names.sort();
		p_property.hint_string = String(",").join(names);
	}
}

PackedStringArray Cutscene::validate() const {
	PackedStringArray problems;
	if (!scene_path.is_empty() && !video_path.is_empty()) {
		problems.push_back(RTR("Both scene_path and video_path are set: the video is played, the scene is ignored."));
	}
	if (get_source() == SOURCE_NONE) {
		problems.push_back(RTR("Nothing to play: set an animation, a scene_path or a video_path."));
	}
	if (!video_audio_locales.is_empty() && get_source() != SOURCE_VIDEO) {
		problems.push_back(RTR("video_audio_locales is only used for a video."));
	}
	for (int idx = 0; idx < video_audio_locales.size(); idx++) {
		if (video_audio_locales[idx].is_empty()) {
			problems.push_back(vformat(RTR("Audio track %d has no locale."), idx));
		} else if ((int)video_audio_locales.find(video_audio_locales[idx]) != idx) {
			problems.push_back(vformat(RTR("Locale \"%s\" is listed for more than one audio track."), video_audio_locales[idx]));
		}
	}
	return problems;
}

void Cutscene::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_scene_path", "path"), &Cutscene::set_scene_path);
	ClassDB::bind_method(D_METHOD("get_scene_path"), &Cutscene::get_scene_path);
	ClassDB::bind_method(D_METHOD("set_animation", "animation"), &Cutscene::set_animation);
	ClassDB::bind_method(D_METHOD("get_animation"), &Cutscene::get_animation);
	ClassDB::bind_method(D_METHOD("set_video_path", "path"), &Cutscene::set_video_path);
	ClassDB::bind_method(D_METHOD("get_video_path"), &Cutscene::get_video_path);
	ClassDB::bind_method(D_METHOD("set_video_audio_locales", "locales"), &Cutscene::set_video_audio_locales);
	ClassDB::bind_method(D_METHOD("get_video_audio_locales"), &Cutscene::get_video_audio_locales);
	ClassDB::bind_method(D_METHOD("set_skippable", "skippable"), &Cutscene::set_skippable);
	ClassDB::bind_method(D_METHOD("is_skippable"), &Cutscene::is_skippable);
	ClassDB::bind_method(D_METHOD("set_skip_hold_time", "seconds"), &Cutscene::set_skip_hold_time);
	ClassDB::bind_method(D_METHOD("get_skip_hold_time"), &Cutscene::get_skip_hold_time);
	ClassDB::bind_method(D_METHOD("get_source"), &Cutscene::get_source);
	ClassDB::bind_method(D_METHOD("get_video_audio_track"), &Cutscene::get_video_audio_track);
	ClassDB::bind_method(D_METHOD("get_length"), &Cutscene::get_length);
	ClassDB::bind_method(D_METHOD("validate"), &Cutscene::validate);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "animation"), "set_animation", "get_animation");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "scene_path", PROPERTY_HINT_FILE, "*.tscn,*.scn"), "set_scene_path", "get_scene_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "video_path", PROPERTY_HINT_FILE, "*.ogv,*.tres,*.res"), "set_video_path", "get_video_path");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "video_audio_locales", PROPERTY_HINT_TYPE_STRING, vformat("%d/%d:", Variant::STRING, PROPERTY_HINT_LOCALE_ID)), "set_video_audio_locales", "get_video_audio_locales");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "skippable"), "set_skippable", "is_skippable");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "skip_hold_time", PROPERTY_HINT_RANGE, "0,10,0.05,or_greater,suffix:s"), "set_skip_hold_time", "get_skip_hold_time");

	BIND_ENUM_CONSTANT(SOURCE_NONE);
	BIND_ENUM_CONSTANT(SOURCE_ANIMATION);
	BIND_ENUM_CONSTANT(SOURCE_SCENE);
	BIND_ENUM_CONSTANT(SOURCE_VIDEO);
	BIND_ENUM_CONSTANT(SOURCE_MAX);
}
