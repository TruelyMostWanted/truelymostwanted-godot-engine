/**************************************************************************/
/*  test_audio_stream_info_editor_plugin.cpp                              */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_audio_stream_info_editor_plugin)

#ifdef TOOLS_ENABLED

#include "editor/inspector/audio_stream_info_editor_plugin.h"

namespace TestAudioStreamInfoEditorPlugin {

TEST_CASE("[AudioStreamInfoOverrides] Pending overrides win over saved ones; empty text and 0 are no override") {
	HashMap<StringName, Variant> defaults;
	defaults.insert("title", String());
	defaults.insert("year", 0);
	AudioStreamInfoOverrides *view = memnew(AudioStreamInfoOverrides);
	view->defaults = &defaults;

	CHECK(view->get_override("title").get_type() == Variant::NIL);
	CHECK(view->get_current("title") == Variant(String()));
	CHECK(view->get("title") == Variant(String())); // No tags read: the default.
	CHECK_FALSE(view->property_can_revert("title"));

	view->saved["title"] = "Saved";
	CHECK(view->get_override("title") == Variant("Saved"));
	CHECK(view->property_can_revert("title"));

	view->pending["title"] = "Pending";
	CHECK(view->get_override("title") == Variant("Pending"));
	CHECK(view->get("title") == Variant("Pending"));

	view->pending["title"] = String(); // Clearing removes the override on Save.
	CHECK(view->get_override("title").get_type() == Variant::NIL);
	CHECK(view->get_current("title") == Variant(String()));
	CHECK_FALSE(view->property_can_revert("title"));

	view->pending.erase("title");
	CHECK(view->get_current("title") == Variant("Saved"));

	CHECK(view->get_current("year") == Variant(0));
	view->saved["year"] = 1999;
	CHECK(view->get("year") == Variant(1999));
	view->pending["year"] = 0;
	CHECK(view->get_override("year").get_type() == Variant::NIL);

	bool valid = true;
	view->get("not_a_field", &valid);
	CHECK_FALSE(valid);

	memdelete(view);
}

} // namespace TestAudioStreamInfoEditorPlugin

#endif // TOOLS_ENABLED
