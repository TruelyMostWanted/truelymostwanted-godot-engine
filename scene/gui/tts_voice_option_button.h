/**************************************************************************/
/*  tts_voice_option_button.h                                             */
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

#include "scene/gui/option_button.h"

// A text-to-speech voice menu (#750): "Default" (an empty voice id), then DisplayServer.tts_get_voices() whose language
// starts with `voice_language` (empty: all), as "name (language)". With text-to-speech off
// (ProjectSettings audio/general/text_to_speech) or a display server without it, only "Default" is listed and the
// button is disabled. The list is rebuilt when the button enters the tree and when the popup opens.
// Selecting an entry emits `voice_selected`. In the editor the list stays empty.
class TTSVoiceOptionButton : public OptionButton {
	GDCLASS(TTSVoiceOptionButton, OptionButton);

	String voice;
	String voice_language;

	void _on_item_selected(int p_idx);
	void _refresh_if_inside_tree();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// True when the project enables text-to-speech and the display server supports it.
	static bool is_tts_available();

	void set_voice(const String &p_voice);
	String get_voice() const;
	void set_voice_language(const String &p_voice_language);
	String get_voice_language() const;

	// Rebuilds the list from the voices of the system.
	void refresh();

	TTSVoiceOptionButton();
};
