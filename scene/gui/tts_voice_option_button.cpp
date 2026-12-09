/**************************************************************************/
/*  tts_voice_option_button.cpp                                           */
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

#include "tts_voice_option_button.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/gui/popup_menu.h"
#include "servers/display/display_server.h"

bool TTSVoiceOptionButton::is_tts_available() {
	const DisplayServer *display_server = DisplayServer::get_singleton();
	if (display_server == nullptr || !display_server->has_feature(DisplayServerEnums::FEATURE_TEXT_TO_SPEECH)) {
		return false;
	}
	return bool(GLOBAL_GET("audio/general/text_to_speech"));
}

void TTSVoiceOptionButton::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			refresh();
		} break;
	}
}

void TTSVoiceOptionButton::_on_item_selected(int p_idx) {
	if (Engine::get_singleton()->is_editor_hint() || p_idx < 0) {
		return;
	}
	voice = get_item_metadata(p_idx);
	emit_signal(SNAME("voice_selected"), voice);
}

void TTSVoiceOptionButton::_refresh_if_inside_tree() {
	if (is_inside_tree()) {
		refresh();
	}
}

void TTSVoiceOptionButton::refresh() {
	if (Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	clear();
	add_item(atr(TTRC("Default")));
	set_item_metadata(0, String());
	int selected_item = voice.is_empty() ? 0 : -1;
	const bool available = is_tts_available();
	if (available) {
		const TypedArray<Dictionary> voices = DisplayServer::get_singleton()->tts_get_voices();
		for (int i = 0; i < voices.size(); i++) {
			const Dictionary entry = voices[i];
			const String id = entry.get("id", String());
			const String entry_language = entry.get("language", String());
			if (id.is_empty() || !entry_language.begins_with(voice_language)) {
				continue;
			}
			add_item(vformat("%s (%s)", entry.get("name", id), entry_language));
			set_item_metadata(get_item_count() - 1, id);
			if (id == voice) {
				selected_item = get_item_count() - 1;
			}
		}
	}
	// A stored voice that this system does not have stays visible.
	if (selected_item < 0) {
		add_item(voice);
		set_item_metadata(get_item_count() - 1, voice);
		selected_item = get_item_count() - 1;
	}
	set_disabled(!available);
	select(selected_item);
}

void TTSVoiceOptionButton::set_voice(const String &p_voice) {
	if (voice == p_voice) {
		return;
	}
	voice = p_voice;
	_refresh_if_inside_tree();
}

String TTSVoiceOptionButton::get_voice() const {
	return voice;
}

void TTSVoiceOptionButton::set_voice_language(const String &p_voice_language) {
	if (voice_language == p_voice_language) {
		return;
	}
	voice_language = p_voice_language;
	_refresh_if_inside_tree();
}

String TTSVoiceOptionButton::get_voice_language() const {
	return voice_language;
}

void TTSVoiceOptionButton::_bind_methods() {
	ClassDB::bind_static_method("TTSVoiceOptionButton", D_METHOD("is_tts_available"), &TTSVoiceOptionButton::is_tts_available);

	ClassDB::bind_method(D_METHOD("set_voice", "voice"), &TTSVoiceOptionButton::set_voice);
	ClassDB::bind_method(D_METHOD("get_voice"), &TTSVoiceOptionButton::get_voice);
	ClassDB::bind_method(D_METHOD("set_voice_language", "voice_language"), &TTSVoiceOptionButton::set_voice_language);
	ClassDB::bind_method(D_METHOD("get_voice_language"), &TTSVoiceOptionButton::get_voice_language);
	ClassDB::bind_method(D_METHOD("refresh"), &TTSVoiceOptionButton::refresh);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "voice"), "set_voice", "get_voice");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "voice_language", PROPERTY_HINT_LOCALE_ID), "set_voice_language", "get_voice_language");

	ADD_SIGNAL(MethodInfo("voice_selected", PropertyInfo(Variant::STRING, "voice")));
}

TTSVoiceOptionButton::TTSVoiceOptionButton() {
	connect(SNAME("item_selected"), callable_mp(this, &TTSVoiceOptionButton::_on_item_selected));
	get_popup()->connect(SNAME("about_to_popup"), callable_mp(this, &TTSVoiceOptionButton::refresh));
}
